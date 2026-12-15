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

#include <yup_core/yup_core.h>

#include <gtest/gtest.h>

#include <chrono>
#include <iostream>
#include <vector>

#if YUP_MAC || YUP_IOS
#include <malloc/malloc.h>
#elif YUP_WINDOWS || YUP_LINUX || YUP_ANDROID
#include <malloc.h>
#endif

using namespace yup;

//==============================================================================
/** Measures the hot operations of NamedValueSet at several sizes.

    Disabled by default, run it in Release with:
    GTEST_ALSO_RUN_DISABLED_TESTS=1 just test Release "*NamedValueSetBenchmark*" yup_core
*/
class NamedValueSetBenchmarkTests : public ::testing::Test
{
protected:
    static constexpr int numRuns = 5;
    static constexpr int numNames = 4096;

    // Long enough that the branch predictor can't learn the order of the lookups
    static constexpr int numLookups = 1 << 16;

    template <class F>
    static double measureSeconds (F&& run)
    {
        auto best = std::numeric_limits<double>::max();

        for (int i = 0; i < numRuns; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            run();
            best = jmin (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count());
        }

        return best;
    }

    static int iterationsFor (int numEntries)
    {
        return jlimit (20000, 2000000, 8000000 / numEntries);
    }

    static String column (const String& text)
    {
        return text.paddedLeft (' ', 12);
    }

    static String nanoseconds (double seconds, double divisor)
    {
        return column (String (seconds * 1.0e9 / divisor, 2));
    }

    /** The bytes the allocator hands out for the values of a set, which start at begin(). */
    static String bytesPerEntry (const NamedValueSet& set)
    {
        [[maybe_unused]] auto* block = const_cast<void*> (static_cast<const void*> (set.begin()));

#if YUP_MAC || YUP_IOS
        const auto bytes = malloc_size (block);
#elif YUP_WINDOWS
        const auto bytes = _msize (block);
#elif YUP_LINUX || YUP_ANDROID
        const auto bytes = malloc_usable_size (block);
#else
        const auto bytes = size_t (0);
#endif

        return column (bytes != 0 ? String ((double) bytes / set.size(), 2) : String ("n/a"));
    }

    static inline volatile int64 sink = 0;
};

//==============================================================================
TEST_F (NamedValueSetBenchmarkTests, DISABLED_HotOperations)
{
    constexpr int sizes[] = { 1, 4, 8, 16, 64, 256, 4096 };

    std::vector<Identifier> names, misses;

    for (int i = 0; i < numNames; ++i)
    {
        names.push_back (Identifier ("benchmarkValue" + String (i)));
        misses.push_back (Identifier ("benchmarkMiss" + String (i)));
    }

    std::cout << "\n  |==== BENCH ==== (NamedValueSet, ns/op, best of " << numRuns << ")\n  "
              << column ("entries") << column ("hit") << column ("miss") << column ("set")
              << column ("append") << column ("remove+add") << column ("copy")
              << column ("bytes/entry") << column ("(copied)") << "\n";

    for (const auto numEntries : sizes)
    {
        Random random (numEntries);
        std::vector<Identifier> lookups, missedLookups;

        for (int i = 0; i < numLookups; ++i)
        {
            lookups.push_back (names[(size_t) random.nextInt (numEntries)]);
            missedLookups.push_back (misses[(size_t) random.nextInt (numNames)]);
        }

        NamedValueSet set;

        for (int i = 0; i < numEntries; ++i)
            set.set (names[(size_t) i], i);

        const auto iterations = iterationsFor (numEntries);
        const auto rounds = jmax (1, iterations / numEntries);

        const auto hit = measureSeconds ([&]
        {
            int64 found = 0;

            for (int i = 0; i < iterations; ++i)
                found += set.getVarPointer (lookups[(size_t) (i & (numLookups - 1))]) != nullptr ? 1 : 0;

            sink = sink + found;
        });

        const auto miss = measureSeconds ([&]
        {
            int64 found = 0;

            for (int i = 0; i < iterations; ++i)
                found += set.contains (missedLookups[(size_t) (i & (numLookups - 1))]) ? 1 : 0;

            sink = sink + found + 1;
        });

        auto scratch = set;

        const auto setExisting = measureSeconds ([&]
        {
            for (int i = 0; i < iterations; ++i)
                scratch.set (lookups[(size_t) (i & (numLookups - 1))], i);
        });

        const auto append = measureSeconds ([&]
        {
            for (int round = 0; round < rounds; ++round)
            {
                NamedValueSet filled;

                for (int i = 0; i < numEntries; ++i)
                    filled.set (names[(size_t) i], i);

                sink = sink + filled.size();
            }
        });

        const auto removeAndAdd = measureSeconds ([&]
        {
            for (int i = 0; i < iterations; ++i)
            {
                const auto& name = lookups[(size_t) (i & (numLookups - 1))];
                scratch.remove (name);
                scratch.set (name, i);
            }
        });

        const auto copy = measureSeconds ([&]
        {
            for (int round = 0; round < rounds; ++round)
            {
                const NamedValueSet copied (set);
                sink = sink + copied.size();
            }
        });

        const NamedValueSet copied (set);

        std::cout << "  " << column (String (numEntries))
                  << nanoseconds (hit, iterations) << nanoseconds (miss, iterations) << nanoseconds (setExisting, iterations)
                  << nanoseconds (append, (double) rounds * numEntries) << nanoseconds (removeAndAdd, iterations) << nanoseconds (copy, rounds)
                  << bytesPerEntry (set) << bytesPerEntry (copied) << "\n";

        EXPECT_EQ (scratch.size(), numEntries);
    }

    EXPECT_NE (sink, 0);
}
