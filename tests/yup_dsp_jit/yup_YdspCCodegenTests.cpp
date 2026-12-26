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

#include <yup_dsp_jit/yup_dsp_jit.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <vector>

using namespace yup;

class YdspCCodegenTests : public ::testing::Test
{
protected:
    static constexpr auto f32 = YdspValueType::float32Type;
    static constexpr auto f64 = YdspValueType::float64Type;
    static constexpr auto i32 = YdspValueType::int32Type;
    static constexpr auto i64 = YdspValueType::int64Type;
    static constexpr auto flag = YdspValueType::boolType;

    /** An instruction and what is expected of it: the types and lane counts of the values it names. */
    struct Case
    {
        YdspIrInst instruction;
        std::vector<YdspValueType> types;
        const char* expected;
        std::vector<int> lanes = {};
    };

    static YdspIrInst inst (YdspIrOp op, int result, int a = -1, int b = -1, int c = -1, int memIndex = -1)
    {
        YdspIrInst instruction;
        instruction.op = op;
        instruction.result = result;
        instruction.a = a;
        instruction.b = b;
        instruction.c = c;
        instruction.memIndex = memIndex;
        return instruction;
    }

    static YdspIrInst withFloat (YdspIrInst instruction, double value)
    {
        instruction.fvalue = value;
        return instruction;
    }

    static YdspIrInst withInt (YdspIrInst instruction, int64 value)
    {
        instruction.ivalue = value;
        return instruction;
    }

    static YdspIrInst saturating (YdspIrInst instruction)
    {
        instruction.saturatingIntegerArithmetic = true;
        return instruction;
    }

    static YdspIrInst bounded (YdspIrInst instruction)
    {
        instruction.boundedFloatToInt = true;
        return instruction;
    }

    static int eventField (size_t offset)
    {
        return static_cast<int> (offset);
    }

    /** A function of one block. The values need no definition: the codegen writes what it is given. */
    static YdspIrFunction function (std::vector<YdspValueType> types, std::vector<YdspIrInst> instructions, std::vector<int> lanes = {})
    {
        YdspIrFunction fn;
        fn.name = "kernel";
        fn.valueTypes = std::move (types);
        fn.valueLanes = std::move (lanes);
        fn.blocks.resize (1);
        fn.blocks[0].insts = std::move (instructions);
        return fn;
    }

    static String compile (const YdspIrFunction& fn, YdspDiagnostics& diagnostics)
    {
        YdspCCodegen::Options options;
        options.functionName = "kernel";
        options.lineDirectives = false;
        options.generatedFileName = "/generated/kernel.c";

        return YdspCCodegen::compile (fn, options, diagnostics);
    }

    static String compile (const YdspIrFunction& fn)
    {
        YdspDiagnostics diagnostics;
        const auto code = compile (fn, diagnostics);
        EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        return code;
    }

    /** What is written for the blocks of a function: the statements after those of the prologue. */
    static String body (const YdspIrFunction& fn)
    {
        return compile (fn)
            .fromFirstOccurrenceOf ("(void) ctx;\n", false, false)
            .upToLastOccurrenceOf ("}", false, false)
            .trim();
    }

    static String body (const Case& item, bool fastMath = false)
    {
        auto fn = function (item.types, { item.instruction }, item.lanes);
        fn.fastMath = fastMath;

        return body (fn);
    }

    static bool hasStatement (const String& code, const String& statement)
    {
        return code.contains ("    " + statement + ";\n");
    }

    /** The error of a function that can't be written, which leaves no code. */
    static String failure (const YdspIrFunction& fn)
    {
        YdspDiagnostics diagnostics;
        EXPECT_TRUE (compile (fn, diagnostics).isEmpty());
        EXPECT_EQ (1, diagnostics.getCount());

        return diagnostics.getCount() > 0 ? diagnostics.getItem (0).message : String();
    }

    static void expectCases (const std::vector<Case>& cases, bool fastMath = false)
    {
        for (const auto& item : cases)
            EXPECT_EQ (item.expected, body (item, fastMath)) << "op " << static_cast<int> (item.instruction.op);
    }
};

TEST_F (YdspCCodegenTests, FloatConstantsReadBackTheSameValue)
{
    const auto infinity = std::numeric_limits<double>::infinity();
    const auto nan = std::numeric_limits<double>::quiet_NaN();

    expectCases ({
        { withFloat (inst (YdspIrOp::constF, 0), 0.5), { f32 }, "v0 = 0.5f;" },
        { withFloat (inst (YdspIrOp::constF, 0), 2.0), { f32 }, "v0 = 2.0f;" },
        { withFloat (inst (YdspIrOp::constF, 0), 0.1), { f32 }, "v0 = 0.100000001f;" },
        { withFloat (inst (YdspIrOp::constF, 0), 0.1), { f64 }, "v0 = 0.10000000000000001;" },
        { withFloat (inst (YdspIrOp::constF, 0), -3.0), { f64 }, "v0 = -3.0;" },
        { withFloat (inst (YdspIrOp::constF, 0), 1.0e30), { f64 }, "v0 = 1e+30;" },
        { withFloat (inst (YdspIrOp::constF, 0), nan), { f32 }, "v0 = NAN;" },
        { withFloat (inst (YdspIrOp::constF, 0), nan), { f64 }, "v0 = (double) NAN;" },
        { withFloat (inst (YdspIrOp::constF, 0), infinity), { f32 }, "v0 = INFINITY;" },
        { withFloat (inst (YdspIrOp::constF, 0), -infinity), { f32 }, "v0 = -INFINITY;" },
        { withFloat (inst (YdspIrOp::constF, 0), -infinity), { f64 }, "v0 = -(double) INFINITY;" },
    });
}

TEST_F (YdspCCodegenTests, IntegerConstantsAreOfTheWidthOfTheValue)
{
    auto truth = inst (YdspIrOp::constB, 0);
    truth.bvalue = true;

    expectCases ({
        { withInt (inst (YdspIrOp::constI, 0), 7), { i32 }, "v0 = 7;" },
        { withInt (inst (YdspIrOp::constI, 0), std::numeric_limits<int32>::min()), { i32 }, "v0 = INT32_MIN;" },
        { withInt (inst (YdspIrOp::constI, 0), 0x100000001), { i32 }, "v0 = 1;" },
        { withInt (inst (YdspIrOp::constI, 0), 5), { i64 }, "v0 = INT64_C (5);" },
        { withInt (inst (YdspIrOp::constI, 0), std::numeric_limits<int64>::min()), { i64 }, "v0 = INT64_MIN;" },
        { truth, { flag }, "v0 = 1;" },
        { inst (YdspIrOp::constB, 0), { flag }, "v0 = 0;" },
    });
}

TEST_F (YdspCCodegenTests, FloatArithmeticIsWrittenForTheWidthOfTheResult)
{
    expectCases ({
        { inst (YdspIrOp::addF, 2, 0, 1), { f32, f32, f32 }, "v2 = v0 + v1;" },
        { inst (YdspIrOp::subF, 2, 0, 1), { f32, f32, f32 }, "v2 = v0 - v1;" },
        { inst (YdspIrOp::mulF, 2, 0, 1), { f32, f32, f32 }, "v2 = v0 * v1;" },
        { inst (YdspIrOp::divF, 2, 0, 1), { f64, f64, f64 }, "v2 = v0 / v1;" },
        { inst (YdspIrOp::minF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_min_f32 (v0, v1);" },
        { inst (YdspIrOp::maxF, 2, 0, 1), { f64, f64, f64 }, "v2 = ydsp_max_f64 (v0, v1);" },
        { inst (YdspIrOp::negF, 1, 0), { f32, f32 }, "v1 = -v0;" },
        { inst (YdspIrOp::absF, 1, 0), { f32, f32 }, "v1 = fabsf (v0);" },
        { inst (YdspIrOp::absF, 1, 0), { f64, f64 }, "v1 = fabs (v0);" },
        { inst (YdspIrOp::sqrtF, 1, 0), { f32, f32 }, "v1 = sqrtf (v0);" },
        { inst (YdspIrOp::floorF, 1, 0), { f64, f64 }, "v1 = floor (v0);" },
        { inst (YdspIrOp::ceilF, 1, 0), { f32, f32 }, "v1 = ceilf (v0);" },
        { inst (YdspIrOp::rintF, 1, 0), { f32, f32 }, "v1 = rintf (v0);" },
        { inst (YdspIrOp::clampF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_min_f32 (v2, ydsp_max_f32 (v1, v0));" },
        { inst (YdspIrOp::lerpF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = (v1 - v0) * v2 + v0;" },
        { inst (YdspIrOp::fmaF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_fma_f32 (v0, v1, v2);" },
        { inst (YdspIrOp::fmsubF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_fmsub_f32 (v0, v1, v2);" },
    });
}

TEST_F (YdspCCodegenTests, IntegerArithmeticGoesThroughTheHelpersThatPinItsResult)
{
    expectCases ({
        { inst (YdspIrOp::addI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_add_i32 (v0, v1);" },
        { saturating (inst (YdspIrOp::subI, 2, 0, 1)), { i32, i32, i32 }, "v2 = ydsp_sub_sat_i32 (v0, v1);" },
        { inst (YdspIrOp::mulI, 2, 0, 1), { i64, i32, i64 }, "v2 = ydsp_mul_i64 (v0, (int64_t) v1);" },
        { inst (YdspIrOp::andI, 2, 0, 1), { i32, i32, i32 }, "v2 = v0 & v1;" },
        { inst (YdspIrOp::orI, 2, 0, 1), { i32, i32, i32 }, "v2 = v0 | v1;" },
        { inst (YdspIrOp::xorI, 2, 0, 1), { i32, i32, i32 }, "v2 = v0 ^ v1;" },
        { inst (YdspIrOp::andB, 2, 0, 1), { flag, flag, flag }, "v2 = v0 & v1;" },
        { inst (YdspIrOp::orB, 2, 0, 1), { flag, flag, flag }, "v2 = v0 | v1;" },
        { inst (YdspIrOp::shlI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_shl_i32 (v0, v1);" },
        { inst (YdspIrOp::shrI, 2, 0, 1), { i64, i32, i64 }, "v2 = ydsp_shr_i64 (v0, (int64_t) v1);" },
        { inst (YdspIrOp::negI, 1, 0), { i32, i32 }, "v1 = ydsp_neg_i32 (v0);" },
        { inst (YdspIrOp::absI, 1, 0), { i64, i64 }, "v1 = ydsp_abs_i64 (v0);" },
        { inst (YdspIrOp::divI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_div_i32 (v0, v1);" },
        { inst (YdspIrOp::modI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_mod_i32 (v0, v1);" },
        { inst (YdspIrOp::wrapI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_wrap_i32 (v0, v1);" },
        { withInt (inst (YdspIrOp::advanceWrapI, 1, 0), 64), { i32, i32 }, "v1 = ydsp_advance_wrap_i32 (v0, 64);" },
        { inst (YdspIrOp::minI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_min_i32 (v0, v1);" },
        { inst (YdspIrOp::maxI, 2, 0, 1), { i64, i64, i64 }, "v2 = ydsp_max_i64 (v0, v1);" },
        { inst (YdspIrOp::clampI, 3, 0, 1, 2), { i32, i32, i32, i32 }, "v3 = ydsp_min_i32 (ydsp_max_i32 (v0, v1), v2);" },
        { inst (YdspIrOp::signI, 1, 0), { i32, i32 }, "v1 = ydsp_sign_i32 (v0);" },
    });
}

TEST_F (YdspCCodegenTests, ComparisonsGiveAnInteger)
{
    expectCases ({
        { inst (YdspIrOp::eqF, 2, 0, 1), { f32, f32, flag }, "v2 = (int32_t) (v0 == v1);" },
        { inst (YdspIrOp::neF, 2, 0, 1), { f32, f32, flag }, "v2 = (int32_t) (v0 != v1);" },
        { inst (YdspIrOp::ltF, 2, 0, 1), { f32, f32, flag }, "v2 = (int32_t) (v0 < v1);" },
        { inst (YdspIrOp::leF, 2, 0, 1), { f32, f32, flag }, "v2 = (int32_t) (v0 <= v1);" },
        { inst (YdspIrOp::gtF, 2, 0, 1), { f32, f32, flag }, "v2 = (int32_t) (v0 > v1);" },
        { inst (YdspIrOp::geI, 2, 0, 1), { i32, i32, flag }, "v2 = (int32_t) (v0 >= v1);" },
        { inst (YdspIrOp::ltI, 2, 0, 1), { i64, i32, flag }, "v2 = (int32_t) (v0 < (int64_t) v1);" },
        { inst (YdspIrOp::ltUI, 2, 0, 1), { i32, i32, flag }, "v2 = (int32_t) ((uint32_t) v0 < (uint32_t) v1);" },
        { inst (YdspIrOp::ltUI, 2, 0, 1), { i64, i64, flag }, "v2 = (int32_t) ((uint64_t) v0 < (uint64_t) v1);" },
        { inst (YdspIrOp::notB, 1, 0), { flag, flag }, "v1 = v0 ^ 1;" },
    });
}

TEST_F (YdspCCodegenTests, ConversionsAndMovesCastToTheTypeOfTheResult)
{
    expectCases ({
        { inst (YdspIrOp::itof, 1, 0), { i32, f32 }, "v1 = (float) v0;" },
        { inst (YdspIrOp::itof, 1, 0), { i64, f64 }, "v1 = (double) v0;" },
        { inst (YdspIrOp::ftoi, 1, 0), { f32, i32 }, "v1 = ydsp_f32_to_i32 (v0);" },
        { inst (YdspIrOp::ftoi, 1, 0), { f64, i64 }, "v1 = ydsp_f64_to_i64 (v0);" },
        { bounded (inst (YdspIrOp::ftoi, 1, 0)), { f32, i32 }, "v1 = (int32_t) v0;" },
        { inst (YdspIrOp::extI, 1, 0), { i32, i64 }, "v1 = (int64_t) v0;" },
        { inst (YdspIrOp::truncI, 1, 0), { i64, i32 }, "v1 = (int32_t) (uint32_t) (uint64_t) v0;" },
        { inst (YdspIrOp::extF, 1, 0), { f32, f64 }, "v1 = (double) v0;" },
        { inst (YdspIrOp::truncF, 1, 0), { f64, f32 }, "v1 = (float) v0;" },
        { inst (YdspIrOp::bitcastFtoI, 1, 0), { f32, i32 }, "v1 = ydsp_f32_bits (v0);" },
        { inst (YdspIrOp::bitcastItoF, 1, 0), { i32, f32 }, "v1 = ydsp_f32_from_bits (v0);" },
        { inst (YdspIrOp::movF, 1, 0), { f32, f32 }, "v1 = v0;" },
        { inst (YdspIrOp::movF, 1, 0), { f32, f64 }, "v1 = (double) v0;" },
        { inst (YdspIrOp::movI, 1, 0), { i32, i64 }, "v1 = (int64_t) v0;" },
        { inst (YdspIrOp::movB, 1, 0), { flag, flag }, "v1 = v0;" },
        { inst (YdspIrOp::selectB, 3, 0, 1, 2), { flag, f32, f32, f32 }, "v3 = v0 ? v1 : v2;" },
        { inst (YdspIrOp::selectB, 3, 0, 1, 2), { flag, i32, i64, i64 }, "v3 = v0 ? (int64_t) v1 : v2;" },
        { inst (YdspIrOp::signF, 1, 0), { f32, f32 }, "v1 = ydsp_sign_f32 (v0);" },
        { inst (YdspIrOp::signF, 1, 0), { f64, f32 }, "v1 = (float) ydsp_sign_f64 (v0);" },
    });
}

TEST_F (YdspCCodegenTests, AMoveOfAValueToItselfIsLeftOut)
{
    EXPECT_EQ ("", body (function ({ f32 }, { inst (YdspIrOp::movF, 0, 0) })));
}

TEST_F (YdspCCodegenTests, FusesOnlySingleUseNonnegativeGuardsOnBoundedCasts)
{
    auto fn = function ({ f32, f32, flag, f32, i32, f32 },
                        { inst (YdspIrOp::constF, 1),
                          inst (YdspIrOp::geF, 2, 0, 1),
                          inst (YdspIrOp::selectB, 3, 2, 0, 1),
                          bounded (inst (YdspIrOp::ftoi, 4, 3)) });
    EXPECT_TRUE (hasStatement (compile (fn), "v4 = ydsp_nonnegative_f32_to_i32 (v0)"));
    auto& ops = fn.blocks.front().insts;
    ops.back().boundedFloatToInt = false;
    EXPECT_TRUE (hasStatement (compile (fn), "v4 = ydsp_f32_to_i32 (v3)"));
    ops.back().boundedFloatToInt = true;
    ops.push_back (inst (YdspIrOp::movF, 5, 3));
    EXPECT_TRUE (hasStatement (compile (fn), "v4 = (int32_t) v3"));
}

TEST_F (YdspCCodegenTests, PacksFourSingleUseGainsWithoutChangingSharedBroadcasts)
{
    auto fn = function (std::vector<YdspValueType> (9, f32), {}, { 1, 1, 1, 1, 4, 4, 4, 4, 4 });
    auto& ops = fn.blocks.front().insts;
    for (int i = 0; i < 4; ++i)
        ops.push_back (inst (YdspIrOp::vsplat, i + 4, i));
    for (int i = 0; i < 4; ++i)
        ops.push_back (inst (YdspIrOp::mulF, 8, 8, i + 4));

    const auto code = compile (fn);
    EXPECT_TRUE (hasStatement (code, "v4 = ydsp_f32x4_insert (v4, 3, v3)"));
    EXPECT_TRUE (hasStatement (code, "v8 = ydsp_f32x4_mul (v8, ydsp_f32x4_splat_lane (v4, 3))"));
    ops.push_back (inst (YdspIrOp::addF, 8, 8, 7));
    EXPECT_TRUE (hasStatement (compile (fn), "v7 = ydsp_f32x4_splat (v3)"));
}

TEST_F (YdspCCodegenTests, WidenedValuesAreFourLanesOfTheSupport)
{
    const std::vector<int> two { 4, 4 };
    const std::vector<int> three { 4, 4, 4 };
    const std::vector<int> four { 4, 4, 4, 4 };

    expectCases ({
        { inst (YdspIrOp::addF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_add (v0, v1);", three },
        { inst (YdspIrOp::subF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_sub (v0, v1);", three },
        { inst (YdspIrOp::mulF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_mul (v0, v1);", three },
        { inst (YdspIrOp::divF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_div (v0, v1);", three },
        { inst (YdspIrOp::minF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_min (v0, v1);", three },
        { inst (YdspIrOp::maxF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_max (v0, v1);", three },
        { inst (YdspIrOp::negF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_neg (v0);", two },
        { inst (YdspIrOp::absF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_abs (v0);", two },
        { inst (YdspIrOp::sqrtF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_sqrt (v0);", two },
        { inst (YdspIrOp::floorF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_floor (v0);", two },
        { inst (YdspIrOp::ceilF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_ceil (v0);", two },
        { inst (YdspIrOp::rintF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_rint (v0);", two },
        { inst (YdspIrOp::clampF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_f32x4_min (v2, ydsp_f32x4_max (v1, v0));", four },
        { inst (YdspIrOp::lerpF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_f32x4_add (ydsp_f32x4_mul (ydsp_f32x4_sub (v1, v0), v2), v0);", four },
        { inst (YdspIrOp::fmaF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_f32x4_fma (v0, v1, v2);", four },
        { inst (YdspIrOp::fmsubF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_f32x4_fmsub (v0, v1, v2);", four },

        { inst (YdspIrOp::addI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_i32x4_add (v0, v1);", three },
        { saturating (inst (YdspIrOp::mulI, 2, 0, 1)), { i32, i32, i32 }, "v2 = ydsp_i32x4_mul_sat (v0, v1);", three },
        { inst (YdspIrOp::andI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_i32x4_and (v0, v1);", three },
        { inst (YdspIrOp::orB, 2, 0, 1), { flag, flag, flag }, "v2 = ydsp_i32x4_or (v0, v1);", three },
        { inst (YdspIrOp::xorI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_i32x4_xor (v0, v1);", three },
        { inst (YdspIrOp::shlI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_i32x4_shl_lanes (v0, v1);", three },
        { inst (YdspIrOp::shrI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_i32x4_shr (v0, v1);", { 4, 1, 4 } },
        { inst (YdspIrOp::negI, 1, 0), { i32, i32 }, "v1 = ydsp_i32x4_neg (v0);", two },
        { inst (YdspIrOp::absI, 1, 0), { i32, i32 }, "v1 = ydsp_i32x4_abs (v0);", two },
        { inst (YdspIrOp::minI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_i32x4_min (v0, v1);", three },
        { inst (YdspIrOp::maxI, 2, 0, 1), { i32, i32, i32 }, "v2 = ydsp_i32x4_max (v0, v1);", three },
        { inst (YdspIrOp::clampI, 3, 0, 1, 2), { i32, i32, i32, i32 }, "v3 = ydsp_i32x4_min (ydsp_i32x4_max (v0, v1), v2);", four },

        { inst (YdspIrOp::eqF, 2, 0, 1), { f32, f32, flag }, "v2 = ydsp_f32x4_eq (v0, v1);", three },
        { inst (YdspIrOp::neF, 2, 0, 1), { f32, f32, flag }, "v2 = ydsp_f32x4_ne (v0, v1);", three },
        { inst (YdspIrOp::ltF, 2, 0, 1), { f32, f32, flag }, "v2 = ydsp_f32x4_lt (v0, v1);", three },
        { inst (YdspIrOp::leF, 2, 0, 1), { f32, f32, flag }, "v2 = ydsp_f32x4_le (v0, v1);", three },
        { inst (YdspIrOp::gtF, 2, 0, 1), { f32, f32, flag }, "v2 = ydsp_f32x4_gt (v0, v1);", three },
        { inst (YdspIrOp::geF, 2, 0, 1), { f32, f32, flag }, "v2 = ydsp_f32x4_ge (v0, v1);", three },
        { inst (YdspIrOp::eqI, 2, 0, 1), { i32, i32, flag }, "v2 = ydsp_i32x4_eq (v0, v1);", three },
        { inst (YdspIrOp::geI, 2, 0, 1), { i32, i32, flag }, "v2 = ydsp_i32x4_ge (v0, v1);", three },
        { inst (YdspIrOp::ltUI, 2, 0, 1), { i32, i32, flag }, "v2 = ydsp_i32x4_ltu (v0, v1);", three },
        { inst (YdspIrOp::notB, 1, 0), { flag, flag }, "v1 = ydsp_i32x4_not (v0);", two },

        { inst (YdspIrOp::itof, 1, 0), { i32, f32 }, "v1 = ydsp_f32x4_from_i32x4 (v0);", two },
        { inst (YdspIrOp::ftoi, 1, 0), { f32, i32 }, "v1 = ydsp_i32x4_from_f32x4 (v0);", two },
        { bounded (inst (YdspIrOp::ftoi, 1, 0)), { f32, i32 }, "v1 = ydsp_i32x4_from_f32x4_bounded (v0);", two },
        { inst (YdspIrOp::bitcastFtoI, 1, 0), { f32, i32 }, "v1 = ydsp_i32x4_cast_f32x4 (v0);", two },
        { inst (YdspIrOp::bitcastItoF, 1, 0), { i32, f32 }, "v1 = ydsp_f32x4_cast_i32x4 (v0);", two },
        { inst (YdspIrOp::movF, 1, 0), { f32, f32 }, "v1 = v0;", two },
        { inst (YdspIrOp::selectB, 3, 0, 1, 2), { flag, f32, f32, f32 }, "v3 = ydsp_f32x4_select (v0, v1, v2);", four },
        { inst (YdspIrOp::selectB, 3, 0, 1, 2), { flag, i32, i32, i32 }, "v3 = ydsp_i32x4_select (v0, v1, v2);", four },
    });
}

TEST_F (YdspCCodegenTests, LanesAreMovedByTheSupport)
{
    expectCases ({
        { inst (YdspIrOp::vsplat, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_splat (v0);", { 1, 4 } },
        { inst (YdspIrOp::vsplat, 1, 0), { f64, f32 }, "v1 = ydsp_f32x4_splat ((float) v0);", { 1, 4 } },
        { inst (YdspIrOp::vsplat, 1, 0), { i32, i32 }, "v1 = ydsp_i32x4_splat (v0);", { 1, 4 } },
        { inst (YdspIrOp::vrampF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_ramp (v0);", { 1, 4 } },
        { inst (YdspIrOp::vreduceAddF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_reduce_add (v0);", { 4, 1 } },
        { inst (YdspIrOp::vextractF, 1, 0, -1, -1, 2), { f32, f32 }, "v1 = ydsp_f32x4_extract (v0, 2);", { 4, 1 } },
        { inst (YdspIrOp::vinsertF, 2, 0, 1, -1, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_insert (v0, 1, v1);", { 4, 1, 4 } },
        { inst (YdspIrOp::vinsertF, 2, -1, 1, -1, 3), { f32, f32, f32 }, "v2 = ydsp_f32x4_insert (ydsp_f32x4_zero(), 3, v1);", { 1, 1, 4 } },
        { inst (YdspIrOp::vslideF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_slide (v0, v1);", { 4, 4, 4 } },
        { inst (YdspIrOp::vdeinterleaveF, 2, 0, 1, -1, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_deinterleave (v0, v1, 1);", { 4, 4, 4 } },
        { inst (YdspIrOp::vinterleaveF, 2, 0, 1, -1, 0), { f32, f32, f32 }, "v2 = ydsp_f32x4_interleave (v0, v1, 0);", { 4, 4, 4 } },
    });
}

TEST_F (YdspCCodegenTests, StrictFloat32MathIsEvaluatedInFloat64)
{
    expectCases ({
        { inst (YdspIrOp::sinF, 1, 0), { f32, f32 }, "v1 = (float) sin ((double) v0);" },
        { inst (YdspIrOp::roundF, 1, 0), { f32, f32 }, "v1 = (float) round ((double) v0);" },
        { inst (YdspIrOp::expF, 1, 0), { f32, f32 }, "v1 = (float) exp ((double) v0);" },
        { inst (YdspIrOp::powF, 2, 0, 1), { f32, f32, f32 }, "v2 = (float) pow ((double) v0, (double) v1);" },
        { inst (YdspIrOp::fmodF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_fmod_f32 (v0, v1, 0);" },
    });
}

TEST_F (YdspCCodegenTests, FastFloat32MathCallsTheFloat32Functions)
{
    expectCases ({
                     { inst (YdspIrOp::cosF, 1, 0), { f32, f32 }, "v1 = cosf (v0);" },
                     { inst (YdspIrOp::expF, 1, 0), { f32, f32 }, "v1 = ydsp_exp_fast_f32 (v0);" },
                     { inst (YdspIrOp::expF, 1, 0), { f64, f64 }, "v1 = exp (v0);" },
                     { inst (YdspIrOp::atan2F, 2, 0, 1), { f32, f32, f32 }, "v2 = atan2f (v0, v1);" },
                     { inst (YdspIrOp::fmodF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_fmod_f32 (v0, v1, 1);" },
                     { inst (YdspIrOp::copysignF, 2, 0, 1), { f32, f32, f32 }, "v2 = copysignf (v0, v1);" },
                 },
                 true);
}

TEST_F (YdspCCodegenTests, Float64MathCallsTheCLibrary)
{
    struct Function
    {
        YdspIrOp op;
        const char* name;
        bool isBinary;
    };

    const Function functions[] = {
        { YdspIrOp::sinF, "sin", false },
        { YdspIrOp::cosF, "cos", false },
        { YdspIrOp::tanF, "tan", false },
        { YdspIrOp::asinF, "asin", false },
        { YdspIrOp::acosF, "acos", false },
        { YdspIrOp::atanF, "atan", false },
        { YdspIrOp::sinhF, "sinh", false },
        { YdspIrOp::coshF, "cosh", false },
        { YdspIrOp::tanhF, "tanh", false },
        { YdspIrOp::asinhF, "asinh", false },
        { YdspIrOp::acoshF, "acosh", false },
        { YdspIrOp::atanhF, "atanh", false },
        { YdspIrOp::expF, "exp", false },
        { YdspIrOp::logF, "log", false },
        { YdspIrOp::log10F, "log10", false },
        { YdspIrOp::roundF, "round", false },
        { YdspIrOp::powF, "pow", true },
        { YdspIrOp::atan2F, "atan2", true },
        { YdspIrOp::fmodF, "fmod", true },
        { YdspIrOp::copysignF, "copysign", true },
    };

    for (const auto& entry : functions)
    {
        if (entry.isBinary)
            EXPECT_EQ ("v2 = " + String (entry.name) + " (v0, v1);", body (Case { inst (entry.op, 2, 0, 1), { f64, f64, f64 }, "", {} }));
        else
            EXPECT_EQ ("v1 = " + String (entry.name) + " (v0);", body (Case { inst (entry.op, 1, 0), { f64, f64 }, "", {} }));
    }
}

TEST_F (YdspCCodegenTests, WidenedMathCallsTheLanesOfSleefAtTheAccuracyOfTheMathPolicy)
{
    const std::vector<int> two { 4, 4 };
    const std::vector<int> three { 4, 4, 4 };

    expectCases ({
        { inst (YdspIrOp::sinF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_sin_u10 (v0);", two },
        { inst (YdspIrOp::powF, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_pow_u10 (v0, v1);", three },
    });

    expectCases ({
                     { inst (YdspIrOp::sinF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_sin_u35 (v0);", two },
                     { inst (YdspIrOp::expF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x4_exp_u10 (v0);", two },
                     { inst (YdspIrOp::atan2F, 2, 0, 1), { f32, f32, f32 }, "v2 = ydsp_f32x4_atan2_u35 (v0, v1);", three },
                 },
                 true);
}

TEST_F (YdspCCodegenTests, ParametersAndMetersAreReachedAtTheirByteOffsets)
{
    auto fn = function ({ f64, f32, i32 },
                        {
                            inst (YdspIrOp::loadParam, 0, 1),
                            inst (YdspIrOp::storeParam, -1, 1, -1, -1, 0),
                            inst (YdspIrOp::loadParamOut, 2, 0),
                            inst (YdspIrOp::storeParamOut, -1, 1, -1, -1, 1),
                        });
    fn.paramTypes = { f32, f64 };
    fn.paramOutTypes = { i32, f32 };

    const auto code = compile (fn);

    EXPECT_TRUE (hasStatement (code, "uint8_t* const params = (uint8_t*) ctx->params")) << code;
    EXPECT_TRUE (hasStatement (code, "uint8_t* const paramOut = (uint8_t*) ctx->paramOut")) << code;
    EXPECT_TRUE (hasStatement (code, "v0 = ydsp_load_f64 (params + 4)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_store_f32 (params + 0, v1)")) << code;
    EXPECT_TRUE (hasStatement (code, "v2 = ydsp_load_i32 (paramOut + 0)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_store_f32 (paramOut + 4, v1)")) << code;
}

TEST_F (YdspCCodegenTests, StateScalarsAreReachedInTheRegionOfTheirType)
{
    auto fn = function ({ f32, i32, f64, i64 },
                        {
                            inst (YdspIrOp::loadStateF, 0, 1),
                            inst (YdspIrOp::loadStateI, 1, 0),
                            inst (YdspIrOp::loadStateF, 2, 0),
                            inst (YdspIrOp::storeStateI, -1, 3, -1, -1, 0),
                            inst (YdspIrOp::storeStateF, -1, 0, -1, -1, 0),
                        });
    fn.float32Scalars = 2;
    fn.int32Scalars = 1;
    fn.float64Scalars = 1;
    fn.int64Scalars = 1;

    const auto code = compile (fn);

    EXPECT_TRUE (hasStatement (code, "uint8_t* YDSP_KERNEL_RESTRICT const state = (uint8_t*) ctx->state")) << code;
    EXPECT_TRUE (hasStatement (code, "v0 = ydsp_load_f32 (state + (4))")) << code;
    EXPECT_TRUE (hasStatement (code, "v1 = ydsp_load_i32 (state + (8))")) << code;
    EXPECT_TRUE (hasStatement (code, "v2 = ydsp_load_f64 (state + (12))")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_store_i64 (state + (20), v3)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_store_f32 (state + (0), v0)")) << code;
}

TEST_F (YdspCCodegenTests, StateArraysAreReachedInTheAlignedRegionOfTheirType)
{
    auto fn = function ({ i32, f32, i32, f64 },
                        {
                            inst (YdspIrOp::loadStateArrayF, 1, 0, -1, -1, 2),
                            inst (YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 3),
                            inst (YdspIrOp::loadStateArrayI, 2, 0, -1, -1, 1),
                            inst (YdspIrOp::storeStateArrayI, -1, 0, 2, -1, 0),
                            inst (YdspIrOp::loadStateArrayF, 3, 0, -1, -1, 1),
                        });
    fn.float32ArrayElements = 4;
    fn.int32ArrayElements = 8;
    fn.float64ArrayElements = 2;

    const auto code = compile (fn);

    EXPECT_TRUE (hasStatement (code, "uint8_t* YDSP_KERNEL_RESTRICT const arrays = (uint8_t*) ctx->stateArrays")) << code;
    EXPECT_TRUE (hasStatement (code, "v1 = *((const float*) (arrays + (8)) + (ptrdiff_t) v0)")) << code;
    EXPECT_TRUE (hasStatement (code, "*((float*) (arrays + (12)) + (ptrdiff_t) v0) = v1")) << code;
    EXPECT_TRUE (hasStatement (code, "v2 = *((const int32_t*) (arrays + (68)) + (ptrdiff_t) v0)")) << code;
    EXPECT_TRUE (hasStatement (code, "*((int32_t*) (arrays + (64)) + (ptrdiff_t) v0) = v2")) << code;
    EXPECT_TRUE (hasStatement (code, "v3 = *((const double*) (arrays + (136)) + (ptrdiff_t) v0)")) << code;
}

TEST_F (YdspCCodegenTests, AnIndexThatReachesManyStateArraysGoesFirst)
{
    for (const int numArrays : { 15, 16 })
    {
        std::vector<YdspValueType> types { i32 };
        std::vector<YdspIrInst> loads;

        for (int i = 0; i < numArrays; ++i)
        {
            types.push_back (f32);
            loads.push_back (inst (YdspIrOp::loadStateArrayF, i + 1, 0, -1, -1, 4 * i));
        }

        const auto code = compile (function (types, loads));

        EXPECT_EQ (numArrays < 16, hasStatement (code, "v2 = *((const float*) (arrays + (16)) + (ptrdiff_t) v0)")) << code;
        EXPECT_EQ (numArrays >= 16, hasStatement (code, "v2 = *((const float*) (arrays + 4 * (ptrdiff_t) v0 + (16)))")) << code;
    }
}

TEST_F (YdspCCodegenTests, WidenedStateArraysAreLoadedAndStoredFourLanesAtOnce)
{
    const auto code = compile (function ({ i32, f32, i32 },
                                         {
                                             inst (YdspIrOp::loadStateArrayF, 1, 0, -1, -1, 0),
                                             inst (YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 4),
                                             inst (YdspIrOp::loadStateArrayI, 2, 0, -1, -1, 0),
                                             inst (YdspIrOp::storeStateArrayI, -1, 0, 2, -1, 0),
                                         },
                                         { 1, 4, 4 }));

    EXPECT_TRUE (hasStatement (code, "int32_t v0 = 0")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_f32x4 v1 = ydsp_f32x4_zero()")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_i32x4 v2 = ydsp_i32x4_splat (0)")) << code;
    EXPECT_TRUE (hasStatement (code, "v1 = ydsp_f32x4_load (((const float*) (arrays + (0)) + (ptrdiff_t) v0))")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_f32x4_store (((float*) (arrays + (16)) + (ptrdiff_t) v0), v1)")) << code;
    EXPECT_TRUE (hasStatement (code, "v2 = ydsp_i32x4_load (((const int32_t*) (arrays + (0)) + (ptrdiff_t) v0))")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_i32x4_store (((int32_t*) (arrays + (0)) + (ptrdiff_t) v0), v2)")) << code;
}

TEST_F (YdspCCodegenTests, StreamsAreTypedPointersOfTheContext)
{
    auto fn = function ({ i32, f32, f32, f32, i64, i64 },
                        {
                            inst (YdspIrOp::loadInput, 1, 0, -1, -1, 0),
                            inst (YdspIrOp::loadInput, 2, 0, -1, -1, 1),
                            inst (YdspIrOp::loadOutput, 3, 0, -1, -1, 0),
                            inst (YdspIrOp::storeOutput, -1, 0, 1, -1, 1),
                            inst (YdspIrOp::loadInputAddress, 4, -1, -1, -1, 0),
                            inst (YdspIrOp::loadOutputAddress, 5, -1, -1, -1, 1),
                        });
    fn.inputTypes = { f32, f64 };

    const auto code = compile (fn);

    EXPECT_TRUE (hasStatement (code, "const float* const in0 = (const float*) ctx->inputs[0]")) << code;
    EXPECT_TRUE (hasStatement (code, "const double* const in1 = (const double*) ctx->inputs[1]")) << code;
    EXPECT_TRUE (hasStatement (code, "float* const out0 = (float*) ctx->outputs[0]")) << code;
    EXPECT_TRUE (hasStatement (code, "float* const out1 = (float*) ctx->outputs[1]")) << code;
    EXPECT_TRUE (hasStatement (code, "v1 = *(in0 + (ptrdiff_t) v0)")) << code;

    // A stream read as another type than the one it is declared with is cast where it is read
    EXPECT_TRUE (hasStatement (code, "v2 = *(((const float*) in1) + (ptrdiff_t) v0)")) << code;
    EXPECT_TRUE (hasStatement (code, "v3 = *(out0 + (ptrdiff_t) v0)")) << code;
    EXPECT_TRUE (hasStatement (code, "*(out1 + (ptrdiff_t) v0) = v1")) << code;
    EXPECT_TRUE (hasStatement (code, "v4 = (int64_t) (uintptr_t) in0")) << code;
    EXPECT_TRUE (hasStatement (code, "v5 = (int64_t) (uintptr_t) out1")) << code;
}

TEST_F (YdspCCodegenTests, WidenedStreamsAreLoadedAndStoredFourLanesAtOnce)
{
    const auto code = compile (function ({ i32, f32 },
                                         {
                                             inst (YdspIrOp::loadInput, 1, 0, -1, -1, 0),
                                             inst (YdspIrOp::storeOutput, -1, 0, 1, -1, 0),
                                         },
                                         { 1, 4 }));

    EXPECT_TRUE (hasStatement (code, "v1 = ydsp_f32x4_load ((in0 + (ptrdiff_t) v0))")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_f32x4_store ((out0 + (ptrdiff_t) v0), v1)")) << code;
}

TEST_F (YdspCCodegenTests, TheBlockSizeAndTheSampleRateAreReadOnce)
{
    const auto code = compile (function ({ i32, f32, f64 },
                                         {
                                             inst (YdspIrOp::loadBlockSize, 0),
                                             inst (YdspIrOp::loadSampleRate, 1),
                                             inst (YdspIrOp::loadSampleRate, 2),
                                         }));

    EXPECT_TRUE (hasStatement (code, "const int32_t numSamples = ctx->numSamples")) << code;
    EXPECT_TRUE (hasStatement (code, "const float sampleRate = ctx->sampleRate")) << code;
    EXPECT_TRUE (hasStatement (code, "v0 = numSamples")) << code;
    EXPECT_TRUE (hasStatement (code, "v1 = sampleRate")) << code;
    EXPECT_TRUE (hasStatement (code, "v2 = (double) sampleRate")) << code;
}

TEST_F (YdspCCodegenTests, ValuesAreDeclaredWithTheStorageOfTheirType)
{
    const auto code = compile (function ({ f32, f64, i32, i64, flag },
                                         {
                                             inst (YdspIrOp::extF, 1, 0),
                                             inst (YdspIrOp::extI, 3, 2),
                                             inst (YdspIrOp::constB, 4),
                                         }));

    EXPECT_TRUE (hasStatement (code, "float v0 = 0")) << code;
    EXPECT_TRUE (hasStatement (code, "double v1 = 0")) << code;
    EXPECT_TRUE (hasStatement (code, "int32_t v2 = 0")) << code;
    EXPECT_TRUE (hasStatement (code, "int64_t v3 = 0")) << code;
    EXPECT_TRUE (hasStatement (code, "int32_t v4 = 0")) << code;
}

TEST_F (YdspCCodegenTests, EventHandlersReadTheirPayloadAndStageOutputEvents)
{
    auto fn = function ({ f32, i32, f64, i64 },
                        {
                            inst (YdspIrOp::loadEventFieldF, 0, -1, -1, -1, eventField (offsetof (YdspEventContext, velocity))),
                            inst (YdspIrOp::loadEventFieldI, 1, -1, -1, -1, eventField (offsetof (YdspEventContext, channel))),
                            inst (YdspIrOp::storeEventFieldF, -1, 0, -1, -1, eventField (offsetof (YdspEventContext, pitch))),
                            inst (YdspIrOp::storeEventFieldF, -1, 2, -1, -1, eventField (offsetof (YdspEventContext, value))),
                            inst (YdspIrOp::storeEventFieldI, -1, 1, -1, -1, eventField (offsetof (YdspEventContext, index))),
                            withInt (inst (YdspIrOp::emitEvent, -1, 1, -1, -1, 2), 3),
                            withInt (inst (YdspIrOp::emitEvent, -1, 3, -1, -1, 0), 1),
                        });
    fn.isEventHandler = true;

    const auto code = compile (fn);

    EXPECT_TRUE (hasStatement (code, "YdspEventContext* const ctx = (YdspEventContext*) context")) << code;
    EXPECT_TRUE (hasStatement (code, "void* const outputEvents = ctx->outputEvents")) << code;
    EXPECT_TRUE (hasStatement (code, "v0 = ydsp_load_f32 (&ctx->velocity)")) << code;
    EXPECT_TRUE (hasStatement (code, "v1 = ydsp_load_i32 (&ctx->channel)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_store_f32 (&((YdspEventContext*) outputEvents)->pitch, v0)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_store_f32 (&((YdspEventContext*) outputEvents)->value, (float) v2)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydsp_store_i32 (&((YdspEventContext*) outputEvents)->index, v1)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydspCommitOutputEvent (outputEvents, INT64_C (3), v1, 2)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydspCommitOutputEvent (outputEvents, INT64_C (1), (int32_t) v3, 0)")) << code;
}

TEST_F (YdspCCodegenTests, TracesAreStagedAndCommittedToTheTraceQueue)
{
    const auto code = compile (function ({ f32, i32 },
                                         {
                                             inst (YdspIrOp::traceFloat, -1, 0, -1, -1, 6),
                                             inst (YdspIrOp::traceInt, -1, 1, -1, -1, 5),
                                             inst (YdspIrOp::traceCommit, -1, -1, -1, -1, 5),
                                         }));

    EXPECT_TRUE (hasStatement (code, "void* const traceQueue = ctx->traceQueue")) << code;
    EXPECT_TRUE (hasStatement (code, "ydspTraceFloat (traceQueue, 6, (double) v0)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydspTraceInt (traceQueue, 5, (int64_t) v1)")) << code;
    EXPECT_TRUE (hasStatement (code, "ydspTraceCommit (traceQueue, 5)")) << code;
}

TEST_F (YdspCCodegenTests, BlocksAreLabelsAndBranchesAreGotos)
{
    auto fn = function ({ flag, i32 }, {});
    fn.blocks.resize (3);

    auto truth = inst (YdspIrOp::constB, 0);
    truth.bvalue = true;

    // Jumps over the next block when the condition holds, and falls into it otherwise
    fn.blocks[0].insts = { truth };
    fn.blocks[0].term = YdspIrTerm::branchIf;
    fn.blocks[0].termCond = 0;
    fn.blocks[0].termTarget = 2;
    fn.blocks[0].termTarget2 = 1;

    // Leaves the function: no block follows the last one
    fn.blocks[1].insts = { withInt (inst (YdspIrOp::constI, 1), 1) };
    fn.blocks[1].term = YdspIrTerm::branch;
    fn.blocks[1].termTarget = 3;

    // Neither target is the next block
    fn.blocks[2].insts = { withInt (inst (YdspIrOp::constI, 1), 2) };
    fn.blocks[2].term = YdspIrTerm::branchIf;
    fn.blocks[2].termCond = 0;
    fn.blocks[2].termTarget = 0;
    fn.blocks[2].termTarget2 = 1;

    EXPECT_TRUE (compile (fn).endsWith ("L0: ;\n"
                                        "    v0 = 1;\n"
                                        "    if (v0) goto L2;\n"
                                        "L1: ;\n"
                                        "    v1 = 1;\n"
                                        "    goto Lexit;\n"
                                        "L2: ;\n"
                                        "    v1 = 2;\n"
                                        "    if (v0) goto L0;\n"
                                        "    goto L1;\n"
                                        "Lexit: ;\n"
                                        "}\n"))
        << compile (fn);
}

TEST_F (YdspCCodegenTests, EightLaneKernelsKeepNarrowValuesAndScalarTails)
{
    auto fn = function ({ i32, f32, i32, f32, f32, f32, f32 },
                        {
                            inst (YdspIrOp::loadInput, 1, 0, -1, -1, 0),
                            inst (YdspIrOp::ftoi, 2, 1),
                            inst (YdspIrOp::storeStateArrayI, -1, 0, 2, -1, 0),
                            inst (YdspIrOp::sinF, 3, 1),
                            inst (YdspIrOp::storeOutput, -1, 0, 3, -1, 0),
                            inst (YdspIrOp::vextractF, 4, 3, -1, -1, 7),
                            inst (YdspIrOp::vsplat, 5, 4),
                            inst (YdspIrOp::loadInput, 6, 0, -1, -1, 0),
                            inst (YdspIrOp::storeOutput, -1, 0, 6, -1, 0),
                        },
                        { 1, 8, 8, 8, 1, 4, 1 });
    fn.vectorized = true;
    fn.vectorWidth = 8;
    fn.fastMath = false;
    const auto code = compile (fn);

    EXPECT_TRUE (hasStatement (code, "ydsp_f32x8 v1 = ydsp_f32x8_zero()"));
    EXPECT_TRUE (hasStatement (code, "v1 = ydsp_f32x8_load ((in0 + (ptrdiff_t) v0))"));
    EXPECT_TRUE (hasStatement (code, "v2 = ydsp_i32x8_from_f32x8 (v1)"));
    EXPECT_TRUE (hasStatement (code, "ydsp_i32x8_store (((int32_t*) (arrays + (0)) + (ptrdiff_t) v0), v2)"));
    EXPECT_TRUE (hasStatement (code, "v3 = ydsp_f32x8_sin_u10 (v1)"));
    EXPECT_TRUE (hasStatement (code, "ydsp_f32x8_store ((out0 + (ptrdiff_t) v0), v3)"));
    EXPECT_TRUE (hasStatement (code, "v4 = ydsp_f32x8_extract (v3, 7)"));
    EXPECT_TRUE (hasStatement (code, "v5 = ydsp_f32x4_splat (v4)"));
    EXPECT_TRUE (hasStatement (code, "v6 = *(in0 + (ptrdiff_t) v0)"));
    EXPECT_TRUE (hasStatement (code, "*(out0 + (ptrdiff_t) v0) = v6"));
}

TEST_F (YdspCCodegenTests, EightLaneVoiceOperationsUseTheWidthOfTheVector)
{
    expectCases ({
        { inst (YdspIrOp::vinsertF, 1, -1, 0, -1, 7), { f32, f32 }, "v1 = ydsp_f32x8_insert (ydsp_f32x8_zero(), 7, v0);", { 1, 8 } },
        { inst (YdspIrOp::vinterleaveF, 2, 0, 1, -1, 1), { f32, f32, f32 }, "v2 = ydsp_f32x8_interleave (v0, v1, 1);", { 8, 8, 8 } },
        { inst (YdspIrOp::fmaF, 3, 0, 1, 2), { f32, f32, f32, f32 }, "v3 = ydsp_f32x8_fma (v0, v1, v2);", { 8, 8, 8, 8 } },
        { inst (YdspIrOp::geF, 2, 0, 1), { f32, f32, flag }, "v2 = ydsp_f32x8_ge (v0, v1);", { 8, 8, 8 } },
        { inst (YdspIrOp::selectB, 3, 0, 1, 2), { flag, f32, f32, f32 }, "v3 = ydsp_f32x8_select (v0, v1, v2);", { 8, 8, 8, 8 } },
        { inst (YdspIrOp::vreduceAddF, 1, 0), { f32, f32 }, "v1 = ydsp_f32x8_reduce_add (v0);", { 8, 1 } },
    });
}

TEST_F (YdspCCodegenTests, ReportsUnsupportedLaneCounts)
{
    auto fn = function ({ f32 }, { inst (YdspIrOp::constF, 0) });
    fn.vectorized = true;
    fn.vectorWidth = 16;

    EXPECT_EQ ("C codegen: unsupported vector width 16 (kernel 'kernel')", failure (fn));
    EXPECT_EQ ("C codegen: unsupported vector width 6 (kernel 'kernel')",
               failure (function ({ f32, f32 }, { inst (YdspIrOp::vsplat, 1, 0) }, { 1, 6 })));
}

TEST_F (YdspCCodegenTests, ReportsWhatAKernelCanNotReach)
{
    EXPECT_EQ ("C codegen: a 64-bit value has lanes (kernel 'kernel')",
               failure (function ({ f64, f64 }, { inst (YdspIrOp::movF, 1, 0) }, { 4, 4 })));

    EXPECT_EQ ("C codegen: a stream is addressed before the first one (kernel 'kernel')",
               failure (function ({ i32, f32 }, { inst (YdspIrOp::loadInput, 1, 0, -1, -1, -1) })));

    EXPECT_EQ ("C codegen: a parameter is addressed outside those of the processor (kernel 'kernel')",
               failure (function ({ f32 }, { inst (YdspIrOp::loadParam, 0, 3) })));

    EXPECT_EQ ("C codegen: a meter is addressed outside those of the processor (kernel 'kernel')",
               failure (function ({ f32 }, { inst (YdspIrOp::storeParamOut, -1, 0, -1, -1, -1) })));

    EXPECT_EQ ("C codegen: an event field is read outside the payload of a handler (kernel 'kernel')",
               failure (function ({ f32 }, { inst (YdspIrOp::loadEventFieldF, 0, -1, -1, -1, eventField (offsetof (YdspEventContext, pitch))) })));

    EXPECT_EQ ("C codegen: an event field is written outside the payload of an event (kernel 'kernel')",
               failure (function ({ i32 }, { inst (YdspIrOp::storeEventFieldI, -1, 0, -1, -1, 1) })));

    auto handler = function ({ i32 }, { inst (YdspIrOp::loadBlockSize, 0) });
    handler.isEventHandler = true;
    EXPECT_EQ ("C codegen: an event handler reaches a stream, a meter or the block size (kernel 'kernel')", failure (handler));

    auto misreadingHandler = function ({ f32 }, { inst (YdspIrOp::loadEventFieldF, 0, -1, -1, -1, 1) });
    misreadingHandler.isEventHandler = true;
    EXPECT_EQ ("C codegen: an event field is read outside the payload of a handler (kernel 'kernel')", failure (misreadingHandler));
}

TEST_F (YdspCCodegenTests, ReportsAnInstructionWithoutACForm)
{
    EXPECT_EQ ("C codegen: an instruction has no C form (kernel 'kernel')",
               failure (function ({ f32 }, { inst (YdspIrOp::phi, 0), inst (YdspIrOp::phi, 0) })));

    EXPECT_EQ ("C codegen: a fused multiply-add is not float32 (kernel 'kernel')",
               failure (function ({ f64, f64, f64, f64 }, { inst (YdspIrOp::fmaF, 3, 0, 1, 2) })));

    EXPECT_EQ ("C codegen: round() has lanes (kernel 'kernel')",
               failure (function ({ f32, f32 }, { inst (YdspIrOp::roundF, 1, 0) }, { 4, 4 })));

    EXPECT_EQ ("C codegen: copysign() has lanes (kernel 'kernel')",
               failure (function ({ f32, f32, f32 }, { inst (YdspIrOp::copysignF, 2, 0, 1) }, { 4, 4, 4 })));

    EXPECT_EQ ("C codegen: a lane is addressed outside the value (kernel 'kernel')",
               failure (function ({ f32, f32 }, { inst (YdspIrOp::vextractF, 1, 0, -1, -1, 4) }, { 4, 1 })));
    EXPECT_EQ ("C codegen: a lane is addressed outside the value (kernel 'kernel')",
               failure (function ({ f32, f32 }, { inst (YdspIrOp::vinsertF, 1, -1, 0, -1, 8) }, { 1, 8 })));
}
