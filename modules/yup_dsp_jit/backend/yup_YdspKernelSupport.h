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

// What the kernels yup_dsp_compiler generates as C are written with: one
// helper for each IR operation whose result the language pins, so a generated
// kernel gives the samples of the JIT. Valid C and C++ (the tests call the
// helpers directly).
//
// It needs the C library alone, and no generated source includes it: the
// compiler writes this file, then yup_YdspKernelAbi.h, at the top of each one,
// so a generated patch is compiled with nothing of YUP at hand. Both headers
// are bundled by the module declaration when building the compiler.
//
// YDSP_KERNEL_HAS_SLEEF can be defined to 0 to build without sleef_library:
// vector transcendentals then call the C library a lane at a time.
//
// Where two targets differ on a corner the language leaves to the target (the
// operand a float min/max returns for a NaN, the order a lane sum associates
// in), each implementation below follows the JIT backend of its target.

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Kernels are optimized whatever the build. Where the options of the compiler
// can't say so, with those of a debug build ahead of them, the source does.
#if defined(_MSC_VER) && ! defined(__clang__) && defined(YDSP_KERNEL_OPTIMIZE)
#pragma runtime_checks ("", off)
#pragma optimize ("gt", on)
#endif

//==============================================================================

#if defined(__x86_64__) || defined(_M_X64)
#define YDSP_KERNEL_SIMD_SSE2 1
#include <emmintrin.h>

#if defined(__SSE4_1__) || defined(__AVX__)
#define YDSP_KERNEL_SIMD_SSE41 1
#include <smmintrin.h>
#endif

#if defined(__AVX2__) || defined(__FMA__)
#include <immintrin.h>
#endif

// MSVC has neither an option nor a macro for FMA: /arch:AVX2 stands for both.
#if defined(__FMA__) || (defined(_MSC_VER) && ! defined(__clang__) && defined(__AVX2__))
#define YDSP_KERNEL_HAS_FMA 1
#endif

#elif defined(__aarch64__) || defined(_M_ARM64)
#define YDSP_KERNEL_SIMD_NEON 1
#define YDSP_KERNEL_HAS_FMA 1
#include <arm_neon.h>

#if defined(__has_builtin)
#if __has_builtin (__builtin_elementwise_minimum) && __has_builtin (__builtin_elementwise_maximum)
#define YDSP_KERNEL_HAS_IEEE_MINMAX 1
#endif
#endif

#elif defined(__wasm_simd128__)
#define YDSP_KERNEL_SIMD_WASM 1
#include <wasm_simd128.h>
#endif

#if ! defined(YDSP_KERNEL_SIMD_SSE2)
#define YDSP_KERNEL_SIMD_SSE2 0
#endif

#if ! defined(YDSP_KERNEL_SIMD_SSE41)
#define YDSP_KERNEL_SIMD_SSE41 0
#endif

#if ! defined(YDSP_KERNEL_SIMD_NEON)
#define YDSP_KERNEL_SIMD_NEON 0
#endif

#if ! defined(YDSP_KERNEL_SIMD_WASM)
#define YDSP_KERNEL_SIMD_WASM 0
#endif

#if ! defined(YDSP_KERNEL_HAS_FMA)
#define YDSP_KERNEL_HAS_FMA 0
#endif

#if ! defined(YDSP_KERNEL_HAS_SLEEF)
#define YDSP_KERNEL_HAS_SLEEF (YDSP_KERNEL_SIMD_SSE2 || YDSP_KERNEL_SIMD_NEON)
#endif

#if defined(_MSC_VER) && ! defined(__clang__)
#define YDSP_KERNEL_RESTRICT __restrict
#else
#define YDSP_KERNEL_RESTRICT restrict
#endif

//==============================================================================
// Integers. Source arithmetic saturates, address arithmetic wraps.

static inline int32_t ydsp_add_i32 (int32_t a, int32_t b) { return (int32_t) ((uint32_t) a + (uint32_t) b); }
static inline int32_t ydsp_sub_i32 (int32_t a, int32_t b) { return (int32_t) ((uint32_t) a - (uint32_t) b); }
static inline int32_t ydsp_mul_i32 (int32_t a, int32_t b) { return (int32_t) ((uint32_t) a * (uint32_t) b); }
static inline int64_t ydsp_add_i64 (int64_t a, int64_t b) { return (int64_t) ((uint64_t) a + (uint64_t) b); }
static inline int64_t ydsp_sub_i64 (int64_t a, int64_t b) { return (int64_t) ((uint64_t) a - (uint64_t) b); }
static inline int64_t ydsp_mul_i64 (int64_t a, int64_t b) { return (int64_t) ((uint64_t) a * (uint64_t) b); }

static inline int32_t ydsp_clamp_to_i32 (int64_t value)
{
    return value > INT32_MAX ? INT32_MAX : (value < INT32_MIN ? INT32_MIN : (int32_t) value);
}

static inline int32_t ydsp_add_sat_i32 (int32_t a, int32_t b) { return ydsp_clamp_to_i32 ((int64_t) a + (int64_t) b); }
static inline int32_t ydsp_sub_sat_i32 (int32_t a, int32_t b) { return ydsp_clamp_to_i32 ((int64_t) a - (int64_t) b); }
static inline int32_t ydsp_mul_sat_i32 (int32_t a, int32_t b) { return ydsp_clamp_to_i32 ((int64_t) a * (int64_t) b); }

static inline int64_t ydsp_add_sat_i64 (int64_t a, int64_t b)
{
    const uint64_t sum = (uint64_t) a + (uint64_t) b;

    if ((int64_t) (~((uint64_t) a ^ (uint64_t) b) & ((uint64_t) a ^ sum)) < 0)
        return a < 0 ? INT64_MIN : INT64_MAX;

    return (int64_t) sum;
}

static inline int64_t ydsp_sub_sat_i64 (int64_t a, int64_t b)
{
    const uint64_t difference = (uint64_t) a - (uint64_t) b;

    if ((int64_t) (((uint64_t) a ^ (uint64_t) b) & ((uint64_t) a ^ difference)) < 0)
        return a < 0 ? INT64_MIN : INT64_MAX;

    return (int64_t) difference;
}

static inline uint64_t ydsp_magnitude_i64 (int64_t value)
{
    return value < 0 ? (uint64_t) 0 - (uint64_t) value : (uint64_t) value;
}

static inline int64_t ydsp_mul_sat_i64 (int64_t a, int64_t b)
{
    const int negative = (a < 0) != (b < 0);
    const uint64_t limit = negative ? (uint64_t) INT64_MAX + 1u : (uint64_t) INT64_MAX;

    if (b == 0)
        return 0;

    if (ydsp_magnitude_i64 (a) > limit / ydsp_magnitude_i64 (b))
        return negative ? INT64_MIN : INT64_MAX;

    return (int64_t) ((uint64_t) a * (uint64_t) b);
}

static inline int32_t ydsp_neg_i32 (int32_t a) { return a == INT32_MIN ? INT32_MAX : -a; }
static inline int64_t ydsp_neg_i64 (int64_t a) { return a == INT64_MIN ? INT64_MAX : -a; }
static inline int32_t ydsp_abs_i32 (int32_t a) { return a < 0 ? ydsp_neg_i32 (a) : a; }
static inline int64_t ydsp_abs_i64 (int64_t a) { return a < 0 ? ydsp_neg_i64 (a) : a; }

static inline int32_t ydsp_div_i32 (int32_t a, int32_t b)
{
    return b == 0 ? 0 : ((a == INT32_MIN && b == -1) ? INT32_MAX : a / b);
}

static inline int64_t ydsp_div_i64 (int64_t a, int64_t b)
{
    return b == 0 ? 0 : ((a == INT64_MIN && b == -1) ? INT64_MAX : a / b);
}

static inline int32_t ydsp_mod_i32 (int32_t a, int32_t b)
{
    return (b == 0 || (a == INT32_MIN && b == -1)) ? 0 : a % b;
}

static inline int64_t ydsp_mod_i64 (int64_t a, int64_t b)
{
    return (b == 0 || (a == INT64_MIN && b == -1)) ? 0 : a % b;
}

// The count is taken modulo the width, as the shift instructions of every target do.
static inline int32_t ydsp_shl_i32 (int32_t a, int32_t count) { return (int32_t) ((uint32_t) a << ((uint32_t) count & 31u)); }
static inline int64_t ydsp_shl_i64 (int64_t a, int64_t count) { return (int64_t) ((uint64_t) a << ((uint64_t) count & 63u)); }

static inline int32_t ydsp_shr_i32 (int32_t a, int32_t count)
{
    const uint32_t shift = (uint32_t) count & 31u;
    const uint32_t shifted = (uint32_t) a >> shift;

    return (int32_t) (a < 0 ? (shifted | ~(UINT32_MAX >> shift)) : shifted);
}

static inline int64_t ydsp_shr_i64 (int64_t a, int64_t count)
{
    const uint64_t shift = (uint64_t) count & 63u;
    const uint64_t shifted = (uint64_t) a >> shift;

    return (int64_t) (a < 0 ? (shifted | ~(UINT64_MAX >> shift)) : shifted);
}

static inline int32_t ydsp_min_i32 (int32_t a, int32_t b) { return a < b ? a : b; }
static inline int64_t ydsp_min_i64 (int64_t a, int64_t b) { return a < b ? a : b; }
static inline int32_t ydsp_max_i32 (int32_t a, int32_t b) { return a > b ? a : b; }
static inline int64_t ydsp_max_i64 (int64_t a, int64_t b) { return a > b ? a : b; }
static inline int32_t ydsp_sign_i32 (int32_t a) { return (a > 0) - (a < 0); }
static inline int64_t ydsp_sign_i64 (int64_t a) { return (a > 0) - (a < 0); }

// Ring positions: `a` is already within [0, bound] here.
static inline int32_t ydsp_wrap_i32 (int32_t a, int32_t bound) { return a >= bound ? 0 : a; }
static inline int64_t ydsp_wrap_i64 (int64_t a, int64_t bound) { return a >= bound ? 0 : a; }
static inline int32_t ydsp_advance_wrap_i32 (int32_t a, int32_t bound) { return a >= bound - 1 ? 0 : a + 1; }
static inline int64_t ydsp_advance_wrap_i64 (int64_t a, int64_t bound) { return a >= bound - 1 ? 0 : a + 1; }

//==============================================================================
// Conversions. A float out of the range of the integer saturates, a NaN is zero.

// Only for a guarded cast whose positive values fit in int32.
static inline int32_t ydsp_nonnegative_f32_to_i32 (float x)
{
#if YDSP_KERNEL_SIMD_NEON
    return (int32_t) vcvts_u32_f32 (x);
#else
    return x >= 0.0f ? (int32_t) x : 0;
#endif
}

static inline int32_t ydsp_f32_to_i32 (float x)
{
#if YDSP_KERNEL_SIMD_NEON
    // FCVTZS already saturates and maps NaN to zero, unlike a C cast.
    return vcvts_s32_f32 (x);
#elif defined(__wasm_nontrapping_fptoint__)
    return __builtin_wasm_trunc_saturate_s_i32_f32 (x);
#else
    return x != x ? 0 : (x >= 2147483648.0f ? INT32_MAX : (x < -2147483648.0f ? INT32_MIN : (int32_t) x));
#endif
}

static inline int32_t ydsp_f64_to_i32 (double x)
{
    return x != x ? 0 : (x >= 2147483648.0 ? INT32_MAX : (x < -2147483648.0 ? INT32_MIN : (int32_t) x));
}

static inline int64_t ydsp_f32_to_i64 (float x)
{
    return x != x ? 0 : (x >= 9223372036854775808.0f ? INT64_MAX : (x < -9223372036854775808.0f ? INT64_MIN : (int64_t) x));
}

static inline int64_t ydsp_f64_to_i64 (double x)
{
    return x != x ? 0 : (x >= 9223372036854775808.0 ? INT64_MAX : (x < -9223372036854775808.0 ? INT64_MIN : (int64_t) x));
}

static inline int32_t ydsp_f32_bits (float x)
{
    int32_t bits;
    memcpy (&bits, &x, sizeof (bits));
    return bits;
}

static inline float ydsp_f32_from_bits (int32_t bits)
{
    float x;
    memcpy (&x, &bits, sizeof (x));
    return x;
}

static inline int64_t ydsp_f64_bits (double x)
{
    int64_t bits;
    memcpy (&bits, &x, sizeof (bits));
    return bits;
}

static inline double ydsp_f64_from_bits (int64_t bits)
{
    double x;
    memcpy (&x, &bits, sizeof (x));
    return x;
}

//==============================================================================
// Memory the layout does not align to its element: scalar state, parameters
// and meters are packed by type, so a 64-bit one may sit on a 4 byte boundary.

static inline float ydsp_load_f32 (const void* address) { float x; memcpy (&x, address, sizeof (x)); return x; }
static inline double ydsp_load_f64 (const void* address) { double x; memcpy (&x, address, sizeof (x)); return x; }
static inline int32_t ydsp_load_i32 (const void* address) { int32_t x; memcpy (&x, address, sizeof (x)); return x; }
static inline int64_t ydsp_load_i64 (const void* address) { int64_t x; memcpy (&x, address, sizeof (x)); return x; }
static inline void ydsp_store_f32 (void* address, float x) { memcpy (address, &x, sizeof (x)); }
static inline void ydsp_store_f64 (void* address, double x) { memcpy (address, &x, sizeof (x)); }
static inline void ydsp_store_i32 (void* address, int32_t x) { memcpy (address, &x, sizeof (x)); }
static inline void ydsp_store_i64 (void* address, int64_t x) { memcpy (address, &x, sizeof (x)); }

//==============================================================================
// Floats.

#if YDSP_KERNEL_SIMD_SSE2
// As minss / maxss: the second operand when either is a NaN, or both are zeros.
static inline float ydsp_min_f32 (float a, float b) { return a < b ? a : b; }
static inline float ydsp_max_f32 (float a, float b) { return a > b ? a : b; }
static inline double ydsp_min_f64 (double a, double b) { return a < b ? a : b; }
static inline double ydsp_max_f64 (double a, double b) { return a > b ? a : b; }
#elif YDSP_KERNEL_SIMD_NEON
// As fmin / fmax: a NaN when either is one, and -0 below +0.
#if defined(YDSP_KERNEL_HAS_IEEE_MINMAX)
static inline float ydsp_min_f32 (float a, float b) { return __builtin_elementwise_minimum (a, b); }
static inline float ydsp_max_f32 (float a, float b) { return __builtin_elementwise_maximum (a, b); }
#else
static inline float ydsp_min_f32 (float a, float b) { return vget_lane_f32 (vmin_f32 (vdup_n_f32 (a), vdup_n_f32 (b)), 0); }
static inline float ydsp_max_f32 (float a, float b) { return vget_lane_f32 (vmax_f32 (vdup_n_f32 (a), vdup_n_f32 (b)), 0); }
#endif
static inline double ydsp_min_f64 (double a, double b) { return vget_lane_f64 (vmin_f64 (vdup_n_f64 (a), vdup_n_f64 (b)), 0); }
static inline double ydsp_max_f64 (double a, double b) { return vget_lane_f64 (vmax_f64 (vdup_n_f64 (a), vdup_n_f64 (b)), 0); }
#elif defined(__wasm__)
static inline float ydsp_min_f32 (float a, float b) { return __builtin_wasm_min_f32 (a, b); }
static inline float ydsp_max_f32 (float a, float b) { return __builtin_wasm_max_f32 (a, b); }
static inline double ydsp_min_f64 (double a, double b) { return __builtin_wasm_min_f64 (a, b); }
static inline double ydsp_max_f64 (double a, double b) { return __builtin_wasm_max_f64 (a, b); }
#else
// As the WebAssembly min / max: a NaN when either is one, and -0 below +0.
static inline float ydsp_min_f32 (float a, float b)
{
    return a != a ? a : (b != b ? b : (a < b ? a : (b < a ? b : ydsp_f32_from_bits (ydsp_f32_bits (a) | ydsp_f32_bits (b)))));
}

static inline float ydsp_max_f32 (float a, float b)
{
    return a != a ? a : (b != b ? b : (a > b ? a : (b > a ? b : ydsp_f32_from_bits (ydsp_f32_bits (a) & ydsp_f32_bits (b)))));
}

static inline double ydsp_min_f64 (double a, double b)
{
    return a != a ? a : (b != b ? b : (a < b ? a : (b < a ? b : ydsp_f64_from_bits (ydsp_f64_bits (a) | ydsp_f64_bits (b)))));
}

static inline double ydsp_max_f64 (double a, double b)
{
    return a != a ? a : (b != b ? b : (a > b ? a : (b > a ? b : ydsp_f64_from_bits (ydsp_f64_bits (a) & ydsp_f64_bits (b)))));
}
#endif

static inline float ydsp_fmod_f32 (float x, float y, int fastMath)
{
    if (fabsf (x) < y)
        return x;

    // A phasor often wraps exactly once. For y <= x < 2*y, x-y is exact.
    if (x >= y && x - y < y)
        return x - y;

    return fastMath ? fmodf (x, y) : (float) fmod ((double) x, (double) y);
}

static inline float ydsp_sign_f32 (float x) { return (float) ((x > 0.0f) - (x < 0.0f)); }
static inline double ydsp_sign_f64 (double x) { return (double) ((x > 0.0) - (x < 0.0)); }

// fma() rounds once everywhere. A contraction is optional, so without a fused
// instruction it stays the multiply and the add it was formed from.
static inline float ydsp_fma_f32 (float a, float b, float c)
{
#if YDSP_KERNEL_HAS_FMA && (defined(__GNUC__) || defined(__clang__))
    return __builtin_fmaf (a, b, c);
#elif YDSP_KERNEL_HAS_FMA && YDSP_KERNEL_SIMD_SSE2
    return _mm_cvtss_f32 (_mm_fmadd_ss (_mm_set_ss (a), _mm_set_ss (b), _mm_set_ss (c)));
#else
    return fmaf (a, b, c);
#endif
}

static inline float ydsp_fmsub_f32 (float a, float b, float c) { return ydsp_fma_f32 (-a, b, c); }

#if YDSP_KERNEL_HAS_FMA
#define ydsp_contract_fma_f32 ydsp_fma_f32
#define ydsp_contract_fmsub_f32 ydsp_fmsub_f32
#else
static inline float ydsp_contract_fma_f32 (float a, float b, float c) { return a * b + c; }
static inline float ydsp_contract_fmsub_f32 (float a, float b, float c) { return c - a * b; }
#endif

// exp() of a fast math kernel. The AArch64 JIT inlines this polynomial on
// [-1, 1], every other target calls expf.
static inline float ydsp_exp_fast_f32 (float x)
{
#if YDSP_KERNEL_SIMD_NEON
    if (! (fabsf (x) > 1.0f))
    {
        const float x2 = x * x;
        const float x4 = x2 * x2;
        const float p0 = ydsp_fma_f32 (x, 0.9999998807907104f, 1.0f);
        const float p1 = ydsp_fma_f32 (x, 0.16666798293590546f, 0.4999999701976776f);
        const float p2 = ydsp_fma_f32 (x, 0.008328596130013466f, 0.04166688770055771f);
        const float p3 = ydsp_fma_f32 (x, 0.00020469992887228727f, 0.001388275995850563f);
        const float q0 = ydsp_fma_f32 (x2, p1, p0);
        const float q1 = ydsp_fma_f32 (x2, p3, p2);
        const float t = ydsp_fma_f32 (x4, 2.5499197363387793e-05f, q1);

        return ydsp_fma_f32 (x4, t, q0);
    }
#endif

    return expf (x);
}

//==============================================================================
// Lanes: four float32 or int32 values. A comparison gives an int32 lane of
// all ones or all zeros, which is what a select takes.

#if YDSP_KERNEL_SIMD_SSE2

typedef __m128 ydsp_f32x4;
typedef __m128i ydsp_i32x4;

#define ydsp_f32x4_load(address) _mm_loadu_ps (address)
#define ydsp_f32x4_store(address, a) _mm_storeu_ps ((address), (a))
#define ydsp_i32x4_load(address) _mm_loadu_si128 ((const __m128i*) (address))
#define ydsp_i32x4_store(address, a) _mm_storeu_si128 ((__m128i*) (address), (a))
#define ydsp_f32x4_splat(x) _mm_set1_ps (x)
#define ydsp_i32x4_splat(x) _mm_set1_epi32 (x)
#define ydsp_f32x4_zero() _mm_setzero_ps()

#define ydsp_f32x4_add(a, b) _mm_add_ps ((a), (b))
#define ydsp_f32x4_sub(a, b) _mm_sub_ps ((a), (b))
#define ydsp_f32x4_mul(a, b) _mm_mul_ps ((a), (b))
#define ydsp_f32x4_div(a, b) _mm_div_ps ((a), (b))
#define ydsp_f32x4_min(a, b) _mm_min_ps ((a), (b))
#define ydsp_f32x4_max(a, b) _mm_max_ps ((a), (b))
#define ydsp_f32x4_sqrt(a) _mm_sqrt_ps (a)
#define ydsp_f32x4_neg(a) _mm_xor_ps ((a), _mm_set1_ps (-0.0f))
#define ydsp_f32x4_abs(a) _mm_andnot_ps (_mm_set1_ps (-0.0f), (a))

#define ydsp_f32x4_eq(a, b) _mm_castps_si128 (_mm_cmpeq_ps ((a), (b)))
#define ydsp_f32x4_ne(a, b) _mm_castps_si128 (_mm_cmpneq_ps ((a), (b)))
#define ydsp_f32x4_lt(a, b) _mm_castps_si128 (_mm_cmplt_ps ((a), (b)))
#define ydsp_f32x4_le(a, b) _mm_castps_si128 (_mm_cmple_ps ((a), (b)))
#define ydsp_f32x4_gt(a, b) _mm_castps_si128 (_mm_cmpgt_ps ((a), (b)))
#define ydsp_f32x4_ge(a, b) _mm_castps_si128 (_mm_cmpge_ps ((a), (b)))

#define ydsp_i32x4_add(a, b) _mm_add_epi32 ((a), (b))
#define ydsp_i32x4_sub(a, b) _mm_sub_epi32 ((a), (b))
#define ydsp_i32x4_and(a, b) _mm_and_si128 ((a), (b))
#define ydsp_i32x4_or(a, b) _mm_or_si128 ((a), (b))
#define ydsp_i32x4_xor(a, b) _mm_xor_si128 ((a), (b))
#define ydsp_i32x4_not(a) _mm_xor_si128 ((a), _mm_set1_epi32 (-1))
#define ydsp_i32x4_shl(a, count) _mm_sll_epi32 ((a), _mm_cvtsi32_si128 ((count) & 31))
#define ydsp_i32x4_shr(a, count) _mm_sra_epi32 ((a), _mm_cvtsi32_si128 ((count) & 31))
#define ydsp_i32x4_eq(a, b) _mm_cmpeq_epi32 ((a), (b))
#define ydsp_i32x4_lt(a, b) _mm_cmplt_epi32 ((a), (b))
#define ydsp_i32x4_gt(a, b) _mm_cmpgt_epi32 ((a), (b))

#define ydsp_f32x4_from_i32x4(a) _mm_cvtepi32_ps (a)
#define ydsp_i32x4_from_f32x4_bounded(a) _mm_cvttps_epi32 (a)
#define ydsp_i32x4_cast_f32x4(a) _mm_castps_si128 (a)
#define ydsp_f32x4_cast_i32x4(a) _mm_castsi128_ps (a)

static inline ydsp_f32x4 ydsp_f32x4_select (ydsp_i32x4 mask, ydsp_f32x4 a, ydsp_f32x4 b)
{
    const __m128 lanes = _mm_castsi128_ps (mask);
    return _mm_or_ps (_mm_and_ps (lanes, a), _mm_andnot_ps (lanes, b));
}

static inline ydsp_i32x4 ydsp_i32x4_select (ydsp_i32x4 mask, ydsp_i32x4 a, ydsp_i32x4 b)
{
    return _mm_or_si128 (_mm_and_si128 (mask, a), _mm_andnot_si128 (mask, b));
}

static inline ydsp_i32x4 ydsp_i32x4_mul (ydsp_i32x4 a, ydsp_i32x4 b)
{
#if YDSP_KERNEL_SIMD_SSE41
    return _mm_mullo_epi32 (a, b);
#else
    const __m128i even = _mm_mul_epu32 (a, b);
    const __m128i odd = _mm_mul_epu32 (_mm_srli_si128 (a, 4), _mm_srli_si128 (b, 4));

    return _mm_unpacklo_epi32 (_mm_shuffle_epi32 (even, _MM_SHUFFLE (0, 0, 2, 0)), _mm_shuffle_epi32 (odd, _MM_SHUFFLE (0, 0, 2, 0)));
#endif
}

static inline ydsp_i32x4 ydsp_i32x4_min (ydsp_i32x4 a, ydsp_i32x4 b) { return ydsp_i32x4_select (_mm_cmplt_epi32 (a, b), a, b); }
static inline ydsp_i32x4 ydsp_i32x4_max (ydsp_i32x4 a, ydsp_i32x4 b) { return ydsp_i32x4_select (_mm_cmpgt_epi32 (a, b), a, b); }

static inline ydsp_i32x4 ydsp_i32x4_ltu (ydsp_i32x4 a, ydsp_i32x4 b)
{
    const __m128i bias = _mm_set1_epi32 (INT32_MIN);
    return _mm_cmplt_epi32 (_mm_xor_si128 (a, bias), _mm_xor_si128 (b, bias));
}

// cvttps2dq gives INT32_MIN for what it can't convert: lanes at or above 2^31
// are flipped to INT32_MAX, and NaN lanes cleared.
static inline ydsp_i32x4 ydsp_i32x4_from_f32x4 (ydsp_f32x4 a)
{
    const __m128i converted = _mm_cvttps_epi32 (a);
    const __m128i overflow = _mm_castps_si128 (_mm_cmple_ps (_mm_set1_ps (2147483648.0f), a));
    const __m128i ordered = _mm_castps_si128 (_mm_cmpeq_ps (a, a));

    return _mm_and_si128 (_mm_xor_si128 (converted, overflow), ordered);
}

#if YDSP_KERNEL_SIMD_SSE41
#define ydsp_f32x4_floor(a) _mm_round_ps ((a), _MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC)
#define ydsp_f32x4_ceil(a) _mm_round_ps ((a), _MM_FROUND_TO_POS_INF | _MM_FROUND_NO_EXC)
#define ydsp_f32x4_rint(a) _mm_round_ps ((a), _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC)
#else
#define YDSP_KERNEL_LANEWISE_ROUNDING 1
#endif

#if YDSP_KERNEL_HAS_FMA
#define ydsp_f32x4_fma(a, b, c) _mm_fmadd_ps ((a), (b), (c))
#define ydsp_f32x4_fmsub(a, b, c) _mm_fnmadd_ps ((a), (b), (c))
#else
#define YDSP_KERNEL_LANEWISE_FMA 1
#endif

//==============================================================================
#elif YDSP_KERNEL_SIMD_NEON

typedef float32x4_t ydsp_f32x4;
typedef int32x4_t ydsp_i32x4;

#define ydsp_f32x4_load(address) vld1q_f32 (address)
#define ydsp_f32x4_store(address, a) vst1q_f32 ((address), (a))
#define ydsp_i32x4_load(address) vld1q_s32 (address)
#define ydsp_i32x4_store(address, a) vst1q_s32 ((address), (a))
#define ydsp_f32x4_splat(x) vdupq_n_f32 (x)
#define ydsp_i32x4_splat(x) vdupq_n_s32 (x)
#define ydsp_f32x4_zero() vdupq_n_f32 (0.0f)

#define ydsp_f32x4_add(a, b) vaddq_f32 ((a), (b))
#define ydsp_f32x4_sub(a, b) vsubq_f32 ((a), (b))
#define ydsp_f32x4_mul(a, b) vmulq_f32 ((a), (b))
#define ydsp_f32x4_div(a, b) vdivq_f32 ((a), (b))
#define ydsp_f32x4_min(a, b) vminq_f32 ((a), (b))
#define ydsp_f32x4_max(a, b) vmaxq_f32 ((a), (b))
#define ydsp_f32x4_sqrt(a) vsqrtq_f32 (a)
#define ydsp_f32x4_neg(a) vnegq_f32 (a)
#define ydsp_f32x4_abs(a) vabsq_f32 (a)
#define ydsp_f32x4_floor(a) vrndmq_f32 (a)
#define ydsp_f32x4_ceil(a) vrndpq_f32 (a)
#define ydsp_f32x4_rint(a) vrndnq_f32 (a)
#define ydsp_f32x4_fma(a, b, c) vfmaq_f32 ((c), (a), (b))
#define ydsp_f32x4_fmsub(a, b, c) vfmsq_f32 ((c), (a), (b))

#define ydsp_f32x4_eq(a, b) vreinterpretq_s32_u32 (vceqq_f32 ((a), (b)))
#define ydsp_f32x4_ne(a, b) vreinterpretq_s32_u32 (vmvnq_u32 (vceqq_f32 ((a), (b))))
#define ydsp_f32x4_lt(a, b) vreinterpretq_s32_u32 (vcltq_f32 ((a), (b)))
#define ydsp_f32x4_le(a, b) vreinterpretq_s32_u32 (vcleq_f32 ((a), (b)))
#define ydsp_f32x4_gt(a, b) vreinterpretq_s32_u32 (vcgtq_f32 ((a), (b)))
#define ydsp_f32x4_ge(a, b) vreinterpretq_s32_u32 (vcgeq_f32 ((a), (b)))

#define ydsp_i32x4_add(a, b) vaddq_s32 ((a), (b))
#define ydsp_i32x4_sub(a, b) vsubq_s32 ((a), (b))
#define ydsp_i32x4_mul(a, b) vmulq_s32 ((a), (b))
#define ydsp_i32x4_and(a, b) vandq_s32 ((a), (b))
#define ydsp_i32x4_or(a, b) vorrq_s32 ((a), (b))
#define ydsp_i32x4_xor(a, b) veorq_s32 ((a), (b))
#define ydsp_i32x4_not(a) vmvnq_s32 (a)
#define ydsp_i32x4_min(a, b) vminq_s32 ((a), (b))
#define ydsp_i32x4_max(a, b) vmaxq_s32 ((a), (b))
#define ydsp_i32x4_shl(a, count) vshlq_s32 ((a), vdupq_n_s32 ((count) & 31))
#define ydsp_i32x4_shr(a, count) vshlq_s32 ((a), vdupq_n_s32 (-((count) & 31)))
#define ydsp_i32x4_eq(a, b) vreinterpretq_s32_u32 (vceqq_s32 ((a), (b)))
#define ydsp_i32x4_lt(a, b) vreinterpretq_s32_u32 (vcltq_s32 ((a), (b)))
#define ydsp_i32x4_gt(a, b) vreinterpretq_s32_u32 (vcgtq_s32 ((a), (b)))
#define ydsp_i32x4_ltu(a, b) vreinterpretq_s32_u32 (vcltq_u32 (vreinterpretq_u32_s32 (a), vreinterpretq_u32_s32 (b)))

#define ydsp_f32x4_select(mask, a, b) vbslq_f32 (vreinterpretq_u32_s32 (mask), (a), (b))
#define ydsp_i32x4_select(mask, a, b) vbslq_s32 (vreinterpretq_u32_s32 (mask), (a), (b))

#define ydsp_f32x4_from_i32x4(a) vcvtq_f32_s32 (a)
#define ydsp_i32x4_from_f32x4(a) vcvtq_s32_f32 (a)
#define ydsp_i32x4_from_f32x4_bounded(a) vcvtq_s32_f32 (a)
#define ydsp_i32x4_cast_f32x4(a) vreinterpretq_s32_f32 (a)
#define ydsp_f32x4_cast_i32x4(a) vreinterpretq_f32_s32 (a)

//==============================================================================
#elif YDSP_KERNEL_SIMD_WASM

typedef v128_t ydsp_f32x4;
typedef v128_t ydsp_i32x4;

#define ydsp_f32x4_load(address) wasm_v128_load (address)
#define ydsp_f32x4_store(address, a) wasm_v128_store ((address), (a))
#define ydsp_i32x4_load(address) wasm_v128_load (address)
#define ydsp_i32x4_store(address, a) wasm_v128_store ((address), (a))
#define ydsp_f32x4_splat(x) wasm_f32x4_splat (x)
#define ydsp_i32x4_splat(x) wasm_i32x4_splat (x)
#define ydsp_f32x4_zero() wasm_f32x4_splat (0.0f)

#define ydsp_f32x4_add(a, b) wasm_f32x4_add ((a), (b))
#define ydsp_f32x4_sub(a, b) wasm_f32x4_sub ((a), (b))
#define ydsp_f32x4_mul(a, b) wasm_f32x4_mul ((a), (b))
#define ydsp_f32x4_div(a, b) wasm_f32x4_div ((a), (b))
#define ydsp_f32x4_min(a, b) wasm_f32x4_min ((a), (b))
#define ydsp_f32x4_max(a, b) wasm_f32x4_max ((a), (b))
#define ydsp_f32x4_sqrt(a) wasm_f32x4_sqrt (a)
#define ydsp_f32x4_neg(a) wasm_f32x4_neg (a)
#define ydsp_f32x4_abs(a) wasm_f32x4_abs (a)
#define ydsp_f32x4_floor(a) wasm_f32x4_floor (a)
#define ydsp_f32x4_ceil(a) wasm_f32x4_ceil (a)
#define ydsp_f32x4_rint(a) wasm_f32x4_nearest (a)
#define YDSP_KERNEL_LANEWISE_FMA 1

#define ydsp_f32x4_eq(a, b) wasm_f32x4_eq ((a), (b))
#define ydsp_f32x4_ne(a, b) wasm_f32x4_ne ((a), (b))
#define ydsp_f32x4_lt(a, b) wasm_f32x4_lt ((a), (b))
#define ydsp_f32x4_le(a, b) wasm_f32x4_le ((a), (b))
#define ydsp_f32x4_gt(a, b) wasm_f32x4_gt ((a), (b))
#define ydsp_f32x4_ge(a, b) wasm_f32x4_ge ((a), (b))

#define ydsp_i32x4_add(a, b) wasm_i32x4_add ((a), (b))
#define ydsp_i32x4_sub(a, b) wasm_i32x4_sub ((a), (b))
#define ydsp_i32x4_mul(a, b) wasm_i32x4_mul ((a), (b))
#define ydsp_i32x4_and(a, b) wasm_v128_and ((a), (b))
#define ydsp_i32x4_or(a, b) wasm_v128_or ((a), (b))
#define ydsp_i32x4_xor(a, b) wasm_v128_xor ((a), (b))
#define ydsp_i32x4_not(a) wasm_v128_not (a)
#define ydsp_i32x4_min(a, b) wasm_i32x4_min ((a), (b))
#define ydsp_i32x4_max(a, b) wasm_i32x4_max ((a), (b))
#define ydsp_i32x4_shl(a, count) wasm_i32x4_shl ((a), (uint32_t) (count) & 31u)
#define ydsp_i32x4_shr(a, count) wasm_i32x4_shr ((a), (uint32_t) (count) & 31u)
#define ydsp_i32x4_eq(a, b) wasm_i32x4_eq ((a), (b))
#define ydsp_i32x4_lt(a, b) wasm_i32x4_lt ((a), (b))
#define ydsp_i32x4_gt(a, b) wasm_i32x4_gt ((a), (b))
#define ydsp_i32x4_ltu(a, b) wasm_u32x4_lt ((a), (b))

#define ydsp_f32x4_select(mask, a, b) wasm_v128_bitselect ((a), (b), (mask))
#define ydsp_i32x4_select(mask, a, b) wasm_v128_bitselect ((a), (b), (mask))

#define ydsp_f32x4_from_i32x4(a) wasm_f32x4_convert_i32x4 (a)
#define ydsp_i32x4_from_f32x4(a) wasm_i32x4_trunc_sat_f32x4 (a)
#define ydsp_i32x4_from_f32x4_bounded(a) wasm_i32x4_trunc_sat_f32x4 (a)
#define ydsp_i32x4_cast_f32x4(a) (a)
#define ydsp_f32x4_cast_i32x4(a) (a)

//==============================================================================
#else

typedef struct ydsp_f32x4 { float lane[4]; } ydsp_f32x4;
typedef struct ydsp_i32x4 { int32_t lane[4]; } ydsp_i32x4;

static inline ydsp_f32x4 ydsp_f32x4_load (const float* address) { ydsp_f32x4 r; memcpy (r.lane, address, sizeof (r.lane)); return r; }
static inline void ydsp_f32x4_store (float* address, ydsp_f32x4 a) { memcpy (address, a.lane, sizeof (a.lane)); }
static inline ydsp_i32x4 ydsp_i32x4_load (const int32_t* address) { ydsp_i32x4 r; memcpy (r.lane, address, sizeof (r.lane)); return r; }
static inline void ydsp_i32x4_store (int32_t* address, ydsp_i32x4 a) { memcpy (address, a.lane, sizeof (a.lane)); }

#define YDSP_KERNEL_GENERIC_1(result, name, argument, expression) \
    static inline result name (argument a)                         \
    {                                                              \
        result r;                                                  \
        int k;                                                     \
        for (k = 0; k < 4; ++k)                                    \
        {                                                          \
            r.lane[k] = (expression);                              \
        }                                                          \
        return r;                                                  \
    }

#define YDSP_KERNEL_GENERIC_2(result, name, argument, expression) \
    static inline result name (argument a, argument b)             \
    {                                                              \
        result r;                                                  \
        int k;                                                     \
        for (k = 0; k < 4; ++k)                                    \
        {                                                          \
            r.lane[k] = (expression);                              \
        }                                                          \
        return r;                                                  \
    }

static inline ydsp_f32x4 ydsp_f32x4_splat (float x) { ydsp_f32x4 r; int k; for (k = 0; k < 4; ++k) { r.lane[k] = x; } return r; }
static inline ydsp_i32x4 ydsp_i32x4_splat (int32_t x) { ydsp_i32x4 r; int k; for (k = 0; k < 4; ++k) { r.lane[k] = x; } return r; }
static inline ydsp_f32x4 ydsp_f32x4_zero (void) { return ydsp_f32x4_splat (0.0f); }

YDSP_KERNEL_GENERIC_2 (ydsp_f32x4, ydsp_f32x4_add, ydsp_f32x4, a.lane[k] + b.lane[k])
YDSP_KERNEL_GENERIC_2 (ydsp_f32x4, ydsp_f32x4_sub, ydsp_f32x4, a.lane[k] - b.lane[k])
YDSP_KERNEL_GENERIC_2 (ydsp_f32x4, ydsp_f32x4_mul, ydsp_f32x4, a.lane[k] * b.lane[k])
YDSP_KERNEL_GENERIC_2 (ydsp_f32x4, ydsp_f32x4_div, ydsp_f32x4, a.lane[k] / b.lane[k])
YDSP_KERNEL_GENERIC_2 (ydsp_f32x4, ydsp_f32x4_min, ydsp_f32x4, ydsp_min_f32 (a.lane[k], b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_f32x4, ydsp_f32x4_max, ydsp_f32x4, ydsp_max_f32 (a.lane[k], b.lane[k]))
YDSP_KERNEL_GENERIC_1 (ydsp_f32x4, ydsp_f32x4_sqrt, ydsp_f32x4, sqrtf (a.lane[k]))
YDSP_KERNEL_GENERIC_1 (ydsp_f32x4, ydsp_f32x4_neg, ydsp_f32x4, -a.lane[k])
YDSP_KERNEL_GENERIC_1 (ydsp_f32x4, ydsp_f32x4_abs, ydsp_f32x4, fabsf (a.lane[k]))
#define YDSP_KERNEL_LANEWISE_ROUNDING 1
#define YDSP_KERNEL_LANEWISE_FMA 1

YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_f32x4_eq, ydsp_f32x4, -(int32_t) (a.lane[k] == b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_f32x4_ne, ydsp_f32x4, -(int32_t) (a.lane[k] != b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_f32x4_lt, ydsp_f32x4, -(int32_t) (a.lane[k] < b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_f32x4_le, ydsp_f32x4, -(int32_t) (a.lane[k] <= b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_f32x4_gt, ydsp_f32x4, -(int32_t) (a.lane[k] > b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_f32x4_ge, ydsp_f32x4, -(int32_t) (a.lane[k] >= b.lane[k]))

YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_add, ydsp_i32x4, ydsp_add_i32 (a.lane[k], b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_sub, ydsp_i32x4, ydsp_sub_i32 (a.lane[k], b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_mul, ydsp_i32x4, ydsp_mul_i32 (a.lane[k], b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_and, ydsp_i32x4, a.lane[k] & b.lane[k])
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_or, ydsp_i32x4, a.lane[k] | b.lane[k])
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_xor, ydsp_i32x4, a.lane[k] ^ b.lane[k])
YDSP_KERNEL_GENERIC_1 (ydsp_i32x4, ydsp_i32x4_not, ydsp_i32x4, ~a.lane[k])
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_min, ydsp_i32x4, ydsp_min_i32 (a.lane[k], b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_max, ydsp_i32x4, ydsp_max_i32 (a.lane[k], b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_eq, ydsp_i32x4, -(int32_t) (a.lane[k] == b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_lt, ydsp_i32x4, -(int32_t) (a.lane[k] < b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_gt, ydsp_i32x4, -(int32_t) (a.lane[k] > b.lane[k]))
YDSP_KERNEL_GENERIC_2 (ydsp_i32x4, ydsp_i32x4_ltu, ydsp_i32x4, -(int32_t) ((uint32_t) a.lane[k] < (uint32_t) b.lane[k]))

static inline ydsp_i32x4 ydsp_i32x4_shl (ydsp_i32x4 a, int32_t count) { int k; for (k = 0; k < 4; ++k) { a.lane[k] = ydsp_shl_i32 (a.lane[k], count); } return a; }
static inline ydsp_i32x4 ydsp_i32x4_shr (ydsp_i32x4 a, int32_t count) { int k; for (k = 0; k < 4; ++k) { a.lane[k] = ydsp_shr_i32 (a.lane[k], count); } return a; }

static inline ydsp_f32x4 ydsp_f32x4_select (ydsp_i32x4 mask, ydsp_f32x4 a, ydsp_f32x4 b)
{
    int k;

    for (k = 0; k < 4; ++k)
    {
        a.lane[k] = ydsp_f32_from_bits ((ydsp_f32_bits (a.lane[k]) & mask.lane[k]) | (ydsp_f32_bits (b.lane[k]) & ~mask.lane[k]));
    }

    return a;
}

static inline ydsp_i32x4 ydsp_i32x4_select (ydsp_i32x4 mask, ydsp_i32x4 a, ydsp_i32x4 b)
{
    int k;

    for (k = 0; k < 4; ++k)
    {
        a.lane[k] = (a.lane[k] & mask.lane[k]) | (b.lane[k] & ~mask.lane[k]);
    }

    return a;
}

YDSP_KERNEL_GENERIC_1 (ydsp_f32x4, ydsp_f32x4_from_i32x4, ydsp_i32x4, (float) a.lane[k])
YDSP_KERNEL_GENERIC_1 (ydsp_i32x4, ydsp_i32x4_from_f32x4, ydsp_f32x4, ydsp_f32_to_i32 (a.lane[k]))
YDSP_KERNEL_GENERIC_1 (ydsp_i32x4, ydsp_i32x4_from_f32x4_bounded, ydsp_f32x4, ydsp_f32_to_i32 (a.lane[k]))
YDSP_KERNEL_GENERIC_1 (ydsp_i32x4, ydsp_i32x4_cast_f32x4, ydsp_f32x4, ydsp_f32_bits (a.lane[k]))
YDSP_KERNEL_GENERIC_1 (ydsp_f32x4, ydsp_f32x4_cast_i32x4, ydsp_i32x4, ydsp_f32_from_bits (a.lane[k]))

#undef YDSP_KERNEL_GENERIC_1
#undef YDSP_KERNEL_GENERIC_2

#endif

//==============================================================================
// What every implementation derives from the above, a lane at a time: integer
// results are the same however they are computed, and so are those of the
// float operations IEEE 754 rounds correctly.

#define YDSP_KERNEL_F32_LANES_1(name, expression)        \
    static inline ydsp_f32x4 name (ydsp_f32x4 a)          \
    {                                                     \
        float x[4];                                       \
        int k;                                            \
        ydsp_f32x4_store (x, a);                          \
        for (k = 0; k < 4; ++k)                           \
        {                                                 \
            x[k] = (expression);                          \
        }                                                 \
        return ydsp_f32x4_load (x);                       \
    }

#define YDSP_KERNEL_F32_LANES_2(name, expression)                \
    static inline ydsp_f32x4 name (ydsp_f32x4 a, ydsp_f32x4 b)    \
    {                                                             \
        float x[4], y[4];                                         \
        int k;                                                    \
        ydsp_f32x4_store (x, a);                                  \
        ydsp_f32x4_store (y, b);                                  \
        for (k = 0; k < 4; ++k)                                   \
        {                                                         \
            x[k] = (expression);                                  \
        }                                                         \
        return ydsp_f32x4_load (x);                               \
    }

#define YDSP_KERNEL_F32_LANES_3(name, expression)                              \
    static inline ydsp_f32x4 name (ydsp_f32x4 a, ydsp_f32x4 b, ydsp_f32x4 c)    \
    {                                                                           \
        float x[4], y[4], z[4];                                                 \
        int k;                                                                  \
        ydsp_f32x4_store (x, a);                                                \
        ydsp_f32x4_store (y, b);                                                \
        ydsp_f32x4_store (z, c);                                                \
        for (k = 0; k < 4; ++k)                                                 \
        {                                                                       \
            x[k] = (expression);                                                \
        }                                                                       \
        return ydsp_f32x4_load (x);                                             \
    }

#define YDSP_KERNEL_I32_LANES_1(name, expression)        \
    static inline ydsp_i32x4 name (ydsp_i32x4 a)          \
    {                                                     \
        int32_t x[4];                                     \
        int k;                                            \
        ydsp_i32x4_store (x, a);                          \
        for (k = 0; k < 4; ++k)                           \
        {                                                 \
            x[k] = (expression);                          \
        }                                                 \
        return ydsp_i32x4_load (x);                       \
    }

#define YDSP_KERNEL_I32_LANES_2(name, expression)                \
    static inline ydsp_i32x4 name (ydsp_i32x4 a, ydsp_i32x4 b)    \
    {                                                             \
        int32_t x[4], y[4];                                       \
        int k;                                                    \
        ydsp_i32x4_store (x, a);                                  \
        ydsp_i32x4_store (y, b);                                  \
        for (k = 0; k < 4; ++k)                                   \
        {                                                         \
            x[k] = (expression);                                  \
        }                                                         \
        return ydsp_i32x4_load (x);                               \
    }

#if defined(YDSP_KERNEL_LANEWISE_ROUNDING)
YDSP_KERNEL_F32_LANES_1 (ydsp_f32x4_floor, floorf (x[k]))
YDSP_KERNEL_F32_LANES_1 (ydsp_f32x4_ceil, ceilf (x[k]))
YDSP_KERNEL_F32_LANES_1 (ydsp_f32x4_rint, rintf (x[k]))
#endif

#if defined(YDSP_KERNEL_LANEWISE_FMA)
YDSP_KERNEL_F32_LANES_3 (ydsp_f32x4_fma_lanes, ydsp_fma_f32 (x[k], y[k], z[k]))

#if YDSP_KERNEL_SIMD_WASM
// A product of floats is exact as a double. Rounding the sum to a double, then to a float, is rounding once
// unless the double is halfway between two floats.
// shortcut: that is not checked for subnormal results, until the fmaf of Emscripten does.
static inline ydsp_f32x4 ydsp_f32x4_fma (ydsp_f32x4 a, ydsp_f32x4 b, ydsp_f32x4 c)
{
#define YDSP_KERNEL_LOW(x) wasm_f64x2_promote_low_f32x4 (x)
#define YDSP_KERNEL_HIGH(x) wasm_f64x2_promote_low_f32x4 (wasm_i64x2_shuffle ((x), (x), 1, 1))
    const v128_t low = wasm_f64x2_add (wasm_f64x2_mul (YDSP_KERNEL_LOW (a), YDSP_KERNEL_LOW (b)), YDSP_KERNEL_LOW (c));
    const v128_t high = wasm_f64x2_add (wasm_f64x2_mul (YDSP_KERNEL_HIGH (a), YDSP_KERNEL_HIGH (b)), YDSP_KERNEL_HIGH (c));
    const v128_t dropped = wasm_v128_and (wasm_i32x4_shuffle (low, high, 0, 2, 4, 6), wasm_i32x4_splat (0x1fffffff));
#undef YDSP_KERNEL_LOW
#undef YDSP_KERNEL_HIGH

    if (wasm_v128_any_true (wasm_i32x4_eq (dropped, wasm_i32x4_splat (0x10000000))))
        return ydsp_f32x4_fma_lanes (a, b, c);

    return wasm_i64x2_shuffle (wasm_f32x4_demote_f64x2_zero (low), wasm_f32x4_demote_f64x2_zero (high), 0, 2);
}
#else
#define ydsp_f32x4_fma ydsp_f32x4_fma_lanes
#endif

#define ydsp_f32x4_fmsub(a, b, c) ydsp_f32x4_fma (ydsp_f32x4_neg (a), (b), (c))
#define ydsp_f32x4_contract_fma(a, b, c) ydsp_f32x4_add (ydsp_f32x4_mul ((a), (b)), (c))
#define ydsp_f32x4_contract_fmsub(a, b, c) ydsp_f32x4_sub ((c), ydsp_f32x4_mul ((a), (b)))
#else
#define ydsp_f32x4_contract_fma ydsp_f32x4_fma
#define ydsp_f32x4_contract_fmsub ydsp_f32x4_fmsub
#endif

#define ydsp_i32x4_ne(a, b) ydsp_i32x4_not (ydsp_i32x4_eq ((a), (b)))
#define ydsp_i32x4_le(a, b) ydsp_i32x4_not (ydsp_i32x4_gt ((a), (b)))
#define ydsp_i32x4_ge(a, b) ydsp_i32x4_not (ydsp_i32x4_lt ((a), (b)))

YDSP_KERNEL_I32_LANES_2 (ydsp_i32x4_add_sat, ydsp_add_sat_i32 (x[k], y[k]))
YDSP_KERNEL_I32_LANES_2 (ydsp_i32x4_sub_sat, ydsp_sub_sat_i32 (x[k], y[k]))
YDSP_KERNEL_I32_LANES_2 (ydsp_i32x4_mul_sat, ydsp_mul_sat_i32 (x[k], y[k]))
YDSP_KERNEL_I32_LANES_2 (ydsp_i32x4_shl_lanes, ydsp_shl_i32 (x[k], y[k]))
YDSP_KERNEL_I32_LANES_2 (ydsp_i32x4_shr_lanes, ydsp_shr_i32 (x[k], y[k]))
YDSP_KERNEL_I32_LANES_1 (ydsp_i32x4_neg, ydsp_neg_i32 (x[k]))
YDSP_KERNEL_I32_LANES_1 (ydsp_i32x4_abs, ydsp_abs_i32 (x[k]))

#if YDSP_KERNEL_SIMD_NEON
#define ydsp_f32x4_extract(a, lane) vgetq_lane_f32 ((a), (lane))
#define ydsp_f32x4_insert(a, lane, value) vsetq_lane_f32 ((value), (a), (lane))
#define ydsp_f32x4_splat_lane(a, lane) vdupq_laneq_f32 ((a), (lane))
#define ydsp_f32x4_slide(a, b) vextq_f32 ((a), (b), 3)
#elif YDSP_KERNEL_SIMD_SSE41
#define ydsp_f32x4_extract(a, lane) ydsp_f32_from_bits (_mm_extract_ps ((a), (lane)))
#define ydsp_f32x4_insert(a, lane, value) _mm_insert_ps ((a), _mm_set_ss (value), (lane) << 4)
#define ydsp_f32x4_splat_lane(a, lane) _mm_shuffle_ps ((a), (a), _MM_SHUFFLE (lane, lane, lane, lane))
#define ydsp_f32x4_slide(a, b) _mm_castsi128_ps (_mm_alignr_epi8 (_mm_castps_si128 (b), _mm_castps_si128 (a), 12))
#elif YDSP_KERNEL_SIMD_WASM
#define ydsp_f32x4_extract(a, lane) wasm_f32x4_extract_lane ((a), (lane))
#define ydsp_f32x4_insert(a, lane, value) wasm_f32x4_replace_lane ((a), (lane), (value))
#define ydsp_f32x4_splat_lane(a, lane) wasm_f32x4_splat (ydsp_f32x4_extract (a, lane))
#define ydsp_f32x4_slide(a, b) wasm_i32x4_shuffle ((a), (b), 3, 4, 5, 6)
#else
#define ydsp_f32x4_splat_lane(a, lane) ydsp_f32x4_splat (ydsp_f32x4_extract (a, lane))
static inline float ydsp_f32x4_extract (ydsp_f32x4 a, int lane)
{
    float x[4];
    ydsp_f32x4_store (x, a);
    return x[lane];
}

static inline ydsp_f32x4 ydsp_f32x4_insert (ydsp_f32x4 a, int lane, float value)
{
    float x[4];
    ydsp_f32x4_store (x, a);
    x[lane] = value;
    return ydsp_f32x4_load (x);
}

static inline ydsp_f32x4 ydsp_f32x4_slide (ydsp_f32x4 a, ydsp_f32x4 b)
{
    float x[8];
    ydsp_f32x4_store (x, a);
    ydsp_f32x4_store (x + 4, b);
    return ydsp_f32x4_load (x + 3);
}
#endif

#if YDSP_KERNEL_SIMD_NEON
#define ydsp_f32x4_deinterleave(a, b, odd) ((odd) ? vuzp2q_f32 ((a), (b)) : vuzp1q_f32 ((a), (b)))
#define ydsp_f32x4_interleave(a, b, high) ((high) ? vzip2q_f32 ((a), (b)) : vzip1q_f32 ((a), (b)))
#elif YDSP_KERNEL_SIMD_SSE2
#define ydsp_f32x4_deinterleave(a, b, odd) _mm_shuffle_ps ((a), (b), (odd) ? 0xDD : 0x88)
#define ydsp_f32x4_interleave(a, b, high) ((high) ? _mm_unpackhi_ps ((a), (b)) : _mm_unpacklo_ps ((a), (b)))
#elif YDSP_KERNEL_SIMD_WASM
#define ydsp_f32x4_deinterleave(a, b, odd) wasm_i32x4_shuffle ((a), (b), (odd), 2 + (odd), 4 + (odd), 6 + (odd))
#define ydsp_f32x4_interleave(a, b, high) wasm_i32x4_shuffle ((a), (b), 2 * (high), 4 + 2 * (high), 1 + 2 * (high), 5 + 2 * (high))
#else
static inline ydsp_f32x4 ydsp_f32x4_deinterleave (ydsp_f32x4 a, ydsp_f32x4 b, int odd)
{
    float x[8];
    ydsp_f32x4_store (x, a);
    ydsp_f32x4_store (x + 4, b);
    const float y[4] = { x[odd], x[2 + odd], x[4 + odd], x[6 + odd] };
    return ydsp_f32x4_load (y);
}

static inline ydsp_f32x4 ydsp_f32x4_interleave (ydsp_f32x4 a, ydsp_f32x4 b, int high)
{
    float x[4], y[4];
    ydsp_f32x4_store (x, a);
    ydsp_f32x4_store (y, b);
    const int i = 2 * high;
    const float z[4] = { x[i], y[i], x[i + 1], y[i + 1] };
    return ydsp_f32x4_load (z);
}
#endif

// Lane k is base + k.
static inline ydsp_f32x4 ydsp_f32x4_ramp (float base)
{
    static const float offsets[4] = { 0.0f, 1.0f, 2.0f, 3.0f };
    return ydsp_f32x4_add (ydsp_f32x4_splat (base), ydsp_f32x4_load (offsets));
}

// The sum of the lanes, associated as the JIT of the target does.
static inline float ydsp_f32x4_reduce_add (ydsp_f32x4 a)
{
    float x[4];
    ydsp_f32x4_store (x, a);

#if YDSP_KERNEL_SIMD_WASM
    return (x[0] + x[2]) + (x[1] + x[3]);
#else
    return (x[0] + x[1]) + (x[2] + x[3]);
#endif
}

//==============================================================================
// Transcendentals of four lanes: SLEEF where the JIT calls it, at one of its
// two accuracies (u10, about 1 ULP, or u35 for fast math), the C library a
// lane at a time elsewhere.

#if YDSP_KERNEL_HAS_SLEEF
#if defined(__cplusplus)
extern "C"
{
#endif

// The functions of sleef_library, which the application links.
#define YDSP_KERNEL_SLEEF_1(name) ydsp_f32x4 name (ydsp_f32x4 a);
#define YDSP_KERNEL_SLEEF_2(name) ydsp_f32x4 name (ydsp_f32x4 a, ydsp_f32x4 b);

ydsp_f32x4 Sleef_sincosf4_u10 (ydsp_f32x4 x, ydsp_f32x4* cosine);

YDSP_KERNEL_SLEEF_1 (Sleef_sinf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_sinf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_cosf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_cosf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_tanf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_tanf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_asinf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_asinf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_acosf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_acosf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_atanf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_atanf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_sinhf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_sinhf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_coshf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_coshf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_tanhf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_tanhf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_asinhf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_acoshf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_atanhf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_expf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_exp2f4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_exp10f4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_logf4_u10)
YDSP_KERNEL_SLEEF_1 (Sleef_logf4_u35)
YDSP_KERNEL_SLEEF_1 (Sleef_log10f4_u10)
YDSP_KERNEL_SLEEF_2 (Sleef_powf4_u10)
YDSP_KERNEL_SLEEF_2 (Sleef_atan2f4_u10)
YDSP_KERNEL_SLEEF_2 (Sleef_atan2f4_u35)
YDSP_KERNEL_SLEEF_2 (Sleef_fmodf4)

#undef YDSP_KERNEL_SLEEF_1
#undef YDSP_KERNEL_SLEEF_2

#if defined(__cplusplus)
}
#endif

#define YDSP_KERNEL_MATH_1(name, sleef, scalar) \
    static inline ydsp_f32x4 name (ydsp_f32x4 a) { return sleef (a); }
#define YDSP_KERNEL_MATH_2(name, sleef, scalar) \
    static inline ydsp_f32x4 name (ydsp_f32x4 a, ydsp_f32x4 b) { return sleef (a, b); }
#else
#define YDSP_KERNEL_MATH_1(name, sleef, scalar) YDSP_KERNEL_F32_LANES_1 (name, scalar (x[k]))
#define YDSP_KERNEL_MATH_2(name, sleef, scalar) YDSP_KERNEL_F32_LANES_2 (name, scalar (x[k], y[k]))
#endif

YDSP_KERNEL_MATH_1 (ydsp_f32x4_sin_u10, Sleef_sinf4_u10, sinf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_sin_u35, Sleef_sinf4_u35, sinf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_cos_u10, Sleef_cosf4_u10, cosf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_cos_u35, Sleef_cosf4_u35, cosf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_tan_u10, Sleef_tanf4_u10, tanf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_tan_u35, Sleef_tanf4_u35, tanf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_asin_u10, Sleef_asinf4_u10, asinf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_asin_u35, Sleef_asinf4_u35, asinf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_acos_u10, Sleef_acosf4_u10, acosf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_acos_u35, Sleef_acosf4_u35, acosf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_atan_u10, Sleef_atanf4_u10, atanf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_atan_u35, Sleef_atanf4_u35, atanf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_sinh_u10, Sleef_sinhf4_u10, sinhf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_sinh_u35, Sleef_sinhf4_u35, sinhf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_cosh_u10, Sleef_coshf4_u10, coshf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_cosh_u35, Sleef_coshf4_u35, coshf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_tanh_u10, Sleef_tanhf4_u10, tanhf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_tanh_u35, Sleef_tanhf4_u35, tanhf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_asinh_u10, Sleef_asinhf4_u10, asinhf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_acosh_u10, Sleef_acoshf4_u10, acoshf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_atanh_u10, Sleef_atanhf4_u10, atanhf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_exp_u10, Sleef_expf4_u10, expf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_exp2_u10, Sleef_exp2f4_u10, exp2f)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_log_u10, Sleef_logf4_u10, logf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_log_u35, Sleef_logf4_u35, logf)
YDSP_KERNEL_MATH_1 (ydsp_f32x4_log10_u10, Sleef_log10f4_u10, log10f)
YDSP_KERNEL_MATH_2 (ydsp_f32x4_pow_u10, Sleef_powf4_u10, powf)
YDSP_KERNEL_MATH_2 (ydsp_f32x4_atan2_u10, Sleef_atan2f4_u10, atan2f)
YDSP_KERNEL_MATH_2 (ydsp_f32x4_atan2_u35, Sleef_atan2f4_u35, atan2f)
YDSP_KERNEL_MATH_2 (ydsp_f32x4_fmod_u10, Sleef_fmodf4, fmodf)

static inline ydsp_f32x4 ydsp_f32x4_sincos_u10 (ydsp_f32x4 x, ydsp_f32x4* cosine)
{
#if YDSP_KERNEL_HAS_SLEEF
    return Sleef_sincosf4_u10 (x, cosine);
#else
    *cosine = ydsp_f32x4_cos_u10 (x);
    return ydsp_f32x4_sin_u10 (x);
#endif
}

#if YDSP_KERNEL_HAS_SLEEF
YDSP_KERNEL_MATH_1 (ydsp_f32x4_exp10_u10, Sleef_exp10f4_u10, exp10f)
#else
YDSP_KERNEL_F32_LANES_1 (ydsp_f32x4_exp10_u10, powf (10.0f, x[k]))
#endif

#undef YDSP_KERNEL_MATH_1
#undef YDSP_KERNEL_MATH_2
#undef YDSP_KERNEL_F32_LANES_1
#undef YDSP_KERNEL_F32_LANES_2
#undef YDSP_KERNEL_F32_LANES_3
#undef YDSP_KERNEL_I32_LANES_1
#undef YDSP_KERNEL_I32_LANES_2

//==============================================================================
// Eight lanes are an explicit deployment choice. AVX2 alone does not imply FMA,
// except for MSVC.

#if YDSP_KERNEL_SIMD_SSE2 && defined(__AVX2__)

typedef __m256 ydsp_f32x8;
typedef __m256i ydsp_i32x8;

#define ydsp_f32x8_load(address) _mm256_loadu_ps (address)
#define ydsp_f32x8_deinterleave(a, b, odd) _mm256_castpd_ps (_mm256_permute4x64_pd (_mm256_castps_pd (_mm256_shuffle_ps ((a), (b), (odd) ? 0xDD : 0x88)), 0xD8))
#define ydsp_f32x8_interleave(a, b, high) _mm256_permute2f128_ps (_mm256_unpacklo_ps ((a), (b)), _mm256_unpackhi_ps ((a), (b)), (high) ? 0x31 : 0x20)
#define ydsp_f32x8_store(address, a) _mm256_storeu_ps ((address), (a))
#define ydsp_i32x8_load(address) _mm256_loadu_si256 ((const __m256i*) (address))
#define ydsp_i32x8_store(address, a) _mm256_storeu_si256 ((__m256i*) (address), (a))
#define ydsp_f32x8_splat(x) _mm256_set1_ps (x)
#define ydsp_i32x8_splat(x) _mm256_set1_epi32 (x)
#define ydsp_f32x8_zero() _mm256_setzero_ps()

#define ydsp_f32x8_add(a, b) _mm256_add_ps ((a), (b))
#define ydsp_f32x8_sub(a, b) _mm256_sub_ps ((a), (b))
#define ydsp_f32x8_mul(a, b) _mm256_mul_ps ((a), (b))
#define ydsp_f32x8_div(a, b) _mm256_div_ps ((a), (b))
#define ydsp_f32x8_min(a, b) _mm256_min_ps ((a), (b))
#define ydsp_f32x8_max(a, b) _mm256_max_ps ((a), (b))
#define ydsp_f32x8_sqrt(a) _mm256_sqrt_ps (a)
#define ydsp_f32x8_neg(a) _mm256_xor_ps ((a), _mm256_set1_ps (-0.0f))
#define ydsp_f32x8_abs(a) _mm256_andnot_ps (_mm256_set1_ps (-0.0f), (a))
#define ydsp_f32x8_floor(a) _mm256_round_ps ((a), _MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC)
#define ydsp_f32x8_ceil(a) _mm256_round_ps ((a), _MM_FROUND_TO_POS_INF | _MM_FROUND_NO_EXC)
#define ydsp_f32x8_rint(a) _mm256_round_ps ((a), _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC)

#define ydsp_f32x8_eq(a, b) _mm256_castps_si256 (_mm256_cmp_ps ((a), (b), _CMP_EQ_OQ))
#define ydsp_f32x8_ne(a, b) _mm256_castps_si256 (_mm256_cmp_ps ((a), (b), _CMP_NEQ_UQ))
#define ydsp_f32x8_lt(a, b) _mm256_castps_si256 (_mm256_cmp_ps ((a), (b), _CMP_LT_OQ))
#define ydsp_f32x8_le(a, b) _mm256_castps_si256 (_mm256_cmp_ps ((a), (b), _CMP_LE_OQ))
#define ydsp_f32x8_gt(a, b) _mm256_castps_si256 (_mm256_cmp_ps ((a), (b), _CMP_GT_OQ))
#define ydsp_f32x8_ge(a, b) _mm256_castps_si256 (_mm256_cmp_ps ((a), (b), _CMP_GE_OQ))

#define ydsp_i32x8_add(a, b) _mm256_add_epi32 ((a), (b))
#define ydsp_i32x8_sub(a, b) _mm256_sub_epi32 ((a), (b))
#define ydsp_i32x8_mul(a, b) _mm256_mullo_epi32 ((a), (b))
#define ydsp_i32x8_min(a, b) _mm256_min_epi32 ((a), (b))
#define ydsp_i32x8_max(a, b) _mm256_max_epi32 ((a), (b))
#define ydsp_i32x8_and(a, b) _mm256_and_si256 ((a), (b))
#define ydsp_i32x8_or(a, b) _mm256_or_si256 ((a), (b))
#define ydsp_i32x8_xor(a, b) _mm256_xor_si256 ((a), (b))
#define ydsp_i32x8_not(a) _mm256_xor_si256 ((a), _mm256_set1_epi32 (-1))
#define ydsp_i32x8_shl(a, count) _mm256_sll_epi32 ((a), _mm_cvtsi32_si128 ((count) & 31))
#define ydsp_i32x8_shr(a, count) _mm256_sra_epi32 ((a), _mm_cvtsi32_si128 ((count) & 31))
#define ydsp_i32x8_shl_lanes(a, b) _mm256_sllv_epi32 ((a), _mm256_and_si256 ((b), _mm256_set1_epi32 (31)))
#define ydsp_i32x8_shr_lanes(a, b) _mm256_srav_epi32 ((a), _mm256_and_si256 ((b), _mm256_set1_epi32 (31)))
#define ydsp_i32x8_eq(a, b) _mm256_cmpeq_epi32 ((a), (b))
#define ydsp_i32x8_lt(a, b) _mm256_cmpgt_epi32 ((b), (a))
#define ydsp_i32x8_gt(a, b) _mm256_cmpgt_epi32 ((a), (b))
#define ydsp_i32x8_ne(a, b) ydsp_i32x8_not (ydsp_i32x8_eq ((a), (b)))
#define ydsp_i32x8_le(a, b) ydsp_i32x8_not (ydsp_i32x8_gt ((a), (b)))
#define ydsp_i32x8_ge(a, b) ydsp_i32x8_not (ydsp_i32x8_lt ((a), (b)))

static inline ydsp_i32x8 ydsp_i32x8_ltu (ydsp_i32x8 a, ydsp_i32x8 b)
{
    const __m256i bias = _mm256_set1_epi32 (INT32_MIN);
    return ydsp_i32x8_lt (_mm256_xor_si256 (a, bias), _mm256_xor_si256 (b, bias));
}

static inline ydsp_i32x8 ydsp_i32x8_select (ydsp_i32x8 mask, ydsp_i32x8 a, ydsp_i32x8 b)
{
    return _mm256_or_si256 (_mm256_and_si256 (mask, a), _mm256_andnot_si256 (mask, b));
}

static inline ydsp_f32x8 ydsp_f32x8_select (ydsp_i32x8 mask, ydsp_f32x8 a, ydsp_f32x8 b)
{
    return _mm256_castsi256_ps (ydsp_i32x8_select (mask, _mm256_castps_si256 (a), _mm256_castps_si256 (b)));
}

#define ydsp_f32x8_from_i32x8(a) _mm256_cvtepi32_ps (a)
#define ydsp_i32x8_from_f32x8_bounded(a) _mm256_cvttps_epi32 (a)
#define ydsp_i32x8_cast_f32x8(a) _mm256_castps_si256 (a)
#define ydsp_f32x8_cast_i32x8(a) _mm256_castsi256_ps (a)

static inline ydsp_i32x8 ydsp_i32x8_from_f32x8 (ydsp_f32x8 a)
{
    const __m256i overflow = ydsp_f32x8_ge (a, _mm256_set1_ps (2147483648.0f));
    return _mm256_and_si256 (_mm256_xor_si256 (_mm256_cvttps_epi32 (a), overflow), ydsp_f32x8_eq (a, a));
}

static inline ydsp_i32x8 ydsp_i32x8_neg (ydsp_i32x8 a)
{
    return ydsp_i32x8_sub (_mm256_setzero_si256(), ydsp_i32x8_max (a, _mm256_set1_epi32 (-INT32_MAX)));
}

static inline ydsp_i32x8 ydsp_i32x8_abs (ydsp_i32x8 a)
{
    return ydsp_i32x8_max (a, ydsp_i32x8_neg (a));
}

#define YDSP_KERNEL_I32_SAT_8(op)                                                                 \
    static inline ydsp_i32x8 ydsp_i32x8_##op (ydsp_i32x8 a, ydsp_i32x8 b)                           \
    {                                                                                              \
        const __m128i lo = ydsp_i32x4_##op (_mm256_castsi256_si128 (a), _mm256_castsi256_si128 (b)); \
        const __m128i hi = ydsp_i32x4_##op (_mm256_extracti128_si256 (a, 1), _mm256_extracti128_si256 (b, 1)); \
        return _mm256_inserti128_si256 (_mm256_castsi128_si256 (lo), hi, 1);                        \
    }

YDSP_KERNEL_I32_SAT_8 (add_sat)
YDSP_KERNEL_I32_SAT_8 (sub_sat)
YDSP_KERNEL_I32_SAT_8 (mul_sat)
#undef YDSP_KERNEL_I32_SAT_8

#define ydsp_f32x8_extract(a, lane) ydsp_f32x4_extract (_mm256_extractf128_ps ((a), (lane) >> 2), (lane) & 3)
#define ydsp_f32x8_insert(a, lane, value) _mm256_blend_ps ((a), _mm256_set1_ps (value), 1 << (lane))

static inline ydsp_f32x8 ydsp_f32x8_ramp (float base)
{
    return _mm256_add_ps (_mm256_set1_ps (base), _mm256_setr_ps (0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f));
}

// The AVX2 JIT adds corresponding lanes before reducing adjacent pairs.
static inline float ydsp_f32x8_reduce_add (ydsp_f32x8 a)
{
    return ydsp_f32x4_reduce_add (_mm_add_ps (_mm256_castps256_ps128 (a), _mm256_extractf128_ps (a, 1)));
}

// The linked SLEEF ABI takes four lanes. Keep its accuracy policy and the
// same per-lane C library fallback when SLEEF is not linked.
#define YDSP_KERNEL_LO(a) _mm256_castps256_ps128 (a)
#define YDSP_KERNEL_HI(a) _mm256_extractf128_ps ((a), 1)
#define YDSP_KERNEL_JOIN(lo, hi) _mm256_insertf128_ps (_mm256_castps128_ps256 (lo), (hi), 1)

#if YDSP_KERNEL_HAS_FMA
#define ydsp_f32x8_fma(a, b, c) _mm256_fmadd_ps ((a), (b), (c))
#define ydsp_f32x8_fmsub(a, b, c) _mm256_fnmadd_ps ((a), (b), (c))
#define ydsp_f32x8_contract_fma ydsp_f32x8_fma
#define ydsp_f32x8_contract_fmsub ydsp_f32x8_fmsub
#else
#define YDSP_KERNEL_FMA_8(op)                                                                     \
    static inline ydsp_f32x8 ydsp_f32x8_##op (ydsp_f32x8 a, ydsp_f32x8 b, ydsp_f32x8 c)             \
    {                                                                                              \
        const __m128 lo = ydsp_f32x4_##op (YDSP_KERNEL_LO (a), YDSP_KERNEL_LO (b), YDSP_KERNEL_LO (c)); \
        const __m128 hi = ydsp_f32x4_##op (YDSP_KERNEL_HI (a), YDSP_KERNEL_HI (b), YDSP_KERNEL_HI (c)); \
        return YDSP_KERNEL_JOIN (lo, hi);                                                          \
    }
YDSP_KERNEL_FMA_8 (fma)
YDSP_KERNEL_FMA_8 (fmsub)
#undef YDSP_KERNEL_FMA_8
#define ydsp_f32x8_contract_fma(a, b, c) ydsp_f32x8_add (ydsp_f32x8_mul ((a), (b)), (c))
#define ydsp_f32x8_contract_fmsub(a, b, c) ydsp_f32x8_sub ((c), ydsp_f32x8_mul ((a), (b)))
#endif

#define YDSP_KERNEL_MATH_8_1(op)                                                   \
    static inline ydsp_f32x8 ydsp_f32x8_##op (ydsp_f32x8 a)                         \
    {                                                                              \
        const __m128 lo = ydsp_f32x4_##op (YDSP_KERNEL_LO (a));                     \
        const __m128 hi = ydsp_f32x4_##op (YDSP_KERNEL_HI (a));                     \
        return YDSP_KERNEL_JOIN (lo, hi);                                          \
    }
#define YDSP_KERNEL_MATH_8_2(op)                                                   \
    static inline ydsp_f32x8 ydsp_f32x8_##op (ydsp_f32x8 a, ydsp_f32x8 b)          \
    {                                                                              \
        const __m128 lo = ydsp_f32x4_##op (YDSP_KERNEL_LO (a), YDSP_KERNEL_LO (b)); \
        const __m128 hi = ydsp_f32x4_##op (YDSP_KERNEL_HI (a), YDSP_KERNEL_HI (b)); \
        return YDSP_KERNEL_JOIN (lo, hi);                                          \
    }

YDSP_KERNEL_MATH_8_1 (sin_u10)
YDSP_KERNEL_MATH_8_1 (sin_u35)
YDSP_KERNEL_MATH_8_1 (cos_u10)
YDSP_KERNEL_MATH_8_1 (cos_u35)
YDSP_KERNEL_MATH_8_1 (tan_u10)
YDSP_KERNEL_MATH_8_1 (tan_u35)
YDSP_KERNEL_MATH_8_1 (asin_u10)
YDSP_KERNEL_MATH_8_1 (asin_u35)
YDSP_KERNEL_MATH_8_1 (acos_u10)
YDSP_KERNEL_MATH_8_1 (acos_u35)
YDSP_KERNEL_MATH_8_1 (atan_u10)
YDSP_KERNEL_MATH_8_1 (atan_u35)
YDSP_KERNEL_MATH_8_1 (sinh_u10)
YDSP_KERNEL_MATH_8_1 (sinh_u35)
YDSP_KERNEL_MATH_8_1 (cosh_u10)
YDSP_KERNEL_MATH_8_1 (cosh_u35)
YDSP_KERNEL_MATH_8_1 (tanh_u10)
YDSP_KERNEL_MATH_8_1 (tanh_u35)
YDSP_KERNEL_MATH_8_1 (asinh_u10)
YDSP_KERNEL_MATH_8_1 (acosh_u10)
YDSP_KERNEL_MATH_8_1 (atanh_u10)
YDSP_KERNEL_MATH_8_1 (exp_u10)
YDSP_KERNEL_MATH_8_1 (exp2_u10)
YDSP_KERNEL_MATH_8_1 (exp10_u10)
YDSP_KERNEL_MATH_8_1 (log_u10)
YDSP_KERNEL_MATH_8_1 (log_u35)
YDSP_KERNEL_MATH_8_1 (log10_u10)
YDSP_KERNEL_MATH_8_2 (pow_u10)
YDSP_KERNEL_MATH_8_2 (atan2_u10)
YDSP_KERNEL_MATH_8_2 (atan2_u35)
YDSP_KERNEL_MATH_8_2 (fmod_u10)

#undef YDSP_KERNEL_MATH_8_1
#undef YDSP_KERNEL_MATH_8_2
#undef YDSP_KERNEL_LO
#undef YDSP_KERNEL_HI
#undef YDSP_KERNEL_JOIN
#endif

//==============================================================================
// What a kernel calls of the runtime. C++ declares them with the types of the
// queues, in yup_YdspAbi.h.

#if ! defined(__cplusplus)
void ydspCommitOutputEvent (void* queue, int64_t shapeTag, int32_t sampleOffset, int32_t endpointIndex);
void ydspTraceInt (void* queue, int32_t slot, int64_t value);
void ydspTraceFloat (void* queue, int32_t slot, double value);
void ydspTraceCommit (void* queue, int32_t site);
#endif
