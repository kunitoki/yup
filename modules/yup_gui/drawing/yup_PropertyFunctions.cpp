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

const Identifier propertyFunctionsId ("__functions");

// How many components were given functions: none, most of the time, and then nothing is looked for
std::atomic<int> numComponentsWithFunctions { 0 };

bool isFunctionIdentifier (const String& name)
{
    return name.isNotEmpty()
        && (CharacterFunctions::isLetter (name[0]) || name[0] == '_')
        && name.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
}

} // namespace

//==============================================================================

PropertyFunctions::PropertyFunctions()
    : serial (makeSerial())
{
}

uint64 PropertyFunctions::makeSerial() noexcept
{
    static std::atomic<uint64> lastSerial { 0 };
    return ++lastSerial;
}

PropertyFunctions::~PropertyFunctions() = default;

//==============================================================================

Result PropertyFunctions::add (const String& name, const StringArray& parameters, const String& expression)
{
    if (! isFunctionIdentifier (name))
        return Result::fail ("'" + name + "' is not a name for a function");

    if (functions.contains (name))
        return Result::fail ("The function '" + name + "' is declared more than once");

    for (int i = 0; i < parameters.size(); ++i)
    {
        if (! isFunctionIdentifier (parameters[i]))
            return Result::fail ("'" + parameters[i] + "' is not a name for a parameter of '" + name + "'");

        if (parameters.indexOf (parameters[i]) != i)
            return Result::fail ("The parameter '" + parameters[i] + "' of '" + name + "' is declared more than once");
    }

    int offset = 0;
    auto parsed = Expression::parseExpression (expression, offset);

    if (parsed.failed())
        return Result::fail (name + ": " + parsed.getErrorMessage());

    if (offset != static_cast<int> (expression.getNumBytesAsUTF8()))
        return Result::fail (name + ": unexpected text after the expression");

    names.add (name);
    functions.emplace (name, Function { parameters, parsed.getReference() });

    // What was compiled with the functions as they were is not what they now give
    serial = makeSerial();
    return Result::ok();
}

std::optional<StringArray> PropertyFunctions::getParameters (const String& name) const
{
    const auto found = functions.find (name);
    return found != functions.end() ? std::make_optional (found->second.parameters) : std::nullopt;
}

//==============================================================================

bool PropertyFunctions::mayBeCalledBy (const String& text) const
{
    return std::any_of (names.begin(), names.end(), [&text] (const String& name)
    {
        return text.contains (name);
    });
}

ResultValue<Expression> PropertyFunctions::inlineCalls (const Expression& expression) const
{
    StringArray calling;
    String error;

    auto inlined = expand (expression, calling, error);

    if (error.isNotEmpty())
        return makeResultValueFail (error);

    return makeResultValueOk (std::move (inlined));
}

/* Replaces the calls of the functions by what they are made of, which is looked into the same way. `calling` holds
   the functions being replaced on the way down, to tell the one calling itself. */
Expression PropertyFunctions::expand (const Expression& expression, StringArray& calling, String& error) const
{
    return expression.withReplacedCalls ([&] (const Expression& call) -> std::optional<Expression>
    {
        const auto found = functions.find (call.getName());

        if (found == functions.end() || error.isNotEmpty())
            return std::nullopt;

        const auto& function = found->second;

        if (call.getNumInputs() != function.parameters.size())
        {
            error = "'" + call.getName() + "' takes " + String (function.parameters.size())
                  + (function.parameters.size() == 1 ? " argument" : " arguments") + ", not " + String (call.getNumInputs());
            return std::nullopt;
        }

        if (calling.contains (call.getName()))
        {
            error = "The function '" + call.getName() + "' calls itself";
            return std::nullopt;
        }

        calling.add (call.getName());
        const auto body = expand (function.expression, calling, error);
        calling.removeString (call.getName());

        std::vector<Expression> arguments;

        for (int i = 0; i < call.getNumInputs(); ++i)
            arguments.push_back (call.getInput (i));

        return body.withReplacedSymbols (function.parameters, arguments);
    });
}

//==============================================================================

void PropertyFunctions::attachTo (Component& component)
{
    if (! component.hasProperty (propertyFunctionsId))
        ++numComponentsWithFunctions;

    component.setProperty (propertyFunctionsId, var (this));
}

void PropertyFunctions::detachFrom (Component& component)
{
    if (! component.hasProperty (propertyFunctionsId))
        return;

    --numComponentsWithFunctions;
    component.removeProperty (propertyFunctionsId);
}

const Identifier& PropertyFunctions::getPropertyId()
{
    return propertyFunctionsId;
}

PropertyFunctions::Ptr PropertyFunctions::find (const Component& component)
{
    if (numComponentsWithFunctions.load (std::memory_order_relaxed) <= 0)
        return nullptr;

    if (const auto found = findAround (component))
        return found;

    // A menu is shown outside of what it was opened from, whose stylesheet styles it: the functions are there
    for (const auto* holder = std::addressof (component); holder != nullptr; holder = holder->getParentComponent())
        if (const auto* menu = dynamic_cast<const PopupMenu*> (holder))
            if (const auto* styledBy = menu->getStyleRoot())
                return findAround (*styledBy);

    return nullptr;
}

PropertyFunctions::Ptr PropertyFunctions::findAround (const Component& component)
{
    for (const auto* holder = std::addressof (component); holder != nullptr; holder = holder->getParentComponent())
        if (holder->hasProperty (propertyFunctionsId))
            return dynamic_cast<PropertyFunctions*> (holder->getProperty (propertyFunctionsId).getObject());

    return nullptr;
}

} // namespace yup
