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
/**
    The signals every component has for the pointer, the gestures, the keys and what is dropped
    on it, with the handlers connected to them.

    Component declares them on its type (see makeSignals), so `.yui` handlers such as
    `onPress: (e) => action ("pressed", e.x, e.y);` connect to any component. A component makes one
    of these for the first handler connected to it, and tells it what it is given before handling
    it itself: a component with no handler only checks a pointer.

    Each signal is emitted with one argument, an object holding what happened (see
    ComponentSignal::Argument::fields). The handler of a signal that can be taken sets `taken` on
    it to have the component skip what it does itself (see ComponentSignal::canBeTaken).

    @see Component, ComponentSignal
*/
class ComponentInputSignals
{
public:
    //==============================================================================
    /** The signals, in the order makeSignals() declares them. */
    enum Signal
    {
        enter,
        exit,
        move,
        press,
        drag,
        release,
        click,
        doubleClick,
        longPress,
        wheel,
        pinch,
        rotate,
        pan,
        swipe,
        keyPress,
        keyRelease,
        dropEnter,
        dropMove,
        dropExit,
        drop,
        dragEnd,
        numSignals
    };

    //==============================================================================
    ComponentInputSignals();
    ~ComponentInputSignals();

    /** Returns the descriptions of the signals, each connecting its handler to the component it is given. */
    static std::vector<ComponentSignal> makeSignals();

    /** Returns the signals of a component, making them when it has none. */
    static ComponentInputSignals& getOrCreate (Component& component);

    /** Returns true if a handler is connected to a signal. */
    bool has (Signal signal) const noexcept { return handlers[signal] != nullptr; }

    //==============================================================================
    /** Emits `enter`, `exit` or `move` for a pointer over the component. */
    void hovered (Signal signal, const MouseEvent& event) const;

    /** Starts a press and emits `press`. Returns whether its handler took the press, which then
        holds for its drags and its release.
    */
    bool pressed (const Component::BailOutChecker& bailOutChecker, const MouseEvent& event);

    /** Emits `drag` for a press under way. Returns whether the press was taken. */
    bool dragged (const MouseEvent& event);

    /** Ends a press: emits `release`, then `click` for one released over the component without
        having moved. Returns whether the press was taken.
    */
    bool released (const Component::BailOutChecker& bailOutChecker, Component& owner, const MouseEvent& event);

    /** Emits `longPress` for a press held still, as its timer does once the delay of a long press
        went by. A press that moved, or that was already held, emits nothing, and neither does one
        of a component with no handler of a long press, which is then clicked.
    */
    void heldStill (int touchIndex);

    /** Emits `doubleClick`. Returns whether its handler took it, which it does unless it passes it on. */
    bool doubleClicked (const MouseEvent& event) const;

    /** Emits `wheel`. Returns whether its handler took it. */
    bool wheeled (const MouseEvent& event, const MouseWheelData& wheelData) const;

    /** Emits `pinch`, `rotate`, `pan` or `swipe` for a gesture of their type. */
    void gestured (const GestureEvent& event) const;

    /** Returns the gestures that have a handler, which the component then wants. */
    GestureType getGestures() const noexcept;

    /** Emits `keyPress` or `keyRelease`. Returns whether its handler took the key. */
    bool keyed (const KeyPress& keys, bool isDown) const;

    //==============================================================================
    /** Tells of a drag the drop handlers take, emitting `dropEnter`, `dropMove`, `dropExit` or `drop`.

        @param owner    The component, whose `dropHovered` state follows the drag.
        @param signal   One of the four drop signals.
        @param details  What is dragged, and where it is in the component.

        @returns Whether a drop was taken by its handler, which it is unless the handler passes it on.
    */
    bool dropped (Component& owner, Signal signal, const DragAndDropSourceDetails& details);

    /** Keeps the presses going on from becoming a click or a long press: the component was hidden or disabled. */
    void cancelPresses() noexcept;

    /** Emits `dragEnd` on the component a drag started from, once the drag is over.

        @param data        What was dragged.
        @param wasDropped  Whether a component took the drop.
    */
    void dragEnded (const DragAndDropData& data, bool wasDropped) const;

    /** Returns the types of the drags the drop handlers take, all of them when empty. */
    const StringArray& getDropTypes() const noexcept { return dropTypes; }

    /** Sets the types of the drags the drop handlers take. */
    void setDropTypes (const StringArray& newDropTypes) { dropTypes = newDropTypes; }

    /** Returns true while a drag the drop handlers take is over the component. */
    bool isDropHovered() const noexcept { return dropHovered; }

private:
    //==============================================================================
    struct Press
    {
        int touchIndex = -1;
        MouseEvent event;
        Point<float> start;
        Point<float> screenPosition;
        bool isTaken = false;
        bool hasMoved = false;
        bool isLongPressed = false;
    };

    struct LongPressTimer;

    bool emit (Signal signal, const DynamicObject::Ptr& event, bool isTakenByDefault = false) const;
    Press* findPress (int touchIndex) noexcept;
    void endPress (int touchIndex);
    bool acceptsDrop (const DragAndDropData& data) const;

    std::array<ComponentSignal::Handler, numSignals> handlers;
    std::vector<Press> presses;
    std::unique_ptr<LongPressTimer> longPressTimer;
    Point<float> lastClickPosition;
    double lastClickTime = 0.0;
    int numClicks = 0;
    StringArray dropTypes;
    bool dropHovered = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ComponentInputSignals)
};

} // namespace yup
