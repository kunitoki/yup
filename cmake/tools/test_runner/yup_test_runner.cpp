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

#include "yup_test_runner.h"

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <yup_core/yup_core.h>

#include <chrono>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

//==============================================================================

#if YUP_EMSCRIPTEN

#include <algorithm>
#include <iostream>
#include <string_view>

#include <yup_events/yup_events.h>

#include <emscripten.h>

// Node environment variables are not visible to getenv, forward GTEST_FILTER (used by ctest runs) explicitly
EM_JS_DEPS (yupTestsMain, "$stringToNewUTF8");
EM_JS (char*, yupTestsGetNodeFilter, (), {
    if (typeof process === "undefined" || ! process.env || ! process.env.GTEST_FILTER)
        return 0;

    return stringToNewUTF8 (process.env.GTEST_FILTER);
});

namespace yup
{

std::function<bool (const String&)>& getGoogleTestChildProcessEntryPoint()
{
    static std::function<bool (const String&)> entryPoint;
    return entryPoint;
}

int runGoogleTests (int argc, char** argv)
{
    int totalShards = 1;
    int shardIndex = 0;

    std::string environmentFilter;
    if (char* nodeFilter = yupTestsGetNodeFilter())
    {
        environmentFilter = std::string ("--gtest_filter=") + nodeFilter;
        free (nodeFilter);
    }

    std::vector<char*> filteredArgv;
    filteredArgv.reserve (argc + 1);
    for (int i = 0; i < argc; ++i)
    {
        const std::string_view arg = argv[i];

        if (arg.starts_with ("--gtest_total_shards="))
            totalShards = std::max (1, std::stoi (std::string (arg.substr (21))));
        else if (arg.starts_with ("--gtest_shard_index="))
            shardIndex = std::stoi (std::string (arg.substr (20)));
        else
            filteredArgv.push_back (argv[i]);
    }

    if (! environmentFilter.empty() && ! filteredArgv.empty())
        filteredArgv.insert (filteredArgv.begin() + 1, environmentFilter.data());

    int filteredArgc = static_cast<int> (filteredArgv.size());
    testing::InitGoogleMock (&filteredArgc, filteredArgv.data());

    int failed = 0;
    yup::ScopedYupInitialiser_GUI yupInitialiser;

    if (totalShards == 1)
    {
        failed = RUN_ALL_TESTS();
    }
    else
    {
        std::cout << "Running shard " << shardIndex << " of " << totalShards << "\n";

        auto* unitTest = ::testing::UnitTest::GetInstance();

        for (int i = 0; i < unitTest->total_test_suite_count(); ++i)
        {
            if (i % totalShards != shardIndex)
                continue;

            ::testing::GTEST_FLAG (filter) = std::string (unitTest->GetTestSuite (i)->name()) + ".*";
            failed += RUN_ALL_TESTS();
        }
    }

    return failed > 0 ? 1 : 0;
}

} // namespace yup

#else

//==============================================================================

#include <iostream>

#include <yup_gui/yup_gui.h>

namespace yup
{

std::function<bool (const String&)>& getGoogleTestChildProcessEntryPoint()
{
    static std::function<bool (const String&)> entryPoint;
    return entryPoint;
}

namespace
{

struct GoogleTestRunnerApplication : yup::YUPApplication
{
    GoogleTestRunnerApplication() = default;

    yup::String getApplicationName() override
    {
        return "yup_tests";
    }

    yup::String getApplicationVersion() override
    {
        return "1.0";
    }

    void initialise (const yup::String& commandLineParameters) override
    {
        if (auto& entryPoint = yup::getGoogleTestChildProcessEntryPoint(); entryPoint && entryPoint (commandLineParameters))
            return;

        // A worker that failed to connect must never run the tests: they would launch more workers
        if (yup::ChildProcessWorker::isWorkerProcess())
        {
            setApplicationReturnValue (1);
            quit();
            return;
        }

        yup::SystemStats::setApplicationCrashHandler ([] (void*)
        {
            auto trace = yup::SystemStats::getStackBacktrace();
            std::fprintf (stderr, "\n=== CRASH ===\n%s\n=== END CRASH ===\n", trace.toRawUTF8());
            std::fflush (stderr);
        });

        yup::Array<char*> argv;

        // GoogleTest re-executes argv[0] for threadsafe death tests.
        auto applicationName = yup::File::getSpecialLocation (yup::File::currentExecutableFile).getFullPathName();
        argv.add (const_cast<char*> (applicationName.toRawUTF8()));

        auto commandLineArgs = getCommandLineParameterArray();
        for (auto& arg : commandLineArgs)
        {
            if (arg.isNotEmpty())
                argv.add (const_cast<char*> (arg.toRawUTF8()));
        }

        argv.add (nullptr);

        int argc = argv.size() - 1;
        testing::InitGoogleMock (&argc, argv.data());

        parseCommandLineSettings (commandLineParameters);

        // Also covers a filter coming from the GTEST_FILTER environment variable (used by ctest runs)
        if (::testing::GTEST_FLAG (filter) != "*")
            shouldUseSingleCall = true;

        testing::TestEventListeners& listeners = testing::UnitTest::GetInstance()->listeners();
        delete listeners.Release (listeners.default_result_printer());

        printer = std::make_unique<CompactPrinter> (*this);
        listeners.Append (printer.get());

        programStart = std::chrono::steady_clock::now();

        if (shouldUseSingleCall)
        {
            // Run all tests with the custom filter in a single call
            yup::MessageManager::callAsync ([this]
            {
                (void) RUN_ALL_TESTS();
                generateXmlReport();
                reportSummary();
            });
        }
        else
        {
            // Run suites individually
            yup::MessageManager::callAsync ([this]
            {
                runNextSuite (0);
            });
        }
    }

    void shutdown() override {}

private:
    struct FailedTest
    {
        std::string name;
        std::string failureDetails;
    };

    struct TestTiming
    {
        std::string name;
        std::chrono::milliseconds duration;
    };

    std::chrono::steady_clock::time_point programStart;
    std::vector<FailedTest> failedTests;
    std::vector<FailedTest> skippedTests;
    std::vector<TestTiming> testTimings;
    int totalTests = 0;
    int passedTests = 0;
    int slowestTests = 10;
    yup::File originalXmlOutputPath;
    bool shouldUseSingleCall = false;
    int totalShards = 1;
    int shardIndex = 0;

    std::unique_ptr<testing::TestEventListener> printer;

    void parseCommandLineSettings (const yup::String& commandLineParameters)
    {
        auto args = yup::StringArray::fromTokens (commandLineParameters, true);
        for (auto& arg : args)
        {
            if (arg.startsWith ("--gtest_filter=") && arg != "--gtest_filter=*")
            {
                shouldUseSingleCall = true;
                std::cout << "Filter specified: " << arg << std::endl;
            }
            else if (arg.startsWith ("--gtest_repeat="))
            {
                shouldUseSingleCall = true;
                std::cout << "Repeat specified: " << arg << std::endl;
            }
            else if (arg == "--gtest_shuffle")
            {
                shouldUseSingleCall = true;
                std::cout << "Shuffle mode enabled" << std::endl;
            }
            else if (arg.startsWith ("--gtest_random_seed="))
            {
                shouldUseSingleCall = true;
                std::cout << "Random seed specified: " << arg << std::endl;
            }
            else if (arg == "--gtest_break_on_failure")
            {
                shouldUseSingleCall = true;
                std::cout << "Break on failure enabled" << std::endl;
            }
            else if (arg.startsWith ("--gtest_catch_exceptions="))
            {
                shouldUseSingleCall = true;
                std::cout << "Exception handling specified: " << arg << std::endl;
            }
            else if (arg.startsWith ("--gtest_color="))
            {
                std::cout << "Color output specified: " << arg << std::endl;
            }
            else if (arg.startsWith ("--gtest_total_shards="))
            {
                totalShards = std::max (1, arg.fromFirstOccurrenceOf ("=", false, false).getIntValue());
                std::cout << "Total shards: " << totalShards << std::endl;
            }
            else if (arg.startsWith ("--gtest_shard_index="))
            {
                shardIndex = arg.fromFirstOccurrenceOf ("=", false, false).getIntValue();
                std::cout << "Shard index: " << shardIndex << std::endl;
            }
            else if (arg == "--gtest_list_tests")
            {
                shouldUseSingleCall = true;
                std::cout << "List tests mode enabled" << std::endl;
            }
            else if (arg.startsWith ("--slowest_count="))
            {
                slowestTests = std::max (0, arg.fromFirstOccurrenceOf ("=", false, false).getIntValue());
                std::cout << "Slowest tests printed: " << slowestTests << std::endl;
            }
        }

        parseXmlOutputSetting();
    }

    /** Takes over the XML report requested with --gtest_output or the GTEST_OUTPUT environment
        variable: gtest would rewrite it after every suite run individually, keeping the last only. */
    void parseXmlOutputSetting()
    {
        const yup::String output (::testing::GTEST_FLAG (output));
        if (! output.startsWith ("xml"))
            return;

        auto& listeners = testing::UnitTest::GetInstance()->listeners();
        delete listeners.Release (listeners.default_xml_generator());

        auto xmlPath = output.fromFirstOccurrenceOf (":", false, false);
        if (xmlPath.isEmpty() || xmlPath.endsWithChar ('/') || xmlPath.endsWithChar ('\\'))
        {
            const auto executableName = yup::File::getSpecialLocation (yup::File::currentExecutableFile).getFileNameWithoutExtension();
            xmlPath += executableName + ".xml";
        }

        if (yup::File::isAbsolutePath (xmlPath))
            originalXmlOutputPath = yup::File (xmlPath);
        else
            originalXmlOutputPath = yup::File::getCurrentWorkingDirectory().getChildFile (xmlPath);

        originalXmlOutputPath.getParentDirectory().createDirectory();

        std::cout << "Will generate XML report to: " << originalXmlOutputPath.getFullPathName() << std::endl;
    }

    void runNextSuite (int suiteIndex)
    {
        auto* unitTest = ::testing::UnitTest::GetInstance();

        while (suiteIndex < unitTest->total_test_suite_count() && suiteIndex % totalShards != shardIndex)
            ++suiteIndex;

        if (suiteIndex >= unitTest->total_test_suite_count())
        {
            generateXmlReport();
            reportSummary();
            return;
        }

        auto* testSuite = unitTest->GetTestSuite (suiteIndex);
        std::string suiteName = testSuite->name();
        ::testing::GTEST_FLAG (filter) = suiteName + ".*";

        yup::MessageManager::callAsync ([this, suiteIndex, suiteName]
        {
            (void) RUN_ALL_TESTS();

            runNextSuite (suiteIndex + 1);
        });
    }

    void generateXmlReport()
    {
        if (originalXmlOutputPath == yup::File())
            return;

        std::cout << "\n========================================\n";

        try
        {
            auto testsuites = std::make_unique<yup::XmlElement> ("testsuites");

            int totalTests = 0;
            int totalFailures = 0;
            int totalErrors = 0;
            double totalTime = 0.0;

            for (const auto& suiteResult : allSuiteResults)
            {
                auto testsuite = new yup::XmlElement ("testsuite");
                testsuite->setAttribute ("name", yup::String (suiteResult.name));
                testsuite->setAttribute ("tests", suiteResult.tests);
                testsuite->setAttribute ("failures", suiteResult.failures);
                testsuite->setAttribute ("skipped", suiteResult.skipped);
                testsuite->setAttribute ("errors", suiteResult.errors);
                testsuite->setAttribute ("time", suiteResult.timeSeconds);

                for (const auto& testCase : suiteResult.testCases)
                {
                    auto testcase = new yup::XmlElement ("testcase");
                    testcase->setAttribute ("name", yup::String (testCase.name));
                    testcase->setAttribute ("classname", yup::String (testCase.className));
                    testcase->setAttribute ("time", testCase.timeSeconds);

                    if (testCase.skipped)
                    {
                        auto skipped = new yup::XmlElement ("skipped");
                        skipped->setAttribute ("message", yup::String (testCase.failureMessage));
                        testcase->addChildElement (skipped);
                    }
                    else if (! testCase.passed && ! testCase.failureMessage.empty())
                    {
                        auto failure = new yup::XmlElement ("failure");
                        failure->setAttribute ("message", "Test failed");
                        failure->setAttribute ("type", "");
                        failure->addTextElement (yup::String (testCase.failureMessage));
                        testcase->addChildElement (failure);
                    }

                    testsuite->addChildElement (testcase);
                }

                testsuites->addChildElement (testsuite);

                totalTests += suiteResult.tests;
                totalFailures += suiteResult.failures;
                totalErrors += suiteResult.errors;
                totalTime += suiteResult.timeSeconds;
            }

            testsuites->setAttribute ("tests", totalTests);
            testsuites->setAttribute ("failures", totalFailures);
            testsuites->setAttribute ("errors", totalErrors);
            testsuites->setAttribute ("time", totalTime);
            testsuites->setAttribute ("name", "AllTests");
            testsuites->writeTo (originalXmlOutputPath);

            std::cout << "Generating XML report (" << allSuiteResults.size()
                      << " suites): " << originalXmlOutputPath.getFullPathName() << std::endl;
        }
        catch (...)
        {
            std::cout << "Warning: Failed to generate XML report" << std::endl;
        }
    }

    void reportSummary()
    {
        auto totalElapsed = std::chrono::steady_clock::now() - programStart;

        if (! failedTests.empty())
        {
            std::cout << "\n========================================\n";
            std::cout << "*** FAILURES (" << failedTests.size() << "):\n";
            for (const auto& fail : failedTests)
                std::cout << "\n*** " << fail.name << "\n"
                          << fail.failureDetails << "\n";
        }

        if (! skippedTests.empty())
        {
            std::cout << "\n========================================\n";
            std::cout << "SKIPPED (" << skippedTests.size() << "):\n";
            for (const auto& skipped : skippedTests)
                std::cout << "  " << skipped.name << ": " << skipped.failureDetails << "\n";
        }

        if (slowestTests > 0)
        {
            std::cout << "\n========================================\n";
            std::cout << "SLOWEST TESTS (top " << slowestTests << "):\n";

            std::sort (testTimings.begin(), testTimings.end(), [] (const TestTiming& a, const TestTiming& b)
            {
                return a.duration > b.duration;
            });

            const size_t topCount = std::min (testTimings.size(), size_t (slowestTests));
            for (size_t i = 0; i < topCount; ++i)
                std::cout << "  " << (i + 1) << ". " << testTimings[i].name
                          << " (" << testTimings[i].duration.count() << " ms)\n";
        }

        std::cout << "\n========================================\n";
        std::cout << "RESULT: "
                  << (failedTests.empty() ? "ALL PASSED" : "SOME FAILED")
                  << " (" << passedTests << "/" << totalTests << " tests, " << skippedTests.size() << " skipped) in "
                  << std::chrono::duration_cast<std::chrono::milliseconds> (totalElapsed).count()
                  << " ms\n";

        std::cout.flush();

        setApplicationReturnValue (failedTests.empty() ? 0 : 1);

        if (printer != nullptr)
        {
            testing::UnitTest::GetInstance()->listeners().Release (printer.get());
            printer.reset();
        }

        quit();
    }

    struct TestCaseResult
    {
        std::string name;
        std::string className;
        bool passed;
        bool skipped;
        double timeSeconds;
        std::string failureMessage;
    };

    struct TestSuiteResult
    {
        std::string name;
        int tests = 0;
        int failures = 0;
        int skipped = 0;
        int errors = 0;
        double timeSeconds = 0.0;
        std::vector<TestCaseResult> testCases;
    };

    std::vector<TestSuiteResult> allSuiteResults;
    TestSuiteResult* currentSuite = nullptr;

    struct CompactPrinter : testing::EmptyTestEventListener
    {
        explicit CompactPrinter (GoogleTestRunnerApplication& app)
            : owner (app)
        {
        }

        void OnTestSuiteStart (const testing::TestSuite& test_suite) override
        {
            owner.allSuiteResults.emplace_back();
            owner.currentSuite = &owner.allSuiteResults.back();
            owner.currentSuite->name = test_suite.name();

            suiteStartTime = std::chrono::steady_clock::now();
        }

        void OnTestSuiteEnd (const testing::TestSuite& test_suite) override
        {
            ignoreUnused (test_suite);

            if (owner.currentSuite)
            {
                auto suiteElapsed = std::chrono::steady_clock::now() - suiteStartTime;
                owner.currentSuite->timeSeconds = std::chrono::duration<double> (suiteElapsed).count();
                owner.currentSuite = nullptr;
            }
        }

        void OnTestStart (const testing::TestInfo& info) override
        {
            testStart = std::chrono::steady_clock::now();
            failureStream.str ("");
            failureStream.clear();
            skipReason.clear();

            std::ostringstream line;
            line << (std::string (info.test_suite_name()) + "." + info.name());

            std::cout << "--- " << line.str() << " ";
            std::cout.flush();
        }

        void OnTestPartResult (const testing::TestPartResult& result) override
        {
            if (result.failed() && failureStream)
            {
                // A failure with no location, such as an exception escaping the test, has no file name
                if (const auto* fileName = result.file_name())
                    failureStream << fileName << ":" << result.line_number() << ": ";

                failureStream << result.summary() << '\n';
            }
            else if (result.skipped())
            {
                skipReason = yup::String::fromUTF8 (result.message()).trim().toStdString();
            }
        }

        void OnTestEnd (const testing::TestInfo& info) override
        {
            auto elapsed = std::chrono::steady_clock::now() - testStart;
            auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds> (elapsed).count();
            auto elapsedSeconds = std::chrono::duration<double> (elapsed).count();

            owner.totalTests++;

            std::ostringstream line;
            line << (std::string (info.test_suite_name()) + "." + info.name());

            bool testPassed = ! info.result()->Failed();
            bool testSkipped = testPassed && info.result()->Skipped();

            owner.testTimings.push_back (TestTiming { line.str(), std::chrono::milliseconds (elapsedMs) });

            if (testSkipped)
            {
                std::cout << "--- SKIP (" << elapsedMs << " ms): " << skipReason << '\n';
                owner.skippedTests.push_back ({ line.str(), skipReason });
            }
            else if (testPassed)
            {
                std::cout << "--- PASS (" << elapsedMs << " ms)" << '\n';
                owner.passedTests++;
            }
            else
            {
                std::cout << "*** FAIL (" << elapsedMs << " ms)" << '\n';
                std::cout << failureStream.str() << '\n';

                owner.failedTests.push_back ({ line.str(), failureStream.str() });
            }

            std::cout.flush();

            if (owner.currentSuite)
            {
                TestCaseResult testCase;
                testCase.name = info.name();
                testCase.className = info.test_suite_name();
                testCase.passed = testPassed;
                testCase.skipped = testSkipped;
                testCase.timeSeconds = elapsedSeconds;
                testCase.failureMessage = testSkipped ? skipReason : (testPassed ? "" : failureStream.str());

                owner.currentSuite->testCases.push_back (testCase);
                owner.currentSuite->tests++;
                if (testSkipped)
                    owner.currentSuite->skipped++;
                if (! testPassed)
                    owner.currentSuite->failures++;
            }
        }

    private:
        GoogleTestRunnerApplication& owner;
        std::chrono::steady_clock::time_point testStart;
        std::chrono::steady_clock::time_point suiteStartTime;
        std::stringstream failureStream;
        std::string skipReason;
    };
};

} // namespace

YUPApplicationBase* createGoogleTestRunnerApplication()
{
    return new GoogleTestRunnerApplication();
}

int runGoogleTests (int argc, char** argv)
{
    YUPApplicationBase::createInstance = &createGoogleTestRunnerApplication;

#if YUP_WINDOWS
    // On Windows the argv-less entry reads the command line itself, and the
    // argc/argv overload of YUPApplicationBase::main is not available there.
    ignoreUnused (argc, argv);
    return YUPApplicationBase::main();
#else
    return YUPApplicationBase::main (argc, const_cast<const char**> (argv));
#endif
}

} // namespace yup

#endif
