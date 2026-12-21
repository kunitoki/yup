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
class ExpressionProgramBuilderTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        x = context.addInput<float> ("x");
        context.declareOutput<float> ("width");
    }

    static Expression parse (const char* text)
    {
        const auto parsed = Expression::parse (text);
        EXPECT_TRUE (parsed.wasOk()) << text;

        return parsed.wasOk() ? parsed.getValue() : Expression();
    }

    /* The index of the output a statement assigns, or -2 with the error told when it fails. */
    static int added (ExpressionProgramBuilder& builder, const char* text)
    {
        const auto result = builder.add (parse (text));
        EXPECT_TRUE (result.wasOk()) << text << ": " << (result.failed() ? result.getErrorMessage() : String());

        return result.wasOk() ? result.getValue() : -2;
    }

    ExpressionContext context;
    ExpressionInput<float> x;
};

//==============================================================================
TEST_F (ExpressionProgramBuilderTests, BuildsOneProgramFromStatements)
{
    ExpressionProgramBuilder builder (context);

    EXPECT_EQ (added (builder, "let half = x / 2"), -1);
    EXPECT_EQ (added (builder, "width = half + 1"), 0);
    EXPECT_EQ (added (builder, "height = half * 3"), 1);
    EXPECT_EQ (added (builder, "half > 1"), 2);

    // The outputs are known while building, with the type declared for them
    EXPECT_EQ (builder.getProgram().getOutputName (2), String ("result"));
    EXPECT_TRUE (builder.getProgram().getOutputType (0)->is<float>());

    const auto program = builder.build().getValue();
    EXPECT_TRUE (program == builder.getProgram());
    EXPECT_EQ (program.getNumOutputs(), 3);

    ExpressionState state (program);
    state.set (x, 4.0f);
    state.evaluate();

    EXPECT_FLOAT_EQ (state.get (ExpressionOutput<float> { 0 }), 3.0f);
    EXPECT_FLOAT_EQ (state.get (ExpressionOutput<float> { 1 }), 6.0f);
    EXPECT_TRUE (state.get (ExpressionOutput<bool> { 2 }));
}

TEST_F (ExpressionProgramBuilderTests, AFailedStatementAddsNothing)
{
    ExpressionProgramBuilder builder (context);

    ASSERT_EQ (added (builder, "let half = x / 2"), -1);

    const auto unknown = builder.add (parse ("width = missing + 1"));
    EXPECT_TRUE (unknown.failed());
    EXPECT_TRUE (unknown.getErrorMessage().contains ("missing")) << unknown.getErrorMessage();

    EXPECT_TRUE (builder.add (parse ("let half = 3")).failed());
    EXPECT_TRUE (builder.add (parse ("x = 3")).failed());

    // The statements after it are compiled as if it had not been given
    EXPECT_EQ (added (builder, "width = half"), 0);
    EXPECT_TRUE (builder.add (parse ("width = half")).failed());
    EXPECT_EQ (builder.build().getValue().getNumOutputs(), 1);
}

TEST_F (ExpressionProgramBuilderTests, ANamedExpressionThatFailsLeavesTheProgramAsItWas)
{
    ASSERT_TRUE (context.addExpression ("broken", "missing / 2").wasOk());

    ExpressionProgramBuilder builder (context);
    ASSERT_EQ (added (builder, "let half = x / 2"), -1);

    // The failure happens while the sub-expression is compiled with locals of its own
    builder.beginScope();
    EXPECT_TRUE (builder.add (parse ("width = broken")).failed());

    // What was declared before it is still there, and it fails the same way when it is read again
    EXPECT_EQ (added (builder, "width = half"), 0);

    const auto again = builder.add (parse ("let other = broken"));
    EXPECT_TRUE (again.failed());
    EXPECT_TRUE (again.getErrorMessage().contains ("missing")) << again.getErrorMessage();

    builder.endScope();
    EXPECT_EQ (builder.build().getValue().getNumOutputs(), 1);
}

TEST_F (ExpressionProgramBuilderTests, AScopeDeclaresAndAssignsAnew)
{
    ExpressionProgramBuilder builder (context);

    ASSERT_EQ (added (builder, "let base = x * 2"), -1);

    builder.beginScope();
    ASSERT_EQ (added (builder, "let own = base + 1"), -1);
    const auto first = added (builder, "width = own");
    EXPECT_TRUE (builder.add (parse ("width = own")).failed());
    builder.endScope();

    // What the scope declared is gone, what was declared before it is not
    EXPECT_TRUE (builder.add (parse ("other = own")).failed());

    builder.beginScope();
    ASSERT_EQ (added (builder, "let own = base + 10"), -1);
    const auto second = added (builder, "width = own");
    builder.endScope();

    EXPECT_NE (first, second);

    const auto program = builder.build().getValue();
    ExpressionState state (program);
    state.set (x, 1.0f);
    state.evaluate();

    EXPECT_FLOAT_EQ (state.get (ExpressionOutput<float> { first }), 3.0f);
    EXPECT_FLOAT_EQ (state.get (ExpressionOutput<float> { second }), 12.0f);
}

TEST_F (ExpressionProgramBuilderTests, ADiscardedScopeAssignsNothing)
{
    ExpressionProgramBuilder builder (context);

    ASSERT_EQ (added (builder, "let half = x / 2"), -1);
    ASSERT_EQ (added (builder, "width = half"), 0);

    builder.beginScope();
    ASSERT_EQ (added (builder, "let own = half * 4"), -1);
    const auto checked = added (builder, "own > 1");

    // The type of what the scope assigns is read while it is open
    EXPECT_TRUE (builder.getProgram().getOutputType (checked)->is<bool>());
    builder.discardScope();

    EXPECT_EQ (builder.getProgram().getNumOutputs(), 1);
    EXPECT_EQ (added (builder, "height = half + 1"), 1);

    const auto program = builder.build().getValue();
    EXPECT_EQ (program.getNumOutputs(), 2);
    EXPECT_LE (program.getNumInstructions(), 2);
}

TEST_F (ExpressionProgramBuilderTests, CannotPublishOutputsWhileTheyCanStillBeDiscarded)
{
    ExpressionProgramBuilder builder (context);
    ASSERT_EQ (added (builder, "width = x"), 0);
    builder.beginScope();
    ASSERT_EQ (added (builder, "height = x + 1"), 1);
    EXPECT_TRUE (builder.build().failed());
    builder.discardScope();
    const auto built = builder.build();
    ASSERT_TRUE (built.wasOk());
    EXPECT_EQ (1, built.getReference().getNumOutputs());
}

TEST_F (ExpressionProgramBuilderTests, ComputesOnceWhatStatementsShare)
{
    ExpressionProgramBuilder builder (context);

    for (int index = 0; index < 200; ++index)
    {
        builder.beginScope();
        ASSERT_GE (added (builder, "width = sqrt (x * x + 1) * 2"), 0);
        builder.endScope();
    }

    const auto program = builder.build().getValue();
    EXPECT_EQ (program.getNumOutputs(), 200);
    EXPECT_LT (program.getNumInstructions(), 8);
}

TEST_F (ExpressionProgramBuilderTests, TellsTheOutputsFoldedToConstants)
{
    ExpressionProgramBuilder builder (context);

    ASSERT_EQ (added (builder, "let count = 4"), -1);
    const auto constant = added (builder, "turns = int (count * 2)");
    const auto computed = added (builder, "rows = int (x)");

    EXPECT_EQ (builder.getProgram().getConstantOutput (ExpressionOutput<int> { constant }), std::optional<int> (8));
    EXPECT_EQ (builder.getProgram().getConstantOutput (ExpressionOutput<int> { computed }), std::nullopt);
    EXPECT_EQ (builder.getProgram().getConstantOutput (ExpressionOutput<float> { constant }), std::nullopt);
}
