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

namespace
{

class FastMathBuilder
{
public:
    FastMathBuilder (YdspIrFunction& functionToLower, std::vector<YdspIrInst>& outInsts, std::vector<YdspIrInst>& constOutInsts)
        : fn (functionToLower)
        , out (outInsts)
        , constOut (constOutInsts)
    {
    }

    int newValue (YdspValueType type, int lanes)
    {
        const auto id = static_cast<int> (fn.valueTypes.size());
        fn.valueTypes.push_back (type);

        if (! fn.valueLanes.empty())
        {
            fn.valueLanes.push_back (lanes);
        }
        else if (lanes > 1)
        {
            fn.valueLanes.resize (static_cast<size_t> (id), 1);
            fn.valueLanes.push_back (lanes);
        }

        return id;
    }

    int ensureLanes (int value, int lanes)
    {
        if (lanes <= 1 || fn.laneCountOf (value) == lanes)
            return value;

        const auto type = value < 0 || static_cast<size_t> (value) >= fn.valueTypes.size()
                            ? YdspValueType::float32Type
                            : fn.valueTypes[static_cast<size_t> (value)];
        const auto splatted = newValue (type, lanes);
        out.push_back ({ YdspIrOp::vsplat, splatted, value });
        return splatted;
    }

    int constF (float value, int lanes)
    {
        const auto bits = std::bit_cast<uint32_t> (value);
        int scalarId = -1;

        if (const auto it = scalarFloatConsts.find (bits); it != scalarFloatConsts.end())
        {
            scalarId = it->second;
        }
        else
        {
            scalarId = newValue (YdspValueType::float32Type, 1);
            constOut.push_back ({ YdspIrOp::constF, scalarId, -1, -1, -1, -1, static_cast<double> (value) });
            scalarFloatConsts.emplace (bits, scalarId);
        }

        if (lanes <= 1)
            return scalarId;

        const auto vecKey = (static_cast<uint64_t> (bits) << 16) | static_cast<uint64_t> (lanes);

        if (const auto it = vectorFloatConsts.find (vecKey); it != vectorFloatConsts.end())
            return it->second;

        const auto vecId = newValue (YdspValueType::float32Type, lanes);
        constOut.push_back ({ YdspIrOp::vsplat, vecId, scalarId });
        vectorFloatConsts.emplace (vecKey, vecId);
        return vecId;
    }

    int scalarConstI (int32_t value)
    {
        if (const auto it = scalarIntConsts.find (value); it != scalarIntConsts.end())
            return it->second;

        const auto scalarId = newValue (YdspValueType::int32Type, 1);
        constOut.push_back ({ YdspIrOp::constI, scalarId, -1, -1, -1, -1, 0.0, static_cast<int64_t> (value) });
        scalarIntConsts.emplace (value, scalarId);
        return scalarId;
    }

    int constI (int32_t value, int lanes)
    {
        const auto scalarId = scalarConstI (value);

        if (lanes <= 1)
            return scalarId;

        const auto vecKey = (static_cast<uint64_t> (static_cast<uint32_t> (value)) << 16) | static_cast<uint64_t> (lanes);

        if (const auto it = vectorIntConsts.find (vecKey); it != vectorIntConsts.end())
            return it->second;

        const auto vecId = newValue (YdspValueType::int32Type, lanes);
        constOut.push_back ({ YdspIrOp::vsplat, vecId, scalarId });
        vectorIntConsts.emplace (vecKey, vecId);
        return vecId;
    }

    int emitUnary (YdspIrOp op, YdspValueType type, int a, int lanes, int dst = -1)
    {
        const auto id = dst >= 0 ? dst : newValue (type, lanes);
        out.push_back ({ op, id, a });
        return id;
    }

    int emitBinary (YdspIrOp op, YdspValueType type, int a, int b, int lanes, int dst = -1)
    {
        const auto id = dst >= 0 ? dst : newValue (type, lanes);
        out.push_back ({ op, id, a, b });
        return id;
    }

    int emitTernary (YdspIrOp op, YdspValueType type, int a, int b, int c, int lanes, int dst = -1)
    {
        const auto id = dst >= 0 ? dst : newValue (type, lanes);
        out.push_back ({ op, id, a, b, c });
        return id;
    }

    // Shift amounts stay scalar (lanes == 1) so vector backends take their
    // packed-by-scalar shift path.
    int emitShift (YdspIrOp op, int a, int32_t shiftAmount, int lanes)
    {
        const auto id = newValue (YdspValueType::int32Type, lanes);
        out.push_back ({ op, id, a, scalarConstI (shiftAmount) });
        return id;
    }

    int emitFtoi (int a, int lanes, bool bounded)
    {
        const auto id = newValue (YdspValueType::int32Type, lanes);
        YdspIrInst inst { YdspIrOp::ftoi, id, a };
        inst.boundedFloatToInt = bounded;
        out.push_back (inst);
        return id;
    }

    int emitItof (int a, int lanes) { return emitUnary (YdspIrOp::itof, YdspValueType::float32Type, a, lanes); }
    int emitBitcastFtoI (int a, int lanes) { return emitUnary (YdspIrOp::bitcastFtoI, YdspValueType::int32Type, a, lanes); }
    int emitBitcastItoF (int a, int lanes, int dst = -1) { return emitUnary (YdspIrOp::bitcastItoF, YdspValueType::float32Type, a, lanes, dst); }

    int addF (int a, int b, int lanes, int dst = -1) { return emitBinary (YdspIrOp::addF, YdspValueType::float32Type, a, b, lanes, dst); }
    int subF (int a, int b, int lanes, int dst = -1) { return emitBinary (YdspIrOp::subF, YdspValueType::float32Type, a, b, lanes, dst); }
    int mulF (int a, int b, int lanes, int dst = -1) { return emitBinary (YdspIrOp::mulF, YdspValueType::float32Type, a, b, lanes, dst); }
    int divF (int a, int b, int lanes, int dst = -1) { return emitBinary (YdspIrOp::divF, YdspValueType::float32Type, a, b, lanes, dst); }
    int maxF (int a, int b, int lanes) { return emitBinary (YdspIrOp::maxF, YdspValueType::float32Type, a, b, lanes); }
    int minF (int a, int b, int lanes) { return emitBinary (YdspIrOp::minF, YdspValueType::float32Type, a, b, lanes); }
    int absF (int a, int lanes) { return emitUnary (YdspIrOp::absF, YdspValueType::float32Type, a, lanes); }
    int rintF (int a, int lanes) { return emitUnary (YdspIrOp::rintF, YdspValueType::float32Type, a, lanes); }
    int clampF (int a, int lo, int hi, int lanes, int dst = -1) { return emitTernary (YdspIrOp::clampF, YdspValueType::float32Type, a, lo, hi, lanes, dst); }

    int cmpF (YdspIrOp op, int a, int b, int lanes) { return emitBinary (op, YdspValueType::boolType, a, b, lanes); }
    int cmpI (YdspIrOp op, int a, int b, int lanes) { return emitBinary (op, YdspValueType::boolType, a, b, lanes); }
    int andB (int a, int b, int lanes) { return emitBinary (YdspIrOp::andB, YdspValueType::boolType, a, b, lanes); }
    int selectF (int cond, int whenTrue, int whenFalse, int lanes, int dst = -1) { return emitTernary (YdspIrOp::selectB, YdspValueType::float32Type, cond, whenTrue, whenFalse, lanes, dst); }

    int addI (int a, int b, int lanes) { return emitBinary (YdspIrOp::addI, YdspValueType::int32Type, a, b, lanes); }
    int subI (int a, int b, int lanes) { return emitBinary (YdspIrOp::subI, YdspValueType::int32Type, a, b, lanes); }
    int andI (int a, int b, int lanes) { return emitBinary (YdspIrOp::andI, YdspValueType::int32Type, a, b, lanes); }
    int orI (int a, int b, int lanes) { return emitBinary (YdspIrOp::orI, YdspValueType::int32Type, a, b, lanes); }
    int xorI (int a, int b, int lanes) { return emitBinary (YdspIrOp::xorI, YdspValueType::int32Type, a, b, lanes); }

    //==============================================================================

    int multiplyAdd (int a, int b, int c, int lanes)
    {
        if (! fn.fastMath && fn.packedFmaAvailable)
            return emitTernary (YdspIrOp::fmaF, YdspValueType::float32Type, a, b, c, lanes);
        return addF (c, mulF (a, b, lanes), lanes);
    }

    void lowerTanh (int x, int lanes, int dst)
    {
        const auto ax = absF (x, lanes);
        const auto x2 = mulF (x, x, lanes);

        // Interpolate (tanh(x) - x) / x^3 at six Chebyshev nodes in x^2 on
        // [0, (5/8)^2]. Only the large-argument path needs a division.
        auto p = constF (0.0022927448162f, lanes);
        for (const float c : { -0.0083439455158f, 0.021768918651f, -0.053959259577f, 0.13333303557f, -0.33333333172f })
            p = multiplyAdd (x2, p, constF (c, lanes), lanes);
        const auto smallMag = multiplyAdd (mulF (ax, x2, lanes), p, ax, lanes);

        const auto useExp = cmpF (YdspIrOp::gtF, ax, constF (0.625f, lanes), lanes);
        const auto clampedAx = minF (ax, constF (9.5f, lanes), lanes);
        // The clamped argument is in [0, 19], so neither the exponent nor the result needs clipping.
        constexpr double octaves = 2.0 / MathConstants<double>::ln2;
        const auto k = rintF (mulF (clampedAx, constF (static_cast<float> (octaves), lanes), lanes), lanes);
        const auto exp2x = emitExp2 (k, subtractOctaves (clampedAx, k, octaves, lanes), octaves, lanes);
        const auto one = constF (1.0f, lanes);
        const auto largeMag = subF (one, divF (constF (2.0f, lanes), addF (exp2x, one, lanes), lanes), lanes);

        const auto mag = selectF (useExp, largeMag, smallMag, lanes);
        const auto signMask = constI (static_cast<int32_t> (0x80000000u), lanes);
        const auto signBit = andI (emitBitcastFtoI (x, lanes), signMask, lanes);
        emitBitcastItoF (orI (emitBitcastFtoI (mag, lanes), signBit, lanes), lanes, dst);
    }

    struct SinCosPair
    {
        int input = -1;
        int quadrant = -1;
        int odd = -1;
        int sine = -1;
        int cosine = -1;
    };

    SinCosPair scalarPair, vectorPair;

    void invalidateSinCos (int result)
    {
        if (scalarPair.input == result)
            scalarPair.input = -1;
        if (vectorPair.input == result)
            vectorPair.input = -1;
    }

    std::pair<int, int> reduceAngle (int x, int lanes, float scale)
    {
        // Cody-Waite reduction by pi/2 or pi. Scaling by two is exact.
        const auto k = rintF (mulF (x, constF (0.63661977236758134308f / scale, lanes), lanes), lanes);
        const bool fused = ! fn.fastMath && fn.packedFmaAvailable;
        const auto subtract = [&] (int v, float part)
        {
            const auto c = constF (part * scale, lanes);
            if (fused)
                return emitTernary (YdspIrOp::fmsubF, YdspValueType::float32Type, k, c, v, lanes);
            return subF (v, mulF (k, c, lanes), lanes);
        };

        const auto r = fused ? subtract (x, 1.5707962512969970703125f)
                             : subtract (subtract (x, 1.5703125f), 4.837512969970703e-4f);
        constexpr double tail = 7.549789954891882e-8;
        if (fn.fastMath)
            return { k, subtract (r, static_cast<float> (tail)) };

        // Keep the residual near zeros of sin/cos. Without FMA, k * middle must be exact for |k| <= 81.
        const auto middle = fused ? static_cast<float> (tail) : 0x1.4442p-24f;
        return { k, subtract (subtract (r, middle), static_cast<float> (tail - middle)) };
    }

    int emitSinPoly (int r, int r2, int lanes, bool strictHalfTurn = false)
    {
        auto tail = constF (-2.505210838544172e-8f, lanes);
        if (strictHalfTurn)
            tail = multiplyAdd (r2, constF (1.6059043836821613e-10f, lanes), tail, lanes);
        tail = multiplyAdd (r2, tail, constF (2.755731922398589e-6f, lanes), lanes);
        tail = multiplyAdd (r2, tail, constF (-1.984126984126984e-4f, lanes), lanes);
        tail = multiplyAdd (r2, tail, constF (0.008333333333333333f, lanes), lanes);
        if (strictHalfTurn)
        {
            // Over [-pi/2, pi/2], split 1/6 into 1/8 + 1/24 so the large part
            // scales exactly and neither the cubic nor its correction rounds early.
            tail = multiplyAdd (r2, tail, constF (-1.0f / 24.0f, lanes), lanes);
            tail = multiplyAdd (r2, tail, mulF (r2, constF (-0.125f, lanes), lanes), lanes);
            return multiplyAdd (r, tail, r, lanes);
        }
        tail = multiplyAdd (r2, tail, constF (-0.16666666666666666f, lanes), lanes);
        return multiplyAdd (mulF (r, r2, lanes), tail, r, lanes);
    }

    void lowerBoundedSine (int x, int lanes, int dst)
    {
        // sin(k*pi + r) = (-1)^k sin(r). The wider interval needs only one polynomial.
        const auto [k, r] = reduceAngle (x, lanes, 2.0f);
        const auto r2 = mulF (r, r, lanes);
        const auto sine = emitSinPoly (r, r2, lanes, ! fn.fastMath);
        const auto sign = emitShift (YdspIrOp::shlI, emitFtoi (k, lanes, false), 31, lanes);
        emitBitcastItoF (xorI (emitBitcastFtoI (sine, lanes), sign, lanes), lanes, dst);
    }

    SinCosPair reduceSinCos (int x, int lanes)
    {
        const auto [k, r] = reduceAngle (x, lanes, 1.0f);
        const auto r2 = mulF (r, r, lanes);

        int sinPoly = -1;
        int cosPoly = -1;

        if (! fn.fastMath)
        {
            // Degree-11 sin / degree-10 cos gives <= 1 ULP across |x| <= 128.
            sinPoly = emitSinPoly (r, r2, lanes);

            auto cosTail = multiplyAdd (r2, constF (-2.755731922398589e-7f, lanes), constF (2.48015873015873e-5f, lanes), lanes);
            cosTail = multiplyAdd (r2, cosTail, constF (-0.001388888888888889f, lanes), lanes);
            cosTail = multiplyAdd (r2, cosTail, constF (0.041666666666666664f, lanes), lanes);
            cosTail = multiplyAdd (r2, cosTail, constF (-0.5f, lanes), lanes);
            cosPoly = multiplyAdd (r2, cosTail, constF (1.0f, lanes), lanes);
        }
        else
        {
            const auto r3 = mulF (r, r2, lanes);
            const auto r4 = mulF (r2, r2, lanes);
            auto sinTail = addF (constF (0.008331988006830215f, lanes),
                                 mulF (r2, constF (-0.0001949660509126261f, lanes), lanes),
                                 lanes);
            sinTail = addF (constF (-0.16666650772094727f, lanes), mulF (r2, sinTail, lanes), lanes);
            sinPoly = addF (r, mulF (r3, sinTail, lanes), lanes);

            auto cosTail = addF (constF (-0.0013887365348637104f, lanes),
                                 mulF (r2, constF (2.4438231776002795e-5f, lanes), lanes),
                                 lanes);
            cosTail = addF (constF (0.04166664555668831f, lanes), mulF (r2, cosTail, lanes), lanes);
            const auto cosBase = subF (constF (1.0f, lanes), mulF (constF (0.5f, lanes), r2, lanes), lanes);
            cosPoly = addF (cosBase, mulF (r4, cosTail, lanes), lanes);
        }

        const auto quadrant = emitFtoi (k, lanes, false);
        const auto parity = andI (quadrant, constI (1, lanes), lanes);
        const auto odd = cmpI (YdspIrOp::neI, parity, constI (0, lanes), lanes);
        return { x, quadrant, odd, sinPoly, cosPoly };
    }

    void lowerSinCos (int x, bool isCos, int lanes, int dst)
    {
        auto& lastPair = lanes == 1 ? scalarPair : vectorPair;
        if (lastPair.input != x)
            lastPair = reduceSinCos (x, lanes);

        const auto q = isCos ? addI (lastPair.quadrant, constI (1, lanes), lanes) : lastPair.quadrant;

        const auto mag = isCos ? selectF (lastPair.odd, lastPair.sine, lastPair.cosine, lanes)
                               : selectF (lastPair.odd, lastPair.cosine, lastPair.sine, lanes);

        const auto qBit1 = andI (q, constI (2, lanes), lanes);
        const auto signBit = emitShift (YdspIrOp::shlI, qBit1, 30, lanes);
        const auto magBits = emitBitcastFtoI (mag, lanes);
        const auto resBits = xorI (magBits, signBit, lanes);
        emitBitcastItoF (resBits, lanes, dst);
        if (dst == x)
            lastPair.input = -1;
    }

    void lowerTan (int x, int lanes, int dst)
    {
        const auto [k, r] = reduceAngle (x, lanes, 1.0f);
        const auto r2 = mulF (r, r, lanes);
        const auto r3 = mulF (r, r2, lanes);

        auto acc = addF (constF (0.005091926082968712f, lanes),
                         mulF (r2, constF (0.008254697546362877f, lanes), lanes),
                         lanes);
        acc = addF (constF (0.02316485531628132f, lanes), mulF (r2, acc, lanes), lanes);
        acc = addF (constF (0.053773827850818634f, lanes), mulF (r2, acc, lanes), lanes);
        acc = addF (constF (0.13334380090236664f, lanes), mulF (r2, acc, lanes), lanes);
        acc = addF (constF (0.33333325386047363f, lanes), mulF (r2, acc, lanes), lanes);
        const auto t = addF (r, mulF (r3, acc, lanes), lanes);

        const auto ki = emitFtoi (k, lanes, false);
        const auto qBit0 = andI (ki, constI (1, lanes), lanes);
        const auto isOdd = cmpI (YdspIrOp::neI, qBit0, constI (0, lanes), lanes);
        const auto negInv = divF (constF (-1.0f, lanes), t, lanes);
        selectF (isOdd, negInv, t, lanes, dst);
    }

    int emitAtanPoly (int z, int lanes)
    {
        // Minimax odd degree-13 polynomial for atan(z) on [0, 1] (< 5e-7 error).
        const auto z2 = mulF (z, z, lanes);
        const auto z3 = mulF (z, z2, lanes);

        auto acc = addF (constF (-0.03528965637087822f, lanes),
                         mulF (z2, constF (0.007298804819583893f, lanes), lanes),
                         lanes);
        acc = addF (constF (0.08190269768238068f, lanes), mulF (z2, acc, lanes), lanes);
        acc = addF (constF (-0.13384714722633362f, lanes), mulF (z2, acc, lanes), lanes);
        acc = addF (constF (0.19858497381210327f, lanes), mulF (z2, acc, lanes), lanes);
        acc = addF (constF (-0.3332512080669403f, lanes), mulF (z2, acc, lanes), lanes);

        return addF (z, mulF (z3, acc, lanes), lanes);
    }

    void lowerAtan (int x, int lanes, int dst)
    {
        const auto ax = absF (x, lanes);
        const auto one = constF (1.0f, lanes);
        const auto gt1 = cmpF (YdspIrOp::gtF, ax, one, lanes);
        const auto z = selectF (gt1, divF (one, ax, lanes), ax, lanes);
        const auto poly = emitAtanPoly (z, lanes);
        const auto mag = selectF (gt1, subF (constF (1.5707963267948966f, lanes), poly, lanes), poly, lanes);

        const auto signMask = constI (static_cast<int32_t> (0x80000000u), lanes);
        const auto signBit = andI (emitBitcastFtoI (x, lanes), signMask, lanes);
        const auto resBits = orI (emitBitcastFtoI (mag, lanes), signBit, lanes);
        emitBitcastItoF (resBits, lanes, dst);
    }

    void lowerAtan2 (int y, int x, int lanes, int dst)
    {
        const auto ax = absF (x, lanes);
        const auto ay = absF (y, lanes);
        const auto mx = maxF (ax, ay, lanes);
        const auto mn = minF (ax, ay, lanes);
        const auto safeMx = maxF (mx, constF (1.17549435e-38f, lanes), lanes);
        const auto ratio = divF (mn, safeMx, lanes);
        const auto poly = emitAtanPoly (ratio, lanes);

        const auto ayGtAx = cmpF (YdspIrOp::gtF, ay, ax, lanes);
        auto angle = selectF (ayGtAx, subF (constF (1.5707963267948966f, lanes), poly, lanes), poly, lanes);

        const auto zero = constF (0.0f, lanes);
        const auto xLt0 = cmpF (YdspIrOp::ltF, x, zero, lanes);
        angle = selectF (xLt0, subF (constF (3.1415926535897932f, lanes), angle, lanes), angle, lanes);

        const auto signMask = constI (static_cast<int32_t> (0x80000000u), lanes);
        const auto signBit = andI (emitBitcastFtoI (y, lanes), signMask, lanes);
        const auto resBits = orI (emitBitcastFtoI (angle, lanes), signBit, lanes);
        emitBitcastItoF (resBits, lanes, dst);
    }

    /** Returns x - k / octavesPerUnit, for |k| <= 127. */
    int subtractOctaves (int x, int k, double octavesPerUnit, int lanes)
    {
        if (octavesPerUnit == 1.0)
            return subF (x, k, lanes);

        // The high part has 17 significant bits, so k * high is exact.
        const double octave = 1.0 / octavesPerUnit;
        const auto high = std::bit_cast<float> (std::bit_cast<uint32> (static_cast<float> (octave)) & 0xffffff80u);
        const auto r = subF (x, mulF (k, constF (high, lanes), lanes), lanes);
        return subF (r, mulF (k, constF (static_cast<float> (octave - high), lanes), lanes), lanes);
    }

    /** Returns 2^(k + r * octavesPerUnit), for an integer k in [-126, 127] and |r * octavesPerUnit| <= 0.5. */
    int emitExp2 (int k, int r, double octavesPerUnit, int lanes)
    {
        // Minimax polynomial of (2^r - 1) / r, with a relative error of 2^-28.9.
        constexpr double coefficients[] { 0.6931472029849, 0.24022647896896, 0.055503321630843, 0.009618438600153, 0.0013399003410393, 0.00015353258122618 };
        float scaled[std::size (coefficients)];
        double scale = 1.0;
        for (size_t i = 0; i < std::size (coefficients); ++i)
            scaled[i] = static_cast<float> (coefficients[i] * (scale *= octavesPerUnit));

        auto poly = constF (scaled[5], lanes);
        for (int i = 4; i >= 0; --i)
            poly = multiplyAdd (r, poly, constF (scaled[i], lanes), lanes);
        poly = multiplyAdd (r, poly, constF (1.0f, lanes), lanes);

        // At 2^23 the float spacing is one. Extract k + 127 from the low
        // bits without a potentially trapping float-to-int conversion on NaN.
        const auto biased = emitBitcastFtoI (addF (k, constF (8388608.0f + 127.0f, lanes), lanes), lanes);
        return mulF (poly, emitBitcastItoF (emitShift (YdspIrOp::shlI, biased, 23, lanes), lanes), lanes);
    }

    // Keeps the scale of the result in the normal float32 range.
    int emitExponent (int octaves, int lanes)
    {
        return clampF (rintF (octaves, lanes), constF (-126.0f, lanes), constF (127.0f, lanes), lanes);
    }

    int clipExp2 (int res, int octaves, int lanes, int dst = -1)
    {
        // Scalar x64 treats unordered as below, so use ordered greater-than
        // to let a NaN propagate through the polynomial instead of flushing it.
        const auto underflow = cmpF (YdspIrOp::gtF, constF (-126.0f, lanes), octaves, lanes);
        res = selectF (underflow, constF (0.0f, lanes), res, lanes);

        const auto overflow = cmpF (YdspIrOp::geF, octaves, constF (128.0f, lanes), lanes);
        return selectF (overflow, constF (std::numeric_limits<float>::infinity(), lanes), res, lanes, dst);
    }

    /** Emits exp (factor * x). Reducing x by the factor keeps the rounding error of
        their product out of the result, which would multiply it by |factor * x|. */
    void lowerExp (int x, double factor, int lanes, int dst)
    {
        const double octavesPerUnit = factor / MathConstants<double>::ln2;
        const auto octaves = octavesPerUnit == 1.0 ? x : mulF (x, constF (static_cast<float> (octavesPerUnit), lanes), lanes);
        const auto k = emitExponent (octaves, lanes);
        clipExp2 (emitExp2 (k, subtractOctaves (x, k, octavesPerUnit, lanes), octavesPerUnit, lanes), octaves, lanes, dst);
    }

    /** Splits x > 0 into 2^exponent * m, with m around 1, and returns the exponent and (m - 1) / (m + 1). */
    std::pair<int, int> splitForLog (int x, int lanes, bool clamped = false)
    {
        // Keep the fast path in the normal range.
        const auto safeX = clamped ? x : maxF (x, constF (1.17549435e-38f, lanes), lanes);
        const auto bits = emitBitcastFtoI (safeX, lanes);

        // Start each bin at the first float above 1/sqrt(2). The signed
        // distance in bins gives the exponent without a per-lane adjustment.
        const auto delta = subI (bits, constI (0x3f3504f4, lanes), lanes);
        const auto exponent = emitItof (emitShift (YdspIrOp::shrI, delta, 23, lanes), lanes);
        const auto scale = andI (delta, constI (-0x00800000, lanes), lanes);
        const auto m = emitBitcastItoF (subI (bits, scale, lanes), lanes);

        const auto one = constF (1.0f, lanes);
        return { exponent, divF (subF (m, one, lanes), addF (m, one, lanes), lanes) };
    }

    /** Emits scale * log (m) for s = (m - 1) / (m + 1). */
    int emitLogOfMantissa (int s, double scale, int lanes)
    {
        // Minimax polynomial of (log (m) - 2 s) / s^3, with a relative error of 2^-30 for log (m).
        const auto coefficient = [&] (double value) { return constF (static_cast<float> (value * scale), lanes); };
        const auto s2 = mulF (s, s, lanes);
        auto tail = addF (coefficient (0.39977538), mulF (s2, coefficient (0.29871837), lanes), lanes);
        tail = addF (coefficient (0.66666776), mulF (s2, tail, lanes), lanes);
        return addF (mulF (coefficient (2.0), s, lanes), mulF (mulF (s, s2, lanes), tail, lanes), lanes);
    }

    void lowerLog (int x, bool base10, int lanes, int dst, bool clamped)
    {
        const auto [exponent, s] = splitForLog (x, lanes, clamped);
        const auto eHi = mulF (exponent, constF (base10 ? 0.301025390625f : 0.693115234375f, lanes), lanes);
        const auto eLo = mulF (exponent, constF (base10 ? 4.605038981195214e-6f : 3.1946184426080435e-5f, lanes), lanes);
        const auto logVal = addF (eHi, addF (eLo, emitLogOfMantissa (s, base10 ? 1.0 / MathConstants<double>::ln10 : 1.0, lanes), lanes), lanes);

        const auto belowInfinity = cmpF (YdspIrOp::ltF, x, constF (std::numeric_limits<float>::infinity(), lanes), lanes);
        if (clamped)
        {
            selectF (belowInfinity, logVal, x, lanes, dst);
            return;
        }

        const auto zero = constF (0.0f, lanes);
        const auto isZero = cmpF (YdspIrOp::eqF, x, zero, lanes);
        const auto isNeg = cmpF (YdspIrOp::ltF, x, zero, lanes);

        const auto zeroHandled = selectF (isZero, constF (-std::numeric_limits<float>::infinity(), lanes), logVal, lanes);
        const auto positiveHandled = selectF (belowInfinity, zeroHandled, x, lanes);
        selectF (isNeg, constF (std::numeric_limits<float>::quiet_NaN(), lanes), positiveHandled, lanes, dst);
    }

    void lowerPow (int a, int b, int lanes, int dst)
    {
        const auto zero = constF (0.0f, lanes);
        const auto one = constF (1.0f, lanes);
        const auto infinity = constF (std::numeric_limits<float>::infinity(), lanes);
        const auto magnitude = absF (a, lanes);
        const auto finite = cmpF (YdspIrOp::ltF, magnitude, infinity, lanes);
        const auto negative = andB (finite, cmpF (YdspIrOp::ltF, a, zero, lanes), lanes);

        // The logarithm polynomial assumes normal inputs. Restore log(0),
        // log(+inf) and log(NaN) before applying the signed exponent.
        const auto [exponent, s] = splitForLog (magnitude, lanes);
        auto log2M = selectF (finite, emitLogOfMantissa (s, 1.0 / MathConstants<double>::ln2, lanes), magnitude, lanes);
        log2M = selectF (cmpF (YdspIrOp::eqF, magnitude, zero, lanes), constF (-std::numeric_limits<float>::infinity(), lanes), log2M, lanes);
        const auto octaves = mulF (b, addF (exponent, log2M, lanes), lanes);
        const auto k = emitExponent (octaves, lanes);

        // Rounding b * exponent would multiply the error of the result by its
        // size. The high part of b has 17 significant bits, so its product is exact.
        const auto bHi = emitBitcastItoF (andI (emitBitcastFtoI (b, lanes), constI (-128, lanes), lanes), lanes);
        const auto bLo = subF (b, bHi, lanes);
        const auto r = addF (subF (mulF (bHi, exponent, lanes), k, lanes),
                             addF (mulF (bLo, exponent, lanes), mulF (b, log2M, lanes), lanes),
                             lanes);
        const auto res = clipExp2 (emitExp2 (k, r, 1.0, lanes), octaves, lanes);

        // Test parity without narrowing the exponent to an integer. Beyond
        // 2^24 every finite float32 integer is even.
        const auto half = mulF (b, constF (0.5f, lanes), lanes);
        const auto integral = cmpF (YdspIrOp::eqF, b, rintF (b, lanes), lanes);
        const auto even = cmpF (YdspIrOp::eqF, half, rintF (half, lanes), lanes);
        const auto sign = andI (emitBitcastFtoI (a, lanes), constI (std::numeric_limits<int32>::min(), lanes), lanes);
        const auto signedResult = emitBitcastItoF (orI (emitBitcastFtoI (res, lanes), sign, lanes), lanes);
        const auto integerPower = selectF (even, res, signedResult, lanes);
        const auto fractionalPower = selectF (negative, constF (std::numeric_limits<float>::quiet_NaN(), lanes), res, lanes);
        auto power = selectF (integral, integerPower, fractionalPower, lanes);
        const auto unitLimit = andB (cmpF (YdspIrOp::eqF, magnitude, one, lanes),
                                     cmpF (YdspIrOp::eqF, absF (b, lanes), infinity, lanes), lanes);
        power = selectF (unitLimit, one, power, lanes);
        power = selectF (cmpF (YdspIrOp::eqF, a, one, lanes), one, power, lanes);
        selectF (cmpF (YdspIrOp::eqF, b, zero, lanes), one, power, lanes, dst);
    }

private:
    YdspIrFunction& fn;
    std::vector<YdspIrInst>& out;
    std::vector<YdspIrInst>& constOut;
    std::unordered_map<uint32_t, int> scalarFloatConsts;
    std::unordered_map<uint64_t, int> vectorFloatConsts;
    std::unordered_map<int32_t, int> scalarIntConsts;
    std::unordered_map<uint64_t, int> vectorIntConsts;
};

int findConstPreheader (const YdspIrFunction& fn, int blockIndex, const auto& isEligible)
{
    int best = -1;

    for (const auto& loop : fn.loops)
    {
        if (loop.unrolled || loop.headerBlock < 1 || blockIndex < loop.headerBlock || blockIndex >= loop.exitBlock)
            continue;

        const int preheader = loop.headerBlock - 1;
        const auto& pre = fn.blocks[static_cast<size_t> (preheader)];
        if (pre.term != YdspIrTerm::fallthrough && ! (pre.term == YdspIrTerm::branch && pre.termTarget == loop.headerBlock))
            continue;

        bool hasRemainingCall = false;
        for (int b = loop.headerBlock; b < loop.exitBlock && b < static_cast<int> (fn.blocks.size()); ++b)
        {
            const auto& insts = fn.blocks[static_cast<size_t> (b)].insts;
            hasRemainingCall = std::any_of (insts.begin(), insts.end(), [&] (const auto& inst)
            {
                return isLibraryCall (inst.op) && ! isEligible (inst);
            });
            if (hasRemainingCall)
                break;
        }

        if (! hasRemainingCall && (best < 0 || preheader < best))
            best = preheader;
    }

    return best;
}

enum class TrigReduction : uint8 { general, quadrant, halfTurn };

std::vector<TrigReduction> analyzeTranscendentalInputs (YdspIrFunction& fn, bool& changed);

} // namespace

//==============================================================================

bool YdspOptimizer::lowerFastMathTranscendentals (YdspIrFunction& fn)
{
    if (! fn.fastMath)
        return false;

    int maxResultId = -1;
    bool hasLogOrExp = false;
    bool hasSin = false;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            hasLogOrExp |= inst.op == YdspIrOp::logF || inst.op == YdspIrOp::log10F || inst.op == YdspIrOp::expF;
            hasSin |= inst.op == YdspIrOp::sinF;
            if (inst.result > maxResultId)
                maxResultId = inst.result;
        }

    if (maxResultId >= 0 && static_cast<size_t> (maxResultId) >= fn.valueTypes.size())
        fn.valueTypes = resolveValueTypes (fn);

    const auto valueTypeOf = [&fn] (int id) noexcept -> YdspValueType
    {
        if (id < 0 || static_cast<size_t> (id) >= fn.valueTypes.size())
            return YdspValueType::boolType;

        return fn.valueTypes[static_cast<size_t> (id)];
    };

    const auto isEligible = [&valueTypeOf] (const YdspIrInst& inst) noexcept -> bool
    {
        if (! isInlineFastMathTranscendental (inst.op))
            return false;

        if (valueTypeOf (inst.result) != YdspValueType::float32Type
            || valueTypeOf (inst.a) != YdspValueType::float32Type)
            return false;

        if ((inst.op == YdspIrOp::powF || inst.op == YdspIrOp::atan2F)
            && valueTypeOf (inst.b) != YdspValueType::float32Type)
            return false;

        return true;
    };

    // Level detectors often clamp to a positive floor before converting to dB, and
    // gains come back from dB as exp (x * constant).
    std::unordered_set<int> positiveFloors;
    std::unordered_map<int, std::pair<int, double>> scaledValues;
    if (hasLogOrExp)
    {
        const YdspValueUseCounts counts (fn);
        std::unordered_map<int, double> constants;
        const auto isPositive = [&] (int id)
        {
            const auto it = constants.find (id);
            return it != constants.end() && static_cast<float> (it->second) >= std::numeric_limits<float>::min();
        };

        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
            {
                if (! counts.definedOnce (inst.result))
                    continue;

                if (inst.op == YdspIrOp::constF)
                    constants.emplace (inst.result, inst.fvalue);
                else if (inst.op == YdspIrOp::vsplat && constants.count (inst.a))
                    constants.emplace (inst.result, constants.at (inst.a));
                else if (inst.op == YdspIrOp::maxF && (isPositive (inst.a) || isPositive (inst.b)))
                    positiveFloors.insert (inst.result);
                else if (inst.op == YdspIrOp::mulF)
                    for (const auto& [value, factor] : { std::pair { inst.a, inst.b }, std::pair { inst.b, inst.a } })
                        if (const auto it = constants.find (factor); it != constants.end() && counts.definedOnce (value)
                            && valueTypeOf (value) == YdspValueType::float32Type
                            && std::abs (it->second) > 1.0e-5 && std::abs (it->second) < 1.0e5)
                            scaledValues[inst.result] = { value, it->second };
            }
    }

    bool changed = false;
    std::vector<TrigReduction> angles;
    if (hasSin)
        angles = analyzeTranscendentalInputs (fn, changed);

    for (size_t blockIndex = 0; blockIndex < fn.blocks.size(); ++blockIndex)
    {
        auto& block = fn.blocks[blockIndex];

        if (std::none_of (block.insts.begin(), block.insts.end(), isEligible))
            continue;

        const int preheader = findConstPreheader (fn, static_cast<int> (blockIndex), isEligible);
        std::vector<YdspIrInst> lowered;
        std::vector<YdspIrInst> hoistedConsts;
        lowered.reserve (block.insts.size() * 8);

        FastMathBuilder builder (fn, lowered, preheader >= 0 ? hoistedConsts : lowered);

        for (const auto& inst : block.insts)
        {
            builder.invalidateSinCos (inst.result);

            if (! isEligible (inst))
            {
                lowered.push_back (inst);
                continue;
            }

            changed = true;
            const int lanes = fn.laneCountOf (inst.result);
            const int a = builder.ensureLanes (inst.a, lanes);

            switch (inst.op)
            {
                case YdspIrOp::tanhF:
                    builder.lowerTanh (a, lanes, inst.result);
                    break;

                case YdspIrOp::sinF:
                    if (angles[inst.a] == TrigReduction::halfTurn)
                        builder.lowerBoundedSine (a, lanes, inst.result);
                    else
                        builder.lowerSinCos (a, false, lanes, inst.result);
                    break;

                case YdspIrOp::cosF:
                    builder.lowerSinCos (a, true, lanes, inst.result);
                    break;

                case YdspIrOp::tanF:
                    builder.lowerTan (a, lanes, inst.result);
                    break;

                case YdspIrOp::atanF:
                    builder.lowerAtan (a, lanes, inst.result);
                    break;

                case YdspIrOp::atan2F:
                {
                    const int b = builder.ensureLanes (inst.b, lanes);
                    builder.lowerAtan2 (a, b, lanes, inst.result);
                    break;
                }

                case YdspIrOp::expF:
                    if (const auto it = scaledValues.find (inst.a); it != scaledValues.end())
                        builder.lowerExp (builder.ensureLanes (it->second.first, lanes), it->second.second, lanes, inst.result);
                    else
                        builder.lowerExp (a, 1.0, lanes, inst.result);
                    break;

                case YdspIrOp::logF:
                case YdspIrOp::log10F:
                    builder.lowerLog (a, inst.op == YdspIrOp::log10F, lanes, inst.result, positiveFloors.count (inst.a) != 0);
                    break;

                case YdspIrOp::powF:
                {
                    const int b = builder.ensureLanes (inst.b, lanes);
                    builder.lowerPow (a, b, lanes, inst.result);
                    break;
                }

                default:
                    lowered.push_back (inst);
                    break;
            }
        }

        block.insts = std::move (lowered);

        if (preheader >= 0 && ! hoistedConsts.empty())
        {
            auto& preInsts = fn.blocks[static_cast<size_t> (preheader)].insts;
            preInsts.insert (preInsts.end(), hoistedConsts.begin(), hoistedConsts.end());
        }
    }

    return changed;
}

namespace
{

// Identify angles in [-128, 128] and annotate strict vector powers with known bases.
std::vector<TrigReduction> analyzeTranscendentalInputs (YdspIrFunction& fn, bool& changed)
{
    std::vector<std::optional<double>> maxAbs (fn.valueTypes.size(), std::nullopt);
    std::unordered_map<int, std::optional<double>> arrayMaxAbs;
    std::vector<int> defCount (fn.valueTypes.size(), 0);
    std::unordered_map<int, int> floorInputs;
    std::vector<uint8> powerBase (fn.valueTypes.size());

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.result >= 0 && static_cast<size_t> (inst.result) < defCount.size())
                ++defCount[static_cast<size_t> (inst.result)];

            if (inst.op == YdspIrOp::floorF && inst.result >= 0 && inst.a >= 0)
                floorInputs[inst.result] = inst.a;
        }

    const auto isDeclaredStateArray = [&fn] (int memIndex) noexcept -> bool
    {
        for (const auto& array : fn.stateArrays)
            if (isFloatValueType (array.type) && memIndex >= array.base && memIndex < array.base + array.length)
                return true;

        return false;
    };

    const auto boundOf = [&maxAbs] (int id) noexcept -> std::optional<double>
    {
        if (id < 0 || static_cast<size_t> (id) >= maxAbs.size())
            return std::nullopt;
        return maxAbs[static_cast<size_t> (id)];
    };

    for (int pass = 0; pass < 3; ++pass)
    {
        for (auto& block : fn.blocks)
        {
            for (auto& inst : block.insts)
            {
                if (inst.op == YdspIrOp::storeStateArrayF)
                {
                    if (isDeclaredStateArray (inst.memIndex))
                        continue;

                    const auto b = boundOf (inst.b);
                    auto& slot = arrayMaxAbs[inst.memIndex];
                    if (b.has_value())
                        slot = slot.has_value() ? std::max (*slot, *b) : *b;
                    else
                        slot = std::numeric_limits<double>::infinity();
                    continue;
                }

                if (inst.result < 0 || static_cast<size_t> (inst.result) >= maxAbs.size())
                    continue;

                if (defCount[static_cast<size_t> (inst.result)] != 1)
                    continue;

                std::optional<double> b;
                switch (inst.op)
                {
                    case YdspIrOp::constF:
                        b = std::abs (inst.fvalue);
                        if (inst.fvalue == 2.0 || inst.fvalue == 10.0)
                            powerBase[inst.result] = static_cast<uint8> (inst.fvalue);
                        break;
                    case YdspIrOp::vsplat:
                        powerBase[inst.result] = powerBase[inst.a];
                        [[fallthrough]];
                    case YdspIrOp::vextractF:
                    case YdspIrOp::movF:
                    case YdspIrOp::negF:
                    case YdspIrOp::absF:
                        b = boundOf (inst.a);
                        break;
                    case YdspIrOp::powF:
                        if (! fn.fastMath && fn.laneCountOf (inst.result) > 1 && powerBase[inst.a] != 0 && inst.vectorPowerBase == 0)
                        {
                            inst.vectorPowerBase = powerBase[inst.a];
                            changed = true;
                        }
                        break;
                    case YdspIrOp::sinF:
                    case YdspIrOp::cosF:
                        if (fn.fastMath)
                            break;
                        [[fallthrough]];
                    case YdspIrOp::tanhF:
                        b = 1.0;
                        break;
                    case YdspIrOp::mulF:
                    {
                        const auto ba = boundOf (inst.a);
                        const auto bb = boundOf (inst.b);
                        if (ba.has_value() && bb.has_value())
                            b = *ba * *bb;
                        break;
                    }
                    case YdspIrOp::addF:
                    {
                        const auto ba = boundOf (inst.a);
                        const auto bb = boundOf (inst.b);
                        if (ba.has_value() && bb.has_value())
                            b = *ba + *bb;
                        break;
                    }
                    case YdspIrOp::subF:
                    {
                        if (const auto fl = floorInputs.find (inst.b); fl != floorInputs.end() && fl->second == inst.a
                            && defCount[inst.a] == 1 && defCount[inst.b] == 1)
                        {
                            b = 1.0;
                        }
                        else
                        {
                            const auto ba = boundOf (inst.a);
                            const auto bb = boundOf (inst.b);
                            if (ba.has_value() && bb.has_value())
                                b = *ba + *bb;
                        }
                        break;
                    }
                    case YdspIrOp::loadStateArrayF:
                    {
                        if (const auto it = arrayMaxAbs.find (inst.memIndex);
                            it != arrayMaxAbs.end() && it->second.has_value() && std::isfinite (*it->second))
                            b = *it->second;
                        break;
                    }
                    default:
                        break;
                }

                if (b.has_value() && std::isfinite (*b))
                    maxAbs[static_cast<size_t> (inst.result)] = *b;
            }
        }
    }

    const bool singleSine = fn.fastMath || fn.packedFmaAvailable;
    std::vector<TrigReduction> angles (maxAbs.size(), TrigReduction::general);
    for (size_t i = 0; i < maxAbs.size(); ++i)
        if (maxAbs[i].has_value() && *maxAbs[i] <= 128.0)
            angles[i] = singleSine ? TrigReduction::halfTurn : TrigReduction::quadrant;

    // Keep both results on the shared quadrant reduction, in either call order.
    if (singleSine)
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.op == YdspIrOp::cosF && static_cast<size_t> (inst.a) < angles.size() && angles[inst.a] == TrigReduction::halfTurn)
                    angles[inst.a] = TrigReduction::quadrant;

    return angles;
}

} // namespace

bool YdspOptimizer::lowerStrictVectorTranscendentals (YdspIrFunction& fn)
{
    if (fn.fastMath || ! fn.vectorMathEnabled)
        return false;

    int maxResultId = -1;
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result > maxResultId)
                maxResultId = inst.result;

    if (maxResultId >= 0 && static_cast<size_t> (maxResultId) >= fn.valueTypes.size())
        fn.valueTypes = resolveValueTypes (fn);

    const auto valueTypeOf = [&fn] (int id) noexcept -> YdspValueType
    {
        if (id < 0 || static_cast<size_t> (id) >= fn.valueTypes.size())
            return YdspValueType::boolType;

        return fn.valueTypes[static_cast<size_t> (id)];
    };

    bool changed = false;
    const auto angles = analyzeTranscendentalInputs (fn, changed);
    const auto isEligible = [&fn, &valueTypeOf, &angles] (const YdspIrInst& inst) noexcept -> bool
    {
        if (inst.result < 0 || fn.laneCountOf (inst.result) <= 1)
            return false;

        if (valueTypeOf (inst.result) != YdspValueType::float32Type
            || valueTypeOf (inst.a) != YdspValueType::float32Type)
            return false;

        if (inst.op == YdspIrOp::tanhF)
            return true;

        if (inst.op == YdspIrOp::sinF || inst.op == YdspIrOp::cosF)
            return angles[inst.a] != TrigReduction::general;

        return false;
    };

    for (size_t blockIndex = 0; blockIndex < fn.blocks.size(); ++blockIndex)
    {
        auto& block = fn.blocks[blockIndex];

        if (std::none_of (block.insts.begin(), block.insts.end(), isEligible))
            continue;

        const int preheader = findConstPreheader (fn, static_cast<int> (blockIndex), isEligible);
        // Delay independent shapers so their shared polynomial constants need not survive a call.
        auto& ops = block.insts;
        for (size_t i = ops.size(); preheader < 0 && i-- > 0;)
        {
            const auto& shaper = ops[i];
            if (shaper.op != YdspIrOp::tanhF || ! isEligible (shaper))
                continue;

            size_t lastCall = i;
            for (size_t j = i + 1; j < ops.size() && j <= i + 32; ++j)
            {
                const auto& next = ops[j];
                if (next.result < 0 || next.op == YdspIrOp::phi || next.result == shaper.a || next.result == shaper.result
                    || (isValueIdOperand (next.op, 0) && next.a == shaper.result) || next.b == shaper.result || next.c == shaper.result)
                    break;

                if (isLibraryCall (next.op) && ! isEligible (next))
                    lastCall = j;
            }

            if (lastCall > i)
                std::rotate (ops.begin() + i, ops.begin() + i + 1, ops.begin() + lastCall + 1);
        }

        std::vector<YdspIrInst> lowered;
        std::vector<YdspIrInst> hoistedConsts;
        lowered.reserve (block.insts.size() * 8);

        FastMathBuilder builder (fn, lowered, preheader >= 0 ? hoistedConsts : lowered);

        for (const auto& inst : block.insts)
        {
            builder.invalidateSinCos (inst.result);

            if (! isEligible (inst))
            {
                lowered.push_back (inst);
                continue;
            }

            changed = true;
            const int lanes = fn.laneCountOf (inst.result);
            const int a = builder.ensureLanes (inst.a, lanes);

            if (inst.op == YdspIrOp::tanhF)
                builder.lowerTanh (a, lanes, inst.result);
            else if (angles[inst.a] == TrigReduction::halfTurn)
                builder.lowerBoundedSine (a, lanes, inst.result);
            else
                builder.lowerSinCos (a, inst.op == YdspIrOp::cosF, lanes, inst.result);
        }

        block.insts = std::move (lowered);

        if (preheader >= 0 && ! hoistedConsts.empty())
        {
            auto& preInsts = fn.blocks[static_cast<size_t> (preheader)].insts;
            preInsts.insert (preInsts.end(), hoistedConsts.begin(), hoistedConsts.end());
        }
    }

    return changed;
}

} // namespace yup
