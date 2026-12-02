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

void skipHandlerTrivia (const char* text, int& offset) noexcept
{
    for (;;)
    {
        const auto c = text[offset];

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            ++offset;
        }
        else if (c == '/' && text[offset + 1] == '/')
        {
            while (text[offset] != 0 && text[offset] != '\n')
                ++offset;
        }
        else if (c == '/' && text[offset + 1] == '*')
        {
            const auto* end = std::strstr (text + offset + 2, "*/");
            if (end == nullptr)
                return;

            offset = static_cast<int> (end - text) + 2;
        }
        else
        {
            return;
        }
    }
}

// Reads the names of `(a, b) =>` at an offset, with comments where the parser takes them: anywhere whitespace goes.
// Returns the offset of what follows the arrow, or nothing when the text does not start that way
std::optional<int> readArgumentNames (const char* text, int offset, StringArray& names)
{
    if (text[offset] != '(')
        return std::nullopt;

    ++offset;

    for (;;)
    {
        skipHandlerTrivia (text, offset);

        const auto nameStart = offset;

        if (CharacterFunctions::isLetter (text[offset]) || text[offset] == '_')
            while (CharacterFunctions::isLetterOrDigit (text[offset]) || text[offset] == '_')
                ++offset;

        if (offset > nameStart)
            names.add (String::fromUTF8 (text + nameStart, offset - nameStart));

        skipHandlerTrivia (text, offset);

        if (text[offset] != ',')
            break;

        ++offset;
    }

    if (text[offset] != ')')
        return std::nullopt;

    ++offset;
    skipHandlerTrivia (text, offset);

    if (text[offset] != '=' || text[offset + 1] != '>')
        return std::nullopt;

    return offset + 2;
}

std::optional<YuiHandler::Call> extractHandlerCall (const Expression& expr, char firstChar)
{
    if (expr.getKind() == Expression::Kind::call && firstChar != '#')
    {
        YuiHandler::Call call;
        call.name = expr.getName();
        call.arguments.reserve (static_cast<std::size_t> (expr.getNumInputs()));

        for (int i = 0; i < expr.getNumInputs(); ++i)
            call.arguments.push_back (expr.getInput (i));

        return call;
    }

    if (expr.getKind() == Expression::Kind::method && expr.getInput (0).getKind() == Expression::Kind::symbol)
    {
        YuiHandler::Call call;
        call.target = expr.getInput (0).getName();
        call.name = expr.getName();
        call.arguments.reserve (static_cast<std::size_t> (expr.getNumInputs() - 1));

        for (int i = 1; i < expr.getNumInputs(); ++i)
            call.arguments.push_back (expr.getInput (i));

        return call;
    }

    return std::nullopt;
}

bool isHandlerKeyword (const char* text, int offset, const char* keyword) noexcept
{
    const auto length = std::strlen (keyword);

    if (std::strncmp (text + offset, keyword, length) != 0)
        return false;

    const auto next = text[offset + static_cast<int> (length)];
    return ! CharacterFunctions::isLetterOrDigit (next) && next != '_';
}

// Reads a statement at an offset, adding what it holds to the statements: a call, the statements of a block,
// or a condition. Returns false when the text is not one, or nests statements deeper than a document may
bool readHandlerStatement (const char* text, int& offset, std::vector<YuiHandler::Statement>& statements, int depth = 0)
{
    if (depth > detail::maxYuiNestingDepth)
        return false;

    skipHandlerTrivia (text, offset);

    if (text[offset] == '{')
    {
        ++offset;

        for (;;)
        {
            skipHandlerTrivia (text, offset);

            while (text[offset] == ';')
            {
                ++offset;
                skipHandlerTrivia (text, offset);
            }

            if (text[offset] == '}')
            {
                ++offset;
                return true;
            }

            if (text[offset] == 0 || ! readHandlerStatement (text, offset, statements, depth + 1))
                return false;
        }
    }

    if (isHandlerKeyword (text, offset, "if"))
    {
        offset += 2;
        skipHandlerTrivia (text, offset);

        if (text[offset] != '(')
            return false;

        ++offset;

        const auto condition = Expression::parseExpression (StringRef (CharPointer_UTF8 (text)), offset);

        if (condition.failed() || text[offset] != ')')
            return false;

        ++offset;

        YuiHandler::Statement statement;
        statement.condition = condition.getReference();

        if (! readHandlerStatement (text, offset, statement.then, depth + 1))
            return false;

        skipHandlerTrivia (text, offset);

        if (isHandlerKeyword (text, offset, "else"))
        {
            offset += 4;

            if (! readHandlerStatement (text, offset, statement.otherwise, depth + 1))
                return false;
        }

        statements.push_back (std::move (statement));
        return true;
    }

    const auto firstChar = text[offset];
    const auto parsed = Expression::parseExpression (StringRef (CharPointer_UTF8 (text)), offset);

    if (parsed.failed())
        return false;

    auto call = extractHandlerCall (parsed.getReference(), firstChar);

    if (! call.has_value())
        return false;

    // A call ends where its statement does: at its `;`, at the end of its block or at the end of the handler
    if (text[offset] == ';')
        ++offset;
    else if (text[offset] != 0 && text[offset] != '}')
        return false;

    statements.push_back ({ .call = std::move (*call) });
    return true;
}

} // namespace

//==============================================================================

ResultValue<YuiHandler> YuiHandler::parse (const String& text)
{
    static const String callExpectedError ("expected a call, like action (\"name\") or root.signal()");

    YuiHandler handler;
    const auto* source = text.toRawUTF8();
    int offset = 0;

    skipHandlerTrivia (source, offset);

    StringArray names;

    if (const auto afterNames = readArgumentNames (source, offset, names))
    {
        for (const auto& name : names)
        {
            if (handler.argumentNames.contains (name))
                return ResultValue<YuiHandler>::fail ("the argument '" + name + "' is named twice");

            handler.argumentNames.add (name);
        }

        offset = *afterNames;
    }

    skipHandlerTrivia (source, offset);

    if (source[offset] == 0 || ! readHandlerStatement (source, offset, handler.statements))
        return ResultValue<YuiHandler>::fail (callExpectedError);

    skipHandlerTrivia (source, offset);

    while (source[offset] == ';')
    {
        ++offset;
        skipHandlerTrivia (source, offset);
    }

    if (source[offset] != 0)
        return ResultValue<YuiHandler>::fail (callExpectedError);

    return ResultValue<YuiHandler>::ok (std::move (handler));
}

//==============================================================================

YuiHandlerArguments::YuiHandlerArguments (const StringArray& names, const std::vector<ComponentSignal::Argument>& arguments)
{
    std::vector<ComponentProperty> properties;
    properties.reserve (static_cast<size_t> (names.size()));

    for (int i = 0; i < names.size(); ++i)
    {
        const auto& argument = arguments[static_cast<size_t> (i)];

        properties.push_back ({
            .name = Identifier (names[i]),
            .type = argument.type,
            .elementType = argument.elementType,
            .getter = [i] (const Component& component)
            {
                const auto& currentValues = static_cast<const YuiHandlerArguments&> (component).values;
                return isPositiveAndBelow (i, currentValues.size()) ? currentValues.getReference (i) : var();
            },
            .isStyleable = false,
            .isInherited = false
        });
    }

    info = std::make_unique<ComponentTypeInfo> (Identifier ("Arguments"), nullptr, std::move (properties));
}

//==============================================================================

YuiPropertyWatcher::YuiPropertyWatcher (Component& componentToWatch, const Identifier& propertyToWatch, ComponentSignal::Handler handlerToRun)
    : component (&componentToWatch)
    , property (propertyToWatch)
    , handler (std::move (handlerToRun))
{
    componentToWatch.addComponentListener (this);
}

YuiPropertyWatcher::~YuiPropertyWatcher()
{
    if (auto* watched = component.get())
        watched->removeComponentListener (this);
}

void YuiPropertyWatcher::componentPropertyChanged (Component& changed, const Identifier& changedProperty)
{
    if (changedProperty == property)
        handler ({ changed.getProperty (property) });
}

//==============================================================================

YuiValueDrag::YuiValueDrag (Component& pressedComponent,
                            Component& targetComponent,
                            const Identifier& propertyToWrite,
                            std::shared_ptr<PropertyExpression> formulaToUse,
                            std::shared_ptr<YuiHandlerArguments> localsToUse,
                            Array<var> localValuesToUse,
                            Origin originToUse)
    : pressed (&pressedComponent)
    , target (&targetComponent)
    , property (propertyToWrite)
    , formula (std::move (formulaToUse))
    , locals (std::move (localsToUse))
    , localValues (std::move (localValuesToUse))
    , origin (std::move (originToUse))
    , start (targetComponent.getProperty (propertyToWrite))
{
    pressedComponent.addMouseListener (this);
}

YuiValueDrag::~YuiValueDrag()
{
    if (auto* followed = pressed.get())
        followed->removeMouseListener (this);
}

void YuiValueDrag::suspend()
{
    formula = nullptr;
    locals = nullptr;
}

bool YuiValueDrag::isFrom (const Component& pressedComponent, const Origin& call) const noexcept
{
    return pressed.get() == &pressedComponent && origin == call;
}

void YuiValueDrag::resume (Component& targetComponent, std::shared_ptr<PropertyExpression> formulaToUse, std::shared_ptr<YuiHandlerArguments> localsToUse)
{
    target = &targetComponent;
    formula = std::move (formulaToUse);
    locals = std::move (localsToUse);
}

void YuiValueDrag::anchorAt (Point<float> screenPosition, const MouseEvent& event)
{
    if (const auto* written = target.get())
        start = written->getProperty (property);

    anchor = screenPosition;
    last = screenPosition;
    modifiers = event.getModifiers();
    touchIndex = event.getTouchIndex();
    isAnchored = true;
}

// The listeners of a press are told of it once its handler is over, which is where the drag starts from
void YuiValueDrag::mouseDown (const MouseEvent& event)
{
    if (! isAnchored)
        anchorAt (event.getScreenPosition(), event);
}

void YuiValueDrag::mouseDrag (const MouseEvent& event)
{
    if (finished || isSuspended())
        return;

    const auto position = event.getScreenPosition();

    if (! isAnchored)
        return anchorAt (position, event);

    if (event.getTouchIndex() != touchIndex)
        return;

    // The drag goes on from the value it reached when a key changes, so what the formula makes of the keys never jumps
    if (event.getModifiers() != modifiers)
        anchorAt (last, event);

    last = position;

    auto* written = target.get();

    if (written == nullptr || ! written->isEnabled())
        return;

    auto values = localValues;
    values.add (start);
    values.add (static_cast<double> (position.getX() - anchor.getX()));
    values.add (static_cast<double> (position.getY() - anchor.getY()));
    values.add (modifiers.isShiftDown());
    values.add (modifiers.isControlDown());
    values.add (modifiers.isAltDown());
    values.add (modifiers.isCommandDown());

    // Held, as the write may have the document built again, which destroys this drag
    const auto heldFormula = formula;
    const auto heldLocals = locals;

    heldLocals->setValues (values);
    written->setProperty (property, heldFormula->evaluate());
}

void YuiValueDrag::mouseUp (const MouseEvent& event)
{
    if (! isAnchored || event.getTouchIndex() == touchIndex)
        finished = true;
}

} // namespace yup
