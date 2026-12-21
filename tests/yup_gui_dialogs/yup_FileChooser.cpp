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

#include <yup_gui_dialogs/yup_gui_dialogs.h>

using namespace yup;

namespace
{
struct CallbackTracker
{
    bool called = false;
    bool success = false;
    Array<File> results;

    void reset()
    {
        called = false;
        success = false;
        results.clear();
    }

    FileChooser::CompletionCallback makeCallback()
    {
        return [this] (bool callbackSuccess, const Array<File>& callbackResults)
        {
            called = true;
            success = callbackSuccess;
            results = callbackResults;
        };
    }
};

File makeTemporaryFile()
{
    auto file = File::getSpecialLocation (File::tempDirectory)
                    .getNonexistentChildFile ("yup_file_chooser_test", ".txt");

    EXPECT_TRUE (file.create().wasOk());
    return file;
}
} // namespace

TEST (FileChooserTests, CreateUsesHomeDirectoryWhenInitialFileIsDefault)
{
    auto chooser = FileChooser::create ("Test Dialog");
    EXPECT_NE (nullptr, chooser.get());
}

TEST (FileChooserTests, CreateAcceptsInitialDirectoryAndFilters)
{
    auto chooser = FileChooser::create ("Test Dialog",
                                        File::getSpecialLocation (File::userHomeDirectory),
                                        "*.txt;*.doc");

    EXPECT_NE (nullptr, chooser.get());
}

TEST (FileChooserTests, CreateAcceptsInitialFile)
{
    const auto file = makeTemporaryFile();
    const ScopeGuard deleteFile { [&file]
    {
        file.deleteFile();
    } };

    auto chooser = FileChooser::create ("Test Dialog", file, "*.txt");
    EXPECT_NE (nullptr, chooser.get());
}

TEST (FileChooserTests, CreateAcceptsPackageDirectoryOption)
{
    auto chooser = FileChooser::create ("Test Dialog",
                                        File::getSpecialLocation (File::userHomeDirectory),
                                        "*",
                                        true,
                                        true);

    EXPECT_NE (nullptr, chooser.get());
}

#if YUP_MODAL_LOOPS_PERMITTED
TEST (FileChooserTests, UnsupportedBrowserCancelsWithoutOpeningANativeDialog)
{
    auto chooser = FileChooser::create ("Test Dialog", {}, {}, false);
    auto calls = std::make_shared<int> (0);
    chooser->browseForFileToOpen ([calls, chooser] (bool success, const Array<File>& files)
    {
        EXPECT_FALSE (success);
        EXPECT_TRUE (files.isEmpty());
        ++*calls;
        chooser->browseForFileToSave ([calls] (bool saved, const Array<File>& paths)
        {
            EXPECT_FALSE (saved);
            EXPECT_TRUE (paths.isEmpty());
            ++*calls;
        }, true);
    });

    WeakReference<FileChooser> weak (chooser.get());
    chooser = nullptr;
    EXPECT_EQ (*calls, 0);
    MessageManager::getInstance()->runDispatchLoopUntil (50);
    EXPECT_EQ (*calls, 2);
    EXPECT_EQ (weak.get(), nullptr);
}
#endif

#if YUP_LINUX && YUP_MODAL_LOOPS_PERMITTED
class LinuxDialogTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE (directory.createDirectory().wasOk());
        ASSERT_TRUE (SystemStats::setEnvironmentVariable ("PATH", directory.getFullPathName()));
    }

    void TearDown() override
    {
        EXPECT_TRUE (SystemStats::setEnvironmentVariable ("PATH", oldPath));
        EXPECT_TRUE (directory.deleteRecursively());
    }

    bool installTool (const String& name, const String& script)
    {
        const auto tool = directory.getChildFile (name);
        return tool.replaceWithText ("#!/bin/sh\n" + script, false, false, "\n") && tool.setExecutePermission (true);
    }

    bool waitForAnswer (const std::shared_ptr<CallbackTracker>& answer)
    {
        for (int i = 0; i < 100 && ! answer->called; ++i)
            MessageManager::getInstance()->runDispatchLoopUntil (10);

        return answer->called;
    }

    const String oldPath = SystemStats::getEnvironmentVariable ("PATH", {});
    const File directory = File::getSpecialLocation (File::tempDirectory).getNonexistentChildFile ("yup_dialog_tools", {});
};

TEST_F (LinuxDialogTests, FailedMessageBoxToolsDoNotReportOK)
{
    for (const auto* name : { "zenity", "kdialog" })
    {
        ASSERT_TRUE (installTool (name, "[ \"$1\" = --version ] && exit 0\nexit 3\n"));
        auto answer = std::make_shared<CallbackTracker>();
        NativeMessageBox::create ({})->show ([answer] (int button)
        {
            EXPECT_FALSE (answer->called);
            answer->called = true;
            EXPECT_EQ (button, DialogWindow::cancelButtonId);
        });
        EXPECT_FALSE (answer->called);
        ASSERT_TRUE (waitForAnswer (answer));
        ASSERT_TRUE (directory.getChildFile (name).deleteFile());
    }
}

TEST_F (LinuxDialogTests, SaveSuggestsTheNameAndRequiresConsentForExistingFiles)
{
    ASSERT_TRUE (installTool ("zenity", R"sh(
case "$1" in
    --version) exit 0 ;;
    --help-file-selection)
        if [ -f "$PATH/native" ]; then echo --confirm-overwrite; fi
        exit 0 ;;
    --file-selection)
        if [ -f "$PATH/native" ]; then
            case "$*" in *--confirm-overwrite*) ;; *) exit 2 ;; esac
        fi
        for arg in "$@"; do
            case "$arg" in --filename=*) echo "${arg#--filename=}"; exit 0 ;; esac
        done
        exit 2 ;;
    *) [ -f "$PATH/accept" ] ;;
esac
)sh"));

    const auto target = directory.getChildFile ("draft.txt");
    const auto save = [&]
    {
        auto answer = std::make_shared<CallbackTracker>();
        FileChooser::create ("Save", target)->browseForFileToSave ([answer] (bool success, const Array<File>& files)
        {
            EXPECT_FALSE (answer->called);
            answer->makeCallback() (success, files);
        }, true);
        EXPECT_TRUE (waitForAnswer (answer));
        return answer;
    };

    const auto fresh = save();
    ASSERT_TRUE (fresh->success);
    EXPECT_EQ (fresh->results.getFirst(), target);
    ASSERT_TRUE (target.create().wasOk());
    const auto declined = save();
    EXPECT_FALSE (declined->success);
    EXPECT_TRUE (declined->results.isEmpty());
    ASSERT_TRUE (directory.getChildFile ("accept").create().wasOk());
    const auto accepted = save();
    ASSERT_TRUE (accepted->success);
    EXPECT_EQ (accepted->results.getFirst(), target);

    ASSERT_TRUE (directory.getChildFile ("accept").deleteFile());
    ASSERT_TRUE (directory.getChildFile ("native").create().wasOk());
    EXPECT_TRUE (save()->success);
}
#endif

TEST (FileChooserTests, CompletionCallbackReceivesResults)
{
    CallbackTracker tracker;
    Array<File> results;
    results.add (File::getSpecialLocation (File::userHomeDirectory));

    auto callback = tracker.makeCallback();
    callback (true, results);

    EXPECT_TRUE (tracker.called);
    EXPECT_TRUE (tracker.success);
    ASSERT_EQ (1, tracker.results.size());
    EXPECT_EQ (results[0], tracker.results[0]);
}

TEST (FileChooserTests, CompletionCallbackReceivesFailureState)
{
    CallbackTracker tracker;
    Array<File> empty;

    auto callback = tracker.makeCallback();
    callback (false, empty);

    EXPECT_TRUE (tracker.called);
    EXPECT_FALSE (tracker.success);
    EXPECT_EQ (0, tracker.results.size());
}

TEST (FileChooserTests, CallbackTrackerResetClearsState)
{
    CallbackTracker tracker;
    Array<File> results;
    results.add (File::getSpecialLocation (File::userHomeDirectory));

    auto callback = tracker.makeCallback();
    callback (true, results);
    EXPECT_TRUE (tracker.called);

    tracker.reset();
    EXPECT_FALSE (tracker.called);
    EXPECT_FALSE (tracker.success);
    EXPECT_EQ (0, tracker.results.size());
}

TEST (FileChooserTests, CompletionCallbackReceivesMultipleFiles)
{
    CallbackTracker tracker;
    Array<File> results;
    results.add (File::getSpecialLocation (File::userHomeDirectory));
    results.add (File::getSpecialLocation (File::tempDirectory));

    auto callback = tracker.makeCallback();
    callback (true, results);

    EXPECT_TRUE (tracker.called);
    ASSERT_EQ (2, tracker.results.size());
    EXPECT_EQ (results[0], tracker.results[0]);
    EXPECT_EQ (results[1], tracker.results[1]);
}
