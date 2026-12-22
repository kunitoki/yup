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
SpectralBridge::SpectralBridge (StringRef name, AudioBusLayout busLayout)
    : AudioProcessor (name, std::move (busLayout))
{
    setLatencySamples (fftSize);
}

SpectralBridge::~SpectralBridge() = default;

//==============================================================================
void SpectralBridge::setSpectralProcessor (std::shared_ptr<SpectralProcessor> processor)
{
    if (processor == spectralProcessor)
        return;

    const ScopedProcessSuspension suspension (*this, isPrepared());
    const auto offset = spectralProcessor != nullptr ? spectralParameterOffset : static_cast<int> (getParameters().size());
    const auto replacements = processor != nullptr ? processor->getParameters() : Span<const AudioParameter::Ptr>();
    if (! replaceParameters (offset, static_cast<int> (pendingSpectralValues.size()), replacements))
    {
        jassertfalse;
        return;
    }

    if (isPrepared() && spectralProcessor != nullptr)
        spectralProcessor->releaseResources();

    spectralProcessor = std::move (processor);
    spectralParameterOffset = offset;
    pendingSpectralValues.assign (replacements.size(), std::nullopt);
    hasPendingSpectralValues = false;

    spectralParams.clear();
    spectralParams.reserve (static_cast<int> (replacements.size()));

    if (isPrepared())
    {
        resetStream();
        prepareSpectralProcessor();
    }
}

std::shared_ptr<SpectralProcessor> SpectralBridge::getSpectralProcessor() const noexcept
{
    return spectralProcessor;
}

//==============================================================================
void SpectralBridge::setFFTSize (int newFFTSize)
{
    if (newFFTSize == fftSize || newFFTSize < 64 || newFFTSize > 65536
        || ! isPowerOfTwo (newFFTSize) || newFFTSize < overlapFactor)
        return;

    auto suspension = ScopedProcessSuspension (*this, false);
    if (isPrepared())
        suspension.setSuspended();

    fftSize = newFFTSize;
    hopSize = fftSize / overlapFactor;
    numBins = fftSize / 2 + 1;

    reconfigureIfPrepared();
    setLatencySamples (fftSize);
}

int SpectralBridge::getFFTSize() const noexcept
{
    return fftSize;
}

//==============================================================================
void SpectralBridge::setOverlapFactor (int newOverlapFactor)
{
    if (newOverlapFactor == overlapFactor || newOverlapFactor < 1 || newOverlapFactor > fftSize)
        return;

    auto suspension = ScopedProcessSuspension (*this, false);
    if (isPrepared())
        suspension.setSuspended();

    overlapFactor = newOverlapFactor;
    hopSize = fftSize / overlapFactor;

    reconfigureIfPrepared();
}

int SpectralBridge::getOverlapFactor() const noexcept
{
    return overlapFactor;
}

//==============================================================================
void SpectralBridge::setWindowType (WindowType type)
{
    if (windowType == type)
        return;

    auto suspension = ScopedProcessSuspension (*this, false);
    if (isPrepared())
        suspension.setSuspended();

    windowType = type;
    reconfigureIfPrepared();
}

WindowType SpectralBridge::getWindowType() const noexcept
{
    return windowType;
}

//==============================================================================
void SpectralBridge::setWindowParameter (float parameter)
{
    if (windowParameter == parameter)
        return;

    auto suspension = ScopedProcessSuspension (*this, false);
    if (isPrepared())
        suspension.setSuspended();

    windowParameter = parameter;
    reconfigureIfPrepared();
}

float SpectralBridge::getWindowParameter() const noexcept
{
    return windowParameter.value_or (WindowFunctions<float>::getDefaultParameter (windowType));
}

//==============================================================================
void SpectralBridge::prepareToPlay (const AudioSpec& spec)
{
    const float rate = jmax (1.0f, spec.sampleRate);
    const int blockSize = jmax (1, spec.maxBlockSize);

    AudioProcessorBase::setPlaybackConfiguration (rate, blockSize);

    allocateResources();
    setLatencySamples (fftSize);
    prepareSpectralProcessor();
}

void SpectralBridge::prepareSpectralProcessor()
{
    if (spectralProcessor != nullptr)
    {
        spectralProcessor->AudioProcessorBase::setPlaybackConfiguration (getSampleRate(), getSamplesPerBlock());
        const auto spectralSpec = SpectralSpec (getSampleRate(), getSamplesPerBlock(), static_cast<int> (channelState.size()), fftSize);
        spectralProcessor->prepareToPlay (spectralSpec);
    }
}

void SpectralBridge::releaseResources()
{
    for (auto& ch : channelState)
        ch = {};

    window = {};
    colaCompensation = {};
    spectralBuffer = {};

    if (spectralProcessor != nullptr)
        spectralProcessor->releaseResources();
}

//==============================================================================
void SpectralBridge::flush()
{
    resetStream();

    if (spectralProcessor != nullptr)
        spectralProcessor->flush();
}

void SpectralBridge::resetStream()
{
    std::fill (pendingSpectralValues.begin(), pendingSpectralValues.end(), std::nullopt);
    hasPendingSpectralValues = false;

    for (auto& ch : channelState)
    {
        std::fill (ch.inputRing.begin(), ch.inputRing.end(), 0.0f);
        std::fill (ch.outputRing.begin(), ch.outputRing.end(), 0.0f);
        std::fill (ch.workBuf.begin(), ch.workBuf.end(), 0.0f);

        ch.samplesWritten = 0;
        // Start with the earliest hop-aligned frame containing sample zero.
        ch.nextFrameStart = -((static_cast<int64> (fftSize) - 1) / hopSize) * hopSize;
    }
}

//==============================================================================
void SpectralBridge::processBlock (AudioProcessContext<float>& context)
{
    auto& audioBuffer = context.audio;
    const int numSamples = audioBuffer.getNumSamples();
    if (numSamples <= 0)
        return;

    const ScopedTryLock lock (getProcessLock());
    if (! lock.isLocked() || isSuspended() || ! isPrepared())
    {
        context.audio.clear();
        return;
    }

    jassert (numSamples <= getSamplesPerBlock());
    if (numSamples > getSamplesPerBlock())
    {
        context.audio.clear();
        return;
    }

    const int numChannels = jmin (audioBuffer.getNumChannels(), static_cast<int> (channelState.size()));

    const int64 blockStart = channelState[0].samplesWritten;
    const int64 blockEnd = blockStart + static_cast<int64> (numSamples);

    for (size_t ch = 0; ch < channelState.size(); ++ch)
    {
        auto& st = channelState[ch];

        const int inputRingSize = static_cast<int> (st.inputRing.size());
        const auto* readPtr = ch < static_cast<size_t> (numChannels)
                                ? audioBuffer.getReadPointer (static_cast<int> (ch))
                                : nullptr;

        for (int s = 0; s < numSamples; ++s)
        {
            const float sample = readPtr != nullptr ? readPtr[s] : 0.0f;
            st.inputRing[wrapIndex (blockStart + static_cast<int64> (s), inputRingSize)] = sample;
        }

        st.samplesWritten = blockEnd;
    }

    processAvailableFrames (context);

    for (size_t ch = 0; ch < channelState.size(); ++ch)
    {
        auto& st = channelState[ch];
        auto* writePtr = ch < static_cast<size_t> (numChannels) ? audioBuffer.getWritePointer (static_cast<int> (ch)) : nullptr;

        const int outputRingSize = static_cast<int> (st.outputRing.size());

        for (int s = 0; s < numSamples; ++s)
        {
            const int64 outputPosition = blockStart + static_cast<int64> (s);
            const size_t outputIndex = wrapIndex (outputPosition, outputRingSize);

            if (writePtr != nullptr)
                writePtr[s] = st.outputRing[outputIndex];
            st.outputRing[outputIndex] = 0.0f;
        }
    }
}

//==============================================================================
bool SpectralBridge::hasEditor() const { return false; }

int SpectralBridge::getCurrentPreset() const noexcept { return 0; }

void SpectralBridge::setCurrentPreset (int) noexcept {}

int SpectralBridge::getNumPresets() const { return 0; }

String SpectralBridge::getPresetName (int) const { return {}; }

void SpectralBridge::setPresetName (int, StringRef) {}

bool SpectralBridge::supportsDataTreeState() const noexcept { return true; }

Result SpectralBridge::loadStateFromDataTree (const DataTree& state)
{
    if (state.getType() != Identifier ("SpectralBridgeState"))
        return Result::fail ("State is not a SpectralBridge state");

    for (const auto& child : state)
    {
        if (auto parameter = getParameterByID (child.getProperty ("id").toString()))
            parameter->setValue (static_cast<float> (child.getProperty ("value", parameter->getValue())));
    }

    updateHostDisplay (ChangeDetails().withParameterValuesChanged (true));
    return Result::ok();
}

Result SpectralBridge::saveStateIntoDataTree (DataTree& state)
{
    state = DataTree ("SpectralBridgeState");
    auto transaction = state.beginTransaction();

    for (const auto& parameter : getParameters())
        transaction.addChild (DataTree ("Parameter", { { "id", parameter->getID() }, { "value", parameter->getValue() } }));

    return Result::ok();
}

//==============================================================================
void SpectralBridge::allocateResources()
{
    numBins = fftSize / 2 + 1;
    hopSize = fftSize / overlapFactor;

    const int inputRingSize = fftSize + getSamplesPerBlock() + hopSize;
    const int outputRingSize = fftSize * 2 + getSamplesPerBlock() * 2 + hopSize;

    fft.setSize (fftSize);
    fft.setScaling (FFTProcessor<float>::FFTScaling::asymmetric);

    buildWindows();

    const auto numChannels = static_cast<size_t> (jmax (getBusLayout().getNumAudioInputChannels(),
                                                        getBusLayout().getNumAudioOutputChannels(),
                                                        1));
    channelState.resize (numChannels);
    spectralBuffer.setSize (static_cast<int> (numChannels), numBins, false, false, false);

    for (auto& st : channelState)
    {
        st.inputRing.resize (static_cast<size_t> (inputRingSize));
        st.outputRing.resize (static_cast<size_t> (outputRingSize));
        st.workBuf.resize (static_cast<size_t> (fftSize * 2));
    }

    resetStream();
}

void SpectralBridge::buildWindows()
{
    window.resize (static_cast<size_t> (fftSize));
    colaCompensation.resize (static_cast<size_t> (fftSize));

    WindowFunctions<float>::generate (windowType, window, getWindowParameter());

    for (int phase = 0; phase < hopSize; ++phase)
    {
        float overlapSum = 0.0f;

        for (int overlapIndex = phase; overlapIndex < fftSize; overlapIndex += hopSize)
        {
            const float w = window[static_cast<size_t> (overlapIndex)];
            overlapSum += w * w;
        }

        for (int n = phase; n < fftSize; n += hopSize)
            colaCompensation[static_cast<size_t> (n)] = overlapSum > 0.0f ? window[static_cast<size_t> (n)] / overlapSum : 0.0f;
    }
}

bool SpectralBridge::isPrepared() const
{
    return ! channelState.empty() && ! channelState[0].inputRing.empty();
}

void SpectralBridge::reconfigureIfPrepared()
{
    if (! isPrepared())
        return;

    if (spectralProcessor != nullptr)
    {
        spectralProcessor->flush();
        spectralProcessor->releaseResources();
    }

    allocateResources();
    prepareSpectralProcessor();
}

void SpectralBridge::processAvailableFrames (AudioProcessContext<float>& context)
{
    ScopedNoDenormals noDenormals;

    const int numChannels = static_cast<int> (channelState.size());

    auto& st0 = channelState[0];
    const int64 blockStart = st0.samplesWritten - context.audio.getNumSamples();
    auto next = context.params.begin();
    const auto collectUntil = [&] (int64 end)
    {
        while (next != context.params.end() && next->sampleOffset < end - blockStart)
        {
            const auto& change = *next++;
            if (change.parameterIndex < spectralParameterOffset)
                continue;

            const auto index = static_cast<size_t> (change.parameterIndex - spectralParameterOffset);
            if (index < pendingSpectralValues.size())
            {
                pendingSpectralValues[index] = change;
                hasPendingSpectralValues = true;
            }
        }
    };

    while (st0.nextFrameStart + static_cast<int64> (fftSize) <= st0.samplesWritten)
    {
        const int64 frameStart = st0.nextFrameStart;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& st = channelState[static_cast<size_t> (ch)];
            const int inputRingSize = static_cast<int> (st.inputRing.size());

            for (int n = 0; n < fftSize; ++n)
            {
                const int64 inputPosition = frameStart + static_cast<int64> (n);
                const auto sample = inputPosition < 0 ? 0.0f : st.inputRing[wrapIndex (inputPosition, inputRingSize)];
                st.workBuf[static_cast<size_t> (n)] = sample * window[static_cast<size_t> (n)];
            }

            fft.performRealFFTForward (st.workBuf.data(), st.workBuf.data());

            const int numBinsFloats = numBins * 2;
            auto* specPtr = spectralBuffer.getWritePointer (ch);

            std::memcpy (specPtr, st.workBuf.data(), numBinsFloats * sizeof (float));
        }

        if (spectralProcessor != nullptr)
        {
            collectUntil (frameStart + fftSize);
            fillSpectralParameterChanges();

            SpectralProcessContext<float> spectralCtx { spectralBuffer, spectralParams };
            spectralProcessor->processBlock (spectralCtx);
        }

        spectralParams.clear();

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& st = channelState[static_cast<size_t> (ch)];
            const int outputRingSize = static_cast<int> (st.outputRing.size());

            const int numBinsFloats = numBins * 2;
            const auto* specPtr = spectralBuffer.getReadPointer (ch);

            std::memcpy (st.workBuf.data(), specPtr, numBinsFloats * sizeof (float));
            std::memset (st.workBuf.data() + numBinsFloats, 0, (fftSize * 2 - numBinsFloats) * sizeof (float));

            fft.performRealFFTInverse (st.workBuf.data(), st.workBuf.data());

            const int64 outputStart = frameStart + static_cast<int64> (fftSize);

            const int firstSample = frameStart < 0 ? static_cast<int> (-frameStart) : 0;
            for (int n = firstSample; n < fftSize; ++n)
            {
                const int64 outputPosition = outputStart + static_cast<int64> (n);
                st.outputRing[wrapIndex (outputPosition, outputRingSize)] += st.workBuf[static_cast<size_t> (n)] * colaCompensation[static_cast<size_t> (n)];
            }
        }

        const int64 nextFrameStart = frameStart + static_cast<int64> (hopSize);
        for (auto& st : channelState)
            st.nextFrameStart = nextFrameStart;
    }

    collectUntil (st0.samplesWritten);
}

void SpectralBridge::fillSpectralParameterChanges() noexcept
{
    spectralParams.clear();

    if (! hasPendingSpectralValues)
        return;

    for (size_t index = 0; index < pendingSpectralValues.size(); ++index)
    {
        auto& value = pendingSpectralValues[index];
        if (! value)
            continue;

        spectralParams.addChange (static_cast<int> (index), value->normalizedValue, 0, value->isModulation);
        value.reset();
    }

    hasPendingSpectralValues = false;
}

} // namespace yup
