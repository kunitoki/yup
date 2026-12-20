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

#include <functional>

using namespace yup;

namespace
{
struct TestBaseObj : public ReferenceCountedObject
{
    using Ptr = ReferenceCountedObjectPtr<TestBaseObj>;

    TestBaseObj() = default;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TestBaseObj)
};

struct TestDerivedObj final : public TestBaseObj
{
    using Ptr = ReferenceCountedObjectPtr<TestDerivedObj>;

    TestDerivedObj() = default;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TestDerivedObj)
};

struct DestructorObj final : public ReferenceCountedObject
{
    DestructorObj (std::function<void (const DestructorObj&)> tester, ReferenceCountedArray<DestructorObj>& arr)
        : tester (std::move (tester))
        , objectArray (arr)
    {
    }

    ~DestructorObj()
    {
        data = 0;
        tester (*this);
    }

    std::function<void (const DestructorObj&)> tester;
    ReferenceCountedArray<DestructorObj>& objectArray;
    int data = 374;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DestructorObj)
};
} // namespace

TEST (ReferenceCountedArrayTests, CopyRangePreservesNullEntriesAndReferences)
{
    ReferenceCountedArray<TestBaseObj> source, copy;
    auto* object = source.add (new TestBaseObj());
    source.add (static_cast<TestBaseObj*> (nullptr));
    source.add (object);
    copy.addArray (source, 1, std::numeric_limits<int>::max());
    ASSERT_EQ (copy.size(), 2);
    EXPECT_EQ (copy.getObjectPointer (0), nullptr);
    EXPECT_EQ (object->getReferenceCount(), 3);
    copy.removeRange (1, std::numeric_limits<int>::max());
    copy.removeLast (std::numeric_limits<int>::min());
    EXPECT_EQ (copy.size(), 1);
    EXPECT_EQ (object->getReferenceCount(), 2);
}

TEST (ReferenceCountedArrayTests, AssignmentRetainsDerivedObjectsAndHandlesSelfAssignment)
{
    ReferenceCountedArray<TestDerivedObj> source;
    auto* object = source.add (new TestDerivedObj());
    ReferenceCountedArray<TestBaseObj> copy;
    copy = source;
    source.clear();
    auto& alias = copy;
    copy = alias;
    ASSERT_EQ (copy.getObjectPointer (0), object);
    copy = std::move (alias);
    ASSERT_EQ (copy.getObjectPointer (0), object);
    EXPECT_EQ (object->getReferenceCount(), 1);
}

TEST (ReferenceCountedArrayTests, DefaultIsEmpty)
{
    ReferenceCountedArray<TestBaseObj> arr;
    EXPECT_TRUE (arr.isEmpty());
    EXPECT_EQ (0, arr.size());
    EXPECT_EQ (nullptr, arr.getFirst());
    EXPECT_EQ (nullptr, arr.getLast());
}

TEST (ReferenceCountedArrayTests, AddIncreasesSize)
{
    ReferenceCountedArray<TestBaseObj> arr;
    arr.add (new TestBaseObj());
    EXPECT_EQ (1, arr.size());
    EXPECT_FALSE (arr.isEmpty());
    arr.add (new TestBaseObj());
    EXPECT_EQ (2, arr.size());
}

TEST (ReferenceCountedArrayTests, ClearDecrementsRefCount)
{
    TestBaseObj::Ptr obj = new TestBaseObj();
    EXPECT_EQ (1, obj->getReferenceCount());

    ReferenceCountedArray<TestBaseObj> arr;
    arr.add (obj);
    EXPECT_EQ (2, obj->getReferenceCount());

    arr.clear();
    EXPECT_TRUE (arr.isEmpty());
    EXPECT_EQ (1, obj->getReferenceCount());
}

TEST (ReferenceCountedArrayTests, AddDerivedObjects)
{
    ReferenceCountedArray<TestDerivedObj> derivedArray;
    derivedArray.add (static_cast<TestDerivedObj*> (new TestBaseObj()));
    EXPECT_EQ (derivedArray.size(), 1);
    EXPECT_EQ (derivedArray.getObjectPointer (0)->getReferenceCount(), 1);
    EXPECT_EQ (derivedArray[0]->getReferenceCount(), 2);

    for (auto o : derivedArray)
        EXPECT_EQ (o->getReferenceCount(), 1);

    ReferenceCountedArray<TestBaseObj> baseArray;
    baseArray.addArray (derivedArray);

    for (auto o : baseArray)
        EXPECT_EQ (o->getReferenceCount(), 2);

    derivedArray.clearQuick();
    baseArray.clearQuick();

    auto* baseObject = new TestBaseObj();
    TestBaseObj::Ptr baseObjectPtr = baseObject;
    EXPECT_EQ (baseObject->getReferenceCount(), 1);

    auto* derivedObject = new TestDerivedObj();
    TestDerivedObj::Ptr derivedObjectPtr = derivedObject;
    EXPECT_EQ (derivedObject->getReferenceCount(), 1);

    baseArray.add (baseObject);
    baseArray.add (derivedObject);

    for (auto o : baseArray)
        EXPECT_EQ (o->getReferenceCount(), 2);

    EXPECT_EQ (baseObject->getReferenceCount(), 2);
    EXPECT_EQ (derivedObject->getReferenceCount(), 2);

    derivedArray.add (derivedObject);

    for (auto o : derivedArray)
        EXPECT_EQ (o->getReferenceCount(), 3);

    derivedArray.clearQuick();
    baseArray.clearQuick();

    EXPECT_EQ (baseObject->getReferenceCount(), 1);
    EXPECT_EQ (derivedObject->getReferenceCount(), 1);

    baseArray.add (baseObjectPtr);
    baseArray.add (derivedObjectPtr.get());

    for (auto o : baseArray)
        EXPECT_EQ (o->getReferenceCount(), 2);

    derivedArray.add (derivedObjectPtr);

    for (auto o : derivedArray)
        EXPECT_EQ (o->getReferenceCount(), 3);
}

TEST (ReferenceCountedArrayTests, GetFirstAndLastReturnCorrectElements)
{
    ReferenceCountedArray<TestBaseObj> arr;

    TestBaseObj::Ptr first = new TestBaseObj();
    TestBaseObj::Ptr last = new TestBaseObj();
    arr.add (first);
    arr.add (last);

    EXPECT_EQ (arr.getFirst().get(), first.get());
    EXPECT_EQ (arr.getLast().get(), last.get());
}

TEST (ReferenceCountedArrayTests, ContainsAndIndexOf)
{
    ReferenceCountedArray<TestBaseObj> arr;
    TestBaseObj::Ptr a = new TestBaseObj();
    TestBaseObj::Ptr b = new TestBaseObj();
    arr.add (a);

    EXPECT_TRUE (arr.contains (a.get()));
    EXPECT_FALSE (arr.contains (b.get()));
    EXPECT_EQ (arr.indexOf (a.get()), 0);
    EXPECT_EQ (arr.indexOf (b.get()), -1);
}

TEST (ReferenceCountedArrayTests, RemoveDecreasesSize)
{
    ReferenceCountedArray<TestBaseObj> arr;
    arr.add (new TestBaseObj());
    arr.add (new TestBaseObj());
    arr.add (new TestBaseObj());
    EXPECT_EQ (arr.size(), 3);

    arr.remove (1);
    EXPECT_EQ (arr.size(), 2);

    arr.remove (0);
    EXPECT_EQ (arr.size(), 1);
}

TEST (ReferenceCountedArrayTests, IterateInDestructor)
{
    auto tester = [] (const DestructorObj& obj)
    {
        for (auto* o : obj.objectArray)
        {
            EXPECT_TRUE (o != nullptr);
            EXPECT_TRUE (o != &obj);

            if (o != nullptr)
                EXPECT_EQ (o->data, 374);
        }
    };

    {
        ReferenceCountedArray<DestructorObj> arr;

        for (int i = 0; i < 2; ++i)
            arr.add (new DestructorObj (tester, arr));
    }

    ReferenceCountedArray<DestructorObj> arr;

    for (int i = 0; i < 1025; ++i)
        arr.add (new DestructorObj (tester, arr));

    while (! arr.isEmpty())
        arr.remove (0);

    for (int i = 0; i < 1025; ++i)
        arr.add (new DestructorObj (tester, arr));

    arr.removeRange (1, arr.size() - 3);

    for (int i = 0; i < 1025; ++i)
        arr.add (new DestructorObj (tester, arr));

    arr.set (500, new DestructorObj (tester, arr));
}
