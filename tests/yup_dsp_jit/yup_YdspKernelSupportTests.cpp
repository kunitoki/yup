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

// What generated kernels are written with: C, called here as the kernels call it
#include <yup_dsp_jit/backend/yup_YdspKernelSupport.h>

#include <gtest/gtest.h>

using namespace yup;

class YdspKernelSupportTests : public ::testing::Test
{
protected:
    static constexpr int32_t minInt32 = std::numeric_limits<int32_t>::min();
    static constexpr int32_t maxInt32 = std::numeric_limits<int32_t>::max();
    static constexpr int64_t minInt64 = std::numeric_limits<int64_t>::min();
    static constexpr int64_t maxInt64 = std::numeric_limits<int64_t>::max();

    static ydsp_f32x4 floats (float a, float b, float c, float d)
    {
        const float lanes[4] = { a, b, c, d };
        return ydsp_f32x4_load (lanes);
    }

    static ydsp_i32x4 ints (int32_t a, int32_t b, int32_t c, int32_t d)
    {
        const int32_t lanes[4] = { a, b, c, d };
        return ydsp_i32x4_load (lanes);
    }

    // Two names, not one overloaded: WebAssembly has a single type for the lanes of floats and of integers
    static std::array<float, 4> floatLanesOf (ydsp_f32x4 value)
    {
        std::array<float, 4> lanes {};
        ydsp_f32x4_store (lanes.data(), value);
        return lanes;
    }

    // Keep v128 inside Wasm: the caller's Random destructor can require a JS exception trampoline in Debug.
    static std::array<float, 4> fusedLanes (const float* a, const float* b, const float* c)
    {
        return floatLanesOf (ydsp_f32x4_fma (ydsp_f32x4_load (a), ydsp_f32x4_load (b), ydsp_f32x4_load (c)));
    }

    static std::array<int32_t, 4> intLanesOf (ydsp_i32x4 value)
    {
        std::array<int32_t, 4> lanes {};
        ydsp_i32x4_store (lanes.data(), value);
        return lanes;
    }
};

TEST_F (YdspKernelSupportTests, SourceArithmeticSaturates)
{
    EXPECT_EQ (maxInt32, ydsp_add_sat_i32 (maxInt32, 1));
    EXPECT_EQ (minInt32, ydsp_add_sat_i32 (minInt32, -1));
    EXPECT_EQ (minInt32, ydsp_sub_sat_i32 (minInt32, 1));
    EXPECT_EQ (maxInt32, ydsp_sub_sat_i32 (maxInt32, -1));
    EXPECT_EQ (maxInt32, ydsp_mul_sat_i32 (minInt32, -1));
    EXPECT_EQ (minInt32, ydsp_mul_sat_i32 (maxInt32, -2));
    EXPECT_EQ (-6, ydsp_mul_sat_i32 (2, -3));

    EXPECT_EQ (maxInt64, ydsp_add_sat_i64 (maxInt64, 1));
    EXPECT_EQ (minInt64, ydsp_add_sat_i64 (minInt64, -1));
    EXPECT_EQ (minInt64, ydsp_sub_sat_i64 (minInt64, 1));
    EXPECT_EQ (maxInt64, ydsp_sub_sat_i64 (maxInt64, -1));
    EXPECT_EQ (maxInt64, ydsp_mul_sat_i64 (minInt64, -1));
    EXPECT_EQ (minInt64, ydsp_mul_sat_i64 (maxInt64, -2));
    EXPECT_EQ (minInt64, ydsp_mul_sat_i64 (minInt64, 1));
    EXPECT_EQ (0, ydsp_mul_sat_i64 (minInt64, 0));
    EXPECT_EQ (-6, ydsp_mul_sat_i64 (2, -3));

    EXPECT_EQ (maxInt32, ydsp_neg_i32 (minInt32));
    EXPECT_EQ (maxInt32, ydsp_abs_i32 (minInt32));
    EXPECT_EQ (maxInt64, ydsp_neg_i64 (minInt64));
    EXPECT_EQ (maxInt64, ydsp_abs_i64 (minInt64));
}

TEST_F (YdspKernelSupportTests, AddressArithmeticWraps)
{
    EXPECT_EQ (minInt32, ydsp_add_i32 (maxInt32, 1));
    EXPECT_EQ (maxInt32, ydsp_sub_i32 (minInt32, 1));
    EXPECT_EQ (minInt32, ydsp_mul_i32 (minInt32, -1));
    EXPECT_EQ (minInt64, ydsp_add_i64 (maxInt64, 1));
}

TEST_F (YdspKernelSupportTests, DivisionNeverTraps)
{
    EXPECT_EQ (0, ydsp_div_i32 (7, 0));
    EXPECT_EQ (0, ydsp_mod_i32 (7, 0));
    EXPECT_EQ (maxInt32, ydsp_div_i32 (minInt32, -1));
    EXPECT_EQ (0, ydsp_mod_i32 (minInt32, -1));
    EXPECT_EQ (-3, ydsp_div_i32 (-7, 2));
    EXPECT_EQ (-1, ydsp_mod_i32 (-7, 2));

    EXPECT_EQ (0, ydsp_div_i64 (7, 0));
    EXPECT_EQ (0, ydsp_mod_i64 (7, 0));
    EXPECT_EQ (maxInt64, ydsp_div_i64 (minInt64, -1));
    EXPECT_EQ (0, ydsp_mod_i64 (minInt64, -1));
}

TEST_F (YdspKernelSupportTests, ShiftCountsAreTakenModuloTheWidth)
{
    EXPECT_EQ (2, ydsp_shl_i32 (1, 33));
    EXPECT_EQ (minInt32, ydsp_shl_i32 (1, 31));
    EXPECT_EQ (-1, ydsp_shr_i32 (minInt32, 31));
    EXPECT_EQ (-4, ydsp_shr_i32 (-8, 33));
    EXPECT_EQ (int64_t (2), ydsp_shl_i64 (1, 65));
    EXPECT_EQ (int64_t (-1), ydsp_shr_i64 (minInt64, 63));
}

TEST_F (YdspKernelSupportTests, RingPositionsWrapToZero)
{
    EXPECT_EQ (0, ydsp_wrap_i32 (8, 8));
    EXPECT_EQ (7, ydsp_wrap_i32 (7, 8));
    EXPECT_EQ (0, ydsp_advance_wrap_i32 (7, 8));
    EXPECT_EQ (4, ydsp_advance_wrap_i32 (3, 8));
    EXPECT_EQ (0, ydsp_advance_wrap_i32 (0, 1));
    EXPECT_EQ (0, ydsp_advance_wrap_i32 (maxInt32 - 1, maxInt32));
    EXPECT_EQ (int64_t (0), ydsp_advance_wrap_i64 (7, 8));
    EXPECT_EQ (maxInt64 - 1, ydsp_advance_wrap_i64 (maxInt64 - 2, maxInt64));
}

TEST_F (YdspKernelSupportTests, FloatsOutOfRangeSaturateAndNanIsZero)
{
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const auto infinity = std::numeric_limits<float>::infinity();

    EXPECT_EQ (0, ydsp_f32_to_i32 (nan));
    EXPECT_EQ (0, ydsp_nonnegative_f32_to_i32 (nan));
    EXPECT_EQ (0, ydsp_nonnegative_f32_to_i32 (-2.75f));
    EXPECT_EQ (2, ydsp_nonnegative_f32_to_i32 (2.75f));
    EXPECT_EQ (maxInt32, ydsp_f32_to_i32 (infinity));
    EXPECT_EQ (minInt32, ydsp_f32_to_i32 (-infinity));
    EXPECT_EQ (maxInt32, ydsp_f32_to_i32 (2147483648.0f));
    EXPECT_EQ (2147483520, ydsp_f32_to_i32 (std::nextafter (2147483648.0f, 0.0f)));
    EXPECT_EQ (minInt32, ydsp_f32_to_i32 (std::nextafter (-2147483648.0f, -infinity)));
    EXPECT_EQ (minInt32, ydsp_f32_to_i32 (-2147483648.0f));
    EXPECT_EQ (-2, ydsp_f32_to_i32 (-2.75f));

    EXPECT_EQ (0, ydsp_f64_to_i32 (static_cast<double> (nan)));
    EXPECT_EQ (maxInt32, ydsp_f64_to_i32 (2147483647.5));
    EXPECT_EQ (minInt32, ydsp_f64_to_i32 (-2147483648.5));
    EXPECT_EQ (int64_t (0), ydsp_f32_to_i64 (nan));
    EXPECT_EQ (maxInt64, ydsp_f32_to_i64 (infinity));
    EXPECT_EQ (minInt64, ydsp_f64_to_i64 (-1.0e300));

    const auto lanes = intLanesOf (ydsp_i32x4_from_f32x4 (floats (nan, infinity, -infinity, -2.75f)));
    EXPECT_EQ (0, lanes[0]);
    EXPECT_EQ (maxInt32, lanes[1]);
    EXPECT_EQ (minInt32, lanes[2]);
    EXPECT_EQ (-2, lanes[3]);
}

TEST_F (YdspKernelSupportTests, FusedMultiplyAddRoundsOnce)
{
    // The product needs more bits than a float holds: rounding it before the sum loses the result
    const float a = 1.0f + 0x1.0p-23f;
    const float b = 1.0f - 0x1.0p-23f;
    const float c = -1.0f;
    const float expected = static_cast<float> (static_cast<double> (a) * static_cast<double> (b) + static_cast<double> (c));

    ASSERT_NE (0.0f, expected);
    EXPECT_EQ (expected, ydsp_fma_f32 (a, b, c));
    EXPECT_EQ (-expected, ydsp_fmsub_f32 (a, b, 1.0f));

    const auto fused = floatLanesOf (ydsp_f32x4_fma (floats (a, 2.0f, a, 0.0f), floats (b, 3.0f, b, 5.0f), floats (c, 1.0f, c, 4.0f)));
    EXPECT_EQ (expected, fused[0]);
    EXPECT_EQ (7.0f, fused[1]);
    EXPECT_EQ (expected, fused[2]);
    EXPECT_EQ (4.0f, fused[3]);

    const auto subtracted = floatLanesOf (ydsp_f32x4_fmsub (floats (a, 2.0f, 0.0f, 1.0f), floats (b, 3.0f, 5.0f, 1.0f), floats (1.0f, 1.0f, 4.0f, 1.0f)));
    EXPECT_EQ (-expected, subtracted[0]);
    EXPECT_EQ (-5.0f, subtracted[1]);
    EXPECT_EQ (4.0f, subtracted[2]);
    EXPECT_EQ (0.0f, subtracted[3]);
}

TEST_F (YdspKernelSupportTests, FusedMultiplyAddPreservesMidpointResidual)
{
    const float a = 1.5f;
    const float b = 0x1.000002p0f;
    const float tiny = 1.0e-30f;
    const float below = 0x1.800002p0f;
    const float above = 0x1.800004p0f;
    EXPECT_EQ (below, ydsp_fma_f32 (a, b, -tiny));
    EXPECT_EQ (-below, ydsp_fmsub_f32 (a, b, tiny));
    const auto lanes = floatLanesOf (ydsp_f32x4_fma (floats (a, a, -a, -a), floats (b, b, b, b), floats (-tiny, tiny, tiny, -tiny)));
    EXPECT_EQ (below, lanes[0]);
    EXPECT_EQ (above, lanes[1]);
    EXPECT_EQ (-below, lanes[2]);
    EXPECT_EQ (-above, lanes[3]);
}

TEST_F (YdspKernelSupportTests, FusedLanesAreThoseOfTheLibraryForAnyBits)
{
    Random random (1);

    for (int round = 0; round < 20000; ++round)
    {
        float a[4], b[4], c[4];

        for (int lane = 0; lane < 4; ++lane)
        {
            a[lane] = std::bit_cast<float> (random.nextInt());
            b[lane] = std::bit_cast<float> (random.nextInt());
            c[lane] = std::bit_cast<float> (random.nextInt());

            // Odd products of 25 bits are halfway between two floats, before an addend that can be tiny.
            if (random.nextBool())
            {
                a[lane] = std::ldexp (4097.0f + 2.0f * static_cast<float> (random.nextInt (2048)), random.nextInt (250) - 150);
                b[lane] = 4097.0f + 2.0f * static_cast<float> (random.nextInt (2048));
                c[lane] = std::ldexp (static_cast<float> (random.nextInt (3) - 1), random.nextInt (200) - 149);
            }
        }

        const auto fused = fusedLanes (a, b, c);

        for (int lane = 0; lane < 4; ++lane)
        {
            const auto expected = std::fma (a[lane], b[lane], c[lane]);

            if (std::isnan (expected))
                ASSERT_TRUE (std::isnan (fused[static_cast<size_t> (lane)]));
            else
                ASSERT_EQ (std::bit_cast<uint32> (expected), std::bit_cast<uint32> (fused[static_cast<size_t> (lane)]))
                    << a[lane] << " * " << b[lane] << " + " << c[lane];
        }
    }
}

TEST_F (YdspKernelSupportTests, FmodPreservesWrapBoundariesAndFallbacks)
{
    const auto inf = std::numeric_limits<float>::infinity();
    for (const auto x : { -6.5f, -3.25f, -1.5f, -0.0f, 0.0f, std::nextafter (3.25f, 0.0f), 3.25f, 5.0f, std::nextafter (6.5f, 0.0f), 6.5f, 9.75f, 67108864.0f, inf, std::numeric_limits<float>::quiet_NaN() })
        for (const auto y : { 3.0f, 3.25f, -3.25f, 0.0f, inf, std::numeric_limits<float>::quiet_NaN() })
            for (const auto fast : { 0, 1 })
            {
                const auto expected = std::fmod (x, y);
                const auto actual = ydsp_fmod_f32 (x, y, fast);
                if (std::isnan (expected))
                    EXPECT_TRUE (std::isnan (actual));
                else
                    EXPECT_EQ (std::bit_cast<uint32> (expected), std::bit_cast<uint32> (actual));
            }
}

TEST_F (YdspKernelSupportTests, FloatHelpersFollowTheLanguage)
{
    EXPECT_EQ (1.0f, ydsp_sign_f32 (3.0f));
    EXPECT_EQ (-1.0f, ydsp_sign_f32 (-3.0f));
    EXPECT_EQ (0.0f, ydsp_sign_f32 (0.0f));
    EXPECT_EQ (1.0f, ydsp_min_f32 (1.0f, 2.0f));
    EXPECT_EQ (2.0f, ydsp_max_f32 (1.0f, 2.0f));
    EXPECT_EQ (1.0, ydsp_min_f64 (2.0, 1.0));
    EXPECT_EQ (2.0, ydsp_max_f64 (2.0, 1.0));
    EXPECT_EQ (0x3f800000, ydsp_f32_bits (1.0f));
    EXPECT_EQ (1.0f, ydsp_f32_from_bits (0x3f800000));
    EXPECT_NEAR (std::exp (0.25f), ydsp_exp_fast_f32 (0.25f), 1.0e-6f);
    EXPECT_EQ (std::exp (3.0f), ydsp_exp_fast_f32 (3.0f));
}

#if YDSP_KERNEL_SIMD_NEON
TEST_F (YdspKernelSupportTests, ScalarMinMaxPropagateNaNsAndOrderSignedZeros)
{
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_TRUE (std::isnan (ydsp_min_f32 (nan, 1.0f)));
    EXPECT_TRUE (std::isnan (ydsp_min_f32 (1.0f, nan)));
    EXPECT_TRUE (std::isnan (ydsp_max_f32 (nan, 1.0f)));
    EXPECT_TRUE (std::isnan (ydsp_max_f32 (1.0f, nan)));
    for (const float zero : { -0.0f, 0.0f })
    {
        EXPECT_TRUE (std::signbit (ydsp_min_f32 (zero, -zero)));
        EXPECT_FALSE (std::signbit (ydsp_max_f32 (zero, -zero)));
    }
}
#endif

TEST_F (YdspKernelSupportTests, UnalignedMemoryIsReadAndWritten)
{
    uint8_t bytes[24] = {};

    ydsp_store_f64 (bytes + 4, 1.25);
    ydsp_store_i64 (bytes + 12, minInt64);
    ydsp_store_f32 (bytes + 20, -0.5f);
    ydsp_store_i32 (bytes, 42);

    EXPECT_EQ (42, ydsp_load_i32 (bytes));
    EXPECT_EQ (1.25, ydsp_load_f64 (bytes + 4));
    EXPECT_EQ (minInt64, ydsp_load_i64 (bytes + 12));
    EXPECT_EQ (-0.5f, ydsp_load_f32 (bytes + 20));
}

TEST_F (YdspKernelSupportTests, FloatLanesComputeEachValue)
{
    const auto a = floats (1.0f, -2.0f, 3.5f, -0.0f);
    const auto b = floats (4.0f, 0.5f, -3.5f, 2.0f);

    EXPECT_EQ ((std::array<float, 4> { 5.0f, -1.5f, 0.0f, 2.0f }), floatLanesOf (ydsp_f32x4_add (a, b)));
    EXPECT_EQ ((std::array<float, 4> { -3.0f, -2.5f, 7.0f, -2.0f }), floatLanesOf (ydsp_f32x4_sub (a, b)));
    EXPECT_EQ ((std::array<float, 4> { 4.0f, -1.0f, -12.25f, -0.0f }), floatLanesOf (ydsp_f32x4_mul (a, b)));
    EXPECT_EQ ((std::array<float, 4> { 0.25f, -4.0f, -1.0f, -0.0f }), floatLanesOf (ydsp_f32x4_div (a, b)));
    EXPECT_EQ ((std::array<float, 4> { 1.0f, -2.0f, -3.5f, -0.0f }), floatLanesOf (ydsp_f32x4_min (a, b)));
    EXPECT_EQ ((std::array<float, 4> { 4.0f, 0.5f, 3.5f, 2.0f }), floatLanesOf (ydsp_f32x4_max (a, b)));
    EXPECT_EQ ((std::array<float, 4> { 1.0f, 2.0f, 3.5f, 0.0f }), floatLanesOf (ydsp_f32x4_abs (a)));
    EXPECT_EQ ((std::array<float, 4> { 2.0f, 1.0f, 3.0f, 4.0f }), floatLanesOf (ydsp_f32x4_sqrt (floats (4.0f, 1.0f, 9.0f, 16.0f))));
    EXPECT_EQ ((std::array<float, 4> { 1.0f, -2.0f, 3.0f, -3.0f }), floatLanesOf (ydsp_f32x4_floor (floats (1.5f, -1.5f, 3.0f, -2.5f))));
    EXPECT_EQ ((std::array<float, 4> { 2.0f, -1.0f, 3.0f, -2.0f }), floatLanesOf (ydsp_f32x4_ceil (floats (1.5f, -1.5f, 3.0f, -2.5f))));
    EXPECT_EQ ((std::array<float, 4> { 2.0f, -2.0f, 3.0f, -2.0f }), floatLanesOf (ydsp_f32x4_rint (floats (1.5f, -1.5f, 3.0f, -2.5f))));

    const auto negated = floatLanesOf (ydsp_f32x4_neg (a));
    EXPECT_EQ (-1.0f, negated[0]);
    EXPECT_EQ (2.0f, negated[1]);
    EXPECT_FALSE (std::signbit (negated[3]));

    EXPECT_EQ ((std::array<float, 4> { 5.0f, 5.0f, 5.0f, 5.0f }), floatLanesOf (ydsp_f32x4_splat (5.0f)));
    EXPECT_EQ ((std::array<float, 4> { 10.0f, 11.0f, 12.0f, 13.0f }), floatLanesOf (ydsp_f32x4_ramp (10.0f)));
    EXPECT_EQ ((std::array<float, 4> { 0.0f, 0.0f, 0.0f, 0.0f }), floatLanesOf (ydsp_f32x4_zero()));
    EXPECT_EQ (3.5f, ydsp_f32x4_extract (a, 2));
    EXPECT_EQ ((std::array<float, 4> { 3.5f, 3.5f, 3.5f, 3.5f }), floatLanesOf (ydsp_f32x4_splat_lane (a, 2)));
    EXPECT_EQ ((std::array<float, 4> { 1.0f, 9.0f, 3.5f, -0.0f }), floatLanesOf (ydsp_f32x4_insert (a, 1, 9.0f)));
    EXPECT_EQ ((std::array<float, 4> { 2.0f, 1.0f, -2.0f, 3.5f }), floatLanesOf (ydsp_f32x4_slide (b, a)));
    EXPECT_EQ (10.0f, ydsp_f32x4_reduce_add (floats (1.0f, 2.0f, 3.0f, 4.0f)));
}

TEST_F (YdspKernelSupportTests, ComparisonsSelectWholeLanes)
{
    const auto a = floats (1.0f, 2.0f, 3.0f, std::numeric_limits<float>::quiet_NaN());
    const auto b = floats (1.0f, 3.0f, 2.0f, 4.0f);
    const auto yes = floats (10.0f, 20.0f, 30.0f, 40.0f);
    const auto no = floats (-1.0f, -2.0f, -3.0f, -4.0f);

    EXPECT_EQ ((std::array<int32_t, 4> { -1, 0, 0, 0 }), intLanesOf (ydsp_f32x4_eq (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 0, -1, -1, -1 }), intLanesOf (ydsp_f32x4_ne (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 0, -1, 0, 0 }), intLanesOf (ydsp_f32x4_lt (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -1, -1, 0, 0 }), intLanesOf (ydsp_f32x4_le (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 0, 0, -1, 0 }), intLanesOf (ydsp_f32x4_gt (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -1, 0, -1, 0 }), intLanesOf (ydsp_f32x4_ge (a, b)));

    EXPECT_EQ ((std::array<float, 4> { -1.0f, 20.0f, -3.0f, -4.0f }), floatLanesOf (ydsp_f32x4_select (ydsp_f32x4_lt (a, b), yes, no)));
    EXPECT_EQ ((std::array<int32_t, 4> { 7, -2, 7, -4 }), intLanesOf (ydsp_i32x4_select (ints (-1, 0, -1, 0), ydsp_i32x4_splat (7), ints (-1, -2, -3, -4))));
}

TEST_F (YdspKernelSupportTests, IntLanesComputeEachValue)
{
    const auto a = ints (1, -2, maxInt32, minInt32);
    const auto b = ints (3, 5, 1, -1);

    EXPECT_EQ ((std::array<int32_t, 4> { 4, 3, minInt32, maxInt32 }), intLanesOf (ydsp_i32x4_add (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 4, 3, maxInt32, minInt32 }), intLanesOf (ydsp_i32x4_add_sat (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -2, -7, maxInt32 - 1, minInt32 + 1 }), intLanesOf (ydsp_i32x4_sub (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -2, -7, maxInt32 - 1, minInt32 + 1 }), intLanesOf (ydsp_i32x4_sub_sat (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 3, -10, maxInt32, minInt32 }), intLanesOf (ydsp_i32x4_mul (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 3, -10, maxInt32, maxInt32 }), intLanesOf (ydsp_i32x4_mul_sat (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -1, 2, -maxInt32, maxInt32 }), intLanesOf (ydsp_i32x4_neg (a)));
    EXPECT_EQ ((std::array<int32_t, 4> { 1, 2, maxInt32, maxInt32 }), intLanesOf (ydsp_i32x4_abs (a)));
    EXPECT_EQ ((std::array<int32_t, 4> { 1, -2, 1, minInt32 }), intLanesOf (ydsp_i32x4_min (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 3, 5, maxInt32, -1 }), intLanesOf (ydsp_i32x4_max (a, b)));

    EXPECT_EQ ((std::array<int32_t, 4> { 1, 4, 1, -1 }), intLanesOf (ydsp_i32x4_and (ints (3, 6, 1, -1), ints (5, 12, -1, -1))));
    EXPECT_EQ ((std::array<int32_t, 4> { 7, 14, -1, -1 }), intLanesOf (ydsp_i32x4_or (ints (3, 6, 1, -1), ints (5, 12, -1, -1))));
    EXPECT_EQ ((std::array<int32_t, 4> { 6, 10, -2, 0 }), intLanesOf (ydsp_i32x4_xor (ints (3, 6, 1, -1), ints (5, 12, -1, -1))));
    EXPECT_EQ ((std::array<int32_t, 4> { -1, 0, -2, 1 }), intLanesOf (ydsp_i32x4_not (ints (0, -1, 1, -2))));

    EXPECT_EQ ((std::array<int32_t, 4> { 4, -8, 12, 0 }), intLanesOf (ydsp_i32x4_shl (ints (1, -2, 3, 0), 34)));
    EXPECT_EQ ((std::array<int32_t, 4> { 2, -2, 0, -1 }), intLanesOf (ydsp_i32x4_shr (ints (8, -8, 3, -1), 2)));
    EXPECT_EQ ((std::array<int32_t, 4> { 2, 8, 3, minInt32 }), intLanesOf (ydsp_i32x4_shl_lanes (ints (1, 2, 3, 1), ints (1, 2, 32, 31))));
    EXPECT_EQ ((std::array<int32_t, 4> { 4, -1, 3, -1 }), intLanesOf (ydsp_i32x4_shr_lanes (ints (8, -8, 3, minInt32), ints (1, 3, 32, 31))));

    EXPECT_EQ ((std::array<int32_t, 4> { 0, 0, 0, 0 }), intLanesOf (ydsp_i32x4_eq (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -1, -1, -1, -1 }), intLanesOf (ydsp_i32x4_ne (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -1, -1, 0, -1 }), intLanesOf (ydsp_i32x4_lt (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { -1, -1, 0, -1 }), intLanesOf (ydsp_i32x4_le (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 0, 0, -1, 0 }), intLanesOf (ydsp_i32x4_gt (a, b)));
    EXPECT_EQ ((std::array<int32_t, 4> { 0, 0, -1, 0 }), intLanesOf (ydsp_i32x4_ge (a, b)));

    // A negative index is above every length once unsigned, which is how a bounds check rejects it
    EXPECT_EQ ((std::array<int32_t, 4> { -1, 0, 0, 0 }), intLanesOf (ydsp_i32x4_ltu (ints (1, -1, 9, 8), ydsp_i32x4_splat (8))));

    EXPECT_EQ ((std::array<float, 4> { 1.0f, -2.0f, 0.0f, 100.0f }), floatLanesOf (ydsp_f32x4_from_i32x4 (ints (1, -2, 0, 100))));
    EXPECT_EQ ((std::array<int32_t, 4> { 1, -2, 0, 100 }), intLanesOf (ydsp_i32x4_from_f32x4_bounded (floats (1.9f, -2.9f, 0.0f, 100.0f))));
    EXPECT_EQ ((std::array<int32_t, 4> { 0x3f800000, 0, 0x40000000, minInt32 }), intLanesOf (ydsp_i32x4_cast_f32x4 (floats (1.0f, 0.0f, 2.0f, -0.0f))));
    EXPECT_EQ ((std::array<float, 4> { 1.0f, 0.0f, 2.0f, 4.0f }), floatLanesOf (ydsp_f32x4_cast_i32x4 (ints (0x3f800000, 0, 0x40000000, 0x40800000))));
}

TEST_F (YdspKernelSupportTests, LaneTranscendentalsAreThoseOfEachValue)
{
    const auto values = floats (0.1f, 0.5f, 1.0f, 2.0f);
    const auto sines = floatLanesOf (ydsp_f32x4_sin_u10 (values));
    const auto fastSines = floatLanesOf (ydsp_f32x4_sin_u35 (values));
    const auto powers = floatLanesOf (ydsp_f32x4_pow_u10 (values, ydsp_f32x4_splat (2.0f)));

    for (size_t lane = 0; lane < 4; ++lane)
    {
        const auto value = floatLanesOf (values)[lane];

        EXPECT_NEAR (std::sin (value), sines[lane], 1.0e-6f);
        EXPECT_NEAR (std::sin (value), fastSines[lane], 1.0e-5f);
        EXPECT_NEAR (value * value, powers[lane], 1.0e-5f);
    }
}

#if YDSP_KERNEL_SIMD_SSE2 && defined(__AVX2__)
TEST_F (YdspKernelSupportTests, Avx2UsesBothHalvesAndTheJitReductionOrder)
{
    const float input[] = { 0.0f, 1.0e30f, 1.0f, 2.0f, 3.0f, -1.0e30f, 4.0f, 5.0f, 6.0f };
    const auto values = ydsp_f32x8_load (input + 1);
    EXPECT_EQ (21.0f, ydsp_f32x8_reduce_add (values));

    const auto ramp = ydsp_f32x8_insert (ydsp_f32x8_ramp (-2.0f), 7, -7.0f);
    EXPECT_EQ (-7.0f, ydsp_f32x8_extract (ramp, 7));
    const auto mask = ydsp_f32x8_lt (ramp, ydsp_f32x8_zero());
    std::array<float, 10> output {};
    ydsp_f32x8_store (output.data() + 1, ydsp_f32x8_select (mask, ydsp_f32x8_neg (ramp), ramp));
    EXPECT_EQ ((std::array<float, 10> { 0, 2, 1, 0, 1, 2, 3, 4, 7, 0 }), output);
}

TEST_F (YdspKernelSupportTests, Avx2SaturatesConversionsAndMasksEachShift)
{
    const float infinity = std::numeric_limits<float>::infinity();
    const float input[] = { 1.5f, -2.5f, 3.0f, 4.0f, infinity, -infinity, std::numeric_limits<float>::quiet_NaN(), 7.0f };
    const auto values = ydsp_i32x8_from_f32x8 (ydsp_f32x8_load (input));
    std::array<int32_t, 8> output {};
    ydsp_i32x8_store (output.data(), values);
    EXPECT_EQ ((std::array<int32_t, 8> { 1, -2, 3, 4, maxInt32, minInt32, 0, 7 }), output);
    ydsp_i32x8_store (output.data(), ydsp_i32x8_mul_sat (values, ydsp_i32x8_splat (-2)));
    EXPECT_EQ ((std::array<int32_t, 8> { -2, 4, -6, -8, minInt32, maxInt32, 0, -14 }), output);
    ydsp_i32x8_store (output.data(), ydsp_i32x8_shl_lanes (ydsp_i32x8_splat (1), values));
    EXPECT_EQ ((std::array<int32_t, 8> { 2, 1 << 30, 8, 16, minInt32, 1, 1, 128 }), output);
}

TEST_F (YdspKernelSupportTests, Avx2MathKeepsLaneOrderAndExplicitFmaRoundsOnce)
{
    const auto ramp = ydsp_f32x8_ramp (1.0f);
    float sines[8], powers[8], fused[8];
    ydsp_f32x8_store (sines, ydsp_f32x8_sin_u10 (ramp));
    ydsp_f32x8_store (powers, ydsp_f32x8_pow_u10 (ramp, ydsp_f32x8_splat (2.0f)));
    const auto residual = ydsp_f32x8_mul (ydsp_f32x8_ramp (-3.5f), ydsp_f32x8_splat (1.0e-30f));
    ydsp_f32x8_store (fused, ydsp_f32x8_fma (ydsp_f32x8_splat (1.5f), ydsp_f32x8_splat (0x1.000002p0f), residual));

    for (int lane = 0; lane < 8; ++lane)
    {
        const auto value = static_cast<float> (lane + 1);
        EXPECT_NEAR (std::sin (value), sines[lane], 1.0e-6f);
        EXPECT_NEAR (value * value, powers[lane], 1.0e-5f);
        EXPECT_EQ (lane < 4 ? 0x1.800002p0f : 0x1.800004p0f, fused[lane]);
    }
}

#if defined(__FMA__) || defined(_MSC_VER)
TEST_F (YdspKernelSupportTests, Avx2ContractionsRoundOnceWithFma)
{
    // The product ends halfway between two floats, and float64 loses the addend that breaks the tie.
    const float a = 1.5f, b = 0x1.000002p0f, c = -1.0e-30f;
    std::array<float, 8> lanes {};
    ydsp_f32x8_store (lanes.data(), ydsp_f32x8_contract_fma (ydsp_f32x8_splat (a), ydsp_f32x8_splat (b), ydsp_f32x8_splat (c)));

    EXPECT_EQ (0x1.800002p0f, ydsp_contract_fma_f32 (a, b, c));
    for (const auto lane : lanes)
        EXPECT_EQ (0x1.800002p0f, lane);
}
#endif
#endif
