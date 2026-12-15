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

#include <yup_dsp_jit/yup_dsp_jit.h>

#include <gtest/gtest.h>

#include <set>

// Generated from patch/YdspTestPatch.ydsp when building, by tests/CMakeLists.txt
#if YUP_MODULE_AVAILABLE_yup_audio_processors && __has_include("YdspTestPatch.h")
#include "YdspTestPatch.h"
#include "YdspTransportPatch.h"

using namespace yup;

//==============================================================================
class YdspProcessorTests : public ::testing::Test
{
protected:
    static constexpr int blockSize = 256;
    static constexpr int numChannels = 2;

    void SetUp() override
    {
        processor = std::make_unique<YdspProcessor> (YdspPatch::fromGenerated<YdspTestPatch>(), "TestPatch");
        processor->prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));
    }

    void fillInput (float left, float right)
    {
        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
        {
            audio.setSample (0, sample, left);
            audio.setSample (1, sample, right);
        }
    }

    void process()
    {
        AudioProcessContext<float> context { audio, midi, params, nullptr };
        processor->processBlock (context);
    }

    AudioParameter::Ptr getParameter (const char* parameterID) const
    {
        return processor->getParameterByID (parameterID);
    }

    std::unique_ptr<YdspProcessor> processor;
    AudioBuffer<float> audio { numChannels, blockSize };
    MidiBuffer midi;
    ParameterChangeBuffer params;
};

//==============================================================================
TEST_F (YdspProcessorTests, SamplesPlayHeadOnceAcrossGeneratedKernelChunksAndEvents)
{
    struct PlayHead final : AudioPlayHead
    {
        std::optional<PositionInfo> getPosition() const override
        {
            ++reads;
            return position;
        }

        mutable int reads = 0;
        std::optional<PositionInfo> position;
    } playHead;

    YdspProcessor patch (YdspPatch::fromGenerated<YdspTransportPatch>(), "Transport");
    patch.prepareToPlay (AudioSpec (1024.0f, 64, 6));
    AudioBuffer<float> block (6, 149);
    AudioProcessContext<float> context { block, midi, params, &playHead };
    playHead.position.emplace();
    playHead.position->setBpm (120.0);
    playHead.position->setIsPlaying (true);
    playHead.position->setIsRecording (true);
    playHead.position->setIsLooping (true);
    playHead.position->setLoopPoints (AudioPlayHead::LoopPoints { 0.25, 1.5 });
    playHead.position->setPpqPosition (1.375);
    playHead.position->setPpqPositionOfLastBarStart (0.0);
    playHead.position->setBarCount (12);
    playHead.position->setTimeSignature (AudioPlayHead::TimeSignature { 3, 8 });
    playHead.position->setTimeInSamples (1000);
    midi.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 71);
    patch.processBlock (context);
    EXPECT_EQ (1, playHead.reads);
    for (int i = 0; i < block.getNumSamples(); ++i)
    {
        EXPECT_FLOAT_EQ (i < 71 ? 120.0f : 240.0f, block.getSample (0, i));
        EXPECT_FLOAT_EQ (1.375f + static_cast<float> (i) / 512.0f, block.getSample (1, i));
        EXPECT_FLOAT_EQ (i < 64 ? 0.0f : 1.5f, block.getSample (2, i));
        EXPECT_FLOAT_EQ (static_cast<float> (i < 71 ? 1000 + i : i - 71), block.getSample (3, i));
        EXPECT_FLOAT_EQ (1.25f, block.getSample (4, i));
        EXPECT_FLOAT_EQ (i < 64 ? 12.0f : 13.0f, block.getSample (5, i));
    }

    playHead.position->setBpm (std::nullopt);
    playHead.position->setIsPlaying (false);
    playHead.position->setIsRecording (false);
    playHead.position->setPpqPosition (0.25);
    playHead.position->setBarCount (3);
    playHead.position->setTimeInSamples (50);
    patch.processBlock (context);
    EXPECT_FLOAT_EQ (0.25f, block.getSample (1, 148));
    EXPECT_FLOAT_EQ (-1021.0f, block.getSample (3, 148));
    EXPECT_FLOAT_EQ (-1.25f, block.getSample (4, 148));
    EXPECT_FLOAT_EQ (3.0f, block.getSample (5, 148));
    playHead.position.reset();
    patch.processBlock (context);
    EXPECT_FLOAT_EQ (0.0f, block.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.0f, block.getSample (1, 148));
    EXPECT_FLOAT_EQ (0.0f, block.getSample (4, 148));
    EXPECT_FLOAT_EQ (-1.0f, block.getSample (5, 148));
    EXPECT_EQ (3, playHead.reads);
}

TEST_F (YdspProcessorTests, DeclaresABusForStreamsAndMidi)
{
    const auto& layout = processor->getBusLayout();

    EXPECT_EQ (String ("TestPatch"), processor->getName());
    EXPECT_TRUE (processor->getGraph() != nullptr);

    EXPECT_EQ (1, layout.getNumAudioBuses (true));
    EXPECT_EQ (2, layout.getAudioBusNumChannels (0, true));
    EXPECT_EQ (AudioBus::Role::Main, layout.getAudioBusRole (0, true));

    EXPECT_EQ (1, layout.getNumAudioBuses (false));
    EXPECT_EQ (2, layout.getAudioBusNumChannels (0, false));

    EXPECT_TRUE (processor->acceptsMidi());
    EXPECT_TRUE (processor->producesMidi());
}

TEST_F (YdspProcessorTests, BuildsParametersFromAnnotations)
{
    const auto gain = getParameter ("gain");
    ASSERT_TRUE (gain != nullptr);
    EXPECT_EQ (String ("Gain"), gain->getName());
    EXPECT_FLOAT_EQ (0.0f, gain->getMinimumValue());
    EXPECT_FLOAT_EQ (2.0f, gain->getMaximumValue());
    EXPECT_FLOAT_EQ (0.5f, gain->getDefaultValue());
    EXPECT_EQ (String ("x"), gain->getUnitName());
    EXPECT_TRUE (gain->getModulePath().isEmpty());
    EXPECT_TRUE (gain->isAutomatable());
    EXPECT_FALSE (gain->isStepped());
    EXPECT_EQ (String ("0.50 x"), gain->toString());

    // The parameter of the graph stands for those of the nodes it drives
    EXPECT_TRUE (getParameter ("left.gain") == nullptr);

    const auto mode = getParameter ("left.mode");
    ASSERT_TRUE (mode != nullptr);
    EXPECT_EQ (String ("Mode"), mode->getName());
    EXPECT_EQ (String ("left"), mode->getModulePath());
    EXPECT_TRUE (mode->isEnum());
    EXPECT_EQ (2, mode->getNumSteps());
    EXPECT_EQ (String ("Half"), mode->toString());
    EXPECT_EQ (String ("Full"), mode->convertToString (2.0f));
    EXPECT_FLOAT_EQ (0.0f, mode->convertFromString ("mute"));

    EXPECT_TRUE (getParameter ("right.mode") != nullptr);
}

TEST_F (YdspProcessorTests, HostParameterIDsAreHashedFromParameterIDs)
{
    std::set<uint32> hostParameterIDs;

    for (const auto& parameter : processor->getParameters())
    {
        EXPECT_TRUE (parameter->hasExplicitHostParameterID());
        hostParameterIDs.insert (parameter->getHostParameterID());
    }

    EXPECT_EQ (processor->getParameters().size(), hostParameterIDs.size());

    // Hosts store these: they must never change for a parameter
    EXPECT_EQ (458499838u, getParameter ("gain")->getHostParameterID());
}

//==============================================================================
TEST_F (YdspProcessorTests, RendersAudioWithTheParameterValues)
{
    fillInput (0.25f, -0.5f);
    process();

    EXPECT_FLOAT_EQ (0.125f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (-0.25f, audio.getSample (1, 0));
    EXPECT_FLOAT_EQ (0.125f, audio.getSample (0, blockSize - 1));

    getParameter ("gain")->setValue (2.0f);
    getParameter ("right.mode")->setValue (2.0f);

    fillInput (0.25f, -0.5f);
    process();

    EXPECT_FLOAT_EQ (0.5f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (-2.0f, audio.getSample (1, 0));
    EXPECT_FLOAT_EQ (0.5f, audio.getSample (0, blockSize - 1));

    getParameter ("left.mode")->setValue (0.0f);

    fillInput (0.25f, -0.5f);
    process();

    EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (-2.0f, audio.getSample (1, blockSize - 1));
}

TEST_F (YdspProcessorTests, RendersBlocksLongerThanTheOnePreparedFor)
{
    processor->prepareToPlay (AudioSpec (48000.0f, 100, numChannels));

    midi.addEvent (MidiMessage::noteOn (1, 60, 0.5f), 230);

    fillInput (0.5f, 0.5f);
    process();

    // Three chunks: every sample is rendered, and the note is in the third
    for (int sample = 0; sample < 230; ++sample)
        ASSERT_FLOAT_EQ (0.25f, audio.getSample (0, sample)) << sample;

    EXPECT_LT (audio.getSample (0, 230), 0.2f);
    EXPECT_FLOAT_EQ (0.25f, audio.getSample (1, blockSize - 1));

    ASSERT_EQ (1, midi.getNumEvents());
    EXPECT_EQ (230, (*midi.begin()).samplePosition);
}

TEST_F (YdspProcessorTests, ReadsAndWritesBusViewsWhenTheHostGivesThem)
{
    std::vector<float> inLeft (blockSize, 0.25f), inRight (blockSize, -0.5f);
    std::vector<float> outLeft (blockSize, 9.0f), outRight (blockSize, 9.0f);

    const float* input[] = { inLeft.data(), inRight.data() };
    float* output[] = { outLeft.data(), outRight.data() };

    AudioBusBufferView<const float> inputViews[] = { { input, 2, AudioBus::Role::Main } };
    AudioBusBufferView<float> outputViews[] = { { output, 2, AudioBus::Role::Main } };

    AudioBuffer<float> flatOutputs (output, 2, 0, blockSize);
    AudioProcessContext<float> context { flatOutputs, midi, params, nullptr, { inputViews, 1 }, { outputViews, 1 } };
    processor->processBlock (context);

    EXPECT_FLOAT_EQ (0.125f, outLeft[0]);
    EXPECT_FLOAT_EQ (-0.25f, outRight[blockSize - 1]);
    EXPECT_FLOAT_EQ (0.25f, inLeft[0]);
}

TEST_F (YdspProcessorTests, FlushStartsThePatchAgainWithItsParameters)
{
    getParameter ("gain")->setValue (2.0f);
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.5f), 0);

    fillInput (0.25f, 0.25f);
    process();
    EXPECT_LT (audio.getSample (0, blockSize - 1), 0.4f);

    processor->flush();
    midi.clear();

    fillInput (0.25f, 0.25f);
    process();

    EXPECT_FLOAT_EQ (0.5f, audio.getSample (0, 0));
}

//==============================================================================
TEST_F (YdspProcessorTests, KeepsMidiSampleAccurate)
{
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.5f), 37);

    fillInput (0.5f, 0.5f);
    process();

    // The patch sends the note on an octave above, where it received it
    ASSERT_EQ (1, midi.getNumEvents());

    const auto event = *midi.begin();
    EXPECT_EQ (37, event.samplePosition);
    EXPECT_TRUE (event.getMessage().isNoteOn());
    EXPECT_EQ (72, event.getMessage().getNoteNumber());

    // And scales the left channel by its velocity from there
    EXPECT_FLOAT_EQ (0.25f, audio.getSample (0, 36));
    EXPECT_NEAR (0.125f, audio.getSample (0, 37), 0.005f);
    EXPECT_FLOAT_EQ (0.25f, audio.getSample (1, blockSize - 1));
}

TEST_F (YdspProcessorTests, ShowsOutputParametersAsMeters)
{
    const auto level = getParameter ("level");
    ASSERT_TRUE (level != nullptr);
    EXPECT_TRUE (level->isMeter());
    EXPECT_TRUE (level->isReadOnly());
    EXPECT_TRUE (getParameter ("right.level") != nullptr);

    getParameter ("gain")->setValue (1.5f);

    fillInput (0.0f, 0.0f);
    process();

    EXPECT_FLOAT_EQ (0.75f, level->getValue());
    EXPECT_FLOAT_EQ (0.75f, getParameter ("right.level")->getValue());
}

TEST_F (YdspProcessorTests, SavesAndRestoresParametersButNotMeters)
{
    getParameter ("gain")->setValue (1.5f);
    getParameter ("left.mode")->setValue (2.0f);

    DataTree state;
    ASSERT_TRUE (processor->saveStateIntoDataTree (state).wasOk());
    EXPECT_TRUE (state.hasProperty ("gain"));
    EXPECT_FALSE (state.hasProperty ("level"));

    YdspProcessor restored (YdspPatch::fromGenerated<YdspTestPatch>());
    ASSERT_TRUE (restored.loadStateFromDataTree (state).wasOk());
    EXPECT_FLOAT_EQ (1.5f, restored.getParameterByID ("gain")->getValue());
    EXPECT_FLOAT_EQ (2.0f, restored.getParameterByID ("left.mode")->getValue());
}

TEST_F (YdspProcessorTests, RendersSilenceForAPatchWithoutItsKernels)
{
    auto patch = YdspPatch::fromGenerated<YdspTestPatch>();
    patch.kernels.clear();

    YdspProcessor broken (patch);
    EXPECT_TRUE (broken.getGraph() == nullptr);
    EXPECT_TRUE (broken.getParameters().empty());

    broken.prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));

    fillInput (0.25f, 0.25f);
    AudioProcessContext<float> context { audio, midi, params, nullptr };
    broken.processBlock (context);

    EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.0f, audio.getSample (1, blockSize - 1));
}

#endif
