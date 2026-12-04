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

#include <yup_gui/yup_gui.h>
#include <yup_gui_widgets/yup_gui_widgets.h>

#include <gtest/gtest.h>

using namespace yup;

class ComponentInputSignalsTests : public ::testing::Test
{
protected:
    // Keys have no simulator: they are sent with the helper yup_Component.cpp defines, included before this file
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    /** Records what the component itself is given of the pointer and the keys. */
    struct Recorder : Component
    {
        void mouseDown (const MouseEvent&) override { events.add ("down"); }

        void mouseDrag (const MouseEvent&) override { events.add ("drag"); }

        void mouseUp (const MouseEvent&) override { events.add ("up"); }

        bool mouseWheel (const MouseEvent&, const MouseWheelData&) override
        {
            events.add ("wheel");
            return consumesWheel;
        }

        bool keyDown (const KeyPress&, const Point<float>&) override
        {
            events.add ("key");
            return false;
        }

        StringArray events;
        bool consumesWheel = false;
    };

    struct ListenerRecorder : MouseListener
    {
        void mouseDown (const MouseEvent&) override { events.add ("down"); }

        void mouseDrag (const MouseEvent&) override { events.add ("drag"); }

        void mouseUp (const MouseEvent&) override { events.add ("up"); }

        StringArray events;
    };

    void SetUp() override
    {
        root.setVisible (true);
        root.setBounds (0.0f, 0.0f, 200.0f, 100.0f);
        target.setBounds (10.0f, 10.0f, 80.0f, 80.0f);
        root.addAndMakeVisible (target);
    }

    /** Connects a handler recording the name of the signal and the event it is emitted with. */
    void record (Component& component, const char* name, bool takes = false)
    {
        connect (component, name, [this, name, takes] (const Array<var>& arguments)
        {
            signals.add (name);
            lastEvent = arguments[0];

            if (takes)
                arguments[0].getDynamicObject()->setProperty ("taken", true);
        });
    }

    void connect (Component& component, const char* name, ComponentSignal::Handler handler)
    {
        const auto* signal = component.getTypeInfo().findSignal (Identifier (name));
        ASSERT_NE (signal, nullptr) << name;

        signal->connect (component, std::move (handler));
    }

    Recorder root;
    Recorder target;
    PointerSimulator pointer { root };
    StringArray signals;
    var lastEvent;
};

TEST_F (ComponentInputSignalsTests, APressItsDragsAndItsReleaseAreEmittedBeforeTheComponentGetsThem)
{
    for (const auto* name : { "onPress", "onDrag", "onRelease", "onClick" })
        record (target, name);

    pointer.moveTo ({ 30.0f, 40.0f });
    pointer.press (MouseEvent::rightButton, KeyModifiers::shiftMask);

    EXPECT_EQ (signals, StringArray ({ "onPress" }));
    EXPECT_EQ (target.events, StringArray ({ "down" }));
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["x"]), 20.0f);
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["y"]), 30.0f);
    EXPECT_TRUE (static_cast<bool> (lastEvent["right"]));
    EXPECT_FALSE (static_cast<bool> (lastEvent["left"]));
    EXPECT_TRUE (static_cast<bool> (lastEvent["shift"]));
    EXPECT_FALSE (static_cast<bool> (lastEvent["alt"]));
    EXPECT_FALSE (static_cast<bool> (lastEvent["touch"]));

    pointer.moveTo ({ 60.0f, 35.0f });

    EXPECT_EQ (signals, StringArray ({ "onPress", "onDrag" }));
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["dx"]), 30.0f);
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["dy"]), -5.0f);
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["startX"]), 20.0f);
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["startY"]), 30.0f);

    pointer.moveTo ({ 70.0f, 35.0f });
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["dx"]), 10.0f);

    pointer.release();

    // The release tells the button that was pressed, and a press that moved is no click
    EXPECT_EQ (signals, StringArray ({ "onPress", "onDrag", "onDrag", "onRelease" }));
    EXPECT_TRUE (static_cast<bool> (lastEvent["right"]));
    EXPECT_EQ (target.events, StringArray ({ "down", "drag", "drag", "up" }));
}

TEST_F (ComponentInputSignalsTests, ATakenPressIsWithheldFromTheComponentWithItsDragsAndItsRelease)
{
    ListenerRecorder listener;
    target.addMouseListener (&listener);

    record (target, "onPress", true);
    record (target, "onDrag");
    record (target, "onRelease");

    pointer.drag ({ 30.0f, 40.0f }, { 60.0f, 40.0f }, 2);

    EXPECT_EQ (signals, StringArray ({ "onPress", "onDrag", "onDrag", "onRelease" }));
    EXPECT_TRUE (target.events.isEmpty());
    EXPECT_EQ (listener.events, StringArray ({ "down", "drag", "drag", "up" }));

    // The next press is the component's again when its handler does not take it
    connect (target, "onPress", nullptr);
    pointer.click ({ 30.0f, 40.0f });

    EXPECT_EQ (target.events, StringArray ({ "down", "up" }));

    target.removeMouseListener (&listener);
}

TEST_F (ComponentInputSignalsTests, ASecondButtonIsOneMoreOfAPressThatStaysTaken)
{
    // The handler takes the left button and leaves the right one
    connect (target, "onPress", [this] (const Array<var>& arguments)
    {
        signals.add ("onPress");

        if (! static_cast<bool> (arguments[0]["right"]))
            arguments[0].getDynamicObject()->setProperty ("taken", true);
    });

    record (target, "onRelease");
    record (target, "onClick");

    pointer.moveTo ({ 30.0f, 40.0f });
    pointer.press (MouseEvent::leftButton);
    pointer.pressAlso (MouseEvent::rightButton);

    pointer.release (MouseEvent::leftButton);
    EXPECT_TRUE (static_cast<bool> (lastEvent["left"]));
    EXPECT_FALSE (static_cast<bool> (lastEvent["right"]));

    pointer.release (MouseEvent::rightButton);
    EXPECT_TRUE (static_cast<bool> (lastEvent["right"]));

    // The component saw nothing of the press, down to the release of its last button, and two buttons are no click
    EXPECT_EQ (signals, StringArray ({ "onPress", "onPress", "onRelease", "onRelease" }));
    EXPECT_TRUE (target.events.isEmpty());
}

TEST_F (ComponentInputSignalsTests, ASecondButtonIsOneMoreOfAPressThatStaysTheComponents)
{
    // The handler leaves the left button and takes the right one
    connect (target, "onPress", [] (const Array<var>& arguments)
    {
        if (static_cast<bool> (arguments[0]["right"]))
            arguments[0].getDynamicObject()->setProperty ("taken", true);
    });

    pointer.moveTo ({ 30.0f, 40.0f });
    pointer.press (MouseEvent::leftButton);
    pointer.pressAlso (MouseEvent::rightButton);
    pointer.moveTo ({ 60.0f, 40.0f });
    pointer.release (MouseEvent::leftButton);
    pointer.release (MouseEvent::rightButton);

    // The component goes on getting the press it was given, with its drags and the releases that end it
    EXPECT_EQ (target.events, StringArray ({ "down", "down", "drag", "up", "up" }));
}

TEST_F (ComponentInputSignalsTests, AClickIsAPressReleasedOverTheComponentWithoutMoving)
{
    record (target, "onClick");

    pointer.click ({ 30.0f, 40.0f });
    EXPECT_EQ (signals.size(), 1);
    EXPECT_EQ (static_cast<int> (lastEvent["clicks"]), 1);

    // A second one right after it, in the same place, counts up
    pointer.click ({ 31.0f, 40.0f });
    EXPECT_EQ (signals.size(), 2);
    EXPECT_EQ (static_cast<int> (lastEvent["clicks"]), 2);

    // One far from the last starts again
    pointer.click ({ 85.0f, 85.0f });
    EXPECT_EQ (signals.size(), 3);
    EXPECT_EQ (static_cast<int> (lastEvent["clicks"]), 1);

    // A press that moved, and one released outside the component, are no clicks
    pointer.drag ({ 30.0f, 40.0f }, { 60.0f, 40.0f });
    pointer.moveTo ({ 30.0f, 40.0f });
    pointer.press();
    pointer.moveTo ({ 32.0f, 40.0f });
    pointer.moveTo ({ 150.0f, 40.0f });
    pointer.moveTo ({ 151.0f, 40.0f });
    pointer.release();

    EXPECT_EQ (signals.size(), 3);
}

TEST_F (ComponentInputSignalsTests, EnteringMovingAndLeavingAreEmitted)
{
    for (const auto* name : { "onEnter", "onMove", "onExit" })
        record (target, name);

    pointer.moveTo ({ 150.0f, 50.0f });
    EXPECT_TRUE (signals.isEmpty());

    pointer.moveTo ({ 30.0f, 40.0f });
    pointer.moveTo ({ 150.0f, 50.0f });

    EXPECT_EQ (signals, StringArray ({ "onEnter", "onMove", "onExit" }));
}

TEST_F (ComponentInputSignalsTests, ATakenWheelReachesNeitherTheComponentNorItsParents)
{
    record (target, "onWheel");
    record (root, "onWheel");

    // Left alone it goes up as it does with no handler, and the parents emit it too
    pointer.wheel ({ 30.0f, 40.0f }, { 0.0f, 2.0f });

    EXPECT_EQ (signals.size(), 2);
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["deltaY"]), 2.0f);
    EXPECT_EQ (target.events, StringArray ({ "wheel" }));
    EXPECT_EQ (root.events, StringArray ({ "wheel" }));

    record (target, "onWheel", true);
    pointer.wheel ({ 30.0f, 40.0f }, { 0.0f, 1.0f });

    EXPECT_EQ (signals.size(), 3);
    EXPECT_EQ (target.events.size(), 1);
    EXPECT_EQ (root.events.size(), 1);
}

TEST_F (ComponentInputSignalsTests, ADisabledComponentEmitsNothing)
{
    for (const auto* name : { "onPress", "onDrag", "onRelease", "onClick", "onMove", "onWheel" })
        record (target, name);

    target.setEnabled (false);

    pointer.moveTo ({ 30.0f, 40.0f });
    pointer.drag ({ 30.0f, 40.0f }, { 40.0f, 40.0f });
    pointer.click ({ 30.0f, 40.0f });
    pointer.wheel ({ 30.0f, 40.0f }, { 0.0f, 1.0f });

    EXPECT_TRUE (signals.isEmpty());
}

TEST_F (ComponentInputSignalsTests, AKeyIsEmittedByTheComponentsItGoesUpThroughUntilOneTakesIt)
{
    record (target, "onKeyPress");
    record (root, "onKeyPress");

    EXPECT_FALSE (ComponentHelper::triggerKeyDown (target, KeyPress (KeyPress::upKey, KeyModifiers::shiftMask), {}));

    EXPECT_EQ (signals.size(), 2);
    EXPECT_EQ (lastEvent["key"].toString(), String ("up"));
    EXPECT_TRUE (static_cast<bool> (lastEvent["shift"]));
    EXPECT_EQ (target.events, StringArray ({ "key" }));
    EXPECT_EQ (root.events, StringArray ({ "key" }));

    record (target, "onKeyPress", true);

    EXPECT_TRUE (ComponentHelper::triggerKeyDown (target, KeyPress (KeyPress::textAKey), {}));

    EXPECT_EQ (signals.size(), 3);
    EXPECT_EQ (lastEvent["key"].toString(), String ("a"));
    EXPECT_EQ (target.events.size(), 1);
    EXPECT_EQ (root.events.size(), 1);
}

// The delay of a long press is waited for in a modal loop, which a mobile platform has none of
#if YUP_MODAL_LOOPS_PERMITTED
TEST_F (ComponentInputSignalsTests, ALongPressIsAPressHeldStillAndIsNoClick)
{
    record (target, "onLongPress");
    record (target, "onClick");

    pointer.moveTo ({ 30.0f, 40.0f });
    pointer.press();
    MessageManager::getInstance()->runDispatchLoopUntil (700);

    EXPECT_EQ (signals, StringArray ({ "onLongPress" }));
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["x"]), 20.0f);

    pointer.release();
    EXPECT_EQ (signals.size(), 1);

    // A press that moves away is not a long one
    signals.clear();
    pointer.press();
    pointer.moveTo ({ 60.0f, 40.0f });
    MessageManager::getInstance()->runDispatchLoopUntil (700);
    pointer.release();

    EXPECT_TRUE (signals.isEmpty());
}
#endif

TEST_F (ComponentInputSignalsTests, ASimulatedLongPressIsNotWaitedFor)
{
    record (target, "onLongPress");
    record (target, "onClick");

    EXPECT_EQ (pointer.longPress ({ 30.0f, 40.0f }, MouseEvent::rightButton), &target);
    EXPECT_EQ (signals, StringArray ({ "onLongPress" }));
    EXPECT_TRUE (static_cast<bool> (lastEvent["right"]));

    // A component with no handler of a long press is clicked
    signals.clear();
    connect (target, "onLongPress", nullptr);
    pointer.longPress ({ 30.0f, 40.0f });
    EXPECT_EQ (signals, StringArray ({ "onClick" }));
}

TEST_F (ComponentInputSignalsTests, ASignalATypeDeclaresWinsOverTheOneOfEveryComponent)
{
    const auto* generic = Component::getClassTypeInfo().findSignal ("onClick");
    const auto* ofButton = TextButton::getClassTypeInfo().findSignal ("onClick");

    ASSERT_NE (generic, nullptr);
    ASSERT_NE (ofButton, nullptr);
    ASSERT_EQ (generic->arguments.size(), 1u);
    EXPECT_FALSE (generic->arguments[0].fields.empty());
    EXPECT_TRUE (ofButton->arguments.empty());
}

TEST_F (ComponentInputSignalsTests, TheEventOfASignalDescribesItsFields)
{
    const auto* press = Component::getClassTypeInfo().findSignal ("onPress");
    ASSERT_NE (press, nullptr);

    const auto& fields = press->arguments[0].fields;
    const auto find = [&fields] (const char* name)
    {
        return std::find_if (fields.begin(), fields.end(), [name] (const ComponentSignal::Argument& field)
        {
            return field.name == Identifier (name);
        });
    };

    ASSERT_NE (find ("x"), fields.end());
    EXPECT_EQ (find ("x")->type, ComponentProperty::Type::number);
    ASSERT_NE (find ("right"), fields.end());
    EXPECT_EQ (find ("right")->type, ComponentProperty::Type::boolean);
    ASSERT_NE (find ("position"), fields.end());
    EXPECT_EQ (find ("position")->type, ComponentProperty::Type::point);
    EXPECT_EQ (find ("dx"), fields.end());
}

TEST_F (ComponentInputSignalsTests, AGestureHandlerWantsItsGesture)
{
    EXPECT_EQ (root.findGestureTargetAt ({ 30.0f, 40.0f }, GestureType::pinch), nullptr);

    record (target, "onPinch");
    EXPECT_EQ (root.findGestureTargetAt ({ 30.0f, 40.0f }, GestureType::pinch), &target);
    EXPECT_EQ (root.findGestureTargetAt ({ 30.0f, 40.0f }, GestureType::pan), nullptr);
    EXPECT_EQ (target.getWantedGestures(), GestureType::none);

    pointer.gesture (GestureEvent (GestureType::pinch, GestureEvent::Phase::changed).withPosition ({ 30.0f, 40.0f }).withScale (1.5f, 1.1f));

    EXPECT_EQ (signals, StringArray ({ "onPinch" }));
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["scale"]), 1.5f);
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["scaleDelta"]), 1.1f);
    EXPECT_TRUE (static_cast<bool> (lastEvent["changed"]));
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["x"]), 20.0f);

    connect (target, "onPinch", nullptr);
    EXPECT_EQ (root.findGestureTargetAt ({ 30.0f, 40.0f }, GestureType::pinch), nullptr);
}

TEST_F (ComponentInputSignalsTests, ADragOverAComponentWithDropHandlersIsToldAndDropped)
{
    for (const auto* name : { "onDropEnter", "onDropMove", "onDropExit", "onDrop" })
        record (target, name);

    // What a drag started in the interface carries: a type and a value
    DynamicObject::Ptr payload (new DynamicObject());
    payload->setProperty ("type", "sample");
    payload->setProperty ("value", 7);

    const auto data = DragAndDropData().withNativeObject (var (payload.get()));

    EXPECT_FALSE (static_cast<bool> (target.getProperty ("dropHovered")));

    DragAndDropTarget::dispatchItemDragEnter (target, data, { 30.0f, 40.0f });

    EXPECT_EQ (signals, StringArray ({ "onDropEnter" }));
    EXPECT_TRUE (static_cast<bool> (target.getProperty ("dropHovered")));
    EXPECT_EQ (lastEvent["type"].toString(), String ("sample"));
    EXPECT_EQ (static_cast<int> (lastEvent["value"]), 7);
    EXPECT_DOUBLE_EQ (static_cast<double> (lastEvent["number"]), 7.0);
    EXPECT_EQ (lastEvent["text"].toString(), String ("7"));
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["x"]), 20.0f);
    EXPECT_FLOAT_EQ (static_cast<float> (lastEvent["y"]), 30.0f);

    DragAndDropTarget::dispatchItemDragMove (target, data, { 35.0f, 40.0f });
    DragAndDropTarget::dispatchItemDragExit (target, data);

    EXPECT_EQ (signals, StringArray ({ "onDropEnter", "onDropMove", "onDropExit" }));
    EXPECT_FALSE (static_cast<bool> (target.getProperty ("dropHovered")));

    // The drop is taken by its handler, and the drag is over the component no more
    DragAndDropTarget::dispatchItemDragEnter (target, data, { 30.0f, 40.0f });
    EXPECT_TRUE (DragAndDropTarget::dispatchItemDrop (target, data, { 30.0f, 40.0f }));

    EXPECT_EQ (signals.size(), 5);
    EXPECT_EQ (signals[4], String ("onDrop"));
    EXPECT_FALSE (static_cast<bool> (target.getProperty ("dropHovered")));

    // A handler passing the drop on leaves it to the components around
    connect (target, "onDrop", [] (const Array<var>& arguments)
    {
        arguments[0].getDynamicObject()->setProperty ("taken", false);
    });

    EXPECT_FALSE (DragAndDropTarget::dispatchItemDrop (target, data, { 30.0f, 40.0f }));
}

TEST_F (ComponentInputSignalsTests, TheDropTypesChooseTheDragsTheHandlersTake)
{
    record (target, "onDropEnter");
    record (target, "onDrop");

    DynamicObject::Ptr payload (new DynamicObject());
    payload->setProperty ("type", "sample");
    payload->setProperty ("value", "kick");

    const auto sample = DragAndDropData().withNativeObject (var (payload.get()));
    const auto files = DragAndDropData().withFiles ({ File::getSpecialLocation (File::tempDirectory).getChildFile ("yup_dropped.txt") });

    target.setProperty ("dropTypes", var (StringArray { "files" }));
    EXPECT_EQ (target.getProperty ("dropTypes").size(), 1);

    // A drag of another type is not there for the component
    DragAndDropTarget::dispatchItemDragEnter (target, sample, { 30.0f, 40.0f });
    EXPECT_FALSE (DragAndDropTarget::dispatchItemDrop (target, sample, { 30.0f, 40.0f }));

    EXPECT_TRUE (signals.isEmpty());
    EXPECT_FALSE (static_cast<bool> (target.getProperty ("dropHovered")));

    EXPECT_TRUE (DragAndDropTarget::dispatchItemDrop (target, files, { 30.0f, 40.0f }));

    EXPECT_EQ (signals, StringArray ({ "onDrop" }));
    EXPECT_EQ (lastEvent["type"].toString(), String ("files"));
    ASSERT_EQ (lastEvent["files"].size(), 1);
    EXPECT_TRUE (lastEvent["files"][0].toString().endsWith ("yup_dropped.txt"));

    // What comes from another application is not told before it is dropped, so it is over the component meanwhile
    DragAndDropTarget::dispatchItemDragEnter (target, DragAndDropData(), { 30.0f, 40.0f });
    EXPECT_TRUE (static_cast<bool> (target.getProperty ("dropHovered")));

    // A component with no drop handler takes no drag
    DragAndDropTarget::dispatchItemDragEnter (root, files, { 150.0f, 40.0f });
    EXPECT_FALSE (static_cast<bool> (root.getProperty ("dropHovered")));
}
