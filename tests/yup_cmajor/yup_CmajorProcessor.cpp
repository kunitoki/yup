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

#include <yup_cmajor/yup_cmajor.h>

#include <gtest/gtest.h>

#include <cstring>
#include <set>
#include <vector>

// Generated from patch/CmajorTestPatch.cmajorpatch, which tells how
#include "patch/CmajorTestPatch.h"

using namespace yup;

//==============================================================================
class CmajorProcessorTests : public ::testing::Test
{
protected:
    // The patch renders 64 frames at once: a block takes it four times
    static constexpr int blockSize = 256;

    // Without bus views, the buses share a flat buffer: `in` then `sidechain`, `out` then `frames`
    static constexpr int numChannels = 3;
    static constexpr int framesChannel = 2;

    struct TestPlayHead final : AudioPlayHead
    {
        std::optional<PositionInfo> getPosition() const override
        {
            PositionInfo position;
            position.setBpm (96.0);
            position.setTimeSignature (TimeSignature { 3, 4 });
            position.setPpqPosition (12.5);
            position.setIsPlaying (true);
            return position;
        }
    };

    void SetUp() override
    {
        processor = std::make_unique<CmajorProcessor> (CmajorProgram::fromGenerated<CmajorTestPatch>());
        processor->prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));
    }

    void fillInput (float left, float right, float sidechain)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            audio.setSample (0, sample, left);
            audio.setSample (1, sample, right);
            audio.setSample (2, sample, sidechain);
        }
    }

    void process (AudioPlayHead* playHead = nullptr)
    {
        AudioProcessContext<float> context { audio, midi, params, playHead };
        processor->processBlock (context);
    }

    AudioParameter::Ptr getParameter (const char* parameterID) const
    {
        return processor->getParameterByID (parameterID);
    }

    std::unique_ptr<CmajorProcessor> processor;
    AudioBuffer<float> audio { numChannels, blockSize };
    MidiBuffer midi;
    ParameterChangeBuffer params;
};

//==============================================================================
TEST_F (CmajorProcessorTests, DeclaresBusesForStreamsAndMidi)
{
    const auto& layout = processor->getBusLayout();

    EXPECT_EQ (String ("CmajorTestPatch"), processor->getName());

    EXPECT_EQ (2, layout.getNumAudioBuses (true));
    EXPECT_EQ (2, layout.getAudioBusNumChannels (0, true));
    EXPECT_EQ (AudioBus::Role::Main, layout.getAudioBusRole (0, true));
    EXPECT_EQ (1, layout.getAudioBusNumChannels (1, true));
    EXPECT_EQ (AudioBus::Role::Auxiliary, layout.getAudioBusRole (1, true));

    EXPECT_EQ (2, layout.getNumAudioBuses (false));
    EXPECT_EQ (2, layout.getAudioBusNumChannels (0, false));
    EXPECT_EQ (1, layout.getAudioBusNumChannels (1, false));

    EXPECT_TRUE (processor->acceptsMidi());
    EXPECT_TRUE (processor->producesMidi());
}

TEST_F (CmajorProcessorTests, BuildsParametersFromAnnotations)
{
    const auto gain = getParameter ("gain");
    ASSERT_TRUE (gain != nullptr);
    EXPECT_EQ (String ("Gain"), gain->getName());
    EXPECT_FLOAT_EQ (0.0f, gain->getMinimumValue());
    EXPECT_FLOAT_EQ (2.0f, gain->getMaximumValue());
    EXPECT_FLOAT_EQ (1.0f, gain->getDefaultValue());
    EXPECT_EQ (String ("Main"), gain->getModulePath());
    EXPECT_EQ (AudioParameter::ParameterUnit::Custom, gain->getUnit());
    EXPECT_EQ (String ("x"), gain->getUnitName());
    EXPECT_TRUE (gain->isAutomatable());
    EXPECT_FALSE (gain->isStepped());

    const auto cutoff = getParameter ("cutoff");
    ASSERT_TRUE (cutoff != nullptr);
    EXPECT_EQ (AudioParameter::ParameterUnit::Hertz, cutoff->getUnit());
    EXPECT_NEAR (1000.0f, cutoff->convertToDenormalizedValue (0.5f), 1.0f);
    EXPECT_EQ (String ("440.00 Hz"), cutoff->toString());

    const auto mute = getParameter ("mute");
    ASSERT_TRUE (mute != nullptr);
    EXPECT_EQ (1, mute->getNumSteps());
    EXPECT_EQ (String ("Off"), mute->toString());
    EXPECT_FLOAT_EQ (1.0f, mute->convertFromString ("on"));

    const auto mode = getParameter ("mode");
    ASSERT_TRUE (mode != nullptr);
    EXPECT_TRUE (mode->isEnum());
    EXPECT_EQ (2, mode->getNumSteps());
    EXPECT_FALSE (mode->isAutomatable());
    EXPECT_EQ (String ("Half"), mode->convertToString (1.0f));
    EXPECT_FLOAT_EQ (2.0f, mode->convertFromString ("double"));

    const auto offset = getParameter ("offset");
    ASSERT_TRUE (offset != nullptr);
    EXPECT_EQ (String ("+0.5"), offset->convertToString (0.5f));
    EXPECT_EQ (String ("-0.25"), offset->convertToString (-0.25f));
}

TEST_F (CmajorProcessorTests, HostParameterIDsAreHashedFromEndpointIDs)
{
    std::set<uint32> hostParameterIDs;

    for (const auto& parameter : processor->getParameters())
    {
        EXPECT_TRUE (parameter->hasExplicitHostParameterID());
        hostParameterIDs.insert (parameter->getHostParameterID());
    }

    EXPECT_EQ (processor->getParameters().size(), hostParameterIDs.size());

    // Hosts store these: they must never change for an endpoint
    EXPECT_EQ (458499838u, getParameter ("gain")->getHostParameterID());
    EXPECT_EQ (330216824u, getParameter ("tempo")->getHostParameterID());
}

//==============================================================================
TEST_F (CmajorProcessorTests, RendersAudioWithTheParameterValues)
{
    fillInput (0.25f, -0.5f, 0.125f);
    process();

    EXPECT_FLOAT_EQ (0.375f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (-0.375f, audio.getSample (1, 0));
    EXPECT_FLOAT_EQ (0.375f, audio.getSample (0, blockSize - 1));

    // A value, an enumerated value and an event
    getParameter ("gain")->setValue (2.0f);
    getParameter ("mode")->setValue (1.0f);
    getParameter ("offset")->setValue (0.25f);

    fillInput (0.25f, -0.5f, 0.125f);
    process();

    EXPECT_FLOAT_EQ (0.625f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (-0.125f, audio.getSample (1, 0));
    EXPECT_FLOAT_EQ (0.625f, audio.getSample (0, blockSize - 1));

    getParameter ("mute")->setValue (1.0f);

    fillInput (0.25f, -0.5f, 0.125f);
    process();

    EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.0f, audio.getSample (1, blockSize - 1));
}

TEST_F (CmajorProcessorTests, RendersBlocksLongerThanThePatchAllows)
{
    for (int block = 0; block < 2; ++block)
    {
        fillInput (0.0f, 0.0f, 0.0f);
        process();

        // The patch counts its frames on a float64 stream
        for (int sample = 0; sample < blockSize; ++sample)
            ASSERT_FLOAT_EQ (static_cast<float> (block * blockSize + sample), audio.getSample (framesChannel, sample));
    }
}

TEST_F (CmajorProcessorTests, ReadsAndWritesBusViewsWhenTheHostGivesThem)
{
    std::vector<float> inLeft (blockSize, 0.25f), inRight (blockSize, -0.5f), sidechain (blockSize, 0.125f);
    std::vector<float> outLeft (blockSize, 9.0f), outRight (blockSize, 9.0f), frames (blockSize, 9.0f);

    const float* mainInput[] = { inLeft.data(), inRight.data() };
    const float* auxiliaryInput[] = { sidechain.data() };
    float* mainOutput[] = { outLeft.data(), outRight.data() };
    float* auxiliaryOutput[] = { frames.data() };
    float* outputs[] = { outLeft.data(), outRight.data(), frames.data() };

    AudioBusBufferView<const float> inputViews[] = {
        { mainInput, 2, AudioBus::Role::Main },
        { auxiliaryInput, 1, AudioBus::Role::Auxiliary }
    };

    AudioBusBufferView<float> outputViews[] = {
        { mainOutput, 2, AudioBus::Role::Main },
        { auxiliaryOutput, 1, AudioBus::Role::Auxiliary }
    };

    AudioBuffer<float> flatOutputs (outputs, 3, 0, blockSize);
    AudioProcessContext<float> context { flatOutputs, midi, params, nullptr, { inputViews, 2 }, { outputViews, 2 } };
    processor->processBlock (context);

    EXPECT_FLOAT_EQ (0.375f, outLeft[0]);
    EXPECT_FLOAT_EQ (-0.375f, outRight[blockSize - 1]);
    EXPECT_FLOAT_EQ (static_cast<float> (blockSize - 1), frames[blockSize - 1]);
}

TEST_F (CmajorProcessorTests, RendersSilenceAboveTheSampleRateOfThePatch)
{
    processor->prepareToPlay (AudioSpec (384000.0f, blockSize, numChannels));

    fillInput (0.25f, -0.5f, 0.125f);
    process();

    for (int channel = 0; channel < numChannels; ++channel)
        EXPECT_FLOAT_EQ (0.0f, audio.getSample (channel, blockSize - 1));
}

TEST_F (CmajorProcessorTests, FlushStartsThePatchAgainWithItsParameters)
{
    getParameter ("gain")->setValue (2.0f);

    fillInput (0.25f, 0.25f, 0.0f);
    process();

    processor->flush();

    fillInput (0.25f, 0.25f, 0.0f);
    process();

    EXPECT_FLOAT_EQ (0.5f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.0f, audio.getSample (framesChannel, 0));
}

//==============================================================================
TEST_F (CmajorProcessorTests, KeepsMidiSampleAccurate)
{
    midi.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 37);
    midi.addEvent (MidiMessage::noteOff (1, 60), 200);

    fillInput (0.0f, 0.0f, 0.0f);
    process();

    // The patch echoes what it receives
    ASSERT_EQ (2, midi.getNumEvents());

    auto event = midi.begin();
    EXPECT_EQ (37, (*event).samplePosition);
    EXPECT_TRUE ((*event).getMessage().isNoteOn());
    EXPECT_EQ (60, (*event).getMessage().getNoteNumber());

    ++event;
    EXPECT_EQ (200, (*event).samplePosition);
    EXPECT_TRUE ((*event).getMessage().isNoteOff());

    // Splitting the block at the events loses no frame
    EXPECT_FLOAT_EQ (static_cast<float> (blockSize - 1), audio.getSample (framesChannel, blockSize - 1));
}

TEST_F (CmajorProcessorTests, ShowsScalarOutputsAsMeters)
{
    const auto tempo = getParameter ("tempo");
    ASSERT_TRUE (tempo != nullptr);
    EXPECT_EQ (String ("Tempo"), tempo->getName());
    EXPECT_TRUE (tempo->isMeter());
    EXPECT_TRUE (tempo->isReadOnly());
    EXPECT_FLOAT_EQ (300.0f, tempo->getMaximumValue());

    TestPlayHead playHead;
    midi.addEvent (MidiMessage::noteOn (1, 72, static_cast<uint8> (100)), 0);

    fillInput (0.0f, 0.0f, 0.0f);
    process (&playHead);

    // Output values, of three types, and output events: all follow the play head or the notes
    EXPECT_FLOAT_EQ (96.0f, tempo->getValue());
    EXPECT_FLOAT_EQ (3.0f, getParameter ("numerator")->getValue());
    EXPECT_FLOAT_EQ (12.5f, getParameter ("quarterNote")->getValue());
    EXPECT_FLOAT_EQ (1.0f, getParameter ("playing")->getValue());
    EXPECT_FLOAT_EQ (72.0f, getParameter ("note")->getValue());
}

TEST_F (CmajorProcessorTests, QueuesTheOtherOutputEvents)
{
    struct Received
    {
        String endpointID;
        uint32 type = 0;
        std::vector<uint8> data;
    };

    std::vector<Received> received;
    const auto receive = [&received] (const String& endpointID, uint32 typeIndex, const void* data, size_t size)
    {
        const auto* bytes = static_cast<const uint8*> (data);
        received.push_back ({ endpointID, typeIndex, std::vector<uint8> (bytes, bytes + size) });
    };

    midi.addEvent (MidiMessage::noteOn (1, 64, static_cast<uint8> (127)), 0);

    fillInput (0.0f, 0.0f, 0.0f);
    process();
    processor->dispatchOutputEvents (receive);

    // The `pair` endpoint carries two types: the velocity as a float, then the status as an int32
    ASSERT_EQ (2u, received.size());
    EXPECT_EQ (String ("pair"), received[0].endpointID);
    EXPECT_EQ (0u, received[0].type);
    EXPECT_EQ (1u, received[1].type);
    ASSERT_EQ (sizeof (float), received[0].data.size());
    ASSERT_EQ (sizeof (int32), received[1].data.size());

    float velocity = 0.0f;
    std::memcpy (&velocity, received[0].data.data(), sizeof (velocity));
    EXPECT_FLOAT_EQ (1.0f, velocity);

    int32 status = 0;
    std::memcpy (&status, received[1].data.data(), sizeof (status));
    EXPECT_EQ (0x90, status);

    received.clear();
    processor->dispatchOutputEvents (receive);
    EXPECT_TRUE (received.empty());
}

//==============================================================================
TEST_F (CmajorProcessorTests, SavesAndRestoresParametersButNotMeters)
{
    getParameter ("gain")->setValue (1.5f);
    getParameter ("mode")->setValue (2.0f);

    DataTree state;
    ASSERT_TRUE (processor->saveStateIntoDataTree (state).wasOk());
    EXPECT_TRUE (state.hasProperty ("gain"));
    EXPECT_FALSE (state.hasProperty ("tempo"));

    CmajorProcessor restored (CmajorProgram::fromGenerated<CmajorTestPatch>());
    ASSERT_TRUE (restored.loadStateFromDataTree (state).wasOk());
    EXPECT_FLOAT_EQ (1.5f, restored.getParameterByID ("gain")->getValue());
    EXPECT_FLOAT_EQ (2.0f, restored.getParameterByID ("mode")->getValue());
}
