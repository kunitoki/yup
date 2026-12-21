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

#pragma once

namespace yup
{

struct ExpressionCompiler;

//==============================================================================
/** Builds one program out of statements given one at a time.

    CompiledExpression::compile takes a whole program and tells the first statement that fails. A builder
    takes the statements as they are known, each failing with its own error and leaving the ones added before
    in place, which is what the code lowering a larger description into one program needs: a drawing made of
    many elements, say, each reading values declared once for all of them.

    A scope lets what is alike be compiled again and again into the one program: the names declared and the
    outputs assigned between beginScope() and endScope() are out of reach once it ends, so the next scope
    declares and assigns them anew. Outputs are then told apart by the index add() returns, as several of
    them have the same name.

    @code
    ExpressionContext context;
    auto x = context.addInput<float> ("x");

    ExpressionProgramBuilder builder (context);
    builder.add (Expression::parse ("let half = x / 2").getValue());

    builder.beginScope();
    const auto first = builder.add (Expression::parse ("width = half + 1").getValue());   // 0
    builder.endScope();

    builder.beginScope();
    const auto second = builder.add (Expression::parse ("width = half * 3").getValue());  // 1
    builder.endScope();

    auto program = builder.build().getValue();
    ExpressionState state (program);
    state.set (x, 4.0f);
    state.evaluate();
    state.get (ExpressionOutput<float> { second.getValue() });   // 6
    @endcode

    @see CompiledExpression, Expression, ExpressionContext

    @tags{Core}
*/
class YUP_API ExpressionProgramBuilder
{
public:
    //==============================================================================
    /** Creates a builder of a program compiled against a context, which must outlive the builder. */
    explicit ExpressionProgramBuilder (const ExpressionContext& context);

    /** Destructor. */
    ~ExpressionProgramBuilder();

    //==============================================================================
    /** Compiles a statement after the ones added before: a `let`, an assignment or an expression, which is
        assigned to the output `result`.

        A statement that fails adds nothing, and the builder can be given others. The statements of a block,
        which is what Expression::parse returns, are added in their order up to the one that fails.

        @returns The index of the output the statement assigns, the last one of a block, -1 for a `let`, or
                 the error.
    */
    ResultValue<int> add (const Expression& statement);

    //==============================================================================
    /** Starts a scope: what is declared and assigned from here on is out of reach once it ends. */
    void beginScope();

    /** Ends the scope, whose names can be declared and whose outputs can be assigned again. */
    void endScope();

    /** Ends the scope and takes back the outputs it assigned, as if its statements had not been added.

        It is how statements are compiled for the problems they have, or for the type of an output, read from
        getProgram() before the scope is discarded, when what they compute is not wanted.
    */
    void discardScope();

    //==============================================================================
    /** Returns the program as it is so far, to look its outputs and its inputs up.

        It is the program build() returns, with the same indices, and can only be given to an
        ExpressionState once build() was called.
    */
    const CompiledExpression& getProgram() const noexcept { return program; }

    /** Finishes the program: what no output needs is removed, and the builder takes no more statements.

        @returns The program, or an error if a scope is open or no statement assigned an output.
    */
    ResultValue<CompiledExpression> build();

private:
    template <class Compile>
    auto run (Compile&& compile) -> ResultValue<decltype (compile())>;

    std::shared_ptr<CompiledExpression::Program> building;
    std::unique_ptr<ExpressionCompiler> compiler;
    CompiledExpression program;
    bool isBuilt = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExpressionProgramBuilder)
};

} // namespace yup
