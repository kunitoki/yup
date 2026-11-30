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

class SpectralProcessorTests : public ::testing::Test
{
protected:
    /** Keeps the order of the calls preparing and releasing it, and the last spec it was prepared with. */
    class RecordingProcessor final : public SpectralProcessor
    {
    public:
        explicit RecordingProcessor (AudioBusLayout layout)
            : SpectralProcessor ("Recording", std::move (layout))
        {
        }

        void prepareToPlay (const SpectralSpec& spec) override
        {
            calls.add ("prepare");
            preparedSpec = spec;
        }

        void releaseResources() override
        {
            calls.add ("release");
        }

        void processBlock (SpectralProcessContext<float>&) override {}

        int getCurrentPreset() const noexcept override { return 0; }

        void setCurrentPreset (int) noexcept override {}

        int getNumPresets() const override { return 0; }

        String getPresetName (int) const override { return {}; }

        void setPresetName (int, StringRef) override {}

        StringArray calls;
        std::optional<SpectralSpec> preparedSpec;
    };

    static AudioBusLayout makeLayout (bool withMidi)
    {
        std::vector<AudioBus> inputs {
            AudioBus ("Main", AudioBus::Type::Audio, AudioBus::Direction::Input, 2),
            AudioBus ("Sidechain", AudioBus::Type::Audio, AudioBus::Direction::Input, 1)
        };

        std::vector<AudioBus> outputs {
            AudioBus ("Main", AudioBus::Type::Audio, AudioBus::Direction::Output, 6)
        };

        if (withMidi)
        {
            inputs.push_back (AudioBus ("MIDI In", AudioBus::Type::Midi, AudioBus::Direction::Input, 0));
            outputs.push_back (AudioBus ("MIDI Out", AudioBus::Type::Midi, AudioBus::Direction::Output, 0));
        }

        return AudioBusLayout (std::move (inputs), std::move (outputs));
    }
};

TEST_F (SpectralProcessorTests, CountsOnlyTheAudioBuses)
{
    RecordingProcessor processor (makeLayout (true));

    EXPECT_EQ (2, processor.getNumAudioInputs());
    EXPECT_EQ (1, processor.getNumAudioOutputs());
    EXPECT_EQ (3u, processor.getBusLayout().getInputBuses().size());
}

TEST_F (SpectralProcessorTests, HandlesMidiOnlyThroughItsMidiBuses)
{
    RecordingProcessor withMidi (makeLayout (true));
    EXPECT_TRUE (withMidi.acceptsMidi());
    EXPECT_TRUE (withMidi.producesMidi());

    RecordingProcessor audioOnly (makeLayout (false));
    EXPECT_FALSE (audioOnly.acceptsMidi());
    EXPECT_FALSE (audioOnly.producesMidi());
}

TEST_F (SpectralProcessorTests, PlaybackConfigurationReleasesThenPreparesForTheWidestSide)
{
    RecordingProcessor processor (makeLayout (false));

    processor.setPlaybackConfiguration (48000.0f, 256);

    ASSERT_EQ (2, processor.calls.size());
    EXPECT_EQ ("release", processor.calls[0]);
    EXPECT_EQ ("prepare", processor.calls[1]);

    ASSERT_TRUE (processor.preparedSpec.has_value());
    EXPECT_FLOAT_EQ (48000.0f, processor.preparedSpec->sampleRate);
    EXPECT_EQ (256, processor.preparedSpec->maxBlockSize);
    EXPECT_EQ (6, processor.preparedSpec->numChannels);
}
