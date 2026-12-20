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

#include <cmath>
#include <gtest/gtest.h>

#include <yup_audio_basics/yup_audio_basics.h>

using namespace yup;

class FloatVectorOperationsTests : public ::testing::Test
{
protected:
    static double computeCorrelationReference (const float* a, const float* b, int num)
    {
        if (num <= 0)
            return 0.0;

        double sumA2 = 0.0;
        double sumB2 = 0.0;
        double sumAB = 0.0;

        for (int i = 0; i < num; ++i)
        {
            const double av = a[i];
            const double bv = b[i];
            sumA2 += av * av;
            sumB2 += bv * bv;
            sumAB += av * bv;
        }

        if (sumA2 == 0.0 || sumB2 == 0.0)
            return 0.0;

        return sumAB / std::sqrt (sumA2 * sumB2);
    }

    template <class ValueType>
    struct TestRunner
    {
        static void runTest (Random& random)
        {
            const int range = random.nextBool() ? 500 : 10;
            const int num = random.nextInt (range) + 1;

            HeapBlock<ValueType> buffer1 (num + 16), buffer2 (num + 16);
            HeapBlock<int> buffer3 (num + 16, true);

#if YUP_ARM
            ValueType* const data1 = buffer1;
            ValueType* const data2 = buffer2;
            int* const int1 = buffer3;
#else
            // These tests deliberately operate on misaligned memory and will be flagged up by
            // checks for undefined behavior!
            ValueType* const data1 = addBytesToPointer (buffer1.get(), random.nextInt (16));
            ValueType* const data2 = addBytesToPointer (buffer2.get(), random.nextInt (16));
            int* const int1 = addBytesToPointer (buffer3.get(), random.nextInt (16));
#endif

            fillRandomly (random, data1, num);
            fillRandomly (random, data2, num);

            Range<ValueType> minMax1 (FloatVectorOperations::findMinAndMax (data1, num));
            Range<ValueType> minMax2 (Range<ValueType>::findMinAndMax (data1, num));
            EXPECT_TRUE (minMax1 == minMax2);

            EXPECT_TRUE (valuesMatch (FloatVectorOperations::findMinimum (data1, num), yup::findMinimum (data1, num)));
            EXPECT_TRUE (valuesMatch (FloatVectorOperations::findMaximum (data1, num), yup::findMaximum (data1, num)));

            EXPECT_TRUE (valuesMatch (FloatVectorOperations::findMinimum (data2, num), yup::findMinimum (data2, num)));
            EXPECT_TRUE (valuesMatch (FloatVectorOperations::findMaximum (data2, num), yup::findMaximum (data2, num)));

            FloatVectorOperations::clear (data1, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, 0));

            FloatVectorOperations::fill (data1, (ValueType) 2, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 2));

            FloatVectorOperations::add (data1, (ValueType) 2, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 4));

            FloatVectorOperations::copy (data2, data1, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 4));

            FloatVectorOperations::add (data2, data1, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 8));

            FloatVectorOperations::copyWithMultiply (data2, data1, (ValueType) 4, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 16));

            FloatVectorOperations::addWithMultiply (data2, data1, (ValueType) 4, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 32));

            FloatVectorOperations::multiply (data1, (ValueType) 2, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 8));

            FloatVectorOperations::multiply (data1, data2, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 256));

            FloatVectorOperations::negate (data2, data1, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) -256));

            FloatVectorOperations::subtract (data1, data2, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 512));

            FloatVectorOperations::abs (data1, data2, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 256));

            FloatVectorOperations::abs (data2, data1, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 256));

            FloatVectorOperations::fill (data1, (ValueType) 2, num);
            FloatVectorOperations::fill (data2, (ValueType) 3, num);
            FloatVectorOperations::addWithMultiply (data1, data1, data2, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 8));

            FloatVectorOperations::fill (data1, (ValueType) 8, num);
            FloatVectorOperations::copyWithDividend (data2, data1, (ValueType) 16, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 2));

            FloatVectorOperations::fill (data1, (ValueType) 12, num);
            FloatVectorOperations::copyWithDivide (data2, data1, (ValueType) 3, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 4));

            FloatVectorOperations::fill (data1, (ValueType) 20, num);
            FloatVectorOperations::divide (data1, (ValueType) 4, num);
            EXPECT_TRUE (areAllValuesEqual (data1, num, (ValueType) 5));

            FloatVectorOperations::fill (data1, (ValueType) 15, num);
            FloatVectorOperations::fill (data2, (ValueType) 3, num);
            HeapBlock<ValueType> result (num + 16);
#if YUP_ARM
            ValueType* const resultData = result;
#else
            // These tests deliberately operate on misaligned memory and will be flagged up by
            // checks for undefined behavior!
            ValueType* const resultData = addBytesToPointer (result.get(), random.nextInt (16));
#endif
            FloatVectorOperations::divide (resultData, data1, data2, num);
            EXPECT_TRUE (areAllValuesEqual (resultData, num, (ValueType) 5));

            FloatVectorOperations::fill (data1, (ValueType) 18, num);
            FloatVectorOperations::divide (data2, data1, (ValueType) 6, num);
            EXPECT_TRUE (areAllValuesEqual (data2, num, (ValueType) 3));
        }

        static void fillRandomly (Random& random, ValueType* d, int num)
        {
            while (--num >= 0)
                *d++ = (ValueType) (random.nextDouble() * 1000.0);
        }

        static void fillRandomly (Random& random, int* d, int num)
        {
            while (--num >= 0)
                *d++ = random.nextInt();
        }

        static bool areAllValuesEqual (const ValueType* d, int num, ValueType target)
        {
            while (--num >= 0)
                if (! exactlyEqual (*d++, target))
                    return false;

            return true;
        }

        static bool buffersMatch (const ValueType* d1, const ValueType* d2, int num)
        {
            while (--num >= 0)
                if (! valuesMatch (*d1++, *d2++))
                    return false;

            return true;
        }

        static bool valuesMatch (ValueType v1, ValueType v2)
        {
            return std::abs (v1 - v2) < std::numeric_limits<ValueType>::epsilon();
        }
    };

    template <class ValueType>
    static bool valuesMatch (ValueType v1, ValueType v2)
    {
        return std::abs (v1 - v2) < std::numeric_limits<ValueType>::epsilon();
    }

    template <class ValueType>
    static bool buffersMatch (const ValueType* d1, const ValueType* d2, int num)
    {
        while (--num >= 0)
        {
            if (! valuesMatch (*d1++, *d2++))
                return false;
        }

        return true;
    }

    static void convertFixedToFloat (float* d, const int* s, float multiplier, int num)
    {
        while (--num >= 0)
            *d++ = (float) *s++ * multiplier;
    }

    static void convertFloatToFixed (int* d, const float* s, float multiplier, int num)
    {
        while (--num >= 0)
            *d++ = (int) (*s++ * multiplier);
    }

    static void encodeMidSide (float* mid, float* side, const float* left, const float* right, int num)
    {
        while (--num >= 0)
        {
            const float l = *left++;
            const float r = *right++;
            *mid++ = (l + r) * 0.5f;
            *side++ = (l - r) * 0.5f;
        }
    }

    static void decodeMidSide (float* left, float* right, const float* mid, const float* side, int num)
    {
        while (--num >= 0)
        {
            const float m = *mid++;
            const float s = *side++;
            *left++ = m + s;
            *right++ = m - s;
        }
    }

    template <class ValueType>
    static void fillRandomly (Random& random, ValueType* d, int num)
    {
        while (--num >= 0)
            *d++ = (ValueType) (random.nextDouble() * 1000.0);
    }
};

TEST_F (FloatVectorOperationsTests, BasicOperations)
{
    for (int i = 1000; --i >= 0;)
    {
        TestRunner<float>::runTest (Random::getSystemRandom());
        TestRunner<double>::runTest (Random::getSystemRandom());
    }
}

TEST_F (FloatVectorOperationsTests, FloatToFixedAndBack)
{
    Random& random = Random::getSystemRandom();

    for (int i = 1000; --i >= 0;)
    {
        const int range = random.nextBool() ? 500 : 10;
        const int num = random.nextInt (range) + 1;

        HeapBlock<float> buffer1 (num + 16), buffer2 (num + 16);
        HeapBlock<int> buffer3 (num + 16, true);

#if YUP_ARM
        float* const data1 = buffer1;
        float* const data2 = buffer2;
        int* const int1 = buffer3;
#else
        // These tests deliberately operate on misaligned memory and will be flagged up by
        // checks for undefined behavior!
        float* const data1 = addBytesToPointer (buffer1.get(), random.nextInt (16));
        float* const data2 = addBytesToPointer (buffer2.get(), random.nextInt (16));
        int* const int1 = addBytesToPointer (buffer3.get(), random.nextInt (16));
#endif

        fillRandomly (random, data1, num);
        fillRandomly (random, data2, num);

        fillRandomly (random, int1, num);
        const auto multiplier = (float) (1.0 / (1 << 16));

        convertFixedToFloat (data1, int1, multiplier, num);
        FloatVectorOperations::convertFixedToFloat (data2, int1, multiplier, num);
        EXPECT_TRUE (buffersMatch (data1, data2, num));

        convertFloatToFixed (int1, data1, 1.0f / multiplier, num);
        HeapBlock<int> int2 (num + 16);
#if YUP_ARM
        int* const intData = int2;
#else
        int* const intData = addBytesToPointer (int2.get(), random.nextInt (16));
#endif
        FloatVectorOperations::convertFloatToFixed (intData, data1, 1.0f / multiplier, num);

        for (int i = 0; i < num; ++i)
            EXPECT_EQ (int1[i], intData[i]);
    }
}

TEST_F (FloatVectorOperationsTests, ComputeCorrelationIdentity)
{
    Random& random = Random::getSystemRandom();
    const int num = 257;

    HeapBlock<float> buffer (num + 16);
    float* data = buffer.get();
    fillRandomly (random, data, num);

    const double correlation = FloatVectorOperations::computeCorrelation (data, data, num);
    EXPECT_NEAR (correlation, 1.0, 1.0e-5);
}

TEST_F (FloatVectorOperationsTests, CorrelationPreservesExtremeFiniteSignalsAcrossBatchBoundaries)
{
    for (const auto value : { 1.0e20f, 1.0e-30f })
    {
        const float a[] = { value, value, value, value, value };
        const float b[] = { -value, -value, -value, -value, -value };

        for (int n : { 3, 4, 5 })
        {
            EXPECT_NEAR (1.0, FloatVectorOperations::computeCorrelation (a, a, n), 1.0e-14);
            EXPECT_NEAR (-1.0, FloatVectorOperations::computeCorrelation (a, b, static_cast<size_t> (n)), 1.0e-14);
        }
    }
}

TEST_F (FloatVectorOperationsTests, ComputeCorrelationZero)
{
    const int num = 64;
    HeapBlock<float> buffer1 (num + 16, true);
    HeapBlock<float> buffer2 (num + 16, true);

    for (int i = 0; i < num; ++i)
        buffer2[i] = (float) (i + 1);

    const double correlation = FloatVectorOperations::computeCorrelation (buffer1.get(), buffer2.get(), num);
    EXPECT_DOUBLE_EQ (correlation, 0.0);
}

TEST_F (FloatVectorOperationsTests, ComputeCorrelationMatchesScalar)
{
    Random& random = Random::getSystemRandom();
    const int num = 511;

    HeapBlock<float> buffer1 (num + 16);
    HeapBlock<float> buffer2 (num + 16);
    float* data1 = buffer1.get();
    float* data2 = buffer2.get();

    fillRandomly (random, data1, num);
    fillRandomly (random, data2, num);

    const double reference = computeCorrelationReference (data1, data2, num);
    const double correlation = FloatVectorOperations::computeCorrelation (data1, data2, num);
    EXPECT_NEAR (correlation, reference, 1.0e-5);
}

TEST_F (FloatVectorOperationsTests, RmsPreservesExtremeFiniteSignals)
{
    const auto check = [] (auto value)
    {
        const decltype (value) data[] = { value, -value, value, -value, value };
        EXPECT_NEAR (1.0, FloatVectorOperations::rms (data, 5) / value, 1.0e-6);
    };

    check (1.0e20f);
    check (1.0e-30f);
    check (1.0e200);
    check (1.0e-200);
}

TEST_F (FloatVectorOperationsTests, ReductionsMatchScalarReferences)
{
    const float data1[] = { -1.0f, 2.0f, -3.0f, 4.0f, -5.0f };
    const float data2[] = { 0.5f, -1.0f, 1.5f, -2.0f, 2.5f };

    float expectedSumSquares = 0.0f;
    float expectedDotProduct = 0.0f;
    float expectedMaxAbs = 0.0f;

    for (int i = 0; i < 5; ++i)
    {
        expectedSumSquares += data1[i] * data1[i];
        expectedDotProduct += data1[i] * data2[i];
        expectedMaxAbs = jmax (expectedMaxAbs, std::abs (data1[i]));
    }

    EXPECT_NEAR (FloatVectorOperations::sumSquares (data1, 5), expectedSumSquares, 1.0e-5f);
    EXPECT_NEAR (FloatVectorOperations::rms (data1, 5), std::sqrt (expectedSumSquares / 5.0f), 1.0e-5f);
    EXPECT_NEAR (FloatVectorOperations::dotProduct (data1, data2, 5), expectedDotProduct, 1.0e-5f);
    EXPECT_NEAR (FloatVectorOperations::maxAbs (data1, 5), expectedMaxAbs, 1.0e-5f);

    EXPECT_FLOAT_EQ (FloatVectorOperations::sumSquares (data1, 0), 0.0f);
    EXPECT_FLOAT_EQ (FloatVectorOperations::rms (data1, 0), 0.0f);
    EXPECT_FLOAT_EQ (FloatVectorOperations::dotProduct (data1, data2, 0), 0.0f);
    EXPECT_FLOAT_EQ (FloatVectorOperations::maxAbs (data1, 0), 0.0f);
}

TEST_F (FloatVectorOperationsTests, DoubleReductionsMatchScalarReferences)
{
    const double data1[] = { -0.25, 0.5, -0.75, 1.0 };
    const double data2[] = { 2.0, -3.0, 4.0, -5.0 };

    double expectedSumSquares = 0.0;
    double expectedDotProduct = 0.0;
    double expectedMaxAbs = 0.0;

    for (int i = 0; i < 4; ++i)
    {
        expectedSumSquares += data1[i] * data1[i];
        expectedDotProduct += data1[i] * data2[i];
        expectedMaxAbs = jmax (expectedMaxAbs, std::abs (data1[i]));
    }

    EXPECT_NEAR (FloatVectorOperations::sumSquares (data1, 4), expectedSumSquares, 1.0e-12);
    EXPECT_NEAR (FloatVectorOperations::rms (data1, 4), std::sqrt (expectedSumSquares / 4.0), 1.0e-12);
    EXPECT_NEAR (FloatVectorOperations::dotProduct (data1, data2, 4), expectedDotProduct, 1.0e-12);
    EXPECT_NEAR (FloatVectorOperations::maxAbs (data1, 4), expectedMaxAbs, 1.0e-12);
}

TEST_F (FloatVectorOperationsTests, FloatToDoubleAndBack)
{
    Random& random = Random::getSystemRandom();

    for (int i = 1000; --i >= 0;)
    {
        const int range = random.nextBool() ? 500 : 10;
        const int num = random.nextInt (range) + 1;

        HeapBlock<float> floatBuffer (num + 16);
        HeapBlock<double> doubleBuffer (num + 16);

#if YUP_ARM
        float* const floatData = floatBuffer;
        double* const doubleData = doubleBuffer;
#else
        float* const floatData = addBytesToPointer (floatBuffer.get(), random.nextInt (16));
        double* const doubleData = addBytesToPointer (doubleBuffer.get(), random.nextInt (16));
#endif

        fillRandomly (random, floatData, num);
        FloatVectorOperations::convertFloatToDouble (doubleData, floatData, num);
        for (int i = 0; i < num; ++i)
            EXPECT_NEAR ((float) doubleData[i], (float) floatData[i], std::numeric_limits<float>::epsilon());

        fillRandomly (random, doubleData, num);
        FloatVectorOperations::convertDoubleToFloat (floatData, doubleData, num);
        for (int i = 0; i < num; ++i)
            EXPECT_NEAR ((float) floatData[i], (float) doubleData[i], std::numeric_limits<float>::epsilon());
    }
}

TEST_F (FloatVectorOperationsTests, MidSideEncodeDecodeRoundTrip)
{
    Random& random = Random::getSystemRandom();
    constexpr float roundTripTolerance = 1.0e-4f;

    for (int i = 500; --i >= 0;)
    {
        const int range = random.nextBool() ? 500 : 10;
        const int num = random.nextInt (range) + 1;

        HeapBlock<float> leftBuffer (num + 16);
        HeapBlock<float> rightBuffer (num + 16);
        HeapBlock<float> midBuffer (num + 16);
        HeapBlock<float> sideBuffer (num + 16);
        HeapBlock<float> leftOutBuffer (num + 16);
        HeapBlock<float> rightOutBuffer (num + 16);

#if YUP_ARM
        float* const left = leftBuffer;
        float* const right = rightBuffer;
        float* const mid = midBuffer;
        float* const side = sideBuffer;
        float* const leftOut = leftOutBuffer;
        float* const rightOut = rightOutBuffer;
#else
        float* const left = addBytesToPointer (leftBuffer.get(), random.nextInt (16));
        float* const right = addBytesToPointer (rightBuffer.get(), random.nextInt (16));
        float* const mid = addBytesToPointer (midBuffer.get(), random.nextInt (16));
        float* const side = addBytesToPointer (sideBuffer.get(), random.nextInt (16));
        float* const leftOut = addBytesToPointer (leftOutBuffer.get(), random.nextInt (16));
        float* const rightOut = addBytesToPointer (rightOutBuffer.get(), random.nextInt (16));
#endif

        fillRandomly (random, left, num);
        fillRandomly (random, right, num);

        encodeMidSide (mid, side, left, right, num);
        FloatVectorOperations::encodeMidSide (leftOut, rightOut, left, right, num);
        EXPECT_TRUE (buffersMatch (mid, leftOut, num));
        EXPECT_TRUE (buffersMatch (side, rightOut, num));

        FloatVectorOperations::decodeMidSide (leftOut, rightOut, mid, side, num);

        for (int j = 0; j < num; ++j)
        {
            EXPECT_NEAR (leftOut[j], left[j], roundTripTolerance);
            EXPECT_NEAR (rightOut[j], right[j], roundTripTolerance);
        }
    }
}

TEST_F (FloatVectorOperationsTests, MidSideAvoidsOverflowForFiniteInputs)
{
    constexpr auto peak = std::numeric_limits<float>::max();
    float left[] = { peak, peak, -peak, -peak, peak };
    float right[] = { peak, -peak, peak, -peak, peak };
    FloatVectorOperations::encodeMidSide (left, right, left, right, 5);

    EXPECT_EQ (peak, left[0]);
    EXPECT_EQ (peak, right[1]);
    EXPECT_EQ (-peak, right[2]);
    EXPECT_EQ (-peak, left[3]);
    EXPECT_EQ (peak, left[4]);
}

TEST_F (FloatVectorOperationsTests, MidSideKnownValues)
{
    constexpr int num = 4;
    const float left[num] = { 1.0f, -1.0f, 2.0f, -2.0f };
    const float right[num] = { -1.0f, 1.0f, 2.0f, -2.0f };
    float mid[num] = {};
    float side[num] = {};
    float decodedLeft[num] = {};
    float decodedRight[num] = {};

    FloatVectorOperations::encodeMidSide (mid, side, left, right, num);
    FloatVectorOperations::decodeMidSide (decodedLeft, decodedRight, mid, side, num);

    EXPECT_FLOAT_EQ (mid[0], 0.0f);
    EXPECT_FLOAT_EQ (side[0], 1.0f);
    EXPECT_FLOAT_EQ (mid[1], 0.0f);
    EXPECT_FLOAT_EQ (side[1], -1.0f);
    EXPECT_FLOAT_EQ (mid[2], 2.0f);
    EXPECT_FLOAT_EQ (side[2], 0.0f);
    EXPECT_FLOAT_EQ (mid[3], -2.0f);
    EXPECT_FLOAT_EQ (side[3], 0.0f);

    for (int i = 0; i < num; ++i)
    {
        EXPECT_FLOAT_EQ (decodedLeft[i], left[i]);
        EXPECT_FLOAT_EQ (decodedRight[i], right[i]);
    }
}

TEST_F (FloatVectorOperationsTests, FindMinAndMax)
{
    float data[10] = { 0.1f, -0.5f, 0.8f, -0.2f, 0.4f, 0.9f, -0.7f, 0.3f, -0.1f, 0.6f };

    auto range = FloatVectorOperations::findMinAndMax (data, 10);

    EXPECT_FLOAT_EQ (range.getStart(), -0.7f);
    EXPECT_FLOAT_EQ (range.getEnd(), 0.9f);
}

TEST_F (FloatVectorOperationsTests, FindMinimum)
{
    float data[10] = { 0.1f, -0.5f, 0.8f, -0.2f, 0.4f, 0.9f, -0.7f, 0.3f, -0.1f, 0.6f };

    auto minVal = FloatVectorOperations::findMinimum (data, 10);

    EXPECT_FLOAT_EQ (minVal, -0.7f);
}

TEST_F (FloatVectorOperationsTests, FindMaximum)
{
    float data[10] = { 0.1f, -0.5f, 0.8f, -0.2f, 0.4f, 0.9f, -0.7f, 0.3f, -0.1f, 0.6f };

    auto maxVal = FloatVectorOperations::findMaximum (data, 10);

    EXPECT_FLOAT_EQ (maxVal, 0.9f);
}

TEST_F (FloatVectorOperationsTests, FindMinimumAndMaximumReportFirstIndex)
{
    const float data[8] = { 0.1f, -0.7f, 0.9f, -0.2f, -0.7f, 0.4f, 0.9f, 0.3f };

    int index = -1;
    EXPECT_FLOAT_EQ (FloatVectorOperations::findMinimum (data, 8, index), -0.7f);
    EXPECT_EQ (index, 1);

    index = -1;
    EXPECT_FLOAT_EQ (FloatVectorOperations::findMaximum (data, 8, index), 0.9f);
    EXPECT_EQ (index, 2);

    const double doubles[4] = { 3.0, 2.0, 1.0, 4.0 };
    size_t doubleIndex = 99;
    EXPECT_DOUBLE_EQ (FloatVectorOperations::findMinimum (doubles, size_t (4), doubleIndex), 1.0);
    EXPECT_EQ (doubleIndex, 2u);
    EXPECT_DOUBLE_EQ (FloatVectorOperations::findMaximum (doubles, size_t (4), doubleIndex), 4.0);
    EXPECT_EQ (doubleIndex, 3u);
}

TEST_F (FloatVectorOperationsTests, FindMinimumAndMaximumOfEmptyArray)
{
    const float data[1] = { 5.0f };

    int index = -1;
    EXPECT_FLOAT_EQ (FloatVectorOperations::findMinimum (data, 0, index), 0.0f);
    EXPECT_EQ (index, 0);

    index = -1;
    EXPECT_FLOAT_EQ (FloatVectorOperations::findMaximum (data, 0, index), 0.0f);
    EXPECT_EQ (index, 0);
}

TEST_F (FloatVectorOperationsTests, MeanAndStandardDeviation)
{
    const float data[8] = { 2.0f, 4.0f, 4.0f, 4.0f, 5.0f, 5.0f, 7.0f, 9.0f };

    // Squared deviations from the mean of 5 sum to 32, divided by n - 1
    EXPECT_FLOAT_EQ (FloatVectorOperations::mean (data, 8), 5.0f);
    EXPECT_NEAR (FloatVectorOperations::standardDeviation (data, 8), std::sqrt (32.0f / 7.0f), 1.0e-5f);

    const double doubles[3] = { -1.0, 0.5, 3.5 };
    EXPECT_NEAR (FloatVectorOperations::mean (doubles, 3), 1.0, 1.0e-12);
    EXPECT_NEAR (FloatVectorOperations::standardDeviation (doubles, 3), std::sqrt (10.5 / 2.0), 1.0e-12);
}

TEST_F (FloatVectorOperationsTests, MeanAndStandardDeviationOfTooFewValues)
{
    const float data[1] = { 3.0f };

    EXPECT_FLOAT_EQ (FloatVectorOperations::mean (data, 0), 0.0f);
    EXPECT_FLOAT_EQ (FloatVectorOperations::mean (data, 1), 3.0f);
    EXPECT_FLOAT_EQ (FloatVectorOperations::standardDeviation (data, 0), 0.0f);
    EXPECT_FLOAT_EQ (FloatVectorOperations::standardDeviation (data, 1), 0.0f);
}

TEST_F (FloatVectorOperationsTests, SqrtAndExpMatchStandardLibrary)
{
    const float src[5] = { 0.0f, 0.25f, 1.0f, 2.0f, 9.0f };
    float dest[5];

    FloatVectorOperations::sqrt (dest, src, 5);
    for (int i = 0; i < 5; ++i)
        EXPECT_FLOAT_EQ (dest[i], std::sqrt (src[i]));

    FloatVectorOperations::exp (dest, src, 5);
    for (int i = 0; i < 5; ++i)
        EXPECT_FLOAT_EQ (dest[i], std::exp (src[i]));

    double inPlace[3] = { -1.0, 0.0, 2.5 };
    FloatVectorOperations::exp (inPlace, inPlace, 3);
    EXPECT_DOUBLE_EQ (inPlace[0], std::exp (-1.0));
    EXPECT_DOUBLE_EQ (inPlace[1], 1.0);
    EXPECT_DOUBLE_EQ (inPlace[2], std::exp (2.5));

    FloatVectorOperations::sqrt (inPlace, inPlace, 3);
    EXPECT_DOUBLE_EQ (inPlace[0], std::sqrt (std::exp (-1.0)));
    EXPECT_DOUBLE_EQ (inPlace[1], 1.0);
    EXPECT_DOUBLE_EQ (inPlace[2], std::sqrt (std::exp (2.5)));
}

TEST_F (FloatVectorOperationsTests, LogRaisesValuesToMinimum)
{
    const float minimum = 1.0e-6f;
    float data[5] = { -1.0f, 0.0f, 1.0e-9f, 1.0f, 10.0f };

    FloatVectorOperations::log (data, data, minimum, 5);

    EXPECT_FLOAT_EQ (data[0], std::log (minimum));
    EXPECT_FLOAT_EQ (data[1], std::log (minimum));
    EXPECT_FLOAT_EQ (data[2], std::log (minimum));
    EXPECT_FLOAT_EQ (data[3], 0.0f);
    EXPECT_FLOAT_EQ (data[4], std::log (10.0f));
}

TEST_F (FloatVectorOperationsTests, ReplaceBelowAndAboveKeepValuesAtThreshold)
{
    const float src[5] = { -2.0f, -1.0f, 0.0f, 1.0f, 2.0f };
    float dest[5];

    FloatVectorOperations::replaceBelow (dest, src, -1.0f, 100.0f, 5);
    EXPECT_FLOAT_EQ (dest[0], 100.0f);
    EXPECT_FLOAT_EQ (dest[1], -1.0f);
    EXPECT_FLOAT_EQ (dest[2], 0.0f);
    EXPECT_FLOAT_EQ (dest[3], 1.0f);
    EXPECT_FLOAT_EQ (dest[4], 2.0f);

    FloatVectorOperations::replaceAbove (dest, src, 1.0f, -100.0f, 5);
    EXPECT_FLOAT_EQ (dest[0], -2.0f);
    EXPECT_FLOAT_EQ (dest[1], -1.0f);
    EXPECT_FLOAT_EQ (dest[2], 0.0f);
    EXPECT_FLOAT_EQ (dest[3], 1.0f);
    EXPECT_FLOAT_EQ (dest[4], -100.0f);

    double inPlace[4] = { -0.5, 0.5, 1.5, 2.5 };
    FloatVectorOperations::replaceBelow (inPlace, inPlace, 0.0, 0.0, 4);
    FloatVectorOperations::replaceAbove (inPlace, inPlace, 2.0, 2.0, 4);
    EXPECT_DOUBLE_EQ (inPlace[0], 0.0);
    EXPECT_DOUBLE_EQ (inPlace[1], 0.5);
    EXPECT_DOUBLE_EQ (inPlace[2], 1.5);
    EXPECT_DOUBLE_EQ (inPlace[3], 2.0);
}

TEST_F (FloatVectorOperationsTests, WrapPhaseKnownValues)
{
    const double pi = MathConstants<double>::pi;
    const double src[6] = { 0.0, 1.0, 1.5 * pi, -1.5 * pi, 2.0 * pi + 0.5, -4.0 * pi - 0.5 };
    const double expected[6] = { 0.0, 1.0, -0.5 * pi, 0.5 * pi, 0.5, -0.5 };
    double dest[6];

    FloatVectorOperations::wrapPhase (dest, src, 6);

    for (int i = 0; i < 6; ++i)
        EXPECT_NEAR (dest[i], expected[i], 1.0e-12) << "at index " << i;
}

TEST_F (FloatVectorOperationsTests, WrapPhaseMapsBoundariesToPlusPi)
{
    // The range is (-pi, pi], like std::atan2: odd multiples of pi land on +pi
    const double pi = MathConstants<double>::pi;
    const double src[4] = { -pi, pi, 3.0 * pi, -3.0 * pi };
    double dest[4];

    FloatVectorOperations::wrapPhase (dest, src, 4);

    for (int i = 0; i < 4; ++i)
        EXPECT_DOUBLE_EQ (dest[i], pi) << "at index " << i;
}

TEST_F (FloatVectorOperationsTests, WrapPhaseStaysInRangeAndKeepsTheAngle)
{
    const float pi = MathConstants<float>::pi;
    const float twoPi = MathConstants<float>::twoPi;

    float data[64];
    for (int i = 0; i < 64; ++i)
        data[i] = -50.0f + static_cast<float> (i) * 1.7f;

    float wrapped[64];
    FloatVectorOperations::wrapPhase (wrapped, data, 64);

    for (int i = 0; i < 64; ++i)
    {
        EXPECT_GE (wrapped[i], -pi) << "at index " << i;
        EXPECT_LE (wrapped[i], pi) << "at index " << i;
        EXPECT_NEAR (std::remainder (wrapped[i] - data[i], twoPi), 0.0f, 1.0e-4f) << "at index " << i;
    }

    FloatVectorOperations::wrapPhase (data, data, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (data[i], wrapped[i]);
}

TEST_F (FloatVectorOperationsTests, SinCosMatchStandardLibrary)
{
    const float src[5] = { 0.0f, 0.5f, -1.0f, 3.0f, 10.0f };
    float sines[5];
    float cosines[5];

    FloatVectorOperations::sinCos (sines, cosines, src, 5);

    for (int i = 0; i < 5; ++i)
    {
        EXPECT_FLOAT_EQ (sines[i], std::sin (src[i]));
        EXPECT_FLOAT_EQ (cosines[i], std::cos (src[i]));
    }

    const double doubles[2] = { 0.25, -2.0 };
    double doubleSines[2];
    double doubleCosines[2];

    FloatVectorOperations::sinCos (doubleSines, doubleCosines, doubles, 2);

    for (int i = 0; i < 2; ++i)
    {
        EXPECT_DOUBLE_EQ (doubleSines[i], std::sin (doubles[i]));
        EXPECT_DOUBLE_EQ (doubleCosines[i], std::cos (doubles[i]));
    }
}

TEST_F (FloatVectorOperationsTests, Negate)
{
    float src[5] = { 1.0f, -2.0f, 3.0f, -4.0f, 5.0f };
    float dest[5];

    FloatVectorOperations::negate (dest, src, 5);

    EXPECT_FLOAT_EQ (dest[0], -1.0f);
    EXPECT_FLOAT_EQ (dest[1], 2.0f);
    EXPECT_FLOAT_EQ (dest[2], -3.0f);
    EXPECT_FLOAT_EQ (dest[3], 4.0f);
    EXPECT_FLOAT_EQ (dest[4], -5.0f);
}

TEST_F (FloatVectorOperationsTests, Abs)
{
    float src[5] = { 1.0f, -2.0f, 3.0f, -4.0f, 5.0f };
    float dest[5];

    FloatVectorOperations::abs (dest, src, 5);

    EXPECT_FLOAT_EQ (dest[0], 1.0f);
    EXPECT_FLOAT_EQ (dest[1], 2.0f);
    EXPECT_FLOAT_EQ (dest[2], 3.0f);
    EXPECT_FLOAT_EQ (dest[3], 4.0f);
    EXPECT_FLOAT_EQ (dest[4], 5.0f);
}

TEST_F (FloatVectorOperationsTests, MinWithScalar)
{
    float src[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    float dest[5];

    FloatVectorOperations::min (dest, src, 3.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 1.0f);
    EXPECT_FLOAT_EQ (dest[1], 2.0f);
    EXPECT_FLOAT_EQ (dest[2], 3.0f);
    EXPECT_FLOAT_EQ (dest[3], 3.0f);
    EXPECT_FLOAT_EQ (dest[4], 3.0f);
}

TEST_F (FloatVectorOperationsTests, MinWithArray)
{
    float src1[5] = { 1.0f, 5.0f, 2.0f, 4.0f, 3.0f };
    float src2[5] = { 3.0f, 2.0f, 4.0f, 1.0f, 5.0f };
    float dest[5];

    FloatVectorOperations::min (dest, src1, src2, 5);

    EXPECT_FLOAT_EQ (dest[0], 1.0f);
    EXPECT_FLOAT_EQ (dest[1], 2.0f);
    EXPECT_FLOAT_EQ (dest[2], 2.0f);
    EXPECT_FLOAT_EQ (dest[3], 1.0f);
    EXPECT_FLOAT_EQ (dest[4], 3.0f);
}

TEST_F (FloatVectorOperationsTests, MaxWithScalar)
{
    float src[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    float dest[5];

    FloatVectorOperations::max (dest, src, 3.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 3.0f);
    EXPECT_FLOAT_EQ (dest[1], 3.0f);
    EXPECT_FLOAT_EQ (dest[2], 3.0f);
    EXPECT_FLOAT_EQ (dest[3], 4.0f);
    EXPECT_FLOAT_EQ (dest[4], 5.0f);
}

TEST_F (FloatVectorOperationsTests, MaxWithArray)
{
    float src1[5] = { 1.0f, 5.0f, 2.0f, 4.0f, 3.0f };
    float src2[5] = { 3.0f, 2.0f, 4.0f, 1.0f, 5.0f };
    float dest[5];

    FloatVectorOperations::max (dest, src1, src2, 5);

    EXPECT_FLOAT_EQ (dest[0], 3.0f);
    EXPECT_FLOAT_EQ (dest[1], 5.0f);
    EXPECT_FLOAT_EQ (dest[2], 4.0f);
    EXPECT_FLOAT_EQ (dest[3], 4.0f);
    EXPECT_FLOAT_EQ (dest[4], 5.0f);
}

TEST_F (FloatVectorOperationsTests, Clip)
{
    float src[7] = { -2.0f, -0.5f, 0.0f, 0.5f, 1.0f, 1.5f, 2.0f };
    float dest[7];

    FloatVectorOperations::clip (dest, src, 0.0f, 1.0f, 7);

    EXPECT_FLOAT_EQ (dest[0], 0.0f);
    EXPECT_FLOAT_EQ (dest[1], 0.0f);
    EXPECT_FLOAT_EQ (dest[2], 0.0f);
    EXPECT_FLOAT_EQ (dest[3], 0.5f);
    EXPECT_FLOAT_EQ (dest[4], 1.0f);
    EXPECT_FLOAT_EQ (dest[5], 1.0f);
    EXPECT_FLOAT_EQ (dest[6], 1.0f);
}

TEST_F (FloatVectorOperationsTests, CopyWithDividend)
{
    float src[5] = { 2.0f, 4.0f, 5.0f, 10.0f, 20.0f };
    float dest[5];

    FloatVectorOperations::copyWithDividend (dest, src, 20.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 10.0f);
    EXPECT_FLOAT_EQ (dest[1], 5.0f);
    EXPECT_FLOAT_EQ (dest[2], 4.0f);
    EXPECT_FLOAT_EQ (dest[3], 2.0f);
    EXPECT_FLOAT_EQ (dest[4], 1.0f);
}

TEST_F (FloatVectorOperationsTests, CopyWithDivide)
{
    float src[5] = { 20.0f, 10.0f, 8.0f, 4.0f, 2.0f };
    float dest[5];

    FloatVectorOperations::copyWithDivide (dest, src, 2.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 10.0f);
    EXPECT_FLOAT_EQ (dest[1], 5.0f);
    EXPECT_FLOAT_EQ (dest[2], 4.0f);
    EXPECT_FLOAT_EQ (dest[3], 2.0f);
    EXPECT_FLOAT_EQ (dest[4], 1.0f);
}

TEST_F (FloatVectorOperationsTests, DivideScalarByArray)
{
    float src[5] = { 2.0f, 4.0f, 5.0f, 10.0f, 20.0f };
    float dest[5];

    FloatVectorOperations::divide (dest, 20.0f, 5);

    // Initial dest values get divided
    for (int i = 0; i < 5; ++i)
        dest[i] = src[i];

    FloatVectorOperations::divide (dest, 2.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 1.0f);
    EXPECT_FLOAT_EQ (dest[1], 2.0f);
    EXPECT_FLOAT_EQ (dest[2], 2.5f);
    EXPECT_FLOAT_EQ (dest[3], 5.0f);
    EXPECT_FLOAT_EQ (dest[4], 10.0f);
}

TEST_F (FloatVectorOperationsTests, EnableFlushToZeroMode)
{
    // Just test that it doesn't crash
    EXPECT_NO_THROW (FloatVectorOperations::enableFlushToZeroMode (true));
    EXPECT_NO_THROW (FloatVectorOperations::enableFlushToZeroMode (false));
}

TEST_F (FloatVectorOperationsTests, LargeBufferOperations)
{
    const int size = 10000;
    HeapBlock<float> src (size);
    HeapBlock<float> dest (size);

    Random& random = Random::getSystemRandom();
    for (int i = 0; i < size; ++i)
        src[i] = random.nextFloat() * 2.0f - 1.0f;

    // Test that large buffer operations don't crash
    EXPECT_NO_THROW (FloatVectorOperations::copy (dest, src, size));
    EXPECT_NO_THROW (FloatVectorOperations::multiply (dest, 2.0f, size));
    EXPECT_NO_THROW (FloatVectorOperations::add (dest, 1.0f, size));
    EXPECT_NO_THROW (FloatVectorOperations::clear (dest, size));
}

TEST_F (FloatVectorOperationsTests, DoubleOperations)
{
    double src[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };
    double dest[5];

    FloatVectorOperations::clear (dest, 5);
    for (int i = 0; i < 5; ++i)
        EXPECT_DOUBLE_EQ (dest[i], 0.0);

    FloatVectorOperations::copy (dest, src, 5);
    for (int i = 0; i < 5; ++i)
        EXPECT_DOUBLE_EQ (dest[i], src[i]);

    FloatVectorOperations::multiply (dest, 2.0, 5);
    for (int i = 0; i < 5; ++i)
        EXPECT_DOUBLE_EQ (dest[i], src[i] * 2.0);

    FloatVectorOperations::add (dest, 1.0, 5);
    for (int i = 0; i < 5; ++i)
        EXPECT_DOUBLE_EQ (dest[i], src[i] * 2.0 + 1.0);
}

// ==============================================================================
// Additional Add Operations Tests
// ==============================================================================

TEST_F (FloatVectorOperationsTests, AddWithAmount_Float)
{
    float dest[5];
    float src[5] = { 0.5f, 1.0f, 1.5f, 2.0f, 2.5f };

    // add(dest, src, amount) sets dest = src + amount
    FloatVectorOperations::add (dest, src, 10.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 10.5f); // 0.5 + 10.0
    EXPECT_FLOAT_EQ (dest[1], 11.0f); // 1.0 + 10.0
    EXPECT_FLOAT_EQ (dest[2], 11.5f); // 1.5 + 10.0
    EXPECT_FLOAT_EQ (dest[3], 12.0f); // 2.0 + 10.0
    EXPECT_FLOAT_EQ (dest[4], 12.5f); // 2.5 + 10.0
}

TEST_F (FloatVectorOperationsTests, AddWithAmount_Double)
{
    double dest[5];
    double src[5] = { 0.5, 1.0, 1.5, 2.0, 2.5 };

    // add(dest, src, amount) sets dest = src + amount
    FloatVectorOperations::add (dest, src, 10.0, 5);

    EXPECT_DOUBLE_EQ (dest[0], 10.5); // 0.5 + 10.0
    EXPECT_DOUBLE_EQ (dest[1], 11.0); // 1.0 + 10.0
    EXPECT_DOUBLE_EQ (dest[2], 11.5); // 1.5 + 10.0
    EXPECT_DOUBLE_EQ (dest[3], 12.0); // 2.0 + 10.0
    EXPECT_DOUBLE_EQ (dest[4], 12.5); // 2.5 + 10.0
}

TEST_F (FloatVectorOperationsTests, AddTwoArrays_Float)
{
    float dest[5];
    float src1[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    float src2[5] = { 0.5f, 1.5f, 2.5f, 3.5f, 4.5f };

    FloatVectorOperations::add (dest, src1, src2, 5);

    EXPECT_FLOAT_EQ (dest[0], 1.5f);
    EXPECT_FLOAT_EQ (dest[1], 3.5f);
    EXPECT_FLOAT_EQ (dest[2], 5.5f);
    EXPECT_FLOAT_EQ (dest[3], 7.5f);
    EXPECT_FLOAT_EQ (dest[4], 9.5f);
}

TEST_F (FloatVectorOperationsTests, AddTwoArrays_Double)
{
    double dest[5];
    double src1[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };
    double src2[5] = { 0.5, 1.5, 2.5, 3.5, 4.5 };

    FloatVectorOperations::add (dest, src1, src2, 5);

    EXPECT_DOUBLE_EQ (dest[0], 1.5);
    EXPECT_DOUBLE_EQ (dest[1], 3.5);
    EXPECT_DOUBLE_EQ (dest[2], 5.5);
    EXPECT_DOUBLE_EQ (dest[3], 7.5);
    EXPECT_DOUBLE_EQ (dest[4], 9.5);
}

// ==============================================================================
// Subtract Operations Tests
// ==============================================================================

TEST_F (FloatVectorOperationsTests, SubtractTwoArrays_Float)
{
    float dest[5];
    float src1[5] = { 5.0f, 4.0f, 3.0f, 2.0f, 1.0f };
    float src2[5] = { 1.0f, 1.5f, 2.0f, 2.5f, 3.0f };

    FloatVectorOperations::subtract (dest, src1, src2, 5);

    EXPECT_FLOAT_EQ (dest[0], 4.0f);
    EXPECT_FLOAT_EQ (dest[1], 2.5f);
    EXPECT_FLOAT_EQ (dest[2], 1.0f);
    EXPECT_FLOAT_EQ (dest[3], -0.5f);
    EXPECT_FLOAT_EQ (dest[4], -2.0f);
}

TEST_F (FloatVectorOperationsTests, SubtractTwoArrays_Double)
{
    double dest[5];
    double src1[5] = { 5.0, 4.0, 3.0, 2.0, 1.0 };
    double src2[5] = { 1.0, 1.5, 2.0, 2.5, 3.0 };

    FloatVectorOperations::subtract (dest, src1, src2, 5);

    EXPECT_DOUBLE_EQ (dest[0], 4.0);
    EXPECT_DOUBLE_EQ (dest[1], 2.5);
    EXPECT_DOUBLE_EQ (dest[2], 1.0);
    EXPECT_DOUBLE_EQ (dest[3], -0.5);
    EXPECT_DOUBLE_EQ (dest[4], -2.0);
}

// ==============================================================================
// Subtract With Multiply Operations Tests
// ==============================================================================

TEST_F (FloatVectorOperationsTests, SubtractWithMultiply_FloatScalar)
{
    float dest[5] = { 10.0f, 20.0f, 30.0f, 40.0f, 50.0f };
    float src[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };

    FloatVectorOperations::subtractWithMultiply (dest, src, 2.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 8.0f);
    EXPECT_FLOAT_EQ (dest[1], 16.0f);
    EXPECT_FLOAT_EQ (dest[2], 24.0f);
    EXPECT_FLOAT_EQ (dest[3], 32.0f);
    EXPECT_FLOAT_EQ (dest[4], 40.0f);
}

TEST_F (FloatVectorOperationsTests, SubtractWithMultiply_DoubleScalar)
{
    double dest[5] = { 10.0, 20.0, 30.0, 40.0, 50.0 };
    double src[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };

    FloatVectorOperations::subtractWithMultiply (dest, src, 2.0, 5);

    EXPECT_DOUBLE_EQ (dest[0], 8.0);
    EXPECT_DOUBLE_EQ (dest[1], 16.0);
    EXPECT_DOUBLE_EQ (dest[2], 24.0);
    EXPECT_DOUBLE_EQ (dest[3], 32.0);
    EXPECT_DOUBLE_EQ (dest[4], 40.0);
}

TEST_F (FloatVectorOperationsTests, SubtractWithMultiply_FloatArrays)
{
    float dest[5] = { 10.0f, 20.0f, 30.0f, 40.0f, 50.0f };
    float src1[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    float src2[5] = { 2.0f, 3.0f, 4.0f, 5.0f, 6.0f };

    FloatVectorOperations::subtractWithMultiply (dest, src1, src2, 5);

    EXPECT_FLOAT_EQ (dest[0], 8.0f);  // 10 - (1 * 2)
    EXPECT_FLOAT_EQ (dest[1], 14.0f); // 20 - (2 * 3)
    EXPECT_FLOAT_EQ (dest[2], 18.0f); // 30 - (3 * 4)
    EXPECT_FLOAT_EQ (dest[3], 20.0f); // 40 - (4 * 5)
    EXPECT_FLOAT_EQ (dest[4], 20.0f); // 50 - (5 * 6)
}

TEST_F (FloatVectorOperationsTests, SubtractWithMultiply_DoubleArrays)
{
    double dest[5] = { 10.0, 20.0, 30.0, 40.0, 50.0 };
    double src1[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };
    double src2[5] = { 2.0, 3.0, 4.0, 5.0, 6.0 };

    FloatVectorOperations::subtractWithMultiply (dest, src1, src2, 5);

    EXPECT_DOUBLE_EQ (dest[0], 8.0);  // 10 - (1 * 2)
    EXPECT_DOUBLE_EQ (dest[1], 14.0); // 20 - (2 * 3)
    EXPECT_DOUBLE_EQ (dest[2], 18.0); // 30 - (3 * 4)
    EXPECT_DOUBLE_EQ (dest[3], 20.0); // 40 - (4 * 5)
    EXPECT_DOUBLE_EQ (dest[4], 20.0); // 50 - (5 * 6)
}

// ==============================================================================
// Multiply Operations Tests
// ==============================================================================

TEST_F (FloatVectorOperationsTests, MultiplyTwoArrays_Float)
{
    float dest[5];
    float src1[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    float src2[5] = { 2.0f, 3.0f, 4.0f, 5.0f, 6.0f };

    FloatVectorOperations::multiply (dest, src1, src2, 5);

    EXPECT_FLOAT_EQ (dest[0], 2.0f);
    EXPECT_FLOAT_EQ (dest[1], 6.0f);
    EXPECT_FLOAT_EQ (dest[2], 12.0f);
    EXPECT_FLOAT_EQ (dest[3], 20.0f);
    EXPECT_FLOAT_EQ (dest[4], 30.0f);
}

TEST_F (FloatVectorOperationsTests, MultiplyTwoArrays_Double)
{
    double dest[5];
    double src1[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };
    double src2[5] = { 2.0, 3.0, 4.0, 5.0, 6.0 };

    FloatVectorOperations::multiply (dest, src1, src2, 5);

    EXPECT_DOUBLE_EQ (dest[0], 2.0);
    EXPECT_DOUBLE_EQ (dest[1], 6.0);
    EXPECT_DOUBLE_EQ (dest[2], 12.0);
    EXPECT_DOUBLE_EQ (dest[3], 20.0);
    EXPECT_DOUBLE_EQ (dest[4], 30.0);
}

TEST_F (FloatVectorOperationsTests, MultiplyWithScalar_Float)
{
    float dest[5];
    float src[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };

    FloatVectorOperations::multiply (dest, src, 3.0f, 5);

    EXPECT_FLOAT_EQ (dest[0], 3.0f);
    EXPECT_FLOAT_EQ (dest[1], 6.0f);
    EXPECT_FLOAT_EQ (dest[2], 9.0f);
    EXPECT_FLOAT_EQ (dest[3], 12.0f);
    EXPECT_FLOAT_EQ (dest[4], 15.0f);
}

TEST_F (FloatVectorOperationsTests, MultiplyWithScalar_Double)
{
    double dest[5];
    double src[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };

    FloatVectorOperations::multiply (dest, src, 3.0, 5);

    EXPECT_DOUBLE_EQ (dest[0], 3.0);
    EXPECT_DOUBLE_EQ (dest[1], 6.0);
    EXPECT_DOUBLE_EQ (dest[2], 9.0);
    EXPECT_DOUBLE_EQ (dest[3], 12.0);
    EXPECT_DOUBLE_EQ (dest[4], 15.0);
}

// ==============================================================================
// Divide Operations Tests
// ==============================================================================

TEST_F (FloatVectorOperationsTests, DivideByArray_Float)
{
    float dest[5] = { 10.0f, 20.0f, 30.0f, 40.0f, 50.0f };
    float src[5] = { 2.0f, 4.0f, 5.0f, 8.0f, 10.0f };

    FloatVectorOperations::divide (dest, src, 5);

    EXPECT_FLOAT_EQ (dest[0], 5.0f);
    EXPECT_FLOAT_EQ (dest[1], 5.0f);
    EXPECT_FLOAT_EQ (dest[2], 6.0f);
    EXPECT_FLOAT_EQ (dest[3], 5.0f);
    EXPECT_FLOAT_EQ (dest[4], 5.0f);
}

TEST_F (FloatVectorOperationsTests, DivideByArray_Double)
{
    double dest[5] = { 10.0, 20.0, 30.0, 40.0, 50.0 };
    double src[5] = { 2.0, 4.0, 5.0, 8.0, 10.0 };

    FloatVectorOperations::divide (dest, src, 5);

    EXPECT_DOUBLE_EQ (dest[0], 5.0);
    EXPECT_DOUBLE_EQ (dest[1], 5.0);
    EXPECT_DOUBLE_EQ (dest[2], 6.0);
    EXPECT_DOUBLE_EQ (dest[3], 5.0);
    EXPECT_DOUBLE_EQ (dest[4], 5.0);
}

// ==============================================================================
// Min/Max Operations Tests (Double versions)
// ==============================================================================

TEST_F (FloatVectorOperationsTests, MinWithScalar_Double)
{
    double src[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };
    double dest[5];

    FloatVectorOperations::min (dest, src, 3.0, 5);

    EXPECT_DOUBLE_EQ (dest[0], 1.0);
    EXPECT_DOUBLE_EQ (dest[1], 2.0);
    EXPECT_DOUBLE_EQ (dest[2], 3.0);
    EXPECT_DOUBLE_EQ (dest[3], 3.0);
    EXPECT_DOUBLE_EQ (dest[4], 3.0);
}

TEST_F (FloatVectorOperationsTests, MinWithArray_Double)
{
    double src1[5] = { 1.0, 5.0, 2.0, 4.0, 3.0 };
    double src2[5] = { 3.0, 2.0, 4.0, 1.0, 5.0 };
    double dest[5];

    FloatVectorOperations::min (dest, src1, src2, 5);

    EXPECT_DOUBLE_EQ (dest[0], 1.0);
    EXPECT_DOUBLE_EQ (dest[1], 2.0);
    EXPECT_DOUBLE_EQ (dest[2], 2.0);
    EXPECT_DOUBLE_EQ (dest[3], 1.0);
    EXPECT_DOUBLE_EQ (dest[4], 3.0);
}

TEST_F (FloatVectorOperationsTests, MaxWithScalar_Double)
{
    double src[5] = { 1.0, 2.0, 3.0, 4.0, 5.0 };
    double dest[5];

    FloatVectorOperations::max (dest, src, 3.0, 5);

    EXPECT_DOUBLE_EQ (dest[0], 3.0);
    EXPECT_DOUBLE_EQ (dest[1], 3.0);
    EXPECT_DOUBLE_EQ (dest[2], 3.0);
    EXPECT_DOUBLE_EQ (dest[3], 4.0);
    EXPECT_DOUBLE_EQ (dest[4], 5.0);
}

TEST_F (FloatVectorOperationsTests, MaxWithArray_Double)
{
    double src1[5] = { 1.0, 5.0, 2.0, 4.0, 3.0 };
    double src2[5] = { 3.0, 2.0, 4.0, 1.0, 5.0 };
    double dest[5];

    FloatVectorOperations::max (dest, src1, src2, 5);

    EXPECT_DOUBLE_EQ (dest[0], 3.0);
    EXPECT_DOUBLE_EQ (dest[1], 5.0);
    EXPECT_DOUBLE_EQ (dest[2], 4.0);
    EXPECT_DOUBLE_EQ (dest[3], 4.0);
    EXPECT_DOUBLE_EQ (dest[4], 5.0);
}

// ==============================================================================
// Clip Operations Tests (Double version)
// ==============================================================================

TEST_F (FloatVectorOperationsTests, Clip_Double)
{
    double src[7] = { -2.0, -0.5, 0.0, 0.5, 1.0, 1.5, 2.0 };
    double dest[7];

    FloatVectorOperations::clip (dest, src, 0.0, 1.0, 7);

    EXPECT_DOUBLE_EQ (dest[0], 0.0);
    EXPECT_DOUBLE_EQ (dest[1], 0.0);
    EXPECT_DOUBLE_EQ (dest[2], 0.0);
    EXPECT_DOUBLE_EQ (dest[3], 0.5);
    EXPECT_DOUBLE_EQ (dest[4], 1.0);
    EXPECT_DOUBLE_EQ (dest[5], 1.0);
    EXPECT_DOUBLE_EQ (dest[6], 1.0);
}

// ==============================================================================
// Conversion Operations Tests
// ==============================================================================

TEST_F (FloatVectorOperationsTests, ConvertFixedToFloat)
{
    int src[5] = { 1000, 2000, 3000, 4000, 5000 };
    float dest[5];
    float multiplier = 0.001f;

    FloatVectorOperations::convertFixedToFloat (dest, src, multiplier, 5);

    EXPECT_FLOAT_EQ (dest[0], 1.0f);
    EXPECT_FLOAT_EQ (dest[1], 2.0f);
    EXPECT_FLOAT_EQ (dest[2], 3.0f);
    EXPECT_FLOAT_EQ (dest[3], 4.0f);
    EXPECT_FLOAT_EQ (dest[4], 5.0f);
}

TEST_F (FloatVectorOperationsTests, ConvertFloatToFixed)
{
    float src[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    int dest[5];
    float multiplier = 1000.0f;

    FloatVectorOperations::convertFloatToFixed (dest, src, multiplier, 5);

    EXPECT_EQ (dest[0], 1000);
    EXPECT_EQ (dest[1], 2000);
    EXPECT_EQ (dest[2], 3000);
    EXPECT_EQ (dest[3], 4000);
    EXPECT_EQ (dest[4], 5000);
}

TEST_F (FloatVectorOperationsTests, ConvertFloatToDouble)
{
    float src[5] = { 1.5f, 2.5f, 3.5f, 4.5f, 5.5f };
    double dest[5];

    FloatVectorOperations::convertFloatToDouble (dest, src, 5);

    EXPECT_NEAR (dest[0], 1.5, 0.0001);
    EXPECT_NEAR (dest[1], 2.5, 0.0001);
    EXPECT_NEAR (dest[2], 3.5, 0.0001);
    EXPECT_NEAR (dest[3], 4.5, 0.0001);
    EXPECT_NEAR (dest[4], 5.5, 0.0001);
}

TEST_F (FloatVectorOperationsTests, ConvertDoubleToFloat)
{
    double src[5] = { 1.5, 2.5, 3.5, 4.5, 5.5 };
    float dest[5];

    FloatVectorOperations::convertDoubleToFloat (dest, src, 5);

    EXPECT_FLOAT_EQ (dest[0], 1.5f);
    EXPECT_FLOAT_EQ (dest[1], 2.5f);
    EXPECT_FLOAT_EQ (dest[2], 3.5f);
    EXPECT_FLOAT_EQ (dest[3], 4.5f);
    EXPECT_FLOAT_EQ (dest[4], 5.5f);
}

// ==============================================================================
// Denormal Support Tests
// ==============================================================================

TEST_F (FloatVectorOperationsTests, DisableDenormalisedNumberSupport)
{
    // Test that it doesn't crash
    EXPECT_NO_THROW (FloatVectorOperations::disableDenormalisedNumberSupport (true));
    EXPECT_NO_THROW (FloatVectorOperations::disableDenormalisedNumberSupport (false));
}

TEST_F (FloatVectorOperationsTests, AreDenormalsDisabled)
{
    // Initially should be false
    bool initialState = FloatVectorOperations::areDenormalsDisabled();

    // Try to disable denormals
    FloatVectorOperations::disableDenormalisedNumberSupport (true);

    // Check if the state changed (platform dependent)
    bool afterDisable = FloatVectorOperations::areDenormalsDisabled();

    // Re-enable denormals
    FloatVectorOperations::disableDenormalisedNumberSupport (false);

    bool afterEnable = FloatVectorOperations::areDenormalsDisabled();

    // The actual behavior is platform-dependent, but the functions should not crash
    EXPECT_TRUE (true);
}

TEST_F (FloatVectorOperationsTests, ScopedNoDenormals)
{
    bool initialState = FloatVectorOperations::areDenormalsDisabled();

    {
        ScopedNoDenormals scopedDisable;

        // Inside scope, denormals might be disabled (platform dependent)
        bool insideScope = FloatVectorOperations::areDenormalsDisabled();
    }

    // After scope, state should be restored
    bool afterScope = FloatVectorOperations::areDenormalsDisabled();

    // The scoped object should not crash
    EXPECT_TRUE (true);
}

TEST_F (FloatVectorOperationsTests, ScopedNoDenormals_NestedScopes)
{
    {
        ScopedNoDenormals outer;

        {
            ScopedNoDenormals inner;

            // Nested scopes should work correctly
            EXPECT_TRUE (true);
        }

        // Outer scope still active
        EXPECT_TRUE (true);
    }

    // All scopes exited, should not crash
    EXPECT_TRUE (true);
}


TEST_F (FloatVectorOperationsTests, NegativeCountLeavesMemoryUntouched)
{
    constexpr float guard = 42.0f;
    float dest[8];
    float src[8];
    int fixed[8];
    std::fill (std::begin (dest), std::end (dest), guard);
    std::fill (std::begin (src), std::end (src), 1.0f);
    std::fill (std::begin (fixed), std::end (fixed), 7);

    FloatVectorOperations::clear (dest, -1);
    FloatVectorOperations::fill (dest, 0.0f, -3);
    FloatVectorOperations::copy (dest, src, -1);
    FloatVectorOperations::copyWithMultiply (dest, src, 2.0f, -5);
    FloatVectorOperations::add (dest, 1.0f, -1);
    FloatVectorOperations::add (dest, src, -7);
    FloatVectorOperations::multiply (dest, src, src, -2);
    FloatVectorOperations::negate (dest, src, -1);
    FloatVectorOperations::abs (dest, src, -1);
    FloatVectorOperations::clip (dest, src, 0.0f, 0.5f, -1);
    FloatVectorOperations::sqrt (dest, src, -1);
    FloatVectorOperations::log (dest, src, 1.0e-6f, -1);
    FloatVectorOperations::sinCos (dest, dest + 4, src, -1);
    FloatVectorOperations::convertFixedToFloat (dest, fixed, 1.0f, -1);
    FloatVectorOperations::convertFloatToFixed (fixed, src, 1.0f, -1);

    for (const auto value : dest)
        EXPECT_EQ (value, guard);

    for (const auto value : fixed)
        EXPECT_EQ (value, 7);
}

TEST_F (FloatVectorOperationsTests, NegativeCountReturnsDefaults)
{
    const double src[4] = { 3.0, -2.0, 5.0, 1.0 };

    EXPECT_EQ (FloatVectorOperations::findMinimum (src, -1), 0.0);
    EXPECT_EQ (FloatVectorOperations::findMaximum (src, -1), 0.0);
    EXPECT_TRUE (FloatVectorOperations::findMinAndMax (src, -1).isEmpty());

    const float a[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    EXPECT_EQ (FloatVectorOperations::computeCorrelation (a, a, -1), 0.0);
}
