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

class LockingAsyncUpdaterTests : public ::testing::Test
{
protected:
    void runDispatchLoopUntil (int millisecondsToRunFor = 10)
    {
#if YUP_MODAL_LOOPS_PERMITTED && ! YUP_EMSCRIPTEN
        MessageManager::getInstance()->runDispatchLoopUntil (millisecondsToRunFor);
#endif
    }

    int numCallbacks = 0;

    LockingAsyncUpdater updater { [this]
    {
        ++numCallbacks;
    } };
};

TEST_F (LockingAsyncUpdaterTests, HasNoUpdatePendingUntilTriggered)
{
    EXPECT_FALSE (updater.isUpdatePending());

    updater.handleUpdateNowIfNeeded();
    EXPECT_EQ (0, numCallbacks);
}

TEST_F (LockingAsyncUpdaterTests, HandlingNowInvokesAPendingUpdateOnce)
{
    updater.triggerAsyncUpdate();
    updater.triggerAsyncUpdate();
    EXPECT_TRUE (updater.isUpdatePending());

    updater.handleUpdateNowIfNeeded();
    EXPECT_EQ (1, numCallbacks);
    EXPECT_FALSE (updater.isUpdatePending());

    updater.handleUpdateNowIfNeeded();
    EXPECT_EQ (1, numCallbacks);
}

TEST_F (LockingAsyncUpdaterTests, CancellingDropsThePendingUpdate)
{
    updater.triggerAsyncUpdate();
    updater.cancelPendingUpdate();
    EXPECT_FALSE (updater.isUpdatePending());

    updater.handleUpdateNowIfNeeded();
    EXPECT_EQ (0, numCallbacks);
}

TEST_F (LockingAsyncUpdaterTests, MoveConstructionTakesThePendingUpdate)
{
    updater.triggerAsyncUpdate();

    LockingAsyncUpdater moved (std::move (updater));
    EXPECT_TRUE (moved.isUpdatePending());

    moved.handleUpdateNowIfNeeded();
    EXPECT_EQ (1, numCallbacks);
}

TEST_F (LockingAsyncUpdaterTests, MoveAssignmentReplacesTheCallback)
{
    int numOtherCallbacks = 0;
    LockingAsyncUpdater other ([&numOtherCallbacks]
    {
        ++numOtherCallbacks;
    });

    updater.triggerAsyncUpdate();
    other.triggerAsyncUpdate();

    other = std::move (updater);
    EXPECT_TRUE (other.isUpdatePending());

    other.handleUpdateNowIfNeeded();
    EXPECT_EQ (1, numCallbacks);
    EXPECT_EQ (0, numOtherCallbacks);
}

// Emscripten has no modal loop: MessageManager::runDispatchLoopUntil exits the process there
#if YUP_MODAL_LOOPS_PERMITTED && ! YUP_EMSCRIPTEN
TEST_F (LockingAsyncUpdaterTests, DeliversTheUpdateFromTheMessageLoop)
{
    updater.triggerAsyncUpdate();
    EXPECT_EQ (0, numCallbacks);

    runDispatchLoopUntil();

    EXPECT_EQ (1, numCallbacks);
    EXPECT_FALSE (updater.isUpdatePending());
}

TEST_F (LockingAsyncUpdaterTests, DestroyedUpdaterNeverInvokesItsCallback)
{
    int numLateCallbacks = 0;

    {
        LockingAsyncUpdater shortLived ([&numLateCallbacks]
        {
            ++numLateCallbacks;
        });

        shortLived.triggerAsyncUpdate();
    }

    runDispatchLoopUntil();

    EXPECT_EQ (0, numLateCallbacks);
}
#endif
