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

namespace detail
{

//==============================================================================
/** Runs the kernel of a node at 2, 4 or 8 times the rate of the graph, or at that
    fraction of it, resampling its float32 streams on the way in and on the way out.

    At a multiple of the rate the kernel runs on each block as a whole. At a fraction of
    it, the samples of a block that don't make a whole one at the lower rate wait for the
    next block, and the output is late by as many.
*/
class YdspRateConverter
{
public:
    //==============================================================================
    /** Returns true for a supported non-unity rate change. */
    static bool canConvert (int multiplier, int divider) noexcept;

    /** Creates the converter of a node canConvert() accepts. Set overwritesOutputs
        only for kernels that write every sample without reading output buffers. */
    YdspRateConverter (int multiplier, int divider, int numInputs, int numOutputs, bool overwritesOutputs) noexcept;
    YdspRateConverter (YdspRateConverter&&) noexcept = default;

    //==============================================================================
    /** Allocates the resamplers and the buffers for blocks of up to maxBlockSize. */
    void prepare (double sampleRate, int maxBlockSize);

    /** Sample storage owned directly by the converter, not by the resamplers. */
    size_t getBufferBytes() const noexcept
    {
        return (inputData.size() + outputData.size() + pendingInputs.size() + pendingOutputs.size()) * sizeof (float);
    }

    /** Clears the history of the resamplers and the samples waiting for the next block. */
    void reset() noexcept;

    /** Silences buffered audio without moving the next low-rate tick. */
    void clearHistory() noexcept;

    /** Whether processing one more graph frame will run the kernel. */
    bool ticksNextFrame() const noexcept { return numPendingOutputs == 0; }

    /** Runs the kernel on a block: ctx gives its inputs at the rate of the graph, and
        outputs is where its outputs go at that rate. */
    void process (const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept;

private:
    //==============================================================================
    template <int Factor>
    using Resampler = SincOversampler<float, Factor, ydspOversamplerSincRadius>;

    template <int Factor>
    struct Stage
    {
        std::unique_ptr<Resampler<Factor>> resampler;    // the oversampler, or the decimator
        std::unique_ptr<Resampler<Factor>> interpolator; // at a fraction of the rate only
    };

    template <typename Function>
    void withStage (Function&& function)
    {
        switch (factor)
        {
            case 2:
                function (stage2);
                break;

            case 4:
                function (stage4);
                break;

            case 8:
                function (stage8);
                break;

            default:
                jassertfalse;
                break;
        }
    }

    template <int Factor>
    void prepareStage (Stage<Factor>& stage, double sampleRate, int maxBlockSize);

    template <int Factor>
    void oversample (Stage<Factor>& stage, const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept;

    template <int Factor>
    void undersample (Stage<Factor>& stage, const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept;

    void runKernel (const YdspCompiledKernel& kernel, YdspKernelContext& ctx, int numSamples) noexcept;

    //==============================================================================
    const int factor;
    const bool isOversampling;
    const bool overwritesOutputs;
    const int numInputs;
    const int numOutputs;

    Stage<2> stage2;
    Stage<4> stage4;
    Stage<8> stage8;

    // What the kernel reads and writes at its own rate
    std::vector<float> inputData, outputData;
    std::vector<float*> inputPointers, outputPointers;

    // At a fraction of the rate: what waits for the next block
    std::vector<float> pendingInputs, pendingOutputs;
    int numPendingInputs = 0;
    int numPendingOutputs = 0;

    YUP_DECLARE_NON_COPYABLE (YdspRateConverter)
};

} // namespace detail

} // namespace yup
