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

#include <algorithm>
#include <utility>
#include <vector>

using namespace yup;

//==============================================================================
class NamedValueSetTests : public ::testing::Test
{
protected:
    using Reference = std::vector<std::pair<Identifier, var>>;

    static Identifier makeName (int index)
    {
        // Insert in lexical order so the sorted StringPool doesn't shift thousands of unrelated names.
        return Identifier ("namedValue" + String (index).paddedLeft ('0', 5));
    }

    static std::vector<Identifier> makeNames (int numNames)
    {
        std::vector<Identifier> names;
        names.reserve ((size_t) numNames);

        for (int i = 0; i < numNames; ++i)
            names.push_back (makeName (i));

        return names;
    }

    static auto findIn (Reference& reference, const Identifier& name)
    {
        return std::find_if (reference.begin(), reference.end(), [&] (const auto& entry)
        {
            return entry.first == name;
        });
    }

    /** Applies set() to both, expecting the return value of the set to follow the reference. */
    static void setBoth (NamedValueSet& set, Reference& reference, Identifier name, const var& value)
    {
        const auto existing = findIn (reference, name);
        const auto expectChange = existing == reference.end() || ! existing->second.equalsWithSameType (value);

        if (existing == reference.end())
            reference.emplace_back (name, value);
        else
            existing->second = value;

        ASSERT_EQ (set.set (name, value), expectChange) << name.toString();
    }

    /** Applies remove() to both, expecting the return value of the set to follow the reference. */
    static void removeBoth (NamedValueSet& set, Reference& reference, Identifier name)
    {
        const auto existing = findIn (reference, name);
        const auto expectRemoval = existing != reference.end();

        if (expectRemoval)
            reference.erase (existing);

        ASSERT_EQ (set.remove (name), expectRemoval) << name.toString();
    }

    static void expectMatches (const NamedValueSet& set, const Reference& reference)
    {
        ASSERT_EQ (set.size(), (int) reference.size());
        ASSERT_EQ (set.isEmpty(), reference.empty());
        ASSERT_EQ ((int) (set.end() - set.begin()), (int) reference.size());

        int index = 0;
        for (const auto& [name, value] : reference)
        {
            ASSERT_EQ (set.getName (index), name) << "index " << index;
            ASSERT_TRUE (set.getValueAt (index).equalsWithSameType (value)) << "index " << index;
            ASSERT_EQ (set.indexOf (name), index) << name.toString();
            ASSERT_TRUE (set.contains (name)) << name.toString();
            ASSERT_EQ (set.getVarPointer (name), set.getVarPointerAt (index)) << name.toString();
            ASSERT_TRUE (set[name].equalsWithSameType (value)) << name.toString();
            ++index;
        }
    }

    static void expectMissing (const NamedValueSet& set, const Identifier& name)
    {
        ASSERT_FALSE (set.contains (name)) << name.toString();
        ASSERT_EQ (set.indexOf (name), -1) << name.toString();
        ASSERT_EQ (set.getVarPointer (name), nullptr) << name.toString();
        ASSERT_TRUE (set[name].isVoid()) << name.toString();
    }
};

//==============================================================================
TEST_F (NamedValueSetTests, StartsEmpty)
{
    const NamedValueSet set;

    EXPECT_EQ (set.size(), 0);
    EXPECT_TRUE (set.isEmpty());
    EXPECT_EQ (set.begin(), set.end());
    EXPECT_FALSE (set.contains ("anything"));
    EXPECT_EQ (set.indexOf ("anything"), -1);
    EXPECT_EQ (set.getVarPointer ("anything"), nullptr);
    EXPECT_TRUE (set["anything"].isVoid());
}

TEST_F (NamedValueSetTests, SetsAndReadsValues)
{
    NamedValueSet set;

    EXPECT_TRUE (set.set ("number", 42));
    EXPECT_TRUE (set.set ("text", "hello"));

    const var flag (true);
    EXPECT_TRUE (set.set ("flag", flag));

    EXPECT_EQ (set.size(), 3);
    EXPECT_FALSE (set.isEmpty());
    EXPECT_EQ ((int) set["number"], 42);
    EXPECT_EQ (set["text"].toString(), "hello");
    EXPECT_TRUE ((bool) set["flag"]);
    EXPECT_TRUE (set["missing"].isVoid());

    EXPECT_EQ ((int) set.getWithDefault ("number", 7), 42);
    EXPECT_EQ ((int) set.getWithDefault ("missing", 7), 7);
}

TEST_F (NamedValueSetTests, SetReportsWhetherTheValueChanged)
{
    NamedValueSet set;

    EXPECT_TRUE (set.set ("value", 1));
    EXPECT_FALSE (set.set ("value", 1));
    EXPECT_TRUE (set.set ("value", 2));

    const var sameValue (2);
    EXPECT_FALSE (set.set ("value", sameValue));

    // An equal value of another type still replaces the stored one
    EXPECT_TRUE (set.set ("value", 2.0));
    EXPECT_TRUE (set["value"].isDouble());

    const var asText ("2");
    EXPECT_TRUE (set.set ("value", asText));
    EXPECT_TRUE (set["value"].isString());

    EXPECT_EQ (set.size(), 1);
}

TEST_F (NamedValueSetTests, FindsValuesByNameAndIndex)
{
    NamedValueSet set;
    set.set ("first", 1);
    set.set ("second", 2);
    set.set ("third", 3);

    EXPECT_TRUE (set.contains ("second"));
    EXPECT_FALSE (set.contains ("fourth"));

    EXPECT_EQ (set.indexOf ("first"), 0);
    EXPECT_EQ (set.indexOf ("second"), 1);
    EXPECT_EQ (set.indexOf ("third"), 2);
    EXPECT_EQ (set.indexOf ("fourth"), -1);

    EXPECT_EQ (set.getName (0), Identifier ("first"));
    EXPECT_EQ (set.getName (2), Identifier ("third"));
    EXPECT_EQ ((int) set.getValueAt (1), 2);
}

TEST_F (NamedValueSetTests, VarPointersReachTheStoredValues)
{
    NamedValueSet set;
    set.set ("first", 1);
    set.set ("second", 2);

    auto* second = set.getVarPointer ("second");
    ASSERT_NE (second, nullptr);
    EXPECT_EQ (second, set.getVarPointerAt (1));

    *second = 20;
    EXPECT_EQ ((int) set["second"], 20);

    const auto& constSet = set;
    EXPECT_EQ (constSet.getVarPointer ("second"), second);
    EXPECT_EQ (constSet.getVarPointerAt (1), second);
    EXPECT_EQ (constSet.getVarPointer ("missing"), nullptr);
    EXPECT_EQ (set.getVarPointer ("missing"), nullptr);
}

TEST_F (NamedValueSetTests, VarPointerAtReturnsNullOutOfRange)
{
    NamedValueSet set;
    EXPECT_EQ (set.getVarPointerAt (0), nullptr);

    set.set ("first", 1);
    set.set ("second", 2);

    const auto& constSet = set;
    EXPECT_NE (set.getVarPointerAt (1), nullptr);
    EXPECT_EQ (set.getVarPointerAt (-1), nullptr);
    EXPECT_EQ (set.getVarPointerAt (2), nullptr);
    EXPECT_EQ (constSet.getVarPointerAt (-1), nullptr);
    EXPECT_EQ (constSet.getVarPointerAt (2), nullptr);
}

TEST_F (NamedValueSetTests, RemovesFirstMiddleLastAndMissing)
{
    const auto names = makeNames (5);

    NamedValueSet set;
    Reference reference;

    for (int i = 0; i < 5; ++i)
        setBoth (set, reference, names[(size_t) i], i);

    removeBoth (set, reference, names[0]);
    expectMatches (set, reference);

    removeBoth (set, reference, names[2]);
    expectMatches (set, reference);

    removeBoth (set, reference, names[4]);
    expectMatches (set, reference);

    removeBoth (set, reference, names[4]);
    removeBoth (set, reference, Identifier ("neverAdded"));
    expectMatches (set, reference);

    ASSERT_EQ (set.size(), 2);
    EXPECT_EQ (set.getName (0), names[1]);
    EXPECT_EQ (set.getName (1), names[3]);
}

TEST_F (NamedValueSetTests, KeepsInsertionOrderAfterMixedSetAndRemove)
{
    NamedValueSet set;
    set.set ("a", 1);
    set.set ("b", 2);
    set.set ("c", 3);
    set.set ("a", 10);
    EXPECT_TRUE (set.remove ("b"));
    set.set ("d", 4);
    set.set ("b", 20);
    set.set ("c", 30);

    ASSERT_EQ (set.size(), 4);
    EXPECT_EQ (set.getName (0), Identifier ("a"));
    EXPECT_EQ (set.getName (1), Identifier ("c"));
    EXPECT_EQ (set.getName (2), Identifier ("d"));
    EXPECT_EQ (set.getName (3), Identifier ("b"));

    EXPECT_EQ ((int) set.getValueAt (0), 10);
    EXPECT_EQ ((int) set.getValueAt (1), 30);
    EXPECT_EQ ((int) set.getValueAt (2), 4);
    EXPECT_EQ ((int) set.getValueAt (3), 20);
}

TEST_F (NamedValueSetTests, ClearRemovesEverything)
{
    NamedValueSet set;

    for (int i = 0; i < 20; ++i)
        set.set (makeName (i), i);

    set.clear();

    EXPECT_TRUE (set.isEmpty());
    EXPECT_EQ (set.begin(), set.end());
    expectMissing (set, makeName (3));

    set.clear();
    EXPECT_TRUE (set.isEmpty());

    EXPECT_TRUE (set.set (makeName (3), 3));
    EXPECT_EQ (set.size(), 1);
    EXPECT_EQ (set.indexOf (makeName (3)), 0);
}

TEST_F (NamedValueSetTests, CopiesAreIndependent)
{
    const auto names = makeNames (30);

    for (const auto numValues : { 0, 3, 30 })
    {
        NamedValueSet original;
        Reference reference;

        for (int i = 0; i < numValues; ++i)
            setBoth (original, reference, names[(size_t) i], i);

        NamedValueSet copy (original);
        expectMatches (copy, reference);
        EXPECT_TRUE (copy == original);

        NamedValueSet assigned;
        assigned.set ("stale", 1);
        assigned = original;
        expectMatches (assigned, reference);
        expectMissing (assigned, "stale");

        copy.set ("addedToCopy", 1);
        assigned.clear();
        expectMatches (original, reference);
        expectMissing (original, "addedToCopy");

        auto& self = copy;
        copy = self;
        EXPECT_EQ (copy.size(), numValues + 1);
        EXPECT_TRUE (copy.contains ("addedToCopy"));
    }
}

TEST_F (NamedValueSetTests, MovesTransferTheValues)
{
    const auto names = makeNames (30);

    for (const auto numValues : { 0, 3, 30 })
    {
        NamedValueSet original;
        Reference reference;

        for (int i = 0; i < numValues; ++i)
            setBoth (original, reference, names[(size_t) i], i);

        NamedValueSet moved (std::move (original));
        expectMatches (moved, reference);

        NamedValueSet assigned;
        assigned.set ("stale", 1);
        assigned = std::move (moved);
        expectMatches (assigned, reference);
        expectMissing (assigned, "stale");

        setBoth (assigned, reference, "addedAfterMove", 1);
        expectMatches (assigned, reference);
    }
}

TEST_F (NamedValueSetTests, ConstructsFromInitializerList)
{
    const NamedValueSet empty {};
    EXPECT_TRUE (empty.isEmpty());

    const NamedValueSet set { { "first", 1 }, { "second", "two" }, { "third", 3.0 } };

    ASSERT_EQ (set.size(), 3);
    EXPECT_EQ (set.getName (0), Identifier ("first"));
    EXPECT_EQ (set.getName (1), Identifier ("second"));
    EXPECT_EQ (set.getName (2), Identifier ("third"));
    EXPECT_EQ ((int) set["first"], 1);
    EXPECT_EQ (set["second"].toString(), "two");
    EXPECT_EQ ((double) set["third"], 3.0);
}

TEST_F (NamedValueSetTests, DuplicateNamesKeepEveryEntryAndFindTheFirst)
{
    const auto expectTheFirstIsFound = [] (NamedValueSet set)
    {
        const auto last = set.size() - 1;
        ASSERT_GE (last, 1);
        EXPECT_EQ (set.getName (0), Identifier ("twice"));
        EXPECT_EQ (set.getName (last), Identifier ("twice"));
        EXPECT_EQ (set.indexOf ("twice"), 0);
        EXPECT_EQ ((int) set["twice"], 1);

        EXPECT_TRUE (set.set ("twice", 10));
        EXPECT_EQ ((int) set.getValueAt (0), 10);
        EXPECT_EQ ((int) set.getValueAt (last), 2);

        EXPECT_TRUE (set.remove ("twice"));
        EXPECT_EQ (set.size(), last);
        EXPECT_EQ (set.indexOf ("twice"), last - 1);
        EXPECT_EQ ((int) set["twice"], 2);

        EXPECT_TRUE (set.remove ("twice"));
        expectMissing (set, "twice");
        EXPECT_FALSE (set.remove ("twice"));
        EXPECT_EQ (set.size(), last - 1);
    };

    expectTheFirstIsFound ({ { "twice", 1 }, { "twice", 2 } });

    expectTheFirstIsFound ({ { "twice", 1 }, { "a", 0 }, { "b", 0 }, { "c", 0 }, { "d", 0 }, { "e", 0 }, { "f", 0 }, { "g", 0 }, { "h", 0 }, { "i", 0 }, { "j", 0 }, { "k", 0 }, { "twice", 2 } });
}

TEST_F (NamedValueSetTests, EqualityCountsRepeatedPairsRegardlessOfOrder)
{
    const NamedValueSet first { { "a", 1 }, { "b", 2 }, { "a", 3 } };
    const NamedValueSet reordered { { "a", 3 }, { "a", 1 }, { "b", 2 } };
    const NamedValueSet repeated { { "b", 2 }, { "a", 1 }, { "a", 1 } };
    EXPECT_EQ (first, reordered);
    EXPECT_EQ (reordered, first);
    EXPECT_NE (repeated, first);
    EXPECT_NE (first, repeated);
}

TEST_F (NamedValueSetTests, EqualityIgnoresOrder)
{
    const NamedValueSet ordered { { "a", 1 }, { "b", 2 }, { "c", 3 } };
    const NamedValueSet shuffled { { "c", 3 }, { "a", 1 }, { "b", 2 } };
    const NamedValueSet sameOrder { { "a", 1 }, { "b", 2 }, { "c", 3 } };

    EXPECT_TRUE (ordered == sameOrder);
    EXPECT_TRUE (ordered == shuffled);
    EXPECT_TRUE (shuffled == ordered);
    EXPECT_FALSE (ordered != shuffled);

    const NamedValueSet otherValue { { "c", 3 }, { "a", 1 }, { "b", 20 } };
    const NamedValueSet otherName { { "c", 3 }, { "a", 1 }, { "d", 2 } };
    const NamedValueSet shorter { { "a", 1 }, { "b", 2 } };

    EXPECT_TRUE (ordered != otherValue);
    EXPECT_TRUE (ordered != otherName);
    EXPECT_TRUE (ordered != shorter);
    EXPECT_TRUE (shorter != ordered);

    EXPECT_TRUE (NamedValueSet() == NamedValueSet());
    EXPECT_TRUE (ordered != NamedValueSet());
}

TEST_F (NamedValueSetTests, IteratesInInsertionOrder)
{
    NamedValueSet set;
    Reference reference;

    for (int i = 0; i < 12; ++i)
        setBoth (set, reference, makeName (i), i * 2);

    size_t index = 0;
    for (const auto& entry : set)
    {
        ASSERT_LT (index, reference.size());
        EXPECT_EQ (entry.name, reference[index].first);
        EXPECT_TRUE (entry.value.equalsWithSameType (reference[index].second));
        ++index;
    }

    EXPECT_EQ (index, reference.size());
}

TEST_F (NamedValueSetTests, RoundTripsThroughXmlAttributes)
{
    const MemoryBlock block ("binary\0data", 11);

    NamedValueSet set;
    set.set ("text", "hello");
    set.set ("number", 42);
    set.set ("blob", var (block));

    XmlElement xml ("VALUES");
    set.copyToXmlAttributes (xml);

    EXPECT_EQ (xml.getNumAttributes(), 3);
    EXPECT_EQ (xml.getStringAttribute ("text"), "hello");
    EXPECT_EQ (xml.getStringAttribute ("number"), "42");
    EXPECT_TRUE (xml.hasAttribute ("base64:blob"));
    EXPECT_FALSE (xml.hasAttribute ("blob"));

    NamedValueSet restored;
    restored.set ("stale", 1);
    restored.setFromXmlAttributes (xml);

    ASSERT_EQ (restored.size(), 3);
    expectMissing (restored, "stale");
    EXPECT_EQ (restored.getName (0), Identifier ("text"));
    EXPECT_EQ (restored.getName (1), Identifier ("number"));
    EXPECT_EQ (restored.getName (2), Identifier ("blob"));

    EXPECT_EQ (restored["text"].toString(), "hello");
    EXPECT_TRUE (restored["number"].isString());
    EXPECT_EQ ((int) restored["number"], 42);

    const auto* restoredBlock = restored["blob"].getBinaryData();
    ASSERT_NE (restoredBlock, nullptr);
    EXPECT_TRUE (*restoredBlock == block);
}

TEST_F (NamedValueSetTests, ReadsXmlAttributesAsGiven)
{
    const MemoryBlock block ("payload", 7);

    XmlElement xml ("VALUES");
    xml.setAttribute ("data", "plain");
    xml.setAttribute ("base64:broken", "not base64");
    xml.setAttribute ("base64:data", block.toBase64Encoding());

    for (int i = 0; i < 20; ++i)
        xml.setAttribute (makeName (i), i);

    NamedValueSet set;
    set.setFromXmlAttributes (xml);

    ASSERT_EQ (set.size(), 23);

    // Text that is not valid base64 stays a string under the whole attribute name
    EXPECT_EQ (set.getName (1), Identifier ("base64:broken"));
    EXPECT_EQ (set["base64:broken"].toString(), "not base64");

    // A decoded name can repeat a plain one: both are kept and the first is found
    EXPECT_EQ (set.getName (0), Identifier ("data"));
    EXPECT_EQ (set.getName (2), Identifier ("data"));
    EXPECT_EQ (set.indexOf ("data"), 0);
    EXPECT_EQ (set["data"].toString(), "plain");
    ASSERT_NE (set.getValueAt (2).getBinaryData(), nullptr);
    EXPECT_TRUE (*set.getValueAt (2).getBinaryData() == block);

    EXPECT_EQ (set.indexOf (makeName (19)), 22);
    EXPECT_EQ ((int) set[makeName (19)], 19);

    set.setFromXmlAttributes (XmlElement ("EMPTY"));
    EXPECT_TRUE (set.isEmpty());
}

//==============================================================================
TEST_F (NamedValueSetTests, FitsInAPointerAndTwoInts)
{
    EXPECT_LE (sizeof (NamedValueSet), sizeof (void*) + 2 * sizeof (int));
}

TEST_F (NamedValueSetTests, GrowsPastTheLinearScanAndBack)
{
    constexpr int numValues = 48;
    const auto names = makeNames (numValues + 1);

    NamedValueSet set;
    Reference reference;

    for (int i = 0; i < numValues; ++i)
    {
        setBoth (set, reference, names[(size_t) i], i);
        expectMatches (set, reference);
        expectMissing (set, names[(size_t) numValues]);
    }

    for (int i = 0; i < numValues; ++i)
    {
        const auto fromFront = (i % 3) != 0;
        removeBoth (set, reference, fromFront ? reference.front().first : reference.back().first);
        expectMatches (set, reference);
        expectMissing (set, names[(size_t) numValues]);
    }

    EXPECT_TRUE (set.isEmpty());

    for (int i = 0; i < numValues; ++i)
        setBoth (set, reference, names[(size_t) (numValues - 1 - i)], i);

    expectMatches (set, reference);
}

TEST_F (NamedValueSetTests, HoldsThreeHundredValues)
{
    constexpr int numValues = 300;
    const auto names = makeNames (numValues + 50);

    NamedValueSet set;
    Reference reference;

    for (int i = 0; i < numValues; ++i)
        setBoth (set, reference, names[(size_t) i], i);

    expectMatches (set, reference);

    for (int i = numValues; i < numValues + 50; ++i)
        expectMissing (set, names[(size_t) i]);

    NamedValueSet reversed;
    for (int i = numValues; --i >= 0;)
        reversed.set (names[(size_t) i], i);

    EXPECT_TRUE (set == reversed);
    EXPECT_TRUE (reversed == set);

    reversed.set (names[150], -1);
    EXPECT_TRUE (set != reversed);

    for (int i = 0; i < numValues; i += 3)
        removeBoth (set, reference, names[(size_t) i]);

    expectMatches (set, reference);
    ASSERT_EQ (set.size(), 200);

    for (int i = 0; i < numValues + 50; i += 2)
        setBoth (set, reference, names[(size_t) i], i * 10);

    expectMatches (set, reference);

    const NamedValueSet copy (set);
    expectMatches (copy, reference);
}

TEST_F (NamedValueSetTests, HoldsSeventyThousandValues)
{
    constexpr int numValues = 70000;
    const auto names = makeNames (numValues + 1);

    NamedValueSet set;

    for (int i = 0; i < numValues; ++i)
        ASSERT_TRUE (set.set (names[(size_t) i], i));

    ASSERT_EQ (set.size(), numValues);

    for (int i = 0; i < numValues; ++i)
    {
        ASSERT_EQ (set.indexOf (names[(size_t) i]), i);
        ASSERT_EQ ((int) set[names[(size_t) i]], i);
    }

    expectMissing (set, names[(size_t) numValues]);

    EXPECT_FALSE (set.set (names[65000], 65000));
    EXPECT_TRUE (set.set (names[65000], -65000));
    EXPECT_EQ ((int) set.getValueAt (65000), -65000);

    EXPECT_TRUE (set.remove (names[(size_t) numValues - 1]));
    EXPECT_TRUE (set.remove (names[40000]));
    EXPECT_FALSE (set.remove (names[40000]));
    ASSERT_EQ (set.size(), numValues - 2);

    expectMissing (set, names[40000]);
    expectMissing (set, names[(size_t) numValues - 1]);
    EXPECT_EQ (set.indexOf (names[39999]), 39999);
    EXPECT_EQ (set.indexOf (names[40001]), 40000);
    EXPECT_EQ (set.indexOf (names[(size_t) numValues - 2]), numValues - 3);
    EXPECT_EQ (set.getName (numValues - 3), names[(size_t) numValues - 2]);

    const NamedValueSet copy (set);
    EXPECT_TRUE (copy == set);
    EXPECT_EQ (copy.indexOf (names[65000]), 64999);

    NamedValueSet moved (std::move (set));
    EXPECT_EQ (moved.size(), numValues - 2);
    EXPECT_EQ ((int) moved[names[65000]], -65000);

    EXPECT_TRUE (moved.set (names[40000], 40000));
    EXPECT_EQ (moved.indexOf (names[40000]), numValues - 2);
    EXPECT_TRUE (copy != moved);
}

TEST_F (NamedValueSetTests, InterleavedSetAndRemoveMatchesReference)
{
    constexpr int numNames = 700;
    constexpr int numSteps = 16000;
    constexpr int stepsPerPhase = 4000;
    const auto names = makeNames (numNames);

    Random random (0x5eed);
    NamedValueSet set;
    Reference reference;
    size_t largestSize = 0;

    for (int step = 0; step < numSteps; ++step)
    {
        // The size climbs past the 8 bit index and falls back to a handful of values, twice
        const auto shrinking = ((step / stepsPerPhase) & 1) != 0;
        const auto& name = names[(size_t) random.nextInt (numNames)];

        if (random.nextFloat() < (shrinking ? 0.97f : 0.2f))
            removeBoth (set, reference, name);
        else if (random.nextInt (4) == 0)
            setBoth (set, reference, name, (double) random.nextInt (3));
        else
            setBoth (set, reference, name, random.nextInt (3));

        ASSERT_EQ (set.size(), (int) reference.size());
        largestSize = jmax (largestSize, reference.size());

        if (step % 200 == 199)
            expectMatches (set, reference);
    }

    EXPECT_GT (largestSize, (size_t) 255);
    expectMatches (set, reference);

    while (! reference.empty())
    {
        removeBoth (set, reference, reference[(size_t) random.nextInt ((int) reference.size())].first);

        if (reference.size() < 24)
            expectMatches (set, reference);
    }

    EXPECT_TRUE (set.isEmpty());

    for (const auto& name : names)
        expectMissing (set, name);
}
