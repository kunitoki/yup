/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

namespace yup
{

AudioTransportSource::AudioTransportSource()
{
}

AudioTransportSource::~AudioTransportSource()
{
    setSource (nullptr);
    releaseMasterResources();
}

void AudioTransportSource::setSource (PositionableAudioSource* const newSource,
                                      int readAheadSize,
                                      TimeSliceThread* readAheadThread,
                                      double sourceSampleRateToCorrectFor,
                                      int maxNumChannels)
{
    if (newSource != nullptr && readAheadSize > 0 && readAheadThread == nullptr)
    {
        jassertfalse;
        return;
    }

    if (source == newSource)
    {
        if (source == nullptr)
            return;

        setSource (nullptr, 0, nullptr); // deselect and reselect to avoid releasing resources wrongly
    }

    ResamplingAudioSource* newResamplerSource = nullptr;
    BufferingAudioSource* newBufferingSource = nullptr;
    PositionableAudioSource* newPositionableSource = nullptr;
    AudioSource* newMasterSource = nullptr;

    std::unique_ptr<ResamplingAudioSource> oldResamplerSource (resamplerSource);
    std::unique_ptr<BufferingAudioSource> oldBufferingSource (bufferingSource);
    AudioSource* oldMasterSource = masterSource;

    if (newSource != nullptr)
    {
        newPositionableSource = newSource;

        if (readAheadSize > 0)
        {
            newPositionableSource = newBufferingSource = new BufferingAudioSource (newPositionableSource, *readAheadThread, false, readAheadSize, maxNumChannels);
        }

        newPositionableSource->setNextReadPosition (0);

        if (sourceSampleRateToCorrectFor > 0)
            newMasterSource = newResamplerSource = new ResamplingAudioSource (newPositionableSource, false, maxNumChannels);
        else
            newMasterSource = newPositionableSource;

        if (isPrepared)
        {
            if (newResamplerSource != nullptr && sourceSampleRateToCorrectFor > 0 && sampleRate > 0)
                newResamplerSource->setResamplingRatio (sourceSampleRateToCorrectFor / sampleRate);

            newMasterSource->prepareToPlay (blockSize, sampleRate);
        }
    }

    {
        const AudioLockType::ScopedLockType sl (callbackLock);

        source = newSource;
        resamplerSource = newResamplerSource;
        bufferingSource = newBufferingSource;
        masterSource = newMasterSource;
        positionableSource = newPositionableSource;
        readAheadBufferSize = readAheadSize;
        sourceSampleRate = sourceSampleRateToCorrectFor;
        renderedFrames = 0;
        playing = false;
        stopped = true;
    }

    if (oldMasterSource != nullptr)
        oldMasterSource->releaseResources();
}

void AudioTransportSource::start()
{
    {
        const AudioLockType::ScopedLockType sl (callbackLock);
        if (playing || masterSource == nullptr)
            return;

        playing = true;
        stopped = false;
    }

    sendChangeMessage();
}

void AudioTransportSource::stop()
{
    if (playing)
    {
        playing = false;

        int n = 500;
        while (--n >= 0 && ! stopped)
            Thread::sleep (2);

        sendChangeMessage();
    }
}

void AudioTransportSource::setPosition (double newPosition)
{
    const AudioLockType::ScopedLockType sl (callbackLock);
    const auto frames = newPosition * sampleRate;
    if (frames >= 0 && frames < (double) std::numeric_limits<int64>::max())
        setNextReadPosition ((int64) frames);
    else
        setNextReadPosition (frames > 0 ? getTotalLength() : 0);
}

double AudioTransportSource::getCurrentPosition() const
{
    const AudioLockType::ScopedLockType sl (callbackLock);
    if (sampleRate > 0.0)
        return (double) getNextReadPosition() / sampleRate;

    return 0.0;
}

double AudioTransportSource::getLengthInSeconds() const
{
    const AudioLockType::ScopedLockType sl (callbackLock);
    if (sampleRate > 0.0)
        return (double) getTotalLength() / sampleRate;

    return 0.0;
}

bool AudioTransportSource::hasStreamFinished() const noexcept
{
    const AudioLockType::ScopedLockType sl (callbackLock);
    if (positionableSource == nullptr)
        return true;

    if (positionableSource->isLooping())
        return false;

    return resamplerSource != nullptr ? renderedFrames >= resampledLength()
                                      : positionableSource->getNextReadPosition() >= positionableSource->getTotalLength();
}

double AudioTransportSource::resampledLength() const
{
    return (double) positionableSource->getTotalLength() * sampleRate / sourceSampleRate;
}

void AudioTransportSource::setNextReadPosition (int64 newPosition)
{
    const AudioLockType::ScopedLockType sl (callbackLock);
    if (positionableSource != nullptr)
    {
        newPosition = jmax<int64> (0, newPosition);
        if (resamplerSource != nullptr && sampleRate > 0)
        {
            const auto length = resampledLength();
            renderedFrames = length > 0 && positionableSource->isLooping()
                               ? std::fmod ((double) newPosition, length)
                               : jmin ((double) newPosition, length);
            newPosition = renderedFrames >= length ? positionableSource->getTotalLength()
                                                   : (int64) (renderedFrames * sourceSampleRate / sampleRate);
            renderedFrames = (double) newPosition * sampleRate / sourceSampleRate;
        }

        positionableSource->setNextReadPosition (newPosition);

        if (resamplerSource != nullptr)
            resamplerSource->flushBuffers();
    }
}

int64 AudioTransportSource::getNextReadPosition() const
{
    const AudioLockType::ScopedLockType sl (callbackLock);

    if (positionableSource != nullptr)
    {
        return resamplerSource != nullptr ? (int64) std::ceil (renderedFrames)
                                          : positionableSource->getNextReadPosition();
    }

    return 0;
}

int64 AudioTransportSource::getTotalLength() const
{
    const AudioLockType::ScopedLockType sl (callbackLock);

    if (positionableSource != nullptr)
    {
        return resamplerSource != nullptr ? (int64) std::ceil (resampledLength())
                                          : positionableSource->getTotalLength();
    }

    return 0;
}

bool AudioTransportSource::isLooping() const
{
    const AudioLockType::ScopedLockType sl (callbackLock);
    return positionableSource != nullptr && positionableSource->isLooping();
}

void AudioTransportSource::setGain (const float newGain) noexcept
{
    gain = newGain;
}

void AudioTransportSource::prepareToPlay (int samplesPerBlockExpected, double newSampleRate)
{
    if (! yup_isfinite (newSampleRate) || newSampleRate <= 0)
    {
        jassertfalse;
        return;
    }

    const AudioLockType::ScopedLockType sl (callbackLock);

    const auto inputPosition = resamplerSource != nullptr && sampleRate > 0
                                 ? (int64) (renderedFrames * sourceSampleRate / sampleRate)
                                 : 0;
    sampleRate = newSampleRate;
    blockSize = samplesPerBlockExpected;

    if (resamplerSource != nullptr)
        resamplerSource->setResamplingRatio (sourceSampleRate / sampleRate);

    if (masterSource != nullptr)
        masterSource->prepareToPlay (samplesPerBlockExpected, sampleRate);

    if (resamplerSource != nullptr)
    {
        positionableSource->setNextReadPosition (inputPosition);
        renderedFrames = (double) inputPosition * sampleRate / sourceSampleRate;
    }

    isPrepared = true;
}

void AudioTransportSource::releaseMasterResources()
{
    const AudioLockType::ScopedLockType sl (callbackLock);

    if (masterSource != nullptr)
        masterSource->releaseResources();

    isPrepared = false;
}

void AudioTransportSource::releaseResources()
{
    releaseMasterResources();
}

void AudioTransportSource::getNextAudioBlock (const AudioSourceChannelInfo& info)
{
    if (info.numSamples <= 0)
        return;

    const AudioLockType::ScopedLockType sl (callbackLock);
    const auto blockGain = gain.load();

    if (masterSource != nullptr && ! stopped)
    {
        masterSource->getNextAudioBlock (info);

        // The resampler's input cursor includes lookahead, even at unity rate.
        if (resamplerSource != nullptr)
        {
            const auto length = resampledLength();
            renderedFrames += info.numSamples;
            if (renderedFrames >= length)
                renderedFrames = length > 0 && positionableSource->isLooping() ? std::fmod (renderedFrames, length) : length;
        }

        if (! playing)
        {
            // just stopped playing, so fade out the last block..
            for (int i = info.buffer->getNumChannels(); --i >= 0;)
                info.buffer->applyGainRamp (i, info.startSample, jmin (256, info.numSamples), 1.0f, 0.0f);

            if (info.numSamples > 256)
                info.buffer->clear (info.startSample + 256, info.numSamples - 256);
        }

        if (hasStreamFinished())
        {
            playing = false;
            sendChangeMessage();
        }

        stopped = ! playing;

        for (int i = info.buffer->getNumChannels(); --i >= 0;)
            info.buffer->applyGainRamp (i, info.startSample, info.numSamples, lastGain, blockGain);
    }
    else
    {
        info.clearActiveBufferRegion();
        stopped = true;
    }

    lastGain = blockGain;
}

} // namespace yup
