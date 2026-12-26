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

namespace detail
{

//==============================================================================

void YdspStreamConnection::prepareDelay (int maxBlockSize, int voiceCount)
{
    const bool strided = readsVoiceScratch && voiceCount > 1;
    const auto lanes = static_cast<size_t> (strided ? voiceCount : 1);

    delayWritePos.assign (lanes, 0);

    if (delaySamples <= 0)
    {
        delayData.clear();
        delayOutput.clear();
        return;
    }

    const auto ring = static_cast<size_t> (delaySamples + maxBlockSize);
    delayData.assign (ring * lanes, 0.0f);
    delayOutput.assign (static_cast<size_t> (maxBlockSize), 0.0f);
}

void YdspStreamConnection::clearDelay() noexcept
{
    std::fill (delayData.begin(), delayData.end(), 0.0f);
    std::fill (delayOutput.begin(), delayOutput.end(), 0.0f);
    std::fill (delayWritePos.begin(), delayWritePos.end(), 0);
}

const void* YdspStreamConnection::runDelay (const void* source, int blockSize, int voice, Span<const int> silenceOffsets) noexcept
{
    const auto lane = voice >= 0 ? voice : 0;
    const auto numLanes = static_cast<int> (delayWritePos.size());
    const auto stride = static_cast<int> (delayData.size()) / numLanes;
    const auto base = static_cast<size_t> (lane) * static_cast<size_t> (stride);

    const auto* __restrict src = static_cast<const float*> (source);
    auto* __restrict delayed = delayOutput.data();
    auto* __restrict ring = delayData.data() + base;
    auto& writePos = delayWritePos[static_cast<size_t> (lane)];
    auto readPos = writePos - delaySamples;
    if (readPos < 0)
        readPos += stride;

    int i = 0;
    const auto delayUntil = [&] (int end)
    {
        for (; i < end; ++i)
        {
            ring[static_cast<size_t> (writePos)] = src[i];
            delayed[i] = ring[static_cast<size_t> (readPos)];
            if (++writePos == stride)
                writePos = 0;
            if (++readPos == stride)
                readPos = 0;
        }
    };

    for (const int offset : silenceOffsets)
    {
        delayUntil (offset);
        std::fill_n (ring, stride, 0.0f);
    }

    delayUntil (blockSize);

    return delayed;
}

//==============================================================================

void accumulateStream (void* __restrict dst, const void* __restrict src, YdspValueType type, int blockSize) noexcept
{
    if (type == YdspValueType::float64Type)
    {
        auto* __restrict out = static_cast<double*> (dst);
        const auto* __restrict in = static_cast<const double*> (src);

        for (int i = 0; i < blockSize; ++i)
            out[i] += in[i];

        return;
    }

    jassert (type == YdspValueType::float32Type);
    if (type != YdspValueType::float32Type)
        return;

    auto* __restrict out = static_cast<float*> (dst);
    const auto* __restrict in = static_cast<const float*> (src);

    for (int i = 0; i < blockSize; ++i)
        out[i] += in[i];
}

void combineStreams (void* __restrict dst, const void* srcA, const void* srcB, YdspValueType type, int blockSize) noexcept
{
    if (type == YdspValueType::float64Type)
    {
        auto* __restrict out = static_cast<double*> (dst);
        const auto* inA = static_cast<const double*> (srcA);
        const auto* inB = static_cast<const double*> (srcB);

        for (int i = 0; i < blockSize; ++i)
            out[i] = inA[i] + inB[i];

        return;
    }

    jassert (type == YdspValueType::float32Type);
    if (type != YdspValueType::float32Type)
        return;

    auto* __restrict out = static_cast<float*> (dst);
    const auto* inA = static_cast<const float*> (srcA);
    const auto* inB = static_cast<const float*> (srcB);

    for (int i = 0; i < blockSize; ++i)
        out[i] = inA[i] + inB[i];
}

} // namespace detail

} // namespace yup
