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

class MultiTimerTests : public ::testing::Test
{
protected:
    struct RecordingTimer : MultiTimer
    {
        void timerCallback (int timerID) override { firedTimerIDs.push_back (timerID); }

        std::vector<int> firedTimerIDs;
    };

    RecordingTimer timer;
};

TEST_F (MultiTimerTests, NoTimerRunsUntilStarted)
{
    EXPECT_FALSE (timer.isTimerRunning (1));
    EXPECT_EQ (0, timer.getTimerInterval (1));
}

TEST_F (MultiTimerTests, TimersAreStartedAndStoppedByTheirID)
{
    timer.startTimer (1, 100);
    timer.startTimer (2, 250);

    EXPECT_TRUE (timer.isTimerRunning (1));
    EXPECT_TRUE (timer.isTimerRunning (2));
    EXPECT_EQ (100, timer.getTimerInterval (1));
    EXPECT_EQ (250, timer.getTimerInterval (2));

    timer.stopTimer (1);

    EXPECT_FALSE (timer.isTimerRunning (1));
    EXPECT_TRUE (timer.isTimerRunning (2));

    timer.stopTimer (2);
}

TEST_F (MultiTimerTests, StartingARunningTimerChangesItsInterval)
{
    timer.startTimer (1, 100);
    timer.startTimer (1, 300);

    EXPECT_EQ (300, timer.getTimerInterval (1));

    timer.stopTimer (1);
}

TEST_F (MultiTimerTests, StoppingAnUnknownTimerDoesNothing)
{
    timer.startTimer (1, 100);
    timer.stopTimer (42);

    EXPECT_TRUE (timer.isTimerRunning (1));
    EXPECT_FALSE (timer.isTimerRunning (42));

    timer.stopTimer (1);
}

TEST_F (MultiTimerTests, CopyDoesNotTakeTheRunningTimers)
{
    timer.startTimer (1, 100);

    RecordingTimer copy (timer);

    EXPECT_FALSE (copy.isTimerRunning (1));
    EXPECT_TRUE (timer.isTimerRunning (1));

    timer.stopTimer (1);
}

// Emscripten has no modal loop: MessageManager::runDispatchLoopUntil exits the process there
#if YUP_MODAL_LOOPS_PERMITTED && ! YUP_EMSCRIPTEN
TEST_F (MultiTimerTests, CallbackTellsTheIDOfTheTimerThatFired)
{
    timer.startTimer (7, 5);
    timer.startTimer (9, 60000);

    for (int i = 0; i < 200 && timer.firedTimerIDs.empty(); ++i)
        MessageManager::getInstance()->runDispatchLoopUntil (10);

    timer.stopTimer (7);
    timer.stopTimer (9);

    ASSERT_FALSE (timer.firedTimerIDs.empty());

    for (const auto timerID : timer.firedTimerIDs)
        EXPECT_EQ (7, timerID);
}
#endif
