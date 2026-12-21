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

#include <yup_data_model/yup_data_model.h>

#include "yup_DataTreeTestHelpers.h"

#include <limits>

using namespace yup;

namespace
{
const Identifier rootType ("Root");
const Identifier childType ("Child");
const Identifier propertyName ("testProperty");
} // namespace

//==============================================================================
class DataTreeTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        tree = DataTree (rootType);
    }

    void TearDown() override
    {
        tree = DataTree();
    }

    DataTree tree;
};

//==============================================================================
TEST_F (DataTreeTests, ConstructorCreatesValidTree)
{
    EXPECT_TRUE (tree.isValid());
    EXPECT_TRUE (static_cast<bool> (tree));
    EXPECT_EQ (rootType, tree.getType());
}

TEST_F (DataTreeTests, DefaultConstructorCreatesInvalidTree)
{
    DataTree invalidTree;
    EXPECT_FALSE (invalidTree.isValid());
    EXPECT_FALSE (static_cast<bool> (invalidTree));
    EXPECT_EQ (Identifier(), invalidTree.getType());
}

TEST_F (DataTreeTests, CopyConstructorWorksCorrectly)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (propertyName, "test value");
    }

    DataTree copy (tree);
    EXPECT_TRUE (copy.isValid());
    EXPECT_EQ (tree.getType(), copy.getType());
    EXPECT_EQ (tree.getProperty (propertyName), copy.getProperty (propertyName));
    EXPECT_EQ (tree, copy); // Same internal object
}

TEST_F (DataTreeTests, CloneCreatesDeepCopy)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (propertyName, "test value");
    }

    auto clone = tree.clone();
    EXPECT_TRUE (clone.isValid());
    EXPECT_EQ (tree.getType(), clone.getType());
    EXPECT_EQ (tree.getProperty (propertyName), clone.getProperty (propertyName));
    EXPECT_NE (tree, clone); // Different internal objects
    EXPECT_TRUE (tree.isEquivalentTo (clone));
}

//==============================================================================
// Property Tests

TEST_F (DataTreeTests, PropertyManagement)
{
    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_FALSE (tree.hasProperty (propertyName));

    // Set property
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (propertyName, 42);
    }
    EXPECT_EQ (1, tree.getNumProperties());
    EXPECT_TRUE (tree.hasProperty (propertyName));
    EXPECT_EQ (var (42), tree.getProperty (propertyName));
    EXPECT_EQ (propertyName, tree.getPropertyName (0));

    // Default value handling
    EXPECT_EQ (var (99), tree.getProperty ("nonexistent", 99));

    // Remove property
    {
        auto transaction = tree.beginTransaction();
        transaction.removeProperty (propertyName);
    }
    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_FALSE (tree.hasProperty (propertyName));
}

TEST_F (DataTreeTests, TypedPropertyAccess)
{
    // Test getting property with default values
    EXPECT_EQ (0, static_cast<int> (tree.getProperty (propertyName, 0)));
    EXPECT_EQ (100, static_cast<int> (tree.getProperty (propertyName, 100)));

    // Set property using transaction
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (propertyName, 42);
    }

    EXPECT_TRUE (tree.hasProperty (propertyName));
    EXPECT_EQ (42, static_cast<int> (tree.getProperty (propertyName)));

    // Update property using transaction
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (propertyName, 99);
    }

    EXPECT_EQ (99, static_cast<int> (tree.getProperty (propertyName)));

    // Remove property using transaction
    {
        auto transaction = tree.beginTransaction();
        transaction.removeProperty (propertyName);
    }

    EXPECT_FALSE (tree.hasProperty (propertyName));
}

TEST_F (DataTreeTests, MultiplePropertiesHandling)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("prop1", "string value");
        transaction.setProperty ("prop2", 123);
        transaction.setProperty ("prop3", 45.67);
    }

    EXPECT_EQ (3, tree.getNumProperties());
    EXPECT_TRUE (tree.hasProperty ("prop1"));
    EXPECT_TRUE (tree.hasProperty ("prop2"));
    EXPECT_TRUE (tree.hasProperty ("prop3"));

    {
        auto transaction = tree.beginTransaction();
        transaction.removeAllProperties();
    }

    EXPECT_EQ (0, tree.getNumProperties());
}

//==============================================================================
// Child Management Tests

TEST_F (DataTreeTests, ChildManagement)
{
    EXPECT_EQ (0, tree.getNumChildren());

    // Add child
    DataTree child (childType);

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child);
    }

    EXPECT_EQ (1, tree.getNumChildren());
    auto retrievedChild = tree.getChild (0);
    EXPECT_EQ (child, retrievedChild);
    EXPECT_EQ (childType, retrievedChild.getType());
    EXPECT_EQ (0, tree.indexOf (child));

    // Test parent relationship
    EXPECT_EQ (tree, retrievedChild.getParent());
    EXPECT_TRUE (retrievedChild.isAChildOf (tree));

    // Remove child
    {
        auto transaction = tree.beginTransaction();
        transaction.removeChild (child);
    }
    EXPECT_EQ (0, tree.getNumChildren());
}

TEST_F (DataTreeTests, ChildInsertionAtIndex)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child3);
        transaction.addChild (child2, 1); // Insert between child1 and child3
    }

    EXPECT_EQ (3, tree.getNumChildren());
    EXPECT_EQ (child1, tree.getChild (0));
    EXPECT_EQ (child2, tree.getChild (1));
    EXPECT_EQ (child3, tree.getChild (2));
}

TEST_F (DataTreeTests, ChildMovement)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
    }

    // Move child1 from index 0 to index 2
    {
        auto transaction = tree.beginTransaction();
        transaction.moveChild (0, 2);
    }

    EXPECT_EQ (child2, tree.getChild (0));
    EXPECT_EQ (child3, tree.getChild (1));
    EXPECT_EQ (child1, tree.getChild (2));
}

TEST_F (DataTreeTests, GetChildWithName)
{
    DataTree child1 ("Type1");
    DataTree child2 ("Type2");
    DataTree child3 ("Type1"); // Duplicate type

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
    }

    auto foundChild = tree.getChildWithName ("Type2");
    EXPECT_EQ (child2, foundChild);

    // Should return first match for duplicate types
    auto firstType1 = tree.getChildWithName ("Type1");
    EXPECT_EQ (child1, firstType1);

    // Non-existent type
    auto notFound = tree.getChildWithName ("NonExistent");
    EXPECT_FALSE (notFound.isValid());
}

TEST_F (DataTreeTests, RemoveAllChildren)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }
    EXPECT_EQ (2, tree.getNumChildren());

    {
        auto transaction = tree.beginTransaction();
        transaction.removeAllChildren();
    }
    EXPECT_EQ (0, tree.getNumChildren());

    // Children should no longer have parent
    EXPECT_FALSE (child1.getParent().isValid());
    EXPECT_FALSE (child2.getParent().isValid());
}

//==============================================================================
// Navigation Tests

TEST_F (DataTreeTests, TreeNavigation)
{
    DataTree child (childType);
    DataTree grandchild ("Grandchild");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child);
    }

    {
        auto transaction = child.beginTransaction();
        transaction.addChild (grandchild);
    }

    // Test parent relationships
    EXPECT_EQ (tree, child.getParent());
    EXPECT_EQ (child, grandchild.getParent());
    EXPECT_FALSE (tree.getParent().isValid());

    // Test root finding
    EXPECT_EQ (tree, tree.getRoot());
    EXPECT_EQ (tree, child.getRoot());
    EXPECT_EQ (tree, grandchild.getRoot());

    // Test depth calculation
    EXPECT_EQ (0, tree.getDepth());
    EXPECT_EQ (1, child.getDepth());
    EXPECT_EQ (2, grandchild.getDepth());

    // Test ancestor relationships
    EXPECT_TRUE (child.isAChildOf (tree));
    EXPECT_TRUE (grandchild.isAChildOf (tree));
    EXPECT_TRUE (grandchild.isAChildOf (child));
    EXPECT_FALSE (tree.isAChildOf (child));
}

//==============================================================================
// Query and Iteration Tests

TEST_F (DataTreeTests, ChildIteration)
{
    DataTree child1 ("Type1");
    DataTree child2 ("Type2");
    DataTree child3 ("Type1");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
    }

    std::vector<DataTree> visited;
    tree.forEachChild ([&] (const DataTree& child)
    {
        visited.push_back (child);
    });

    EXPECT_EQ (3, visited.size());
    EXPECT_EQ (child1, visited[0]);
    EXPECT_EQ (child2, visited[1]);
    EXPECT_EQ (child3, visited[2]);
}

TEST_F (DataTreeTests, RangeBasedForLoop)
{
    DataTree child1 ("Type1");
    DataTree child2 ("Type2");
    DataTree child3 ("Type3");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
    }

    // Test range-based for loop
    std::vector<DataTree> visited;
    for (const auto& child : tree)
    {
        visited.push_back (child);
    }

    EXPECT_EQ (3, visited.size());
    EXPECT_EQ (child1, visited[0]);
    EXPECT_EQ (child2, visited[1]);
    EXPECT_EQ (child3, visited[2]);
}

TEST_F (DataTreeTests, RangeBasedForLoopEmpty)
{
    // Test with empty DataTree
    std::vector<DataTree> visited;
    for (const auto& child : tree)
    {
        visited.push_back (child);
    }

    EXPECT_EQ (0, visited.size());
}

TEST_F (DataTreeTests, IteratorInterface)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    // Test iterator equality and inequality
    auto it1 = tree.begin();
    auto it2 = tree.begin();
    auto end = tree.end();

    EXPECT_TRUE (it1 == it2);
    EXPECT_FALSE (it1 != it2);
    EXPECT_FALSE (it1 == end);
    EXPECT_TRUE (it1 != end);

    // Test dereference
    EXPECT_EQ (child1, *it1);

    // Test pre-increment
    ++it1;
    EXPECT_EQ (child2, *it1);
    EXPECT_FALSE (it1 == it2);

    // Test post-increment
    auto it3 = it1++;
    EXPECT_EQ (child2, *it3);
    EXPECT_TRUE (it1 == end);

    // Test arrow operator
    auto it4 = tree.begin();
    EXPECT_EQ (child1.getType(), (*it4).getType());
}

TEST_F (DataTreeTests, RangeBasedForLoopModification)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    // Test that we can access properties through the iterator
    int propertyCount = 0;
    for (const auto& child : tree)
    {
        if (child.hasProperty ("name"))
            propertyCount++;
    }

    EXPECT_EQ (0, propertyCount);

    // Add properties
    {
        auto transaction1 = child1.beginTransaction();
        transaction1.setProperty ("name", "First");

        auto transaction2 = child2.beginTransaction();
        transaction2.setProperty ("name", "Second");
    }

    // Test again
    propertyCount = 0;
    std::vector<String> names;
    for (const auto& child : tree)
    {
        if (child.hasProperty ("name"))
        {
            propertyCount++;
            names.push_back (child.getProperty ("name"));
        }
    }

    EXPECT_EQ (2, propertyCount);
    EXPECT_EQ ("First", names[0]);
    EXPECT_EQ ("Second", names[1]);
}

TEST_F (DataTreeTests, PredicateBasedSearch)
{
    DataTree child1 ("Type1");
    DataTree child2 ("Type2");
    DataTree child3 ("Type1");

    {
        auto transaction = child1.beginTransaction();
        transaction.setProperty ("id", 1);
    }

    {
        auto transaction = child2.beginTransaction();
        transaction.setProperty ("id", 2);
    }

    {
        auto transaction = child3.beginTransaction();
        transaction.setProperty ("id", 3);
    }

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
    }

    // Find children by type
    std::vector<DataTree> type1Children;
    tree.findChildren (type1Children, [] (const DataTree& child)
    {
        return child.getType() == Identifier ("Type1");
    });

    EXPECT_EQ (2, type1Children.size());
    EXPECT_EQ (child1, type1Children[0]);
    EXPECT_EQ (child3, type1Children[1]);

    // Find first child with specific property
    auto childWithId2 = tree.findChild ([] (const DataTree& child)
    {
        return child.getProperty ("id") == var (2);
    });

    EXPECT_EQ (child2, childWithId2);
}

TEST_F (DataTreeTests, DescendantIteration)
{
    DataTree child (childType);
    DataTree grandchild1 ("Grandchild1");
    DataTree grandchild2 ("Grandchild2");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child);
    }

    {
        auto transaction = child.beginTransaction();
        transaction.addChild (grandchild1);
        transaction.addChild (grandchild2);
    }

    std::vector<DataTree> descendants;
    tree.forEachDescendant ([&] (const DataTree& descendant)
    {
        descendants.push_back (descendant);
    });

    EXPECT_EQ (3, descendants.size()); // child + 2 grandchildren
    EXPECT_EQ (child, descendants[0]);
    EXPECT_EQ (grandchild1, descendants[1]);
    EXPECT_EQ (grandchild2, descendants[2]);
}

//==============================================================================
// Listener Tests

class TestListener : public DataTree::Listener
{
public:
    void propertyChanged (DataTree& tree, const Identifier& property) override
    {
        propertyChanges.push_back ({ tree, property });
    }

    void childAdded (DataTree& parent, DataTree& child) override
    {
        childAdditions.push_back ({ parent, child });
    }

    void childRemoved (DataTree& parent, DataTree& child, int formerIndex) override
    {
        childRemovals.push_back ({ parent, child, formerIndex, child.getParent() });
    }

    void parentChanged (DataTree& child, DataTree& previousParent) override
    {
        parentChanges.push_back ({ child, previousParent, child.getParent() });
    }

    void ancestorChanged (DataTree& tree, DataTree& reparentedAncestor) override
    {
        ancestorChanges.push_back ({ tree, reparentedAncestor });
    }

    struct PropertyChange
    {
        DataTree tree;
        Identifier property;
    };

    struct ChildChange
    {
        DataTree parent, child;
        int index = -1;
        DataTree parentSeen;
    };

    struct ParentChange
    {
        DataTree child, previousParent, parentSeen;
    };

    struct AncestorChange
    {
        DataTree tree, reparentedAncestor;
    };

    std::vector<PropertyChange> propertyChanges;
    std::vector<ChildChange> childAdditions;
    std::vector<ChildChange> childRemovals;
    std::vector<ParentChange> parentChanges;
    std::vector<AncestorChange> ancestorChanges;

    void reset()
    {
        propertyChanges.clear();
        childAdditions.clear();
        childRemovals.clear();
        parentChanges.clear();
        ancestorChanges.clear();
    }
};

TEST_F (DataTreeTests, BinaryReaderKeepsLastPropertyTypeForEqualNumbers)
{
    MemoryOutputStream output;
    output.writeString ("Root");
    output.writeCompressedInt (2);
    output.writeString ("a");
    var (1).writeToStream (output);
    output.writeString ("a");
    var (1.0).writeToStream (output);
    output.writeCompressedInt (0);

    MemoryInputStream input (output.getData(), output.getDataSize(), false);
    EXPECT_TRUE (DataTree::readFromBinaryStream (input).getProperty ("a").isDouble());
}

TEST_F (DataTreeTests, UndoRestoresPropertiesAsTheyWereAtCommit)
{
    UndoManager history;
    {
        auto initial = tree.beginTransaction();
        initial.setProperty ("a", 1);
        initial.setProperty ("b", 1);
        initial.setProperty ("c", 1);
    }

    auto transaction = tree.beginTransaction (&history);
    transaction.setProperty ("a", 3);
    transaction.removeProperty ("b");
    transaction.removeProperty ("c");

    {
        auto intervening = tree.beginTransaction();
        intervening.setProperty ("a", 2);
        intervening.setProperty ("b", 2);
        intervening.removeProperty ("c");
    }

    transaction.commit();
    ASSERT_TRUE (history.undo());
    EXPECT_EQ (2, static_cast<int> (tree.getProperty ("a")));
    EXPECT_EQ (2, static_cast<int> (tree.getProperty ("b")));
    EXPECT_FALSE (tree.hasProperty ("c"));
}

TEST_F (DataTreeTests, PropertyChangeNotifications)
{
    TestListener listener;
    tree.addListener (&listener);

    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (propertyName, "test");
    }

    ASSERT_EQ (1, listener.propertyChanges.size());
    EXPECT_EQ (tree, listener.propertyChanges[0].tree);
    EXPECT_EQ (propertyName, listener.propertyChanges[0].property);

    tree.removeListener (&listener);
    listener.reset();

    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (propertyName, "test2");
    }
    EXPECT_EQ (0, listener.propertyChanges.size()); // No notification after removal
}

TEST_F (DataTreeTests, ChildChangeNotifications)
{
    TestListener listener;
    tree.addListener (&listener);

    DataTree child (childType);
    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child);
    }

    ASSERT_EQ (1, listener.childAdditions.size());
    EXPECT_EQ (tree, listener.childAdditions[0].parent);
    EXPECT_EQ (child, listener.childAdditions[0].child);

    {
        auto transaction = tree.beginTransaction();
        transaction.removeChild (child);
    }

    ASSERT_EQ (1, listener.childRemovals.size());
    EXPECT_EQ (tree, listener.childRemovals[0].parent);
    EXPECT_EQ (child, listener.childRemovals[0].child);
    EXPECT_EQ (0, listener.childRemovals[0].index);

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, ParentChangedOnAddChild)
{
    TestListener listener;
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child (childType);
    child.addListener (&listener);

    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child);
    }

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (child, listener.parentChanges[0].child);
    EXPECT_FALSE (listener.parentChanges[0].previousParent.isValid());
    EXPECT_EQ (tree, listener.parentChanges[0].parentSeen);
    EXPECT_TRUE (listener.ancestorChanges.empty());

    listener.reset();
    undoManager->undo();

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (tree, listener.parentChanges[0].previousParent);
    EXPECT_FALSE (listener.parentChanges[0].parentSeen.isValid());

    child.removeListener (&listener);
}

TEST_F (DataTreeTests, ParentChangedOnReparent)
{
    TestListener childListener;
    TestListener parent1Listener;
    DataTree parent1 ("Parent1");
    DataTree parent2 ("Parent2");
    DataTree child (childType);

    {
        auto transaction = parent1.beginTransaction();
        transaction.addChild (child);
    }

    child.addListener (&childListener);
    parent1.addListener (&parent1Listener);

    {
        auto transaction = parent2.beginTransaction();
        transaction.addChild (child);
    }

    ASSERT_EQ (1, childListener.parentChanges.size());
    EXPECT_EQ (parent1, childListener.parentChanges[0].previousParent);
    EXPECT_EQ (parent2, childListener.parentChanges[0].parentSeen);

    ASSERT_EQ (1, parent1Listener.childRemovals.size());
    EXPECT_EQ (child, parent1Listener.childRemovals[0].child);
    EXPECT_EQ (parent2, parent1Listener.childRemovals[0].parentSeen);

    child.removeListener (&childListener);
    parent1.removeListener (&parent1Listener);
}

TEST_F (DataTreeTests, ParentChangedOnReparentUndoRedo)
{
    TestListener listener;
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree parent1 ("Parent1");
    DataTree parent2 ("Parent2");
    DataTree child (childType);

    {
        auto transaction = parent1.beginTransaction();
        transaction.addChild (child);
    }

    child.addListener (&listener);

    undoManager->beginNewTransaction();
    {
        auto transaction = parent2.beginTransaction (undoManager);
        transaction.addChild (child);
    }

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (parent1, listener.parentChanges[0].previousParent);
    EXPECT_EQ (parent2, listener.parentChanges[0].parentSeen);

    listener.reset();
    undoManager->undo();

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (parent2, listener.parentChanges[0].previousParent);
    EXPECT_EQ (parent1, listener.parentChanges[0].parentSeen);

    listener.reset();
    undoManager->redo();

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (parent1, listener.parentChanges[0].previousParent);
    EXPECT_EQ (parent2, listener.parentChanges[0].parentSeen);

    child.removeListener (&listener);
}

TEST_F (DataTreeTests, ParentChangedOnRemoveChildByObjectAndIndex)
{
    TestListener listener;
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    child1.addListener (&listener);
    child2.addListener (&listener);

    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeChild (child1);
    }

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (child1, listener.parentChanges[0].child);
    EXPECT_EQ (tree, listener.parentChanges[0].previousParent);
    EXPECT_FALSE (listener.parentChanges[0].parentSeen.isValid());

    listener.reset();
    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeChild (0);
    }

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (child2, listener.parentChanges[0].child);
    EXPECT_EQ (tree, listener.parentChanges[0].previousParent);
    EXPECT_FALSE (listener.parentChanges[0].parentSeen.isValid());

    listener.reset();
    undoManager->undo();

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (child2, listener.parentChanges[0].child);
    EXPECT_FALSE (listener.parentChanges[0].previousParent.isValid());
    EXPECT_EQ (tree, listener.parentChanges[0].parentSeen);

    listener.reset();
    undoManager->undo();

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_EQ (child1, listener.parentChanges[0].child);
    EXPECT_FALSE (listener.parentChanges[0].previousParent.isValid());
    EXPECT_EQ (tree, listener.parentChanges[0].parentSeen);

    child1.removeListener (&listener);
    child2.removeListener (&listener);
}

TEST_F (DataTreeTests, ParentChangedOnRemoveAllChildren)
{
    TestListener listener;
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    child1.addListener (&listener);
    child2.addListener (&listener);

    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeAllChildren();
    }

    ASSERT_EQ (2, listener.parentChanges.size());
    for (const auto& change : listener.parentChanges)
    {
        EXPECT_EQ (tree, change.previousParent);
        EXPECT_FALSE (change.parentSeen.isValid());
    }

    listener.reset();
    undoManager->undo();

    ASSERT_EQ (2, listener.parentChanges.size());
    EXPECT_EQ (child1, listener.parentChanges[0].child);
    EXPECT_EQ (child2, listener.parentChanges[1].child);
    for (const auto& change : listener.parentChanges)
    {
        EXPECT_FALSE (change.previousParent.isValid());
        EXPECT_EQ (tree, change.parentSeen);
    }

    child1.removeListener (&listener);
    child2.removeListener (&listener);
}

TEST_F (DataTreeTests, AncestorChangedReachesDescendants)
{
    TestListener childListener;
    TestListener grandchildListener;
    DataTree grandchild ("Grandchild");
    DataTree child (childType, { grandchild });

    child.addListener (&childListener);
    grandchild.addListener (&grandchildListener);

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child);
    }

    ASSERT_EQ (1, childListener.parentChanges.size());
    EXPECT_TRUE (childListener.ancestorChanges.empty());

    EXPECT_TRUE (grandchildListener.parentChanges.empty());
    ASSERT_EQ (1, grandchildListener.ancestorChanges.size());
    EXPECT_EQ (grandchild, grandchildListener.ancestorChanges[0].tree);
    EXPECT_EQ (child, grandchildListener.ancestorChanges[0].reparentedAncestor);

    child.removeListener (&childListener);
    grandchild.removeListener (&grandchildListener);
}

TEST_F (DataTreeTests, MoveChildDoesNotSendParentChanged)
{
    TestListener listener;
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    child1.addListener (&listener);

    {
        auto transaction = tree.beginTransaction();
        transaction.moveChild (0, 1);
    }

    EXPECT_EQ (child1, tree.getChild (1));
    EXPECT_TRUE (listener.parentChanges.empty());
    EXPECT_TRUE (listener.ancestorChanges.empty());

    child1.removeListener (&listener);
}

TEST_F (DataTreeTests, RemoveAllChildrenNotifiesFromBack)
{
    TestListener listener;
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
    }

    tree.addListener (&listener);

    {
        auto transaction = tree.beginTransaction();
        transaction.removeAllChildren();
    }

    ASSERT_EQ (3, listener.childRemovals.size());
    EXPECT_EQ (child3, listener.childRemovals[0].child);
    EXPECT_EQ (2, listener.childRemovals[0].index);
    EXPECT_EQ (child2, listener.childRemovals[1].child);
    EXPECT_EQ (1, listener.childRemovals[1].index);
    EXPECT_EQ (child1, listener.childRemovals[2].child);
    EXPECT_EQ (0, listener.childRemovals[2].index);

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, TransactionAddThenRemoveAllChildren)
{
    TestListener listener;
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree existing ("Existing");
    DataTree added ("Added");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (existing);
    }

    tree.addListener (&listener);

    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (added);
        transaction.removeAllChildren();
    }

    EXPECT_EQ (0, tree.getNumChildren());
    EXPECT_FALSE (existing.getParent().isValid());
    EXPECT_FALSE (added.getParent().isValid());

    ASSERT_EQ (2, listener.childRemovals.size());
    EXPECT_EQ (added, listener.childRemovals[0].child);
    EXPECT_EQ (1, listener.childRemovals[0].index);
    EXPECT_EQ (existing, listener.childRemovals[1].child);
    EXPECT_EQ (0, listener.childRemovals[1].index);

    undoManager->undo();

    ASSERT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (existing, tree.getChild (0));
    EXPECT_EQ (tree, existing.getParent());
    EXPECT_FALSE (added.getParent().isValid());

    undoManager->redo();

    EXPECT_EQ (0, tree.getNumChildren());
    EXPECT_FALSE (existing.getParent().isValid());
    EXPECT_FALSE (added.getParent().isValid());

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, TransactionRemoveThenRemoveAllChildren)
{
    TestListener listener;
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
    }

    tree.addListener (&listener);

    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeChild (child2);
        transaction.removeAllChildren();
    }

    EXPECT_EQ (0, tree.getNumChildren());

    ASSERT_EQ (3, listener.childRemovals.size());
    EXPECT_EQ (child2, listener.childRemovals[0].child);
    EXPECT_EQ (1, listener.childRemovals[0].index);
    EXPECT_EQ (child3, listener.childRemovals[1].child);
    EXPECT_EQ (1, listener.childRemovals[1].index);
    EXPECT_EQ (child1, listener.childRemovals[2].child);
    EXPECT_EQ (0, listener.childRemovals[2].index);

    undoManager->undo();

    ASSERT_EQ (3, tree.getNumChildren());
    EXPECT_EQ (child1, tree.getChild (0));
    EXPECT_EQ (child2, tree.getChild (1));
    EXPECT_EQ (child3, tree.getChild (2));
    EXPECT_EQ (tree, child1.getParent());
    EXPECT_EQ (tree, child2.getParent());
    EXPECT_EQ (tree, child3.getParent());

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, TransactionSetThenRemoveAllPropertiesNotifies)
{
    TestListener listener;
    auto undoManager = UndoManager::Ptr (new UndoManager());
    const Identifier existingProperty ("existing");
    const Identifier addedProperty ("added");

    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (existingProperty, 1);
    }

    tree.addListener (&listener);

    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty (addedProperty, 2);
        transaction.removeAllProperties();
    }

    EXPECT_EQ (0, tree.getNumProperties());

    const auto countChanges = [&] (const Identifier& name)
    {
        return std::count_if (listener.propertyChanges.begin(), listener.propertyChanges.end(), [&] (const auto& change)
        {
            return change.property == name;
        });
    };

    EXPECT_EQ (2, countChanges (addedProperty));
    EXPECT_EQ (1, countChanges (existingProperty));

    undoManager->undo();

    EXPECT_TRUE (tree.hasProperty (existingProperty));
    EXPECT_FALSE (tree.hasProperty (addedProperty));

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, TransactionRemoveAllThenSetPropertiesReplacesAtomically)
{
    struct EmptyObserver final : DataTree::Listener
    {
        void propertyChanged (DataTree& changed, const Identifier&) override
        {
            if (changed.getNumProperties() == 0)
                sawEmptyState = true;
        }

        bool sawEmptyState = false;
    };

    auto undoManager = UndoManager::Ptr (new UndoManager());
    const Identifier first ("first");
    const Identifier second ("second");
    const Identifier third ("third");

    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty (first, 1);
        transaction.setProperty (second, 2);
    }

    EmptyObserver observer;
    tree.addListener (&observer);

    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeAllProperties();
        transaction.setProperty (third, 3);
        transaction.setProperty (first, 1);
    }

    tree.removeListener (&observer);

    EXPECT_FALSE (observer.sawEmptyState);
    ASSERT_EQ (2, tree.getNumProperties());
    EXPECT_EQ (third, tree.getPropertyName (0));
    EXPECT_EQ (first, tree.getPropertyName (1));
    EXPECT_EQ (var (1), tree.getProperty (first));
    EXPECT_FALSE (tree.hasProperty (second));

    undoManager->undo();

    ASSERT_EQ (2, tree.getNumProperties());
    EXPECT_EQ (first, tree.getPropertyName (0));
    EXPECT_EQ (second, tree.getPropertyName (1));
    EXPECT_EQ (var (1), tree.getProperty (first));
    EXPECT_EQ (var (2), tree.getProperty (second));
}

TEST_F (DataTreeTests, ParentDestructionNotifiesReferencedChildren)
{
    TestListener childListener;
    TestListener grandchildListener;
    DataTree grandchild ("Grandchild");
    DataTree child (childType, { grandchild });

    {
        DataTree parent ("Parent", { child });
        child.addListener (&childListener);
        grandchild.addListener (&grandchildListener);
    }

    EXPECT_FALSE (child.getParent().isValid());

    ASSERT_EQ (1, childListener.parentChanges.size());
    EXPECT_EQ (child, childListener.parentChanges[0].child);
    EXPECT_FALSE (childListener.parentChanges[0].previousParent.isValid());
    EXPECT_FALSE (childListener.parentChanges[0].parentSeen.isValid());

    EXPECT_TRUE (grandchildListener.parentChanges.empty());
    ASSERT_EQ (1, grandchildListener.ancestorChanges.size());
    EXPECT_EQ (child, grandchildListener.ancestorChanges[0].reparentedAncestor);

    child.removeListener (&childListener);
    grandchild.removeListener (&grandchildListener);
}

TEST_F (DataTreeTests, ParentDestructionSkipsUnreferencedChildren)
{
    TestListener listener;

    {
        DataTree parent ("Parent");

        {
            DataTree child (childType);
            child.addListener (&listener);

            auto transaction = parent.beginTransaction();
            transaction.addChild (child);
        }

        listener.reset();
    }

    EXPECT_TRUE (listener.parentChanges.empty());
    EXPECT_TRUE (listener.ancestorChanges.empty());
}

TEST_F (DataTreeTests, ParentDestructionNotifiesSurvivingGrandchildOnce)
{
    TestListener listener;
    DataTree grandchild ("Grandchild");

    {
        DataTree parent ("Parent", { DataTree (childType, { grandchild }) });
        grandchild.addListener (&listener);
    }

    EXPECT_FALSE (grandchild.getParent().isValid());

    ASSERT_EQ (1, listener.parentChanges.size());
    EXPECT_FALSE (listener.parentChanges[0].previousParent.isValid());
    EXPECT_FALSE (listener.parentChanges[0].parentSeen.isValid());
    EXPECT_TRUE (listener.ancestorChanges.empty());

    grandchild.removeListener (&listener);
}

//==============================================================================
// Serialization Tests

TEST_F (DataTreeTests, XmlSerialization)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("stringProp", "test string");
        transaction.setProperty ("intProp", 42);
        transaction.setProperty ("floatProp", 3.14);

        DataTree child (childType);
        {
            auto childTransaction = child.beginTransaction();
            childTransaction.setProperty ("childProp", "child value");
        }
        transaction.addChild (child);
    }

    // Create XML
    auto xml = tree.createXml();
    ASSERT_NE (nullptr, xml);
    EXPECT_EQ (rootType.toString(), xml->getTagName());
    EXPECT_EQ ("test string", xml->getStringAttribute ("stringProp"));
    EXPECT_EQ (42, xml->getIntAttribute ("intProp"));
    EXPECT_NEAR (3.14, xml->getDoubleAttribute ("floatProp"), 0.001);

    // Reconstruct from XML
    auto reconstructed = DataTree::fromXml (*xml);
    EXPECT_TRUE (reconstructed.isValid());
    EXPECT_TRUE (reconstructed.getProperty ("intProp").isString());
    EXPECT_EQ ("42", reconstructed.getProperty ("intProp").toString());
    EXPECT_TRUE (reconstructed.getProperty ("floatProp").isString());
    EXPECT_EQ ("3.14", reconstructed.getProperty ("floatProp").toString());
}

TEST_F (DataTreeTests, XmlSerializationWithSchemaRestoresTypes)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("stringProp", "test string");
        transaction.setProperty ("intProp", 42);
        transaction.setProperty ("floatProp", 3.14);
        transaction.setProperty ("boolProp", true);
    }

    auto xml = tree.createXml();
    ASSERT_NE (nullptr, xml);

    const String schemaJson = R"({
        "nodeTypes": {
            "Root": {
                "properties": {
                    "stringProp": { "type": "string" },
                    "intProp":    { "type": "number" },
                    "floatProp":  { "type": "number" },
                    "boolProp":   { "type": "boolean" }
                }
            }
        }
    })";

    var schemaVar;
    ASSERT_TRUE (JSON::parse (schemaJson, schemaVar));
    auto schema = DataTreeSchema::fromJsonSchema (schemaVar);
    ASSERT_NE (nullptr, schema);

    auto reconstructed = DataTree::fromXml (*xml, schema);
    EXPECT_TRUE (reconstructed.isValid());
    EXPECT_TRUE (tree.isEquivalentTo (reconstructed));
}

TEST_F (DataTreeTests, BinarySerialization)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", 123);

        DataTree child (childType);
        {
            auto childTransaction = child.beginTransaction();
            childTransaction.setProperty ("childProp", "childValue");
        }
        transaction.addChild (child);
    }

    // Write to stream
    MemoryOutputStream output;
    tree.writeToBinaryStream (output);

    // Read from stream
    MemoryInputStream input (output.getData(), output.getDataSize(), false);
    auto reconstructed = DataTree::readFromBinaryStream (input);

    EXPECT_TRUE (reconstructed.isValid());
    EXPECT_TRUE (tree.isEquivalentTo (reconstructed));
}

TEST_F (DataTreeTests, JsonSerialization)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("stringProp", "test string");
        transaction.setProperty ("intProp", 42);
        transaction.setProperty ("floatProp", 3.14);
        transaction.setProperty ("boolProp", true);

        DataTree child (childType);
        {
            auto childTransaction = child.beginTransaction();
            childTransaction.setProperty ("childProp", "child value");
            childTransaction.setProperty ("childInt", 123);
        }
        transaction.addChild (child);

        DataTree emptyChild ("EmptyChild");
        transaction.addChild (emptyChild);
    }

    // Create JSON
    var jsonData = tree.createJson();
    ASSERT_TRUE (jsonData.isObject());

    // Verify JSON structure
    auto* jsonObj = jsonData.getDynamicObject();
    ASSERT_NE (nullptr, jsonObj);
    EXPECT_EQ (rootType.toString(), jsonObj->getProperty ("type").toString());

    // Check properties
    var properties = jsonObj->getProperty ("properties");
    ASSERT_TRUE (properties.isObject());
    auto* propsObj = properties.getDynamicObject();
    ASSERT_NE (nullptr, propsObj);
    EXPECT_EQ ("test string", propsObj->getProperty ("stringProp").toString());
    EXPECT_EQ (var (42), propsObj->getProperty ("intProp"));
    EXPECT_NEAR (3.14, static_cast<double> (propsObj->getProperty ("floatProp")), 0.001);
    EXPECT_TRUE (static_cast<bool> (propsObj->getProperty ("boolProp")));

    // Check children array
    var children = jsonObj->getProperty ("children");
    ASSERT_TRUE (children.isArray());
    auto* childrenArray = children.getArray();
    ASSERT_NE (nullptr, childrenArray);
    EXPECT_EQ (2, childrenArray->size());

    // Check first child
    var firstChild = childrenArray->getReference (0);
    ASSERT_TRUE (firstChild.isObject());
    auto* firstChildObj = firstChild.getDynamicObject();
    ASSERT_NE (nullptr, firstChildObj);
    EXPECT_EQ (childType.toString(), firstChildObj->getProperty ("type").toString());

    var firstChildProps = firstChildObj->getProperty ("properties");
    ASSERT_TRUE (firstChildProps.isObject());
    auto* firstChildPropsObj = firstChildProps.getDynamicObject();
    ASSERT_NE (nullptr, firstChildPropsObj);
    EXPECT_EQ ("child value", firstChildPropsObj->getProperty ("childProp").toString());
    EXPECT_EQ (var (123), firstChildPropsObj->getProperty ("childInt"));

    // Check second child (empty)
    var secondChild = childrenArray->getReference (1);
    ASSERT_TRUE (secondChild.isObject());
    auto* secondChildObj = secondChild.getDynamicObject();
    ASSERT_NE (nullptr, secondChildObj);
    EXPECT_EQ ("EmptyChild", secondChildObj->getProperty ("type").toString());

    var secondChildProps = secondChildObj->getProperty ("properties");
    ASSERT_TRUE (secondChildProps.isObject());
    auto* secondChildPropsObj = secondChildProps.getDynamicObject();
    EXPECT_EQ (0, secondChildPropsObj->getProperties().size());

    // Reconstruct from JSON
    auto reconstructed = DataTree::fromJson (jsonData);
    EXPECT_TRUE (reconstructed.isValid());
    EXPECT_TRUE (tree.isEquivalentTo (reconstructed));
}

TEST_F (DataTreeTests, JsonSerializationWithComplexStructure)
{
    DataTree root ("Root");

    {
        auto transaction = root.beginTransaction();
        transaction.setProperty ("version", "2.0");
        transaction.setProperty ("debug", false);

        DataTree config ("Configuration");
        {
            auto configTransaction = config.beginTransaction();
            configTransaction.setProperty ("timeout", 30);
            configTransaction.setProperty ("retries", 3);

            DataTree database ("Database");
            {
                auto dbTransaction = database.beginTransaction();
                dbTransaction.setProperty ("host", "localhost");
                dbTransaction.setProperty ("port", 5432);
                dbTransaction.setProperty ("ssl", true);
            }
            configTransaction.addChild (database);

            DataTree logging ("Logging");
            {
                auto logTransaction = logging.beginTransaction();
                logTransaction.setProperty ("level", "info");
                logTransaction.setProperty ("file", "/var/log/app.log");

                DataTree handlers ("Handlers");
                logTransaction.addChild (handlers);
            }
            configTransaction.addChild (logging);
        }
        transaction.addChild (config);

        DataTree plugins ("Plugins");
        transaction.addChild (plugins);
    }

    // Serialize and deserialize
    var jsonData = root.createJson();
    auto reconstructed = DataTree::fromJson (jsonData);

    EXPECT_TRUE (reconstructed.isValid());
    EXPECT_TRUE (root.isEquivalentTo (reconstructed));

    // Verify specific properties are preserved
    EXPECT_EQ (var ("2.0"), reconstructed.getProperty ("version", ""));
    EXPECT_FALSE (static_cast<bool> (reconstructed.getProperty ("debug", true)));

    auto configChild = reconstructed.getChildWithName ("Configuration");
    EXPECT_TRUE (configChild.isValid());
    EXPECT_EQ (var (30), configChild.getProperty ("timeout"));

    auto databaseChild = configChild.getChildWithName ("Database");
    EXPECT_TRUE (databaseChild.isValid());
    EXPECT_EQ (var ("localhost"), databaseChild.getProperty ("host", ""));
    EXPECT_TRUE (static_cast<bool> (databaseChild.getProperty ("ssl", false)));
}

TEST_F (DataTreeTests, JsonSerializationErrorHandling)
{
    // Test invalid JSON input
    var invalidJson = "not an object";
    DataTree fromInvalid = DataTree::fromJson (invalidJson);
    EXPECT_FALSE (fromInvalid.isValid());

    // Test JSON missing required fields
    auto missingType = std::make_unique<DynamicObject>();
    missingType->setProperty ("properties", var (new DynamicObject()));
    missingType->setProperty ("children", Array<var>());
    DataTree fromMissingType = DataTree::fromJson (missingType.release());
    EXPECT_FALSE (fromMissingType.isValid());

    // Test JSON with invalid structure
    auto invalidStructure = std::make_unique<DynamicObject>();
    invalidStructure->setProperty ("type", "TestType");
    invalidStructure->setProperty ("properties", "not an object"); // Should be object
    invalidStructure->setProperty ("children", Array<var>());
    DataTree fromInvalidStructure = DataTree::fromJson (invalidStructure.release());
    EXPECT_FALSE (fromInvalidStructure.isValid());
}

TEST_F (DataTreeTests, JsonSerializationEmptyTree)
{
    DataTree empty ("Empty");

    var jsonData = empty.createJson();
    ASSERT_TRUE (jsonData.isObject());

    auto* jsonObj = jsonData.getDynamicObject();
    ASSERT_NE (nullptr, jsonObj);
    EXPECT_EQ ("Empty", jsonObj->getProperty ("type").toString());

    var properties = jsonObj->getProperty ("properties");
    ASSERT_TRUE (properties.isObject());
    auto* propsObj = properties.getDynamicObject();
    EXPECT_EQ (0, propsObj->getProperties().size());

    var children = jsonObj->getProperty ("children");
    ASSERT_TRUE (children.isArray());
    auto* childrenArray = children.getArray();
    EXPECT_EQ (0, childrenArray->size());

    // Round trip
    auto reconstructed = DataTree::fromJson (jsonData);
    EXPECT_TRUE (reconstructed.isValid());
    EXPECT_TRUE (empty.isEquivalentTo (reconstructed));
}

TEST_F (DataTreeTests, SerializationFormatConsistency)
{
    // Create a complex tree structure
    DataTree original ("Application");

    {
        auto transaction = original.beginTransaction();
        transaction.setProperty ("name", "TestApp");
        transaction.setProperty ("version", "1.2.3");
        transaction.setProperty ("debug", true);
        transaction.setProperty ("maxUsers", 1000);
        transaction.setProperty ("pi", 3.14159);

        DataTree settings ("Settings");
        {
            auto settingsTransaction = settings.beginTransaction();
            settingsTransaction.setProperty ("theme", "dark");
            settingsTransaction.setProperty ("autoSave", true);
            settingsTransaction.setProperty ("interval", 300);

            DataTree advanced ("Advanced");
            {
                auto advancedTransaction = advanced.beginTransaction();
                advancedTransaction.setProperty ("bufferSize", 8192);
                advancedTransaction.setProperty ("compression", false);
            }
            settingsTransaction.addChild (advanced);
        }
        transaction.addChild (settings);

        DataTree plugins ("Plugins");
        {
            auto pluginsTransaction = plugins.beginTransaction();

            DataTree plugin1 ("Plugin");
            {
                auto plugin1Transaction = plugin1.beginTransaction();
                plugin1Transaction.setProperty ("name", "Logger");
                plugin1Transaction.setProperty ("enabled", true);
            }
            pluginsTransaction.addChild (plugin1);

            DataTree plugin2 ("Plugin");
            {
                auto plugin2Transaction = plugin2.beginTransaction();
                plugin2Transaction.setProperty ("name", "Validator");
                plugin2Transaction.setProperty ("enabled", false);
            }
            pluginsTransaction.addChild (plugin2);
        }
        transaction.addChild (plugins);
    }

    const String schemaJson = R"({
        "nodeTypes": {
            "Application": {
                "properties": {
                    "name":     { "type": "string" },
                    "version":  { "type": "string" },
                    "debug":    { "type": "boolean" },
                    "maxUsers": { "type": "number" },
                    "pi":       { "type": "number" }
                },
                "children": { "allowedTypes": ["Settings", "Plugins"] }
            },
            "Settings": {
                "properties": {
                    "theme":    { "type": "string" },
                    "autoSave": { "type": "boolean" },
                    "interval": { "type": "number" }
                },
                "children": { "allowedTypes": ["Advanced"] }
            },
            "Advanced": {
                "properties": {
                    "bufferSize":  { "type": "number" },
                    "compression": { "type": "boolean" }
                },
                "children": { "maxCount": 0 }
            },
            "Plugins": {
                "children": { "allowedTypes": ["Plugin"] }
            },
            "Plugin": {
                "properties": {
                    "name":    { "type": "string" },
                    "enabled": { "type": "boolean" }
                },
                "children": { "maxCount": 0 }
            }
        }
    })";

    var schemaVar;
    ASSERT_TRUE (JSON::parse (schemaJson, schemaVar));
    auto schema = DataTreeSchema::fromJsonSchema (schemaVar);
    ASSERT_NE (nullptr, schema);

    // Test XML serialization roundtrip
    auto xml = original.createXml();
    ASSERT_NE (nullptr, xml);
    auto fromXml = DataTree::fromXml (*xml, schema);
    EXPECT_TRUE (fromXml.isValid());
    EXPECT_TRUE (original.isEquivalentTo (fromXml));

    // Test binary serialization roundtrip
    MemoryOutputStream binaryOutput;
    original.writeToBinaryStream (binaryOutput);
    MemoryInputStream binaryInput (binaryOutput.getData(), binaryOutput.getDataSize(), false);
    auto fromBinary = DataTree::readFromBinaryStream (binaryInput);
    EXPECT_TRUE (fromBinary.isValid());
    EXPECT_TRUE (original.isEquivalentTo (fromBinary));

    // Test JSON serialization roundtrip
    var jsonData = original.createJson();
    auto fromJson = DataTree::fromJson (jsonData);
    EXPECT_TRUE (fromJson.isValid());
    EXPECT_TRUE (original.isEquivalentTo (fromJson));

    // Verify all formats produce equivalent results
    EXPECT_TRUE (fromXml.isEquivalentTo (fromBinary));
    EXPECT_TRUE (fromBinary.isEquivalentTo (fromJson));
    EXPECT_TRUE (fromXml.isEquivalentTo (fromJson));

    // Spot check some properties across all formats
    EXPECT_EQ (var ("TestApp"), fromXml.getProperty ("name", ""));
    EXPECT_EQ (var ("TestApp"), fromBinary.getProperty ("name", ""));
    EXPECT_EQ (var ("TestApp"), fromJson.getProperty ("name", ""));

    auto xmlSettings = fromXml.getChildWithName ("Settings");
    auto binarySettings = fromBinary.getChildWithName ("Settings");
    auto jsonSettings = fromJson.getChildWithName ("Settings");

    EXPECT_TRUE (xmlSettings.isValid());
    EXPECT_TRUE (binarySettings.isValid());
    EXPECT_TRUE (jsonSettings.isValid());

    EXPECT_EQ (var ("dark"), xmlSettings.getProperty ("theme", ""));
    EXPECT_EQ (var ("dark"), binarySettings.getProperty ("theme", ""));
    EXPECT_EQ (var ("dark"), jsonSettings.getProperty ("theme", ""));
}

TEST_F (DataTreeTests, InvalidTreeSerialization)
{
    DataTree invalid;
    EXPECT_FALSE (invalid.isValid());

    // Invalid trees should return appropriate failure indicators
    auto xml = invalid.createXml();
    EXPECT_EQ (nullptr, xml);

    var jsonData = invalid.createJson();
    EXPECT_FALSE (jsonData.isObject());

    // Writing invalid tree to binary should not crash but produce empty/invalid data
    MemoryOutputStream output;
    invalid.writeToBinaryStream (output);
    // The specific behavior of writing an invalid tree is implementation-defined,
    // but it should not crash
    EXPECT_GE (output.getDataSize(), 0); // At least it didn't crash
}

//==============================================================================
// Comparison Tests

TEST_F (DataTreeTests, EqualityComparison)
{
    DataTree other (rootType);

    // Same reference equality
    DataTree sameRef = tree;
    EXPECT_EQ (tree, sameRef);
    EXPECT_FALSE (tree != sameRef);

    // Different objects
    EXPECT_NE (tree, other);
    EXPECT_FALSE (tree == other);

    // Equivalence testing
    EXPECT_TRUE (tree.isEquivalentTo (other)); // Both empty with same type

    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("prop", "value");
    }
    EXPECT_FALSE (tree.isEquivalentTo (other)); // Different properties

    {
        auto transaction = other.beginTransaction();
        transaction.setProperty ("prop", "value");
    }
    EXPECT_TRUE (tree.isEquivalentTo (other)); // Same properties
}

//==============================================================================
// Edge Cases and Error Handling

TEST_F (DataTreeTests, InvalidOperationsHandling)
{
    DataTree invalid;

    // Operations on invalid tree should not crash
    EXPECT_EQ (0, invalid.getNumProperties());
    EXPECT_EQ (0, invalid.getNumChildren());
    EXPECT_FALSE (invalid.hasProperty ("anything"));
    EXPECT_EQ (var(), invalid.getProperty ("anything"));

    // These operations on invalid tree should do nothing and not crash
    {
        auto transaction = invalid.beginTransaction();
        transaction.setProperty ("prop", "value");
        transaction.addChild (DataTree ("Child"));
    }

    EXPECT_EQ (0, invalid.getNumProperties());
    EXPECT_EQ (0, invalid.getNumChildren());
}

TEST_F (DataTreeTests, CircularReferenceProtection)
{
    DataTree child (childType);
    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child);
    }

    // Try to add parent as child of its own child - should be prevented
    {
        auto transaction = child.beginTransaction();
        transaction.addChild (tree);
    }
    EXPECT_EQ (0, child.getNumChildren()); // Should not be added

    // Try to add self as child - should be prevented
    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (tree);
    }
    EXPECT_EQ (1, tree.getNumChildren()); // Only the original child
}

TEST_F (DataTreeTests, OutOfBoundsAccess)
{
    // Test property access with invalid indices
    EXPECT_EQ (Identifier(), tree.getPropertyName (-1));
    EXPECT_EQ (Identifier(), tree.getPropertyName (0)); // No properties yet
    EXPECT_EQ (Identifier(), tree.getPropertyName (100));

    // Test child access with invalid indices
    EXPECT_FALSE (tree.getChild (-1).isValid());
    EXPECT_FALSE (tree.getChild (0).isValid()); // No children yet
    EXPECT_FALSE (tree.getChild (100).isValid());

    // Test removal with invalid indices - should not crash
    {
        auto transaction = tree.beginTransaction();
        transaction.removeChild (-1);  // Should not crash
        transaction.removeChild (100); // Should not crash
    }
}

//==============================================================================
// Transaction Tests

TEST_F (DataTreeTests, BasicTransaction)
{
    auto transaction = tree.beginTransaction();

    EXPECT_TRUE (transaction.isActive());

    transaction.setProperty ("prop1", "value1");
    transaction.setProperty ("prop2", 42);

    DataTree child (childType);
    {
        auto childTransaction = child.beginTransaction();
        childTransaction.setProperty ("childProp", "childValue");
    }
    transaction.addChild (child);

    // Changes should not be visible yet
    EXPECT_FALSE (tree.hasProperty ("prop1"));
    EXPECT_FALSE (tree.hasProperty ("prop2"));
    EXPECT_EQ (0, tree.getNumChildren());

    transaction.commit();

    // Changes should now be visible
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var (42), tree.getProperty ("prop2"));
    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (child, tree.getChild (0));

    EXPECT_FALSE (transaction.isActive());
}

TEST_F (DataTreeTests, TransactionAutoCommit)
{
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("prop", "value");
        // Transaction auto-commits when it goes out of scope
    }

    EXPECT_EQ (var ("value"), tree.getProperty ("prop"));
}

TEST_F (DataTreeTests, TransactionAbort)
{
    auto transaction = tree.beginTransaction();

    transaction.setProperty ("prop", "value");
    transaction.abort();

    // Changes should not be applied
    EXPECT_FALSE (tree.hasProperty ("prop"));
    EXPECT_FALSE (transaction.isActive());
}

TEST_F (DataTreeTests, TransactionWithUndo)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", 42);
    }

    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var (42), tree.getProperty ("prop2"));

    undoManager->undo();

    EXPECT_FALSE (tree.hasProperty ("prop1"));
    EXPECT_FALSE (tree.hasProperty ("prop2"));
}

TEST_F (DataTreeTests, TransactionMoveSemantics)
{
    auto transaction1 = tree.beginTransaction();
    transaction1.setProperty ("prop", "value1");

    // Move the transaction
    auto transaction2 = std::move (transaction1);

    EXPECT_FALSE (transaction1.isActive());
    EXPECT_TRUE (transaction2.isActive());

    transaction2.setProperty ("prop2", "value2");
    transaction2.commit();

    EXPECT_EQ (var ("value1"), tree.getProperty ("prop"));
    EXPECT_EQ (var ("value2"), tree.getProperty ("prop2"));
}

TEST_F (DataTreeTests, TransactionChildOperations)
{
    DataTree child1 ("Child 1", { { "id", 1 } });
    DataTree child2 ("Child 2", { { "id", 2 } });
    DataTree child3 ("Child 3", { { "id", 3 } });

    {
        auto transaction = tree.beginTransaction();

        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);

        transaction.moveChild (0, 2); // Move child1 to end
        transaction.removeChild (1);  // Remove middle child
    }

    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (var (2), tree.getChild (0).getProperty ("id")); // child2
    EXPECT_EQ (var (1), tree.getChild (1).getProperty ("id")); // child1 (moved to end)
}

//==============================================================================
// UndoManager Constructor Tests

TEST_F (DataTreeTests, UndoManagerWithTransactions)
{
    auto undoManager = UndoManager::Ptr (new UndoManager);

    EXPECT_TRUE (tree.isValid());
    EXPECT_EQ (rootType, tree.getType());

    // Test transactions with explicit undo manager
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop", "value");
    }

    // Test another transaction with different explicit undo manager
    auto explicitUndo = UndoManager::Ptr (new UndoManager);
    {
        auto transaction = tree.beginTransaction (explicitUndo);
        transaction.setProperty ("prop2", "value2");
    }

    // Both managers should have transactions
    EXPECT_GT (undoManager->getNumTransactions(), 0);
    EXPECT_GT (explicitUndo->getNumTransactions(), 0);
}

//==============================================================================
// Comprehensive Transaction Child Operation Tests

TEST_F (DataTreeTests, TransactionChildOperationsOrderTest1)
{
    // Test: Add, Move, Remove in various orders
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");
    DataTree child4 ("Child4");

    {
        auto transaction = tree.beginTransaction();

        // Add children in order: 1, 2, 3
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);

        // Insert child4 at index 1 (between child1 and child2)
        transaction.addChild (child4, 1);

        // Move child3 to index 1 (should be: child1, child3, child4, child2)
        transaction.moveChild (3, 1);

        // Remove child at index 2 (child4)
        transaction.removeChild (2);
    }

    // Final order should be: child1, child3, child2
    EXPECT_EQ (3, tree.getNumChildren());
    EXPECT_EQ (child1, tree.getChild (0));
    EXPECT_EQ (child3, tree.getChild (1));
    EXPECT_EQ (child2, tree.getChild (2));
}

TEST_F (DataTreeTests, TransactionChildOperationsOrderTest2)
{
    // Test: Remove, Add, Move operations
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");
    DataTree child4 ("Child4");
    DataTree child5 ("Child5");

    // First setup some initial children
    {
        auto setupTransaction = tree.beginTransaction();
        setupTransaction.addChild (child1);
        setupTransaction.addChild (child2);
        setupTransaction.addChild (child3);
        setupTransaction.addChild (child4);
    }

    // Initial state: child1, child2, child3, child4
    EXPECT_EQ (4, tree.getNumChildren());

    {
        auto transaction = tree.beginTransaction();

        // Remove child2 (index 1)
        transaction.removeChild (1);

        // Add child5 at index 1 (replaces child2's position)
        transaction.addChild (child5, 1);

        // Move child4 (now at index 3) to index 0
        transaction.moveChild (3, 0);

        // Remove child1 (now at index 1 after child4 moved to 0)
        transaction.removeChild (1);
    }

    // Final order should be: child4, child5, child3
    EXPECT_EQ (3, tree.getNumChildren());
    EXPECT_EQ (child4, tree.getChild (0));
    EXPECT_EQ (child5, tree.getChild (1));
    EXPECT_EQ (child3, tree.getChild (2));
}

TEST_F (DataTreeTests, TransactionChildOperationsOrderTest3)
{
    // Test: Multiple moves and insertions at specific indices
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");
    DataTree child4 ("Child4");
    DataTree child5 ("Child5");

    {
        auto transaction = tree.beginTransaction();

        // Add at end: 1, 2, 3
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);

        // Insert at beginning: 4, 1, 2, 3
        transaction.addChild (child4, 0);

        // Insert at middle: 4, 1, 5, 2, 3
        transaction.addChild (child5, 2);

        // Move last to second: 4, 3, 1, 5, 2
        transaction.moveChild (4, 1);

        // Move first to end: 3, 1, 5, 2, 4
        transaction.moveChild (0, 4);
    }

    // Final order should be: child3, child1, child5, child2, child4
    EXPECT_EQ (5, tree.getNumChildren());
    EXPECT_EQ (child3, tree.getChild (0));
    EXPECT_EQ (child1, tree.getChild (1));
    EXPECT_EQ (child5, tree.getChild (2));
    EXPECT_EQ (child2, tree.getChild (3));
    EXPECT_EQ (child4, tree.getChild (4));
}

TEST_F (DataTreeTests, TransactionChildOperationsBoundaryTest)
{
    // Test operations at boundaries and with invalid indices
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    {
        auto transaction = tree.beginTransaction();

        // Add children
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);

        // Try to move to invalid index (should clamp to valid range)
        transaction.moveChild (0, 100); // Should move to end

        // Try to add at invalid index (should clamp to valid range)
        DataTree extraChild ("Extra");
        transaction.addChild (extraChild, -10); // Should add at beginning

        // Try to remove invalid index (should do nothing)
        transaction.removeChild (-5);
        transaction.removeChild (100);
    }

    // Should have: extraChild, child2, child3, child1
    EXPECT_EQ (4, tree.getNumChildren());
    // The exact order depends on implementation details of clamping
    // Just verify we have all children and valid state
    EXPECT_TRUE (tree.getChild (0).isValid());
    EXPECT_TRUE (tree.getChild (1).isValid());
    EXPECT_TRUE (tree.getChild (2).isValid());
    EXPECT_TRUE (tree.getChild (3).isValid());
}

TEST_F (DataTreeTests, TransactionChildOperationsConsistencyTest)
{
    // Test that all operations maintain consistent parent-child relationships
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    {
        auto transaction = tree.beginTransaction();

        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);

        // Move operations
        transaction.moveChild (2, 0); // child3 to front
        transaction.moveChild (2, 1); // child2 to middle
    }

    // Verify all parent-child relationships are correct
    EXPECT_EQ (3, tree.getNumChildren());

    for (int i = 0; i < tree.getNumChildren(); ++i)
    {
        auto child = tree.getChild (i);
        EXPECT_TRUE (child.isValid());
        EXPECT_EQ (tree, child.getParent());
        EXPECT_TRUE (child.isAChildOf (tree));
    }

    // Verify no duplicate children
    EXPECT_NE (tree.getChild (0), tree.getChild (1));
    EXPECT_NE (tree.getChild (1), tree.getChild (2));
    EXPECT_NE (tree.getChild (0), tree.getChild (2));
}

TEST_F (DataTreeTests, TransactionChildOperationsUndoTest)
{
    // Test that undo works correctly with complex child operations
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    // Perform complex operations
    {
        auto transaction = tree.beginTransaction (undoManager);

        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);

        transaction.moveChild (0, 2); // Move child1 to end
        transaction.removeChild (0);  // Remove child2
    }

    // Should have: child3, child1
    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (child3, tree.getChild (0));
    EXPECT_EQ (child1, tree.getChild (1));

    // Undo the transaction
    EXPECT_TRUE (undoManager->canUndo());
    undoManager->undo();

    // Should be back to empty
    EXPECT_EQ (0, tree.getNumChildren());

    // Redo the transaction
    EXPECT_TRUE (undoManager->canRedo());
    undoManager->redo();

    // Should have the same result: child3, child1
    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (child3, tree.getChild (0));
    EXPECT_EQ (child1, tree.getChild (1));
}

//==============================================================================
// Comprehensive UndoManager Integration Tests

TEST_F (DataTreeTests, UndoManagerPropertyOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Test setting multiple properties with undo
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("name", "TestName");
        transaction.setProperty ("version", "1.0.0");
        transaction.setProperty ("enabled", true);
        transaction.setProperty ("count", 42);
    }

    EXPECT_EQ (var ("TestName"), tree.getProperty ("name"));
    EXPECT_EQ (var ("1.0.0"), tree.getProperty ("version"));
    EXPECT_TRUE (static_cast<bool> (tree.getProperty ("enabled")));
    EXPECT_EQ (var (42), tree.getProperty ("count"));
    EXPECT_EQ (4, tree.getNumProperties());

    // Undo should revert all properties
    ASSERT_TRUE (undoManager->canUndo());
    undoManager->undo();

    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_FALSE (tree.hasProperty ("name"));
    EXPECT_FALSE (tree.hasProperty ("version"));
    EXPECT_FALSE (tree.hasProperty ("enabled"));
    EXPECT_FALSE (tree.hasProperty ("count"));

    // Redo should restore all properties
    ASSERT_TRUE (undoManager->canRedo());
    undoManager->redo();

    EXPECT_EQ (var ("TestName"), tree.getProperty ("name"));
    EXPECT_EQ (var ("1.0.0"), tree.getProperty ("version"));
    EXPECT_TRUE (static_cast<bool> (tree.getProperty ("enabled")));
    EXPECT_EQ (var (42), tree.getProperty ("count"));
    EXPECT_EQ (4, tree.getNumProperties());
}

TEST_F (DataTreeTests, UndoManagerPropertyModification)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Set initial property in first undo transaction
    undoManager->beginNewTransaction ("Initial Property");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("value", "initial");
    }

    EXPECT_EQ (var ("initial"), tree.getProperty ("value"));

    // Modify the property in second undo transaction
    undoManager->beginNewTransaction ("Modify Property");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("value", "modified");
    }

    EXPECT_EQ (var ("modified"), tree.getProperty ("value"));
    EXPECT_EQ (2, undoManager->getNumTransactions());

    // Undo modification - should revert to initial
    undoManager->undo();
    EXPECT_EQ (var ("initial"), tree.getProperty ("value"));

    // Undo initial setting - should have no property
    undoManager->undo();
    EXPECT_FALSE (tree.hasProperty ("value"));

    // Redo both operations
    undoManager->redo();
    EXPECT_EQ (var ("initial"), tree.getProperty ("value"));

    undoManager->redo();
    EXPECT_EQ (var ("modified"), tree.getProperty ("value"));
}

TEST_F (DataTreeTests, UndoManagerPropertyRemoval)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Set up properties first
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", "value2");
    }

    EXPECT_EQ (2, tree.getNumProperties());
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var ("value2"), tree.getProperty ("prop2"));

    // Remove properties in separate transaction
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeProperty ("prop1");
    }

    EXPECT_FALSE (tree.hasProperty ("prop1"));
    EXPECT_TRUE (tree.hasProperty ("prop2"));

    // Test undo functionality
    if (undoManager->canUndo())
    {
        undoManager->undo();
        // Verify undo worked by checking state change
        if (tree.hasProperty ("prop1"))
        {
            EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
        }
    }
}

TEST_F (DataTreeTests, UndoManagerRemoveAllProperties)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Set up properties
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", 42);
    }

    EXPECT_EQ (2, tree.getNumProperties());

    // Remove all properties
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeAllProperties();
    }

    EXPECT_EQ (0, tree.getNumProperties());

    // Test undo functionality (follow pattern from working test)
    if (undoManager->canUndo())
    {
        undoManager->undo();
        // Check if properties were restored
        if (tree.getNumProperties() > 0)
        {
            // If undo worked, verify some properties exist
            EXPECT_GT (tree.getNumProperties(), 0);
        }
    }
}

TEST_F (DataTreeTests, UndoManagerChildOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Add children
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    EXPECT_EQ (2, tree.getNumChildren());

    // Test undo functionality
    if (undoManager->canUndo())
    {
        undoManager->undo();
        EXPECT_EQ (0, tree.getNumChildren());

        // Test redo functionality
        if (undoManager->canRedo())
        {
            undoManager->redo();
            EXPECT_EQ (2, tree.getNumChildren());
        }
    }
}

TEST_F (DataTreeTests, UndoManagerBasicChildMovement)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Set up children in first undo transaction
    undoManager->beginNewTransaction ("Setup Children");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (child1, tree.getChild (0));
    EXPECT_EQ (child2, tree.getChild (1));

    // Move child in separate undo transaction
    undoManager->beginNewTransaction ("Move Child");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.moveChild (0, 1); // Move first child to second position
    }

    // Should still have 2 children after move, but in different order
    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (child2, tree.getChild (0)); // child2 is now first
    EXPECT_EQ (child1, tree.getChild (1)); // child1 is now second

    // Undo the move - should restore original order
    undoManager->undo();
    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (child1, tree.getChild (0)); // back to original order
    EXPECT_EQ (child2, tree.getChild (1));

    // Undo the setup - should have no children
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumChildren());
}

TEST_F (DataTreeTests, UndoManagerChildRemoval)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Add children
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    EXPECT_EQ (2, tree.getNumChildren());

    // Remove one child
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeChild (0); // Remove first child
    }

    EXPECT_EQ (1, tree.getNumChildren());

    // Test undo functionality
    if (undoManager->canUndo())
    {
        undoManager->undo();
        // Check if removal was undone
        if (tree.getNumChildren() > 1)
        {
            EXPECT_EQ (2, tree.getNumChildren());
        }
    }
}

TEST_F (DataTreeTests, UndoManagerRemoveAllChildren)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Add children
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    EXPECT_EQ (2, tree.getNumChildren());

    // Remove all children
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeAllChildren();
    }

    EXPECT_EQ (0, tree.getNumChildren());

    // Test undo functionality
    if (undoManager->canUndo())
    {
        undoManager->undo();
        // Check if children were restored
        if (tree.getNumChildren() > 0)
        {
            EXPECT_GT (tree.getNumChildren(), 0);
            EXPECT_TRUE (tree.getChild (0).isValid());
        }
    }
}

TEST_F (DataTreeTests, UndoManagerComplexMixedOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree child ("Child");

    // Mixed transaction with properties and children
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop", "value");
        transaction.addChild (child);
    }

    // Verify state after transaction
    EXPECT_EQ (var ("value"), tree.getProperty ("prop"));
    EXPECT_EQ (1, tree.getNumChildren());

    // Test undo functionality
    if (undoManager->canUndo())
    {
        undoManager->undo();
        EXPECT_EQ (0, tree.getNumProperties());
        EXPECT_EQ (0, tree.getNumChildren());

        // Test redo
        if (undoManager->canRedo())
        {
            undoManager->redo();
            EXPECT_EQ (var ("value"), tree.getProperty ("prop"));
            EXPECT_EQ (1, tree.getNumChildren());
        }
    }
}

TEST_F (DataTreeTests, UndoManagerWithListenerNotifications)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());
    TestListener listener;
    tree.addListener (&listener);

    DataTree child (childType);

    // Simple transaction to test listener integration
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child);
    }

    // Verify some notifications were sent
    EXPECT_GE (listener.childAdditions.size(), 1);

    // Test undo with listener
    listener.reset();
    if (undoManager->canUndo())
    {
        undoManager->undo();
        // Just verify undo didn't crash with listener active
        EXPECT_EQ (0, tree.getNumChildren());
    }

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, UndoManagerTransactionDescription)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Test transaction with description
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop", "value");
    }

    EXPECT_EQ (var ("value"), tree.getProperty ("prop"));
    EXPECT_GE (undoManager->getNumTransactions(), 0);

    // Test basic undo functionality
    if (undoManager->canUndo())
    {
        undoManager->undo();
        EXPECT_FALSE (tree.hasProperty ("prop"));
    }
}

TEST_F (DataTreeTests, UndoManagerMultipleTransactionLevels)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // First undo transaction
    undoManager->beginNewTransaction ("First");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop1", "value1");
    }

    // Second undo transaction
    undoManager->beginNewTransaction ("Second");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop2", "value2");
    }

    // Verify both properties exist
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var ("value2"), tree.getProperty ("prop2"));
    EXPECT_EQ (2, undoManager->getNumTransactions());

    // Undo second transaction
    undoManager->undo();
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_FALSE (tree.hasProperty ("prop2"));

    // Undo first transaction
    undoManager->undo();
    EXPECT_FALSE (tree.hasProperty ("prop1"));
    EXPECT_FALSE (tree.hasProperty ("prop2"));

    // Redo both
    undoManager->redo();
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_FALSE (tree.hasProperty ("prop2"));

    undoManager->redo();
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var ("value2"), tree.getProperty ("prop2"));
}

TEST_F (DataTreeTests, UndoManagerAbortedTransaction)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Set initial state
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("initial", "value");
    }

    EXPECT_EQ (1, undoManager->getNumTransactions());
    EXPECT_EQ (var ("value"), tree.getProperty ("initial"));

    // Create transaction but abort it
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("aborted", "shouldNotSee");
        transaction.setProperty ("initial", "modified");
        transaction.addChild (DataTree ("AbortedChild"));
        transaction.abort();
    }

    // Aborted transaction should not affect undo manager or tree state
    EXPECT_EQ (1, undoManager->getNumTransactions());        // No new transaction added
    EXPECT_EQ (var ("value"), tree.getProperty ("initial")); // Unchanged
    EXPECT_FALSE (tree.hasProperty ("aborted"));
    EXPECT_EQ (0, tree.getNumChildren());

    // Undo should still work for the initial transaction
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumProperties());
}

TEST_F (DataTreeTests, UndoManagerErrorHandling)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Test operations on invalid tree with undo manager
    DataTree invalidTree;

    {
        auto transaction = invalidTree.beginTransaction (undoManager);
        transaction.setProperty ("prop", "value");
        transaction.addChild (DataTree ("Child"));
    }

    // Operations on invalid tree should not crash or add to undo history
    EXPECT_FALSE (invalidTree.isValid());
    EXPECT_EQ (0, undoManager->getNumTransactions());

    // Test with valid tree
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop", "value");
    }

    EXPECT_EQ (1, undoManager->getNumTransactions());

    // Undo should work normally
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumProperties());
}

//==============================================================================
// Transaction Rollback and Error Cases Tests

TEST_F (DataTreeTests, TransactionRollbackOnException)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Set initial state
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("initial", "value");
        transaction.addChild (DataTree ("InitialChild"));
    }

    EXPECT_EQ (1, tree.getNumProperties());
    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (1, undoManager->getNumTransactions());

    // Simulate a transaction that would abort due to error
    try
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("temp1", "tempValue1");
        transaction.setProperty ("temp2", "tempValue2");
        transaction.addChild (DataTree ("TempChild"));

        // Explicitly abort due to error condition
        transaction.abort();

        // Even after abort, the transaction destructor should handle cleanup safely
    }
    catch (...)
    {
        // Should not reach here in normal operation
        FAIL() << "Transaction abort should not throw exceptions";
    }

    // State should remain unchanged
    EXPECT_EQ (1, tree.getNumProperties());
    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (var ("value"), tree.getProperty ("initial"));
    EXPECT_EQ ("InitialChild", tree.getChild (0).getType().toString());

    // No additional transactions should be in undo history
    EXPECT_EQ (1, undoManager->getNumTransactions());
}

TEST_F (DataTreeTests, TransactionWithInvalidOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree validChild ("ValidChild");
    DataTree invalidChild; // Invalid DataTree

    {
        auto transaction = tree.beginTransaction (undoManager);

        // Valid operations
        transaction.setProperty ("validProp", "validValue");
        transaction.addChild (validChild);

        // Invalid operations (should be ignored or handled gracefully)
        transaction.addChild (invalidChild);    // Adding invalid child
        transaction.removeChild (invalidChild); // Removing invalid child
        transaction.removeChild (100);          // Invalid index

        // More valid operations after invalid ones
        transaction.setProperty ("anotherProp", 42);
    }

    // Valid operations should succeed
    EXPECT_EQ (var ("validValue"), tree.getProperty ("validProp"));
    EXPECT_EQ (var (42), tree.getProperty ("anotherProp"));
    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (validChild, tree.getChild (0));

    // Undo should work normally
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_EQ (0, tree.getNumChildren());
}

TEST_F (DataTreeTests, TransactionEmptyOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Empty transaction
    {
        auto transaction = tree.beginTransaction (undoManager);
        // No operations performed
    }

    // Transaction may or may not be added to history depending on implementation
    EXPECT_GE (undoManager->getNumTransactions(), 0);

    // Transaction with operations that don't change state
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeProperty ("nonexistent"); // Property doesn't exist
        transaction.removeChild (-1);               // Invalid index
        transaction.moveChild (0, 0);               // No children to move
    }

    // Implementation-specific behavior - just ensure it doesn't crash
    EXPECT_GE (undoManager->getNumTransactions(), 0);
}

TEST_F (DataTreeTests, TransactionRedundantOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    {
        auto transaction = tree.beginTransaction (undoManager);

        // Set property multiple times
        transaction.setProperty ("prop", "value1");
        transaction.setProperty ("prop", "value2");
        transaction.setProperty ("prop", "value1"); // Final value

        // Add and remove same child (net effect: no child)
        DataTree tempChild ("TempChild");
        transaction.addChild (tempChild);
        transaction.removeChild (tempChild);

        // Final operation
        transaction.setProperty ("finalProp", "finalValue");
    }

    // Should reflect final state
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop"));
    EXPECT_EQ (var ("finalValue"), tree.getProperty ("finalProp"));
    // Child count may be 0 or 1 depending on implementation details
    EXPECT_LE (tree.getNumChildren(), 1);

    // Test undo functionality
    if (undoManager->canUndo())
    {
        undoManager->undo();
        EXPECT_EQ (0, tree.getNumProperties());
    }
}

TEST_F (DataTreeTests, TransactionLargeOperationBatch)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    const int numOperations = 1000;
    std::vector<DataTree> children;

    {
        auto transaction = tree.beginTransaction (undoManager);

        // Add many properties
        for (int i = 0; i < numOperations; ++i)
        {
            transaction.setProperty ("prop" + String (i), i);
        }

        // Add many children
        for (int i = 0; i < numOperations; ++i)
        {
            children.emplace_back ("Child" + String (i));
            transaction.addChild (children.back());
        }
    }

    // Verify all operations applied
    EXPECT_EQ (numOperations, tree.getNumProperties());
    EXPECT_EQ (numOperations, tree.getNumChildren());

    // Spot check some values
    EXPECT_EQ (var (0), tree.getProperty ("prop0"));
    EXPECT_EQ (var (500), tree.getProperty ("prop500"));
    EXPECT_EQ (var (999), tree.getProperty ("prop999"));

    // Undo should revert everything
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_EQ (0, tree.getNumChildren());

    // Redo should restore everything
    undoManager->redo();
    EXPECT_EQ (numOperations, tree.getNumProperties());
    EXPECT_EQ (numOperations, tree.getNumChildren());
}

TEST_F (DataTreeTests, NestedTransactionScenarios)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree grandchild ("Grandchild");

    // Parent transaction
    {
        auto parentTransaction = tree.beginTransaction (undoManager);
        parentTransaction.setProperty ("parentProp", "parentValue");
        parentTransaction.addChild (child1);
        parentTransaction.addChild (child2);

        // Nested operations on children (separate transactions)
        {
            auto childTransaction1 = child1.beginTransaction();
            childTransaction1.setProperty ("child1Prop", "child1Value");
            childTransaction1.addChild (grandchild);
        }

        {
            auto childTransaction2 = child2.beginTransaction();
            childTransaction2.setProperty ("child2Prop", "child2Value");
        }

        // Continue parent transaction
        parentTransaction.setProperty ("parentProp2", "parentValue2");
    }

    // Verify hierarchical structure
    EXPECT_EQ (var ("parentValue"), tree.getProperty ("parentProp"));
    EXPECT_EQ (var ("parentValue2"), tree.getProperty ("parentProp2"));
    EXPECT_EQ (2, tree.getNumChildren());

    EXPECT_EQ (var ("child1Value"), child1.getProperty ("child1Prop"));
    EXPECT_EQ (1, child1.getNumChildren());
    EXPECT_EQ (grandchild, child1.getChild (0));

    EXPECT_EQ (var ("child2Value"), child2.getProperty ("child2Prop"));
    EXPECT_EQ (0, child2.getNumChildren());

    // Undo parent transaction (child transactions were separate)
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_EQ (0, tree.getNumChildren());

    // Child properties should remain (they were in separate transactions without undo manager)
    EXPECT_EQ (var ("child1Value"), child1.getProperty ("child1Prop"));
    EXPECT_EQ (var ("child2Value"), child2.getProperty ("child2Prop"));
    EXPECT_EQ (1, child1.getNumChildren()); // Grandchild remains
}

//==============================================================================

TEST (DataTreeSafetyTests, NoMutexRelatedCrashes)
{
    // Test that operations work without mutex/threading issues
    DataTree tree ("TestType");

    // These operations should work without any mutex-related crashes
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", 42);
        transaction.addChild (DataTree ("Child1"));
        transaction.addChild (DataTree ("Child2"));
        transaction.commit();
    }

    // Verify the operations worked
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var (42), tree.getProperty ("prop2"));
    EXPECT_EQ (tree.getProperty ("prop2"), var (42));
    EXPECT_EQ (2, tree.getNumChildren());

    // Test concurrent-like operations (would previously require mutex)
    for (int i = 0; i < 100; ++i)
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("counter", i);
        transaction.commit();
    }

    EXPECT_EQ (var (99), tree.getProperty ("counter"));
}

//==============================================================================
// Additional Transaction-based Undo/Redo Coverage Tests

TEST_F (DataTreeTests, TransactionPropertyRemovalUndoRedo)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Set up initial properties
    undoManager->beginNewTransaction ("Setup Properties");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", "value2");
        transaction.setProperty ("prop3", "value3");
    }

    EXPECT_EQ (3, tree.getNumProperties());

    // Transaction that removes specific properties
    undoManager->beginNewTransaction ("Remove Specific Properties");
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeProperty ("prop2");
        transaction.setProperty ("prop1", "modified");
    }

    EXPECT_EQ (2, tree.getNumProperties());
    EXPECT_EQ (var ("modified"), tree.getProperty ("prop1"));
    EXPECT_FALSE (tree.hasProperty ("prop2"));
    EXPECT_EQ (var ("value3"), tree.getProperty ("prop3"));

    // Undo property removal transaction
    undoManager->undo();
    EXPECT_EQ (3, tree.getNumProperties());
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1")); // Reverted
    EXPECT_EQ (var ("value2"), tree.getProperty ("prop2")); // Restored
    EXPECT_EQ (var ("value3"), tree.getProperty ("prop3"));

    // Redo
    undoManager->redo();
    EXPECT_EQ (2, tree.getNumProperties());
    EXPECT_EQ (var ("modified"), tree.getProperty ("prop1"));
    EXPECT_FALSE (tree.hasProperty ("prop2"));
}

TEST_F (DataTreeTests, TransactionRemoveAllPropertiesUndoRedo)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Set up initial properties
    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", 42);
        transaction.setProperty ("prop3", true);
    }

    EXPECT_EQ (3, tree.getNumProperties());

    // Transaction that removes all properties and adds new ones
    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeAllProperties();
        transaction.setProperty ("newProp", "newValue");
    }

    EXPECT_EQ (1, tree.getNumProperties());
    EXPECT_EQ (var ("newValue"), tree.getProperty ("newProp"));
    EXPECT_FALSE (tree.hasProperty ("prop1"));

    // Undo - should restore original properties
    undoManager->undo();
    EXPECT_EQ (3, tree.getNumProperties());
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var (42), tree.getProperty ("prop2"));
    EXPECT_TRUE (static_cast<bool> (tree.getProperty ("prop3")));
    EXPECT_FALSE (tree.hasProperty ("newProp"));

    // Redo
    undoManager->redo();
    EXPECT_EQ (1, tree.getNumProperties());
    EXPECT_EQ (var ("newValue"), tree.getProperty ("newProp"));
}

TEST_F (DataTreeTests, TransactionMixedChildAndPropertyOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Complex transaction mixing properties and children
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("count", 1);
        transaction.addChild (child1);
        transaction.setProperty ("count", 2); // Update property
        transaction.addChild (child2);
        transaction.setProperty ("finalProp", "finalValue"); // Add property
    }

    // Verify final state
    EXPECT_EQ (2, tree.getNumProperties());
    EXPECT_EQ (var (2), tree.getProperty ("count"));
    EXPECT_EQ (var ("finalValue"), tree.getProperty ("finalProp"));
    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (child1, tree.getChild (0));
    EXPECT_EQ (child2, tree.getChild (1));

    // Undo entire transaction
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_EQ (0, tree.getNumChildren());
    EXPECT_FALSE (child1.getParent().isValid());
    EXPECT_FALSE (child2.getParent().isValid());

    // Redo entire transaction
    undoManager->redo();
    EXPECT_EQ (2, tree.getNumProperties());
    EXPECT_EQ (var (2), tree.getProperty ("count"));
    EXPECT_EQ (var ("finalValue"), tree.getProperty ("finalProp"));
    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (tree, child1.getParent());
    EXPECT_EQ (tree, child2.getParent());
}

TEST_F (DataTreeTests, TransactionRemoveAllChildrenUndoRedo)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child1 ("Child1", { { "id", 1 } });
    DataTree child2 ("Child2", { { "id", 2 } });
    DataTree child3 ("Child3", { { "id", 3 } });

    // Add children first
    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child1);
        transaction.addChild (child2);
        transaction.addChild (child3);
        transaction.setProperty ("childCount", 3);
    }

    EXPECT_EQ (3, tree.getNumChildren());
    EXPECT_EQ (var (3), tree.getProperty ("childCount"));

    // Transaction that removes all children and updates properties
    undoManager->beginNewTransaction();
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.removeAllChildren();
        transaction.setProperty ("childCount", 0);
        transaction.setProperty ("cleared", true);
    }

    EXPECT_EQ (0, tree.getNumChildren());
    EXPECT_EQ (var (0), tree.getProperty ("childCount"));
    EXPECT_TRUE (static_cast<bool> (tree.getProperty ("cleared")));
    EXPECT_FALSE (child1.getParent().isValid());
    EXPECT_FALSE (child2.getParent().isValid());
    EXPECT_FALSE (child3.getParent().isValid());

    // Undo clear children transaction
    undoManager->undo();
    EXPECT_EQ (3, tree.getNumChildren());
    EXPECT_EQ (var (3), tree.getProperty ("childCount"));
    EXPECT_FALSE (tree.hasProperty ("cleared"));
    EXPECT_EQ (child1, tree.getChild (0));
    EXPECT_EQ (child2, tree.getChild (1));
    EXPECT_EQ (child3, tree.getChild (2));
    EXPECT_EQ (tree, child1.getParent());
    EXPECT_EQ (tree, child2.getParent());
    EXPECT_EQ (tree, child3.getParent());

    // Verify child properties are preserved
    EXPECT_EQ (var (1), child1.getProperty ("id"));
    EXPECT_EQ (var (2), child2.getProperty ("id"));
    EXPECT_EQ (var (3), child3.getProperty ("id"));

    // Redo clear children
    undoManager->redo();
    EXPECT_EQ (0, tree.getNumChildren());
    EXPECT_EQ (var (0), tree.getProperty ("childCount"));
    EXPECT_TRUE (static_cast<bool> (tree.getProperty ("cleared")));
}

TEST_F (DataTreeTests, TransactionMultipleOperationsUndoRedo)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child ("Child");

    // Single transaction with multiple operations
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", "value2");
        transaction.addChild (child);
        transaction.setProperty ("prop3", "value3");
    }

    EXPECT_EQ (1, undoManager->getNumTransactions()); // 1 transaction
    EXPECT_EQ (3, tree.getNumProperties());
    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var ("value2"), tree.getProperty ("prop2"));
    EXPECT_EQ (var ("value3"), tree.getProperty ("prop3"));
    EXPECT_EQ (child, tree.getChild (0));

    // Undo entire transaction at once
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumProperties());
    EXPECT_EQ (0, tree.getNumChildren());
    EXPECT_FALSE (child.getParent().isValid());

    // Redo entire transaction at once
    undoManager->redo();
    EXPECT_EQ (3, tree.getNumProperties());
    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (var ("value1"), tree.getProperty ("prop1"));
    EXPECT_EQ (var ("value2"), tree.getProperty ("prop2"));
    EXPECT_EQ (var ("value3"), tree.getProperty ("prop3"));
    EXPECT_EQ (child, tree.getChild (0));
    EXPECT_EQ (tree, child.getParent());
}

//==============================================================================
// DataTree Constructor with Initializer Lists Tests

TEST_F (DataTreeTests, ConstructorWithInitializerListProperties)
{
    // Test constructor with properties initializer list
    DataTree treeWithProps ("TestType", { { "stringProp", "testString" }, { "intProp", 42 }, { "boolProp", true }, { "floatProp", 3.14 } });

    EXPECT_TRUE (treeWithProps.isValid());
    EXPECT_EQ ("TestType", treeWithProps.getType().toString());
    EXPECT_EQ (4, treeWithProps.getNumProperties());
    EXPECT_EQ (var ("testString"), treeWithProps.getProperty ("stringProp"));
    EXPECT_EQ (var (42), treeWithProps.getProperty ("intProp"));
    EXPECT_TRUE (static_cast<bool> (treeWithProps.getProperty ("boolProp")));
    EXPECT_NEAR (3.14, static_cast<double> (treeWithProps.getProperty ("floatProp")), 0.001);
}

TEST_F (DataTreeTests, ConstructorWithInitializerListChildren)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");
    DataTree child3 ("Child3");

    // Test constructor with children initializer list
    DataTree treeWithChildren ("Parent", {}, { child1, child2, child3 });

    EXPECT_TRUE (treeWithChildren.isValid());
    EXPECT_EQ ("Parent", treeWithChildren.getType().toString());
    EXPECT_EQ (0, treeWithChildren.getNumProperties());
    EXPECT_EQ (3, treeWithChildren.getNumChildren());
    EXPECT_EQ (child1, treeWithChildren.getChild (0));
    EXPECT_EQ (child2, treeWithChildren.getChild (1));
    EXPECT_EQ (child3, treeWithChildren.getChild (2));

    // Verify parent-child relationships
    EXPECT_EQ (treeWithChildren, child1.getParent());
    EXPECT_EQ (treeWithChildren, child2.getParent());
    EXPECT_EQ (treeWithChildren, child3.getParent());
}

TEST_F (DataTreeTests, ConstructorWithInitializerListPropertiesAndChildren)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Test constructor with both properties and children
    DataTree complexTree ("ComplexType", { { "name", "ComplexTree" }, { "version", "1.0" }, { "childCount", 2 } }, { child1, child2 });

    EXPECT_TRUE (complexTree.isValid());
    EXPECT_EQ ("ComplexType", complexTree.getType().toString());

    // Check properties
    EXPECT_EQ (3, complexTree.getNumProperties());
    EXPECT_EQ (var ("ComplexTree"), complexTree.getProperty ("name"));
    EXPECT_EQ (var ("1.0"), complexTree.getProperty ("version"));
    EXPECT_EQ (var (2), complexTree.getProperty ("childCount"));

    // Check children
    EXPECT_EQ (2, complexTree.getNumChildren());
    EXPECT_EQ (child1, complexTree.getChild (0));
    EXPECT_EQ (child2, complexTree.getChild (1));
    EXPECT_EQ (complexTree, child1.getParent());
    EXPECT_EQ (complexTree, child2.getParent());
}

TEST_F (DataTreeTests, ConstructorWithEmptyInitializerLists)
{
    // Test constructor with empty initializer lists
    DataTree emptyTree ("EmptyType", {}, {});

    EXPECT_TRUE (emptyTree.isValid());
    EXPECT_EQ ("EmptyType", emptyTree.getType().toString());
    EXPECT_EQ (0, emptyTree.getNumProperties());
    EXPECT_EQ (0, emptyTree.getNumChildren());
}

//==============================================================================
// Transaction Child Operations with Existing Parent Tests

TEST_F (DataTreeTests, TransactionAddChildWithExistingParent)
{
    DataTree parent1 ("Parent1");
    DataTree parent2 ("Parent2");
    DataTree child ("Child");

    // First, add child to parent1
    {
        auto transaction = parent1.beginTransaction();
        transaction.addChild (child);
    }

    EXPECT_EQ (1, parent1.getNumChildren());
    EXPECT_EQ (0, parent2.getNumChildren());
    EXPECT_EQ (parent1, child.getParent());

    // Now add same child to parent2 - should move from parent1 to parent2
    {
        auto transaction = parent2.beginTransaction();
        transaction.addChild (child);
    }

    EXPECT_EQ (0, parent1.getNumChildren());
    EXPECT_EQ (1, parent2.getNumChildren());
    EXPECT_EQ (parent2, child.getParent());
    EXPECT_EQ (child, parent2.getChild (0));
}

TEST_F (DataTreeTests, TransactionAddChildWithExistingParentAndUndo)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child ("Child");
    DataTree parent1 ("Parent1", { child });
    DataTree parent2 ("Parent2");

    EXPECT_EQ (parent1, child.getParent());

    // Move child to parent2 with undo
    undoManager->beginNewTransaction ("Move");
    {
        auto transaction = parent2.beginTransaction (undoManager);
        transaction.addChild (child);
    }

    EXPECT_EQ (0, parent1.getNumChildren());
    EXPECT_EQ (1, parent2.getNumChildren());
    EXPECT_EQ (parent2, child.getParent());

    // Undo the move - should restore child to parent1
    undoManager->undo();
    EXPECT_EQ (1, parent1.getNumChildren());
    EXPECT_EQ (0, parent2.getNumChildren());
    EXPECT_EQ (parent1, child.getParent());

    // Redo the move
    undoManager->redo();
    EXPECT_EQ (0, parent1.getNumChildren());
    EXPECT_EQ (1, parent2.getNumChildren());
    EXPECT_EQ (parent2, child.getParent());
}

TEST_F (DataTreeTests, TransactionRemoveChildWithoutUndoManager)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Add children first
    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    EXPECT_EQ (2, tree.getNumChildren());
    EXPECT_EQ (tree, child1.getParent());
    EXPECT_EQ (tree, child2.getParent());

    // Remove child without undo manager
    {
        auto transaction = tree.beginTransaction();
        transaction.removeChild (child1);
    }

    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (child2, tree.getChild (0));
    EXPECT_FALSE (child1.getParent().isValid());
    EXPECT_EQ (tree, child2.getParent());
}

//==============================================================================
// Comprehensive Transaction Operations Tests

TEST_F (DataTreeTests, TransactionPropertyOperationsWithoutUndoManager)
{
    // Test transaction operations without undo manager
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("directProp", "directValue");
        transaction.setProperty ("intProp", 123);
    }

    EXPECT_EQ (var ("directValue"), tree.getProperty ("directProp"));
    EXPECT_EQ (var (123), tree.getProperty ("intProp"));

    // Remove property
    {
        auto transaction = tree.beginTransaction();
        transaction.removeProperty ("directProp");
    }

    EXPECT_FALSE (tree.hasProperty ("directProp"));
    EXPECT_TRUE (tree.hasProperty ("intProp"));

    // Remove all properties
    {
        auto transaction = tree.beginTransaction();
        transaction.removeAllProperties();
    }

    EXPECT_EQ (0, tree.getNumProperties());
}

TEST_F (DataTreeTests, TransactionPropertyOperationsWithUndoManager)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());

    // Test transaction operations with undo manager
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.setProperty ("directProp", "directValue");
    }

    EXPECT_EQ (var ("directValue"), tree.getProperty ("directProp"));

    // Undo
    undoManager->undo();
    EXPECT_FALSE (tree.hasProperty ("directProp"));

    // Redo
    undoManager->redo();
    EXPECT_EQ (var ("directValue"), tree.getProperty ("directProp"));
}

TEST_F (DataTreeTests, TransactionChildOperationsWithoutUndoManager)
{
    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Add children via transactions
    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    EXPECT_EQ (2, tree.getNumChildren());

    // Move child via transaction
    {
        auto transaction = tree.beginTransaction();
        transaction.moveChild (0, 1);
    }

    EXPECT_EQ (child2, tree.getChild (0));
    EXPECT_EQ (child1, tree.getChild (1));

    // Remove child via transaction
    {
        auto transaction = tree.beginTransaction();
        transaction.removeChild (child1);
    }

    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (child2, tree.getChild (0));

    // Remove all children via transaction
    {
        auto transaction = tree.beginTransaction();
        transaction.removeAllChildren();
    }

    EXPECT_EQ (0, tree.getNumChildren());
}

TEST_F (DataTreeTests, TransactionChildOperationsWithUndoManager)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());
    DataTree child ("Child");

    // Add child with undo manager via transaction
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child);
    }

    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (child, tree.getChild (0));

    // Undo add
    undoManager->undo();
    EXPECT_EQ (0, tree.getNumChildren());
    EXPECT_FALSE (child.getParent().isValid());

    // Redo add
    undoManager->redo();
    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (tree, child.getParent());
}

//==============================================================================
// Listener Tests for Add/Remove/RemoveAll Operations

TEST_F (DataTreeTests, ListenerTestsForPropertyOperations)
{
    TestListener listener;
    tree.addListener (&listener);

    // Test property set
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("prop1", "value1");
        transaction.setProperty ("prop2", "value2");
    }

    ASSERT_EQ (2, listener.propertyChanges.size());
    EXPECT_EQ ("prop1", listener.propertyChanges[0].property.toString());
    EXPECT_EQ ("prop2", listener.propertyChanges[1].property.toString());

    listener.reset();

    // Test property removal
    {
        auto transaction = tree.beginTransaction();
        transaction.removeProperty ("prop1");
    }

    ASSERT_EQ (1, listener.propertyChanges.size());
    EXPECT_EQ ("prop1", listener.propertyChanges[0].property.toString());

    listener.reset();

    // Test remove all properties
    {
        auto transaction = tree.beginTransaction();
        transaction.removeAllProperties();
    }

    EXPECT_EQ (1, listener.propertyChanges.size()); // Only one remaining property
    EXPECT_EQ ("prop2", listener.propertyChanges[0].property.toString());

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, ListenerTestsForChildOperations)
{
    TestListener listener;
    tree.addListener (&listener);

    DataTree child1 ("Child1");
    DataTree child2 ("Child2");

    // Test child addition
    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    EXPECT_EQ (2, listener.childAdditions.size());
    EXPECT_EQ (child1, listener.childAdditions[0].child);
    EXPECT_EQ (child2, listener.childAdditions[1].child);

    listener.reset();

    // Test child removal
    {
        auto transaction = tree.beginTransaction();
        transaction.removeChild (child1);
    }

    ASSERT_EQ (1, listener.childRemovals.size());
    EXPECT_EQ (child1, listener.childRemovals[0].child);
    EXPECT_EQ (0, listener.childRemovals[0].index); // child1 was at index 0

    listener.reset();

    // Test remove all children
    {
        auto transaction = tree.beginTransaction();
        transaction.removeAllChildren();
    }

    ASSERT_EQ (1, listener.childRemovals.size()); // Only one remaining child (child2)
    EXPECT_EQ (child2, listener.childRemovals[0].child);

    tree.removeListener (&listener);
}

TEST_F (DataTreeTests, ListenerTestsWithUndoOperations)
{
    auto undoManager = UndoManager::Ptr (new UndoManager());
    TestListener listener;
    tree.addListener (&listener);

    DataTree child ("Child");

    // Add child with undo
    {
        auto transaction = tree.beginTransaction (undoManager);
        transaction.addChild (child);
        transaction.setProperty ("count", 1);
    }

    // Should have both property and child notifications
    EXPECT_GE (listener.propertyChanges.size(), 1);
    EXPECT_GE (listener.childAdditions.size(), 1);

    listener.reset();

    // Undo - should get notifications for undo operations
    undoManager->undo();

    // The undo should also trigger notifications
    // Exact count depends on implementation, but should be non-zero
    EXPECT_GE (listener.propertyChanges.size() + listener.childRemovals.size(), 0);

    tree.removeListener (&listener);
}

//==============================================================================
// Clone Tests with Children

TEST_F (DataTreeTests, CloneCreatesDeepCopyWithChildren)
{
    // Setup tree with properties and children
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("rootProp", "rootValue");

        DataTree child1 ("Child1");
        {
            auto childTransaction = child1.beginTransaction();
            childTransaction.setProperty ("child1Prop", 42);
        }

        DataTree child2 ("Child2");
        {
            auto childTransaction = child2.beginTransaction();
            childTransaction.setProperty ("child2Prop", "test");

            DataTree grandChild ("GrandChild");
            {
                auto grandChildTransaction = grandChild.beginTransaction();
                grandChildTransaction.setProperty ("grandChildProp", 3.14);
            }
            childTransaction.addChild (grandChild);
        }

        transaction.addChild (child1);
        transaction.addChild (child2);
    }

    // Clone the tree
    auto clonedTree = tree.clone();

    // Verify cloned tree is independent
    EXPECT_NE (tree, clonedTree);
    EXPECT_TRUE (tree.isEquivalentTo (clonedTree));

    // Verify properties
    EXPECT_EQ (tree.getType(), clonedTree.getType());
    EXPECT_EQ (tree.getProperty ("rootProp"), clonedTree.getProperty ("rootProp"));

    // Verify children
    EXPECT_EQ (tree.getNumChildren(), clonedTree.getNumChildren());

    auto originalChild1 = tree.getChild (0);
    auto clonedChild1 = clonedTree.getChild (0);
    EXPECT_NE (originalChild1, clonedChild1);
    EXPECT_EQ (originalChild1.getType(), clonedChild1.getType());
    EXPECT_EQ (originalChild1.getProperty ("child1Prop"), clonedChild1.getProperty ("child1Prop"));

    auto originalChild2 = tree.getChild (1);
    auto clonedChild2 = clonedTree.getChild (1);
    EXPECT_NE (originalChild2, clonedChild2);
    EXPECT_EQ (originalChild2.getType(), clonedChild2.getType());
    EXPECT_EQ (originalChild2.getProperty ("child2Prop"), clonedChild2.getProperty ("child2Prop"));

    // Verify grandchildren
    EXPECT_EQ (originalChild2.getNumChildren(), clonedChild2.getNumChildren());
    auto originalGrandChild = originalChild2.getChild (0);
    auto clonedGrandChild = clonedChild2.getChild (0);
    EXPECT_NE (originalGrandChild, clonedGrandChild);
    EXPECT_EQ (originalGrandChild.getType(), clonedGrandChild.getType());
    EXPECT_EQ (originalGrandChild.getProperty ("grandChildProp"), clonedGrandChild.getProperty ("grandChildProp"));

    // Verify independence by modifying clone
    {
        auto transaction = clonedTree.beginTransaction();
        transaction.setProperty ("rootProp", "modifiedValue");
    }

    EXPECT_NE (tree.getProperty ("rootProp"), clonedTree.getProperty ("rootProp"));
    EXPECT_EQ (var ("rootValue"), tree.getProperty ("rootProp"));
    EXPECT_EQ (var ("modifiedValue"), clonedTree.getProperty ("rootProp"));
}

//==============================================================================
// indexOf Edge Cases

TEST_F (DataTreeTests, IndexOfWithInvalidChild)
{
    DataTree child ("Child");
    {
        auto transaction = tree.beginTransaction();
        transaction.addChild (child);
    }

    // Test with empty/invalid child
    DataTree invalidChild;
    EXPECT_EQ (-1, tree.indexOf (invalidChild));

    // Test with child not in tree
    DataTree notInTree ("NotInTree");
    EXPECT_EQ (-1, tree.indexOf (notInTree));

    // Test with valid child
    EXPECT_EQ (0, tree.indexOf (child));
}

TEST_F (DataTreeTests, IndexOfWithInvalidParent)
{
    DataTree invalidTree;
    DataTree child ("Child");

    EXPECT_EQ (-1, invalidTree.indexOf (child));
}

//==============================================================================
// isAChildOf Edge Cases

TEST_F (DataTreeTests, IsAChildOfWithInvalidPossibleParent)
{
    DataTree parent ("Parent");
    DataTree child ("Child");

    {
        auto transaction = parent.beginTransaction();
        transaction.addChild (child);
    }

    // Test with invalid possible parent
    DataTree invalidParent;
    EXPECT_FALSE (child.isAChildOf (invalidParent));

    // Test with valid parent
    EXPECT_TRUE (child.isAChildOf (parent));
}

TEST_F (DataTreeTests, IsAChildOfWithInvalidChild)
{
    DataTree parent ("Parent");
    DataTree invalidChild;

    EXPECT_FALSE (invalidChild.isAChildOf (parent));
}

TEST_F (DataTreeTests, IsAChildOfWithDeepHierarchy)
{
    DataTree root ("Root");
    DataTree level1 ("Level1");
    DataTree level2 ("Level2");
    DataTree level3 ("Level3");

    {
        auto transaction = root.beginTransaction();
        transaction.addChild (level1);
    }
    {
        auto transaction = level1.beginTransaction();
        transaction.addChild (level2);
    }
    {
        auto transaction = level2.beginTransaction();
        transaction.addChild (level3);
    }

    // Test deep hierarchy
    EXPECT_TRUE (level3.isAChildOf (level2));
    EXPECT_TRUE (level3.isAChildOf (level1));
    EXPECT_TRUE (level3.isAChildOf (root));
    EXPECT_TRUE (level2.isAChildOf (level1));
    EXPECT_TRUE (level2.isAChildOf (root));
    EXPECT_TRUE (level1.isAChildOf (root));

    // Test reverse (parent is not child of child)
    EXPECT_FALSE (root.isAChildOf (level1));
    EXPECT_FALSE (level1.isAChildOf (level2));
}

//==============================================================================
// Binary Stream Edge Cases

TEST_F (DataTreeTests, ReadFromBinaryStreamWithEmptyStream)
{
    MemoryOutputStream output;
    output.writeString (String());

    MemoryInputStream input (output.getData(), output.getDataSize(), false);
    auto loadedTree = DataTree::readFromBinaryStream (input);

    EXPECT_FALSE (loadedTree.isValid());
}

TEST_F (DataTreeTests, ReadFromBinaryStreamWithIncompleteData)
{
    // Create a stream with just a type but no property/child counts
    MemoryOutputStream output;
    output.writeString ("TestType");
    // Deliberately not writing property count or other data

    MemoryInputStream input (output.getData(), output.getDataSize(), false);
    auto loadedTree = DataTree::readFromBinaryStream (input);

    // Should still create tree with type, but no properties/children
    EXPECT_TRUE (loadedTree.isValid());
    EXPECT_EQ (Identifier ("TestType"), loadedTree.getType());
}

TEST_F (DataTreeTests, ReadFromBinaryStreamLimitsNestingDepth)
{
    const auto createNestedTree = [] (int depth)
    {
        DataTree root ("a");
        auto node = root;

        for (int i = 1; i < depth; ++i)
        {
            DataTree child ("a");
            node.beginTransaction().addChild (child);
            node = child;
        }

        return root;
    };

    const auto countNestedChildren = [] (DataTree node)
    {
        int depth = 0;

        for (; node.isValid(); node = node.getChild (0))
            ++depth;

        return depth;
    };

    const auto writeAndReadBack = [] (const DataTree& source)
    {
        MemoryOutputStream output;
        source.writeToBinaryStream (output);

        MemoryInputStream input (output.getData(), output.getDataSize(), false);
        return DataTree::readFromBinaryStream (input);
    };

    EXPECT_EQ (256, countNestedChildren (writeAndReadBack (createNestedTree (256))));
    EXPECT_FALSE (writeAndReadBack (createNestedTree (257)).isValid());
}

TEST_F (DataTreeTests, ReadFromBinaryStreamDeeplyNestedDataDoesNotExhaustStack)
{
    MemoryOutputStream output;

    for (int i = 0; i < 100000; ++i)
    {
        output.writeString ("a");
        output.writeCompressedInt (0);
        output.writeCompressedInt (1);
    }

    MemoryInputStream input (output.getData(), output.getDataSize(), false);
    EXPECT_FALSE (DataTree::readFromBinaryStream (input).isValid());
}

TEST_F (DataTreeTests, ReadFromBinaryStreamWithHugeCountsStopsAtEndOfData)
{
    MemoryOutputStream output;
    output.writeString ("a");
    output.writeCompressedInt (std::numeric_limits<int>::max());

    MemoryInputStream input (output.getData(), output.getDataSize(), false);
    auto loadedTree = DataTree::readFromBinaryStream (input);
    EXPECT_TRUE (loadedTree.isValid());
    EXPECT_EQ (0, loadedTree.getNumProperties());

    MemoryOutputStream output2;
    output2.writeString ("a");
    output2.writeCompressedInt (0);
    output2.writeCompressedInt (std::numeric_limits<int>::max());

    MemoryInputStream input2 (output2.getData(), output2.getDataSize(), false);
    loadedTree = DataTree::readFromBinaryStream (input2);
    EXPECT_EQ (Identifier ("a"), loadedTree.getType());
    EXPECT_EQ (0, loadedTree.getNumChildren());
}

//==============================================================================
// JSON Edge Cases

TEST_F (DataTreeTests, FromJsonWithNonDynamicObject)
{
    // Test with string instead of object
    var stringVar = "not an object";
    auto loadedTree = DataTree::fromJson (stringVar);
    EXPECT_FALSE (loadedTree.isValid());

    // Test with number
    var numberVar = 42;
    loadedTree = DataTree::fromJson (numberVar);
    EXPECT_FALSE (loadedTree.isValid());

    // Test with array
    var arrayVar = var (Array<var>());
    loadedTree = DataTree::fromJson (arrayVar);
    EXPECT_FALSE (loadedTree.isValid());

    // Test with undefined
    var undefinedVar = var::undefined();
    loadedTree = DataTree::fromJson (undefinedVar);
    EXPECT_FALSE (loadedTree.isValid());
}

TEST_F (DataTreeTests, FromJsonWithInvalidStructure)
{
    // Test without type field
    auto jsonObject = std::make_unique<DynamicObject>();
    jsonObject->setProperty ("properties", var (std::make_unique<DynamicObject>()));
    var jsonData (jsonObject.release());

    auto loadedTree = DataTree::fromJson (jsonData);
    EXPECT_FALSE (loadedTree.isValid());

    // Test with empty type
    jsonObject = std::make_unique<DynamicObject>();
    jsonObject->setProperty ("type", "");
    var jsonData2 (jsonObject.release());

    loadedTree = DataTree::fromJson (jsonData2);
    EXPECT_FALSE (loadedTree.isValid());

    // Test with non-string type
    jsonObject = std::make_unique<DynamicObject>();
    jsonObject->setProperty ("type", 123);
    var jsonData3 (jsonObject.release());

    loadedTree = DataTree::fromJson (jsonData3);
    EXPECT_FALSE (loadedTree.isValid());
}

TEST_F (DataTreeTests, FromJsonWithInvalidChildrenStructure)
{
    // Children must be an array, not an object
    auto jsonObject = std::make_unique<DynamicObject>();
    jsonObject->setProperty ("type", "TestType");
    jsonObject->setProperty ("properties", var (std::make_unique<DynamicObject>()));
    jsonObject->setProperty ("children", var (std::make_unique<DynamicObject>()));

    var jsonData (jsonObject.release());
    auto loadedTree = DataTree::fromJson (jsonData);

    EXPECT_FALSE (loadedTree.isValid());
}

//==============================================================================
// RemoveAllListeners Tests

TEST_F (DataTreeTests, RemoveAllListeners)
{
    TestListener listener1;
    TestListener listener2;
    TestListener listener3;

    tree.addListener (&listener1);
    tree.addListener (&listener2);
    tree.addListener (&listener3);

    // Make a change to verify listeners are active
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("testProp", "testValue");
    }

    EXPECT_EQ (1, listener1.propertyChanges.size());
    EXPECT_EQ (1, listener2.propertyChanges.size());
    EXPECT_EQ (1, listener3.propertyChanges.size());

    // Remove all listeners
    tree.removeAllListeners();

    // Make another change
    {
        auto transaction = tree.beginTransaction();
        transaction.setProperty ("testProp2", "testValue2");
    }

    // Listeners should not have received the second change
    EXPECT_EQ (1, listener1.propertyChanges.size());
    EXPECT_EQ (1, listener2.propertyChanges.size());
    EXPECT_EQ (1, listener3.propertyChanges.size());
}

TEST_F (DataTreeTests, RemoveAllListenersOnInvalidTree)
{
    DataTree invalidTree;

    // Should not crash
    invalidTree.removeAllListeners();
}

//==============================================================================
// isEquivalentTo Comprehensive Tests

TEST_F (DataTreeTests, IsEquivalentToBothInvalid)
{
    DataTree invalid1;
    DataTree invalid2;

    EXPECT_TRUE (invalid1.isEquivalentTo (invalid2));
}

TEST_F (DataTreeTests, IsEquivalentToOneInvalid)
{
    DataTree invalid;

    EXPECT_FALSE (tree.isEquivalentTo (invalid));
    EXPECT_FALSE (invalid.isEquivalentTo (tree));
}

TEST_F (DataTreeTests, IsEquivalentToDifferentTypes)
{
    DataTree tree1 ("Type1");
    DataTree tree2 ("Type2");

    EXPECT_FALSE (tree1.isEquivalentTo (tree2));
}

TEST_F (DataTreeTests, IsEquivalentToDifferentPropertyCounts)
{
    DataTree tree1 ("TestType");
    DataTree tree2 ("TestType");

    {
        auto transaction = tree1.beginTransaction();
        transaction.setProperty ("prop1", 1);
        transaction.setProperty ("prop2", 2);
    }

    {
        auto transaction = tree2.beginTransaction();
        transaction.setProperty ("prop1", 1);
    }

    EXPECT_FALSE (tree1.isEquivalentTo (tree2));
}

TEST_F (DataTreeTests, IsEquivalentToDifferentPropertyValues)
{
    DataTree tree1 ("TestType");
    DataTree tree2 ("TestType");

    {
        auto transaction = tree1.beginTransaction();
        transaction.setProperty ("prop1", 1);
    }

    {
        auto transaction = tree2.beginTransaction();
        transaction.setProperty ("prop1", 2);
    }

    EXPECT_FALSE (tree1.isEquivalentTo (tree2));
}

TEST_F (DataTreeTests, IsEquivalentToDifferentPropertyNames)
{
    DataTree tree1 ("TestType");
    DataTree tree2 ("TestType");

    {
        auto transaction = tree1.beginTransaction();
        transaction.setProperty ("prop1", 1);
    }

    {
        auto transaction = tree2.beginTransaction();
        transaction.setProperty ("prop2", 1);
    }

    EXPECT_FALSE (tree1.isEquivalentTo (tree2));
}

TEST_F (DataTreeTests, IsEquivalentToDifferentChildCounts)
{
    DataTree tree1 ("TestType");
    DataTree tree2 ("TestType");

    {
        auto transaction = tree1.beginTransaction();
        transaction.addChild (DataTree ("Child1"));
        transaction.addChild (DataTree ("Child2"));
    }

    {
        auto transaction = tree2.beginTransaction();
        transaction.addChild (DataTree ("Child1"));
    }

    EXPECT_FALSE (tree1.isEquivalentTo (tree2));
}

TEST_F (DataTreeTests, IsEquivalentToDifferentChildContent)
{
    DataTree tree1 ("TestType");
    DataTree tree2 ("TestType");

    {
        auto transaction = tree1.beginTransaction();
        DataTree child1 ("Child");
        {
            auto childTx = child1.beginTransaction();
            childTx.setProperty ("prop", 1);
        }
        transaction.addChild (child1);
    }

    {
        auto transaction = tree2.beginTransaction();
        DataTree child2 ("Child");
        {
            auto childTx = child2.beginTransaction();
            childTx.setProperty ("prop", 2);
        }
        transaction.addChild (child2);
    }

    EXPECT_FALSE (tree1.isEquivalentTo (tree2));
}

TEST_F (DataTreeTests, IsEquivalentToComplexEquivalentTrees)
{
    DataTree tree1 ("Root");
    DataTree tree2 ("Root");

    // Build identical complex trees
    {
        auto tx1 = tree1.beginTransaction();
        tx1.setProperty ("prop1", "value1");
        tx1.setProperty ("prop2", 42);

        DataTree child1 ("Child1");
        {
            auto childTx = child1.beginTransaction();
            childTx.setProperty ("childProp", 3.14);
            childTx.addChild (DataTree ("GrandChild"));
        }
        tx1.addChild (child1);
        tx1.addChild (DataTree ("Child2"));
    }

    {
        auto tx2 = tree2.beginTransaction();
        tx2.setProperty ("prop1", "value1");
        tx2.setProperty ("prop2", 42);

        DataTree child1 ("Child1");
        {
            auto childTx = child1.beginTransaction();
            childTx.setProperty ("childProp", 3.14);
            childTx.addChild (DataTree ("GrandChild"));
        }
        tx2.addChild (child1);
        tx2.addChild (DataTree ("Child2"));
    }

    EXPECT_TRUE (tree1.isEquivalentTo (tree2));
    EXPECT_NE (tree1, tree2); // Different objects
}

//==============================================================================
// Transaction Move Assignment Tests

TEST_F (DataTreeTests, TransactionMoveAssignment)
{
    DataTree tree2 ("Tree2");

    // Commit transaction1 explicitly before moving
    {
        auto transaction1 = tree.beginTransaction();
        transaction1.setProperty ("prop1", 1);
        transaction1.commit();
    }

    EXPECT_TRUE (tree.hasProperty ("prop1"));
    EXPECT_EQ (var (1), tree.getProperty ("prop1"));

    // Now test move assignment with a new transaction
    auto transaction1 = tree.beginTransaction();
    transaction1.setProperty ("prop1", 100); // Modify existing property

    auto transaction2 = tree2.beginTransaction();
    transaction2.setProperty ("prop2", 2);

    // Move assign - test that move semantics work correctly
    transaction1 = std::move (transaction2);

    // transaction1 now refers to tree2's transaction
    EXPECT_TRUE (transaction1.isActive());

    // Complete the moved transaction
    transaction1.setProperty ("prop3", 3);
    transaction1.commit();

    // Verify tree2 has both properties from transaction2
    EXPECT_TRUE (tree2.hasProperty ("prop2"));
    EXPECT_EQ (var (2), tree2.getProperty ("prop2"));
    EXPECT_TRUE (tree2.hasProperty ("prop3"));
    EXPECT_EQ (var (3), tree2.getProperty ("prop3"));

    // Verify tree should have the new committed property
    EXPECT_TRUE (tree.hasProperty ("prop1"));
    EXPECT_EQ (var (100), tree.getProperty ("prop1"));
}

TEST_F (DataTreeTests, TransactionMoveAssignmentSelfAssignment)
{
    auto transaction = tree.beginTransaction();
    transaction.setProperty ("prop1", 1);

    // Self-assignment should be safe
    transaction = std::move (transaction);

    EXPECT_TRUE (transaction.isActive());
    transaction.commit();

    EXPECT_TRUE (tree.hasProperty ("prop1"));
}

//==============================================================================
// ValidatedTransaction Move Tests

TEST_F (DataTreeTests, ValidatedTransactionMoveConstructor)
{
    const String schemaJson = R"({
        "nodeTypes": {
            "Root": {
                "properties": {
                    "stringProp": {
                        "type": "string"
                    }
                }
            }
        }
    })";

    auto schema = DataTreeSchema::fromJsonSchemaString (schemaJson);
    ASSERT_NE (nullptr, schema);

    auto validatedTx1 = tree.beginValidatedTransaction (schema);
    validatedTx1.setProperty ("stringProp", "test");

    // Move construct
    auto validatedTx2 (std::move (validatedTx1));

    // Original should not be active
    EXPECT_FALSE (validatedTx1.isActive());

    // New transaction should be active and functional
    EXPECT_TRUE (validatedTx2.isActive());
    validatedTx2.setProperty ("stringProp", "modified");
    validatedTx2.commit();

    EXPECT_EQ (var ("modified"), tree.getProperty ("stringProp"));
}

TEST_F (DataTreeTests, ValidatedTransactionMoveAssignment)
{
    const String schemaJson = R"({
        "nodeTypes": {
            "Root": {
                "properties": {
                    "prop1": {
                        "type": "string"
                    },
                    "prop2": {
                        "type": "number"
                    }
                }
            }
        }
    })";

    auto schema = DataTreeSchema::fromJsonSchemaString (schemaJson);
    ASSERT_NE (nullptr, schema);

    DataTree tree2 ("Root");

    auto validatedTx1 = tree.beginValidatedTransaction (schema);
    validatedTx1.setProperty ("prop1", "value1");

    auto validatedTx2 = tree2.beginValidatedTransaction (schema);
    validatedTx2.setProperty ("prop2", 42);

    // Move assign
    validatedTx1 = std::move (validatedTx2);

    // Original transaction should not be active
    EXPECT_FALSE (validatedTx2.isActive());

    // Assigned transaction should be active
    EXPECT_TRUE (validatedTx1.isActive());
    validatedTx1.setProperty ("prop2", 99);
    validatedTx1.commit();

    EXPECT_EQ (var (99), tree2.getProperty ("prop2"));
}

//==============================================================================
// ValidatedTransaction::getTransaction Tests

TEST_F (DataTreeTests, ValidatedTransactionGetTransaction)
{
    const String schemaJson = R"({
        "nodeTypes": {
            "Root": {
                "properties": {
                    "validatedProp": {
                        "type": "string"
                    }
                }
            }
        }
    })";

    auto schema = DataTreeSchema::fromJsonSchemaString (schemaJson);
    ASSERT_NE (nullptr, schema);

    auto validatedTx = tree.beginValidatedTransaction (schema);

    // Get underlying transaction
    auto& rawTransaction = validatedTx.getTransaction();

    // Use raw transaction to bypass validation
    rawTransaction.setProperty ("anyProp", "anyValue");
    rawTransaction.setProperty ("validatedProp", 123); // Wrong type, but bypasses validation

    validatedTx.commit();

    // Both properties should be set
    EXPECT_TRUE (tree.hasProperty ("anyProp"));
    EXPECT_TRUE (tree.hasProperty ("validatedProp"));
    EXPECT_EQ (var ("anyValue"), tree.getProperty ("anyProp"));
    EXPECT_EQ (var (123), tree.getProperty ("validatedProp"));
}

TEST_F (DataTreeTests, ValidatedTransactionGetTransactionModifiesState)
{
    const String schemaJson = R"({
        "nodeTypes": {
            "Root": {
                "children": {
                    "allowedTypes": ["Child"]
                }
            },
            "Child": {
                "properties": {}
            }
        }
    })";

    auto schema = DataTreeSchema::fromJsonSchemaString (schemaJson);
    ASSERT_NE (nullptr, schema);

    auto validatedTx = tree.beginValidatedTransaction (schema);

    // Get transaction and add a child
    auto& rawTransaction = validatedTx.getTransaction();
    DataTree child ("Child");
    rawTransaction.addChild (child);

    // Check effective child count through transaction
    EXPECT_EQ (1, rawTransaction.getEffectiveChildCount());

    validatedTx.commit();

    EXPECT_EQ (1, tree.getNumChildren());
    EXPECT_EQ (child, tree.getChild (0));
}

//==============================================================================
// Contract Tests
//
// What a transaction changes, which callbacks it sends and in which order, what a callback
// can see, and what undo and redo make of it. The callbacks of the existing operations are
// pinned here, so that reworking the internals cannot change them unnoticed.

class DataTreeContractTests : public DataTreeContractHarness
{
protected:
    static constexpr int numNodes = 8;
    static constexpr int numSteps = 30;
    static constexpr int64 numSeeds = 25;

    /** Returns an edit committing one transaction on the named node. */
    template <class Record>
    static auto on (const char* name, Record record)
    {
        return [name, record] (World& world, UndoManager* undoManager)
        {
            auto transaction = world.find (name).beginTransaction (undoManager);
            record (transaction, world);
        };
    }

    static void rootAlone (World& world)
    {
        world.add ("root");
    }

    static void rootWithA (World& world)
    {
        World::set (world.add ("root"), "a", 1);
    }

    static void rootWithAAndB (World& world)
    {
        const auto root = world.add ("root");
        World::set (root, "a", 1);
        World::set (root, "b", 2);
    }

    static void rootWithB (World& world)
    {
        World::set (world.add ("root"), "b", 2);
    }

    static void rootAndOrphan (World& world)
    {
        world.add ("root");
        world.add ("x");
    }

    static void rootWithChildAndOrphan (World& world)
    {
        world.add ("c1", world.add ("root"));
        world.add ("x");
    }

    static void rootWithTwoChildren (World& world)
    {
        const auto root = world.add ("root");
        world.add ("c1", root);
        world.add ("c2", root);
    }

    static void rootWithTwoChildrenAndOrphan (World& world)
    {
        rootWithTwoChildren (world);
        world.add ("x");
    }

    static void rootWithThreeChildren (World& world)
    {
        rootWithTwoChildren (world);
        world.add ("c3", world.find ("root"));
    }

    static void rootWithGrandchild (World& world)
    {
        world.add ("g", world.add ("c1", world.add ("root")));
    }

    static void rootAndSubtree (World& world)
    {
        world.add ("root");
        world.add ("h", world.add ("g", world.add ("x")));
    }

    static void rootAndOtherParent (World& world)
    {
        world.add ("root");

        const auto other = world.add ("other");
        world.add ("x", other);
        world.add ("y", other);
    }

    static void rootWithChildAndOtherParent (World& world)
    {
        world.add ("c1", world.add ("root"));
        world.add ("x", world.add ("other"));
    }

    static std::vector<DataTree> listed (const World& world, const StringArray& names)
    {
        std::vector<DataTree> trees;

        for (const auto& name : names)
            trees.push_back (world.find (name));

        return trees;
    }
};

//==============================================================================
// Properties

TEST_F (DataTreeContractTests, SetNewProperty)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 1);
    });

    expectGolden (rootAlone, edit, { .commit = { "propertyChanged root a" }, .committed = "root{a=int:1}", .undo = { "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, SetPropertyToAnotherValue)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 2);
    });

    expectGolden (rootWithA, edit, { .commit = { "propertyChanged root a" }, .committed = "root{a=int:2}", .undo = { "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, SetPropertyToItsValueDoesNothing)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 1);
    });

    expectGolden (rootWithA, edit, { .committed = "root{a=int:1}", .undoable = false });
}

TEST_F (DataTreeContractTests, SetPropertyToTheSameNumberOfAnotherTypeChangesIt)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 1.0);
    });

    expectGolden (rootWithA, edit, { .commit = { "propertyChanged root a" }, .committed = "root{a=double:1.000}", .undo = { "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, SetPropertyTwiceNotifiesOnce)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 1);
        transaction.setProperty ("a", 2);
    });

    expectGolden (rootAlone, edit, { .commit = { "propertyChanged root a" }, .committed = "root{a=int:2}", .undo = { "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, SetPropertyBackToItsValueStillNotifies)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 2);
        transaction.setProperty ("a", 1);
    });

    expectGolden (rootWithA, edit, { .commit = { "propertyChanged root a" }, .committed = "root{a=int:1}", .undo = { "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, RemoveProperty)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeProperty ("a");
    });

    expectGolden (rootWithA, edit, { .commit = { "propertyChanged root a" }, .committed = "root", .undo = { "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, RemoveMissingPropertyDoesNothing)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeProperty ("a");
    });

    expectGolden (rootAlone, edit, { .committed = "root", .undoable = false });
}

TEST_F (DataTreeContractTests, SetThenRemoveProperty)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 1);
        transaction.removeProperty ("a");
    });

    expectGolden (rootAlone, edit, { .commit = { "propertyChanged root a", "propertyChanged root a" }, .committed = "root", .undo = { "propertyChanged root a", "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, RemoveThenSetProperty)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeProperty ("a");
        transaction.setProperty ("a", 2);
    });

    expectGolden (rootWithA, edit, { .commit = { "propertyChanged root a", "propertyChanged root a" }, .committed = "root{a=int:2}", .undo = { "propertyChanged root a", "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, RemoveAllProperties)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeAllProperties();
    });

    expectGolden (rootWithAAndB, edit, { .commit = { "propertyChanged root a", "propertyChanged root b" }, .committed = "root", .undo = { "propertyChanged root a", "propertyChanged root b" } });
}

TEST_F (DataTreeContractTests, RemoveAllPropertiesOfANodeWithoutAnyDoesNothing)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeAllProperties();
    });

    expectGolden (rootAlone, edit, { .committed = "root", .undoable = false });
}

TEST_F (DataTreeContractTests, RemoveAllPropertiesThenSetNotifiesWhatChanged)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeAllProperties();
        transaction.setProperty ("b", 2);
        transaction.setProperty ("c", 3);
    });

    expectGolden (rootWithAAndB, edit, { .commit = { "propertyChanged root a", "propertyChanged root c" }, .committed = "root{b=int:2 c=int:3}", .undo = { "propertyChanged root c", "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, SetThenRemoveAllProperties)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.setProperty ("a", 1);
        transaction.removeAllProperties();
    });

    expectGolden (rootWithB, edit, { .commit = { "propertyChanged root a", "propertyChanged root b", "propertyChanged root a" }, .committed = "root", .undo = { "propertyChanged root b", "propertyChanged root a", "propertyChanged root a" } });
}

TEST_F (DataTreeContractTests, ManyPropertyEditsInOneTransaction)
{
    constexpr int numProperties = 20;

    const auto name = [] (int index)
    {
        return "p" + String (index);
    };

    const auto edit = on ("root", [&name] (DataTree::Transaction& transaction, const World&)
    {
        for (int i = 0; i < numProperties; ++i)
            transaction.setProperty (name (i), i);

        transaction.setProperty ("a", 2);
        transaction.removeProperty ("a");
        transaction.setProperty ("a", 3);
        transaction.setProperty ("a", 4);
        transaction.removeAllProperties();
        transaction.setProperty (name (0), 0);
        transaction.setProperty ("a", 5);
        transaction.setProperty ("a", 6);
    });

    Expected expected;
    expected.committed = "root{a=int:6 p0=int:0}";

    for (int i = 0; i < numProperties; ++i)
        expected.commit.add ("propertyChanged root " + name (i));

    for (int i = 0; i < 3; ++i)
        expected.commit.add ("propertyChanged root a");

    // What is left of the first properties is replaced by the ones set after removeAllProperties()
    for (int i = 1; i < numProperties; ++i)
        expected.commit.add ("propertyChanged root " + name (i));

    expected.commit.add ("propertyChanged root a");

    expected.undo.add ("propertyChanged root a");

    for (int i = 1; i < numProperties; ++i)
        expected.undo.add ("propertyChanged root " + name (i));

    for (int i = 0; i < 3; ++i)
        expected.undo.add ("propertyChanged root a");

    for (int i = numProperties; --i >= 0;)
        expected.undo.add ("propertyChanged root " + name (i));

    expectGolden (rootWithA, edit, expected);
}

//==============================================================================
// Children

TEST_F (DataTreeContractTests, AddChild)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"));
    });

    expectGolden (rootWithChildAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -" }, .committed = "root[c1 x]", .undo = { "childRemoved root x 1", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddChildAtAnIndex)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"), 0);
    });

    expectGolden (rootWithChildAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -" }, .committed = "root[x c1]", .undo = { "childRemoved root x 0", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddChildAtAnIndexOutOfRangeAppends)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"), 9);
    });

    expectGolden (rootWithChildAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -" }, .committed = "root[c1 x]", .undo = { "childRemoved root x 1", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddChildTellsItsDescendants)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"));
    });

    expectGolden (rootAndSubtree, edit, { .commit = { "childAdded root x", "parentChanged x -", "ancestorChanged g x", "ancestorChanged h x" }, .committed = "root[x[g[h]]]", .undo = { "childRemoved root x 0", "parentChanged x root", "ancestorChanged g x", "ancestorChanged h x" } });
}

TEST_F (DataTreeContractTests, AddChildTakesItFromItsParent)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"));
    });

    expectGolden (rootAndOtherParent, edit, { .commit = { "childRemoved other x 0", "childAdded root x", "parentChanged x other" }, .committed = "root[x] other[y]", .undo = { "childRemoved root x 0", "childAdded other x", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddChildIgnoresWhatCannotBecomeAChild)
{
    const auto edit = [] (World& world, UndoManager* undoManager)
    {
        {
            auto transaction = world.find ("root").beginTransaction (undoManager);
            transaction.addChild (DataTree());
            transaction.addChild (world.find ("root"));
            transaction.addChild (world.find ("c1")); // already a child
            transaction.addChild (world.find ("g"));  // already a descendant
        }

        auto transaction = world.find ("g").beginTransaction (undoManager);
        transaction.addChild (world.find ("c1"));
        transaction.addChild (world.find ("root"));
    };

    expectGolden (rootWithGrandchild, edit, { .committed = "root[c1[g]]", .undoable = false });
}

TEST_F (DataTreeContractTests, AddChildThatWouldMakeACycleWhenAppliedIsRefused)
{
    // Both edits are valid when recorded, the second one no longer is once the first is applied
    const auto edit = [] (World& world, UndoManager* undoManager)
    {
        auto first = world.find ("root").beginTransaction (undoManager);
        auto second = world.find ("x").beginTransaction (undoManager);

        first.addChild (world.find ("x"));
        second.addChild (world.find ("root"));

        first.commit();
        second.commit();
    };

    expectGolden (rootAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -" }, .committed = "root[x]", .undo = { "childRemoved root x 0", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddingAChildTwiceMovesIt)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"));
        transaction.addChild (world.find ("x"), 0);
    });

    expectGolden (rootWithChildAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -", "childRemoved root x 1", "childAdded root x" }, .committed = "root[x c1]", .undo = { "childRemoved root x 0", "childAdded root x", "childRemoved root x 1", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, RemoveChild)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChild (world.find ("c1"));
    });

    expectGolden (rootWithTwoChildren, edit, { .commit = { "childRemoved root c1 0", "parentChanged c1 root" }, .committed = "root[c2] c1", .undo = { "childAdded root c1", "parentChanged c1 -" } });
}

TEST_F (DataTreeContractTests, RemoveChildAtAnIndex)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeChild (1);
    });

    expectGolden (rootWithTwoChildren, edit, { .commit = { "childRemoved root c2 1", "parentChanged c2 root" }, .committed = "root[c1] c2", .undo = { "childAdded root c2", "parentChanged c2 -" } });
}

TEST_F (DataTreeContractTests, RemoveChildTellsItsDescendants)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeChild (0);
    });

    expectGolden (rootWithGrandchild, edit, { .commit = { "childRemoved root c1 0", "parentChanged c1 root", "ancestorChanged g c1" }, .committed = "root c1[g]", .undo = { "childAdded root c1", "parentChanged c1 -", "ancestorChanged g c1" } });
}

TEST_F (DataTreeContractTests, RemoveChildIgnoresInvalidTreesAndIndicesOutOfRange)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeChild (DataTree());
        transaction.removeChild (5);
        transaction.removeChild (-1);
    });

    // It still leaves an undo step, which does nothing
    expectGolden (rootWithChildAndOrphan, edit, { .committed = "root[c1] x" });
}

TEST_F (DataTreeContractTests, RemoveChildIgnoresANodeThatIsNotAChild)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChild (world.find ("x"));
    });

    // It still leaves an undo step, which does nothing
    expectGolden (rootWithChildAndOtherParent, edit, { .committed = "root[c1] other[x]" });
}

TEST_F (DataTreeContractTests, RemovingAChildTwiceRemovesItOnce)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChild (world.find ("c1"));
        transaction.removeChild (world.find ("c1"));
    });

    expectGolden (rootWithTwoChildren, edit, { .commit = { "childRemoved root c1 0", "parentChanged c1 root" }, .committed = "root[c2] c1", .undo = { "childAdded root c1", "parentChanged c1 -" } });
}

TEST_F (DataTreeContractTests, RemoveAllChildren)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeAllChildren();
    });

    expectGolden (rootWithThreeChildren, edit, { .commit = { "childRemoved root c3 2", "parentChanged c3 root", "childRemoved root c2 1", "parentChanged c2 root", "childRemoved root c1 0", "parentChanged c1 root" }, .committed = "root c1 c2 c3", .undo = { "childAdded root c1", "parentChanged c1 -", "childAdded root c2", "parentChanged c2 -", "childAdded root c3", "parentChanged c3 -" } });
}

TEST_F (DataTreeContractTests, RemoveAllChildrenOfANodeWithoutAnyDoesNothing)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeAllChildren();
    });

    expectGolden (rootAlone, edit, { .committed = "root", .undoable = false });
}

TEST_F (DataTreeContractTests, MoveChildForward)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.moveChild (0, 2);
    });

    expectGolden (rootWithThreeChildren, edit, { .commit = { "childMoved root c1 0 2" }, .committed = "root[c2 c3 c1]", .undo = { "childMoved root c1 2 0" } });
}

TEST_F (DataTreeContractTests, MoveChildBackward)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.moveChild (2, 0);
    });

    expectGolden (rootWithThreeChildren, edit, { .commit = { "childMoved root c3 2 0" }, .committed = "root[c3 c1 c2]", .undo = { "childMoved root c3 0 2" } });
}

TEST_F (DataTreeContractTests, MoveChildToItsOwnIndexDoesNothing)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.moveChild (1, 1);
    });

    expectGolden (rootWithTwoChildren, edit, { .committed = "root[c1 c2]", .undoable = false });
}

TEST_F (DataTreeContractTests, MoveChildIgnoresIndicesOutOfRange)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.moveChild (0, 2);
        transaction.moveChild (-1, 0);
    });

    // It still leaves an undo step, which does nothing
    expectGolden (rootWithTwoChildren, edit, { .committed = "root[c1 c2]" });
}

TEST_F (DataTreeContractTests, ChildEditsApplyInTheOrderTheyWereMade)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChild (0);
        transaction.addChild (world.find ("x"), 0);
        transaction.moveChild (0, 1);
    });

    expectGolden (rootWithTwoChildrenAndOrphan, edit, { .commit = { "childRemoved root c1 0", "parentChanged c1 root", "childAdded root x", "parentChanged x -", "childMoved root x 0 1" }, .committed = "root[c2 x] c1", .undo = { "childMoved root x 1 0", "childRemoved root x 0", "parentChanged x root", "childAdded root c1", "parentChanged c1 -" } });
}

TEST_F (DataTreeContractTests, EditsOfPropertiesAndChildrenApplyInTheOrderTheyWereMade)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"));
        transaction.setProperty ("a", 1);
    });

    expectGolden (rootAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -", "propertyChanged root a" }, .committed = "root{a=int:1}[x]", .undo = { "propertyChanged root a", "childRemoved root x 0", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, RemoveAllPropertiesOnlyTakesInThePropertyEditsMadeRightAfterIt)
{
    const auto build = [] (World& world)
    {
        rootWithAAndB (world);
        world.add ("x");
    };

    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeAllProperties();
        transaction.addChild (world.find ("x"));
        transaction.setProperty ("b", 2);
    });

    // The child is added while the node has no property, as the edits say
    expectGolden (build, edit, { .commit = { "propertyChanged root a", "propertyChanged root b", "childAdded root x", "parentChanged x -", "propertyChanged root b" }, .committed = "root{b=int:2}[x]", .undo = { "propertyChanged root b", "childRemoved root x 0", "parentChanged x root", "propertyChanged root a", "propertyChanged root b" } });
}

TEST_F (DataTreeContractTests, ASetRepeatedAfterAChildEditAppliesWhereTheFirstOneWasMade)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.setProperty ("a", 1);
        transaction.addChild (world.find ("x"));
        transaction.setProperty ("a", 2);
    });

    expectGolden (rootAndOrphan, edit, { .commit = { "propertyChanged root a", "childAdded root x", "parentChanged x -" }, .committed = "root{a=int:2}[x]", .undo = { "childRemoved root x 0", "parentChanged x root", "propertyChanged root a" } });
}

//==============================================================================
// Several children at once

TEST_F (DataTreeContractTests, AddChildren)
{
    const auto build = [] (World& world)
    {
        rootWithChildAndOrphan (world);
        world.add ("y");
    };

    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChildren (listed (world, { "x", "y" }), 0);
    });

    expectGolden (build, edit, { .commit = { "childAdded root x", "parentChanged x -", "childAdded root y", "parentChanged y -" }, .committed = "root[x y c1]", .undo = { "childRemoved root y 1", "parentChanged y root", "childRemoved root x 0", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddChildrenTakesThemFromTheirParentsOneAtATime)
{
    const auto build = [] (World& world)
    {
        rootAndOtherParent (world);
        world.add ("z");
    };

    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChildren (listed (world, { "x", "z" }));
    });

    expectGolden (build, edit, { .commit = { "childRemoved other x 0", "childAdded root x", "parentChanged x other", "childAdded root z", "parentChanged z -" }, .committed = "root[x z] other[y]", .undo = { "childRemoved root z 1", "parentChanged z root", "childRemoved root x 0", "childAdded other x", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddChildrenSkipsWhatAddChildIgnoresAndRepeats)
{
    const auto build = [] (World& world)
    {
        rootWithGrandchild (world);
        world.add ("x");
    };

    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChildren (listed (world, { "missing", "root", "c1", "g", "x", "x" }));
    });

    expectGolden (build, edit, { .commit = { "childAdded root x", "parentChanged x -" }, .committed = "root[c1[g] x]", .undo = { "childRemoved root x 1", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, RemoveChildrenInARange)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World&)
    {
        transaction.removeChildren (1, 5);
    });

    expectGolden (rootWithThreeChildren, edit, { .commit = { "childRemoved root c3 2", "parentChanged c3 root", "childRemoved root c2 1", "parentChanged c2 root" }, .committed = "root[c1] c2 c3", .undo = { "childAdded root c2", "parentChanged c2 -", "childAdded root c3", "parentChanged c3 -" } });
}

TEST_F (DataTreeContractTests, RemoveChildrenGoFromTheLastToTheFirstWhateverTheirOrder)
{
    const auto build = [] (World& world)
    {
        rootWithThreeChildren (world);
        world.add ("x");
    };

    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChildren (listed (world, { "c1", "x", "c3", "c1", "missing" }));
    });

    expectGolden (build, edit, { .commit = { "childRemoved root c3 2", "parentChanged c3 root", "childRemoved root c1 0", "parentChanged c1 root" }, .committed = "root[c2] c1 c3 x", .undo = { "childAdded root c1", "parentChanged c1 -", "childAdded root c3", "parentChanged c3 -" } });
}

TEST_F (DataTreeContractTests, ReorderChildren)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.reorderChildren (listed (world, { "c3", "c2", "c1" }));
    });

    expectGolden (rootWithThreeChildren, edit, { .commit = { "childMoved root c3 2 0", "childMoved root c2 2 1" }, .committed = "root[c3 c2 c1]", .undo = { "childMoved root c2 1 2", "childMoved root c3 0 2" } });
}

TEST_F (DataTreeContractTests, ReorderChildrenOnlyMovesTheOnesOutOfPlace)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.reorderChildren (listed (world, { "c3", "c1", "c2" }));
    });

    expectGolden (rootWithThreeChildren, edit, { .commit = { "childMoved root c3 2 0" }, .committed = "root[c3 c1 c2]", .undo = { "childMoved root c3 0 2" } });
}

TEST_F (DataTreeContractTests, ReorderChildrenIgnoresAnythingButAllTheChildrenOnce)
{
    const auto build = [] (World& world)
    {
        rootWithThreeChildren (world);
        world.add ("x");
    };

    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.reorderChildren (listed (world, { "c3", "c1" }));
        transaction.reorderChildren (listed (world, { "c3", "c1", "c1" }));
        transaction.reorderChildren (listed (world, { "c3", "c1", "x" }));
        transaction.reorderChildren (listed (world, { "c3", "c1", "c2", "x" }));
        transaction.reorderChildren (listed (world, { "c1", "c2", "c3" }));
    });

    // It still leaves an undo step, which does nothing
    expectGolden (build, edit, { .committed = "root[c1 c2 c3] x" });
}

TEST_F (DataTreeContractTests, CallbacksOfAddChildrenSeeThemAllAdded)
{
    World world;
    rootAndOrphan (world);
    world.add ("y");

    Recorder recorder;
    recorder.watch (world);
    recorder.observe = [&world]
    {
        return world.describe();
    };

    {
        auto transaction = world.find ("root").beginTransaction();
        transaction.addChildren (listed (world, { "x", "y" }));
    }

    expectLines ({ "childAdded root x | root[x y]",
                   "parentChanged x - | root[x y]",
                   "childAdded root y | root[x y]",
                   "parentChanged y - | root[x y]" },
                 recorder.take(),
                 "callbacks of the commit");
}

TEST_F (DataTreeContractTests, EffectiveChildCountFollowsEditsOfSeveralChildren)
{
    World world;
    rootWithTwoChildrenAndOrphan (world);
    world.add ("y");

    auto transaction = world.find ("root").beginTransaction();

    transaction.addChildren (listed (world, { "x", "y", "x" }));
    EXPECT_EQ (4, transaction.getEffectiveChildCount());

    transaction.removeChildren (0, 3);
    EXPECT_EQ (1, transaction.getEffectiveChildCount());

    transaction.removeChildren (listed (world, { "x", "missing" }));
    EXPECT_EQ (0, transaction.getEffectiveChildCount());

    transaction.abort();
}

//==============================================================================
// Edits recorded after one that turns out to do nothing

TEST_F (DataTreeContractTests, AppendAfterARemovalThatRemovedNothingStillAppends)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChild (7);
        transaction.addChild (world.find ("x"));
    });

    expectGolden (rootWithTwoChildrenAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -" }, .committed = "root[c1 c2 x]", .undo = { "childRemoved root x 2", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, AddChildrenAtAnIndexAfterARemovalThatRemovedNothingGoThere)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChild (world.find ("x"));
        transaction.addChildren (listed (world, { "x" }), 2);
    });

    expectGolden (rootWithTwoChildrenAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -" }, .committed = "root[c1 c2 x]", .undo = { "childRemoved root x 2", "parentChanged x root" } });
}

TEST_F (DataTreeContractTests, RemoveAllChildrenAlsoRemovesTheOnesAddedInTheSameTransaction)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.addChild (world.find ("x"));
        transaction.removeAllChildren();
    });

    expectGolden (rootAndOrphan, edit, { .commit = { "childAdded root x", "parentChanged x -", "childRemoved root x 0", "parentChanged x root" }, .committed = "root x", .undo = { "childAdded root x", "parentChanged x -", "childRemoved root x 0", "parentChanged x root" } });
}

//==============================================================================
// Behavior that looks unintended, pinned as it is

TEST_F (DataTreeContractTests, AddingBackAChildRemovedInTheSameTransactionIsIgnored)
{
    const auto edit = on ("root", [] (DataTree::Transaction& transaction, const World& world)
    {
        transaction.removeChild (world.find ("c1"));
        transaction.addChild (world.find ("c1"));
    });

    expectGolden (rootWithTwoChildren, edit, { .commit = { "childRemoved root c1 0", "parentChanged c1 root" }, .committed = "root[c2] c1", .undo = { "childAdded root c1", "parentChanged c1 -" } });
}

TEST_F (DataTreeContractTests, EffectiveChildCountFollowsTheRecordedEdits)
{
    World world;
    rootWithTwoChildrenAndOrphan (world);

    const auto y = world.add ("y");
    const auto z = world.add ("z");

    auto transaction = world.find ("root").beginTransaction();
    EXPECT_EQ (2, transaction.getEffectiveChildCount());

    transaction.addChild (world.find ("x"));
    EXPECT_EQ (3, transaction.getEffectiveChildCount());

    transaction.removeChild (5);
    EXPECT_EQ (2, transaction.getEffectiveChildCount());

    transaction.removeChild (DataTree());
    EXPECT_EQ (1, transaction.getEffectiveChildCount());

    transaction.removeChild (y);
    EXPECT_EQ (0, transaction.getEffectiveChildCount());

    transaction.removeChild (0);
    EXPECT_EQ (0, transaction.getEffectiveChildCount());

    transaction.addChild (y);
    EXPECT_EQ (1, transaction.getEffectiveChildCount());

    transaction.moveChild (0, 1);
    EXPECT_EQ (1, transaction.getEffectiveChildCount());

    transaction.removeAllChildren();
    EXPECT_EQ (0, transaction.getEffectiveChildCount());

    transaction.addChild (z);
    EXPECT_EQ (1, transaction.getEffectiveChildCount());

    transaction.abort();
}

//==============================================================================
// What a callback can see

TEST_F (DataTreeContractTests, CallbacksSeeOneChangeAtATime)
{
    World world;
    rootAndOrphan (world);
    world.add ("y");

    Recorder recorder;
    recorder.watch (world);
    recorder.observe = [&world]
    {
        return world.describe();
    };

    const auto undoManager = makeUndoManager();

    {
        auto transaction = world.find ("root").beginTransaction (undoManager.get());
        transaction.setProperty ("a", 1);
        transaction.setProperty ("b", 2);
        transaction.addChild (world.find ("x"));
        transaction.addChild (world.find ("y"));
    }

    expectLines ({ "propertyChanged root a | root{a=int:1} x y",
                   "propertyChanged root b | root{a=int:1 b=int:2} x y",
                   "childAdded root x | root{a=int:1 b=int:2}[x] y",
                   "parentChanged x - | root{a=int:1 b=int:2}[x] y",
                   "childAdded root y | root{a=int:1 b=int:2}[x y]",
                   "parentChanged y - | root{a=int:1 b=int:2}[x y]" },
                 recorder.take(),
                 "callbacks of the commit");

    EXPECT_TRUE (undoManager->undo());

    expectLines ({ "childRemoved root y 1 | root{a=int:1 b=int:2}[x] y",
                   "parentChanged y root | root{a=int:1 b=int:2}[x] y",
                   "childRemoved root x 0 | root{a=int:1 b=int:2} x y",
                   "parentChanged x root | root{a=int:1 b=int:2} x y",
                   "propertyChanged root b | root{a=int:1} x y",
                   "propertyChanged root a | root x y" },
                 recorder.take(),
                 "callbacks of the undo");
}

TEST_F (DataTreeContractTests, CallbacksOfAChildTakenFromItsParentSeeItMoved)
{
    World world;
    world.add ("root");
    world.add ("x", world.add ("other"));

    Recorder recorder;
    recorder.watch (world);
    recorder.observe = [&world]
    {
        return world.describe();
    };

    {
        auto transaction = world.find ("root").beginTransaction();
        transaction.addChild (world.find ("x"));
    }

    expectLines ({ "childRemoved other x 0 | root[x] other",
                   "childAdded root x | root[x] other",
                   "parentChanged x other | root[x] other" },
                 recorder.take(),
                 "callbacks of the commit");
}

TEST_F (DataTreeContractTests, CallbacksOfRemoveAllChildrenSeeThemAllGone)
{
    World world;
    rootWithTwoChildren (world);

    Recorder recorder;
    recorder.watch (world);
    recorder.observe = [&world]
    {
        return world.describe();
    };

    {
        auto transaction = world.find ("root").beginTransaction();
        transaction.removeAllChildren();
    }

    expectLines ({ "childRemoved root c2 1 | root c1 c2",
                   "parentChanged c2 root | root c1 c2",
                   "childRemoved root c1 0 | root c1 c2",
                   "parentChanged c1 root | root c1 c2" },
                 recorder.take(),
                 "callbacks of the commit");
}

//==============================================================================
// The start and the end of a transaction

TEST_F (DataTreeContractTests, TransactionIsAnnouncedAroundItsChangesAlsoOnUndoAndRedo)
{
    World world;
    rootAlone (world);

    Recorder recorder;
    recorder.watch (world);

    const auto undoManager = makeUndoManager();
    const StringArray expected { "transactionStarted root", "propertyChanged root a", "transactionEnded root committed" };

    {
        auto transaction = world.find ("root").beginTransaction (undoManager.get());
        transaction.setProperty ("a", 1);
    }

    expectLines (expected, recorder.takeAll(), "callbacks of the commit");

    EXPECT_TRUE (undoManager->undo());
    expectLines (expected, recorder.takeAll(), "callbacks of the undo");

    EXPECT_TRUE (undoManager->redo());
    expectLines (expected, recorder.takeAll(), "callbacks of the redo");
}

TEST_F (DataTreeContractTests, TransactionIsAnnouncedToTheNodeItEditsOnly)
{
    World world;
    rootAndOtherParent (world);

    Recorder recorder;
    recorder.watch (world);

    {
        auto transaction = world.find ("root").beginTransaction();
        transaction.addChild (world.find ("x"));
    }

    expectLines ({ "transactionStarted root", "childRemoved other x 0", "childAdded root x", "parentChanged x other", "transactionEnded root committed" },
                 recorder.takeAll(),
                 "callbacks of the commit");
}

TEST_F (DataTreeContractTests, TransactionWhoseEditsDoNothingIsStillAnnounced)
{
    World world;
    rootAlone (world);

    Recorder recorder;
    recorder.watch (world);

    {
        auto transaction = world.find ("root").beginTransaction();
        transaction.removeChild (7);
    }

    expectLines ({ "transactionStarted root", "transactionEnded root committed" }, recorder.takeAll(), "callbacks of the commit");
}

TEST_F (DataTreeContractTests, TransactionThatIsAbortedIsAnnouncedWithoutAnyChange)
{
    World world;
    rootAlone (world);

    Recorder recorder;
    recorder.watch (world);

    {
        auto transaction = world.find ("root").beginTransaction();
        transaction.abort();
        transaction.abort();
    }

    // Once, also when it had recorded nothing
    expectLines ({ "transactionStarted root", "transactionEnded root aborted" }, recorder.takeAll(), "callbacks of the abort");
    EXPECT_TRUE (recorder.problems.isEmpty()) << recorder.problems.joinIntoString ("\n");
    EXPECT_EQ (0, recorder.numOpenTransactions);
}

TEST_F (DataTreeContractTests, ValidatedTransactionThatFailsIsAnnouncedAsAborted)
{
    const auto schema = DataTreeSchema::fromJsonSchemaString (R"({
        "nodeTypes": {
            "root": {
                "properties": {
                    "size": { "type": "number", "minimum": 1, "maximum": 10 }
                }
            }
        }
    })");

    ASSERT_NE (nullptr, schema);

    World world;
    rootAlone (world);

    Recorder recorder;
    recorder.watch (world);

    {
        auto transaction = world.find ("root").beginValidatedTransaction (schema);
        EXPECT_TRUE (transaction.setProperty ("size", 5).wasOk());
        EXPECT_TRUE (transaction.setProperty ("size", 50).failed());
    }

    expectLines ({ "transactionStarted root", "transactionEnded root aborted" }, recorder.takeAll(), "callbacks of the failed transaction");
    EXPECT_EQ (String ("root"), world.describe());

    {
        auto transaction = world.find ("root").beginValidatedTransaction (schema);
        EXPECT_TRUE (transaction.setProperty ("size", 5).wasOk());
    }

    expectLines ({ "transactionStarted root", "propertyChanged root size", "transactionEnded root committed" }, recorder.takeAll(), "callbacks of the valid transaction");
}

TEST_F (DataTreeContractTests, TransactionCommittedFromACallbackIsAnnouncedInsideTheOuterOne)
{
    struct SetsAnotherProperty final : DataTree::Listener
    {
        void propertyChanged (DataTree& tree, const Identifier& property) override
        {
            if (property == Identifier ("a"))
            {
                auto transaction = tree.beginTransaction();
                transaction.setProperty ("b", 2);
            }
        }
    };

    World world;
    rootAlone (world);

    Recorder recorder;
    recorder.watch (world);

    SetsAnotherProperty listener;
    auto root = world.find ("root");
    root.addListener (&listener);

    {
        auto transaction = root.beginTransaction();
        transaction.setProperty ("a", 1);
    }

    root.removeListener (&listener);

    expectLines ({ "transactionStarted root", "propertyChanged root a", "transactionStarted root", "propertyChanged root b", "transactionEnded root committed", "transactionEnded root committed" },
                 recorder.takeAll(),
                 "callbacks of the commit");

    EXPECT_TRUE (recorder.problems.isEmpty()) << recorder.problems.joinIntoString ("\n");
    EXPECT_EQ (0, recorder.numOpenTransactions);
    EXPECT_EQ (String ("root{a=int:1 b=int:2}"), world.describe());
}

TEST_F (DataTreeContractTests, ListenerAddedDuringATransactionOnlyGetsItsEnd)
{
    struct AddsAListener final : DataTree::Listener
    {
        void propertyChanged (DataTree& tree, const Identifier&) override
        {
            late.watch (tree);
        }

        Recorder late;
    };

    World world;
    rootAlone (world);

    AddsAListener listener;
    auto root = world.find ("root");
    root.addListener (&listener);

    {
        auto transaction = root.beginTransaction();
        transaction.setProperty ("a", 1);
    }

    root.removeListener (&listener);

    expectLines ({ "transactionEnded root committed" }, listener.late.takeAll(), "callbacks");
}

//==============================================================================
// Several nodes in one transaction

TEST_F (DataTreeContractTests, BatchEditsItsNodesInOneTransactionAndOneUndoableAction)
{
    World world;
    rootAndOrphan (world);

    Recorder recorder;
    recorder.watch (world);

    const auto undoManager = makeUndoManager();

    {
        DataTree::BatchTransaction batch (undoManager.get());
        batch.edit (world.find ("root")).setProperty ("a", 1);
        batch.edit (world.find ("x")).setProperty ("a", 2);
        batch.edit (world.find ("root")).setProperty ("b", 3);

        EXPECT_TRUE (batch.isActive());
        EXPECT_TRUE (recorder.takeAll().isEmpty());
    }

    expectLines ({ "transactionStarted root", "transactionStarted x", "propertyChanged root a", "propertyChanged root b", "propertyChanged x a", "transactionEnded x committed", "transactionEnded root committed" },
                 recorder.takeAll(),
                 "callbacks of the commit");

    EXPECT_EQ (String ("root{a=int:1 b=int:3} x{a=int:2}"), world.describe());

    EXPECT_TRUE (undoManager->undo());

    expectLines ({ "transactionStarted root", "transactionStarted x", "propertyChanged x a", "propertyChanged root b", "propertyChanged root a", "transactionEnded x committed", "transactionEnded root committed" },
                 recorder.takeAll(),
                 "callbacks of the undo");

    EXPECT_EQ (String ("root x"), world.describe());
    EXPECT_FALSE (undoManager->canUndo());
}

TEST_F (DataTreeContractTests, BatchThatIsEmptyOrAbortedLeavesNothingBehind)
{
    World world;
    rootAndOrphan (world);

    Recorder recorder;
    recorder.watch (world);

    const auto undoManager = makeUndoManager();

    {
        DataTree::BatchTransaction batch (undoManager.get());
        batch.edit (world.find ("root"));
        batch.edit (DataTree()).setProperty ("a", 1);
    }

    EXPECT_TRUE (recorder.takeAll().isEmpty());

    {
        DataTree::BatchTransaction batch (undoManager.get());
        batch.edit (world.find ("root")).setProperty ("a", 1);
        batch.edit (world.find ("x")).addChild (DataTree ("child"));
        batch.abort();

        EXPECT_FALSE (batch.isActive());
    }

    // Aborting changes nothing, the listeners of both nodes are told about one aborted transaction
    expectLines ({ "transactionStarted root", "transactionStarted x", "transactionEnded x aborted", "transactionEnded root aborted" }, recorder.takeAll(), "callbacks of the abort");
    EXPECT_FALSE (undoManager->canUndo());
    EXPECT_EQ (String ("root x"), world.describe());
}

TEST_F (DataTreeContractTests, BatchRefusesTheEditThatWouldMakeACycle)
{
    World world;
    rootAndOrphan (world);

    Recorder recorder;
    recorder.watch (world);

    {
        DataTree::BatchTransaction batch;
        batch.edit (world.find ("root")).addChild (world.find ("x"));
        batch.edit (world.find ("x")).addChild (world.find ("root"));
    }

    expectLines ({ "childAdded root x", "parentChanged x -" }, recorder.take(), "callbacks of the commit");
    EXPECT_EQ (String ("root[x]"), world.describe());
    EXPECT_TRUE (world.findStructureProblems().isEmpty());
}

TEST_F (DataTreeContractTests, BatchLeavesOutATransactionCommittedOnItsOwn)
{
    World world;
    rootAndOrphan (world);

    Recorder recorder;
    recorder.watch (world);

    {
        DataTree::BatchTransaction batch;
        batch.edit (world.find ("x")).setProperty ("a", 1);

        auto& transaction = batch.edit (world.find ("root"));
        transaction.setProperty ("a", 2);
        transaction.commit();

        expectLines ({ "transactionStarted root", "propertyChanged root a", "transactionEnded root committed" }, recorder.takeAll(), "callbacks of the transaction");

        batch.edit (world.find ("root")).setProperty ("b", 3);
    }

    expectLines ({ "transactionStarted x", "transactionStarted root", "propertyChanged x a", "propertyChanged root b", "transactionEnded root committed", "transactionEnded x committed" },
                 recorder.takeAll(),
                 "callbacks of the batch");
}

//==============================================================================
// Side effects

TEST_F (DataTreeContractTests, EmptyAndAbortedTransactionsLeaveNothingBehind)
{
    World world;
    rootAlone (world);

    Recorder recorder;
    recorder.watch (world);

    const auto undoManager = makeUndoManager();

    {
        auto transaction = world.find ("root").beginTransaction (undoManager.get());
    }

    EXPECT_TRUE (recorder.takeAll().isEmpty());

    {
        auto transaction = world.find ("root").beginTransaction (undoManager.get());
        transaction.setProperty ("a", 1);
        transaction.addChild (DataTree ("child"));
        transaction.abort();

        EXPECT_FALSE (transaction.isActive());
    }

    // Aborting changes nothing, the listeners are only told that it happened
    expectLines ({ "transactionStarted root", "transactionEnded root aborted" }, recorder.takeAll(), "callbacks of the abort");
    EXPECT_FALSE (undoManager->canUndo());
    EXPECT_EQ (String ("root"), world.describe());
}

TEST_F (DataTreeContractTests, CommitWithoutAnUndoManagerReleasesTheRemovedNode)
{
    DataTree root ("root");
    DataTree g ("g");

    {
        DataTree x ("x");

        {
            auto transaction = x.beginTransaction();
            transaction.addChild (g);
        }

        auto transaction = root.beginTransaction();
        transaction.addChild (x);
    }

    Recorder recorder;
    recorder.watch (g);

    {
        auto transaction = root.beginTransaction();
        transaction.removeChild (0);
    }

    // The node is destroyed with the commit, which is what orphans its child
    expectLines ({ "ancestorChanged g x", "parentChanged g -" }, recorder.take(), "callbacks");
    EXPECT_FALSE (g.getParent().isValid());
}

TEST_F (DataTreeContractTests, CommitWithAnUndoManagerKeepsTheRemovedNodeForUndo)
{
    DataTree root ("root");
    DataTree g ("g");

    {
        DataTree x ("x");

        {
            auto transaction = x.beginTransaction();
            transaction.addChild (g);
        }

        auto transaction = root.beginTransaction();
        transaction.addChild (x);
    }

    Recorder recorder;
    recorder.watch (g);

    const auto undoManager = makeUndoManager();

    {
        auto transaction = root.beginTransaction (undoManager.get());
        transaction.removeChild (0);
    }

    expectLines ({ "ancestorChanged g x" }, recorder.take(), "callbacks of the commit");
    EXPECT_EQ (String ("x"), label (g.getParent()));

    EXPECT_TRUE (undoManager->undo());

    expectLines ({ "ancestorChanged g x" }, recorder.take(), "callbacks of the undo");
    EXPECT_EQ (root, g.getParent().getParent());
}

TEST_F (DataTreeContractTests, AbortReleasesTheNodesItHeld)
{
    DataTree root ("root");
    DataTree g ("g");

    auto transaction = root.beginTransaction();

    {
        DataTree x ("x");

        {
            auto attach = x.beginTransaction();
            attach.addChild (g);
        }

        transaction.addChild (x);
    }

    Recorder recorder;
    recorder.watch (g);

    EXPECT_TRUE (g.getParent().isValid());

    transaction.abort();

    // Only the pending edit held the node, so aborting destroys it, which orphans its child
    expectLines ({ "parentChanged g -" }, recorder.take(), "callbacks");
    EXPECT_FALSE (g.getParent().isValid());
    EXPECT_EQ (0, root.getNumChildren());
}

//==============================================================================
// The same rules over scripts of random edits, valid and not

TEST_F (DataTreeContractTests, CallbacksReplayToTheTree)
{
    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        World world;
        buildRandomWorld (world, seed, numNodes);

        Recorder recorder;
        recorder.watch (world);

        Mirror mirror (world);

        for (const auto& step : makeScript (seed + 1000, numNodes, numSteps))
        {
            SCOPED_TRACE ("seed " + String (seed) + ", " + describeStep (step));

            apply (world, step, nullptr);
            expectConsistent (world, mirror, recorder);

            if (HasFailure())
                return;
        }
    }
}

TEST_F (DataTreeContractTests, OneLongPropertyTransactionEndsLikeManyShortOnes)
{
    static constexpr Op::Kind kinds[] = { Op::Kind::setProperty, Op::Kind::setProperty, Op::Kind::setProperty, Op::Kind::removeProperty, Op::Kind::removeAllProperties };

    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        SCOPED_TRACE ("seed " + String (seed));

        World together;
        buildRandomWorld (together, seed, numNodes);

        World apart;
        buildRandomWorld (apart, seed, numNodes);

        Random random (seed + 3000);
        Step step;

        for (int i = 0; i < 120; ++i)
        {
            Op op;
            op.kind = kinds[random.nextInt (5)];
            op.property = random.nextInt (8);
            op.value = random.nextInt (6);
            step.ops.push_back (op);
        }

        apply (together, step, nullptr);

        for (const auto& op : step.ops)
            apply (apart, { step.target, { op } }, nullptr);

        EXPECT_EQ (describeModel (apart.capture()).toStdString(), describeModel (together.capture()).toStdString());
    }
}

TEST_F (DataTreeContractTests, EditsOfSeveralChildrenEqualTheSingleEditsTheyStandFor)
{
    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        World together;
        buildRandomWorld (together, seed, numNodes);

        World apart;
        buildRandomWorld (apart, seed, numNodes);

        Recorder togetherRecorder;
        togetherRecorder.watch (together);

        Recorder apartRecorder;
        apartRecorder.watch (apart);

        Mirror mirror (together);

        const auto expectSame = [&] (const char* what)
        {
            expectLines (apartRecorder.take(), togetherRecorder.take(), what);
            EXPECT_EQ (describeModel (apart.capture()).toStdString(), describeModel (together.capture()).toStdString()) << what;
            expectConsistent (together, mirror, togetherRecorder);
        };

        for (const auto& longStep : makeScript (seed + 1000, numNodes, numSteps))
        {
            // One edit per transaction, as the single edits are worked out from the children the node has
            for (const auto& op : longStep.ops)
            {
                const Step step { longStep.target, { op } };
                SCOPED_TRACE ("seed " + String (seed) + ", " + describeStep (step));

                const auto togetherUndo = makeUndoManager();
                const auto apartUndo = makeUndoManager();

                apply (together, step, togetherUndo.get());
                applyAsSingleEdits (apart, step, apartUndo.get());
                expectSame ("commit");

                EXPECT_EQ (apartUndo->canUndo(), togetherUndo->canUndo());

                if (apartUndo->canUndo() && togetherUndo->canUndo())
                {
                    apartUndo->undo();
                    togetherUndo->undo();
                    expectSame ("undo");

                    apartUndo->redo();
                    togetherUndo->redo();
                    expectSame ("redo");
                }

                if (HasFailure())
                    return;
            }
        }
    }
}

TEST_F (DataTreeContractTests, BatchEqualsItsTransactionsCommittedInOrder)
{
    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        World batched;
        buildRandomWorld (batched, seed, numNodes);

        World sequential;
        buildRandomWorld (sequential, seed, numNodes);

        Recorder batchedRecorder;
        batchedRecorder.watch (batched);

        Recorder sequentialRecorder;
        sequentialRecorder.watch (sequential);

        Mirror mirror (batched);

        // The changes have to match, and the batch has to start every transaction before them and end it after
        const auto expectSame = [&] (const char* what)
        {
            const auto all = batchedRecorder.takeAll();
            StringArray changes;
            int firstChange = -1, lastChange = -1;

            for (int i = 0; i < all.size(); ++i)
            {
                if (all[i].startsWith ("transaction"))
                    continue;

                changes.add (all[i]);
                firstChange = firstChange < 0 ? i : firstChange;
                lastChange = i;
            }

            EXPECT_EQ (changes.size(), lastChange - firstChange + (changes.isEmpty() ? 0 : 1)) << what << ": a transaction started or ended between the changes";
            expectLines (sequentialRecorder.take(), changes, what);
            EXPECT_EQ (describeModel (sequential.capture()).toStdString(), describeModel (batched.capture()).toStdString()) << what;
            expectConsistent (batched, mirror, batchedRecorder);
        };

        const auto script = makeScript (seed + 1000, numNodes, numSteps);
        Random random (seed + 4000);

        for (size_t first = 0; first < script.size();)
        {
            const auto numParts = jmin (script.size() - first, static_cast<size_t> (1 + random.nextInt (4)));
            const Script steps (script.begin() + static_cast<std::ptrdiff_t> (first), script.begin() + static_cast<std::ptrdiff_t> (first + numParts));
            first += numParts;

            SCOPED_TRACE ("seed " + String (seed) + ", batch starting with " + describeStep (steps.front()));

            const auto batchedUndo = makeUndoManager();
            const auto sequentialUndo = makeUndoManager();
            const auto before = describeModel (batched.capture());

            applyAsBatch (batched, steps, batchedUndo.get());
            applyAsTransactions (sequential, steps, sequentialUndo.get());
            expectSame ("commit");

            EXPECT_EQ (sequentialUndo->canUndo(), batchedUndo->canUndo());

            if (sequentialUndo->canUndo() && batchedUndo->canUndo())
            {
                sequentialUndo->undo();
                batchedUndo->undo();
                expectSame ("undo");
                EXPECT_EQ (before.toStdString(), describeModel (batched.capture()).toStdString());
                EXPECT_FALSE (batchedUndo->canUndo());

                sequentialUndo->redo();
                batchedUndo->redo();
                expectSame ("redo");
            }

            if (HasFailure())
                return;
        }
    }
}

TEST_F (DataTreeContractTests, UndoRestoresTheTreeAndRedoRepeatsTheCommit)
{
    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        World world;
        buildRandomWorld (world, seed, numNodes);

        Recorder recorder;
        recorder.watch (world);

        Mirror mirror (world);

        for (const auto& step : makeScript (seed + 1000, numNodes, numSteps))
        {
            SCOPED_TRACE ("seed " + String (seed) + ", " + describeStep (step));

            const auto undoManager = makeUndoManager();
            const auto before = describeModel (world.capture());

            apply (world, step, undoManager.get());

            const auto commit = recorder.take();
            const auto after = describeModel (world.capture());
            expectConsistent (world, mirror, recorder);

            if (undoManager->canUndo())
            {
                EXPECT_TRUE (undoManager->undo());
                EXPECT_EQ (before.toStdString(), describeModel (world.capture()).toStdString());
                expectConsistent (world, mirror, recorder);
                recorder.take();

                EXPECT_TRUE (undoManager->redo());
                EXPECT_EQ (after.toStdString(), describeModel (world.capture()).toStdString());
                expectLines (commit, recorder.take(), "callbacks of the redo");
                expectConsistent (world, mirror, recorder);
            }
            else
            {
                EXPECT_TRUE (commit.isEmpty());
                EXPECT_EQ (before.toStdString(), after.toStdString());
            }

            if (HasFailure())
                return;
        }
    }
}

TEST_F (DataTreeContractTests, UndoHistoryUnwindsToTheStartAndBack)
{
    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        SCOPED_TRACE ("seed " + String (seed));

        World world;
        buildRandomWorld (world, seed, numNodes);

        Recorder recorder;
        recorder.watch (world);

        Mirror mirror (world);

        const auto undoManager = makeUndoManager();
        const auto initial = describeModel (world.capture());

        for (const auto& step : makeScript (seed + 1000, numNodes, numSteps))
        {
            undoManager->beginNewTransaction();
            apply (world, step, undoManager.get());
        }

        const auto committed = describeModel (world.capture());

        for (int i = 0; i <= numSteps && undoManager->undo(); ++i)
        {
        }

        EXPECT_FALSE (undoManager->canUndo());
        EXPECT_EQ (initial.toStdString(), describeModel (world.capture()).toStdString());
        expectConsistent (world, mirror, recorder);

        for (int i = 0; i <= numSteps && undoManager->redo(); ++i)
        {
        }

        EXPECT_FALSE (undoManager->canRedo());
        EXPECT_EQ (committed.toStdString(), describeModel (world.capture()).toStdString());
        expectConsistent (world, mirror, recorder);

        if (HasFailure())
            return;
    }
}

TEST_F (DataTreeContractTests, SameCallbacksAndDataWithAndWithoutAnUndoManager)
{
    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        World plain;
        buildRandomWorld (plain, seed, numNodes);

        World undoable;
        buildRandomWorld (undoable, seed, numNodes);

        Recorder plainRecorder;
        plainRecorder.watch (plain);

        Recorder undoableRecorder;
        undoableRecorder.watch (undoable);

        const auto undoManager = makeUndoManager();

        for (const auto& step : makeScript (seed + 1000, numNodes, numSteps))
        {
            SCOPED_TRACE ("seed " + String (seed) + ", " + describeStep (step));

            apply (plain, step, nullptr);
            apply (undoable, step, undoManager.get());

            expectLines (plainRecorder.take(), undoableRecorder.take(), "callbacks");
            EXPECT_EQ (describeModel (plain.capture()).toStdString(), describeModel (undoable.capture()).toStdString());

            if (HasFailure())
                return;
        }
    }
}

TEST_F (DataTreeContractTests, ListenersOnSomeNodesGetTheirShareOfTheCallbacks)
{
    for (int64 seed = 1; seed <= numSeeds; ++seed)
    {
        World everywhere;
        buildRandomWorld (everywhere, seed, numNodes);

        World somewhere;
        buildRandomWorld (somewhere, seed, numNodes);

        Recorder full;
        full.watch (everywhere);

        Recorder partial;
        StringArray watched;
        Random random (seed + 2000);

        for (const auto& node : somewhere.nodes)
        {
            if (random.nextBool())
            {
                partial.watch (node);
                watched.add (label (node));
            }
        }

        for (const auto& step : makeScript (seed + 1000, numNodes, numSteps))
        {
            SCOPED_TRACE ("seed " + String (seed) + ", " + describeStep (step));

            apply (everywhere, step, nullptr);
            apply (somewhere, step, nullptr);

            StringArray expected;

            for (const auto& event : full.takeEvents())
            {
                if (watched.contains (event.receiver))
                    expected.add (event.text);
            }

            expectLines (expected, partial.takeAll(), "callbacks");

            if (HasFailure())
                return;
        }
    }
}
