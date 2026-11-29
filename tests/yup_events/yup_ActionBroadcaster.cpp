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

#include <gtest/gtest.h>

#include <yup_events/yup_events.h>

using namespace yup;

class ActionBroadcasterTests : public ::testing::Test
{
protected:
    struct RecordingListener : ActionListener
    {
        void actionListenerCallback (const String& message) override { messages.add (message); }

        StringArray messages;
    };

    void runDispatchLoopUntil (int millisecondsToRunFor = 10)
    {
#if YUP_MODAL_LOOPS_PERMITTED && ! YUP_EMSCRIPTEN
        MessageManager::getInstance()->runDispatchLoopUntil (millisecondsToRunFor);
#endif
    }

    RecordingListener first;
    RecordingListener second;
};

TEST_F (ActionBroadcasterTests, MessagesAreNotDeliveredSynchronously)
{
    ActionBroadcaster broadcaster;
    broadcaster.addActionListener (&first);

    broadcaster.sendActionMessage ("hello");

    EXPECT_TRUE (first.messages.isEmpty());

    broadcaster.removeAllActionListeners();
}

// Emscripten has no modal loop: MessageManager::runDispatchLoopUntil exits the process there
#if YUP_MODAL_LOOPS_PERMITTED && ! YUP_EMSCRIPTEN
TEST_F (ActionBroadcasterTests, DeliversTheMessageToEveryListener)
{
    ActionBroadcaster broadcaster;
    broadcaster.addActionListener (&first);
    broadcaster.addActionListener (&second);

    broadcaster.sendActionMessage ("hello");
    runDispatchLoopUntil();

    EXPECT_EQ (StringArray (String ("hello")), first.messages);
    EXPECT_EQ (StringArray (String ("hello")), second.messages);
}

TEST_F (ActionBroadcasterTests, ListenerAddedTwiceIsCalledOnceAndNullIsIgnored)
{
    ActionBroadcaster broadcaster;
    broadcaster.addActionListener (nullptr);
    broadcaster.addActionListener (&first);
    broadcaster.addActionListener (&first);

    broadcaster.sendActionMessage ("once");
    runDispatchLoopUntil();

    EXPECT_EQ (StringArray (String ("once")), first.messages);
}

TEST_F (ActionBroadcasterTests, ListenerRemovedBeforeDeliveryIsNotCalled)
{
    ActionBroadcaster broadcaster;
    broadcaster.addActionListener (&first);
    broadcaster.addActionListener (&second);

    broadcaster.sendActionMessage ("pending");
    broadcaster.removeActionListener (&first);
    runDispatchLoopUntil();

    EXPECT_TRUE (first.messages.isEmpty());
    EXPECT_EQ (StringArray (String ("pending")), second.messages);
}

TEST_F (ActionBroadcasterTests, RemovingAllListenersStopsDelivery)
{
    ActionBroadcaster broadcaster;
    broadcaster.addActionListener (&first);
    broadcaster.addActionListener (&second);
    broadcaster.removeAllActionListeners();

    broadcaster.sendActionMessage ("nobody");
    runDispatchLoopUntil();

    EXPECT_TRUE (first.messages.isEmpty());
    EXPECT_TRUE (second.messages.isEmpty());
}

TEST_F (ActionBroadcasterTests, MessagesOfADeletedBroadcasterAreDropped)
{
    {
        ActionBroadcaster broadcaster;
        broadcaster.addActionListener (&first);
        broadcaster.sendActionMessage ("late");
    }

    runDispatchLoopUntil();

    EXPECT_TRUE (first.messages.isEmpty());
}
#endif
