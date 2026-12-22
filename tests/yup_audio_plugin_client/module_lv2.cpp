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

#define YUP_AUDIO_PLUGIN_ENABLE_LV2 1
#define YupPlugin_LV2URI "urn:yup:client-test"
#define YUP_AUDIO_PLUGIN_CREATE_FUNCTION createPluginProcessorLV2
#include <yup_audio_plugin_client/lv2/yup_audio_plugin_client_LV2.cpp>
#define main lv2TestGeneratorMain
#include <yup_audio_plugin_client/tools/yup_lv2_ttl_generator.cpp>
#undef main

using namespace yup;

class LV2RecordingProcessor final : public AudioProcessor
{
public:
    LV2RecordingProcessor()
        : AudioProcessor ("LV2 Test", AudioBusLayout (
              { AudioBus ("Input", AudioBus::Type::Audio, AudioBus::Direction::Input, 1) },
              { AudioBus ("Output", AudioBus::Type::Audio, AudioBus::Direction::Output, 1) }))
    {
        addParameter (AudioParameterBuilder().withID ("gain").withName ("Gain").withHostID (42).withRange (0, 100).withDefault (0).build());
        addParameter (AudioParameterBuilder().withID ("meter").withName ("Meter").withHostID (43).withRange (0, 100).withDefault (0).withReadOnly (true).build());
    }

    void prepareToPlay (const AudioSpec&) override {}
    void releaseResources() override {}
    bool hasEditor() const override { return false; }
    bool acceptsMidi() const noexcept override { return true; }
    bool producesMidi() const noexcept override { return generate; }
    int getCurrentPreset() const noexcept override { return 0; }
    void setCurrentPreset (int) noexcept override {}
    int getNumPresets() const override { return 0; }
    String getPresetName (int) const override { return {}; }
    void setPresetName (int, StringRef) override {}

    void processBlock (AudioProcessContext<float>& context) override
    {
        points.assign (context.params.begin(), context.params.end());
        if (generate)
        {
            context.midi.clear();
            context.midi.addEvent (MidiMessage::noteOn (1, 64, (uint8) 100), 17);
        }
    }

    bool generate = true;
    std::vector<ParameterChange> points;
};

extern "C" AudioProcessor* createPluginProcessorLV2()
{
    return new LV2RecordingProcessor();
}

class LV2WrapperTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        wrapper.connectPort (2, input);
        wrapper.connectPort (3, output);
        wrapper.activate();
        lv2_atom_forge_init (&forge, &wrapper.urids.map);
        lv2_atom_forge_set_buffer (&forge, reinterpret_cast<uint8_t*> (input), sizeof (input));
        lv2_atom_forge_sequence_head (&forge, &sequence, 0);
    }

    void set (int offset, const char* uri, float value, bool legacy = false)
    {
        lv2_atom_forge_frame_time (&forge, offset);
        LV2_Atom_Forge_Frame object;
        lv2_atom_forge_object (&forge, &object, 0, wrapper.urids.patch_Set);
        lv2_atom_forge_key (&forge, wrapper.urids.patch_property);
        if (legacy)
            lv2_atom_forge_int (&forge, static_cast<int32_t> (wrapper.urids (uri)));
        else
            lv2_atom_forge_urid (&forge, wrapper.urids (uri));
        lv2_atom_forge_key (&forge, wrapper.urids.patch_value);
        lv2_atom_forge_float (&forge, value);
        lv2_atom_forge_pop (&forge, &object);
    }

    LV2_Atom_Sequence* run()
    {
        auto* seq = reinterpret_cast<LV2_Atom_Sequence*> (output);
        seq->atom.size = sizeof (output) - sizeof (LV2_Atom);
        wrapper.run (64);
        return seq;
    }

    AudioPluginProcessorLV2 wrapper { 44100, "", nullptr };
    LV2RecordingProcessor& processor = static_cast<LV2RecordingProcessor&> (*wrapper.processor);
    LV2_Atom_Forge forge {};
    LV2_Atom_Forge_Frame sequence {};
    alignas (8) uint8_t input[1024] {}, output[1024] {};
};

TEST_F (LV2WrapperTests, ForwardsTimedNormalizedValuesButNotReadOnlyChanges)
{
    set (8, YupPlugin_LV2URI ":param_42", 25, true);
    set (16, YupPlugin_LV2URI ":param_43", 75);
    set (48, YupPlugin_LV2URI ":param_42", 50);
    lv2_atom_forge_pop (&forge, &sequence);
    run();
    ASSERT_EQ (2u, processor.points.size());
    EXPECT_EQ (0, processor.points[0].parameterIndex);
    EXPECT_EQ (8, processor.points[0].sampleOffset);
    EXPECT_FLOAT_EQ (0.25f, processor.points[0].normalizedValue);
    EXPECT_EQ (0, processor.points[1].parameterIndex);
    EXPECT_EQ (48, processor.points[1].sampleOffset);
    EXPECT_FLOAT_EQ (0.5f, processor.points[1].normalizedValue);
    EXPECT_FLOAT_EQ (50.0f, processor.getParameters()[0]->getValue());
    EXPECT_FLOAT_EQ (0.0f, processor.getParameters()[1]->getValue());
}

TEST_F (LV2WrapperTests, MidiOutputAndMetadataMatchProcessorCapability)
{
    const uint8_t note[] { 0x90, 60, 100 };
    lv2_atom_forge_frame_time (&forge, 2);
    lv2_atom_forge_atom (&forge, sizeof (note), wrapper.urids.midi_MidiEvent);
    lv2_atom_forge_write (&forge, note, sizeof (note));
    lv2_atom_forge_pop (&forge, &sequence);

    for (const auto generate : { true, false })
    {
        processor.generate = generate;
        auto* seq = run();
        ASSERT_EQ (wrapper.urids.atom_Sequence, seq->atom.type);
        int notes = 0;
        LV2_ATOM_SEQUENCE_FOREACH (seq, event)
        {
            if (event->body.type != wrapper.urids.midi_MidiEvent)
                continue;
            ++notes;
            EXPECT_EQ (17, event->time.frames);
            ASSERT_EQ (3u, event->body.size);
            EXPECT_EQ (64, reinterpret_cast<const uint8_t*> (event + 1)[1]);
        }
        EXPECT_EQ (generate ? 1 : 0, notes);

        std::ostringstream ttl;
        ASSERT_TRUE (writePluginTTL (ttl, Options {}, processor));
        const auto text = ttl.str();
        const auto start = text.find ("\"seq_out\"");
        ASSERT_NE (std::string::npos, start);
        EXPECT_EQ (generate, text.find ("midi:MidiEvent", start) != std::string::npos);
    }
}
