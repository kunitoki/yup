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

bool YdspRateConverter::canConvert (int multiplier, int divider, int numInputs, int numOutputs) noexcept
{
    const auto factor = multiplier > 1 ? multiplier : divider;

    return (factor == 2 || factor == 4 || factor == 8)
        && numOutputs > 0
        && (numInputs == numOutputs || numInputs == 0);
}

YdspRateConverter::YdspRateConverter (int multiplier, int divider, int numInputsToUse, int numOutputsToUse) noexcept
    : factor (multiplier > 1 ? multiplier : divider)
    , isOversampling (multiplier > 1)
    , numInputs (numInputsToUse)
    , numOutputs (numOutputsToUse)
{
    jassert (canConvert (multiplier, divider, numInputs, numOutputs));
}

//==============================================================================

void YdspRateConverter::prepare (double sampleRate, int maxBlockSize)
{
    withStage ([&] (auto& stage)
    {
        prepareStage (stage, sampleRate, maxBlockSize);
    });
}

template <int Factor>
void YdspRateConverter::prepareStage (Stage<Factor>& stage, double sampleRate, int maxBlockSize)
{
    const auto channels = jmax (numInputs, numOutputs);

    inputPointers.resize (static_cast<size_t> (numInputs));
    outputPointers.resize (static_cast<size_t> (numOutputs));

    if (isOversampling)
    {
        const auto kernelBlockSize = static_cast<size_t> (maxBlockSize * Factor);

        inputData.assign (static_cast<size_t> (numInputs > 0 ? numInputs : numOutputs) * kernelBlockSize, 0.0f);
        silentInputPointers.clear();

        if (numInputs == 0)
            for (int channel = 0; channel < numOutputs; ++channel)
                silentInputPointers.push_back (inputData.data() + static_cast<size_t> (channel) * kernelBlockSize);

        stage.resampler = std::make_unique<Resampler<Factor>>();
        stage.resampler->prepare (sampleRate, channels, maxBlockSize);
        return;
    }

    const auto kernelBlockSize = (maxBlockSize + Factor - 1) / Factor;

    inputData.assign (static_cast<size_t> (channels * kernelBlockSize), 0.0f);
    outputData.assign (static_cast<size_t> (channels * kernelBlockSize), 0.0f);

    for (int channel = 0; channel < numInputs; ++channel)
        inputPointers[static_cast<size_t> (channel)] = inputData.data() + static_cast<size_t> (channel) * static_cast<size_t> (kernelBlockSize);

    for (int channel = 0; channel < numOutputs; ++channel)
        outputPointers[static_cast<size_t> (channel)] = outputData.data() + static_cast<size_t> (channel) * static_cast<size_t> (kernelBlockSize);

    pendingInputs.assign (static_cast<size_t> (numInputs * (Factor - 1)), 0.0f);
    pendingOutputs.assign (static_cast<size_t> (numOutputs * (Factor - 1)), 0.0f);
    numPendingInputs = 0;
    numPendingOutputs = Factor - 1;

    stage.resampler = std::make_unique<Resampler<Factor>>();
    stage.resampler->prepare (sampleRate / Factor, channels, kernelBlockSize);

    stage.interpolator = std::make_unique<Resampler<Factor>>();
    stage.interpolator->prepare (sampleRate / Factor, channels, kernelBlockSize);
}

void YdspRateConverter::reset() noexcept
{
    withStage ([] (auto& stage)
    {
        if (stage.resampler != nullptr)
            stage.resampler->reset();

        if (stage.interpolator != nullptr)
            stage.interpolator->reset();
    });

    if (isOversampling)
        return;

    std::fill (pendingInputs.begin(), pendingInputs.end(), 0.0f);
    std::fill (pendingOutputs.begin(), pendingOutputs.end(), 0.0f);
    numPendingInputs = 0;
    numPendingOutputs = factor - 1;
}

//==============================================================================

void YdspRateConverter::process (const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept
{
    withStage ([&] (auto& stage)
    {
        if (isOversampling)
            oversample (*stage.resampler, kernel, ctx, outputs, blockSize);
        else
            undersample (*stage.resampler, *stage.interpolator, kernel, ctx, outputs, blockSize);
    });
}

void YdspRateConverter::runKernel (const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* inputs, void* const* outputs, int numSamples, float sampleRate) noexcept
{
    const auto savedInputs = ctx.inputs;
    const auto savedOutputs = ctx.outputs;
    const auto savedNumSamples = ctx.numSamples;
    const auto savedSampleRate = ctx.sampleRate;

    ctx.inputs = inputs;
    ctx.outputs = outputs;
    ctx.numSamples = numSamples;
    const ScopedValueSetter stride (ctx.transport.sampleStride, static_cast<double> (savedSampleRate) / sampleRate);
    ctx.sampleRate = sampleRate;

    kernel (&ctx);

    ctx.inputs = savedInputs;
    ctx.outputs = savedOutputs;
    ctx.numSamples = savedNumSamples;
    ctx.sampleRate = savedSampleRate;
}

template <int Factor>
void YdspRateConverter::oversample (Resampler<Factor>& oversampler, const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept
{
    const auto kernelBlockSize = blockSize * Factor;

    if (numInputs > 0)
    {
        oversampler.upsample (reinterpret_cast<const float* const*> (ctx.inputs), numInputs, blockSize);

        for (int channel = 0; channel < numInputs; ++channel)
        {
            const auto* source = oversampler.getOversampledChannelData (channel);
            auto* destination = inputData.data() + static_cast<size_t> (channel) * static_cast<size_t> (kernelBlockSize);
            std::copy (source, source + kernelBlockSize, destination);
            inputPointers[static_cast<size_t> (channel)] = destination;
        }
    }
    else
    {
        oversampler.upsample (silentInputPointers.data(), numOutputs, blockSize);
    }

    for (int channel = 0; channel < numOutputs; ++channel)
        outputPointers[static_cast<size_t> (channel)] = oversampler.getOversampledChannelData (channel);

    runKernel (kernel,
               ctx,
               reinterpret_cast<void* const*> (inputPointers.data()),
               reinterpret_cast<void* const*> (outputPointers.data()),
               kernelBlockSize,
               ctx.sampleRate * static_cast<float> (Factor));

    oversampler.downsample (reinterpret_cast<float* const*> (outputs), numOutputs, blockSize);
}

template <int Factor>
void YdspRateConverter::undersample (Resampler<Factor>& decimator, Resampler<Factor>& interpolator, const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept
{
    constexpr int carry = Factor - 1;

    const auto available = numPendingInputs + blockSize;
    const auto kernelBlockSize = available / Factor;
    const auto consumed = kernelBlockSize * Factor;

    for (int channel = 0; channel < numInputs; ++channel)
    {
        auto* highRate = decimator.getOversampledChannelData (channel);
        const auto* source = static_cast<const float*> (ctx.inputs[channel]);
        auto* pending = pendingInputs.data() + static_cast<size_t> (channel) * static_cast<size_t> (carry);

        for (int i = 0; i < numPendingInputs; ++i)
            highRate[i] = pending[i];

        for (int i = numPendingInputs; i < consumed; ++i)
            highRate[i] = source[i - numPendingInputs];

        for (int i = consumed; i < available; ++i)
            pending[i - consumed] = source[i - numPendingInputs];
    }

    if (kernelBlockSize > 0)
    {
        // A kernel without inputs has nothing to decimate: it just runs at the lower rate
        if (numInputs > 0)
            decimator.downsample (inputPointers.data(), numInputs, kernelBlockSize);

        const ScopedValueSetter carryOffset (ctx.transport.sampleOffset, ctx.transport.sampleOffset - numPendingInputs);
        runKernel (kernel,
                   ctx,
                   reinterpret_cast<void* const*> (inputPointers.data()),
                   reinterpret_cast<void* const*> (outputPointers.data()),
                   kernelBlockSize,
                   ctx.sampleRate / static_cast<float> (Factor));

        interpolator.upsample (const_cast<const float* const*> (outputPointers.data()), numOutputs, kernelBlockSize);
    }

    for (int channel = 0; channel < numOutputs; ++channel)
    {
        auto* destination = static_cast<float*> (outputs[channel]);
        auto* pending = pendingOutputs.data() + static_cast<size_t> (channel) * static_cast<size_t> (carry);
        const auto* fresh = kernelBlockSize > 0 ? interpolator.getOversampledChannelData (channel) : nullptr;

        const auto fromPending = std::min (numPendingOutputs, blockSize);

        for (int i = 0; i < fromPending; ++i)
            destination[i] = pending[i];

        for (int i = fromPending; i < blockSize; ++i)
            destination[i] = fresh[i - fromPending];

        int kept = 0;

        for (int i = fromPending; i < numPendingOutputs; ++i)
            pending[kept++] = pending[i];

        for (int i = blockSize - fromPending; i < consumed; ++i)
            pending[kept++] = fresh[i];

        jassert (kept <= carry);
    }

    numPendingOutputs += consumed - blockSize;
    numPendingInputs = available - consumed;

    jassert (numPendingInputs >= 0 && numPendingInputs <= carry);
    jassert (numPendingOutputs >= 0 && numPendingOutputs <= carry);
    jassert (numPendingInputs + numPendingOutputs == carry);
}

} // namespace detail

} // namespace yup
