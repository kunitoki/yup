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
#include <yup_audio_plugin_client/yup_audio_plugin_client.h>
#include <thread>

using namespace yup;

namespace
{

//==============================================================================
/** A minimal test processor with a known parameter set and bus layout. */
class UtilitiesTestProcessor final : public AudioProcessor
{
public:
    UtilitiesTestProcessor()
        : AudioProcessor ("UtilitiesTest",
                          AudioBusLayout ({ AudioBus ("Input", AudioBus::Type::Audio, AudioBus::Direction::Input, 2) },
                                          { AudioBus ("Output", AudioBus::Type::Audio, AudioBus::Direction::Output, 2) }))
    {
        // Float parameter, automatable, modulatable — host ID 100
        auto floatMeta = AudioParameter::Metadata {};
        floatMeta.name = "Gain";
        floatMeta.hostParameterID = 100;
        floatMeta.valueRange = { 0.0f, 1.0f };
        floatMeta.defaultValue = 0.5f;
        floatMeta.setModulatable (true);
        addParameter (new AudioParameter ("gain", floatMeta));

        // Stepped integer parameter, enumerated — host ID 200
        auto steppedMeta = AudioParameter::Metadata {};
        steppedMeta.name = "Mode";
        steppedMeta.hostParameterID = 200;
        steppedMeta.valueRange = { 0.0f, 4.0f, 1.0f };
        steppedMeta.defaultValue = 0.0f;
        steppedMeta.setStepped (true);
        steppedMeta.setEnum (true);
        addParameter (new AudioParameter ("mode", steppedMeta));

        // Read-only parameter (meter) — host ID 300
        auto readOnlyMeta = AudioParameter::Metadata {};
        readOnlyMeta.name = "Meter";
        readOnlyMeta.hostParameterID = 300;
        readOnlyMeta.valueRange = { -60.0f, 0.0f };
        readOnlyMeta.defaultValue = -60.0f;
        readOnlyMeta.setReadOnly (true);
        readOnlyMeta.setAutomatable (false);
        addParameter (new AudioParameter ("meter", readOnlyMeta));

        // Non-automatable parameter — host ID 400
        auto nonAutoMeta = AudioParameter::Metadata {};
        nonAutoMeta.name = "Internal";
        nonAutoMeta.hostParameterID = 400;
        nonAutoMeta.valueRange = { 0.0f, 100.0f };
        nonAutoMeta.defaultValue = 50.0f;
        nonAutoMeta.setAutomatable (false);
        addParameter (new AudioParameter ("internal", nonAutoMeta));
    }

    void prepareToPlay (const AudioSpec&) override { prepared = true; }

    void releaseResources() override { prepared = false; }

    void processBlock (AudioProcessContext<float>&) override
    {
        ++floatProcessCallCount;
        denormalsWereDisabled = FloatVectorOperations::areDenormalsDisabled();
    }

    void processBlock (AudioProcessContext<double>&) override
    {
        ++doubleProcessCallCount;
    }

    void processBlockBypassed (AudioProcessContext<float>&) override
    {
        ++floatBypassCallCount;
        denormalsWereDisabled = FloatVectorOperations::areDenormalsDisabled();
    }

    void processBlockBypassed (AudioProcessContext<double>&) override
    {
        ++doubleBypassCallCount;
    }

    int getCurrentPreset() const noexcept override { return 0; }

    void setCurrentPreset (int) noexcept override {}

    int getNumPresets() const override { return 0; }

    String getPresetName (int) const override { return {}; }

    void setPresetName (int, StringRef) override {}

    Result loadStateFromMemory (const MemoryBlock& block) override
    {
        lastLoadedState = block;
        return Result::ok();
    }

    Result saveStateIntoMemory (MemoryBlock& block) override
    {
        block = lastSavedState;
        return Result::ok();
    }

    bool hasEditor() const override { return false; }

    bool prepared = false;
    int floatProcessCallCount = 0;
    int doubleProcessCallCount = 0;
    int floatBypassCallCount = 0;
    int doubleBypassCallCount = 0;
    bool denormalsWereDisabled = false;
    MemoryBlock lastLoadedState;
    MemoryBlock lastSavedState;
};

//==============================================================================
/** A processor with colliding host parameter IDs for collision tests. */
class CollidingIDProcessor final : public AudioProcessor
{
public:
    CollidingIDProcessor()
        : AudioProcessor ("CollidingID",
                          AudioBusLayout ({}, {}))
    {
        // Fill IDs 0, 1, 2
        for (uint32 i = 0; i < 3; ++i)
        {
            auto meta = AudioParameter::Metadata {};
            meta.name = "Param" + String (static_cast<int> (i));
            meta.hostParameterID = i;
            addParameter (new AudioParameter ("p" + String (static_cast<int> (i)), meta));
        }
    }

    void prepareToPlay (const AudioSpec&) override {}

    void releaseResources() override {}

    void processBlock (AudioProcessContext<float>&) override {}

    int getCurrentPreset() const noexcept override { return 0; }

    void setCurrentPreset (int) noexcept override {}

    int getNumPresets() const override { return 0; }

    String getPresetName (int) const override { return {}; }

    void setPresetName (int, StringRef) override {}

    Result loadStateFromMemory (const MemoryBlock&) override { return Result::ok(); }

    Result saveStateIntoMemory (MemoryBlock&) override { return Result::ok(); }

    bool hasEditor() const override { return false; }
};

//==============================================================================
/** A processor with a multi-bus layout for channel-count tests. */
class MultiBusProcessor final : public AudioProcessor
{
public:
    MultiBusProcessor()
        : AudioProcessor ("MultiBus",
                          AudioBusLayout ({ AudioBus ("Main In", AudioBus::Type::Audio, AudioBus::Direction::Input, 2),
                                            AudioBus ("Sidechain In", AudioBus::Type::Audio, AudioBus::Direction::Input, 1),
                                            AudioBus ("MIDI In", AudioBus::Type::Midi, AudioBus::Direction::Input, 1) },
                                          { AudioBus ("Main Out", AudioBus::Type::Audio, AudioBus::Direction::Output, 2),
                                            AudioBus ("Aux Out", AudioBus::Type::Audio, AudioBus::Direction::Output, 2) }))
    {
    }

    void prepareToPlay (const AudioSpec&) override {}

    void releaseResources() override {}

    void processBlock (AudioProcessContext<float>&) override {}

    int getCurrentPreset() const noexcept override { return 0; }

    void setCurrentPreset (int) noexcept override {}

    int getNumPresets() const override { return 0; }

    String getPresetName (int) const override { return {}; }

    void setPresetName (int, StringRef) override {}

    Result loadStateFromMemory (const MemoryBlock&) override { return Result::ok(); }

    Result saveStateIntoMemory (MemoryBlock&) override { return Result::ok(); }

    bool hasEditor() const override { return false; }
};

} // namespace

//==============================================================================
// writeWrapperBypassState / readWrapperBypassState
//==============================================================================

class WrapperBypassStateTests : public ::testing::Test
{
protected:
    static constexpr int kMagic = 0x12345678;
    static constexpr int kVersion = 3;
};

TEST_F (WrapperBypassStateTests, RoundTripWithPayload)
{
    MemoryBlock payload (128);
    payload.fillWith (0xAB);

    auto written = writeWrapperBypassState (kMagic, kVersion, true, payload, true);
    auto result = readWrapperBypassState (written, kMagic, kVersion);

    EXPECT_TRUE (result.hasWrapperState);
    EXPECT_TRUE (result.isBypassed);
    EXPECT_TRUE (result.hasProcessorState);
    EXPECT_EQ (128u, result.processorState.getSize());
    EXPECT_EQ (0, std::memcmp (payload.getData(), result.processorState.getData(), 128));
}

TEST_F (WrapperBypassStateTests, RoundTripNotBypassed)
{
    MemoryBlock payload (64);
    payload.fillWith (0xCD);

    auto written = writeWrapperBypassState (kMagic, kVersion, false, payload, true);
    auto result = readWrapperBypassState (written, kMagic, kVersion);

    EXPECT_TRUE (result.hasWrapperState);
    EXPECT_FALSE (result.isBypassed);
    EXPECT_TRUE (result.hasProcessorState);
    EXPECT_EQ (64u, result.processorState.getSize());
    EXPECT_EQ (0, std::memcmp (payload.getData(), result.processorState.getData(), 64));
}

TEST_F (WrapperBypassStateTests, RoundTripEmptyPayload)
{
    MemoryBlock emptyPayload;

    auto written = writeWrapperBypassState (kMagic, kVersion, false, emptyPayload, false);
    auto result = readWrapperBypassState (written, kMagic, kVersion);

    EXPECT_TRUE (result.hasWrapperState);
    EXPECT_FALSE (result.isBypassed);
    EXPECT_FALSE (result.hasProcessorState);
    EXPECT_EQ (0u, result.processorState.getSize());
}

TEST_F (WrapperBypassStateTests, FallsBackOnMagicMismatch)
{
    MemoryBlock rawData (32);
    rawData.fillWith (0xEF);

    auto result = readWrapperBypassState (rawData, kMagic, kVersion);

    EXPECT_FALSE (result.hasWrapperState);
    EXPECT_FALSE (result.isBypassed);
    EXPECT_EQ (32u, result.processorState.getSize());
    EXPECT_EQ (0, std::memcmp (rawData.getData(), result.processorState.getData(), 32));
}

TEST_F (WrapperBypassStateTests, FallsBackOnVersionMismatch)
{
    MemoryBlock payload (8);
    payload.fillWith (0x11);

    auto written = writeWrapperBypassState (kMagic, kVersion, true, payload, true);

    // Read with wrong version
    auto result = readWrapperBypassState (written, kMagic, kVersion + 1);

    EXPECT_FALSE (result.hasWrapperState);
    // Fallback returns the whole blob as processor state
    EXPECT_EQ (written.getSize(), result.processorState.getSize());
}

TEST_F (WrapperBypassStateTests, HandlesCorruptedNegativeSize)
{
    // Manually craft a block with a negative size field
    MemoryBlock data;
    MemoryOutputStream output (data, false);
    output.writeInt (kMagic);
    output.writeInt (kVersion);
    output.writeBool (false);
    output.writeBool (true);
    output.writeInt64 (-1); // Negative size
    output.flush();

    auto result = readWrapperBypassState (data, kMagic, kVersion);

    EXPECT_FALSE (result.hasWrapperState);
    EXPECT_FALSE (result.hasProcessorState);
    EXPECT_EQ (data.getSize(), result.processorState.getSize());
}

TEST_F (WrapperBypassStateTests, HandlesCorruptedSizeExceedingRemaining)
{
    MemoryBlock data;
    MemoryOutputStream output (data, false);
    output.writeInt (kMagic);
    output.writeInt (kVersion);
    output.writeBool (false);
    output.writeBool (true);
    output.writeInt64 (999999); // Size exceeds available data
    output.flush();

    auto result = readWrapperBypassState (data, kMagic, kVersion);

    EXPECT_FALSE (result.hasWrapperState);
    EXPECT_FALSE (result.hasProcessorState);
    EXPECT_EQ (data.getSize(), result.processorState.getSize());
}

//==============================================================================
// findFirstUnusedHostParameterID / getBypassHostParameterID
//==============================================================================

class HostParameterIDTests : public ::testing::Test
{
protected:
    CollidingIDProcessor processor;
};

TEST_F (HostParameterIDTests, ReturnsPreferredWhenNoCollision)
{
    EXPECT_EQ (10u, findFirstUnusedHostParameterID (processor, 10));
}

TEST_F (HostParameterIDTests, SkipsCollision)
{
    // ID 0 is occupied, so preferred 0 should return 3 (first free after 0,1,2)
    EXPECT_EQ (3u, findFirstUnusedHostParameterID (processor, 0));
}

TEST_F (HostParameterIDTests, SkipsMultipleCollisions)
{
    // ID 1 is occupied, preferred 1 → skips to 3
    EXPECT_EQ (3u, findFirstUnusedHostParameterID (processor, 1));
}

TEST_F (HostParameterIDTests, BypassIDStartsAtParameterCount)
{
    // 3 parameters, so bypass scan starts at 3
    EXPECT_EQ (3u, getBypassHostParameterID (processor));
}

//==============================================================================
// WrapperBypass
//==============================================================================

class WrapperBypassTests : public ::testing::Test
{
protected:
    AudioParameter::Ptr addBypassParameter()
    {
        auto parameter = AudioParameterBuilder().withID ("bypass").withName ("Bypass").withBypass (true).build();
        processor.addParameter (parameter);
        return parameter;
    }

    UtilitiesTestProcessor processor;
    WrapperBypass bypass;
};

TEST_F (WrapperBypassTests, UsesSyntheticParameterWhenProcessorHasNone)
{
    bypass.attach (processor);

    EXPECT_FALSE (bypass.isProcessorOwned());
    EXPECT_EQ (getBypassHostParameterID (processor), bypass.getHostParameterID());
    EXPECT_TRUE (bypass.isSyntheticParameter (bypass.getHostParameterID()));
    EXPECT_FALSE (bypass.isSyntheticParameter (100));

    EXPECT_FALSE (bypass.isBypassed());
    bypass.setBypassed (true);
    EXPECT_TRUE (bypass.isBypassed());
}

TEST_F (WrapperBypassTests, DrivesProcessorBypassParameter)
{
    const auto parameter = addBypassParameter();
    bypass.attach (processor);

    EXPECT_TRUE (bypass.isProcessorOwned());
    EXPECT_EQ (parameter->getHostParameterID(), bypass.getHostParameterID());
    EXPECT_FALSE (bypass.isSyntheticParameter (bypass.getHostParameterID()));

    bypass.setBypassed (true);
    EXPECT_FLOAT_EQ (1.0f, parameter->getNormalizedValue());

    parameter->setNormalizedValue (0.0f);
    EXPECT_FALSE (bypass.isBypassed());
}

//==============================================================================
// getTotalAudioOutputChannels / getTotalAudioInputChannels
//==============================================================================

class ChannelCountTests : public ::testing::Test
{
protected:
    MultiBusProcessor processor;
};

TEST_F (ChannelCountTests, CountsAudioInputChannels)
{
    // 2 (Main In) + 1 (Sidechain In) = 3, MIDI In excluded
    EXPECT_EQ (3, getTotalAudioInputChannels (processor));
}

TEST_F (ChannelCountTests, CountsAudioOutputChannels)
{
    // 2 (Main Out) + 2 (Aux Out) = 4
    EXPECT_EQ (4, getTotalAudioOutputChannels (processor));
}

/** A processor with explicitly-role-tagged sidechain input buses. */
class RoleTaggedSidechainProcessor final : public AudioProcessor
{
public:
    RoleTaggedSidechainProcessor()
        : AudioProcessor ("RoleTaggedSidechain",
                          AudioBusLayout ({ AudioBus ("Main", AudioBus::Type::Audio, AudioBus::Direction::Input, 2),
                                            AudioBus ("SC", AudioBus::Type::Audio, AudioBus::Direction::Input, 1, AudioBus::Role::Auxiliary),
                                            AudioBus ("MIDI", AudioBus::Type::Midi, AudioBus::Direction::Input, 1) },
                                          { AudioBus ("Out", AudioBus::Type::Audio, AudioBus::Direction::Output, 2) }))
    {
    }

    void prepareToPlay (const AudioSpec&) override {}

    void releaseResources() override {}

    void processBlock (AudioProcessContext<float>&) override {}

    int getCurrentPreset() const noexcept override { return 0; }

    void setCurrentPreset (int) noexcept override {}

    int getNumPresets() const override { return 0; }

    String getPresetName (int) const override { return {}; }

    void setPresetName (int, StringRef) override {}

    Result loadStateFromMemory (const MemoryBlock&) override { return Result::ok(); }

    Result saveStateIntoMemory (MemoryBlock&) override { return Result::ok(); }

    bool hasEditor() const override { return false; }
};

TEST (AudioInputChannelCountTests, CountsAudioChannelsInRoleTaggedSidechainLayout)
{
    RoleTaggedSidechainProcessor processor;

    // 2 (Main) + 1 (Sidechain) = 3 audio input channels, MIDI excluded
    EXPECT_EQ (3, getTotalAudioInputChannels (processor));
    // 2 (Out) = 2 audio output channels
    EXPECT_EQ (2, getTotalAudioOutputChannels (processor));
}

/** A processor with no audio inputs (e.g. a pure tone generator). */
class NoAudioInputProcessor final : public AudioProcessor
{
public:
    NoAudioInputProcessor()
        : AudioProcessor ("NoAudioInput",
                          AudioBusLayout ({},
                                          { AudioBus ("Out", AudioBus::Type::Audio, AudioBus::Direction::Output, 2) }))
    {
    }

    void prepareToPlay (const AudioSpec&) override {}

    void releaseResources() override {}

    void processBlock (AudioProcessContext<float>&) override {}

    int getCurrentPreset() const noexcept override { return 0; }

    void setCurrentPreset (int) noexcept override {}

    int getNumPresets() const override { return 0; }

    String getPresetName (int) const override { return {}; }

    void setPresetName (int, StringRef) override {}

    Result loadStateFromMemory (const MemoryBlock&) override { return Result::ok(); }

    Result saveStateIntoMemory (MemoryBlock&) override { return Result::ok(); }

    bool hasEditor() const override { return false; }
};

TEST (AudioInputChannelCountTests, CountsZeroWhenNoAudioInputs)
{
    NoAudioInputProcessor processor;

    EXPECT_EQ (0, getTotalAudioInputChannels (processor));
    EXPECT_EQ (2, getTotalAudioOutputChannels (processor));
}

//==============================================================================
// getDefaultParameterChangeCapacity
//==============================================================================

TEST (DefaultCapacityTests, ReturnsExpectedFormula)
{
    UtilitiesTestProcessor processor;
    // 4 parameters → 4 * 4 + 32 = 48
    EXPECT_EQ (48, getDefaultParameterChangeCapacity (processor));
}

//==============================================================================
// addParameterChangeByHostParameterID
//==============================================================================

class ParameterChangeByHostIDTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        changes.reserve (getDefaultParameterChangeCapacity (processor));
    }

    UtilitiesTestProcessor processor;
    ParameterChangeBuffer changes;
};

TEST_F (ParameterChangeByHostIDTests, AddsChangeForValidHostID)
{
    // host ID 100 maps to "Gain" (index 0)
    EXPECT_TRUE (addParameterChangeByHostParameterID (processor, changes, 100, 0.75f, 0));

    ASSERT_EQ (1, changes.getNumChanges());
    EXPECT_EQ (0, changes.begin()->parameterIndex);
    EXPECT_FLOAT_EQ (0.75f, changes.begin()->normalizedValue);
    EXPECT_EQ (0, changes.begin()->sampleOffset);
}

TEST_F (ParameterChangeByHostIDTests, AddsChangeForSteppedParameter)
{
    // host ID 200 maps to "Mode" (index 1)
    EXPECT_TRUE (addParameterChangeByHostParameterID (processor, changes, 200, 1.0f, 64));

    ASSERT_EQ (1, changes.getNumChanges());
    EXPECT_EQ (1, changes.begin()->parameterIndex);
    EXPECT_FLOAT_EQ (1.0f, changes.begin()->normalizedValue);
    EXPECT_EQ (64, changes.begin()->sampleOffset);
}

TEST_F (ParameterChangeByHostIDTests, ReturnsFalseForInvalidHostID)
{
    EXPECT_FALSE (addParameterChangeByHostParameterID (processor, changes, 999, 0.5f, 0));
    EXPECT_EQ (0, changes.getNumChanges());
}

TEST_F (ParameterChangeByHostIDTests, ReturnsFalseForOutOfRangeIndex)
{
    // host ID 400 maps to "Internal" (index 3), which is valid
    EXPECT_TRUE (addParameterChangeByHostParameterID (processor, changes, 400, 0.5f, 0));

    // host ID beyond any known param
    EXPECT_FALSE (addParameterChangeByHostParameterID (processor, changes, 99999, 0.5f, 0));
}

//==============================================================================
// applyParameterChangesToProcessor
//==============================================================================

class ApplyParameterChangesTests : public ::testing::Test
{
protected:
    UtilitiesTestProcessor processor;
};

TEST_F (ApplyParameterChangesTests, AppliesChangesToParameters)
{
    ParameterChangeBuffer changes;
    changes.reserve (getDefaultParameterChangeCapacity (processor));
    changes.addChange (0, 0.25f, 0); // Gain
    changes.addChange (1, 0.75f, 0); // Mode
    changes.addChange (0, 0.8f, 1, true);

    applyParameterChangesToProcessor (processor, changes);

    // Normalized values are applied through setNormalizedValue
    // AudioParameter stores denormalized values
    auto gainParam = processor.getParameterByHostID (100);
    auto modeParam = processor.getParameterByHostID (200);
    ASSERT_NE (nullptr, gainParam);
    ASSERT_NE (nullptr, modeParam);
    EXPECT_FLOAT_EQ (0.25f, gainParam->getValue());
    EXPECT_FLOAT_EQ (3.0f, modeParam->getValue()); // 0.75 * 4 = 3.0
}

TEST_F (ApplyParameterChangesTests, SkipsOutOfRangeIndices)
{
    ParameterChangeBuffer changes;
    changes.reserve (getDefaultParameterChangeCapacity (processor));
    changes.addChange (0, 0.5f, 0);
    changes.addChange (999, 0.5f, 0); // Out of range

    applyParameterChangesToProcessor (processor, changes);

    auto gainParam = processor.getParameterByHostID (100);
    ASSERT_NE (nullptr, gainParam);
    EXPECT_FLOAT_EQ (0.5f, gainParam->getValue());
}

//==============================================================================
// endActiveParameterGestures
//==============================================================================

class EndGestureTests : public ::testing::Test
{
protected:
    UtilitiesTestProcessor processor;
};

TEST_F (EndGestureTests, EndsInProgressGestures)
{
    auto gainParam = processor.getParameterByHostID (100);
    ASSERT_NE (nullptr, gainParam);

    gainParam->beginChangeGesture();
    EXPECT_TRUE (gainParam->isPerformingChangeGesture());

    endActiveParameterGestures (&processor);

    EXPECT_FALSE (gainParam->isPerformingChangeGesture());
}

TEST_F (EndGestureTests, HandlesNestedGestures)
{
    auto gainParam = processor.getParameterByHostID (100);
    ASSERT_NE (nullptr, gainParam);

    gainParam->beginChangeGesture();
    gainParam->beginChangeGesture();
    EXPECT_TRUE (gainParam->isPerformingChangeGesture());

    endActiveParameterGestures (&processor);

    EXPECT_FALSE (gainParam->isPerformingChangeGesture());
}

TEST_F (EndGestureTests, NullProcessorIsSafe)
{
    EXPECT_NO_FATAL_FAILURE (endActiveParameterGestures (nullptr));
}

//==============================================================================
// processAudioBlock
//==============================================================================

class ProcessAudioBlockTests : public ::testing::Test
{
protected:
    UtilitiesTestProcessor processor;
};

TEST_F (ProcessAudioBlockTests, RoutesToProcessBlockWhenNotBypassed)
{
    AudioBuffer<float> audio (2, 64);
    MidiBuffer midi;
    ParameterChangeBuffer params;
    AudioProcessContext<float> ctx { audio, midi, params };

    processAudioBlock (processor, ctx, false);

    EXPECT_EQ (1, processor.floatProcessCallCount);
    EXPECT_EQ (0, processor.floatBypassCallCount);
}

TEST_F (ProcessAudioBlockTests, RoutesToBypassedWhenBypassed)
{
    AudioBuffer<float> audio (2, 64);
    MidiBuffer midi;
    ParameterChangeBuffer params;
    AudioProcessContext<float> ctx { audio, midi, params };

    processAudioBlock (processor, ctx, true);

    EXPECT_EQ (0, processor.floatProcessCallCount);
    EXPECT_EQ (1, processor.floatBypassCallCount);
}

#if ! defined(YUP_WASM)
TEST_F (ProcessAudioBlockTests, ContentionSilencesNormalAndBypassUntilLockIsReleased)
{
    AudioBuffer<double> audio (2, 64);
    MidiBuffer midi;
    ParameterChangeBuffer params;
    AudioProcessContext<double> ctx { audio, midi, params };

    WaitableEvent rendered;
    std::thread render;
    {
        const CriticalSection::ScopedLockType lock (processor.getProcessLock());
        render = std::thread ([&]
        {
            for (bool bypassed : { false, true })
            {
                audio.setSample (1, 63, 1.0);
                midi.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0);
                processAudioBlock (processor, ctx, bypassed);
                EXPECT_DOUBLE_EQ (0.0, audio.getSample (1, 63));
                EXPECT_TRUE (midi.isEmpty());
            }
            rendered.signal();
        });
        EXPECT_TRUE (rendered.wait (2000));
    }
    render.join();

    EXPECT_EQ (0, processor.doubleProcessCallCount);
    EXPECT_EQ (0, processor.doubleBypassCallCount);
    processAudioBlock (processor, ctx, false);
    EXPECT_EQ (1, processor.doubleProcessCallCount);
}

TEST_F (ProcessAudioBlockTests, DisablesDenormalsOnlyWhileProcessing)
{
    const bool wereDisabled = FloatVectorOperations::areDenormalsDisabled();
    FloatVectorOperations::disableDenormalisedNumberSupport (false);

    AudioBuffer<float> audio (2, 64);
    MidiBuffer midi;
    ParameterChangeBuffer params;
    AudioProcessContext<float> ctx { audio, midi, params };

    processAudioBlock (processor, ctx, false);
    EXPECT_TRUE (processor.denormalsWereDisabled);
    EXPECT_FALSE (FloatVectorOperations::areDenormalsDisabled());

    processor.denormalsWereDisabled = false;
    processAudioBlock (processor, ctx, true);
    EXPECT_TRUE (processor.denormalsWereDisabled);
    EXPECT_FALSE (FloatVectorOperations::areDenormalsDisabled());

    FloatVectorOperations::disableDenormalisedNumberSupport (wereDisabled);
}
#endif

//==============================================================================
class WrapperTypeTests : public ::testing::Test
{
protected:
    void TearDown() override { AudioProcessor::setWrapperType (previousType); }

    const AudioPluginWrapperType previousType = AudioProcessor::getWrapperType();
};

TEST_F (WrapperTypeTests, CreateForWrapperSetsTypeBeforeConstruction)
{
    auto typeSeenInCreate = AudioPluginWrapperType::unknown;

    std::unique_ptr<AudioProcessor> processor (createPluginProcessorForWrapper (AudioPluginWrapperType::vst3, [&]
    {
        typeSeenInCreate = AudioProcessor::getWrapperType();
        return new UtilitiesTestProcessor();
    }));

    ASSERT_NE (nullptr, processor);
    EXPECT_EQ (AudioPluginWrapperType::vst3, typeSeenInCreate);
    EXPECT_EQ (AudioPluginWrapperType::vst3, AudioProcessor::getWrapperType());
}

TEST_F (WrapperTypeTests, WrapperTypeNamesAreLowercaseFormatNames)
{
    EXPECT_EQ (String ("unknown"), String (AudioProcessor::getWrapperTypeName (AudioPluginWrapperType::unknown)));
    EXPECT_EQ (String ("clap"), String (AudioProcessor::getWrapperTypeName (AudioPluginWrapperType::clap)));
    EXPECT_EQ (String ("auv3"), String (AudioProcessor::getWrapperTypeName (AudioPluginWrapperType::auv3)));
    EXPECT_EQ (String ("standalone"), String (AudioProcessor::getWrapperTypeName (AudioPluginWrapperType::standalone)));
}

//==============================================================================
// WrapperViewScale

class WrapperViewScaleTests : public ::testing::Test
{
protected:
    Component editor;
    WrapperViewScale viewScale;
};

TEST_F (WrapperViewScaleTests, SetHostScaleReportsChangesOnly)
{
    EXPECT_TRUE (viewScale.setHostScale (2.0f));
    EXPECT_FALSE (viewScale.setHostScale (2.0f));
    EXPECT_FALSE (viewScale.setHostScale (0.0f));
    EXPECT_TRUE (viewScale.setHostScale (1.5f));
}

TEST_F (WrapperViewScaleTests, DetachedEditorUsesHostScaleOutsideCocoa)
{
    viewScale.setHostScale (2.0f);

#if YUP_MAC
    EXPECT_EQ (Size<int> (300, 200), viewScale.toHost ({ 300, 200 }, editor));
    EXPECT_EQ (Size<int> (300, 200), viewScale.fromHost ({ 300, 200 }, editor));
#else
    EXPECT_EQ (Size<int> (600, 400), viewScale.toHost ({ 300, 200 }, editor));
    EXPECT_EQ (Size<int> (300, 200), viewScale.fromHost ({ 600, 400 }, editor));
#endif
}

TEST_F (WrapperViewScaleTests, DetachedEditorWithoutHostScaleUsesPrimaryScreenScale)
{
    auto expectedScale = 1.0f;

#if ! YUP_MAC
    if (auto screen = Desktop::getInstance()->getPrimaryScreen(); screen != nullptr && screen->contentScaleX > 0.0f)
        expectedScale = screen->contentScaleX;
#endif

    EXPECT_FLOAT_EQ (expectedScale, viewScale.get (editor));
    EXPECT_EQ (Size<int> (roundToInt (300 * expectedScale), roundToInt (200 * expectedScale)), viewScale.toHost ({ 300, 200 }, editor));
}

TEST_F (WrapperViewScaleTests, ConvertedSizesAreNeverEmpty)
{
    viewScale.setHostScale (4.0f);

    EXPECT_EQ (Size<int> (1, 1), viewScale.fromHost ({ 0, 1 }, editor));
    EXPECT_EQ (Size<int> (1, 1), viewScale.toHost ({ 0, 0 }, editor));
}

//==============================================================================
// umpToNoteExpression

class UmpToNoteExpressionTests : public ::testing::Test
{
protected:
    static constexpr uint32 perNotePitchBend (uint32 channel, uint32 key) { return 0x40600000u | (channel << 16) | (key << 8); }

    static constexpr uint32 perNoteController (uint32 channel, uint32 key, uint32 index) { return 0x40000000u | (channel << 16) | (key << 8) | index; }
};

TEST_F (UmpToNoteExpressionTests, PerNotePitchBendBecomesTuning)
{
    const uint32 centered[] = { perNotePitchBend (2, 60), 0x80000000u };
    const auto expression = umpToNoteExpression (centered, 2, 7);

    ASSERT_TRUE (expression.has_value());
    EXPECT_EQ (expression->type, NoteExpression::Type::tuning);
    EXPECT_EQ (expression->sampleOffset, 7);
    EXPECT_EQ (expression->channel, 3);
    EXPECT_EQ (expression->key, 60);
    EXPECT_FLOAT_EQ (expression->value, 0.0f);

    const uint32 lowest[] = { perNotePitchBend (0, 64), 0u };
    EXPECT_FLOAT_EQ (umpToNoteExpression (lowest, 2, 0)->value, -48.0f);
}

TEST_F (UmpToNoteExpressionTests, RegisteredPerNoteControllersMapToExpressions)
{
    const uint32 brightness[] = { perNoteController (0, 60, 74), 0xffffffffu };
    const auto expression = umpToNoteExpression (brightness, 2, 0);

    ASSERT_TRUE (expression.has_value());
    EXPECT_EQ (expression->type, NoteExpression::Type::brightness);
    EXPECT_FLOAT_EQ (expression->value, 1.0f);

    const uint32 pan[] = { perNoteController (0, 60, 10), 0u };
    EXPECT_EQ (umpToNoteExpression (pan, 2, 0)->type, NoteExpression::Type::pan);
}

TEST_F (UmpToNoteExpressionTests, VibratoVolumeAndExpressionControllersAreMapped)
{
    const uint32 vibrato[] = { perNoteController (1, 62, 1), 0u };
    const uint32 volume[] = { perNoteController (1, 62, 7), 0xffffffffu };
    const uint32 expressionController[] = { perNoteController (1, 62, 11), 0u };

    const auto vibratoExpression = umpToNoteExpression (vibrato, 2, 3);
    ASSERT_TRUE (vibratoExpression.has_value());
    EXPECT_EQ (vibratoExpression->type, NoteExpression::Type::vibrato);
    EXPECT_EQ (vibratoExpression->channel, 2);
    EXPECT_EQ (vibratoExpression->key, 62);
    EXPECT_FLOAT_EQ (vibratoExpression->value, 0.0f);

    const auto volumeExpression = umpToNoteExpression (volume, 2, 0);
    ASSERT_TRUE (volumeExpression.has_value());
    EXPECT_EQ (volumeExpression->type, NoteExpression::Type::volume);
    EXPECT_FLOAT_EQ (volumeExpression->value, 1.0f);

    const auto expressionExpression = umpToNoteExpression (expressionController, 2, 0);
    ASSERT_TRUE (expressionExpression.has_value());
    EXPECT_EQ (expressionExpression->type, NoteExpression::Type::expression);
}

TEST_F (UmpToNoteExpressionTests, IgnoresOtherMessages)
{
    const uint32 unknownController[] = { perNoteController (0, 60, 3), 0u };
    const uint32 midi2NoteOn[] = { 0x40903c00u, 0xffff0000u };
    const uint32 midi1NoteOn[] = { 0x20903c7fu, 0u };

    EXPECT_FALSE (umpToNoteExpression (unknownController, 2, 0).has_value());
    EXPECT_FALSE (umpToNoteExpression (midi2NoteOn, 2, 0).has_value());
    EXPECT_FALSE (umpToNoteExpression (midi1NoteOn, 2, 0).has_value());
    EXPECT_FALSE (umpToNoteExpression (midi2NoteOn, 1, 0).has_value());
}

//==============================================================================

TEST (HostQuirksTests, UnknownHostHasNoQuirks)
{
    const auto quirks = HostQuirks::forHost (PluginHostType());

    EXPECT_FALSE (quirks.processMayOverlapActivation);
    EXPECT_FALSE (quirks.mayPassForeignStateChunks);
}

TEST (HostQuirksTests, FLStudioSerialisesProcessWithActivation)
{
    EXPECT_TRUE (HostQuirks::forHost (PluginHostType (PluginHostType::Host::flStudio)).processMayOverlapActivation);
}

TEST (HostQuirksTests, AdobeAuditionStateChunksAreIgnored)
{
    const MemoryBlock auditionChunk ("VC2!E-data", 10);
    const MemoryBlock pluginState ("plugin-state", 12);

    const auto auditionQuirks = HostQuirks::forHost (PluginHostType (PluginHostType::Host::adobeAudition));
    EXPECT_TRUE (auditionQuirks.isForeignStateChunk (auditionChunk));
    EXPECT_FALSE (auditionQuirks.isForeignStateChunk (pluginState));

    EXPECT_FALSE (HostQuirks::forHost (PluginHostType()).isForeignStateChunk (auditionChunk));
}

//==============================================================================

class UpdatePluginHostTypeTests : public ::testing::Test
{
protected:
    void TearDown() override { AudioProcessor::setHostType (previousHostType); }

    const PluginHostType previousHostType = AudioProcessor::getHostType();
};

TEST_F (UpdatePluginHostTypeTests, DeclaresHostDetectedFromReportedName)
{
    updatePluginHostType ("REAPER");
    EXPECT_TRUE (AudioProcessor::getHostType().isReaper());

    updatePluginHostType ("Bitwig Studio");
    EXPECT_TRUE (AudioProcessor::getHostType().isBitwigStudio());
}

//==============================================================================
// WrapperEditorHolder / WrapperHostMouseGestures

class WrapperEditorHolderTests : public ::testing::Test
{
protected:
    class TestEditor final : public AudioProcessorEditor
    {
    public:
        explicit TestEditor (bool resizable)
            : resizable (resizable)
        {
        }

        bool isResizable() const override { return resizable; }

        Size<int> getPreferredSize() const override { return { 400, 300 }; }

        AudioParameter::Ptr getParameterAt (Point<float> position) const override
        {
            lastQueriedPosition = position;
            return parameterUnderPointer;
        }

        AudioParameter::Ptr parameterUnderPointer;
        mutable Point<float> lastQueriedPosition;

    private:
        bool resizable = false;
    };

    std::unique_ptr<WrapperEditorHolder> makeHolder (bool resizable)
    {
        auto newEditor = std::make_unique<TestEditor> (resizable);
        editor = newEditor.get();
        return std::make_unique<WrapperEditorHolder> (std::move (newEditor));
    }

    bool send (WrapperEditorHolder& root, DesktopInputFilter::InputEventType type, Point<float> position = {})
    {
        return Desktop::getInstance()->filterMouseEvent (type, root, MouseEvent().withButtons (MouseEvent::leftButton).withPosition (position));
    }

    UtilitiesTestProcessor processor;
    TestEditor* editor = nullptr;
};

TEST_F (WrapperEditorHolderTests, AddsCornerOnlyForResizableEditors)
{
    EXPECT_EQ (2, makeHolder (true)->getNumChildComponents());
    EXPECT_EQ (1, makeHolder (false)->getNumChildComponents());
}

TEST_F (WrapperEditorHolderTests, EditorFillsHolder)
{
    auto holder = makeHolder (true);
    holder->setSize ({ 500.0f, 350.0f });

    EXPECT_EQ (Rectangle<float> (0.0f, 0.0f, 500.0f, 350.0f), editor->getBounds());
}

TEST_F (WrapperEditorHolderTests, HolderFollowsEditorResizingItself)
{
    auto holder = makeHolder (true);
    holder->setSize ({ 500.0f, 350.0f });

    editor->setSize ({ 320.0f, 240.0f });

    EXPECT_EQ (Size<float> (320.0f, 240.0f), holder->getSize());
}

TEST_F (WrapperEditorHolderTests, HostTakesPressWithItsDragAndRelease)
{
    auto holder = makeHolder (true);
    WrapperHostMouseGestures gestures (*holder, [] (const AudioParameter::Ptr&, const MouseEvent&)
    {
        return true;
    });

    EXPECT_TRUE (send (*holder, DesktopInputFilter::InputEventType::mouseDown));
    EXPECT_TRUE (send (*holder, DesktopInputFilter::InputEventType::mouseDrag));
    EXPECT_FALSE (send (*holder, DesktopInputFilter::InputEventType::mouseMove));
    EXPECT_TRUE (send (*holder, DesktopInputFilter::InputEventType::mouseUp));

    EXPECT_FALSE (send (*holder, DesktopInputFilter::InputEventType::mouseDrag));
    EXPECT_FALSE (send (*holder, DesktopInputFilter::InputEventType::mouseUp));
}

TEST_F (WrapperEditorHolderTests, EditorKeepsPressTheHostDeclines)
{
    auto holder = makeHolder (true);
    auto hostTakesIt = true;
    WrapperHostMouseGestures gestures (*holder, [&hostTakesIt] (const AudioParameter::Ptr&, const MouseEvent&)
    {
        return hostTakesIt;
    });

    // A press the host took whose release never arrived must not leak into the next one
    EXPECT_TRUE (send (*holder, DesktopInputFilter::InputEventType::mouseDown));

    hostTakesIt = false;
    EXPECT_FALSE (send (*holder, DesktopInputFilter::InputEventType::mouseDown));
    EXPECT_FALSE (send (*holder, DesktopInputFilter::InputEventType::mouseDrag));
    EXPECT_FALSE (send (*holder, DesktopInputFilter::InputEventType::mouseUp));
}

TEST_F (WrapperEditorHolderTests, HostIsOfferedTheParameterUnderThePointer)
{
    auto holder = makeHolder (true);
    editor->parameterUnderPointer = processor.getParameters()[1];

    AudioParameter::Ptr offered;
    WrapperHostMouseGestures gestures (*holder, [&offered] (const AudioParameter::Ptr& parameter, const MouseEvent&)
    {
        offered = parameter;
        return false;
    });

    send (*holder, DesktopInputFilter::InputEventType::mouseDown, { 30.0f, 40.0f });

    EXPECT_EQ (processor.getParameters()[1], offered);
    EXPECT_EQ (Point<float> (30.0f, 40.0f), editor->lastQueriedPosition);
}

TEST_F (WrapperEditorHolderTests, OtherWindowsAreNotOfferedToTheHost)
{
    auto holder = makeHolder (true);
    auto otherWindow = makeHolder (true);

    auto numOffers = 0;
    WrapperHostMouseGestures gestures (*holder, [&numOffers] (const AudioParameter::Ptr&, const MouseEvent&)
    {
        ++numOffers;
        return true;
    });

    EXPECT_FALSE (send (*otherWindow, DesktopInputFilter::InputEventType::mouseDown));
    EXPECT_EQ (0, numOffers);
}

//==============================================================================
// WrapperAutomationQueue

class WrapperAutomationQueueTests : public ::testing::Test
{
protected:
    using Applied = std::vector<std::pair<int, float>>;

    void SetUp() override { queue.prepare (3, 8); }

    int64 queueBatch (std::initializer_list<std::pair<int, float>> values)
    {
        for (const auto& value : values)
            queue.stage (value.first, value.second);

        return queue.queueStaged (apply);
    }

    Applied consume (int64 deliveredSequence)
    {
        applied.clear();
        queue.consume (deliveredSequence, apply);
        return applied;
    }

    WrapperAutomationQueue queue;
    Applied applied;
    std::function<void (int, float)> apply = [this] (int parameterIndex, float value)
    {
        applied.emplace_back (parameterIndex, value);
    };
};

TEST_F (WrapperAutomationQueueTests, QueuedValueWaitsForItsSequence)
{
    const auto sequence = queueBatch ({ { 0, 0.5f } });

    EXPECT_EQ (1, sequence);
    EXPECT_TRUE (applied.empty());
    EXPECT_TRUE (consume (sequence - 1).empty());
    EXPECT_EQ (Applied ({ { 0, 0.5f } }), consume (sequence));
    EXPECT_TRUE (consume (sequence).empty());
}

TEST_F (WrapperAutomationQueueTests, BatchesApplyInOrderUpToTheDeliveredSequence)
{
    queueBatch ({ { 0, 0.1f }, { 1, 0.2f } });
    const auto second = queueBatch ({ { 0, 0.3f } });
    const auto third = queueBatch ({ { 1, 0.4f } });

    EXPECT_EQ (Applied ({ { 0, 0.1f }, { 1, 0.2f }, { 0, 0.3f } }), consume (second));
    EXPECT_EQ (Applied ({ { 1, 0.4f } }), consume (third));
}

TEST_F (WrapperAutomationQueueTests, LastStagedValueOfAParameterWins)
{
    const auto sequence = queueBatch ({ { 0, 0.1f }, { 0, 0.9f } });

    EXPECT_EQ (Applied ({ { 0, 0.9f } }), consume (sequence));
}

TEST_F (WrapperAutomationQueueTests, NothingStagedKeepsTheSequence)
{
    const auto sequence = queueBatch ({ { 0, 0.5f } });

    EXPECT_EQ (sequence, queue.queueStaged (apply));
}

TEST_F (WrapperAutomationQueueTests, ImmediateChangeSupersedesQueuedAutomationOfItsParameter)
{
    const auto sequence = queueBatch ({ { 0, 0.1f }, { 1, 0.2f } });

    queue.stage (0, 0.7f);
    queue.applyStaged (apply);
    EXPECT_EQ (Applied ({ { 0, 0.7f } }), applied);

    EXPECT_EQ (Applied ({ { 1, 0.2f } }), consume (sequence));
}

TEST_F (WrapperAutomationQueueTests, AutomationQueuedAfterAnImmediateChangeStillLands)
{
    queue.stage (0, 0.7f);
    queue.applyStaged (apply);

    EXPECT_EQ (Applied ({ { 0, 0.2f } }), consume (queueBatch ({ { 0, 0.2f } })));
}

TEST_F (WrapperAutomationQueueTests, PendingValuesLandOnDemandOldestFirst)
{
    const auto sequence = queueBatch ({ { 0, 0.1f } });
    queue.stage (0, 0.2f);
    queue.stage (1, 0.3f);

    queue.applyPending (apply);
    EXPECT_EQ (Applied ({ { 0, 0.1f }, { 0, 0.2f }, { 1, 0.3f } }), applied);

    EXPECT_TRUE (consume (sequence).empty());
}

TEST_F (WrapperAutomationQueueTests, ValuesThatDoNotFitLandAtOnce)
{
    queue.prepare (3, 2);

    const auto sequence = queueBatch ({ { 0, 0.1f }, { 1, 0.2f }, { 2, 0.3f } });
    EXPECT_EQ (Applied ({ { 2, 0.3f } }), applied);

    EXPECT_EQ (Applied ({ { 0, 0.1f }, { 1, 0.2f } }), consume (sequence));
}

TEST_F (WrapperAutomationQueueTests, StallsOnceNothingIsConsumedForTheStallTime)
{
    EXPECT_FALSE (queue.hasStalled (0));
    EXPECT_FALSE (queue.hasStalled (5000));

    const auto first = queueBatch ({ { 0, 0.1f } });
    queueBatch ({ { 0, 0.2f } });

    EXPECT_FALSE (queue.hasStalled (6000));
    EXPECT_FALSE (queue.hasStalled (6999));

    // The audio thread making progress restarts the wait
    consume (first);
    EXPECT_FALSE (queue.hasStalled (7000));
    EXPECT_FALSE (queue.hasStalled (7999));
    EXPECT_TRUE (queue.hasStalled (8000));

    queue.applyPending (apply);
    EXPECT_FALSE (queue.hasStalled (20000));
}

TEST_F (WrapperAutomationQueueTests, StagedValuesNeverQueuedAlsoStall)
{
    queue.stage (0, 0.5f);

    EXPECT_FALSE (queue.hasStalled (100));
    EXPECT_TRUE (queue.hasStalled (1100));
}
