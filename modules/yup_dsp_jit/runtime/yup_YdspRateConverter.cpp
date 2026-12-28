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

bool YdspRateConverter::canConvert (int multiplier, int divider) noexcept
{
    const auto factor = multiplier > 1 ? multiplier : divider;

    return (factor == 2 || factor == 4 || factor == 8)
        && (multiplier == 1 || divider == 1);
}

YdspRateConverter::YdspRateConverter (int multiplier, int divider, int numInputsToUse, int numOutputsToUse, bool kernelOverwritesOutputs) noexcept
    : factor (multiplier > 1 ? multiplier : divider)
    , isOversampling (multiplier > 1)
    , overwritesOutputs (kernelOverwritesOutputs)
    , numInputs (numInputsToUse)
    , numOutputs (numOutputsToUse)
{
    jassert (canConvert (multiplier, divider));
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

        inputData.assign (static_cast<size_t> (numInputs) * kernelBlockSize, 0.0f);

        if (channels > 0)
        {
            stage.resampler = std::make_unique<Resampler<Factor>>();
            stage.resampler->prepare (sampleRate, channels, maxBlockSize);
        }
        return;
    }

    const auto kernelBlockSize = (maxBlockSize + Factor - 1) / Factor;

    inputData.assign (static_cast<size_t> (numInputs * kernelBlockSize), 0.0f);
    outputData.assign (static_cast<size_t> (numOutputs * kernelBlockSize), 0.0f);

    for (int channel = 0; channel < numInputs; ++channel)
        inputPointers[static_cast<size_t> (channel)] = inputData.data() + static_cast<size_t> (channel) * static_cast<size_t> (kernelBlockSize);

    for (int channel = 0; channel < numOutputs; ++channel)
        outputPointers[static_cast<size_t> (channel)] = outputData.data() + static_cast<size_t> (channel) * static_cast<size_t> (kernelBlockSize);

    pendingInputs.assign (static_cast<size_t> (numInputs * (Factor - 1)), 0.0f);
    pendingOutputs.assign (static_cast<size_t> (numOutputs * (Factor - 1)), 0.0f);
    numPendingInputs = 0;
    numPendingOutputs = Factor - 1;

    if (numInputs > 0)
    {
        stage.resampler = std::make_unique<Resampler<Factor>>();
        stage.resampler->prepare (sampleRate / Factor, numInputs, kernelBlockSize);
    }

    if (numOutputs > 0)
    {
        stage.interpolator = std::make_unique<Resampler<Factor>>();
        stage.interpolator->prepare (sampleRate / Factor, numOutputs, kernelBlockSize);
    }
}

void YdspRateConverter::reset() noexcept
{
    clearHistory();
    numPendingInputs = 0;
    numPendingOutputs = isOversampling ? 0 : factor - 1;
}

void YdspRateConverter::clearHistory() noexcept
{
    withStage ([] (auto& stage)
    {
        if (stage.resampler != nullptr)
            stage.resampler->reset();

        if (stage.interpolator != nullptr)
            stage.interpolator->reset();
    });

    std::fill (pendingInputs.begin(), pendingInputs.end(), 0.0f);
    std::fill (pendingOutputs.begin(), pendingOutputs.end(), 0.0f);
}

//==============================================================================

void YdspRateConverter::process (const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept
{
    withStage ([&] (auto& stage)
    {
        if (isOversampling)
            oversample (stage, kernel, ctx, outputs, blockSize);
        else
            undersample (stage, kernel, ctx, outputs, blockSize);
    });
}

void YdspRateConverter::runKernel (const YdspCompiledKernel& kernel, YdspKernelContext& ctx, int numSamples) noexcept
{
    // Partial writes and output reads must not expose a prior block or the upsampled input.
    if (! overwritesOutputs)
        for (auto* output : outputPointers)
            std::fill_n (output, numSamples, 0.0f);

    const ScopedValueSetter inputs (ctx.inputs, reinterpret_cast<void* const*> (inputPointers.data()));
    const ScopedValueSetter outputs (ctx.outputs, reinterpret_cast<void* const*> (outputPointers.data()));
    const ScopedValueSetter size (ctx.numSamples, numSamples);
    const auto scale = static_cast<float> (factor);
    const ScopedValueSetter rate (ctx.sampleRate, isOversampling ? ctx.sampleRate * scale : ctx.sampleRate / scale);
    const ScopedValueSetter stride (ctx.transport.sampleStride, isOversampling ? 1.0 / factor : factor);

    // A low-rate tick belongs to the host frame completing its group, even across splits.
    const ScopedValueSetter offset (ctx.transport.sampleOffset, ctx.transport.sampleOffset + numPendingOutputs);
    auto* queue = static_cast<YdspOutputEventQueue*> (ctx.outputEvents);
    const auto first = queue != nullptr ? queue->entries.size() : 0;

    kernel (&ctx);

    if (queue == nullptr)
        return;

    for (size_t i = first; i < queue->entries.size(); ++i)
    {
        auto& tick = queue->entries[i].sampleOffset;
        tick = isOversampling ? tick / factor : numPendingOutputs + tick * factor;
    }
}

template <int Factor>
void YdspRateConverter::oversample (Stage<Factor>& stage, const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept
{
    const auto kernelBlockSize = blockSize * Factor;

    if (numInputs > 0)
    {
        stage.resampler->upsample (reinterpret_cast<const float* const*> (ctx.inputs), numInputs, blockSize);

        for (int channel = 0; channel < numInputs; ++channel)
        {
            const auto* source = stage.resampler->getOversampledChannelData (channel);
            auto* destination = inputData.data() + static_cast<size_t> (channel) * static_cast<size_t> (kernelBlockSize);
            std::copy (source, source + kernelBlockSize, destination);
            inputPointers[static_cast<size_t> (channel)] = destination;
        }
    }

    if (numOutputs > 0 && numInputs != numOutputs)
        stage.resampler->beginGeneration (numOutputs, blockSize);

    for (int channel = 0; channel < numOutputs; ++channel)
        outputPointers[static_cast<size_t> (channel)] = stage.resampler->getOversampledChannelData (channel);

    runKernel (kernel, ctx, kernelBlockSize);

    if (numOutputs > 0)
        stage.resampler->downsample (reinterpret_cast<float* const*> (outputs), numOutputs, blockSize);
}

template <int Factor>
void YdspRateConverter::undersample (Stage<Factor>& stage, const YdspCompiledKernel& kernel, YdspKernelContext& ctx, void* const* outputs, int blockSize) noexcept
{
    constexpr int carry = Factor - 1;

    const auto available = numPendingInputs + blockSize;
    const auto kernelBlockSize = available / Factor;
    const auto consumed = kernelBlockSize * Factor;

    for (int channel = 0; channel < numInputs; ++channel)
    {
        auto* highRate = stage.resampler->getOversampledChannelData (channel);
        const auto* source = static_cast<const float*> (ctx.inputs[channel]);
        auto* pending = pendingInputs.data() + static_cast<size_t> (channel) * static_cast<size_t> (carry);

        for (int i = 0; i < numPendingInputs; ++i)
            highRate[i] = pending[i];

        for (int i = numPendingInputs; i < consumed; ++i)
            highRate[i] = source[i - numPendingInputs];

        for (int i = std::max (consumed, numPendingInputs); i < available; ++i)
            pending[i - consumed] = source[i - numPendingInputs];
    }

    if (kernelBlockSize > 0)
    {
        // A kernel without inputs has nothing to decimate: it just runs at the lower rate
        if (numInputs > 0)
            stage.resampler->downsample (inputPointers.data(), numInputs, kernelBlockSize);

        runKernel (kernel, ctx, kernelBlockSize);

        if (numOutputs > 0)
            stage.interpolator->upsample (const_cast<const float* const*> (outputPointers.data()), numOutputs, kernelBlockSize);
    }

    for (int channel = 0; channel < numOutputs; ++channel)
    {
        auto* destination = static_cast<float*> (outputs[channel]);
        auto* pending = pendingOutputs.data() + static_cast<size_t> (channel) * static_cast<size_t> (carry);
        const auto* fresh = kernelBlockSize > 0 ? stage.interpolator->getOversampledChannelData (channel) : nullptr;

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
