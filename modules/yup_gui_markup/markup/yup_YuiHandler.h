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


#pragma once

namespace yup
{

//==============================================================================
/** A parsed `.yui` handler: optional argument names, then one statement or a block of statements.

    A statement is a call, or a condition choosing between two statements.

    @code
    onClick: action ("save");
    onClick: set (params.mode, 2);
    onClick: field.focus ();
    onKeyPress: (e) => if (e.key == "down") { take (); panel.moveFocus (FocusMove.next); }
    onDoubleClick: edit (knob.value);
    onValueChanged: (v) => action ("gain", v * 2);
    onPicked: (index, name) => { action ("pick", name); root.onChanged (index); }
    onPress: (e) => if (e.right) { take (); action ("menu"); } else drag (root.value);
    @endcode
*/
struct YuiHandler
{
    /** One call, such as `action ("save", 1)`, `set (params.mode, 2)`, `edit (knob.value)` or `root.onChanged (index)`, with its parsed argument expressions. */
    struct Call
    {
        String target;
        String name;
        std::vector<Expression> arguments;
    };

    /** One statement: a call, or a condition with the statements run when it holds and when it doesn't. */
    struct Statement
    {
        /** The call, for a statement that has no condition. */
        Call call;

        /** The condition of `if (condition) ... else ...`, evaluated each time the handler runs. */
        std::optional<Expression> condition;

        /** The statements run when the condition holds. */
        std::vector<Statement> then;

        /** The statements run when the condition doesn't hold, those after `else`. */
        std::vector<Statement> otherwise;
    };

    /** The names given to the arguments of the signal, by position. */
    StringArray argumentNames;

    /** The statements, run in order. */
    std::vector<Statement> statements;

    /** Parses the text of a handler, the message of a failure carrying no position. */
    static ResultValue<YuiHandler> parse (const String& text);
};

//==============================================================================
/** The named arguments of a handler, exposed as a standalone component so expressions read them by bare name. */
class YuiHandlerArguments final : public Component
{
public:
    YuiHandlerArguments (const StringArray& names, const std::vector<ComponentSignal::Argument>& arguments);

    const ComponentTypeInfo& getDefaultTypeInfo() const override { return *info; }

    /** Sets the values of the arguments the signal was emitted with. */
    void setValues (const Array<var>& newValues) { values = newValues; }

private:
    std::unique_ptr<ComponentTypeInfo> info;
    Array<var> values;
};

//==============================================================================
/** Runs a handler with the new value each time a property of a component changes. */
class YuiPropertyWatcher final : private ComponentListener
{
public:
    YuiPropertyWatcher (Component& component, const Identifier& property, ComponentSignal::Handler handler);
    ~YuiPropertyWatcher() override;

private:
    void componentPropertyChanged (Component& changed, const Identifier& changedProperty) override;

    WeakReference<Component> component;
    Identifier property;
    ComponentSignal::Handler handler;
};

//==============================================================================
/** Drives a property from a formula while a press on a component lasts, as `drag (knob.value, ...)` does in a handler of `onPress`.

    The formula is evaluated at each move of the pointer and its value written to the property. It reads, after
    the values it is made with, `start`, the value the property had when the press began, `dx` and `dy`, how far the
    pointer went since on the screen, and `shift`, `ctrl`, `alt` and `command`, the keys held now. When a key
    changes, the value so far becomes `start` and the distances count from there, so a formula never jumps.
*/
class YuiValueDrag final : private MouseListener
{
public:
    /** The call a drag was started by: the handler it is written in, and which of its `drag` calls it is. */
    struct Origin
    {
        DataTree element;
        Identifier property;
        int index = 0;

        bool operator== (const Origin& other) const noexcept
        {
            return element == other.element && property == other.property && index == other.index;
        }
    };

    /** Starts following the press under way on a component.

        @param pressed      The component pressed, whose drags and release are followed.
        @param target       The component holding the property.
        @param property     The property written.
        @param formula      The value of the property, compiled with the locals.
        @param locals       The names the formula reads: those of the values given here, then `start`, `dx`, `dy`,
                            `shift`, `ctrl`, `alt` and `command`.
        @param localValues  The values of the first names, as the handler starting the drag had them.
        @param origin       The call starting the drag.
    */
    YuiValueDrag (Component& pressed,
                  Component& target,
                  const Identifier& property,
                  std::shared_ptr<PropertyExpression> formula,
                  std::shared_ptr<YuiHandlerArguments> locals,
                  Array<var> localValues,
                  Origin origin);

    ~YuiValueDrag() override;

    /** Returns true once the press is released, or the component pressed is gone. */
    bool isFinished() const noexcept { return finished || pressed == nullptr; }

    /** Lets go of the formula, which is of an interface about to be made again: the drag does nothing
        until resume() gives it the one of the interface made since.
    */
    void suspend();

    /** Returns true between suspend() and resume(). */
    bool isSuspended() const noexcept { return formula == nullptr; }

    /** Returns true if the drag follows a press on a component and was started by a call. */
    bool isFrom (const Component& pressedComponent, const Origin& call) const noexcept;

    /** Goes on from where the drag is, with the formula the same call was compiled to again. */
    void resume (Component& target, std::shared_ptr<PropertyExpression> formula, std::shared_ptr<YuiHandlerArguments> locals);

private:
    void mouseDown (const MouseEvent& event) override;
    void mouseDrag (const MouseEvent& event) override;
    void mouseUp (const MouseEvent& event) override;
    void anchorAt (Point<float> screenPosition, const MouseEvent& event);

    WeakReference<Component> pressed;
    WeakReference<Component> target;
    Identifier property;
    std::shared_ptr<PropertyExpression> formula;
    std::shared_ptr<YuiHandlerArguments> locals;
    Array<var> localValues;
    Origin origin;
    var start;
    Point<float> anchor;
    Point<float> last;
    KeyModifiers modifiers;
    int touchIndex = -1;
    bool isAnchored = false;
    bool finished = false;
};

} // namespace yup
