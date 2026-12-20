/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

   This file is part of the JUCE library.
   Copyright (c) 2022 - Raw Material Software Limited

   JUCE is an open source library subject to commercial or open-source
   licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   To use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

#include <gtest/gtest.h>

#include <yup_core/yup_core.h>

template <class KeyType>
class RandomKeys
{
public:
    RandomKeys (int maxUniqueKeys, int seed)
        : r (seed)
    {
        for (int i = 0; i < maxUniqueKeys; ++i)
            keys.add (generateRandomKey (r));
    }

    KeyType next()
    {
        int i = r.nextInt (keys.size() - 1);
        return keys.getReference (i);
    }

private:
    yup::Random r;
    yup::Array<KeyType> keys;

    static KeyType generateRandomKey (yup::Random& rnd);
};

template <>
int RandomKeys<int>::generateRandomKey (yup::Random& rnd)
{
    return rnd.nextInt();
}

template <>
void* RandomKeys<void*>::generateRandomKey (yup::Random& rnd)
{
    return reinterpret_cast<void*> (static_cast<uintptr_t> (rnd.nextInt64()));
}

template <>
yup::String RandomKeys<yup::String>::generateRandomKey (yup::Random& rnd)
{
    yup::String str;
    int len = rnd.nextInt (8) + 1;
    for (int i = 0; i < len; ++i)
        str += static_cast<char> (rnd.nextInt (95) + 32);
    return str;
}

template <class KeyType, class ValueType>
struct AssociativeMap
{
    struct KeyValuePair
    {
        KeyType key;
        ValueType value;
    };

    yup::Array<KeyValuePair> pairs;

    ValueType* find (KeyType key)
    {
        for (auto& pair : pairs)
            if (pair.key == key)
                return &pair.value;
        return nullptr;
    }

    void add (KeyType key, ValueType value)
    {
        if (ValueType* v = find (key))
            *v = value;
        else
            pairs.add ({ key, value });
    }

    int size() const { return pairs.size(); }
};

template <class KeyType, class ValueType>
void fillWithRandomValues (yup::HashMap<KeyType, int>& hashMap, AssociativeMap<KeyType, ValueType>& groundTruth)
{
    RandomKeys<KeyType> keyOracle (300, 3827829);
    yup::Random valueOracle (48735);

    for (int i = 0; i < 10000; ++i)
    {
        auto key = keyOracle.next();
        auto value = valueOracle.nextInt();

        groundTruth.add (key, value);
        hashMap.set (key, value);
    }
}

class HashMapTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        fillWithRandomValues (hashMap, groundTruth);

        threeMap.set (1, "one");
        threeMap.set (2, "two");
        threeMap.set (3, "three");
    }

    yup::HashMap<int, int> hashMap;
    AssociativeMap<int, int> groundTruth;

    yup::HashMap<int, std::string> threeMap;
};

TEST_F (HashMapTests, BasicOperations)
{
    yup::HashMap<int, std::string> map;
    map.set (1, "one");
    map.set (2, "two");

    EXPECT_EQ (map[1], "one");
    EXPECT_EQ (map[2], "two");
    EXPECT_EQ (map.size(), 2);
}

TEST_F (HashMapTests, NonExistingKey)
{
    yup::HashMap<int, std::string> map;
    EXPECT_EQ (map[999], ""); // Default string is empty
}

TEST_F (HashMapTests, ContainsKey)
{
    yup::HashMap<int, std::string> map;
    map.set (1, "one");

    EXPECT_TRUE (map.contains (1));
    EXPECT_FALSE (map.contains (2));
}

TEST_F (HashMapTests, ContainsValue)
{
    yup::HashMap<int, std::string> map;
    map.set (1, "unique");
    map.set (2, "unique");

    EXPECT_TRUE (map.containsValue ("unique"));
    EXPECT_FALSE (map.containsValue ("missing"));
}

TEST_F (HashMapTests, RemoveKey)
{
    yup::HashMap<int, std::string> map;
    map.set (1, "one");
    map.set (2, "two");
    map.remove (1);

    EXPECT_FALSE (map.contains (1));
    EXPECT_TRUE (map.contains (2));
    EXPECT_EQ (map.size(), 1);
}

TEST_F (HashMapTests, RemoveValue)
{
    yup::HashMap<int, std::string> map;
    map.set (1, "value");
    map.set (2, "value");
    map.removeValue ("value");

    EXPECT_FALSE (map.contains (1));
    EXPECT_FALSE (map.contains (2));
    EXPECT_EQ (map.size(), 0);
}

TEST_F (HashMapTests, Clear)
{
    yup::HashMap<int, std::string> map;
    map.set (1, "one");
    map.set (2, "two");
    map.clear();

    EXPECT_EQ (map.size(), 0);
}

TEST_F (HashMapTests, Iterator)
{
    yup::HashMap<int, std::string> map;
    map.set (1, "one");
    map.set (2, "two");
    map.set (3, "three");

    std::vector<int> keys;
    for (yup::HashMap<int, std::string>::Iterator it (map); it.next();)
    {
        keys.push_back (it.getKey());
        std::string value = it.getValue();
        EXPECT_TRUE (value == "one" || value == "two" || value == "three");
    }

    EXPECT_EQ (keys.size(), 3);
}

TEST_F (HashMapTests, GetReferenceAddsNonExistingKey)
{
    std::string& value = threeMap.getReference (4);
    EXPECT_EQ (value, "");
    value = "four";
    EXPECT_EQ (threeMap[4], "four");
}

TEST_F (HashMapTests, CopyConstruction)
{
    yup::HashMap<int, std::string> copiedMap (threeMap);
    EXPECT_EQ (copiedMap[1], "one");
    EXPECT_EQ (copiedMap[2], "two");
    EXPECT_EQ (copiedMap[3], "three");
}

TEST_F (HashMapTests, Assignment)
{
    yup::HashMap<int, std::string> assignedMap;
    assignedMap = threeMap;
    EXPECT_EQ (assignedMap[1], "one");
    EXPECT_EQ (assignedMap[2], "two");
    EXPECT_EQ (assignedMap[3], "three");
}

TEST_F (HashMapTests, SelfAssignmentKeepsEntries)
{
    auto& alias = threeMap;
    threeMap = alias;
    EXPECT_EQ (threeMap.size(), 3);
    EXPECT_EQ (threeMap[2], "two");
}

TEST_F (HashMapTests, StatefulHashTravelsWithBuckets)
{
    struct OffsetHash
    {
        int offset = 0;
        int generateHash (int key, int limit) const { return (key + offset) % limit; }
    };
    using Map = yup::HashMap<int, int, OffsetHash>;
    Map original (11, OffsetHash { 3 });
    original.set (1, 10);
    Map moved (std::move (original));
    EXPECT_EQ (moved[1], 10);
    Map assigned (7, OffsetHash { 2 });
    assigned = std::move (moved);
    EXPECT_EQ (assigned[1], 10);

    Map other (7, OffsetHash { 5 });
    other.set (2, 20);
    assigned.swapWith (other);
    EXPECT_EQ (assigned[2], 20);
    EXPECT_EQ (other[1], 10);
}

TEST_F (HashMapTests, RemovingByStoredReferenceRemovesAllMatches)
{
    const std::string value (256, 'x');
    threeMap.set (1, value);
    threeMap.set (3, value);
    threeMap.removeValue (threeMap.getReference (3));
    EXPECT_EQ (threeMap.size(), 1);
    EXPECT_EQ (threeMap[2], "two");
}

TEST_F (HashMapTests, SlotCountUsesTheMapLock)
{
    struct CountingLock
    {
        using ScopedLockType = yup::GenericScopedLock<CountingLock>;
        void enter() const { ++entries; }
        void exit() const {}
        mutable int entries = 0;
    };

    yup::HashMap<int, int, yup::DefaultHashFunctions, CountingLock> map (5);
    const auto before = map.getLock().entries;
    EXPECT_EQ (map.getNumSlots(), 5);
    EXPECT_GT (map.getLock().entries, before);
}

TEST_F (HashMapTests, NonRecursiveLockSupportsInsertionAndAutomaticGrowth)
{
    yup::HashMap<int, int, yup::DefaultHashFunctions, yup::SpinLock> map (1);
    map.set (1, 10);
    map.set (2, 20);
    EXPECT_EQ (map[1], 10);
    EXPECT_EQ (map[2], 20);
    const auto copy = map;
    EXPECT_EQ (copy.getNumSlots(), map.getNumSlots());
    EXPECT_TRUE (copy.containsValue (20));
}

TEST_F (HashMapTests, ZeroSlotsStillAllowsLookups)
{
    yup::HashMap<int, int> map (0);
    ASSERT_GT (map.getNumSlots(), 0);
    map.set (1, 7);
    map.remapTable (0);
    EXPECT_EQ (map[1], 7);
}

TEST_F (HashMapTests, ResetToEndClearsCurrentEntry)
{
    auto iterator = threeMap.begin();
    iterator.resetToEnd();
    EXPECT_FALSE (iterator != threeMap.end());
}

TEST_F (HashMapTests, RemapTable)
{
    // Initial number of slots
    int initialSlots = threeMap.getNumSlots();
    // Adding more elements to trigger remapping
    threeMap.set (4, "four");
    threeMap.set (5, "five");
    threeMap.set (6, "six");
    threeMap.set (7, "seven");
    threeMap.set (8, "eight");
    // Remap manually and check
    threeMap.remapTable (2 * initialSlots);
    EXPECT_GT (threeMap.getNumSlots(), initialSlots);
    EXPECT_EQ (threeMap[4], "four");
}

TEST_F (HashMapTests, SwapMapsWithDifferentLockTypes)
{
    yup::HashMap<int, std::string, yup::DefaultHashFunctions, yup::CriticalSection> locked;
    locked.set (10, "ten");
    threeMap.swapWith (locked);
    EXPECT_EQ (threeMap[10], "ten");
    EXPECT_EQ (locked.size(), 3);
    locked.swapWith (threeMap);
    EXPECT_EQ (locked[10], "ten");
    EXPECT_EQ (threeMap.size(), 3);
}

TEST_F (HashMapTests, SwapMaps)
{
    yup::HashMap<int, std::string> otherMap;
    otherMap.set (10, "ten");
    threeMap.swapWith (otherMap);

    EXPECT_FALSE (threeMap.contains (1));
    EXPECT_TRUE (threeMap.contains (10));
    EXPECT_TRUE (otherMap.contains (1));
}

TEST_F (HashMapTests, IteratorValidityAcrossModifications)
{
    yup::HashMap<int, std::string>::Iterator it (threeMap);
    it.next();                // move to first element
    threeMap.set (4, "four"); // Modify map after iterator creation

    // Test whether iterator continues safely
    EXPECT_NO_THROW ({ while (it.next()); });
}

TEST_F (HashMapTests, MultipleIdenticalValues)
{
    threeMap.set (4, "three");
    EXPECT_TRUE (threeMap.containsValue ("three"));
    EXPECT_EQ (threeMap.size(), 4);
    threeMap.removeValue ("three");
    EXPECT_EQ (threeMap.size(), 2);
    EXPECT_TRUE (threeMap.contains (2) || threeMap.contains (1));
}

TEST_F (HashMapTests, LoadFactorAndResizing)
{
    int n = 20; // Insert more elements than default size to force resize
    for (int i = 4; i <= n; ++i)
        threeMap.set (i, "value" + std::to_string (i));

    EXPECT_GT (threeMap.getNumSlots(), 10); // Default is likely less than the number of entries added
    EXPECT_EQ (threeMap.size(), n);
}

TEST_F (HashMapTests, NonDefaultHashFunction)
{
    // Define a custom hash function that collides more
    struct BadHashFunction
    {
        int generateHash (int key, int upperLimit) const noexcept
        {
            return key % 5; // Intentionally bad hashing for testing
        }
    };

    yup::HashMap<int, std::string, BadHashFunction> badHashMap;
    badHashMap.set (1, "one");
    badHashMap.set (6, "six"); // This should collide with '1' in the hash table

    EXPECT_EQ (badHashMap[1], "one");
    EXPECT_EQ (badHashMap[6], "six");
    EXPECT_EQ (badHashMap.getNumSlots(), 101); // Default slots should be used
}

TEST_F (HashMapTests, AddElements)
{
    for (const auto& pair : groundTruth.pairs)
        EXPECT_EQ (hashMap[pair.key], pair.value);
}

TEST_F (HashMapTests, AccessTest)
{
    for (auto pair : groundTruth.pairs)
        EXPECT_EQ (hashMap[pair.key], pair.value);
}

TEST_F (HashMapTests, RemoveTest)
{
    auto n = groundTruth.size();
    yup::Random r (3827387);

    for (int i = 0; i < 100; ++i)
    {
        auto idx = r.nextInt (n-- - 1);
        auto key = groundTruth.pairs.getReference (idx).key;

        groundTruth.pairs.remove (idx);
        hashMap.remove (key);

        EXPECT_FALSE (hashMap.contains (key));

        for (auto pair : groundTruth.pairs)
            EXPECT_EQ (hashMap[pair.key], pair.value);
    }
}

TEST_F (HashMapTests, PersistentMemoryLocationOfValues)
{
    struct AddressAndValue
    {
        int value;
        const int* valueAddress;
    };

    AssociativeMap<int, AddressAndValue> addresses;
    RandomKeys<int> keyOracle (300, 3827829);
    yup::Random valueOracle (48735);

    for (int i = 0; i < 1000; ++i)
    {
        auto key = keyOracle.next();
        auto value = valueOracle.nextInt();

        hashMap.set (key, value);

        if (auto* existing = addresses.find (key))
        {
            existing->value = value;
        }
        else
        {
            addresses.add (key, { value, &hashMap.getReference (key) });
        }

        for (auto& pair : addresses.pairs)
        {
            const auto& hashMapValue = hashMap.getReference (pair.key);

            EXPECT_EQ (hashMapValue, pair.value.value);
            EXPECT_EQ (&hashMapValue, pair.value.valueAddress);
        }
    }
}

TEST_F (HashMapTests, IdentifierHashFollowsThePooledPointer)
{
    const yup::Identifier id ("preferredWidth");
    const void* address = id.getCharPointer().getAddress();

    for (const int limit : { 17, 101, 1024 })
    {
        EXPECT_EQ (yup::DefaultHashFunctions::generateHash (id, limit),
                   yup::DefaultHashFunctions::generateHash (address, limit));
    }
}

TEST_F (HashMapTests, IdentifierKeysSharingAPrefixStayDistinct)
{
    const yup::Identifier width ("preferredWidth");
    const yup::Identifier height ("preferredHeight");

    yup::HashMap<yup::Identifier, int> values;
    values.set (width, 120);
    values.set (height, 48);

    EXPECT_EQ (values[width], 120);
    EXPECT_EQ (values[height], 48);

    values.remove (width);
    EXPECT_FALSE (values.contains (width));
    EXPECT_TRUE (values.contains (height));
    EXPECT_EQ (values[height], 48);
}

