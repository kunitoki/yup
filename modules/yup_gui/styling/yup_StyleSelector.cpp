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

namespace yup
{

namespace
{

constexpr int specificityOfId = 10000;
constexpr int specificityOfClass = 100;
constexpr int specificityOfType = 1;

bool isNameCharacter (yup_wchar character) noexcept
{
    return CharacterFunctions::isLetterOrDigit (character) || character == '_' || character == '-';
}

String readName (String::CharPointerType& text)
{
    const auto start = text;

    while (isNameCharacter (*text))
        ++text;

    return String (start, text);
}

void skipWhitespace (String::CharPointerType& text, bool& sawWhitespace)
{
    while (CharacterFunctions::isWhitespace (*text))
    {
        sawWhitespace = true;
        ++text;
    }
}

bool isStateProperty (const Component& component, const Identifier& name)
{
    const auto* descriptor = component.getTypeInfo().findProperty (name);
    return descriptor != nullptr && descriptor->isState;
}

int getIndexInParent (const Component& component, const Component& parent)
{
    return parent.getIndexOfChildComponent (const_cast<Component*> (std::addressof (component)));
}

bool isNumber (const String& text)
{
    return text.isNotEmpty() && text.containsOnly ("0123456789.+-eE") && text.containsAnyOf ("0123456789");
}

bool isNumber (const var& value)
{
    return value.isInt() || value.isInt64() || value.isDouble();
}

// A value is compared as a document writes it: a boolean as true or false, and a number by what it is worth, so
// that 1 is 1.0. Their text, "1" for true, still matches.
bool hasAttributeValue (const var& value, const String& expected)
{
    if (value.isVoid())
        return false;

    if (value.isBool() && expected == (static_cast<bool> (value) ? "true" : "false"))
        return true;

    if (isNumber (value) && isNumber (expected))
        return static_cast<double> (value) == expected.getDoubleValue();

    return value.toString() == expected;
}

// The step and the offset of the places `step * n + offset` an `:nth-child()` is given: a number, `odd`, `even`,
// or a multiple of `n` with a number added to it or taken from it
std::optional<std::pair<int, int>> parsePosition (const String& text)
{
    const auto place = text.removeCharacters (" \t").toLowerCase();

    if (place == "odd")
        return std::make_pair (2, 1);

    if (place == "even")
        return std::make_pair (2, 0);

    const auto isInteger = [] (const String& number, bool mayBeSign)
    {
        const auto digits = number.trimCharactersAtStart ("+-");

        return number.length() - digits.length() <= 1
            && digits.containsOnly ("0123456789")
            && (digits.isNotEmpty() || (mayBeSign && number.length() <= 1));
    };

    const auto split = place.indexOfChar ('n');

    if (split < 0)
        return isInteger (place, false) ? std::make_optional (std::make_pair (0, place.getIntValue())) : std::nullopt;

    const auto step = place.substring (0, split);
    const auto offset = place.substring (split + 1);

    if (! isInteger (step, true) || (offset.isNotEmpty() && ! (isInteger (offset, false) && String ("+-").containsChar (offset[0]))))
        return std::nullopt;

    return std::make_pair (step.containsOnly ("+-") ? (step == "-" ? -1 : 1) : step.getIntValue(), offset.getIntValue());
}

} // namespace

//==============================================================================

Span<const StyleSelector::PseudoEntry> StyleSelector::getBuiltinPseudos() noexcept
{
    static constexpr PseudoEntry builtinPseudos[] = {
        { "hover", PseudoKind::hovered, "hovered" },
        { "hovered", PseudoKind::hovered, "hovered" },
        { "pressed", PseudoKind::pressed, "pressed" },
        { "active", PseudoKind::pressed, "pressed" },
        { "focus", PseudoKind::focused, "focused" },
        { "focused", PseudoKind::focused, "focused" },
        { "focus-within", PseudoKind::focusWithin, "focus-within" },
        { "disabled", PseudoKind::disabled, "enabled" },
        { "enabled", PseudoKind::enabled, "enabled" }
    };

    return builtinPseudos;
}

StringArray StyleSelector::getPseudoClassNames()
{
    StringArray names { "root" };

    for (const auto& entry : getBuiltinPseudos())
        names.add (entry.name);

    names.addArray ({ "first-child", "last-child", "only-child", "nth-child", "nth-last-child", "not" });

    return names;
}

ResultValue<StyleSelector> StyleSelector::parse (const String& text)
{
    StyleSelector selector;
    selector.source = text.trim();

    auto position = selector.source.getCharPointer();
    bool sawWhitespace = false;

    skipWhitespace (position, sawWhitespace);

    if (position.isEmpty())
        return makeResultValueFail ("A selector cannot be empty");

    while (! position.isEmpty())
    {
        Compound compound;
        compound.combinatorToPrevious = Combinator::descendant;

        if (! selector.compounds.empty())
        {
            if (*position == ',')
                return makeResultValueFail ("Unexpected ',' in selector '" + selector.source + "'");

            if (*position == '>' || *position == '+' || *position == '~')
            {
                compound.combinatorToPrevious = *position == '>' ? Combinator::child
                                              : *position == '+' ? Combinator::nextSibling
                                                                 : Combinator::laterSibling;
                selector.readsSiblings = selector.readsSiblings || *position != '>';

                ++position;
                skipWhitespace (position, sawWhitespace);
            }
            else if (! sawWhitespace)
            {
                return makeResultValueFail ("Expected a combinator in selector '" + selector.source + "'");
            }
        }

        if (const auto result = selector.parseCompound (position, compound, selector.specificity); result.failed())
            return makeResultValueFail (result.getErrorMessage());

        selector.compounds.push_back (std::move (compound));

        sawWhitespace = false;
        skipWhitespace (position, sawWhitespace);
    }

    return makeResultValueOk (std::move (selector));
}

Result StyleSelector::fail (const String& message) const
{
    return Result::fail (message + " in selector '" + source + "'");
}

/* Reads a compound, up to what is not part of one: a combinator, the comma or the parenthesis ending a `:not()`,
   or the end of the selector. */
Result StyleSelector::parseCompound (String::CharPointerType& position, Compound& compound, int& compoundSpecificity)
{
    bool compoundIsEmpty = true;

    if (*position == '*')
    {
        compound.isUniversal = true;
        compoundIsEmpty = false;
        ++position;
    }
    else if (CharacterFunctions::isLetter (*position) || *position == '_')
    {
        compound.type = Identifier (readName (position));
        compoundSpecificity += specificityOfType;
        compoundIsEmpty = false;
    }

    for (;;)
    {
        if (*position == '.')
        {
            ++position;
            const auto name = readName (position);

            if (name.isEmpty())
                return fail ("Expected a class name");

            compound.classes.add (Identifier (name));
            compoundSpecificity += specificityOfClass;
        }
        else if (*position == '#')
        {
            ++position;
            const auto name = readName (position);

            if (name.isEmpty())
                return fail ("Expected an id");

            compound.id = name;
            compoundSpecificity += specificityOfId;
            referencedProperties.addIfNotAlreadyThere (Identifier ("id"));
        }
        else if (*position == ':')
        {
            ++position;

            if (const auto result = parsePseudoClass (position, compound, compoundSpecificity); result.failed())
                return result;
        }
        else if (*position == '[')
        {
            ++position;

            if (const auto result = parseAttribute (position, compound); result.failed())
                return result;

            compoundSpecificity += specificityOfClass;
        }
        else
        {
            break;
        }

        compoundIsEmpty = false;
    }

    return compoundIsEmpty ? fail ("Unexpected character") : Result::ok();
}

/* Reads what follows the colon of a pseudo-class: a state, a place among the children of the parent, or a `not()`
   with the compounds none of which the component is. */
Result StyleSelector::parsePseudoClass (String::CharPointerType& position, Compound& compound, int& compoundSpecificity)
{
    if (*position == ':')
        return fail ("Pseudo-elements are not supported");

    const auto name = readName (position);

    if (name.isEmpty())
        return fail ("Expected a pseudo-class");

    const bool hasArgument = *position == '(';
    bool ignored = false;

    if (hasArgument)
    {
        ++position;
        skipWhitespace (position, ignored);
    }

    const auto endArgument = [&]
    {
        skipWhitespace (position, ignored);

        if (*position != ')')
            return false;

        ++position;
        return true;
    };

    if (name == "not")
    {
        if (! hasArgument)
            return fail ("Expected '(' after ':not'");

        // It is as specific as the most specific of what it holds
        int mostSpecific = 0;

        for (;;)
        {
            Compound negation;
            int negationSpecificity = 0;

            if (const auto result = parseCompound (position, negation, negationSpecificity); result.failed())
                return result;

            compound.negations.push_back (std::move (negation));
            mostSpecific = jmax (mostSpecific, negationSpecificity);

            skipWhitespace (position, ignored);

            if (*position != ',')
                break;

            ++position;
            skipWhitespace (position, ignored);
        }

        if (! endArgument())
            return fail ("Expected ')' after what ':not' holds, which takes no combinator");

        compoundSpecificity += mostSpecific;
        return Result::ok();
    }

    compoundSpecificity += specificityOfClass;

    if (name == "nth-child" || name == "nth-last-child")
    {
        if (! hasArgument)
            return fail ("Expected '(' after ':" + name + "'");

        const auto start = position;

        while (! position.isEmpty() && *position != ')')
            ++position;

        const auto place = parsePosition (String (start, position));

        if (! place.has_value() || ! endArgument())
            return fail ("Expected a place such as '2', 'odd', 'even' or '2n+1' in ':" + name + "()'");

        compound.positions.push_back ({ place->first, place->second, name == "nth-last-child" });
        readsPositions = true;
        return Result::ok();
    }

    if (hasArgument)
        return fail ("':" + name + "' takes no argument");

    if (name == "root")
    {
        compound.isRoot = true;
        return Result::ok();
    }

    if (name == "first-child" || name == "last-child" || name == "only-child")
    {
        if (name != "last-child")
            compound.positions.push_back ({ 0, 1, false });

        if (name != "first-child")
            compound.positions.push_back ({ 0, 1, true });

        readsPositions = true;
        return Result::ok();
    }

    for (const auto& entry : getBuiltinPseudos())
    {
        if (name == entry.name)
        {
            const Identifier watched (entry.watchedProperty);
            compound.pseudoClasses.push_back ({ entry.kind, watched });
            referencedProperties.addIfNotAlreadyThere (watched);
            return Result::ok();
        }
    }

    const Identifier property (name);
    compound.pseudoClasses.push_back ({ PseudoKind::stateProperty, property });
    referencedProperties.addIfNotAlreadyThere (property);
    return Result::ok();
}

/* Reads what follows the bracket of an attribute: a property and, after an operator, the value it is compared with. */
Result StyleSelector::parseAttribute (String::CharPointerType& position, Compound& compound)
{
    bool ignored = false;
    skipWhitespace (position, ignored);

    const auto name = readName (position);

    if (name.isEmpty())
        return fail ("Expected a property name");

    Attribute attribute;
    attribute.name = Identifier (name);

    skipWhitespace (position, ignored);

    if (*position == '!' || *position == '=' || *position == '<' || *position == '>')
    {
        const auto first = *position;
        ++position;

        const bool hasEquals = first != '=' && *position == '=';

        if (hasEquals)
            ++position;
        else if (first == '!')
            return fail ("Expected '!='");

        attribute.op = first == '=' ? AttributeOperator::equals
                     : first == '!' ? AttributeOperator::notEquals
                     : first == '<' ? (hasEquals ? AttributeOperator::lessOrEqual : AttributeOperator::less)
                                    : (hasEquals ? AttributeOperator::greaterOrEqual : AttributeOperator::greater);

        skipWhitespace (position, ignored);

        if (*position == '"' || *position == '\'')
        {
            const auto quote = *position;
            const auto valueStart = ++position;

            while (! position.isEmpty() && *position != quote)
                ++position;

            attribute.value = String (valueStart, position);

            if (*position != quote)
                return fail ("Unterminated string");

            ++position;
        }
        else
        {
            const auto valueStart = position;

            while (! position.isEmpty() && *position != ']' && ! CharacterFunctions::isWhitespace (*position))
                ++position;

            attribute.value = String (valueStart, position);
        }

        if ((first == '<' || first == '>') && ! isNumber (attribute.value))
            return fail ("Expected a number after '" + String::charToString (first) + (hasEquals ? "='" : "'"));
    }

    skipWhitespace (position, ignored);

    if (*position != ']')
        return fail ("Expected ']'");

    ++position;

    referencedProperties.addIfNotAlreadyThere (attribute.name);
    compound.attributes.push_back (std::move (attribute));
    return Result::ok();
}

ResultValue<std::vector<StyleSelector>> StyleSelector::parseList (const String& text)
{
    const auto trimmed = text.trim();

    if (trimmed.isEmpty())
        return makeResultValueFail ("A selector cannot be empty");

    std::vector<StyleSelector> selectors;
    auto current = trimmed.getCharPointer();
    auto segmentStart = current;
    yup_wchar quote = 0;
    int bracketDepth = 0;

    auto addSegment = [&] (String::CharPointerType segmentEnd) -> Result
    {
        const auto segment = String (segmentStart, segmentEnd).trim();

        if (segment.isEmpty())
            return Result::fail ("Expected a selector in selector list '" + trimmed + "'");

        auto parsed = parse (segment);

        if (parsed.failed())
            return Result::fail (parsed.getErrorMessage());

        selectors.push_back (std::move (parsed.getReference()));
        return Result::ok();
    };

    while (! current.isEmpty())
    {
        const auto ch = *current;

        if (quote != 0)
        {
            if (ch == quote)
                quote = 0;

            ++current;
            continue;
        }

        if (ch == '"' || ch == '\'')
        {
            quote = ch;
        }
        else if (ch == '[' || ch == '(')
        {
            ++bracketDepth;
        }
        else if ((ch == ']' || ch == ')') && bracketDepth > 0)
        {
            --bracketDepth;
        }
        else if (ch == ',' && bracketDepth == 0)
        {
            if (const auto result = addSegment (current); result.failed())
                return makeResultValueFail (result.getErrorMessage());

            ++current;
            segmentStart = current;
            continue;
        }

        ++current;
    }

    if (const auto result = addSegment (current); result.failed())
        return makeResultValueFail (result.getErrorMessage());

    return makeResultValueOk (std::move (selectors));
}

//==============================================================================

bool StyleSelector::Position::matches (const Component& component) const
{
    int place = 1;

    if (const auto* parent = component.getParentComponent())
    {
        const auto index = getIndexInParent (component, *parent);
        place = fromEnd ? parent->getNumChildComponents() - index : index + 1;
    }

    // One of the places step * n + offset, for an n that is not negative
    const auto distance = static_cast<int64> (place) - offset;
    return step == 0 ? distance == 0 : (distance % step == 0 && distance / step >= 0);
}

bool StyleSelector::Compound::matches (const Component& component, const Component* styleRoot) const
{
    if (isRoot && &component != styleRoot)
        return false;

    if (type.isValid() && ! component.getTypeInfo().isSubtypeOf (type))
        return false;

    if (id.isNotEmpty() && component.getComponentID() != id)
        return false;

    for (const auto& styleClass : classes)
        if (! component.hasStyleClass (styleClass))
            return false;

    for (const auto& pseudoClass : pseudoClasses)
    {
        bool state = false;

        switch (pseudoClass.kind)
        {
            case PseudoKind::hovered:       state = component.isHovered(); break;
            case PseudoKind::pressed:       state = component.isPressed(); break;
            case PseudoKind::focused:       state = component.isFocused(); break;
            case PseudoKind::focusWithin:   state = component.hasFocusWithin(); break;
            case PseudoKind::disabled:      state = ! component.isEnabled(); break;
            case PseudoKind::enabled:       state = component.isEnabled(); break;
            case PseudoKind::stateProperty:
                state = isStateProperty (component, pseudoClass.property)
                     && static_cast<bool> (component.getProperty (pseudoClass.property));
                break;
        }

        if (! state)
            return false;
    }

    for (const auto& attribute : attributes)
    {
        if (attribute.op == AttributeOperator::exists)
        {
            if (! component.hasProperty (attribute.name))
                return false;

            continue;
        }

        const auto value = component.findProperty (attribute.name);

        if (attribute.op == AttributeOperator::equals || attribute.op == AttributeOperator::notEquals)
        {
            const auto* property = component.getTypeInfo().findProperty (attribute.name);
            const auto isEnum = property != nullptr && property->type == ComponentProperty::Type::enumeration;
            const auto expected = isEnum ? property->parseEnumValue (attribute.value) : attribute.value;
            if ((isEnum && expected.isEmpty()) || hasAttributeValue (value, expected) != (attribute.op == AttributeOperator::equals))
                return false;

            continue;
        }

        // An order is one of numbers: what is not a number is neither less nor more
        if (! isNumber (value))
            return false;

        const auto number = static_cast<double> (value);
        const auto limit = attribute.value.getDoubleValue();

        const bool holds = attribute.op == AttributeOperator::less ? number < limit
                         : attribute.op == AttributeOperator::lessOrEqual ? number <= limit
                         : attribute.op == AttributeOperator::greater ? number > limit
                                                                      : number >= limit;

        if (! holds)
            return false;
    }

    for (const auto& position : positions)
        if (! position.matches (component))
            return false;

    for (const auto& negation : negations)
        if (negation.matches (component, styleRoot))
            return false;

    return true;
}

/* Tells whether the compound reads a property, with what its `:not()` hold: as an attribute, whose value a component
   can take from a parent, or also as an id or a state, which are of the component alone. */
bool StyleSelector::Compound::reads (const Identifier& name, bool attributesOnly) const
{
    static const Identifier idProperty ("id");

    for (const auto& attribute : attributes)
        if (attribute.name == name)
            return true;

    if (! attributesOnly)
    {
        if (id.isNotEmpty() && name == idProperty)
            return true;

        for (const auto& pseudoClass : pseudoClasses)
            if (pseudoClass.property == name)
                return true;
    }

    return std::any_of (negations.begin(), negations.end(), [&] (const Compound& negation)
    {
        return negation.reads (name, attributesOnly);
    });
}

//==============================================================================

bool StyleSelector::matches (const Component& component,
                             const Component* styleRoot,
                             const Component* parentOverride) const
{
    if (compounds.empty())
        return false;

    return matchesFrom (component, static_cast<int> (compounds.size()) - 1, styleRoot, parentOverride);
}

bool StyleSelector::matchesFrom (const Component& component,
                                 int compoundIndex,
                                 const Component* styleRoot,
                                 const Component* parentOverride) const
{
    const auto& compound = compounds[static_cast<size_t> (compoundIndex)];

    if (! compound.matches (component, styleRoot))
        return false;

    if (compoundIndex == 0)
        return true;

    if (&component == styleRoot)
        return false;

    const auto& next = compounds[static_cast<size_t> (compoundIndex)];

    if (next.combinatorToPrevious == Combinator::nextSibling || next.combinatorToPrevious == Combinator::laterSibling)
    {
        // The children before the component, the closest first: the one before it, or any of them
        const auto* siblings = component.getParentComponent();
        const auto last = next.combinatorToPrevious == Combinator::nextSibling ? 1 : std::numeric_limits<int>::max();

        if (siblings == nullptr)
            return false;

        for (int index = getIndexInParent (component, *siblings), step = 1; --index >= 0 && step <= last; ++step)
            if (const auto* sibling = siblings->getChildComponent (index); sibling != nullptr && matchesFrom (*sibling, compoundIndex - 1, styleRoot, parentOverride))
                return true;

        return false;
    }

    auto* parent = parentOverride != nullptr ? parentOverride : component.getParentComponent();

    if (next.combinatorToPrevious == Combinator::child)
        return parent != nullptr && matchesFrom (*parent, compoundIndex - 1, styleRoot, nullptr);

    for (; parent != nullptr; parent = parent->getParentComponent())
    {
        if (matchesFrom (*parent, compoundIndex - 1, styleRoot, nullptr))
            return true;

        if (parent == styleRoot)
            break;
    }

    return false;
}

//==============================================================================

bool StyleSelector::selectsDescendantsBy (const Identifier& name) const
{
    // The value of an attribute is found on the parents of a component that has none of its own. What else a compound
    // reads is of the component alone: it selects what the component holds when a compound for that follows
    for (size_t index = 0; index < compounds.size(); ++index)
    {
        const bool selectsWhatItHolds = index + 1 < compounds.size()
                                     && (compounds[index + 1].combinatorToPrevious == Combinator::descendant
                                         || compounds[index + 1].combinatorToPrevious == Combinator::child);

        if (compounds[index].reads (name, ! selectsWhatItHolds))
            return true;
    }

    return false;
}

bool StyleSelector::selectsSiblingsBy (const Identifier& name) const
{
    for (size_t index = 0; index + 1 < compounds.size(); ++index)
    {
        const auto combinator = compounds[index + 1].combinatorToPrevious;

        if ((combinator == Combinator::nextSibling || combinator == Combinator::laterSibling) && compounds[index].reads (name, false))
            return true;
    }

    return false;
}

String StyleSelector::getSubjectId() const
{
    return compounds.empty() ? String() : compounds.back().id;
}

Array<Identifier> StyleSelector::getSubjectClasses() const
{
    return compounds.empty() ? Array<Identifier>() : compounds.back().classes;
}

Identifier StyleSelector::getSubjectType() const
{
    return compounds.empty() ? Identifier() : compounds.back().type;
}

} // namespace yup
