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

namespace
{

struct InputEventIds
{
    static inline const Identifier taken { "taken" };
    static inline const Identifier x { "x" };
    static inline const Identifier y { "y" };
    static inline const Identifier position { "position" };
    static inline const Identifier shift { "shift" };
    static inline const Identifier ctrl { "ctrl" };
    static inline const Identifier alt { "alt" };
    static inline const Identifier command { "command" };
    static inline const Identifier left { "left" };
    static inline const Identifier right { "right" };
    static inline const Identifier middle { "middle" };
    static inline const Identifier touch { "touch" };
    static inline const Identifier touchIndex { "touchIndex" };
    static inline const Identifier pressure { "pressure" };
    static inline const Identifier dx { "dx" };
    static inline const Identifier dy { "dy" };
    static inline const Identifier startX { "startX" };
    static inline const Identifier startY { "startY" };
    static inline const Identifier clicks { "clicks" };
    static inline const Identifier deltaX { "deltaX" };
    static inline const Identifier deltaY { "deltaY" };
    static inline const Identifier began { "began" };
    static inline const Identifier changed { "changed" };
    static inline const Identifier ended { "ended" };
    static inline const Identifier touches { "touches" };
    static inline const Identifier scale { "scale" };
    static inline const Identifier scaleDelta { "scaleDelta" };
    static inline const Identifier rotation { "rotation" };
    static inline const Identifier rotationDelta { "rotationDelta" };
    static inline const Identifier velocityX { "velocityX" };
    static inline const Identifier velocityY { "velocityY" };
    static inline const Identifier direction { "direction" };
    static inline const Identifier key { "key" };
    static inline const Identifier type { "type" };
    static inline const Identifier value { "value" };
    static inline const Identifier text { "text" };
    static inline const Identifier number { "number" };
    static inline const Identifier files { "files" };
    static inline const Identifier dropped { "dropped" };
};

void setEventPosition (DynamicObject& event, Point<float> position)
{
    event.setProperty (InputEventIds::x, static_cast<double> (position.getX()));
    event.setProperty (InputEventIds::y, static_cast<double> (position.getY()));
    event.setProperty (InputEventIds::position, VariantConverter<Point<float>>::toVar (position));
}

void setEventModifiers (DynamicObject& event, KeyModifiers modifiers)
{
    event.setProperty (InputEventIds::shift, modifiers.isShiftDown());
    event.setProperty (InputEventIds::ctrl, modifiers.isControlDown());
    event.setProperty (InputEventIds::alt, modifiers.isAltDown());
    event.setProperty (InputEventIds::command, modifiers.isCommandDown());
}

DynamicObject::Ptr makePointerEvent (const MouseEvent& mouseEvent)
{
    DynamicObject::Ptr event (new DynamicObject());

    setEventPosition (*event, mouseEvent.getPosition());
    setEventModifiers (*event, mouseEvent.getModifiers());

    event->setProperty (InputEventIds::left, mouseEvent.isLeftButtonDown());
    event->setProperty (InputEventIds::right, mouseEvent.isRightButtonDown());
    event->setProperty (InputEventIds::middle, mouseEvent.isMiddleButtonDown());
    event->setProperty (InputEventIds::touch, mouseEvent.isTouch());
    event->setProperty (InputEventIds::touchIndex, mouseEvent.getTouchIndex());
    event->setProperty (InputEventIds::pressure, static_cast<double> (mouseEvent.getPressure()));

    return event;
}

DynamicObject::Ptr makeDragEvent (const MouseEvent& mouseEvent, Point<float> start, Point<float> delta)
{
    auto event = makePointerEvent (mouseEvent);

    event->setProperty (InputEventIds::dx, static_cast<double> (delta.getX()));
    event->setProperty (InputEventIds::dy, static_cast<double> (delta.getY()));
    event->setProperty (InputEventIds::startX, static_cast<double> (start.getX()));
    event->setProperty (InputEventIds::startY, static_cast<double> (start.getY()));

    return event;
}

DynamicObject::Ptr makeGestureEvent (const GestureEvent& gestureEvent)
{
    static const char* const directions[] = { "none", "left", "right", "up", "down" };

    DynamicObject::Ptr event (new DynamicObject());
    const auto phase = gestureEvent.getPhase();

    setEventPosition (*event, gestureEvent.getPosition());
    setEventModifiers (*event, gestureEvent.getModifiers());

    event->setProperty (InputEventIds::began, phase == GestureEvent::Phase::began);
    event->setProperty (InputEventIds::changed, phase == GestureEvent::Phase::changed);
    event->setProperty (InputEventIds::ended, phase == GestureEvent::Phase::ended || phase == GestureEvent::Phase::canceled);
    event->setProperty (InputEventIds::touches, gestureEvent.getTouchCount());
    event->setProperty (InputEventIds::scale, static_cast<double> (gestureEvent.getScale()));
    event->setProperty (InputEventIds::scaleDelta, static_cast<double> (gestureEvent.getScaleDelta()));
    event->setProperty (InputEventIds::rotation, static_cast<double> (gestureEvent.getRotation()));
    event->setProperty (InputEventIds::rotationDelta, static_cast<double> (gestureEvent.getRotationDelta()));
    event->setProperty (InputEventIds::dx, static_cast<double> (gestureEvent.getTranslationDelta().getX()));
    event->setProperty (InputEventIds::dy, static_cast<double> (gestureEvent.getTranslationDelta().getY()));
    event->setProperty (InputEventIds::velocityX, static_cast<double> (gestureEvent.getVelocity().getX()));
    event->setProperty (InputEventIds::velocityY, static_cast<double> (gestureEvent.getVelocity().getY()));
    event->setProperty (InputEventIds::direction, String (directions[static_cast<int> (gestureEvent.getSwipeDirection())]));

    return event;
}

// What an in-app drag started with a type and a value carries, as `startDrag` of a `.yui` handler does
String getDropType (const DragAndDropData& data)
{
    if (data.getNativeObject().getDynamicObject() != nullptr)
        return data.getNativeObject()[InputEventIds::type].toString();

    return data.hasFiles() ? "files" : (data.hasText() ? "text" : "");
}

DynamicObject::Ptr makeDragDataEvent (const DragAndDropData& data)
{
    DynamicObject::Ptr event (new DynamicObject());
    const auto value = data.getNativeObject()[InputEventIds::value];
    const auto isNumber = value.isInt() || value.isInt64() || value.isDouble() || value.isBool();
    StringArray files;

    for (const auto& file : data.getFiles())
        files.add (file.getFullPathName());

    // The value is told as it is, for code, and as a text and a number, for expressions
    event->setProperty (InputEventIds::type, getDropType (data));
    event->setProperty (InputEventIds::value, value);
    event->setProperty (InputEventIds::text, data.hasText() ? data.getText() : value.toString());
    event->setProperty (InputEventIds::number, isNumber ? static_cast<double> (value) : 0.0);
    event->setProperty (InputEventIds::files, var (files));

    return event;
}

DynamicObject::Ptr makeDropEvent (const DragAndDropSourceDetails& details)
{
    auto event = makeDragDataEvent (details.data);

    setEventPosition (*event, details.localPosition);

    return event;
}

} // namespace

//==============================================================================

struct ComponentInputSignals::LongPressTimer final : Timer
{
    explicit LongPressTimer (ComponentInputSignals& ownerToUse)
        : owner (ownerToUse)
    {
    }

    void timerCallback() override
    {
        stopTimer();
        owner.heldStill (touchIndex);
    }

    ComponentInputSignals& owner;
    int touchIndex = -1;
};

//==============================================================================

ComponentInputSignals::ComponentInputSignals() = default;
ComponentInputSignals::~ComponentInputSignals() = default;

ComponentInputSignals& ComponentInputSignals::getOrCreate (Component& component)
{
    if (component.inputSignals == nullptr)
        component.inputSignals = std::make_unique<ComponentInputSignals>();

    return *component.inputSignals;
}

//==============================================================================

// The handler may destroy the component, and this with it: nothing of this is read once it has run
bool ComponentInputSignals::emit (Signal signal, const DynamicObject::Ptr& event, bool isTakenByDefault) const
{
    const auto handler = handlers[signal];

    if (handler == nullptr)
        return false;

    event->setProperty (InputEventIds::taken, isTakenByDefault);
    handler ({ var (event.get()) });

    return event->getProperty (InputEventIds::taken);
}

/* A press on a component that is hidden or disabled meanwhile is neither a click nor a long press. It still ends
   with its release, which a taken press goes on withholding. */
void ComponentInputSignals::cancelPresses() noexcept
{
    for (auto& press : presses)
        press.hasMoved = true;

    if (longPressTimer != nullptr)
        longPressTimer->stopTimer();
}

ComponentInputSignals::Press* ComponentInputSignals::findPress (int touchIndex) noexcept
{
    const auto found = std::find_if (presses.begin(), presses.end(), [touchIndex] (const Press& candidate)
    {
        return candidate.touchIndex == touchIndex;
    });

    return found != presses.end() ? &*found : nullptr;
}

void ComponentInputSignals::endPress (int touchIndex)
{
    std::erase_if (presses, [touchIndex] (const Press& candidate)
    {
        return candidate.touchIndex == touchIndex;
    });

    if (longPressTimer != nullptr && longPressTimer->touchIndex == touchIndex)
        longPressTimer->stopTimer();
}

void ComponentInputSignals::heldStill (int touchIndex)
{
    auto* held = findPress (touchIndex);

    if (held == nullptr || held->hasMoved || held->isLongPressed || ! has (longPress))
        return;

    if (longPressTimer != nullptr && longPressTimer->touchIndex == touchIndex)
        longPressTimer->stopTimer();

    held->isLongPressed = true;
    emit (longPress, makePointerEvent (held->event));
}

//==============================================================================

void ComponentInputSignals::hovered (Signal signal, const MouseEvent& event) const
{
    if (has (signal))
        emit (signal, makePointerEvent (event));
}

bool ComponentInputSignals::pressed (const Component::BailOutChecker& bailOutChecker, const MouseEvent& event)
{
    const auto touchIndex = event.getTouchIndex();

    if (auto* held = findPress (touchIndex); held != nullptr
                                             && event.getButtons() != held->event.getButtons()
                                             && (event.getButtons() & held->event.getButtons()) == held->event.getButtons())
    {
        const auto isTaken = held->isTaken;

        held->event = event;
        held->hasMoved = true;

        if (longPressTimer != nullptr && longPressTimer->touchIndex == touchIndex)
            longPressTimer->stopTimer();

        if (has (press))
            emit (press, makePointerEvent (event));

        return isTaken;
    }

    endPress (touchIndex);
    presses.push_back ({ touchIndex, event, event.getPosition(), event.getScreenPosition() });

    if (has (longPress))
    {
        if (longPressTimer == nullptr)
            longPressTimer = std::make_unique<LongPressTimer> (*this);

        longPressTimer->touchIndex = touchIndex;
        longPressTimer->startTimer (roundToInt (GestureRecognizer::Options().longPressDelay));
    }

    const auto isTaken = has (press) && emit (press, makePointerEvent (event));

    if (bailOutChecker.shouldBailOut())
        return true;

    if (auto* begun = findPress (touchIndex))
        begun->isTaken = isTaken;

    return isTaken;
}

bool ComponentInputSignals::dragged (const MouseEvent& event)
{
    auto* held = findPress (event.getTouchIndex());

    if (held == nullptr)
        return false;

    const auto screenPosition = event.getScreenPosition();
    const auto delta = screenPosition - held->screenPosition;
    const auto start = held->start;
    const auto isTaken = held->isTaken;

    held->event = event;
    held->screenPosition = screenPosition;

    // A press that moved is neither a click nor a long press
    if (! held->hasMoved && event.getPosition().distanceTo (start) > GestureRecognizer::Options().tapSlop)
    {
        held->hasMoved = true;

        if (longPressTimer != nullptr && longPressTimer->touchIndex == held->touchIndex)
            longPressTimer->stopTimer();
    }

    if (has (drag))
        emit (drag, makeDragEvent (event, start, delta));

    return isTaken;
}

bool ComponentInputSignals::released (const Component::BailOutChecker& bailOutChecker, Component& owner, const MouseEvent& event)
{
    const auto touchIndex = event.getTouchIndex();
    auto* found = findPress (touchIndex);

    if (found == nullptr)
        return false;

    const auto ended = *found;
    const auto position = event.getPosition();
    const auto screenPosition = event.getScreenPosition();
    const auto stillDown = static_cast<MouseEvent::Buttons> (event.getButtons() & ended.event.getButtons());
    const auto wentUp = static_cast<MouseEvent::Buttons> (ended.event.getButtons() & ~stillDown);

    const auto releaseEvent = event.withoutButtons (MouseEvent::allButtons).withButtons (wentUp);

    if (stillDown != MouseEvent::noButtons)
    {
        found->event = ended.event.withoutButtons (wentUp);

        if (has (release))
            emit (release, makeDragEvent (releaseEvent, ended.start, screenPosition - ended.screenPosition));

        return ended.isTaken;
    }

    endPress (touchIndex);

    if (has (release))
    {
        emit (release, makeDragEvent (releaseEvent, ended.start, screenPosition - ended.screenPosition));

        if (bailOutChecker.shouldBailOut())
            return true;
    }

    const auto isOver = owner.getLocalBounds().contains (position) && owner.hitTest (position.getX(), position.getY());

    if (has (click) && ! ended.hasMoved && ! ended.isLongPressed && isOver && owner.isEnabled() && owner.isShowing())
    {
        const GestureRecognizer::Options options;
        const auto now = Time::getMillisecondCounterHiRes();
        const auto isRepeated = now - lastClickTime <= options.doubleTapInterval
                             && screenPosition.distanceTo (lastClickPosition) <= options.doubleTapSlop;

        numClicks = isRepeated ? numClicks + 1 : 1;
        lastClickTime = now;
        lastClickPosition = screenPosition;

        auto clickEvent = makeDragEvent (releaseEvent, ended.start, {});
        clickEvent->setProperty (InputEventIds::clicks, numClicks);

        emit (click, clickEvent);
    }

    return ended.isTaken;
}

bool ComponentInputSignals::doubleClicked (const MouseEvent& event) const
{
    return has (doubleClick) && emit (doubleClick, makePointerEvent (event), true);
}

bool ComponentInputSignals::wheeled (const MouseEvent& event, const MouseWheelData& wheelData) const
{
    if (! has (wheel))
        return false;

    auto wheelEvent = makePointerEvent (event);

    wheelEvent->setProperty (InputEventIds::deltaX, static_cast<double> (wheelData.getDeltaX()));
    wheelEvent->setProperty (InputEventIds::deltaY, static_cast<double> (wheelData.getDeltaY()));

    return emit (wheel, wheelEvent);
}

//==============================================================================

void ComponentInputSignals::gestured (const GestureEvent& event) const
{
    const auto signal = event.getType() == GestureType::pinch ? pinch
                      : event.getType() == GestureType::rotate ? rotate
                      : event.getType() == GestureType::pan ? pan
                      : event.getType() == GestureType::swipe ? swipe
                      : numSignals;

    if (signal != numSignals && has (signal))
        emit (signal, makeGestureEvent (event));
}

GestureType ComponentInputSignals::getGestures() const noexcept
{
    return (has (pinch) ? GestureType::pinch : GestureType::none)
         | (has (rotate) ? GestureType::rotate : GestureType::none)
         | (has (pan) ? GestureType::pan : GestureType::none)
         | (has (swipe) ? GestureType::swipe : GestureType::none);
}

//==============================================================================

bool ComponentInputSignals::keyed (const KeyPress& keys, bool isDown) const
{
    const auto signal = isDown ? keyPress : keyRelease;

    if (! has (signal))
        return false;

    DynamicObject::Ptr event (new DynamicObject());

    event->setProperty (InputEventIds::key, keys.getKeyName());
    setEventModifiers (*event, keys.getModifiers());

    return emit (signal, event);
}

//==============================================================================

bool ComponentInputSignals::acceptsDrop (const DragAndDropData& data) const
{
    if (! has (dropEnter) && ! has (dropMove) && ! has (dropExit) && ! has (drop))
        return false;

    // What comes from another application is not told before it is dropped
    return dropTypes.isEmpty() || data.isEmpty() || dropTypes.contains (getDropType (data));
}

bool ComponentInputSignals::dropped (Component& owner, Signal signal, const DragAndDropSourceDetails& details)
{
    static const Identifier dropHoveredProperty ("dropHovered");

    const auto bailOutChecker = Component::BailOutChecker (&owner);
    const auto isAccepted = acceptsDrop (details.data);
    const auto isOver = isAccepted && (signal == dropEnter || signal == dropMove);

    if (std::exchange (dropHovered, isOver) != isOver)
    {
        owner.notifyPropertyChanged (dropHoveredProperty);

        if (bailOutChecker.shouldBailOut())
            return false;
    }

    return isAccepted && has (signal) && emit (signal, makeDropEvent (details), signal == drop);
}

void ComponentInputSignals::dragEnded (const DragAndDropData& data, bool wasDropped) const
{
    if (! has (dragEnd))
        return;

    auto event = makeDragDataEvent (data);
    event->setProperty (InputEventIds::dropped, wasDropped);

    emit (dragEnd, event);
}

//==============================================================================

std::vector<ComponentSignal> ComponentInputSignals::makeSignals()
{
    using Type = ComponentProperty::Type;
    using Fields = std::vector<ComponentSignal::Argument>;

    const auto append = [] (Fields fields, const Fields& more)
    {
        fields.insert (fields.end(), more.begin(), more.end());
        return fields;
    };

    const Fields placeFields {
        { InputEventIds::x, Type::number },
        { InputEventIds::y, Type::number },
        { InputEventIds::position, Type::point }
    };

    const Fields modifierFields {
        { InputEventIds::shift, Type::boolean },
        { InputEventIds::ctrl, Type::boolean },
        { InputEventIds::alt, Type::boolean },
        { InputEventIds::command, Type::boolean }
    };

    const auto pointerFields = append (append (placeFields, modifierFields), {
        { InputEventIds::left, Type::boolean },
        { InputEventIds::right, Type::boolean },
        { InputEventIds::middle, Type::boolean },
        { InputEventIds::touch, Type::boolean },
        { InputEventIds::touchIndex, Type::integer },
        { InputEventIds::pressure, Type::number }
    });

    const auto dragFields = append (pointerFields, {
        { InputEventIds::dx, Type::number },
        { InputEventIds::dy, Type::number },
        { InputEventIds::startX, Type::number },
        { InputEventIds::startY, Type::number }
    });

    const auto clickFields = append (dragFields, { { InputEventIds::clicks, Type::integer } });

    const auto wheelFields = append (pointerFields, {
        { InputEventIds::deltaX, Type::number },
        { InputEventIds::deltaY, Type::number }
    });

    const auto gestureFields = append (append (placeFields, modifierFields), {
        { InputEventIds::began, Type::boolean },
        { InputEventIds::changed, Type::boolean },
        { InputEventIds::ended, Type::boolean },
        { InputEventIds::touches, Type::integer },
        { InputEventIds::scale, Type::number },
        { InputEventIds::scaleDelta, Type::number },
        { InputEventIds::rotation, Type::number },
        { InputEventIds::rotationDelta, Type::number },
        { InputEventIds::dx, Type::number },
        { InputEventIds::dy, Type::number },
        { InputEventIds::velocityX, Type::number },
        { InputEventIds::velocityY, Type::number },
        { InputEventIds::direction, Type::string }
    });

    const auto keyFields = append ({ { InputEventIds::key, Type::string } }, modifierFields);

    const Fields dragDataFields {
        { InputEventIds::type, Type::string },
        { InputEventIds::value, Type::any },
        { InputEventIds::text, Type::string },
        { InputEventIds::number, Type::number },
        { InputEventIds::files, Type::array, Type::string }
    };

    const auto dropFields = append (placeFields, dragDataFields);
    const auto dragEndFields = append ({ { InputEventIds::dropped, Type::boolean } }, dragDataFields);

    const auto make = [] (const char* name, Signal signal, const Fields& fields, const char* description, bool canBeTaken = false)
    {
        return ComponentSignal {
            .name = Identifier (name),
            .connect = [signal] (Component& component, ComponentSignal::Handler handler)
            {
                if (handler != nullptr || component.inputSignals != nullptr)
                    getOrCreate (component).handlers[signal] = std::move (handler);
            },
            .description = description,
            .arguments = { { Identifier ("event"), Type::any, Type::any, fields } },
            .canBeTaken = canBeTaken
        };
    };

    return {
        make ("onEnter", enter, pointerFields, "Emitted when the pointer enters the component."),
        make ("onExit", exit, pointerFields, "Emitted when the pointer leaves the component."),
        make ("onMove", move, pointerFields, "Emitted when the pointer moves over the component with no button down."),
        make ("onPress", press, pointerFields, "Emitted when a button goes down on the component. Taken, the component gets nothing of the press: neither its drags nor its release.", true),
        make ("onDrag", drag, dragFields, "Emitted when the pointer moves during a press, with how far since the event before."),
        make ("onRelease", release, dragFields, "Emitted when the button of a press goes up, wherever the pointer is."),
        make ("onClick", click, clickFields, "Emitted when a press is released over the component without having moved, with the number of clicks in a row."),
        make ("onDoubleClick", doubleClick, pointerFields, "Emitted when the component is double clicked, in place of what it does itself unless the handler passes it on.", true),
        make ("onLongPress", longPress, pointerFields, "Emitted when a press is held still. No click follows it."),
        make ("onWheel", wheel, wheelFields, "Emitted when the wheel turns over the component or over what it holds. Taken, neither the component nor its parents get it.", true),
        make ("onPinch", pinch, gestureFields, "Emitted while two fingers, or a trackpad, pinch the component."),
        make ("onRotate", rotate, gestureFields, "Emitted while two fingers turn on the component."),
        make ("onPan", pan, gestureFields, "Emitted while two or more fingers move together on the component."),
        make ("onSwipe", swipe, gestureFields, "Emitted when fingers flick the component in a direction."),
        make ("onKeyPress", keyPress, keyFields, "Emitted when a key goes down while the component, or one inside it, has the keyboard focus. Taken, the key goes no further.", true),
        make ("onKeyRelease", keyRelease, keyFields, "Emitted when a key goes up while the component, or one inside it, has the keyboard focus. Taken, the key goes no further.", true),
        make ("onDropEnter", dropEnter, dropFields, "Emitted when a drag the component takes comes over it."),
        make ("onDropMove", dropMove, dropFields, "Emitted when a drag the component takes moves over it."),
        make ("onDropExit", dropExit, dropFields, "Emitted when a drag the component takes leaves it."),
        make ("onDrop", drop, dropFields, "Emitted when what is dragged is dropped on the component, which takes the drop unless the handler passes it on.", true),
        make ("onDragEnd", dragEnd, dragEndFields, "Emitted when a drag the component started ends, telling whether a component took the drop.")
    };
}

} // namespace yup
