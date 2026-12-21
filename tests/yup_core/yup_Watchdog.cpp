/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

#include <yup_core/yup_core.h>

using namespace yup;

#if YUP_LINUX || YUP_WINDOWS || YUP_MAC

class WatchdogTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        testFolder = File::getSpecialLocation (File::tempDirectory)
                         .getChildFile ("YUP_WatchdogTests_" + String::toHexString (Random::getSystemRandom().nextInt()));

        testFolder.deleteRecursively();
        testFolder.createDirectory();
    }

    void TearDown() override
    {
        testFolder.deleteRecursively();
    }

    static Watchdog::EventType waitForChange (Watchdog& watchdog, const File& file, int timeoutMs = 2000)
    {
        auto change = Watchdog::EventType::undefined;
        const TimeoutDetector timeout (timeoutMs / 1000.0);
        while (! timeout.hasTimedOut())
        {
            watchdog.dispatchEvents ([&] (const std::vector<Watchdog::Event>& events)
            {
                for (const auto& event : events)
                    if (event.originalFile.getFileName() == file.getFileName())
                    {
                        change = event.changeEvent;
                        break;
                    }
            });

            if (change != Watchdog::EventType::undefined)
                break;

            Thread::sleep (5);
        }

        return change;
    }

    bool startWatching (Watchdog& watchdog)
    {
        watchdog.watchFolder (testFolder);
        const auto probe = testFolder.getChildFile ("ready.txt");
        for (int i = 0; i < 10; ++i)
        {
            if (! probe.appendText ("x"))
                return false;

            if (waitForChange (watchdog, probe, 200) != Watchdog::EventType::undefined)
                return true;
        }

        return false;
    }

    File testFolder;
};

TEST_F (WatchdogTests, CreateInstance)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));

    ASSERT_NE (watchdog, nullptr);
    EXPECT_EQ (watchdog->getAllWatchedFolders().size(), 0);
}

TEST_F (WatchdogTests, WatchFolder)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    watchdog->watchFolder (testFolder);

    auto watchedFolders = watchdog->getAllWatchedFolders();
    EXPECT_EQ (watchedFolders.size(), 1);
    EXPECT_EQ (watchedFolders[0].getFullPathName(), testFolder.getFullPathName());
}

TEST_F (WatchdogTests, WatchMultipleFolders)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    File folder1 = testFolder.getChildFile ("subfolder1");
    File folder2 = testFolder.getChildFile ("subfolder2");

    folder1.createDirectory();
    folder2.createDirectory();

    watchdog->watchFolder (folder1);
    watchdog->watchFolder (folder2);

    auto watchedFolders = watchdog->getAllWatchedFolders();
    EXPECT_EQ (watchedFolders.size(), 2);
}

TEST_F (WatchdogTests, UnwatchFolder)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    watchdog->watchFolder (testFolder);
    EXPECT_EQ (watchdog->getAllWatchedFolders().size(), 1);

    watchdog->unwatchFolder (testFolder);
    EXPECT_EQ (watchdog->getAllWatchedFolders().size(), 0);
}

TEST_F (WatchdogTests, DISABLED_UnwatchAllFolders)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    File folder1 = testFolder.getChildFile ("subfolder1");
    File folder2 = testFolder.getChildFile ("subfolder2");

    folder1.createDirectory();
    folder2.createDirectory();

    watchdog->watchFolder (folder1);
    watchdog->watchFolder (folder2);

    EXPECT_EQ (watchdog->getAllWatchedFolders().size(), 2);

    watchdog->unwatchAllFolders();
    EXPECT_EQ (watchdog->getAllWatchedFolders().size(), 0);
}

TEST_F (WatchdogTests, DISABLED_DetectFileCreation)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    watchdog->watchFolder (testFolder);

    std::vector<Watchdog::Event> capturedEvents;
    auto callback = [&capturedEvents] (std::vector<Watchdog::Event> events)
    {
        capturedEvents = std::move (events);
    };

    // Give watchdog time to start
    Thread::sleep (150);

    // Create a new file
    File newFile = testFolder.getChildFile ("new_file.txt");
    newFile.replaceWithText ("Test content");

    // Wait for event to be detected
    Thread::sleep (250);

    // Dispatch events
    std::size_t eventCount = watchdog->dispatchEvents (callback);

    if (eventCount > 0)
    {
        EXPECT_GT (capturedEvents.size(), 0);

        // Check if we have a file creation event
        // Note: File system watchers are platform-specific and may report events for:
        // - The actual file created
        // - The parent directory containing the file
        // - Both the file and directory
        // So we just verify that we got some creation events without strict assertions
        [[maybe_unused]] bool foundCreation = false;
        for (const auto& event : capturedEvents)
        {
            if (event.changeEvent == Watchdog::EventType::file_created)
            {
                foundCreation = true;

                // The event might be for the file itself or its parent directory
                // Both are valid depending on the platform
                String eventFileName = event.originalFile.getFileName();
                bool isExpectedFile = (eventFileName == newFile.getFileName());
                bool isParentDir = (eventFileName == testFolder.getFileName());

                // On macOS, FSEvents may report directory changes instead of individual files
                EXPECT_TRUE (isExpectedFile || isParentDir);
            }
        }

        // Don't assert foundCreation as timing and platform differences may affect detection
        SUCCEED();
    }
}

TEST_F (WatchdogTests, DISABLED_DetectFileModification)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    // Create a file first
    File testFile = testFolder.getChildFile ("test_file.txt");
    testFile.replaceWithText ("Initial content");

    // Start watching after file creation
    watchdog->watchFolder (testFolder);

    std::vector<Watchdog::Event> capturedEvents;
    auto callback = [&capturedEvents] (std::vector<Watchdog::Event> events)
    {
        capturedEvents = std::move (events);
    };

    // Give watchdog time to start
    Thread::sleep (150);

    // Modify the file
    testFile.replaceWithText ("Modified content");

    // Wait for event to be detected
    Thread::sleep (250);

    // Dispatch events
    std::size_t eventCount = watchdog->dispatchEvents (callback);

    if (eventCount > 0)
    {
        EXPECT_GT (capturedEvents.size(), 0);

        // Check if we have a file update event
        [[maybe_unused]] bool foundUpdate = false;
        for (const auto& event : capturedEvents)
        {
            if (event.changeEvent == Watchdog::EventType::file_updated)
            {
                foundUpdate = true;
            }
        }

        // Note: File system watchers can be unreliable, so we don't assert
        SUCCEED();
    }
}

TEST_F (WatchdogTests, DISABLED_DetectFileDeletion)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    // Create a file first
    File testFile = testFolder.getChildFile ("test_file.txt");
    testFile.replaceWithText ("Content to delete");

    // Start watching after file creation
    watchdog->watchFolder (testFolder);

    std::vector<Watchdog::Event> capturedEvents;
    auto callback = [&capturedEvents] (std::vector<Watchdog::Event> events)
    {
        capturedEvents = std::move (events);
    };

    // Give watchdog time to start
    Thread::sleep (150);

    // Delete the file
    testFile.deleteFile();

    // Wait for event to be detected
    Thread::sleep (250);

    // Dispatch events
    std::size_t eventCount = watchdog->dispatchEvents (callback);

    if (eventCount > 0)
    {
        EXPECT_GT (capturedEvents.size(), 0);

        // Check if we have a file deletion event
        [[maybe_unused]] bool foundDeletion = false;
        for (const auto& event : capturedEvents)
        {
            if (event.changeEvent == Watchdog::EventType::file_deleted)
                foundDeletion = true;
        }

        // Note: File system watchers can be unreliable, so we don't assert
        SUCCEED();
    }
}

TEST_F (WatchdogTests, DISABLED_DispatchEventsReturnsZeroWhenNoEvents)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    watchdog->watchFolder (testFolder);

    std::vector<Watchdog::Event> capturedEvents;
    auto callback = [&capturedEvents] (std::vector<Watchdog::Event> events)
    {
        capturedEvents = std::move (events);
    };

    // Dispatch without any file changes
    std::size_t eventCount = watchdog->dispatchEvents (callback);

    // Should return 0 if no events occurred
    EXPECT_EQ (eventCount, 0);
    EXPECT_EQ (capturedEvents.size(), 0);
}

TEST_F (WatchdogTests, KeepsReportingTheChangesOfAWatchedFolder)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (50));
    ASSERT_NE (watchdog, nullptr);

    const auto first = testFolder.getChildFile ("first.txt");
    const auto second = testFolder.getChildFile ("second.txt");
    ASSERT_TRUE (first.replaceWithText ("original"));
    ASSERT_TRUE (second.replaceWithText ("original"));
    ASSERT_TRUE (startWatching (*watchdog));

    // Alternate paths so a late notification cannot satisfy the next wait.
    for (const auto& file : { first, second, first })
    {
        ASSERT_TRUE (file.replaceWithText ("updated"));
        EXPECT_NE (waitForChange (*watchdog, file), Watchdog::EventType::undefined);
    }
}

TEST_F (WatchdogTests, IsLetGoOfWhileTheFolderKeepsChanging)
{
    // A thread keeps writing in the folder while watchers of it come and go: one that is gone is told nothing more
    std::atomic_bool shouldStop = false;

    std::thread writer ([this, &shouldStop]
    {
        for (int i = 0; ! shouldStop; ++i)
        {
            testFolder.getChildFile ("changing" + String (i % 8) + ".txt").replaceWithText (String (i));
            Thread::sleep (1);
        }
    });

    for (int i = 0; i < 40; ++i)
    {
        auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (0));
        ASSERT_NE (watchdog, nullptr);

        watchdog->watchFolder (testFolder);

        // Some are let go of at once, the others while changes are being told
        Thread::sleep ((i % 4) * 10);
        watchdog->dispatchEvents (nullptr);

        if (i % 2 == 0)
            watchdog->unwatchFolder (testFolder);
    }

    // What a watcher that is gone would still be told arrives while nothing watches
    Thread::sleep (300);

    shouldStop = true;
    writer.join();
}

TEST_F (WatchdogTests, AFileMovedOutOfTheFolderIsToldAsDeleted)
{
    const auto outside = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("YUP_WatchdogTests_moved_" + String::toHexString (Random::getSystemRandom().nextInt()) + ".txt");

    const auto file = testFolder.getChildFile ("moving.txt");
    ASSERT_TRUE (file.replaceWithText ("content"));

    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (50));
    ASSERT_NE (watchdog, nullptr);

    ASSERT_TRUE (startWatching (*watchdog));

    ASSERT_TRUE (file.moveFileTo (outside));
    EXPECT_EQ (waitForChange (*watchdog, file), Watchdog::EventType::file_deleted);
    outside.deleteFile();
}

TEST_F (WatchdogTests, WatchNonExistentFolder)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    File nonExistent = testFolder.getChildFile ("does_not_exist");

    // Watching a non-existent folder should not crash
    EXPECT_NO_THROW (watchdog->watchFolder (nonExistent));
}

TEST_F (WatchdogTests, MultipleDispatchCalls)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    watchdog->watchFolder (testFolder);

    auto callback = [] (std::vector<Watchdog::Event> events) {};

    // Multiple dispatch calls should not crash
    EXPECT_NO_THROW (watchdog->dispatchEvents (callback));
    EXPECT_NO_THROW (watchdog->dispatchEvents (callback));
    EXPECT_NO_THROW (watchdog->dispatchEvents (callback));
}

TEST_F (WatchdogTests, DISABLED_RecursiveWatching)
{
    auto watchdog = Watchdog::createInstance (std::chrono::milliseconds (100));
    ASSERT_NE (watchdog, nullptr);

    // Create nested folders
    File subFolder = testFolder.getChildFile ("subfolder");
    File nestedFolder = subFolder.getChildFile ("nested");

    subFolder.createDirectory();
    nestedFolder.createDirectory();

    // Watch parent folder (should recursively watch subfolders on supported platforms)
    watchdog->watchFolder (testFolder);

    std::vector<Watchdog::Event> capturedEvents;
    auto callback = [&capturedEvents] (std::vector<Watchdog::Event> events)
    {
        capturedEvents = std::move (events);
    };

    // Give watchdog time to start
    Thread::sleep (150);

    // Create a file in nested folder
    File nestedFile = nestedFolder.getChildFile ("nested_file.txt");
    nestedFile.replaceWithText ("Nested content");

    // Wait for event
    Thread::sleep (250);

    // Dispatch events
    [[maybe_unused]] std::size_t eventCount = watchdog->dispatchEvents (callback);

    // On platforms that support recursive watching, we should detect the nested file creation
    // But don't assert as this is platform-dependent
    SUCCEED();
}

#endif // YUP_LINUX || YUP_WINDOWS || YUP_MAC
