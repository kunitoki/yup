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
#include "yup_YdspAllocationCounter.h"
#include "YdspTestPatch.h"
#include "YdspSamplerPatch.h"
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
TEST_F (YdspProcessorTests, GeneratedSamplerUsesBoundAudioAcrossChunksAndRateChanges)
{
    YdspProcessor patch (YdspPatch::fromGenerated<YdspSamplerPatch>(), "Sampler");
    {
        const float left[] { 1, 2, 3 };
        const float right[] { -1, -2, -3 };
        const float* channels[] { left, right };
        ASSERT_TRUE (patch.bindSample (0, channels, 3, 24000.0).wasOk());
    }

    AudioBuffer<float> block (2, 7);
    AudioProcessContext<float> context { block, midi, params, nullptr };
    for (const auto rate : { 48000.0f, 24000.0f })
    {
        patch.prepareToPlay (AudioSpec (rate, 2, 2));
        patch.processBlock (context);
        constexpr float expected[] { 1, 1.5f, 2, 2.5f, 3, 1.5f, 0 };
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            const int frame = rate == 48000.0f ? i : i * 2;
            const auto value = frame < 6 ? expected[frame] : 0.0f;
            EXPECT_FLOAT_EQ (value, block.getSample (0, i));
            EXPECT_FLOAT_EQ (-value, block.getSample (1, i));
        }
        patch.releaseResources();
    }

    AudioBuffer<float> mono (1, 1);
    mono.setSample (0, 0, 0.75f);
    ASSERT_TRUE (patch.bindSample (mono, 48000.0).wasOk());
    patch.prepareToPlay (AudioSpec (48000.0f, 2, 2));
    patch.processBlock (context);
    EXPECT_FLOAT_EQ (0.75f, block.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.75f, block.getSample (1, 0));
}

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

TEST_F (YdspProcessorTests, RebasesTransportChangesAndEventsAcrossChunks)
{
    YdspProcessor patch (YdspPatch::fromGenerated<YdspTransportPatch>(), "Transport");
    patch.prepareToPlay (AudioSpec (1024.0f, 4, 6));
    AudioBuffer<float> block (6, 11);
    AudioProcessContext<float> context { block, midi, params, nullptr };
    AudioPlayHead::PositionInfo start, seek;
    start.setIsPlaying (true);
    start.setTimeInSamples (200);
    seek.setIsPlaying (true);
    seek.setTimeInSamples (30);
    seek.setBpm (60.0);
    seek.setPpqPosition (2.0);
    YdspTransportChange changes[] { { 1, &start }, { 4, &seek }, { 11, &start } };
    midi.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 4);
    patch.processBlock (context, changes);
    EXPECT_TRUE (midi.isEmpty());
    EXPECT_FLOAT_EQ (0.0f, block.getSample (0, 2));
    changes[2].sampleOffset = 10;
    midi.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 4);
    patch.processBlock (context, changes);
    EXPECT_FLOAT_EQ (-120.0f, block.getSample (0, 0));
    EXPECT_FLOAT_EQ (202.0f, block.getSample (3, 3));
    EXPECT_FLOAT_EQ (120.0f, block.getSample (0, 4));
    EXPECT_FLOAT_EQ (0.0f, block.getSample (3, 4));
    EXPECT_FLOAT_EQ (5.0f, block.getSample (3, 9));
    EXPECT_FLOAT_EQ (2.0f + 5.0f / 1024, block.getSample (1, 9));
    EXPECT_FLOAT_EQ (170.0f, block.getSample (3, 10));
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

TEST_F (YdspProcessorTests, PreservesMidiOrderAndHostStorageAcrossChunks)
{
    processor->prepareToPlay (AudioSpec (48000.0f, 63, numChannels));
    midi.ensureSize (8192);
    const auto* storage = midi.data.begin();
    std::array<uint8, 4096> payload {};
    midi.addEvent (MidiMessage::createSysExMessage (payload.data(), static_cast<int> (payload.size())), 63);
    const int offsets[] { 0, 62, 63, 63, 189, 255 };
    int pitch = 48;
    for (const auto offset : offsets)
        midi.addEvent (MidiMessage::noteOn (1, pitch++, 0.5f), offset);

    fillInput (0.5f, 0.5f);
#if YUP_ENABLE_ALLOCATION_HOOKS
    test::YdspAllocationCounter allocations;
    allocations.start();
#endif
    process();
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif

    EXPECT_EQ (1u, processor->getGraph()->getDroppedEventCount());
    EXPECT_EQ (storage, midi.data.begin());
    ASSERT_EQ (std::size (offsets), static_cast<size_t> (midi.getNumEvents()));
    size_t index = 0;
    for (const auto event : midi)
    {
        EXPECT_EQ (offsets[index], event.samplePosition);
        EXPECT_EQ (60 + static_cast<int> (index), event.getMessage().getNoteNumber());
        ++index;
    }

    midi.clear();
    process();
    EXPECT_TRUE (midi.isEmpty());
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

#if YUP_DSP_JIT_ENABLE_COMPILER
TEST_F (YdspProcessorTests, ReloadCarriesMarkedStateAcrossDifferentChunkSizes)
{
    YdspCompiler compiler;
    const String source = R"YDSP(
        processor Counter {
            output stream out;
            state int count [[ role: persistent ]];
            process { out = float (count); count += 1; }
        }
        graph G { node c = Counter; output c.out; }
    )YDSP";
    auto first = compiler.compile (source);
    auto second = compiler.compile (source.replace ("count += 1", "count += 2"));
    ASSERT_TRUE (first.wasOk());
    ASSERT_TRUE (second.wasOk());
    YdspProcessor previous (std::move (first).getValue());
    YdspProcessor replacement (std::move (second).getValue());
    previous.prepareToPlay (AudioSpec (48000.0f, 64, numChannels));
    AudioProcessContext<float> context { audio, midi, params, nullptr };
    previous.processBlock (context);
    EXPECT_FALSE (replacement.transferPersistentStateFrom (previous));
    replacement.prepareToPlay (AudioSpec (48000.0f, 31, numChannels));
    ASSERT_TRUE (replacement.transferPersistentStateFrom (previous));
    replacement.processBlock (context);
    for (int i = 0; i < blockSize; ++i)
        EXPECT_EQ (blockSize + 2 * i, audio.getSample (0, i));
}

TEST_F (YdspProcessorTests, MeterHostIDWrapsWhenItCollidesWithAnInput)
{
    // Both names hash to maximumHostParameterID.
    YdspCompiler compiler;
    auto graph = compiler.compile (R"YDSP(
        processor P {
            input parameter float gaintXtdCv = 0.5;
            output parameter float levelrn2aav;
            output stream out;
            process { out = gaintXtdCv; levelrn2aav = gaintXtdCv; }
        }
        graph G { node n = P; input n.gaintXtdCv; output n.levelrn2aav; output n.out; }
    )YDSP");
    ASSERT_TRUE (graph.wasOk()) << graph.getErrorMessage();
    processor = std::make_unique<YdspProcessor> (std::move (graph).getValue());

    const auto gain = getParameter ("gaintXtdCv");
    const auto meter = getParameter ("levelrn2aav");
    ASSERT_TRUE (gain != nullptr);
    ASSERT_TRUE (meter != nullptr);
    EXPECT_EQ (AudioParameter::maximumHostParameterID, gain->getHostParameterID());
    EXPECT_EQ (0u, meter->getHostParameterID());
}

TEST_F (YdspProcessorTests, ShowsIntegerAndBooleanMeters)
{
    YdspCompiler compiler;
    auto graph = compiler.compile (R"YDSP(
        processor P {
            output parameter int32 count, below;
            output parameter bool active;
            output stream out;
            process { count = 1; below = -7; active = true; out = 0.0; }
        }
        graph G { node n = P; output n.count; output n.below; output n.active; output n.out; }
    )YDSP");
    ASSERT_TRUE (graph.wasOk()) << graph.getErrorMessage();
    processor = std::make_unique<YdspProcessor> (std::move (graph).getValue());
    processor->prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));
    process();

    EXPECT_FLOAT_EQ (1.0f, getParameter ("count")->getValue());
    EXPECT_FLOAT_EQ (1.0f, getParameter ("active")->getValue());

    // The host parameter of a meter goes from 0 to 1, the graph gives the value itself
    EXPECT_EQ (-7, processor->getGraph()->getIntOutputValue ("below"));
    EXPECT_EQ (1, processor->getGraph()->getIntOutputValue ("active"));
}

TEST_F (YdspProcessorTests, ContinuousAutomationDoesNotStarveLaterParameters)
{
    String source = "processor P { output stream out;";
    for (int i = 0; i < 65; ++i)
        source << "input parameter float p" << i << " = 0.0;";
    source << "process { out = p64; } } graph G { node n = P; output n.out; }";

    YdspCompiler compiler;
    auto graph = compiler.compile (source);
    ASSERT_TRUE (graph.wasOk()) << graph.getErrorMessage();
    processor = std::make_unique<YdspProcessor> (std::move (graph).getValue());
    processor->prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));

    const auto& parameters = processor->getParameters();
    ASSERT_EQ (65u, parameters.size());
    for (const auto& parameter : parameters)
        parameter->setValue (1.0f);
    process();
    EXPECT_EQ (0.0f, audio.getSample (0, 0));

    for (int i = 0; i < 64; ++i)
        parameters[static_cast<size_t> (i)]->setValue (0.5f);
    process();
    EXPECT_EQ (1.0f, audio.getSample (0, 0));
}

TEST_F (YdspProcessorTests, LivePatchKeepsSampleBankAcrossFlushAndReprepare)
{
    YdspCompiler compiler;
    auto graph = compiler.compile (R"YDSP(
        processor Player {
            output stream left, right;
            state float step;
            init { step = sampleSourceRate (1) / sampleRate; }
            process {
                left = readSample (0, 0);
                right = readSample (1, 0, 0) * step;
            }
        }
        graph G { node p = Player; output p.left; output p.right; }
    )YDSP");
    ASSERT_TRUE (graph.wasOk()) << graph.getErrorMessage();
    processor = std::make_unique<YdspProcessor> (std::move (graph).getValue());
    EXPECT_FALSE (processor->producesMidi());

    AudioBuffer<float> source (1, 1);
    source.setSample (0, 0, 0.25f);
    EXPECT_TRUE (processor->bindSample (1, source, 24000.0).failed());
    ASSERT_TRUE (processor->bindSample (source, 48000.0).wasOk());
    source.setSample (0, 0, 1.0f);
    ASSERT_TRUE (processor->bindSample (1, source, 24000.0).wasOk());
    source.clear();

    processor->prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));
    process();
    EXPECT_FLOAT_EQ (0.25f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.5f, audio.getSample (1, 0));

    source.setSample (0, 0, -0.5f);
    ASSERT_TRUE (processor->bindSample (1, source, 48000.0).wasOk());
    EXPECT_TRUE (processor->bindSample (1, source, 0.0).failed());
    processor->flush();
    process();
    EXPECT_FLOAT_EQ (0.25f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (-0.5f, audio.getSample (1, 0));

    processor->releaseResources();
    processor->prepareToPlay (AudioSpec (96000.0f, 64, numChannels));
    process();
    EXPECT_FLOAT_EQ (0.25f, audio.getSample (0, blockSize - 1));
    EXPECT_FLOAT_EQ (-0.25f, audio.getSample (1, blockSize - 1));
}
#endif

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
    EXPECT_TRUE (broken.bindSample (0, audio, 48000.0).failed());

    broken.prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));

    fillInput (0.25f, 0.25f);
    AudioProcessContext<float> context { audio, midi, params, nullptr };
    broken.processBlock (context);

    EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.0f, audio.getSample (1, blockSize - 1));
}

TEST_F (YdspProcessorTests, FlushBeforeSuccessfulPreparationLeavesThePatchReadyToPrepare)
{
    const auto checkFlush = [&]
    {
        processor->flush();
        processor->prepareToPlay (AudioSpec (0.0f, blockSize, numChannels));
        processor->flush();
        fillInput (1.0f, 1.0f);
        process();
        EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));

        processor->prepareToPlay (AudioSpec (48000.0f, blockSize, numChannels));
        fillInput (1.0f, 1.0f);
        process();
        EXPECT_FLOAT_EQ (0.5f, audio.getSample (0, 0));
    };

    processor = std::make_unique<YdspProcessor> (YdspPatch::fromGenerated<YdspTestPatch>());
    checkFlush();

#if YUP_DSP_JIT_ENABLE_COMPILER
    YdspCompiler compiler;
    auto graph = compiler.compile (R"YDSP(
        processor P {
            output stream out;
            state float value;
            init { value = 24000.0 / sampleRate; }
            process { out = value; }
        }
        graph G { node p = P; output p.out; }
    )YDSP");
    ASSERT_TRUE (graph.wasOk()) << graph.getErrorMessage();
    processor = std::make_unique<YdspProcessor> (std::move (graph).getValue());
    checkFlush();
#endif
}

#endif
