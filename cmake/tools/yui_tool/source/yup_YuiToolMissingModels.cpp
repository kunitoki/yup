/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

#include "yup_YuiToolMissingModels.h"
#include "yup_YuiToolCheck.h"

#include <yup_yaml/yup_yaml.h>

#include <algorithm>
#include <limits>
#include <optional>
#include <set>
#include <vector>

using namespace yup;

//==============================================================================

namespace
{

constexpr int maximumMissingModelPasses = 40;

/** What an expression takes a value it reads to be. */
enum class Reading
{
    unknown,
    number,
    boolean,
    text
};

var sampleOf (Reading reading)
{
    if (reading == Reading::boolean)
        return false;

    if (reading == Reading::text)
        return String();

    return 0;
}

Reading readingOf (const ComponentProperty* property, bool ofElement = false)
{
    using Type = ComponentProperty::Type;

    if (property == nullptr)
        return Reading::unknown;

    switch (ofElement ? property->elementType : property->type)
    {
        case Type::number:
        case Type::integer:
            return Reading::number;

        case Type::boolean:
            return Reading::boolean;

        case Type::string:
        case Type::enumeration:
            return Reading::text;

        default:
            return Reading::unknown;
    }
}

/** How an expression reads a symbol: as what, and whether as a list of it. */
struct Usage
{
    Reading reading = Reading::unknown;
    bool isList = false;
    bool wasFound = false;
};

/** What the place a value goes to takes. */
struct Expected
{
    Reading reading = Reading::unknown;
    bool isList = false;
};

Expected expectedBy (const ComponentProperty* property)
{
    const auto isList = property != nullptr && property->type == ComponentProperty::Type::array;

    return { readingOf (property, isList), isList };
}

bool isTextConstant (const Expression& node)
{
    return node.getKind() == Expression::Kind::constant && node.getConstantValue().isString();
}

void findUsage (const Expression& node, const String& symbol, Expected expected, Usage& usage)
{
    using Kind = Expression::Kind;
    using Operator = ExpressionOperator;

    if (usage.wasFound)
        return;

    const auto findInInputs = [&] (Expected taken, int first = 0)
    {
        for (int index = first; index < node.getNumInputs(); ++index)
            findUsage (node.getInput (index), symbol, taken, usage);
    };

    switch (node.getKind())
    {
        case Kind::symbol:
            if (node.getName() == symbol)
                usage = { expected.reading, expected.isList, true };
            else if (node.getName().startsWith (symbol + "."))
                usage = { Reading::unknown, false, true };

            break;

        case Kind::index:
            findUsage (node.getInput (0), symbol, { expected.reading, false }, usage);

            if (usage.wasFound)
                usage.isList = true;
            else
                findUsage (node.getInput (1), symbol, { Reading::number }, usage);

            break;

        case Kind::unary:
            findInInputs ({ node.getOperator() == Operator::logicalNot ? Reading::boolean : Reading::number });
            break;

        case Kind::binary:
        {
            const auto op = node.getOperator();

            if (op == Operator::logicalAnd || op == Operator::logicalOr)
                findInInputs ({ Reading::boolean });
            else if (isTextConstant (node.getInput (0)) || isTextConstant (node.getInput (1)))
                findInInputs ({ Reading::text });
            else if (op == Operator::add && expected.reading == Reading::text)
                findInInputs ({ Reading::text });
            else
                findInInputs ({ Reading::number });

            break;
        }

        case Kind::ternary:
            findUsage (node.getInput (0), symbol, { Reading::boolean }, usage);
            findInInputs (expected, 1);
            break;

        case Kind::call:
            findInInputs ({ Reading::number });
            break;

        case Kind::method:
        case Kind::member:
            findUsage (node.getInput (0), symbol, {}, usage);
            findInInputs ({ Reading::number }, 1);
            break;

        case Kind::let:
        case Kind::output:
        case Kind::block:
            findInInputs (expected);
            break;

        case Kind::constant:
            break;
    }
}

/** A property a model lacks, with a value of the kind the document reads it as.

    One the records of a list lack is told with the name a repeat gives the record as its model, and with where
    the records are: the model, then the lists leading to them, as `session` and `tracks` for `session.tracks`.
*/
struct MissingProperty
{
    String model;
    String property;
    var sample; // Void for a list of records.
    StringArray records;
};

// Where the records a name stands for are, when the name is the one a repeat around an element gives the records
// of a list: the model and the lists leading to them. Empty for any other name
StringArray findRecordsOf (const String& name, DataTree element)
{
    for (; element.isValid(); element = element.getParent())
    {
        if (element.getType().toString() != "repeat" || ! element.hasProperty ("list") || element.getProperty ("name").toString() != name)
            continue;

        const auto source = element.getProperty ("list").toString().trim();
        const auto owner = source.upToLastOccurrenceOf (".", false, false);

        // The list of a record of a repeat around this one, or of a model
        auto records = findRecordsOf (owner, element.getParent());

        if (records.isEmpty())
            records.add (owner);

        records.add (source.fromLastOccurrenceOf (".", false, false));
        return records;
    }

    return {};
}

String findQuotedAfter (const String& message, const char* start)
{
    return message.contains (start) ? message.fromFirstOccurrenceOf (start, false, false).upToFirstOccurrenceOf ("'", false, false) : String();
}

void collectIds (const DataTree& element, StringArray& ids)
{
    if (element.hasProperty ("id"))
        ids.add (element.getProperty ("id").toString().unquoted());

    for (const auto& child : element)
        collectIds (child, ids);
}

// What a problem tells a model lacks, nothing when it is about something else
std::optional<MissingProperty> readMissingProperty (YuiDocument& document, const DataTreeDiagnostic& diagnostic, const StringArray& ids)
{
    // The names an expression reads that are neither components nor models
    static const StringArray reserved { "palette", "tokens", "parent", "root", "self", "colors", "bounds" };

    const auto& element = diagnostic.element;
    String name;
    Usage usage;

    if (element.isValid() && element.getType().toString() == "machine" && diagnostic.message.startsWith ("Unknown model property '"))
    {
        name = element.getProperty ("value").toString();
    }
    else if (element.isValid() && element.getType().toString() == "bind"
        && (diagnostic.message.contains ("unknown element '") || diagnostic.message.contains ("has no property '")))
    {
        // A link: the property it links tells what the one of the model is
        const auto target = element.getProperty ("target").toString();
        const auto* info = document.findTypeInfo (element.getParent().getType());
        const auto* linked = info != nullptr ? info->findProperty (Identifier (element.getProperty ("property").toString())) : nullptr;

        name = target.upToFirstOccurrenceOf ("[", false, false).trim();
        usage.reading = expectedBy (linked).reading;
        usage.isList = target.containsChar ('[') || expectedBy (linked).isList;
    }
    else if (name = findQuotedAfter (diagnostic.message, "Unknown symbol '"); name.isNotEmpty())
    {
        // An expression: how it uses the value tells, starting from the property it gives a value to
        const auto* info = element.isValid() ? document.findTypeInfo (element.getType()) : nullptr;
        const auto* set = info != nullptr && diagnostic.property.isValid() ? info->findProperty (diagnostic.property) : nullptr;
        const auto text = element.isValid() && diagnostic.property.isValid() ? element.getProperty (diagnostic.property).toString() : String();

        // The condition of an `if` is read as holding or not
        const auto condition = element.isValid() && (element.getType().toString() == "if" || (element.getType().toString() == "transition" && diagnostic.property == Identifier ("when")));
        const auto expected = condition ? Expected { Reading::boolean } : expectedBy (set);

        if (auto parsed = Expression::parse (text); parsed.wasOk())
            findUsage (parsed.getReference(), name.upToFirstOccurrenceOf (".", false, false) + "." + name.fromFirstOccurrenceOf (".", false, false).upToFirstOccurrenceOf (".", false, false), expected, usage);
    }
    else if (diagnostic.message.contains ("is not a list of a model"))
    {
        // A repeat over a list: the list is given one record, so what its body reads of it is found too
        name = findQuotedAfter (diagnostic.message, "'");

        const auto records = findRecordsOf (name.upToFirstOccurrenceOf (".", false, false), element.getParent());

        if (name.containsChar ('.') && name.indexOfChar ('.') == name.lastIndexOfChar ('.'))
            return MissingProperty { name.upToFirstOccurrenceOf (".", false, false), name.fromFirstOccurrenceOf (".", false, false), {}, records };

        return std::nullopt;
    }
    else
    {
        return std::nullopt;
    }

    const auto model = name.upToFirstOccurrenceOf (".", false, false);
    const auto property = name.fromFirstOccurrenceOf (".", false, false).upToFirstOccurrenceOf (".", false, false);

    if (! name.containsChar ('.') || model.isEmpty() || property.isEmpty() || reserved.contains (model))
        return std::nullopt;

    // A name a repeat gives the records of a list is no model: what lacks is a value of those records
    const auto records = findRecordsOf (model, element);

    if (records.isEmpty() && ids.contains (model))
        return std::nullopt;

    auto sample = sampleOf (usage.reading);

    if (element.isValid() && element.getType().toString() == "machine")
        for (const auto& state : element)
            if (state.getProperty ("name") == element.getProperty ("initial"))
            {
                const auto literal = state.getProperty ("value").toString().trim();
                if (literal == "true" || literal == "false")
                    sample = literal == "true";
                else if (literal.isQuotedString())
                    sample = literal.unquoted();
                else
                    sample = literal.getLargeIntValue();
            }

    // The end of a repeat is given one turn, so what its body reads is found too
    if (element.isValid() && element.getType().toString() == "repeat" && ! usage.isList && usage.reading != Reading::boolean && usage.reading != Reading::text)
        sample = 1;

    // A condition is given as holding, for the same reason
    if (element.isValid() && element.getType().toString() == "if" && ! usage.isList && usage.reading == Reading::boolean)
        sample = true;

    return MissingProperty { model, property, usage.isList ? var (Array<var> { sample }) : sample, records };
}

/** A property found lacking, with the values it can be given: the one the document seems to
    read it as first, then the other kinds, tried in turn while the place reading it fails.

    The kinds are tried twice: with the other properties the failing place reads, which are
    often of the same kind, then alone.
*/
struct Lacking
{
    Lacking (const MissingProperty& missing)
        : model (missing.model)
        , property (missing.property)
        , records (missing.records)
        , candidates { missing.sample }
    {
        // A list of records is nothing else
        if (missing.sample.isVoid())
            return;

        for (const auto& other : { var (0), var (false), var (String()), var (Array<var> { 0 }), var (Array<var> { String() }), var (Array<var> { false }) })
            if (JSON::toString (other, true) != JSON::toString (missing.sample, true))
                candidates.push_back (other);
    }

    // Moves to the next kind of value, back to the first once all were tried
    void tryNext()
    {
        if (++index < candidates.size())
            return;

        index = 0;
        ++numSweeps;
    }

    bool isTriedWithOthers() const noexcept { return numSweeps == 0; }

    bool isSettled() const noexcept { return numSweeps > 1; }

    String model;
    String property;
    StringArray records;
    std::vector<var> candidates;
    size_t index = 0;
    int numSweeps = 0;
};

// Where a text reads a property of a model, or -1
int findReference (const String& text, const Lacking& lacking)
{
    const auto isNameCharacter = [] (yup_wchar character)
    {
        return CharacterFunctions::isLetterOrDigit (character) || character == '_';
    };

    const auto name = lacking.model + "." + lacking.property;

    for (auto position = text.indexOf (name); position >= 0; position = text.indexOf (position + 1, name))
    {
        const auto before = position > 0 ? text[position - 1] : yup_wchar (' ');
        const auto after = text[position + name.length()];

        if (! isNameCharacter (before) && before != '.' && ! isNameCharacter (after))
            return position;
    }

    return -1;
}

// The text a problem is about: the value of the property it names, or all those of its element
String findTextOf (const DataTreeDiagnostic& diagnostic)
{
    const auto& element = diagnostic.element;

    if (! element.isValid())
        return {};

    if (diagnostic.property.isValid() && element.hasProperty (diagnostic.property))
        return element.getProperty (diagnostic.property).toString();

    StringArray values;

    for (int index = 0; index < element.getNumProperties(); ++index)
        values.add (element.getProperty (element.getPropertyName (index)).toString());

    return values.joinIntoString ("\n");
}

// Only new lists get a sample record. Existing lists keep their records, including none.
DataTree getOrAddList (DataTree owner, const Identifier& name)
{
    if (auto list = owner.getChildWithName (name); list.isValid())
        return list;

    DataTree list (name);
    list.beginTransaction().addChild (DataTree ("record"));
    owner.beginTransaction().addChild (list);
    return list;
}

void addSample (DataTree owner, const Lacking& entry, int depth)
{
    if (depth < entry.records.size())
    {
        for (auto record : getOrAddList (owner, Identifier (entry.records[depth])))
            addSample (record, entry, depth + 1);

        return;
    }

    const Identifier name (entry.property);
    const auto& sample = entry.candidates[entry.index];

    if (sample.isVoid())
        getOrAddList (owner, name);
    else if (! owner.hasProperty (name))
        owner.beginTransaction().setProperty (name, sample);
}

DataTree mergeModels (DataTree root, const std::vector<Lacking>& lacking)
{
    for (const auto& entry : lacking)
    {
        const Identifier name (entry.records.isEmpty() ? entry.model : entry.records[0]);
        auto model = root.getChildWithName (name);

        if (! model.isValid())
        {
            model = DataTree (name);
            root.beginTransaction().addChild (model);
        }

        addSample (model, entry, 1);
    }

    return root;
}

} // namespace

YuiToolMissingModels findYuiToolMissingModels (const File& file, const YuiToolModels& models)
{
    YuiToolMissingModels missing;
    std::vector<Lacking> lacking;
    const auto& declared = models.getRoot();

    // An expression stops at the first name it can't read, so what lacks shows a few names at a time. A property
    // given a value of the wrong kind then fails where it is read, which is what tells the kind it must be
    for (int pass = 0; pass < maximumMissingModelPasses; ++pass)
    {
        YuiToolModels combined;

        auto root = declared.isValid() ? declared.clone() : DataTree ("models");
        if (const auto loaded = combined.loadTree (mergeModels (root, lacking)); loaded.failed())
        {
            missing.errors.add (loaded.getErrorMessage());
            return missing;
        }

        YuiDocument document;
        YuiLoader loader (document);
        document.setShowingPlaceholders (true);
        combined.attachTo (document);

        const auto result = loadYuiToolFileForChecking (document, loader, file);

        StringArray ids;
        collectIds (document.getTree(), ids);

        bool foundMore = false;
        std::set<size_t> misread;

        for (const auto& diagnostic : document.getDiagnostics())
        {
            if (! diagnostic.isError())
                continue;

            const auto isKnown = [&] (const MissingProperty& found)
            {
                if (found.records.isEmpty())
                {
                    const auto model = declared.getChildWithName (Identifier (found.model));
                    const Identifier name (found.property);

                    if (model.hasProperty (name) || model.getChildWithName (name).isValid())
                        return true;
                }

                return std::any_of (lacking.begin(), lacking.end(), [&found] (const Lacking& entry)
                {
                    return entry.model == found.model && entry.property == found.property && entry.records == found.records;
                });
            };

            if (const auto found = readMissingProperty (document, diagnostic, ids); found.has_value() && ! isKnown (*found))
            {
                lacking.emplace_back (*found);
                foundMore = true;
                continue;
            }

            // The properties the failing text reads that can still be something else: those not tried
            // together yet, else the first of them
            const auto text = findTextOf (diagnostic);
            std::vector<size_t> together;
            auto first = lacking.size();
            auto firstPosition = std::numeric_limits<int>::max();

            for (size_t index = 0; index < lacking.size(); ++index)
            {
                const auto position = lacking[index].isSettled() ? -1 : findReference (text, lacking[index]);

                if (position < 0)
                    continue;

                if (lacking[index].isTriedWithOthers())
                    together.push_back (index);

                if (position < firstPosition)
                {
                    first = index;
                    firstPosition = position;
                }
            }

            if (! together.empty())
                misread.insert (together.begin(), together.end());
            else if (first < lacking.size())
                misread.insert (first);
        }

        // The last pass counts what is left with the values as they are
        if ((! foundMore && misread.empty()) || pass == maximumMissingModelPasses - 1)
        {
            for (const auto& problem : findYuiToolProblems (document, file, result))
                if (problem.isError)
                    missing.errors.add (problem.file.getFullPathName() + ":" + String (problem.line) + ":" + String (problem.column) + ": " + problem.message);

            break;
        }

        if (foundMore)
            continue;

        for (const auto index : misread)
            lacking[index].tryNext();
    }

    if (! lacking.empty())
        missing.models = mergeModels (DataTree ("models"), lacking).createJson();

    return missing;
}

Result generateYuiModels (const File& document, const String& format, String& text)
{
    if (format != "json" && format != "yaml")
        return Result::fail ("--format must be json or yaml");

    if (! document.existsAsFile())
        return Result::fail ("can't read '" + document.getFullPathName() + "'");

    const auto missing = findYuiToolMissingModels (document, YuiToolModels());

    if (! missing.errors.isEmpty())
        return Result::fail (missing.errors.joinIntoString ("\n"));

    const auto models = missing.models.isVoid() ? DataTree ("models").createJson() : missing.models;
    text = (format == "yaml" ? YAML::toString (models) : JSON::toString (models)) + "\n";
    return Result::ok();
}
