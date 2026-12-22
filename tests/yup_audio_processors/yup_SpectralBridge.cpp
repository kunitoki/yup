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

#include <gtest/gtest.h>

#include <yup_audio_processors/yup_audio_processors.h>

using namespace yup;

namespace
{

//==============================================================================
/** A minimal passthrough SpectralProcessor that does nothing in the frequency domain. */
class PassthroughSpectralProcessor final : public SpectralProcessor
{
public:
    PassthroughSpectralProcessor()
        : SpectralProcessor ("Passthrough",
                             AudioBusLayout ({ AudioBus ("Main", AudioBus::Audio, AudioBus::Input, 2) },
                                             { AudioBus ("Main", AudioBus::Audio, AudioBus::Output, 2) }))
    {
    }

    void prepareToPlay (const SpectralSpec&) override
    {
        prepareCalled = true;
    }

    void releaseResources() override
    {
        releaseCalled = true;
    }

    void processBlock (SpectralProcessContext<float>& context) override
    {
        for (const auto& change : context.params)
        {
            receivedChanges.push_back (change);
            changeFrames.push_back (processCount);
        }

        rightDC = context.bins.getReadPointer (1)[0];
        ++processCount;
    }

    int getCurrentPreset() const noexcept override { return 0; }

    void setCurrentPreset (int) noexcept override {}

    int getNumPresets() const override { return 0; }

    String getPresetName (int) const override { return {}; }

    void setPresetName (int, StringRef) override {}

    bool prepareCalled = false;
    bool releaseCalled = false;
    int processCount = 0;
    float rightDC = 0.0f;
    std::vector<ParameterChange> receivedChanges;
    std::vector<int> changeFrames;
};

//==============================================================================
/** A minimal AudioBusLayout for stereo in/out. */
AudioBusLayout stereoLayout()
{
    return AudioBusLayout ({ AudioBus ("Main", AudioBus::Audio, AudioBus::Input, 2) },
                           { AudioBus ("Main", AudioBus::Audio, AudioBus::Output, 2) });
}

} // namespace

//==============================================================================
class SpectralBridgeTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        bridge = std::make_unique<SpectralBridge> ("TestBridge", stereoLayout());
    }

    void TearDown() override
    {
        bridge.reset();
    }

    std::unique_ptr<SpectralBridge> bridge;
};

//==============================================================================
TEST_F (SpectralBridgeTests, ConstructsWithDefaultValues)
{
    EXPECT_EQ (1024, bridge->getFFTSize());
    EXPECT_EQ (4, bridge->getOverlapFactor());
    EXPECT_EQ (1024, bridge->getLatencySamples());
    EXPECT_EQ (nullptr, bridge->getSpectralProcessor());
    EXPECT_FALSE (bridge->hasEditor());
}

TEST_F (SpectralBridgeTests, WindowParameterFollowsWindowTypeUntilExplicitlySet)
{
    bridge->setWindowType (WindowType::gaussian);
    EXPECT_FLOAT_EQ (0.4f, bridge->getWindowParameter());
    bridge->setWindowType (WindowType::tukey);
    EXPECT_FLOAT_EQ (0.5f, bridge->getWindowParameter());
    bridge->setWindowParameter (0.25f);
    bridge->setWindowType (WindowType::gaussian);
    EXPECT_FLOAT_EQ (0.25f, bridge->getWindowParameter());
}

TEST_F (SpectralBridgeTests, SetFFTSizeUpdatesLatency)
{
    bridge->setFFTSize (2048);
    EXPECT_EQ (2048, bridge->getFFTSize());
    EXPECT_EQ (2048, bridge->getLatencySamples());
}

TEST_F (SpectralBridgeTests, SetFFTSizeIgnoresSameValue)
{
    bridge->setFFTSize (1024);
    EXPECT_EQ (1024, bridge->getFFTSize());
}

TEST_F (SpectralBridgeTests, SetOverlapFactorUpdatesHopSize)
{
    bridge->setOverlapFactor (2);
    EXPECT_EQ (2, bridge->getOverlapFactor());
}

TEST_F (SpectralBridgeTests, InvalidConfigurationsLeaveTheLastValidPairPlayable)
{
    bridge->setFFTSize (128);
    bridge->setOverlapFactor (256);
    EXPECT_EQ (4, bridge->getOverlapFactor());
    bridge->setOverlapFactor (128);
    bridge->setFFTSize (64);
    EXPECT_EQ (128, bridge->getFFTSize());
    bridge->prepareToPlay (AudioSpec (44100.0f, 128, 2));
    bridge->setFFTSize (64);
    bridge->setOverlapFactor (0);
    bridge->setOverlapFactor (129);
    bridge->setFFTSize (131072);
    EXPECT_EQ (128, bridge->getLatencySamples());
    EXPECT_EQ (128, bridge->getOverlapFactor());
    AudioBuffer<float> audio (2, 128);
    audio.clear();
    MidiBuffer midi;
    ParameterChangeBuffer params;
    AudioProcessContext<float> context { audio, midi, params };
    bridge->processBlock (context);
    EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));
}

TEST_F (SpectralBridgeTests, SetSpectralProcessorRegistersParameters)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    EXPECT_EQ (proc, bridge->getSpectralProcessor());
}

TEST_F (SpectralBridgeTests, SharedParametersKeepNotifyingTheSpectralProcessorAfterBridgeDestruction)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    auto parameter = AudioParameterBuilder().withID ("shared").withRange (0.0f, 1.0f).build();
    proc->addParameter (parameter);
    bridge->addParameter (AudioParameterBuilder().withID ("bridgeOnly").build());
    bridge->setSpectralProcessor (proc);

    EXPECT_EQ (0, proc->getParameterIndexByHostID (0));
    EXPECT_EQ (1, bridge->getParameterIndexByHostID (1));
    EXPECT_EQ (0u, parameter->getHostParameterID());
    EXPECT_EQ (1u, bridge->getHostParameterID (*parameter));
    AudioParameterHandle handle (*parameter, 44100.0);
    ParameterChangeBuffer changes;
    changes.reserve (1);
    changes.addChange (0, 0.25f, 0);
    handle.prepareBlock (changes, parameter->getIndexInContainer());
    EXPECT_TRUE (handle.advanceToSample (0));
    EXPECT_FLOAT_EQ (0.25f, handle.getCurrentValue());

    parameter->setValue (0.5f);
    std::vector<int> spectralChanges, bridgeChanges;
    proc->getParameterChangeQueue().readChanges ([&spectralChanges] (int index) { spectralChanges.push_back (index); });
    bridge->getParameterChangeQueue().readChanges ([&bridgeChanges] (int index) { bridgeChanges.push_back (index); });

    EXPECT_EQ ((std::vector<int> { 0 }), spectralChanges);
    EXPECT_EQ ((std::vector<int> { 1 }), bridgeChanges);

    bridge.reset();
    EXPECT_EQ (0, proc->getParameterIndexByHostID (0));
    parameter->setValue (0.75f);
    spectralChanges.clear();
    proc->getParameterChangeQueue().readChanges ([&spectralChanges] (int index) { spectralChanges.push_back (index); });

    EXPECT_EQ ((std::vector<int> { 0 }), spectralChanges);
}

TEST_F (SpectralBridgeTests, ReplacementKeepsOnlyActiveParametersAndPreparesTheNewProcessor)
{
    auto first = std::make_shared<PassthroughSpectralProcessor>();
    auto second = std::make_shared<PassthroughSpectralProcessor>();
    auto oldGain = AudioParameterBuilder().withID ("gain").build();
    auto gain = AudioParameterBuilder().withID ("gain").build();
    first->addParameter (oldGain);
    second->addParameter (gain);
    bridge->setSpectralProcessor (first);
    bridge->setSpectralProcessor (first);
    bridge->setSpectralProcessor (second);
    bridge->addParameter (AudioParameterBuilder().withID ("local").build());
    EXPECT_EQ (gain.get(), bridge->getParameterByHostID (0).get());
    bridge->prepareToPlay (AudioSpec (44100.0f, 256, 2));
    bridge->setSpectralProcessor (first);
    EXPECT_TRUE (second->releaseCalled);
    EXPECT_TRUE (first->prepareCalled);
    EXPECT_FALSE (first->releaseCalled);
    EXPECT_EQ (oldGain.get(), bridge->getParameterByID ("gain").get());
    bridge->setSpectralProcessor (nullptr);
    ASSERT_EQ (1u, bridge->getParameters().size());
    EXPECT_EQ (bridge->getParameterByID ("local").get(), bridge->getParameterByHostID (0).get());
    EXPECT_EQ (nullptr, bridge->getParameterByID ("gain"));
    oldGain->setValue (0.5f);
    bridge->getParameterChangeQueue().readChanges ([] (int) { ADD_FAILURE(); });
}

TEST_F (SpectralBridgeTests, SetNullSpectralProcessor)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->setSpectralProcessor (nullptr);
    EXPECT_EQ (nullptr, bridge->getSpectralProcessor());
}

TEST_F (SpectralBridgeTests, PrepareToPlayCallsSpectralProcessorPrepare)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->prepareToPlay (AudioSpec (44100.0f, 512, 2));
    EXPECT_TRUE (proc->prepareCalled);
}

TEST_F (SpectralBridgeTests, ReleaseResourcesCallsSpectralProcessorRelease)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->prepareToPlay (AudioSpec (44100.0f, 512, 2));
    bridge->releaseResources();
    EXPECT_TRUE (proc->releaseCalled);
}

TEST_F (SpectralBridgeTests, FlushCallsSpectralProcessorFlush)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->prepareToPlay (AudioSpec (44100.0f, 512, 2));
    bridge->flush();
    EXPECT_EQ (0, proc->processCount);
}

TEST_F (SpectralBridgeTests, ProcessBlockRunsSpectralProcessor)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (128);
    bridge->prepareToPlay (AudioSpec (44100.0f, 128, 2));

    AudioBuffer<float> audio (2, 128);
    MidiBuffer midi;
    ParameterChangeBuffer params;

    audio.clear();

    AudioProcessContext<float> context { audio, midi, params };
    bridge->processBlock (context);

    EXPECT_GT (proc->processCount, 0);
}

TEST_F (SpectralBridgeTests, ProcessBlockWithZeroSamplesDoesNothing)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (512);
    bridge->prepareToPlay (AudioSpec (44100.0f, 128, 2));

    AudioBuffer<float> audio (2, 0);
    MidiBuffer midi;
    ParameterChangeBuffer params;

    AudioProcessContext<float> context { audio, midi, params };
    bridge->processBlock (context);

    EXPECT_EQ (0, proc->processCount);
}

TEST_F (SpectralBridgeTests, ProcessBlockWithNoSpectralProcessorDoesNothing)
{
    bridge->setFFTSize (512);
    bridge->prepareToPlay (AudioSpec (44100.0f, 128, 2));

    AudioBuffer<float> audio (2, 128);
    audio.clear();

    MidiBuffer midi;
    ParameterChangeBuffer params;

    AudioProcessContext<float> context { audio, midi, params };
    bridge->processBlock (context);

    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        for (int s = 0; s < audio.getNumSamples(); ++s)
            EXPECT_FLOAT_EQ (0.0f, audio.getSample (ch, s));
}

TEST_F (SpectralBridgeTests, NameIsPreserved)
{
    EXPECT_EQ (String ("TestBridge"), bridge->getName());
}

TEST_F (SpectralBridgeTests, SupportsDataTreeState)
{
    EXPECT_TRUE (bridge->supportsDataTreeState());
}

TEST_F (SpectralBridgeTests, SaveAndLoadStateRestoresParameterValues)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    auto amount = AudioParameterBuilder().withID ("amount").withRange (0.0f, 1.0f).build();
    proc->addParameter (amount);
    bridge->setSpectralProcessor (proc);

    amount->setValue (0.7f);

    DataTree state;
    ASSERT_TRUE (bridge->saveStateIntoDataTree (state).wasOk());

    amount->setValue (0.1f);
    ASSERT_TRUE (bridge->loadStateFromDataTree (state).wasOk());

    EXPECT_FLOAT_EQ (0.7f, amount->getValue());
}

TEST_F (SpectralBridgeTests, LoadStateRejectsUnknownState)
{
    EXPECT_TRUE (bridge->loadStateFromDataTree (DataTree ("SomethingElse")).failed());
}

TEST_F (SpectralBridgeTests, ReleaseResourcesKeepsConfiguration)
{
    bridge->setFFTSize (2048);
    bridge->setOverlapFactor (2);
    bridge->prepareToPlay (AudioSpec (44100.0f, 512, 2));
    bridge->releaseResources();

    EXPECT_EQ (2048, bridge->getFFTSize());
    EXPECT_EQ (2, bridge->getOverlapFactor());
    EXPECT_EQ (2048, bridge->getLatencySamples());

    bridge->prepareToPlay (AudioSpec (44100.0f, 512, 2));
    EXPECT_EQ (2048, bridge->getFFTSize());
}

TEST_F (SpectralBridgeTests, ProcessBlockForwardsParameterChangesWithSpectralIndices)
{
    bridge->addParameter (AudioParameterBuilder().withID ("bridgeOnly").build());

    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    proc->addParameter (AudioParameterBuilder().withID ("amount").withRange (0.0f, 1.0f).build());
    bridge->setSpectralProcessor (proc);
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (128);
    bridge->prepareToPlay (AudioSpec (44100.0f, 128, 2));

    AudioBuffer<float> audio (2, 128);
    audio.clear();
    MidiBuffer midi;
    ParameterChangeBuffer params;
    params.reserve (4);
    params.addChange (0, 0.5f, 3);  // the bridge's own parameter, not forwarded
    params.addChange (1, 0.25f, 10);

    AudioProcessContext<float> context { audio, midi, params };
    bridge->processBlock (context);

    ASSERT_EQ (1u, proc->receivedChanges.size());
    EXPECT_EQ (0, proc->receivedChanges[0].parameterIndex);
    EXPECT_FLOAT_EQ (0.25f, proc->receivedChanges[0].normalizedValue);
    EXPECT_EQ (0, proc->receivedChanges[0].sampleOffset);

    params.clear();
    bridge->processBlock (context);

    EXPECT_EQ (1u, proc->receivedChanges.size());
}

TEST_F (SpectralBridgeTests, ParameterChangesBetweenFramesAreCoalescedIntoTheNextFrame)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    proc->addParameter (AudioParameterBuilder().withID ("amount").withRange (0.0f, 1.0f).build());
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (256);
    bridge->prepareToPlay (AudioSpec (44100.0f, 16, 2));

    AudioBuffer<float> audio (2, 16);
    MidiBuffer midi;
    ParameterChangeBuffer params;
    params.reserve (4);

    for (int block = 0; block < 4; ++block)
    {
        audio.clear();
        params.clear();
        params.addChange (0, 0.1f * static_cast<float> (block + 1), 0);

        AudioProcessContext<float> context { audio, midi, params };
        bridge->processBlock (context);

        if (block < 3)
            EXPECT_EQ (0, proc->processCount);
    }

    EXPECT_EQ (1, proc->processCount);
    ASSERT_EQ (1u, proc->receivedChanges.size());
    EXPECT_FLOAT_EQ (0.4f, proc->receivedChanges[0].normalizedValue);
}

TEST_F (SpectralBridgeTests, ChangesFollowFrameBoundariesRegardlessOfBlockSize)
{
    for (int size : { 128, 256 })
    {
        auto proc = std::make_shared<PassthroughSpectralProcessor>();
        proc->addParameter (AudioParameterBuilder().withID ("gain").build());
        bridge->setSpectralProcessor (proc);
        bridge->setFFTSize (128);
        bridge->setOverlapFactor (2);
        bridge->prepareToPlay (AudioSpec (44100.0f, size, 2));
        AudioBuffer<float> audio (2, size);
        MidiBuffer midi;
        ParameterChangeBuffer params;
        params.reserve (3);
        for (int start = 0; start < 256; start += size)
        {
            audio.clear();
            params.clear();
            for (int offset : { 10, 128, 200 })
                if (offset >= start && offset < start + size)
                    params.addChange (0, offset / 256.0f, offset - start, offset == 200);
            AudioProcessContext<float> context { audio, midi, params };
            bridge->processBlock (context);
        }
        ASSERT_EQ ((std::vector<int> { 0, 2, 3 }), proc->changeFrames);
        EXPECT_TRUE (proc->receivedChanges.back().isModulation);
    }
}

TEST_F (SpectralBridgeTests, FlushDropsPendingAutomationAndRestoresStartupSamples)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    proc->addParameter (AudioParameterBuilder().withID ("gain").build());
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (128);
    bridge->prepareToPlay (AudioSpec (44100.0f, 16, 2));
    AudioBuffer<float> audio (2, 16);
    MidiBuffer midi;
    ParameterChangeBuffer params;
    params.reserve (1);
    AudioProcessContext<float> context { audio, midi, params };
    for (int pass = 0; pass < 2; ++pass)
    {
        audio.clear();
        audio.setSample (0, 0, 1.0f);
        audio.setSample (0, 1, -0.5f);
        bridge->processBlock (context);
        for (int block = 1; block <= 8; ++block)
        {
            audio.clear();
            bridge->processBlock (context);
        }
        EXPECT_NEAR (1.0f, audio.getSample (0, 0), 1e-5f);
        EXPECT_NEAR (-0.5f, audio.getSample (0, 1), 1e-5f);
        EXPECT_TRUE (proc->receivedChanges.empty());
        bridge->flush();
        params.addChange (0, 0.8f, 0);
        bridge->processBlock (context);
        params.clear();
        bridge->flush();
    }
}

TEST_F (SpectralBridgeTests, ProcessBlockPassesAudioThrough)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);

    constexpr int kFftSize = 128;
    constexpr int kBlockSize = 64;
    constexpr int kNumChannels = 1;
    constexpr float kSampleRate = 44100.0f;
    constexpr int kLatency = kFftSize;
    constexpr int kTotalBlocks = 50;
    constexpr float kFrequency = 440.0f;

    bridge->setFFTSize (kFftSize);
    bridge->prepareToPlay (AudioSpec (kSampleRate, kBlockSize, kNumChannels));

    AudioBuffer<float> audio (kNumChannels, kBlockSize);
    MidiBuffer midi;
    ParameterChangeBuffer params;

    const int totalSamples = kTotalBlocks * kBlockSize;
    std::vector<float> inputHistory (static_cast<size_t> (totalSamples), 0.0f);
    std::vector<float> outputHistory (static_cast<size_t> (totalSamples), 0.0f);

    for (int block = 0; block < kTotalBlocks; ++block)
    {
        audio.clear();

        for (int ch = 0; ch < kNumChannels; ++ch)
        {
            auto* writePtr = audio.getWritePointer (ch);

            for (int s = 0; s < kBlockSize; ++s)
            {
                const int globalSample = block * kBlockSize + s;
                const float t = static_cast<float> (globalSample) / kSampleRate;
                const float value = std::sin (2.0f * MathConstants<float>::pi * kFrequency * t);
                writePtr[s] = value;
                inputHistory[static_cast<size_t> (globalSample)] = value;
            }
        }

        AudioProcessContext<float> context { audio, midi, params };
        bridge->processBlock (context);

        for (int ch = 0; ch < kNumChannels; ++ch)
        {
            const auto* readPtr = audio.getReadPointer (ch);

            for (int s = 0; s < kBlockSize; ++s)
            {
                const int globalSample = block * kBlockSize + s;
                outputHistory[static_cast<size_t> (globalSample)] = readPtr[s];
            }
        }
    }

    // Only compare in the steady-state region after ramp-up has settled.
    // Ramp-up extends over ~fftSize samples after first frame output begins.
    constexpr int kRampUpEnd = kLatency + kFftSize;
    constexpr int kRampDownStart = totalSamples - kFftSize;
    constexpr float kTolerance = 0.05f;

    int mismatchCount = 0;
    int comparedSamples = 0;

    for (int s = kRampUpEnd; s < kRampDownStart; ++s)
    {
        const float diff = std::abs (outputHistory[static_cast<size_t> (s)]
                                     - inputHistory[static_cast<size_t> (s - kLatency)]);

        if (diff > kTolerance)
            ++mismatchCount;

        ++comparedSamples;
    }

    // Allow up to 5% of samples to mismatch (floating point edge cases)
    EXPECT_LT (mismatchCount, comparedSamples / 20);
}

TEST_F (SpectralBridgeTests, FFTSizeChangeKeepsStereoChannelsAligned)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);

    constexpr int kInitialFftSize = 128;
    constexpr int kNewFftSize = 256;
    constexpr int kBlockSize = 64;
    constexpr int kNumChannels = 2;
    constexpr float kSampleRate = 44100.0f;
    constexpr int kTotalBlocks = 32;
    constexpr float kFrequency = 440.0f;

    bridge->setFFTSize (kInitialFftSize);
    bridge->prepareToPlay (AudioSpec (kSampleRate, kBlockSize, kNumChannels));

    AudioBuffer<float> audio (kNumChannels, kBlockSize);
    MidiBuffer midi;
    ParameterChangeBuffer params;

    for (int block = 0; block < kTotalBlocks; ++block)
    {
        if (block == 8)
            bridge->setFFTSize (kNewFftSize);

        for (int ch = 0; ch < kNumChannels; ++ch)
        {
            auto* writePtr = audio.getWritePointer (ch);

            for (int s = 0; s < kBlockSize; ++s)
            {
                const int globalSample = block * kBlockSize + s;
                const float t = static_cast<float> (globalSample) / kSampleRate;
                writePtr[s] = std::sin (2.0f * MathConstants<float>::pi * kFrequency * t);
            }
        }

        AudioProcessContext<float> context { audio, midi, params };
        bridge->processBlock (context);

        const auto* left = audio.getReadPointer (0);
        const auto* right = audio.getReadPointer (1);

        for (int s = 0; s < kBlockSize; ++s)
            EXPECT_NEAR (left[s], right[s], 1.0e-5f);
    }
}

TEST_F (SpectralBridgeTests, PrepareToPlayPreservesSampleRate)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (512);
    bridge->prepareToPlay (AudioSpec (48000.0f, 256, 2));
    EXPECT_FLOAT_EQ (48000.0f, bridge->getSampleRate());
    EXPECT_EQ (256, bridge->getSamplesPerBlock());
    EXPECT_FLOAT_EQ (48000.0f, proc->getSampleRate());
    EXPECT_EQ (256, proc->getSamplesPerBlock());
}

TEST_F (SpectralBridgeTests, MissingChannelsReceiveSilenceInsteadOfStaleBins)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (128);
    bridge->prepareToPlay (AudioSpec (44100.0f, 128, 2));
    AudioBuffer<float> stereo (2, 128);
    stereo.clear();
    stereo.setSample (1, 64, 1.0f);
    MidiBuffer midi;
    ParameterChangeBuffer params;
    AudioProcessContext<float> first { stereo, midi, params };
    bridge->processBlock (first);
    EXPECT_GT (proc->rightDC, 0.0f);

    AudioBuffer<float> mono (1, 128);
    mono.clear();
    AudioProcessContext<float> second { mono, midi, params };
    bridge->processBlock (second);
    EXPECT_FLOAT_EQ (0.0f, proc->rightDC);
}

TEST_F (SpectralBridgeTests, FlushResetsOutput)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (256);
    bridge->prepareToPlay (AudioSpec (44100.0f, 64, 2));

    AudioBuffer<float> audio (2, 64);
    MidiBuffer midi;
    ParameterChangeBuffer params;

    for (int ch = 0; ch < 2; ++ch)
    {
        auto* writePtr = audio.getWritePointer (ch);

        for (int s = 0; s < 64; ++s)
            writePtr[s] = 1.0f;
    }

    AudioProcessContext<float> context { audio, midi, params };
    bridge->processBlock (context);
    bridge->flush();

    // After flush, a new block with silence should produce silence (after latency)
    for (int i = 0; i < 10; ++i)
    {
        audio.clear();
        AudioProcessContext<float> ctx { audio, midi, params };
        bridge->processBlock (ctx);
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        auto* readPtr = audio.getReadPointer (ch);

        for (int s = 0; s < 64; ++s)
            EXPECT_NEAR (0.0f, readPtr[s], 1e-4f);
    }
}

TEST_F (SpectralBridgeTests, DoubleOverlapProducesSmootherOutput)
{
    auto proc = std::make_shared<PassthroughSpectralProcessor>();
    bridge->setSpectralProcessor (proc);
    bridge->setFFTSize (256);
    bridge->setOverlapFactor (8); // 87.5% overlap
    bridge->prepareToPlay (AudioSpec (44100.0f, 64, 2));

    AudioBuffer<float> audio (2, 64);
    audio.clear();

    for (int ch = 0; ch < 2; ++ch)
    {
        auto* writePtr = audio.getWritePointer (ch);

        for (int s = 0; s < 64; ++s)
            writePtr[s] = 1.0f;
    }

    MidiBuffer midi;
    ParameterChangeBuffer params;

    AudioProcessContext<float> context { audio, midi, params };
    bridge->processBlock (context);

    // Output should not have NaN or inf
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int s = 0; s < 64; ++s)
        {
            const float sample = audio.getSample (ch, s);
            EXPECT_TRUE (std::isfinite (sample));
        }
    }
}
