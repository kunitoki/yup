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

namespace yup
{

//==============================================================================

ExpressionProgramBuilder::ExpressionProgramBuilder (const ExpressionContext& context)
    : building (std::make_shared<CompiledExpression::Program>())
    , compiler (std::make_unique<ExpressionCompiler> (context, *building))
{
    program.program = building;
}

ExpressionProgramBuilder::~ExpressionProgramBuilder() = default;

//==============================================================================

template <class Compile>
auto ExpressionProgramBuilder::run (Compile&& compile) -> ResultValue<decltype (compile())>
{
    // A program that is built is shared, and stays as it is
    if (isBuilt)
    {
        jassertfalse;
        return makeResultValueFail ("The program is already built");
    }

    try
    {
        return makeResultValueOk (compile());
    }
    catch (const ExpressionCompiler::Error& error)
    {
        compiler->expectedType = nullptr;
        compiler->depth = 0;

        if (error.position.first <= 0)
            return makeResultValueFail (error.message);

        return makeResultValueFail (String (error.position.first) + ":" + String (error.position.second) + ": " + error.message);
    }
}

ResultValue<int> ExpressionProgramBuilder::add (const Expression& statement)
{
    return run ([&]
    {
        if (statement.getKind() != Expression::Kind::block)
            return compiler->compileStatement (statement);

        int output = -1;

        for (int index = 0; index < statement.getNumInputs(); ++index)
            output = compiler->compileStatement (statement.getInput (index));

        return output;
    });
}

//==============================================================================

void ExpressionProgramBuilder::beginScope()
{
    compiler->beginScope();
}

void ExpressionProgramBuilder::endScope()
{
    compiler->endScope (false);
}

void ExpressionProgramBuilder::discardScope()
{
    compiler->endScope (true);
}

//==============================================================================

ResultValue<CompiledExpression> ExpressionProgramBuilder::build()
{
    if (compiler->scopeLocalsStart >= 0)
        return makeResultValueFail ("End or discard the open scope before building");

    if (building->outputs.empty())
        return makeResultValueFail ("The expression has no outputs");

    if (! std::exchange (isBuilt, true))
        compiler->finish();

    return makeResultValueOk (program);
}

} // namespace yup
