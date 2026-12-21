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

#include <yup_expression/yup_expression.h>

#include <gtest/gtest.h>

using namespace yup;

//==============================================================================
class ExpressionStateTests : public ::testing::Test
{
protected:
    struct Item
    {
        float value = 0.0f;
        int id = 0;
        double weight = 0.0;
    };

    struct ItemResult
    {
        float y = 0.0f;
        int tag = -1;
    };

    void SetUp() override
    {
        value = context.addInput<float> ("value");
        scale = context.addInput<float> ("scale");
        row = context.addInput<int> ("i");
        name = context.addInput<String> ("name");
        values = context.addArray<float> ("values");
    }

    CompiledExpression compile (StringRef text)
    {
        auto result = CompiledExpression::compile (text, context);
        EXPECT_TRUE (result.wasOk()) << (result.failed() ? result.getErrorMessage() : String()).toStdString();
        return result.wasOk() ? result.getValue() : CompiledExpression();
    }

    template <class T>
    static ExpressionOutput<T> output (const CompiledExpression& program, StringRef outputName)
    {
        auto result = program.getOutput<T> (outputName);
        EXPECT_TRUE (result.wasOk());
        return result.wasOk() ? result.getValue() : ExpressionOutput<T> {};
    }

    static std::vector<float> makeValues (int numRows)
    {
        std::vector<float> result;

        for (int i = 0; i < numRows; ++i)
            result.push_back ((float) std::sin (i * 0.37) * 2.0f);

        return result;
    }

    ExpressionContext context;
    ExpressionInput<float> value, scale;
    ExpressionInput<int> row;
    ExpressionInput<String> name;
    ExpressionArray<float> values;
};

//==============================================================================
TEST_F (ExpressionStateTests, EvaluatesScalars)
{
    const auto program = compile ("y = value * scale + i");
    const auto y = output<float> (program, "y");

    ExpressionState state (program);
    state.set (value, 2.0f);
    state.set (scale, 3.0f);
    state.set (row, 1);
    state.evaluate();
    EXPECT_FLOAT_EQ (7.0f, state.get (y));

    state.set (scale, 0.5f);
    state.evaluate();
    EXPECT_FLOAT_EQ (2.0f, state.get (y));
}

TEST_F (ExpressionStateTests, BatchMatchesScalarEvaluation)
{
    constexpr int numRows = 200;
    const auto data = makeValues (numRows);

    const auto program = compile ("let t = value * scale; y = t > 1 ? sin (t) : t * t + i; k = i * 2 + (value > 0 ? 1 : 0)");
    const auto y = output<float> (program, "y");
    const auto k = output<int> (program, "k");

    std::vector<float> ys (numRows);
    std::vector<int> ks (numRows);

    ExpressionState batch (program, 16);
    batch.set (scale, 1.5f);
    batch.bindColumn (value, data.data());
    batch.bindRowIndex (row);
    batch.bindOutputColumn (y, ys.data());
    batch.bindOutputColumn (k, ks.data());
    batch.evaluateRows (numRows);

    ExpressionState scalar (program);
    scalar.set (scale, 1.5f);
    scalar.bindColumn (value, data.data());
    scalar.bindRowIndex (row);

    for (int r = 0; r < numRows; ++r)
    {
        scalar.evaluate (r);
        EXPECT_FLOAT_EQ (scalar.get (y), ys[(size_t) r]) << "row " << r;
        EXPECT_EQ (scalar.get (k), ks[(size_t) r]) << "row " << r;

        const auto t = data[(size_t) r] * 1.5f;
        EXPECT_FLOAT_EQ (t > 1.0f ? std::sin (t) : t * t + (float) r, ys[(size_t) r]) << "row " << r;
    }
}

TEST_F (ExpressionStateTests, ReadsAndWritesStridedColumns)
{
    const Item items[] = { { 1.0f, 10, 0.5 }, { 2.0f, 20, 1.5 }, { 3.0f, 30, 2.5 } };
    ItemResult results[3];

    const auto program = compile ("y = value * scale; tag = i + 1");

    ExpressionState state (program);
    state.set (scale, 2.0f);
    state.bindColumn (value, &items[0].value, sizeof (Item));
    state.bindColumn (row, &items[0].id, sizeof (Item));
    state.bindOutputColumn (output<float> (program, "y"), &results[0].y, sizeof (ItemResult));
    state.bindOutputColumn (output<int> (program, "tag"), &results[0].tag, sizeof (ItemResult));
    state.evaluateRows (3);

    for (int r = 0; r < 3; ++r)
    {
        EXPECT_FLOAT_EQ (items[r].value * 2.0f, results[r].y);
        EXPECT_EQ (items[r].id + 1, results[r].tag);
    }
}

TEST_F (ExpressionStateTests, EvaluatesBlocksIntoLanes)
{
    const auto program = compile ("y = i * 10");
    const auto y = output<int> (program, "y");

    ExpressionState state (program, 8);
    state.bindRowIndex (row);

    EXPECT_EQ (8, state.getBlockSize());
    EXPECT_EQ (8, state.evaluateBlock (100, 20));
    EXPECT_EQ (0, state.evaluateBlock (0, 0));

    for (int lane = 0; lane < 8; ++lane)
        EXPECT_EQ ((100 + lane) * 10, state.get (y, lane));

    EXPECT_EQ (3, state.evaluateBlock (5, 3));
    EXPECT_EQ (70, state.get (y, 2));
}

TEST_F (ExpressionStateTests, RowIndexBindingsAreIndependent)
{
    const auto other = context.addInput<int> ("other");
    const auto program = compile ("i * 10 + other");
    ExpressionState state (program, 4);
    state.bindRowIndex (row);
    state.bindRowIndex (other);
    state.evaluateBlock (3, 2);
    EXPECT_EQ (33, (int) state.getVar (0));
    EXPECT_EQ (44, (int) state.getVar (0, 1));

    state.set (other, 7);
    state.evaluate (5);
    EXPECT_EQ (57, (int) state.getVar (0));
}

TEST_F (ExpressionStateTests, LaneStorageRespectsOverAlignedTypes)
{
    struct alignas (128) Sample
    {
        int number = 0;
    };

    context.addType<Sample> ("sampleValue");
    const auto input = context.addInput<Sample> ("item");
    const auto program = compile ("item");
    const auto result = output<Sample> (program, "result");
    ExpressionState state (program, 4);
    state.set (input, Sample { 42 });
    state.evaluateBlock (0, 4);
    const auto lanes = state.getLanes (result);
    ASSERT_EQ (4u, lanes.size());
    EXPECT_EQ (0u, reinterpret_cast<uintptr_t> (lanes.data()) % alignof (Sample));
    EXPECT_EQ (42, lanes[3].number);
}

TEST_F (ExpressionStateTests, UniformInputsChangeBetweenRuns)
{
    const auto data = makeValues (100);
    std::vector<float> ys (100);

    const auto program = compile ("y = value * scale");
    const auto y = output<float> (program, "y");

    ExpressionState state (program, 32);
    state.bindColumn (value, data.data());
    state.bindOutputColumn (y, ys.data());

    state.set (scale, 1.0f);
    state.evaluateRows (100);
    EXPECT_FLOAT_EQ (data[99], ys[99]);

    state.set (scale, 3.0f);
    state.evaluate (0);
    state.evaluateRows (100);
    EXPECT_FLOAT_EQ (data[50] * 3.0f, ys[50]);
    EXPECT_FLOAT_EQ (data[99] * 3.0f, ys[99]);
}

TEST_F (ExpressionStateTests, SetRemovesColumnBindings)
{
    const auto data = makeValues (10);
    std::vector<float> ys (10);

    const auto program = compile ("y = value");
    ExpressionState state (program);
    state.bindColumn (value, data.data());
    state.bindOutputColumn (output<float> (program, "y"), ys.data());

    state.set (value, 5.0f);
    state.evaluateRows (10);

    for (auto v : ys)
        EXPECT_FLOAT_EQ (5.0f, v);

    state.clearBindings();
    ys.assign (10, 0.0f);
    state.evaluateRows (10);

    for (auto v : ys)
        EXPECT_FLOAT_EQ (0.0f, v);
}

TEST_F (ExpressionStateTests, ArraysAreReadPerRow)
{
    const float data[] = { 1.0f, 2.0f, 3.0f, 4.0f };
    std::vector<float> ys (6);

    const auto program = compile ("y = values[i] * len (values)");
    ExpressionState state (program, 4);
    state.bindArray (values, data, 4);
    state.bindRowIndex (row);
    state.bindOutputColumn (output<float> (program, "y"), ys.data());
    state.evaluateRows (6);

    EXPECT_EQ ((std::vector<float> { 4.0f, 8.0f, 12.0f, 16.0f, 16.0f, 16.0f }), ys);
}

TEST_F (ExpressionStateTests, StringsPerLane)
{
    const auto program = compile ("label = name + \"#\" + string (i)");
    const auto label = output<String> (program, "label");
    EXPECT_FALSE (program.isAllocationFree());

    ExpressionState state (program, 8);
    state.set (name, String ("row"));
    state.bindRowIndex (row);
    EXPECT_EQ (5, state.evaluateBlock (10, 5));

    for (int lane = 0; lane < 5; ++lane)
        EXPECT_EQ ("row#" + String (10 + lane), state.get (label, lane));

    std::vector<String> labels (3);
    state.bindOutputColumn (label, labels.data());
    state.evaluateRows (3);
    EXPECT_EQ (String ("row#2"), labels[2]);
}

TEST_F (ExpressionStateTests, SetsAndGetsVars)
{
    const auto program = compile ("y = value * 2; text = name + \"!\"; flag = i > 2");

    ExpressionState state (program);
    EXPECT_TRUE (state.setVar ("value", 1.25).wasOk());
    EXPECT_TRUE (state.setVar ("name", "hi").wasOk());
    EXPECT_TRUE (state.setVar (row.index, 3).wasOk());
    EXPECT_EQ (String ("Unknown input 'missing'"), state.setVar ("missing", 1).getErrorMessage());
    EXPECT_EQ (String ("The input 'values' of type 'float[]' can't be set from a var"), state.setVar ("values", 1).getErrorMessage());
    EXPECT_TRUE (state.setVar (100, 1).failed());

    state.evaluate();
    EXPECT_DOUBLE_EQ (2.5, (double) state.getVar (0));
    EXPECT_EQ (String ("hi!"), state.getVar (1).toString());
    EXPECT_TRUE ((bool) state.getVar (2));
    EXPECT_TRUE (state.getVar (3).isVoid());
}

TEST_F (ExpressionStateTests, UnusedInputsAreIgnored)
{
    const auto program = compile ("y = scale * 2");
    ExpressionState state (program);

    state.set (value, 100.0f);
    state.set (scale, 2.0f);
    EXPECT_TRUE (state.setVar ("i", 7).wasOk());
    state.evaluate();

    EXPECT_FLOAT_EQ (4.0f, state.get (output<float> (program, "y")));
}

TEST_F (ExpressionStateTests, UniformValuesAreComputedOncePerChange)
{
    int numCalls = 0;
    context.addFunction ("counted", [&numCalls] (float x)
    {
        ++numCalls;
        return x * 2.0f;
    });

    const auto data = makeValues (100);
    std::vector<float> ys (100);

    const auto program = compile ("y = counted (scale) + value");
    const auto y = output<float> (program, "y");

    ExpressionState state (program, 16);
    state.set (scale, 2.0f);
    state.bindColumn (value, data.data());
    state.bindOutputColumn (y, ys.data());

    state.evaluateRows (100);
    state.evaluateRows (100);
    EXPECT_EQ (1, numCalls);
    EXPECT_FLOAT_EQ (data[99] + 4.0f, ys[99]);

    state.set (scale, 3.0f);
    state.evaluateRows (100);
    EXPECT_EQ (2, numCalls);
    EXPECT_FLOAT_EQ (data[50] + 6.0f, ys[50]);

    for (int r = 0; r < 10; ++r)
        state.evaluate (r);

    EXPECT_EQ (2, numCalls);
    EXPECT_FLOAT_EQ (data[9] + 6.0f, state.get (y));
}

TEST_F (ExpressionStateTests, BindingsChangeWhatIsComputedPerRow)
{
    int numCalls = 0;
    context.addFunction ("counted", [&numCalls] (float x)
    {
        ++numCalls;
        return x * 2.0f;
    });

    const auto data = makeValues (10);
    std::vector<float> ys (10);

    const auto program = compile ("y = counted (value)");
    ExpressionState state (program, 4);
    state.bindOutputColumn (output<float> (program, "y"), ys.data());

    state.set (value, 1.0f);
    state.evaluateRows (10);
    EXPECT_EQ (1, numCalls);
    EXPECT_EQ (std::vector<float> (10, 2.0f), ys);

    state.bindColumn (value, data.data());
    state.evaluateRows (10);
    EXPECT_EQ (11, numCalls);

    for (int r = 0; r < 10; ++r)
        EXPECT_FLOAT_EQ (data[(size_t) r] * 2.0f, ys[(size_t) r]);

    state.set (value, 4.0f);
    state.evaluateRows (10);
    EXPECT_EQ (12, numCalls);
    EXPECT_EQ (std::vector<float> (10, 8.0f), ys);
}

TEST_F (ExpressionStateTests, ArraysChangedInPlaceAreReadAgain)
{
    int numCalls = 0;
    context.addFunction ("counted", [&numCalls] (float x)
    {
        ++numCalls;
        return x * 2.0f;
    });

    std::vector<float> data { 1.0f, 2.0f, 3.0f };
    std::vector<float> ys (4);

    const auto program = compile ("y = counted (values[1]) + i");
    ExpressionState state (program, 4);
    state.bindArray (values, data.data(), (int) data.size());
    state.bindRowIndex (row);
    state.bindOutputColumn (output<float> (program, "y"), ys.data());

    state.evaluateRows (4);
    EXPECT_EQ (1, numCalls);
    EXPECT_EQ ((std::vector<float> { 4.0f, 5.0f, 6.0f, 7.0f }), ys);

    data[1] = 5.0f;
    state.evaluateRows (4);
    EXPECT_EQ (2, numCalls);
    EXPECT_EQ ((std::vector<float> { 10.0f, 11.0f, 12.0f, 13.0f }), ys);
}

TEST_F (ExpressionStateTests, ImpureFunctionsRunPerRow)
{
    int numCalls = 0;
    context.addFunction ("tick", [&numCalls] (float x)
    {
        ++numCalls;
        return x + (float) numCalls;
    }, false);

    std::vector<float> ys (40);

    const auto program = compile ("y = tick (scale)");
    ExpressionState state (program, 16);
    state.set (scale, 1.0f);
    state.bindOutputColumn (output<float> (program, "y"), ys.data());
    state.evaluateRows (40);

    EXPECT_EQ (40, numCalls);
    EXPECT_FLOAT_EQ (2.0f, ys[0]);
    EXPECT_FLOAT_EQ (41.0f, ys[39]);
}

TEST_F (ExpressionStateTests, GetLanesReturnsTheLastBlock)
{
    const auto program = compile ("y = i * 10");
    const auto y = output<int> (program, "y");

    ExpressionState state (program, 8);
    state.bindRowIndex (row);
    EXPECT_TRUE (state.getLanes (y).empty());
    EXPECT_TRUE (state.getLanes (ExpressionOutput<int> {}).empty());

    state.evaluateBlock (4, 3);
    const auto lanes = state.getLanes (y);
    ASSERT_EQ (3u, lanes.size());
    EXPECT_EQ (40, lanes[0]);
    EXPECT_EQ (60, lanes[2]);
}

TEST_F (ExpressionStateTests, ReportsChangedOutputsAndStopsAtUnchangedValues)
{
    int numCalls = 0;
    context.addFunction ("counted", [&numCalls] (bool x)
    {
        ++numCalls;
        return x ? 1.0f : 0.0f;
    });

    const auto program = compile ("positive = value > 0; level = counted (positive) * scale");
    const auto positive = output<bool> (program, "positive");
    const auto level = output<float> (program, "level");

    ExpressionState state (program);
    EXPECT_TRUE (state.hasChanged());

    state.set (value, 1.0f);
    state.set (scale, 2.0f);
    state.evaluate();
    EXPECT_TRUE (state.hasChanged (positive));
    EXPECT_TRUE (state.hasChanged (level));
    EXPECT_EQ (1, numCalls);

    state.evaluate();
    EXPECT_FALSE (state.hasChanged());

    state.set (value, 2.0f);
    state.evaluate();
    EXPECT_FALSE (state.hasChanged());
    EXPECT_EQ (1, numCalls);

    state.set (scale, 2.0f);
    state.evaluate();
    EXPECT_FALSE (state.hasChanged());

    state.set (scale, 3.0f);
    state.evaluate();
    EXPECT_FALSE (state.hasChanged (positive));
    EXPECT_TRUE (state.hasChanged (level));
    EXPECT_EQ (1, numCalls);
    EXPECT_FLOAT_EQ (3.0f, state.get (level));

    state.set (value, -1.0f);
    state.evaluate();
    EXPECT_TRUE (state.hasChanged (positive));
    EXPECT_TRUE (state.hasChanged (level));
    EXPECT_EQ (2, numCalls);
    EXPECT_FLOAT_EQ (0.0f, state.get (level));
}

TEST_F (ExpressionStateTests, OutputsComputedPerRowAlwaysChange)
{
    const auto program = compile (R"(y = i * 2; s = scale; n = name + "!")");
    const auto y = output<int> (program, "y");
    const auto s = output<float> (program, "s");
    const auto n = output<String> (program, "n");

    ExpressionState state (program, 4);
    state.bindRowIndex (row);
    state.set (name, String ("a"));
    state.evaluateRows (8);
    state.evaluateRows (8);
    EXPECT_TRUE (state.hasChanged (y));
    EXPECT_FALSE (state.hasChanged (s));
    EXPECT_FALSE (state.hasChanged (n));

    state.set (name, String ("a"));
    state.set (scale, -0.0f);
    state.evaluateRows (8);
    EXPECT_FALSE (state.hasChanged (n));
    EXPECT_TRUE (state.hasChanged (s));

    state.set (name, String ("b"));
    state.evaluateRows (8);
    EXPECT_TRUE (state.hasChanged (n));
    EXPECT_EQ (String ("b!"), state.get (n));

    state.clearBindings();
    state.set (row, 1);
    state.evaluate();
    EXPECT_TRUE (state.hasChanged (y));
    state.evaluate();
    EXPECT_FALSE (state.hasChanged());
}

TEST_F (ExpressionStateTests, TellsWhetherTheOutputsAreStillTheOnesOfTheLastEvaluation)
{
    const auto program = compile ("y = value * scale");
    const auto y = output<float> (program, "y");

    ExpressionState state (program);
    EXPECT_FALSE (state.isUpToDate());

    state.set (value, 2.0f);
    state.set (scale, 3.0f);
    EXPECT_FALSE (state.isUpToDate());

    state.evaluate();
    EXPECT_TRUE (state.isUpToDate());

    // The value an input has is no change, and neither is an input the program doesn't read
    state.set (value, 2.0f);
    state.set (name, String ("unused"));
    EXPECT_TRUE (state.isUpToDate());

    // Nothing is evaluated to tell: the output stays the one of the last evaluation
    state.set (scale, 4.0f);
    EXPECT_FALSE (state.isUpToDate());
    EXPECT_FLOAT_EQ (6.0f, state.get (y));

    // An input set back is still a change until the next evaluation
    state.set (scale, 3.0f);
    EXPECT_FALSE (state.isUpToDate());

    state.evaluate();
    EXPECT_TRUE (state.isUpToDate());
    EXPECT_FLOAT_EQ (6.0f, state.get (y));
}

TEST_F (ExpressionStateTests, IsNeverUpToDateWhenWhatItReadsChangesWithNoInputBeingSet)
{
    context.addFunction ("tick", [] (float x)
    {
        return x;
    }, false);

    // The elements of an array change in place
    const float data[] = { 1.0f, 2.0f };

    const auto reading = compile ("y = values[0] * scale");
    ExpressionState arrayState (reading);
    arrayState.bindArray (values, data, 2);
    arrayState.set (scale, 1.0f);
    arrayState.evaluate();
    EXPECT_FALSE (arrayState.isUpToDate());

    // A column is read from memory
    const auto column = makeValues (4);

    const auto scaling = compile ("y = value * scale");
    ExpressionState columnState (scaling, 4);
    columnState.bindColumn (value, column.data());
    columnState.set (scale, 1.0f);
    columnState.evaluateRows (4);
    EXPECT_FALSE (columnState.isUpToDate());

    // A function that isn't pure gives what it likes
    const auto ticking = compile ("y = tick (scale)");
    ExpressionState impureState (ticking);
    impureState.set (scale, 1.0f);
    impureState.evaluate();
    EXPECT_FALSE (impureState.isUpToDate());

    // The index of the row is the same for the same rows, until the binding changes
    const auto indexing = compile ("y = i * scale");
    ExpressionState rowState (indexing, 4);
    rowState.bindRowIndex (row);
    rowState.set (scale, 2.0f);
    rowState.evaluateRows (8);
    EXPECT_TRUE (rowState.isUpToDate());

    rowState.clearBindings();
    EXPECT_FALSE (rowState.isUpToDate());
}

TEST_F (ExpressionStateTests, TellsWhenAnInputWasSetSinceTheLastEvaluation)
{
    const auto program = compile ("y = value * scale + values[0]");
    ExpressionState state (program);

    const std::vector<float> data { 1.0f, 2.0f };
    state.bindArray (values, data.data(), 2);
    state.set (value, 2.0f);
    state.set (scale, 3.0f);

    EXPECT_TRUE (state.hasChangedInputs());
    EXPECT_EQ (state.getNumEvaluatedRows(), 0);

    state.evaluate();
    EXPECT_FALSE (state.hasChangedInputs());
    EXPECT_EQ (state.getNumEvaluatedRows(), 1);

    // An array changes in place, which is not an input being set: the state is not up to date, and was given nothing
    EXPECT_FALSE (state.isUpToDate());

    // The value an input has is not a change, another one is
    state.set (value, 2.0f);
    EXPECT_FALSE (state.hasChangedInputs());

    state.set (value, 5.0f);
    EXPECT_TRUE (state.hasChangedInputs());

    state.evaluate();
    EXPECT_FALSE (state.hasChangedInputs());
    EXPECT_FLOAT_EQ (state.get (output<float> (program, "y")), 16.0f);
}

TEST_F (ExpressionStateTests, KeepsAValuePerRowOnlyForWhatChangesPerRow)
{
    // A text is no plain value, and a constant is read per row with the rest
    const auto program = compile ("let gain = scale * 2 + 1; y = values[i] * gain + value; tag = name + \"!\"; base = gain; fixed = 3");
    const auto y = output<float> (program, "y");
    const auto tag = output<String> (program, "tag");
    const auto base = output<float> (program, "base");
    const auto fixed = output<int> (program, "fixed");

    const auto data = makeValues (150);
    const int perRow[] { row.index };

    ExpressionState full (program, 64);
    ExpressionState compact (program, 64, perRow);

    // Read before anything is evaluated, an output has the value it starts with in every lane
    EXPECT_EQ (compact.get (fixed, 40), 3);
    EXPECT_FLOAT_EQ (compact.get (base, 40), 0.0f);

    for (auto* state : { &full, &compact })
    {
        state->bindArray (values, data.data(), (int) data.size());
        state->bindRowIndex (row);
        state->set (scale, 1.5f);
        state->set (value, 0.25f);
        state->set (name, String ("row"));
    }

    std::vector<float> expected (150), computed (150);
    full.bindOutputColumn (y, expected.data());
    compact.bindOutputColumn (y, computed.data());

    full.evaluateRows (150);
    compact.evaluateRows (150);
    EXPECT_EQ (expected, computed);

    // What is the same for every row is read in every lane, as with a value per row for everything
    ASSERT_EQ (compact.evaluateBlock (64, 64), 64);
    EXPECT_FLOAT_EQ (compact.get (base, 63), 4.0f);
    EXPECT_EQ (compact.get (tag, 63), String ("row!"));
    EXPECT_EQ (compact.get (fixed, 63), 3);
    EXPECT_FLOAT_EQ (compact.getLanes (y)[10], data[74] * 4.0f + 0.25f);

    // An input set to something else is followed, in every lane
    compact.set (scale, 0.5f);
    compact.set (name, String ("turn"));
    ASSERT_EQ (compact.evaluateBlock (0, 64), 64);
    EXPECT_FLOAT_EQ (compact.get (base, 63), 2.0f);
    EXPECT_EQ (compact.get (tag, 63), String ("turn!"));
    EXPECT_FLOAT_EQ (compact.get (y, 5), data[5] * 2.0f + 0.25f);
}

TEST_F (ExpressionStateTests, ReadsPerRowAnInputThatWasNotToldToBe)
{
    const auto program = compile ("y = value * scale + i");
    const auto y = output<float> (program, "y");

    const int perRow[] { row.index };
    ExpressionState state (program, 8, perRow);

    state.bindRowIndex (row);
    state.set (value, 2.0f);
    state.set (scale, 3.0f);
    ASSERT_EQ (state.evaluateBlock (0, 8), 8);
    EXPECT_FLOAT_EQ (state.get (y, 7), 13.0f);

    // A column bound to an input given as one value so far: the state makes room for its rows, and keeps the rest
    const std::vector<float> column { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f };
    state.bindColumn (value, column.data());
    ASSERT_EQ (state.evaluateBlock (0, 8), 8);
    EXPECT_FLOAT_EQ (state.get (y, 0), 3.0f);
    EXPECT_FLOAT_EQ (state.get (y, 7), 31.0f);

    state.set (value, 1.0f);
    state.set (scale, 2.0f);
    ASSERT_EQ (state.evaluateBlock (0, 8), 8);
    EXPECT_FLOAT_EQ (state.get (y, 7), 9.0f);
}

TEST_F (ExpressionStateTests, TellsTheVersionOfAnOutputAcrossEvaluations)
{
    const auto program = compile ("a = value * 2; b = scale + 1; perRow = scale * i; fromArray = values[i]");
    const auto a = output<float> (program, "a");
    const auto b = output<float> (program, "b");
    const auto perRow = output<float> (program, "perRow");
    const auto fromArray = output<float> (program, "fromArray");

    const std::vector<float> data { 1.0f, 2.0f, 3.0f };

    ExpressionState state (program, 4);
    state.bindArray (values, data.data(), 3);
    state.bindRowIndex (row);
    state.set (value, 1.0f);
    state.set (scale, 1.0f);
    state.evaluateBlock (0, 3);

    const auto versionOfA = state.getOutputVersion (a);
    const auto versionOfB = state.getOutputVersion (b);
    const auto versionPerRow = state.getOutputVersion (perRow);
    const auto versionFromArray = state.getOutputVersion (fromArray);

    // Evaluated again with what it had, and with an input set to the value it has, an output is the same
    state.evaluateBlock (0, 3);
    state.set (value, 1.0f);
    state.evaluateBlock (0, 3);
    EXPECT_EQ (state.getOutputVersion (a), versionOfA);
    EXPECT_EQ (state.getOutputVersion (perRow), versionPerRow);

    // What is read from an array per row may be something else at every evaluation
    EXPECT_GT (state.getOutputVersion (fromArray), versionFromArray);

    // An output changes with what it reads, however many evaluations went by, and the others don't
    state.set (value, 5.0f);
    state.evaluateBlock (0, 3);
    state.evaluateBlock (0, 3);
    EXPECT_GT (state.getOutputVersion (a), versionOfA);
    EXPECT_EQ (state.getOutputVersion (b), versionOfB);
    EXPECT_EQ (state.getOutputVersion (perRow), versionPerRow);
    EXPECT_FALSE (state.hasChanged (a));

    // The rows follow what they are computed from
    state.set (scale, 2.0f);
    state.evaluateBlock (0, 3);
    EXPECT_GT (state.getOutputVersion (b), versionOfB);
    EXPECT_GT (state.getOutputVersion (perRow), versionPerRow);

    // An input set to another value and back gives the value it gave: the output is the one it was
    const auto versionOfBNow = state.getOutputVersion (b);
    state.set (scale, 7.0f);
    state.set (scale, 2.0f);
    state.evaluateBlock (0, 3);
    EXPECT_EQ (state.getOutputVersion (b), versionOfBNow);
}
