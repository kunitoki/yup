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


#include "yup_YuiCommands.h"
#include "yup_YuiSchemaCommand.h"
#include "yup_YuiToolIndex.h"
#include "yup_YuiToolModels.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>

using namespace yup;

// What an editor asks of a document: its outline, and what can be written, is declared or is described at a place
// of it. The document is read as it is typed, so it is answered for one that does not load too.

namespace
{

constexpr int maximumBases = 16;

//==============================================================================
/** What a command of an editor is asked about: a file, a place of it, and the models it binds to. */
struct Asked
{
    File file;
    YuiToolPlace place;
    YuiToolModels models;
    std::vector<YuiToolSource> sources;
};

// Reads the arguments of a command of an editor, failing with what is wrong with them
Result readAsked (int argc, char** argv, bool needsPlace, Asked& asked)
{
    bool hasModels = false;
    File active;

    for (int i = 2; i < argc; ++i)
    {
        const String argument (argv[i]);

        if (const auto* path = readYuiToolOption (argc, argv, i, "--models"))
        {
            if (const auto loaded = asked.models.load (path); loaded.failed())
                return loaded;

            hasModels = true;
        }
        else if (const auto* source = needsPlace ? readYuiToolOption (argc, argv, i, "--source") : nullptr)
        {
            active = File::getCurrentWorkingDirectory().getChildFile (source);
        }
        else if (const auto* given = needsPlace ? readYuiToolOption (argc, argv, i, "--at") : nullptr)
        {
            const String value (given);
            const auto line = value.upToFirstOccurrenceOf (":", false, false);
            const auto column = value.fromFirstOccurrenceOf (":", false, false);

            // Whole numbers and nothing else, short enough to be read as one
            const auto isWhole = [] (const String& text)
            {
                return text.isNotEmpty() && text.length() <= 9 && text.containsOnly ("0123456789");
            };

            asked.place = isWhole (line) && isWhole (column) ? YuiToolPlace { line.getIntValue(), column.getIntValue() } : YuiToolPlace();

            if (asked.place.line < 1 || asked.place.column < 1)
                return Result::fail ("invalid place, expected <line>:<column>, both from 1: " + value);
        }
        else if (asked.file == File() && ! argument.startsWithChar ('-'))
        {
            asked.file = File::getCurrentWorkingDirectory().getChildFile (argument);
        }
        else
        {
            return Result::fail ("invalid argument: " + String::fromUTF8 (argv[i]));
        }
    }

    if (asked.file == File() || (needsPlace && asked.place.line < 1))
        return Result::fail (needsPlace ? "expected a file and --at <line>:<column>" : "expected a file");

    if (! asked.file.existsAsFile())
        return Result::fail ("can't read '" + asked.file.getFullPathName() + "'");

    asked.sources = readYuiToolSources (asked.file);

    if (active != File())
    {
        const auto found = std::find_if (asked.sources.begin(), asked.sources.end(), [&] (const auto& source) { return source.file == active; });

        if (found == asked.sources.end())
            return Result::fail ("source is not part of this document: " + active.getFullPathName());

        std::rotate (asked.sources.begin(), found, found + 1);
    }

    // Without models named, those next to the file are used
    if (needsPlace && ! hasModels)
        return asked.models.loadBeside (asked.file);

    return Result::ok();
}

int answer (const var& told)
{
    std::cout << JSON::toString (told, true).toStdString() << "\n";
    return 0;
}

var makeNothing()
{
    return var (new DynamicObject());
}

var describeRange (const YuiToolIndex& index, int start, int end)
{
    const auto from = index.getPlace (start);
    const auto to = index.getPlace (end);

    return var (Array<var> { from.line, from.column, to.line, to.column });
}

//==============================================================================
// The first declaration of a kind and a name of a file or of those it imports, with the file it is in
const YuiToolDeclaration* findDeclared (const std::vector<YuiToolSource>& sources, const String& kind, const String& name, const YuiToolSource** owner = nullptr)
{
    for (const auto& source : sources)
    {
        if (const auto* declaration = source.index->findDeclaration (kind, name))
        {
            if (owner != nullptr)
                *owner = &source;

            return declaration;
        }
    }

    return nullptr;
}

// The type a block is an element of: the one a component declared is made from, else the first capitalized name
// of its header, which is the type a rule of a stylesheet selects
String findTypeName (const YuiToolBlock& block)
{
    const auto named = block.getKeyword() == "component" ? block.header.fromFirstOccurrenceOf (":", false, false) : block.header;
    auto characters = named.getCharPointer();

    while (! characters.isEmpty() && ! (*characters >= 'A' && *characters <= 'Z'))
        ++characters;

    String name;

    while (YuiToolIndex::isPartOfName (*characters))
        name << String::charToString (characters.getAndAdvance());

    return name;
}

// The registered type a name stands for: itself, or the one a component declared is made from. The components
// on the way are told too, as they declare properties and signals of their own
const ComponentTypeInfo* resolveType (const std::vector<YuiToolSource>& sources, String name, std::vector<const YuiToolDeclaration*>* components = nullptr)
{
    for (int depth = 0; depth < maximumBases && name.isNotEmpty(); ++depth)
    {
        if (const auto* info = ComponentTypeRegistry::getInstance().findType (Identifier (name)))
            return info;

        const auto* component = findDeclared (sources, "component", name);

        if (component == nullptr)
            return nullptr;

        if (components != nullptr)
            components->push_back (component);

        name = component->base;
    }

    return nullptr;
}

// True for what holds the components, or the statements, of the block it is in: a repeat, and the blocks of a condition
bool isPassedThrough (const YuiToolBlock& block)
{
    const auto keyword = block.getKeyword();

    return keyword == "repeat" || keyword == "if" || keyword == "else";
}

// True for what follows a property or an arrow, as the block of a handler is: it holds no element
bool isValueBlock (const YuiToolBlock& block)
{
    const auto last = block.header.getLastCharacter();

    return last == ':' || last == '>' || last == '=';
}

String describeSignature (const var& signal)
{
    StringArray arguments;

    if (const auto* listed = signal["arguments"].getArray())
        for (const auto& argument : *listed)
            arguments.add (argument["name"].toString() + ": " + argument["type"].toString());

    return signal["name"].toString() + " (" + arguments.joinIntoString (", ") + ")";
}

//==============================================================================
// The statement naming the file a shader is made from, as it is written: `fragment: "fx/crt.frag"`, or `material` in
// place of `fragment`. Empty for a shader that names none yet
String findShaderFile (const YuiToolIndex& index, const YuiToolDeclaration& shader)
{
    for (const auto& statement : shader.block->statements)
    {
        const auto name = statement.text.upToFirstOccurrenceOf (":", false, false).trim();

        if (name == "fragment" || name == "material")
            return index.getText (statement.start, statement.end);
    }

    return {};
}

// What a statement gives the property it starts with, as it is written and without the quotes of a string: the shader of
// a material still loads named in one, `shader: "Hologram"`, which the code of a file leaves blank
String findValue (const YuiToolIndex& index, const YuiToolStatement& statement)
{
    return index.getText (statement.start, statement.end).fromFirstOccurrenceOf (":", false, false).trim().unquoted();
}

// The shader a material names in a string at a place, with where its name starts, or an empty one
String findShaderNamedAt (const YuiToolIndex& index, int offset, int& start)
{
    const auto chain = index.findBlocksAt (offset);

    if (chain.empty())
        return {};

    for (const auto& statement : chain.back()->statements)
    {
        if (offset < statement.start || offset > statement.end || statement.text.upToFirstOccurrenceOf (":", false, false).trim() != "shader")
            continue;

        const auto name = findValue (index, statement);
        start = statement.start + index.getText (statement.start, statement.end).lastIndexOf (name);

        return offset >= start && offset <= start + name.length() ? name : String();
    }

    return {};
}

var makeSymbol (const String& name, const String& kind, const String& detail, const var& range, const var& selection, const Array<var>& children)
{
    auto* symbol = new DynamicObject();
    symbol->setProperty ("name", name);
    symbol->setProperty ("kind", kind);

    if (detail.isNotEmpty())
        symbol->setProperty ("detail", detail);

    symbol->setProperty ("range", range);
    symbol->setProperty ("selection", selection);

    if (! children.isEmpty())
        symbol->setProperty ("children", var (children));

    return var (symbol);
}

void addSymbols (const YuiToolIndex& index, const YuiToolBlock& parent, bool areRules, Array<var>& symbols);

// A block as an outline shows it, nothing for the shapes of a drawing and the blocks of handlers, which would
// bury what an outline is for
var describeSymbol (const YuiToolIndex& index, const YuiToolBlock& block, bool isRule)
{
    const auto& declarations = index.getDeclarations();
    const auto declaration = std::find_if (declarations.begin(), declarations.end(), [&block] (const YuiToolDeclaration& candidate)
    {
        return candidate.block == &block;
    });

    auto name = block.header;
    auto selection = describeRange (index, block.start, block.start + block.header.length());
    String kind;
    Array<var> children;

    if (declaration != declarations.end())
    {
        name = declaration->name;
        kind = declaration->kind;

        if (kind == "component" || kind == "palette")
            selection = describeRange (index, declaration->offset, declaration->offset + name.length());
    }
    else if (block.header == "style")
    {
        kind = "style";
    }
    else if (const auto keyword = block.getKeyword(); ! isRule && (keyword == "machine" || keyword == "state" || keyword == "transition"))
    {
        kind = keyword;
        name = block.header.substring (keyword.length()).trim();
        selection = describeRange (index, block.start + block.header.lastIndexOf (name), block.start + block.header.length());
    }
    else if (! isRule && block.isElement())
    {
        kind = "element";

        for (const auto& symbol : index.getSymbols())
        {
            if (symbol.owner != &block || symbol.kind != "id")
                continue;

            name << " #" << symbol.name;
            selection = describeRange (index, symbol.offset, symbol.offset + symbol.name.length());
            break;
        }
    }
    else if (isRule && block.header.startsWith ("@keyframes"))
    {
        kind = "keyframes";
        name = block.header.substring (10).trim();
        selection = describeRange (index, block.start + block.header.lastIndexOf (name), block.start + block.header.length());
    }
    else if (isRule && block.header.isNotEmpty())
    {
        kind = "rule";
    }
    else
    {
        return {};
    }

    addSymbols (index, block, kind == "style", children);

    return makeSymbol (name, kind, {}, describeRange (index, block.start, block.end), selection, children);
}

// The symbols of what a block holds: what repeats components is passed through, as it only holds them
void addSymbols (const YuiToolIndex& index, const YuiToolBlock& parent, bool areRules, Array<var>& symbols)
{
    for (const auto& symbol : index.getSymbols())
    {
        if (symbol.owner != &parent || symbol.kind == "id" || symbol.kind == "parameter" || symbol.offset < parent.open)
            continue;

        Array<var> children;

        if (symbol.kind == "function")
        {
            for (const auto& parameter : index.getSymbols())
            {
                if (parameter.kind != "parameter" || parameter.start != symbol.start)
                    continue;

                const auto range = describeRange (index, parameter.offset, parameter.offset + parameter.name.length());
                children.add (makeSymbol (parameter.name, parameter.kind, {}, range, range, {}));
            }
        }

        symbols.add (makeSymbol (symbol.name, symbol.kind, symbol.detail, describeRange (index, symbol.start, symbol.end),
                                 describeRange (index, symbol.offset, symbol.offset + symbol.name.length()), children));
    }

    for (const auto& block : parent.blocks)
    {
        if (! areRules && isPassedThrough (*block))
        {
            addSymbols (index, *block, false, symbols);
            continue;
        }

        if (const auto symbol = describeSymbol (index, *block, areRules); ! symbol.isVoid())
            symbols.add (symbol);
    }
}

// What a file can show: its interface first, then what it declares, then what the files it imports declare,
// each of these told with the name of its file
Array<var> describeTargets (const std::vector<YuiToolSource>& sources)
{
    Array<var> targets;
    StringArray ids;

    const auto add = [&] (const String& id, const String& label, const String& kind, const String& name)
    {
        // The two versions of a palette share a name, and what is declared again is the first one
        if (! ids.addIfNotAlreadyThere (id))
            return;

        targets.add (var::object ({ { "id", id },
                                    { "label", label },
                                    { "drawing", kind == "drawing" ? name : String() },
                                    { "palette", kind == "palette" ? name : String() },
                                    { "component", kind == "component" ? name : String() } }));
    };

    if (sources.front().index->getRoot() != nullptr)
        add ("root", "Interface", {}, {});

    for (const auto& source : sources)
    {
        const auto from = &source == &sources.front() ? String() : " (" + source.file.getFileName() + ")";

        for (const String kind : { "drawing", "palette", "component" })
            for (const auto& declaration : source.index->getDeclarations())
                if (declaration.kind == kind)
                    add (kind + ":" + declaration.name, kind.substring (0, 1).toUpperCase() + kind.substring (1) + ": " + declaration.name + from, kind, declaration.name);
    }

    return targets;
}

// True for a type of a 3D scene. A scene shows what its nodes are, which paint nothing: a drawing is shown as none of them
bool isSceneType (const ComponentTypeInfo* info)
{
    return info != nullptr
        && (info->isSubtypeOf (Identifier ("Scene3D")) || info->isSubtypeOf (Identifier ("Node3D")) || info->isSubtypeOf (Identifier ("Material3D")));
}

// The types a drawing can be shown alone as: a plain component first, then those that can be made
var describeHosts (const std::vector<YuiToolSource>& sources)
{
    StringArray hosts;

    for (const auto* info : ComponentTypeRegistry::getInstance().getRegisteredTypes())
        if (info->hasFactory() && ! isSceneType (info))
            hosts.addIfNotAlreadyThere (info->getTypeName().toString());

    for (const auto& source : sources)
        for (const auto& declaration : source.index->getDeclarations())
            if (declaration.kind == "component" && ! isSceneType (resolveType (sources, declaration.name)))
                hosts.addIfNotAlreadyThere (declaration.name);

    hosts.removeString ("Component");
    hosts.sort (false);
    hosts.insert (0, "Component");

    return var (hosts);
}

var describeOutline (const std::vector<YuiToolSource>& sources)
{
    const auto& main = sources.front();
    const auto& index = *main.index;
    Array<var> imports;
    Array<var> symbols;
    Array<var> colors;

    const auto findImport = [&] (const String& path)
    {
        const auto file = main.file.getParentDirectory().getChildFile (path);
        return std::find_if (sources.begin(), sources.end(), [&] (const YuiToolSource& source) { return source.file == file; });
    };

    for (const auto& imported : index.getImports())
    {
        auto* record = new DynamicObject();
        record->setProperty ("path", imported.path);
        record->setProperty ("range", describeRange (index, imported.start, imported.end));

        // Where the file is, when it was found
        const auto found = findImport (imported.path);

        if (found != sources.end())
            record->setProperty ("file", found->file.getFullPathName());

        imports.add (var (record));
    }

    addSymbols (index, index.getDocument(), false, symbols);

    // A part is told to a thousandth, which is finer than the 255 steps it is written with
    const auto part = [] (float value)
    {
        return std::round (static_cast<double> (value) * 1000.0) / 1000.0;
    };

    for (const auto& color : index.findColors())
        colors.add (var::object ({ { "range", describeRange (index, color.start, color.end) },
                                   { "color", var (Array<var> { part (color.red), part (color.green), part (color.blue), part (color.alpha) }) } }));

    // Only a targetless scan needs to distinguish an unfinished edit from a valid empty preview.
    const auto targets = describeTargets (sources);
    const auto resolveImport = [&] (const String& path) -> std::optional<String>
    {
        const auto found = findImport (path);
        if (found == sources.end())
            return std::nullopt;

        return found->index->getText (0, found->index->getLength());
    };

    const bool parseFailed = targets.isEmpty()
                          && ! YuiParser::parse (index.getText (0, index.getLength()), resolveImport, main.file.getFileName()).wasOk();

    return var::object ({ { "file", main.file.getFullPathName() },
                          { "imports", var (imports) },
                          { "symbols", var (symbols) },
                          { "colors", var (colors) },
                          { "targets", var (targets) },
                          { "parseFailed", parseFailed },
                          { "hosts", describeHosts (sources) } });
}

//==============================================================================
/** What can be written at a place, each thing once, in the order it was found. */
class Completions
{
public:
    void add (const String& label, const char* kind, const String& detail = {}, const String& documentation = {})
    {
        if (label.isEmpty() || ! labels.insert (label).second)
            return;

        auto* item = new DynamicObject();
        item->setProperty ("label", label);
        item->setProperty ("kind", kind);

        if (detail.isNotEmpty())
            item->setProperty ("detail", detail);

        if (documentation.isNotEmpty())
            item->setProperty ("documentation", documentation);

        items.add (var (item));
    }

    var toJson() const
    {
        return var::object ({ { "items", var (items) } });
    }

    String detailOf (const String& label) const
    {
        for (const auto& item : items)
            if (item["label"].toString() == label)
                return item["detail"].toString();

        return {};
    }

private:
    Array<var> items;
    std::set<String> labels;
};

void addTypes (Completions& found, const std::vector<YuiToolSource>& sources)
{
    for (const auto* info : ComponentTypeRegistry::getInstance().getRegisteredTypes())
        if (info->hasFactory())
            found.add (info->getTypeName().toString(), "type", {}, info->getDescription());

    for (const auto& source : sources)
        for (const auto& declaration : source.index->getDeclarations())
            if (declaration.kind == "component")
                found.add (declaration.name, "type");
}

// The names of what a file and those it imports declare of a kind
void addDeclared (Completions& found, const std::vector<YuiToolSource>& sources, const char* kind)
{
    for (const auto& source : sources)
        for (const auto& declaration : source.index->getDeclarations())
            if (declaration.kind == kind)
                found.add (declaration.name, kind);
}

// The shaders a file and those it imports declare that are made from a `fragment`, which an effect, a drawing and a
// filter run, or from a `material`, which a Material3D is drawn by. Each is told with the file it is made from
void addShaders (Completions& found, const std::vector<YuiToolSource>& sources, const char* madeFrom)
{
    for (const auto& source : sources)
    {
        for (const auto& declaration : source.index->getDeclarations())
        {
            if (declaration.kind != "shader")
                continue;

            if (const auto file = findShaderFile (*source.index, declaration); file.startsWith (madeFrom))
                found.add (declaration.name, "shader", file);
        }
    }
}

// What the declarations of a kind hold, as the colors of the palettes and the tokens
void addDeclaredMembers (Completions& found, const std::vector<YuiToolSource>& sources, const char* kind, const char* itemKind)
{
    for (const auto& source : sources)
        for (const auto& declaration : source.index->getDeclarations())
            if (declaration.kind == kind)
                for (const auto& member : declaration.members)
                    found.add (member.name, itemKind, member.detail);
}

// The properties and the signals of a type, those a component declared adds to its base included
void addTypeMembers (Completions& found, const std::vector<YuiToolSource>& sources, const String& typeName)
{
    std::vector<const YuiToolDeclaration*> components;
    const auto* info = resolveType (sources, typeName, &components);

    for (const auto* component : components)
        for (const auto& member : component->members)
            found.add (member.name, member.detail == "signal" ? "signal" : "property", member.detail);

    if (info == nullptr)
        return;

    const auto described = describeYuiToolComponentType (*info, true);

    for (const auto& property : *described["properties"].getArray())
        found.add (property["name"].toString(), "property", property["type"].toString(), property["description"].toString());

    for (const auto& signal : *described["signals"].getArray())
        found.add (signal["name"].toString(), "signal", describeSignature (signal), signal["description"].toString());
}

const var& expressions()
{
    static const auto schema = describeYuiToolSchemaTopic ("expressions");
    return schema;
}

String elementType (const YuiToolBlock& element)
{
    return element.getKeyword() == "component" ? element.header.fromFirstOccurrenceOf ("component", false, false).upToFirstOccurrenceOf (":", false, false).trim()
                                               : findTypeName (element);
}

String receiverType (const YuiToolIndex& index, const String& owner, int offset)
{
    if (owner == "root" || owner == "parent" || owner == "self")
    {
        const auto chain = index.findBlocksAt (offset);

        if (owner == "root" && ! chain.empty() && (chain.front()->getKeyword() == "component" || chain.front()->isElement()))
            return elementType (*chain.front());

        if (owner == "root" && index.getRoot() != nullptr && ! chain.empty() && chain.front()->getKeyword() == "machine")
            return elementType (*index.getRoot());

        auto skip = owner == "parent";

        for (auto block = chain.rbegin(); block != chain.rend(); ++block)
        {
            if (! (*block)->isElement() && (*block)->getKeyword() != "component")
                continue;

            if (! skip)
                return elementType (**block);

            skip = false;
        }
    }

    if (const auto* element = index.findIdAt (owner, offset))
        return elementType (*element);

    return {};
}

String propertyType (const std::vector<YuiToolSource>& sources, const String& type, const String& name)
{
    std::vector<const YuiToolDeclaration*> components;
    const auto* info = resolveType (sources, type, &components);

    for (const auto* component : components)
        for (const auto& member : component->members)
            if (member.name == name)
                return member.detail;

    if (info != nullptr && name.isNotEmpty())
        if (const auto* property = info->findProperty (Identifier (name)))
            return ComponentProperty::getTypeName (property->type);

    return {};
}

// The expression schema uses the expression type's spelling, e.g. rect rather than rectangle.
const Array<var>* expressionMembers (const std::vector<YuiToolSource>& sources, const String& owner, int start)
{
    const auto& index = *sources.front().index;
    int receiver = 0;
    const auto prefix = index.getCodeAt (start - 1) == '.' ? index.findNameAt (start - 1, receiver) : String();
    String type;

    if (prefix == "palette" || prefix == "colors")
        type = owner == "dark" && prefix == "palette" ? "boolean" : "color";
    else if (prefix.isNotEmpty())
        type = propertyType (sources, receiverType (index, prefix, receiver), owner);
    else if (owner == "bounds")
        type = "rectangle";
    else if (const auto* current = index.findComponentAt (start))
        type = propertyType (sources, elementType (*current), owner);

    if (type.isEmpty() || type.containsAnyOf (".[] "))
        return nullptr;

    return expressions()["members"][Identifier (type == "rectangle" ? "rect" : type)].getArray();
}

String callName (const String& label)
{
    return label.upToFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf ("(", false, false);
}

void addMembersOf (Completions& found, const std::vector<YuiToolSource>& sources, const String& owner, int start, const YuiToolModels& models)
{
    const auto& index = *sources.front().index;
    const auto qualified = index.getCodeAt (start - 1) == '.';

    if (! qualified && owner == "root")
    {
        const auto chain = index.findBlocksAt (start);
        if (chain.empty() || chain.front()->getKeyword() != "component")
            for (const auto& source : sources)
                for (const auto& symbol : source.index->getSymbols())
                    if (symbol.kind == "machine")
                        found.add (symbol.name, "field", "machine state (string)");
    }

    if (! qualified)
        for (const auto& symbol : index.getSymbols())
            if ((symbol.kind == "local" || symbol.kind == "parameter") && symbol.name == owner && start >= symbol.scopeStart && start < symbol.scopeEnd)
                return;

    if (! qualified && owner.isNotEmpty() && CharacterFunctions::isUpperCase (owner[0]))
    {
        const auto prefix = owner + ".";
        if (const auto* enums = expressions()["enumerations"].getDynamicObject())
            for (const auto& entry : enums->getProperties())
                for (const auto& value : entry.value)
                    if (value.toString().startsWith (prefix))
                        found.add (value.toString().substring (prefix.length()), "value", owner);

        if (const auto* current = index.findComponentAt (start))
            if (const auto* info = resolveType (sources, elementType (*current)))
                for (const auto* property : info->getAllProperties())
                    if (! property->enumValues.isEmpty() && property->getEnumPrefix() == prefix)
                        for (const auto& value : property->enumValues)
                            found.add (value, "value", owner);
    }

    if (! qualified && owner == "palette")
    {
        for (const auto& role : ThemePalette::getRoleNames())
            found.add (role, "value", "color");

        found.add ("dark", "value", "boolean");
        addDeclaredMembers (found, sources, "palette", "color");
    }
    else if (! qualified && owner == "colors")
    {
        for (const auto& named : Colors::getNamedColors())
            found.add (String (named.name), "color", "color");
    }
    else if (! qualified && owner == "tokens")
    {
        addDeclaredMembers (found, sources, "tokens", "constant");
    }
    else if (const auto type = receiverType (index, owner, start); ! qualified && type.isNotEmpty())
    {
        addTypeMembers (found, sources, type);
        found.add ("focus", "function", "Component");
        found.add ("moveFocus", "function", "Component");
        if (type == "PageSlot")
            for (const auto* call : { "push", "replace", "pop", "close", "retry" })
                found.add (call, "function", "PageSlot");
    }
    else if (const auto* members = expressionMembers (sources, owner, start))
    {
        for (const auto& member : *members)
        {
            const auto label = member.toString();
            found.add (callName (label), label.containsChar ('(') ? "function" : "field", label);
        }
    }
    else if (! qualified)
    {
        const auto values = models.toJson();

        if (const auto* model = values[Identifier (owner)].getDynamicObject())
        {
            for (const auto& property : model->getProperties())
            {
                const auto& value = property.value;

                found.add (property.name.toString(), "field", value.isArray() ? "list" : (value.isBool() ? "boolean" : (value.isString() ? "string" : "number")));
            }
        }
    }
}

// The fields of the event a handler names, as `e` in `onPress: (e) => action ("at", e.x)`: those of the argument
// of the signal the name stands for. Returns false when the name is not one of the handler the place is in
bool addEventFields (Completions& found, const std::vector<YuiToolSource>& sources, const std::vector<const YuiToolBlock*>& chain, const String& owner, int offset)
{
    const auto& index = *sources.front().index;
    const YuiToolBlock* element = nullptr;

    for (auto block = chain.rbegin(); block != chain.rend() && element == nullptr; ++block)
        if (! isPassedThrough (**block) && ! isValueBlock (**block))
            element = *block;

    if (element == nullptr || element->open < 0)
        return false;

    // The handler is the one of the last arrow before the place, whose names follow the signal and its colon
    const auto code = index.getCode (element->open + 1, offset);
    const auto arrow = code.lastIndexOf ("=>");
    const auto body = code.substring (arrow + 2).trimStart();

    if (arrow < 0 || (body.startsWithChar ('{') ? std::none_of (chain.begin(), chain.end(), [] (const auto* block) { return isValueBlock (*block); })
                                                : body.containsChar (';')))
        return false;

    const auto names = code.substring (0, arrow).trimEnd();
    const auto opening = names.lastIndexOfChar ('(');
    const auto head = opening >= 0 ? names.substring (0, opening).trimEnd() : String();

    if (! names.endsWithChar (')') || ! head.endsWithChar (':'))
        return false;

    auto arguments = StringArray::fromTokens (names.substring (opening + 1, names.length() - 1), ",", "");
    arguments.trim();

    const auto argumentIndex = arguments.indexOf (owner);
    const auto named = head.dropLastCharacters (1).trimEnd();
    auto nameStart = named.length();

    while (nameStart > 0 && YuiToolIndex::isPartOfName (named[nameStart - 1]))
        --nameStart;

    const auto signalName = named.substring (nameStart);
    const auto* info = argumentIndex >= 0 && signalName.isNotEmpty() ? resolveType (sources, findTypeName (*element)) : nullptr;
    const auto* signal = info != nullptr ? info->findSignal (Identifier (signalName)) : nullptr;

    if (signal == nullptr || argumentIndex >= static_cast<int> (signal->arguments.size()))
        return false;

    for (const auto& field : signal->arguments[static_cast<std::size_t> (argumentIndex)].fields)
        found.add (field.name.toString(), "field", ComponentProperty::getTypeName (field.type));

    return true;
}

String callableLabel (const YuiToolIndex& index, const YuiToolSymbol& symbol)
{
    return index.getCode (symbol.offset, symbol.end).upToFirstOccurrenceOf (")", true, false).trim();
}

void addExpressions (Completions& found, const std::vector<YuiToolSource>& sources, const YuiToolModels& models, int offset,
                     const std::vector<const YuiToolBlock*>& chain, const String& expected, bool twoWay)
{
    const auto& index = *sources.front().index;
    const auto drawing = std::any_of (chain.begin(), chain.end(), [] (const auto* block) { return block->getKeyword() == "drawing"; });
    const auto values = models.toJson();

    if (const auto* object = values.getDynamicObject())
        for (const auto& model : object->getProperties())
            found.add (model.name.toString(), "variable", "model");

    for (const auto& symbol : index.getSymbols())
    {
        if (offset < symbol.scopeStart || offset > symbol.scopeEnd)
            continue;

        if (symbol.kind == "id" || (! twoWay && (symbol.kind == "local" || symbol.kind == "parameter")))
            found.add (symbol.name, "variable", symbol.detail);
        else if (! twoWay && drawing && symbol.kind == "property" && symbol.owner != nullptr && symbol.owner->getKeyword() == "drawing")
            found.add (symbol.name, "property", symbol.detail);
    }

    if (! chain.empty() && chain.front()->getKeyword() == "component")
        found.add ("root", "variable", elementType (*chain.front()));

    if (twoWay)
        return;

    const auto compatible = [&] (const String& type)
    {
        return expected.isEmpty() || expected == "any" || type == expected
            || ((expected == "integer" || expected == "number") && (type == "integer" || type == "number"));
    };

    if (compatible ("boolean"))
    {
        found.add ("true", "value", "boolean");
        found.add ("false", "value", "boolean");
    }

    if (expected == "string")
        found.add ("\"\"", "value", "string");
    else if (expected == "color")
        found.add ("#ffffff", "color", "color");
    else if (expected == "number" || expected == "integer")
        found.add ("0", "value", expected);

    if (drawing)
    {
        found.add ("bounds", "variable", "rectangle");
        found.add ("defaultFont", "variable", "font");
    }

    if (const auto* current = index.findComponentAt (offset))
    {
        found.add ("self", "variable", elementType (*current));

        if (const auto* info = resolveType (sources, elementType (*current)))
            for (const auto* property : info->getAllProperties())
                if (const auto type = ComponentProperty::getTypeName (property->type); compatible (type))
                    found.add (property->name.toString(), "property", type, property->description);

        if (current->parent != &index.getDocument())
            found.add ("parent", "variable");
    }

    for (const auto* name : { "palette", "colors", "tokens" })
        found.add (name, "variable");

    for (const auto& source : sources)
        for (const auto& symbol : source.index->getSymbols())
            if (symbol.kind == "function")
                found.add (symbol.name, "function", callableLabel (*source.index, symbol));
            else if (symbol.kind == "token" && compatible (symbol.detail))
                found.add (symbol.name, "constant", symbol.detail);

    for (const auto& constant : expressions()["constants"])
        found.add (constant.toString(), "constant");

    for (const auto& function : expressions()["functions"])
        found.add (callName (function.toString()), "function", function.toString());
}

void addValuesOf (Completions& found, const std::vector<YuiToolSource>& sources, const String& property, const YuiToolBlock* inner,
                  const std::vector<const YuiToolBlock*>& chain, const YuiToolModels& models, int offset, bool twoWay)
{
    if (property == "shader")
    {
        addShaders (found, sources, "material");
        return;
    }

    if (property == "drawing" || property == "placeholder" || property == "palette")
    {
        addDeclared (found, sources, property == "palette" ? "palette" : "drawing");
        found.add ("none", "value");
        return;
    }

    if (property == "effect")
    {
        addShaders (found, sources, "fragment");
        found.add ("none", "value");
        return;
    }

    if (property == "initial" && inner != nullptr && inner->getKeyword() == "machine")
    {
        for (const auto& symbol : sources.front().index->getSymbols())
            if (symbol.kind == "state" && symbol.owner->parent == inner)
                found.add (symbol.name, "value", "state");
        return;
    }

    if (property == "cursor" || (property == "mode" && inner != nullptr && inner->getKeyword() == "palette"))
    {
        const Identifier key (property == "mode" ? "paletteMode" : "cursor");
        for (const auto& value : expressions()["enumerations"][key])
            found.add (value.toString(), "value", property);
        return;
    }

    if (property == "animation" || property == "transition")
    {
        for (const auto* name : { "none", "linear", "easeIn", "easeOut", "easeInOut", "cubicBezier" })
            found.add (name, "value");

        if (property == "animation")
        {
            for (const auto& source : sources)
                for (const auto& symbol : source.index->getSymbols())
                    if (symbol.kind == "keyframes")
                        found.add (symbol.name, "value", "@keyframes");

            found.add ("infinite", "value");
            for (const auto* key : { "animationDirection", "animationFillMode" })
                for (const auto& value : expressions()["enumerations"][Identifier (key)])
                    found.add (value.toString(), "value");
        }
        else
        {
            for (const auto& name : StyleSheet::getDeclarationNames())
                found.add (name, "property");
        }

        return;
    }

    if (property == "class")
    {
        for (const auto& source : sources)
            for (const auto& symbol : source.index->getSymbols())
                if (symbol.kind == "class")
                    found.add (symbol.name, "value", "style class");

        return;
    }

    if (property == "id" || property == "fragment" || property == "material")
        return;

    if (property == "fill" || property == "stroke")
        found.add ("none", "value");

    if (property == "fillPattern" || property == "strokePattern" || property == "markerStart" || property == "markerMid" || property == "markerEnd")
    {
        const auto kind = property.startsWith ("marker") ? "marker" : "pattern";

        for (const auto& symbol : sources.front().index->getSymbols())
            if (symbol.kind == kind && offset >= symbol.scopeStart && offset <= symbol.scopeEnd)
                found.add (symbol.name, "value", kind);

        return;
    }

    if (property.isEmpty() || property.containsAnyOf (" \t\n("))
    {
        addExpressions (found, sources, models, offset, chain, {}, twoWay);
        return;
    }

    const auto type = inner != nullptr ? elementType (*inner) : String();
    const auto expected = propertyType (sources, type, property);

    const auto* info = resolveType (sources, type);
    if (info != nullptr)
    {
        if (const auto* candidate = info->findProperty (Identifier (property)))
            for (const auto& value : candidate->getQualifiedEnumValues())
                found.add (value, "value", property);

    }
    else
    {
        const auto key = property == "mode" && inner != nullptr ? (inner->getKeyword() == "mask" ? String ("maskMode") : String ("blend")) : property;
        for (const auto& value : expressions()["enumerations"][Identifier (key)])
            found.add (value.toString(), "value", property);
    }

    if ((info != nullptr && info->findSignal (Identifier (property)) != nullptr)
        || property == "onEnter" || property == "onExit" || property == "onTransition")
        for (const auto* call : { "action", "set", "send", "emit", "edit", "take", "pass", "drag", "startDrag", "if" })
            found.add (call, "keyword");

    addExpressions (found, sources, models, offset, chain, expected, twoWay);
}

// What an element of a drawing holds, with the properties it takes
void addDrawingStatements (Completions& found, const std::vector<YuiToolSource>& sources, const YuiToolBlock& inner)
{
    static const StringArray declaring { "property", "let", "repeat", "use", "drawing", "pattern", "marker" };

    const auto topic = describeYuiToolSchemaTopic ("drawing");
    const auto keyword = inner.getKeyword();
    const auto* elements = topic["elements"].getArray();

    if (elements == nullptr)
        return;

    const auto addAll = [&found] (const var& names, const char* kind)
    {
        if (const auto* listed = names.getArray())
            for (const auto& name : *listed)
                found.add (name.toString().upToFirstOccurrenceOf ("=", false, false), kind != nullptr ? kind : (declaring.contains (name.toString()) ? "keyword" : "element"));
    };

    // A text is described twice, for the two ways it is placed
    for (const auto& element : *elements)
        if (element["type"].toString() == keyword)
            addAll (element["holds"], nullptr);

    for (const auto& element : *elements)
    {
        if (element["type"].toString() != keyword)
            continue;

        // A property of the geometry with a default is told with it, as `angle=0`
        addAll (element["geometry"], "property");
        addAll (element["properties"], "property");

        if (element["role"].toString() == "shape")
            addAll (topic["shapePaint"], "property");
    }

    // A drawing that is used also takes the properties it declares, and so does a shader, used when no drawing has its name
    if (keyword == "use")
    {
        const auto name = inner.header.fromFirstOccurrenceOf ("use", false, false).trim();
        const auto* used = findDeclared (sources, "drawing", name);

        if (used == nullptr)
            used = findDeclared (sources, "shader", name);

        if (used != nullptr)
            for (const auto& member : used->members)
                found.add (member.name, "property", member.detail);
    }
}

// The properties of the drawing and of the shader a block picks: with `drawing` or `placeholder` the one painting it,
// with `effect` the shader run over it, and with `shader` the one a material is drawn by
void addPickedMembers (Completions& found, const std::vector<YuiToolSource>& sources, const YuiToolBlock& block)
{
    for (const auto& statement : block.statements)
    {
        const auto name = statement.text.upToFirstOccurrenceOf (":", false, false).trim();

        if (name != "drawing" && name != "placeholder" && name != "effect" && name != "shader")
            continue;

        const auto isDrawing = name == "drawing" || name == "placeholder";

        if (const auto* picked = findDeclared (sources, isDrawing ? "drawing" : "shader", findValue (*sources.front().index, statement)))
            for (const auto& member : picked->members)
                found.add (member.name, "property", member.detail);
    }
}

// What can be written where a statement starts, which depends on what it is written in
void addStatements (Completions& found, const std::vector<YuiToolSource>& sources, const std::vector<const YuiToolBlock*>& chain)
{
    if (chain.empty())
    {
        for (const auto* keyword : { "import", "tokens", "function", "palette", "drawing", "shader", "component", "machine", "style" })
            found.add (keyword, "keyword");

        addTypes (found, sources);
        return;
    }

    const auto& top = *chain.front();
    const auto& inner = *chain.back();
    const auto topKeyword = top.getKeyword();

    if (topKeyword == "machine")
    {
        const auto kind = inner.getKeyword();
        if (kind == "machine")
            for (const auto* name : { "initial", "value", "state" })
                found.add (name, "keyword");
        if (kind == "state")
            for (const auto* name : { "value", "onEnter", "onExit", "transition" })
                found.add (name, "keyword");
        if (kind == "transition")
            for (const auto* name : { "event", "when", "after", "finished", "onTransition" })
                found.add (name, "property");
        return;
    }

    // A drawing, of the document or of its stylesheet
    if (topKeyword == "drawing" || (top.header == "style" && chain.size() > 1 && chain[1]->getKeyword() == "drawing"))
    {
        addDrawingStatements (found, sources, inner);
        return;
    }

    if (top.header == "tokens")
        return;

    // A shader names the file it is made from, and declares what it takes
    if (topKeyword == "shader")
    {
        found.add ("fragment", "property");
        found.add ("material", "property");
        found.add ("property", "keyword");
        return;
    }

    if (topKeyword == "palette")
    {
        found.add ("mode", "property");
        found.add ("colors", "property");

        for (const auto& role : ThemePalette::getRoleNames())
            found.add (role, "property");

        return;
    }

    if (top.header == "style" && &inner == &top)
    {
        for (const auto* keyword : { "drawing", "palette", "property", "@keyframes" })
            found.add (keyword, "keyword");

        addTypes (found, sources);
        return;
    }

    if (top.header == "style")
    {
        // A rule sets what styles take, the properties of the drawing and of the shader it picks and those of the type it selects
        for (const auto& name : StyleSheet::getDeclarationNames())
            found.add (name, "property");

        addPickedMembers (found, sources, inner);
        addTypeMembers (found, sources, findTypeName (inner));
        return;
    }

    // A component of the interface, or of a component declared, where what repeats it stands for the one it is in
    const auto* element = &inner;

    for (auto block = chain.rbegin(); block != chain.rend(); ++block)
    {
        if (! isPassedThrough (**block))
        {
            element = *block;
            break;
        }
    }

    if (element == &top && topKeyword == "component")
    {
        found.add ("property", "keyword");
        found.add ("signal", "keyword");
    }

    for (const auto* keyword : { "repeat", "if" })
        found.add (keyword, "keyword");

    // The body of a component declared tells where the children of its uses go
    if (topKeyword == "component")
        found.add ("children", "keyword");

    addTypes (found, sources);
    addTypeMembers (found, sources, findTypeName (*element));
    addPickedMembers (found, sources, *element);
}

// What can be written at a place of a file: what it is depends on what is written before it on its line
var complete (const std::vector<YuiToolSource>& sources, int offset, const YuiToolModels& models)
{
    const auto& index = *sources.front().index;
    const auto chain = index.findBlocksAt (offset);
    const auto* inner = chain.empty() ? nullptr : chain.back();
    const auto lineStart = index.getLineStart (offset);
    Completions found;

    if (index.isInComment (offset))
        return found.toJson();

    // Quotes survive the index's masking, including an unmatched one in a partial import.
    int quote = -1;

    for (auto position = lineStart; position < offset; ++position)
        if (const auto c = index.getCodeAt (position); c == '"' || c == '\'')
            quote = quote < 0 ? position : -1;

    auto boundary = offset;

    while (boundary > 0)
    {
        const auto c = index.getCodeAt (boundary - 1);

        if (c == ';' || c == '{' || c == '}')
            break;

        --boundary;
    }

    if (quote >= 0)
    {
        const auto head = index.getCode (boundary, quote).trim();

        if (chain.empty() && head == "import")
            return var::object ({ { "items", var (Array<var>()) }, { "importPrefix", index.getText (quote + 1, offset) } });

        if (head.endsWithChar (':') && head.dropLastCharacters (1).trimEnd() == "shader")
            addShaders (found, sources, "material");

        return found.toJson();
    }

    // The name being typed, and what is written before it
    auto typed = offset;

    while (typed > lineStart && YuiToolIndex::isPartOfName (index.getCodeAt (typed - 1)))
        --typed;

    const auto before = index.getCode (lineStart, typed);
    const auto written = before.trimEnd();

    if (inner != nullptr && inner->header == "style" && (before.endsWithChar ('#') || before.endsWithChar ('.')))
    {
        const auto kind = before.endsWithChar ('#') ? "id" : "class";

        for (const auto& source : sources)
            for (const auto& symbol : source.index->getSymbols())
                if (symbol.kind == kind)
                    found.add (symbol.name, "value", symbol.detail);

        return found.toJson();
    }

    // What follows a dot is a member of what is before it
    if (before.endsWithChar ('.') && ! CharacterFunctions::isDigit (index.getCodeAt (typed)))
    {
        if (inner != nullptr && inner->getKeyword() == "transition" && index.getCode (boundary, typed).trimStart().startsWith ("finished"))
        {
            for (const auto& source : sources)
                for (const auto& symbol : source.index->getSymbols())
                    if (symbol.kind == "keyframes")
                        found.add (symbol.name, "value", "@keyframes");
            return found.toJson();
        }

        int start = 0;
        const auto owner = index.findNameAt (typed - 1, start);

        if (owner.isNotEmpty() && ! addEventFields (found, sources, chain, owner, start))
            addMembersOf (found, sources, owner, start, models);

        return found.toJson();
    }

    // A colon in a selector starts a pseudo class, which is made of letters and dashes
    auto pseudo = offset;

    while (pseudo > lineStart && (CharacterFunctions::isLetter (index.getCodeAt (pseudo - 1)) || index.getCodeAt (pseudo - 1) == '-'))
        --pseudo;

    if (inner != nullptr && inner->header == "style" && index.getCodeAt (pseudo - 1) == ':' && ! index.getCode (lineStart, offset).containsChar (';'))
    {
        for (const auto& name : StyleSelector::getPseudoClassNames())
            found.add (name, "value");

        for (const auto* info : ComponentTypeRegistry::getInstance().getRegisteredTypes())
            for (const auto& property : info->getOwnProperties())
                if (property.isState)
                    found.add (property.name.toString(), "value");

        return found.toJson();
    }

    const auto statement = index.getCode (boundary, typed).trim();

    if (statement.endsWithChar ('(') && statement.dropLastCharacters (1).trimEnd().endsWith (".moveFocus"))
    {
        for (const auto& value : expressions()["enumerations"]["focusMove"])
            found.add (value.toString(), "value", "FocusMove");
        return found.toJson();
    }

    if (statement == "transition" && inner != nullptr && inner->getKeyword() == "state")
    {
        for (const auto& symbol : index.getSymbols())
            if (symbol.kind == "state" && symbol.owner->parent == inner->parent)
                found.add (symbol.name, "value", "state");
        return found.toJson();
    }

    // The drawing or the shader an element uses, the drawings a drawing declares for itself first
    if (statement == "use" && written != before)
    {
        if (! chain.empty())
            for (const auto& block : chain.front()->blocks)
                if (block->getKeyword() == "drawing")
                    found.add (block->header.fromFirstOccurrenceOf ("drawing", false, false).trim(), "drawing");

        addDeclared (found, sources, "drawing");
        addShaders (found, sources, "fragment");
        return found.toJson();
    }

    const auto colon = statement.indexOfChar (':');
    const auto binding = statement.indexOf ("<=>");
    const auto separator = binding >= 0 ? binding : colon;

    if (separator >= 0)
    {
        const auto property = statement.substring (0, separator).trimEnd();
        const auto value = statement.substring (separator + (binding >= 0 ? 3 : 1)).trimStart();

        if (CharacterFunctions::isDigit (index.getCodeAt (typed)) && typed < offset)
        {
            for (const auto* unit : { "ms", "s" })
                found.add (unit, "unit", "time");

            if (property != "animation" && property != "transition" && property != "after")
                for (const auto* unit : { "deg", "rad", "px", "%" })
                    found.add (unit, "unit");
        }
        else if (property.startsWith ("property ") && ! property.startsWith ("property alias ") && value.isEmpty() && binding < 0)
        {
            for (const auto& type : ComponentProperty::getDeclaredTypeNames())
                found.add (type, "type");
        }
        else if (value.isEmpty() || property == "transition" || property == "animation")
        {
            addValuesOf (found, sources, property, inner, chain, models, offset, binding >= 0);
        }
        else
        {
            addExpressions (found, sources, models, offset, chain, {}, false);
        }

        return found.toJson();
    }

    // A statement, which a line, a brace or a semicolon is followed by, and not in what a handler does
    const auto startsStatement = written.isEmpty() || written.endsWithChar ('{') || written.endsWithChar (';');

    // The block the statement is one of, past the conditions it is written in: a handler, or an element
    const auto* owner = inner;

    for (auto block = chain.rbegin(); block != chain.rend(); ++block)
    {
        owner = *block;

        if (! isPassedThrough (**block))
            break;
    }

    const auto isInHandler = owner != nullptr && isValueBlock (*owner);

    if (startsStatement && ! isInHandler)
        addStatements (found, sources, chain);

    // What a handler does is a list of calls, each run or not by a condition
    if (startsStatement && isInHandler)
        for (const auto* call : { "action", "set", "send", "emit", "edit", "take", "pass", "drag", "startDrag", "if", "else" })
            found.add (call, "keyword");

    if (! startsStatement && (statement.containsChar ('(') || statement.containsChar ('=')))
        addExpressions (found, sources, models, offset, chain, {}, false);

    return found.toJson();
}

//==============================================================================
var tellPlace (const YuiToolSource& source, int offset)
{
    const auto place = source.index->getPlace (offset);

    return var::object ({ { "file", source.file.getFullPathName() }, { "line", place.line }, { "column", place.column } });
}

// Where what is named at a place of a file is declared, nothing when it is not
var findDefinition (const std::vector<YuiToolSource>& sources, int offset)
{
    const auto& main = sources.front();
    const auto& index = *main.index;

    // An import is the file it names
    for (const auto& imported : index.getImports())
    {
        if (offset < imported.start || offset > imported.end)
            continue;

        for (const auto& base : sources)
            if (&base == &main || base.isRoot)
                for (const auto& source : sources)
                    if (source.file == base.file.getParentDirectory().getChildFile (imported.path))
                        return tellPlace (source, 0);

        return makeNothing();
    }

    const auto bindings = resolveYuiToolSymbols (sources);
    const YuiToolBinding* target = nullptr;

    for (const auto& binding : bindings)
    {
        for (const auto& use : binding.references)
        {
            if (use.source != &main || offset < use.offset || offset > use.offset + binding.symbol->name.length())
                continue;

            if (target != nullptr && target != &binding)
                return makeNothing();

            target = &binding;
        }
    }

    return target != nullptr ? tellPlace (*target->source, target->symbol->offset) : makeNothing();
}

// A shader as it is declared, the defaults of its properties left out: the file it is made from and what it takes
String describeShader (const YuiToolIndex& index, const YuiToolDeclaration& shader)
{
    String code;
    code << "shader " << shader.name << " {";

    if (const auto file = findShaderFile (index, shader); file.isNotEmpty())
        code << "\n    " << file << ";";

    for (const auto& member : shader.members)
        code << "\n    property " << member.name << ": " << member.detail << ";";

    return code + "\n}";
}

StringArray callLabels (const std::vector<YuiToolSource>& sources, const String& name, int start, String* documentation = nullptr)
{
    const auto& index = *sources.front().index;
    const auto qualified = index.getCodeAt (start - 1) == '.';
    int receiver = 0;
    const auto owner = qualified ? index.findNameAt (start - 1, receiver) : String();
    const auto type = qualified ? receiverType (index, owner, receiver) : String();
    StringArray labels;

    for (const auto& source : sources)
        for (const auto& symbol : source.index->getSymbols())
            if (symbol.name == name && ((! qualified && symbol.kind == "function")
                                        || (qualified && symbol.kind == "signal" && symbol.owner != nullptr && elementType (*symbol.owner) == type)))
            {
                labels.addIfNotAlreadyThere (callableLabel (*source.index, symbol));

                if (documentation != nullptr)
                    *documentation = source.index->getText (symbol.start, symbol.end);
            }

    // A document function shadows the expression library's overloads.
    if (! labels.isEmpty())
        return labels;

    const auto* candidates = qualified ? expressionMembers (sources, owner, receiver) : expressions()["functions"].getArray();

    if (candidates != nullptr)
        for (const auto& candidate : *candidates)
            if (const auto label = candidate.toString(); callName (label) == name)
                labels.addIfNotAlreadyThere (label);

    if (type.isNotEmpty())
        for (const String label : { "focus ()", "moveFocus (FocusMove)" })
            if (callName (label) == name)
                labels.add (label);

    if (type == "PageSlot")
        for (const String label : { "push (path)", "replace (path)", "pop ()", "close ()", "retry ()" })
            if (callName (label) == name)
                labels.add (label);

    if (! qualified || type.isNotEmpty())
        for (const String label : { "action (name, arguments...)", "set (property, value)", "send (machine, event)", "emit (event)", "emit (event, value)", "edit (property)", "edit (property, shown, parsed)",
                                    "drag (property, value)", "startDrag (type, data)", "take ()", "pass ()", "cubicBezier (x1, y1, x2, y2)" })
            if ((! qualified || name == "edit") && callName (label) == name)
                labels.add (label);

    return labels;
}

var signature (const std::vector<YuiToolSource>& sources, int offset)
{
    const auto& index = *sources.front().index;
    Array<var> signatures;
    int active = 0;
    int depth = 0;

    // The index has already masked strings and comments. Count only commas belonging to this call.
    for (auto position = offset - 1; position >= 0; --position)
    {
        const auto c = index.getCodeAt (position);

        if (c == ';' || c == '{' || c == '}')
            break;

        if (c == ')' || c == ']')
            ++depth;
        else if (c == ',' && depth == 0)
            ++active;
        else if (c == '(' || c == '[')
        {
            if (depth > 0)
            {
                --depth;
                continue;
            }

            auto end = position;

            while (end > 0 && CharacterFunctions::isWhitespace (index.getCodeAt (end - 1)))
                --end;

            int start = 0;
            const auto name = index.findNameAt (end, start);

            if (c == '[' || name.isEmpty())
            {
                active = 0;
                continue;
            }

            String documentation;

            for (const auto& label : callLabels (sources, name, start, &documentation))
            {
                if (! label.containsChar ('('))
                    continue;

                const auto arguments = label.fromFirstOccurrenceOf ("(", false, false).upToFirstOccurrenceOf (")", false, false);
                auto parameters = StringArray::fromTokens (arguments, ",", "");
                parameters.trim();
                parameters.removeEmptyStrings();
                signatures.add (var::object ({ { "label", label }, { "parameters", var (parameters) }, { "documentation", documentation } }));
            }

            break;
        }
    }

    return var::object ({ { "signatures", var (signatures) }, { "activeParameter", signatures.isEmpty() ? 0 : active } });
}

var describeHover (const std::vector<YuiToolSource>& sources, int offset, const YuiToolModels& models)
{
    const auto& index = *sources.front().index;
    int start = 0;
    auto name = index.findNameAt (offset, start);

    // The shader of a material still loads named in a string
    if (name.isEmpty())
        name = findShaderNamedAt (index, offset, start);

    if (name.isEmpty())
        return makeNothing();

    const auto range = describeRange (index, start, start + name.length());
    const auto describe = [&] (const String& code) { return var::object ({ { "code", code }, { "range", range } }); };

    const auto bindings = resolveYuiToolSymbols (sources);
    const YuiToolBinding* target = nullptr;

    for (const auto& binding : bindings)
    {
        const auto& symbol = *binding.symbol;

        if (symbol.name != name || symbol.kind == "shader")
            continue;

        const auto declaration = binding.source == &sources.front() && symbol.offset == start;

        if (! declaration && ! std::any_of (binding.references.begin(), binding.references.end(), [&] (const auto& use)
        {
            return use.source == &sources.front() && use.offset == start;
        }))
            continue;

        if (target != nullptr || (declaration && symbol.kind == "id"))
            return makeNothing();

        target = &binding;
    }

    if (target != nullptr)
    {
        const auto& symbol = *target->symbol;

        if (symbol.kind == "id")
            return describe (name + ": " + symbol.detail);

        if (symbol.kind == "parameter")
            return describe ("parameter " + name);

        const auto end = symbol.owner != nullptr && symbol.owner->open >= 0 && symbol.start == symbol.owner->start ? symbol.owner->open : symbol.end;
        return describe (target->source->index->getText (symbol.start, end).trim());
    }

    const auto qualified = index.getCodeAt (start - 1) == '.';
    auto next = start + name.length();

    while (CharacterFunctions::isWhitespace (index.getCodeAt (next)))
        ++next;

    if (qualified || index.getCodeAt (next) == '(')
        if (const auto labels = callLabels (sources, name, start); ! labels.isEmpty())
            return describe (labels.joinIntoString ("\n"));

    const auto lineStart = index.getLineStart (start);
    auto lead = start;

    while (lead > lineStart && CharacterFunctions::isWhitespace (index.getCodeAt (lead - 1)))
        --lead;

    if (const auto opener = index.getCodeAt (lead - 1); ! qualified && lead > lineStart && opener != '{' && opener != ';')
    {
        // A shader is told where it is named: where it is declared, and where an effect, a `use` or a material takes it
        const YuiToolSource* owner = nullptr;
        const auto* shader = findDeclared (sources, "shader", name, &owner);

        if (shader != nullptr)
            return describe (describeShader (*owner->index, *shader));
    }

    // A type that describes itself is told where a component of it starts
    if (const auto headed = index.findBlocksAt (start, true); ! headed.empty() && headed.back()->start == start)
        if (const auto* type = ComponentTypeRegistry::getInstance().findType (Identifier (name)); type != nullptr && type->getDescription().isNotEmpty())
            return var::object ({ { "code", name }, { "text", type->getDescription() }, { "range", describeRange (index, start, start + name.length()) } });

    const auto chain = index.findBlocksAt (start);
    const YuiToolBlock* element = nullptr;

    for (auto block = chain.rbegin(); block != chain.rend() && element == nullptr; ++block)
        if (! isPassedThrough (**block) && ! isValueBlock (**block))
            element = *block;

    int receiver = 0;
    const auto owner = qualified ? index.findNameAt (start - 1, receiver) : String();
    const auto type = qualified ? receiverType (index, owner, receiver) : (element != nullptr ? elementType (*element) : String());
    const auto* info = resolveType (sources, type);

    if (qualified && info == nullptr && owner.isNotEmpty())
    {
        Completions fields;

        if (! addEventFields (fields, sources, chain, owner, receiver))
            addMembersOf (fields, sources, owner, receiver, models);

        if (const auto detail = fields.detailOf (name); detail.isNotEmpty())
            return describe (name + ": " + detail);
    }

    if (info == nullptr)
        return makeNothing();

    const auto described = describeYuiToolComponentType (*info, true);

    const auto tell = [&range] (const String& code, const var& member)
    {
        auto* told = new DynamicObject();
        told->setProperty ("code", code);

        if (const auto description = member["description"].toString(); description.isNotEmpty())
            told->setProperty ("text", description);

        if (member.hasProperty ("values"))
            told->setProperty ("values", member["values"]);

        told->setProperty ("range", range);

        return var (told);
    };

    for (const auto& property : *described["properties"].getArray())
        if (property["name"].toString() == name)
            return tell (name + ": " + property["type"].toString(), property);

    for (const auto& signal : *described["signals"].getArray())
        if (signal["name"].toString() == name)
            return tell ("signal " + describeSignature (signal), signal);

    return makeNothing();
}

} // namespace

//==============================================================================

int runYuiOutlineCommand (int argc, char** argv)
{
    Asked asked;

    if (const auto read = readAsked (argc, argv, false, asked); read.failed())
        return refuseYuiToolCommand (read);

    registerYuiComponentTypes();

    return answer (describeOutline (asked.sources));
}

int runYuiSymbolsCommand (int argc, char** argv)
{
    Asked asked;

    if (const auto read = readAsked (argc, argv, false, asked); read.failed())
        return refuseYuiToolCommand (read);

    registerYuiComponentTypes();

    Array<var> symbols;
    StringArray files;
    std::set<String> reserved;
    bool complete = true;

    for (const auto* type : ComponentTypeRegistry::getInstance().getRegisteredTypes())
        reserved.insert (type->getTypeName().toString());

    for (const auto& source : asked.sources)
    {
        files.add (source.file.getFullPathName());
        complete = complete && source.importsComplete && source.index->isComplete();

        const auto& index = *source.index;

        for (int position = 0; position < index.getLength(); ++position)
        {
            if (! YuiToolIndex::isPartOfName (index.getCodeAt (position)))
                continue;

            const auto start = position;

            while (YuiToolIndex::isPartOfName (index.getCodeAt (position)))
                ++position;

            if (! CharacterFunctions::isDigit (index.getCodeAt (start)))
                reserved.insert (index.getCode (start, position));
        }
    }

    for (const auto& binding : resolveYuiToolSymbols (asked.sources))
    {
        const auto& index = *binding.source->index;
        const auto& symbol = *binding.symbol;
        const auto length = symbol.name.length();
        Array<var> references;

        for (const auto& use : binding.references)
            references.add (var::object ({ { "file", use.source->file.getFullPathName() },
                                           { "range", describeRange (*use.source->index, use.offset, use.offset + length) } }));

        symbols.add (var::object ({ { "file", binding.source->file.getFullPathName() },
                                    { "name", symbol.name },
                                    { "kind", symbol.kind },
                                    { "range", describeRange (index, symbol.start, symbol.end) },
                                    { "selection", describeRange (index, symbol.offset, symbol.offset + length) },
                                    { "references", var (references) },
                                    { "renamable", complete && binding.renamable } }));
    }

    StringArray reservedNames;

    for (const auto& name : reserved)
        reservedNames.add (name);

    return answer (var::object ({ { "files", var (files) }, { "symbols", var (symbols) }, { "complete", complete }, { "reservedNames", var (reservedNames) } }));
}

int runYuiCompleteCommand (int argc, char** argv)
{
    Asked asked;

    if (const auto read = readAsked (argc, argv, true, asked); read.failed())
        return refuseYuiToolCommand (read);

    registerYuiComponentTypes();

    return answer (complete (asked.sources, asked.sources.front().index->getOffset (asked.place), asked.models));
}

int runYuiDefinitionCommand (int argc, char** argv)
{
    Asked asked;

    if (const auto read = readAsked (argc, argv, true, asked); read.failed())
        return refuseYuiToolCommand (read);

    registerYuiComponentTypes();

    return answer (findDefinition (asked.sources, asked.sources.front().index->getOffset (asked.place)));
}

int runYuiHoverCommand (int argc, char** argv)
{
    Asked asked;

    if (const auto read = readAsked (argc, argv, true, asked); read.failed())
        return refuseYuiToolCommand (read);

    registerYuiComponentTypes();

    return answer (describeHover (asked.sources, asked.sources.front().index->getOffset (asked.place), asked.models));
}

int runYuiSignatureCommand (int argc, char** argv)
{
    Asked asked;

    if (const auto read = readAsked (argc, argv, true, asked); read.failed())
        return refuseYuiToolCommand (read);

    registerYuiComponentTypes();

    return answer (signature (asked.sources, asked.sources.front().index->getOffset (asked.place)));
}
