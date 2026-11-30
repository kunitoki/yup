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

// Emscripten has no modal loop: MessageManager::runDispatchLoopUntil exits the process there
#if YUP_MODAL_LOOPS_PERMITTED && ! YUP_EMSCRIPTEN
class MessageListenerTests : public ::testing::Test
{
protected:
    struct ValueMessage : Message
    {
        explicit ValueMessage (int valueToSend)
            : value (valueToSend)
        {
        }

        int value;
    };

    struct RecordingListener : MessageListener
    {
        explicit RecordingListener (std::vector<int>& valuesToFill)
            : values (valuesToFill)
        {
        }

        void handleMessage (const Message& message) override
        {
            if (const auto* valueMessage = dynamic_cast<const ValueMessage*> (&message))
                values.push_back (valueMessage->value);
        }

        std::vector<int>& values;
    };

    std::vector<int> receivedValues;
};

TEST_F (MessageListenerTests, PostedMessagesAreHandledInOrderByTheMessageLoop)
{
    RecordingListener listener (receivedValues);

    listener.postMessage (new ValueMessage (1));
    listener.postMessage (new ValueMessage (2));
    EXPECT_TRUE (receivedValues.empty());

    MessageManager::getInstance()->runDispatchLoopUntil (10);

    EXPECT_EQ ((std::vector<int> { 1, 2 }), receivedValues);
}

TEST_F (MessageListenerTests, MessagesToADeletedListenerAreDropped)
{
    {
        RecordingListener listener (receivedValues);
        listener.postMessage (new ValueMessage (3));
    }

    MessageManager::getInstance()->runDispatchLoopUntil (10);

    EXPECT_TRUE (receivedValues.empty());
}
#endif
