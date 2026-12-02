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

//==============================================================================
/**
    Sends a component and what it holds the pointer events a window would send them.

    A component on no window gets no pointer event, so it can't be clicked or dragged. The
    simulator stands for the pointer of a window showing the component: it finds what is under
    a position, enters and leaves components as it moves, and gives a press to what it is over
    until the release. It is meant for tools showing an interface with no window and for tests.

    @code
    PointerSimulator pointer (panel);

    pointer.click (button.getBounds().getCenter());
    pointer.drag ({ 20.0f, 55.0f }, { 180.0f, 55.0f });
    @endcode

    Positions are in the coordinates of the component given to the constructor. Keyboard focus
    and popups need a window: a click gives no focus, and a menu it asks for does not open.

    @see Component::setHovered, Component::setPressed

    @tags{UI}
*/
class YUP_API PointerSimulator
{
public:
    //==============================================================================
    /** Creates a simulator for a component, the one a window would show.

        @param topLevelComponent  The component the events are sent to, with what it holds. It
                                  must be visible, as nothing is under the pointer in a hidden
                                  component, and outlive the simulator.
    */
    explicit PointerSimulator (Component& topLevelComponent);

    /** Releases the button still pressed and takes the pointer out of the component. */
    ~PointerSimulator();

    //==============================================================================
    /** Moves the pointer.

        The component the pointer was over is left and the one it gets over is entered, then the
        move is sent to it. While a button is pressed, the move is a drag of the component pressed.

        @param position  Where the pointer goes.

        @returns The component the move or the drag was sent to, nullptr when there is none.
    */
    Component* moveTo (Point<float> position);

    /** Presses a button where the pointer is.

        @param button     The button to press.
        @param modifiers  The modifier keys held, until the release.

        @returns The component under the pointer, which is pressed until release(), or nullptr.
    */
    Component* press (MouseEvent::Buttons button = MouseEvent::leftButton, KeyModifiers modifiers = {});

    /** Presses one more button while another is pressed, as a second button of a mouse going down.

        It is one more button of the same press, given to the component pressed. With no button
        pressed it is press().

        @param button  The button to press.

        @returns The component pressed, or nullptr.
    */
    Component* pressAlso (MouseEvent::Buttons button);

    /** Releases the buttons pressed.

        @returns The component that was pressed, nullptr when none was or when it is gone.
    */
    Component* release();

    /** Releases one of the buttons pressed: the press ends with the last of them.

        @param button  The button to release.

        @returns The component pressed, nullptr when none is or when it is gone.
    */
    Component* release (MouseEvent::Buttons button);

    /** Takes the pointer out of the component, as when it leaves a window. */
    void leave();

    //==============================================================================
    /** Moves the pointer to a position, then presses and releases a button.

        @param position   Where the button is pressed and released.
        @param button     The button, the left one when not given.
        @param modifiers  The keys held during the click.

        @returns The component clicked, or nullptr.
    */
    Component* click (Point<float> position, MouseEvent::Buttons button = MouseEvent::leftButton, KeyModifiers modifiers = {});

    /** Clicks twice at a position, the second click being a double click.

        @returns The component clicked, or nullptr.
    */
    Component* doubleClick (Point<float> position);

    /** Presses a button at a position, holds it still as long as a long press takes and releases it.

        The time is not waited for: the component pressed is told it went by, which emits its
        `onLongPress` signal. No click follows, as none follows a long press.

        @param position   Where the button is pressed and released.
        @param button     The button, the left one when not given.
        @param modifiers  The keys held during the press.

        @returns The component pressed, or nullptr.
    */
    Component* longPress (Point<float> position, MouseEvent::Buttons button = MouseEvent::leftButton, KeyModifiers modifiers = {});

    /** Presses a button at a position, moves to another in steps and releases it.

        @param from       Where the button is pressed.
        @param to         Where it is released.
        @param numSteps   How many moves are made between the two, at least one.
        @param button     The button, the left one when not given.
        @param modifiers  The keys held during the drag.

        @returns The component dragged, or nullptr.
    */
    Component* drag (Point<float> from, Point<float> to, int numSteps = 8, MouseEvent::Buttons button = MouseEvent::leftButton, KeyModifiers modifiers = {});

    /** Moves the pointer to a position without a move event, as a wheel does, and turns the wheel.

        @param position  Where the pointer is.
        @param delta     How far the wheel turns on each axis.

        @returns The component the wheel was sent to, which passes it on to its parents when it
                 does not use it, or nullptr.
    */
    Component* wheel (Point<float> position, Point<float> delta);

    /** Changes the keys held, as pressing or releasing one does while the pointer stays where it
        is: the next event tells them. A release lets them all go.

        @param newModifiers  The keys held from now on.
    */
    void setModifiers (KeyModifiers newModifiers) noexcept { modifiers = newModifiers; }

    /** Sends a gesture to the component wanting it under where it is, as a window does.

        @param event  The gesture, at a position of the top level component.

        @returns The component the gesture was sent to, or nullptr when none wants it there.
    */
    Component* gesture (const GestureEvent& event);

    //==============================================================================
    /** Returns where the pointer is. */
    Point<float> getPosition() const noexcept { return position; }

    /** Returns the component the pointer is over, or nullptr. */
    Component* getComponentUnderPointer() const noexcept { return underPointer.get(); }

    /** Returns the component pressed, or nullptr while no button is pressed. */
    Component* getPressedComponent() const noexcept { return pressed.get(); }

private:
    MouseEvent makeEvent (Component* source) const;
    void updateComponentUnderPointer();

    Component& topLevel;
    WeakReference<Component> underPointer;
    WeakReference<Component> pressed;
    Point<float> position;
    std::optional<Point<float>> pressPosition;
    std::optional<Time> pressTime;
    MouseEvent::Buttons buttons = MouseEvent::noButtons;
    KeyModifiers modifiers;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PointerSimulator)
};

} // namespace yup
