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

#pragma once

#include <yup_audio_processors/yup_audio_processors.h>

#include <functional>
#include <optional>
#include <vector>

//==============================================================================
/** Shared test processor used by all plugin wrapper test TUs.

    Provides a known set of parameters so that per-format tests can verify
    correct parameter mapping, state serialization, and audio processing
    through the wrapper code.

    The bus layout is configurable — each test TU can supply its own layout
    (e.g. 1-in/1-out for AU safety, 2-in/2-out for VST3 multi-channel tests).
*/
class TestPluginProcessor final : public yup::AudioProcessor
{
public:
    /** Constructs with a custom bus layout. */
    explicit TestPluginProcessor (yup::AudioBusLayout layout)
        : AudioProcessor ("TestPlugin", std::move (layout))
    {
        // Float parameter, automatable, modulatable — host ID 100
        auto floatMeta = yup::AudioParameter::Metadata {};
        floatMeta.name = "Gain";
        floatMeta.hostParameterID = 100;
        floatMeta.valueRange = { 0.0f, 1.0f };
        floatMeta.defaultValue = 0.5f;
        floatMeta.setModulatable (true);
        floatMeta.modulePath = "Main";
        addParameter (new yup::AudioParameter ("gain", floatMeta));

        // Stepped integer parameter, enumerated — host ID 200
        auto steppedMeta = yup::AudioParameter::Metadata {};
        steppedMeta.name = "Mode";
        steppedMeta.hostParameterID = 200;
        steppedMeta.valueRange = { 0.0f, 4.0f, 1.0f };
        steppedMeta.defaultValue = 0.0f;
        steppedMeta.setStepped (true);
        steppedMeta.setEnum (true);
        addParameter (new yup::AudioParameter ("mode", steppedMeta));

        // Read-only parameter (meter) — host ID 300
        auto readOnlyMeta = yup::AudioParameter::Metadata {};
        readOnlyMeta.name = "Meter";
        readOnlyMeta.hostParameterID = 300;
        readOnlyMeta.valueRange = { -60.0f, 0.0f };
        readOnlyMeta.defaultValue = -60.0f;
        readOnlyMeta.setReadOnly (true);
        readOnlyMeta.setAutomatable (false);
        addParameter (new yup::AudioParameter ("meter", readOnlyMeta));

        // Non-automatable parameter — host ID 400
        auto nonAutoMeta = yup::AudioParameter::Metadata {};
        nonAutoMeta.name = "Internal";
        nonAutoMeta.hostParameterID = 400;
        nonAutoMeta.valueRange = { 0.0f, 100.0f };
        nonAutoMeta.defaultValue = 50.0f;
        nonAutoMeta.setAutomatable (false);
        addParameter (new yup::AudioParameter ("internal", nonAutoMeta));
    }

    void prepareToPlay (const yup::AudioSpec& spec) override
    {
        ++prepareCallCount;
        prepared = true;
        lastSpec = spec;
    }

    void releaseResources() override { prepared = false; }

    void flush() override
    {
        ++flushCallCount;
        if (onFlush)
            onFlush();
    }

    void processBlock (yup::AudioProcessContext<float>& context) override
    {
        ++processCallCount;
        denormalsWereDisabled = yup::FloatVectorOperations::areDenormalsDisabled();
        captureInputBusChannels (context);
        captureBlock (context);
        if (onProcess)
            onProcess (context.audio);
    }

    void processBlockBypassed (yup::AudioProcessContext<float>& context) override
    {
        ++bypassCallCount;
        captureInputBusChannels (context);
    }

    /** Records the channel pointers of every input bus view for the last block.

        A bus the host did not feed this cycle (an inactive or failed auxiliary
        input, for instance) is expected to show up as a view whose channels are
        all null rather than one pointing at stale audio.
    */
    void captureInputBusChannels (const yup::AudioProcessContext<float>& context)
    {
        lastInputBusChannels.clear();

        for (const auto& input : context.inputs)
        {
            std::vector<const float*> channels;
            channels.reserve (static_cast<size_t> (input.getNumChannels()));

            for (int ch = 0; ch < input.getNumChannels(); ++ch)
                channels.push_back (input.getReadPointer (ch));

            lastInputBusChannels.push_back (std::move (channels));
        }
    }

    /** Records block size, MIDI positions and the incoming audio, then optionally writes outputFillValue. */
    void captureBlock (yup::AudioProcessContext<float>& context)
    {
        auto& audio = context.audio;

        processedBlockSizes.push_back (audio.getNumSamples());

        std::vector<int> midiPositions;
        for (const auto metadata : context.midi)
            midiPositions.push_back (metadata.samplePosition);
        midiSamplePositionsPerBlock.push_back (std::move (midiPositions));

        lastMidiMessages.clear();
        for (const auto metadata : context.midi)
            lastMidiMessages.push_back (metadata.getMessage());

        lastNoteExpressions.clear();
        if (context.noteExpressions != nullptr)
            lastNoteExpressions.assign (context.noteExpressions->begin(), context.noteExpressions->end());

        lastFirstSamplesIn.clear();
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            const auto* channel = audio.getReadPointer (ch);
            lastFirstSamplesIn.push_back (channel != nullptr && audio.getNumSamples() > 0 ? channel[0] : 0.0f);
        }

        if (outputFillValue.has_value())
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                for (int i = 0; i < audio.getNumSamples(); ++i)
                    audio.setSample (ch, i, *outputFillValue);
    }

    int getCurrentPreset() const noexcept override { return 0; }

    void setCurrentPreset (int) noexcept override {}

    int getNumPresets() const override { return 0; }

    yup::String getPresetName (int) const override { return {}; }

    void setPresetName (int, yup::StringRef) override {}

    yup::Result loadStateFromMemory (const yup::MemoryBlock& block) override
    {
        lastLoadedState = block;
        return yup::Result::ok();
    }

    yup::Result saveStateIntoMemory (yup::MemoryBlock& block) override
    {
        block = lastSavedState;
        return yup::Result::ok();
    }

    bool hasEditor() const override { return editorFactory != nullptr; }

    yup::AudioProcessorEditor* createEditor() override { return editorFactory != nullptr ? editorFactory() : nullptr; }

    bool supportsDoublePrecisionProcessing() const override { return supportsDouble; }

    bool supportsNoteExpression() const override { return wantsNoteExpression; }

    bool supportsMpe() const override { return wantsMpe; }

    bool isBusLayoutSupported (const yup::AudioBusLayout& layout) const override
    {
        return layoutSupported != nullptr ? layoutSupported (layout) : AudioProcessor::isBusLayoutSupported (layout);
    }

    int prepareCallCount = 0;
    bool prepared = false;
    bool supportsDouble = false;
    int processCallCount = 0;
    int bypassCallCount = 0;
    int flushCallCount = 0;
    std::function<void()> onFlush;
    std::function<void (yup::AudioBuffer<float>&)> onProcess;

    /** Whether denormals were disabled while the last block was in processBlock. */
    bool denormalsWereDisabled = false;
    std::function<yup::AudioProcessorEditor*()> editorFactory;
    std::function<bool (const yup::AudioBusLayout&)> layoutSupported;
    bool wantsNoteExpression = false;
    bool wantsMpe = false;
    std::vector<yup::MidiMessage> lastMidiMessages;
    std::vector<yup::NoteExpression> lastNoteExpressions;
    yup::MemoryBlock lastLoadedState;
    yup::MemoryBlock lastSavedState;

    /** Per input bus, the channel pointers seen by the last processed block. */
    std::vector<std::vector<const float*>> lastInputBusChannels;

    /** The spec passed to the last prepareToPlay call. */
    std::optional<yup::AudioSpec> lastSpec;

    /** The number of samples of every processed block, in order. */
    std::vector<int> processedBlockSizes;

    /** The MIDI sample positions of every processed block, in order. */
    std::vector<std::vector<int>> midiSamplePositionsPerBlock;

    /** The first sample of each audio channel as the last block entered processBlock. */
    std::vector<float> lastFirstSamplesIn;

    /** When set, processBlock fills every audio channel with this value. */
    std::optional<float> outputFillValue;
};

//==============================================================================
/** Convenience: a 1-in/1-out layout safe for AU wrappers. */
inline yup::AudioBusLayout testPluginBusLayoutMono()
{
    return yup::AudioBusLayout (
        { yup::AudioBus ("Input", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Input, 1) },
        { yup::AudioBus ("Output", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Output, 1) });
}

/** Convenience: a 2-in/2-out layout for multi-channel tests. */
inline yup::AudioBusLayout testPluginBusLayoutStereo()
{
    return yup::AudioBusLayout (
        { yup::AudioBus ("Input", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Input, 2) },
        { yup::AudioBus ("Output", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Output, 2) });
}

/** Convenience: a sidechain layout with 2 main inputs, 1 sidechain input, 2 main outputs.
    The sidechain bus is auxiliary and active by default. */
inline yup::AudioBusLayout testPluginBusLayoutWithSidechain()
{
    return yup::AudioBusLayout (
        { yup::AudioBus ("Main Input", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Input, 2),
          yup::AudioBus ("Sidechain Input", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Input, 1, yup::AudioBus::Role::Auxiliary) },
        { yup::AudioBus ("Main Output", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Output, 2) });
}

/** Convenience: a sidechain layout where the auxiliary bus is NOT active by default. */
inline yup::AudioBusLayout testPluginBusLayoutWithInactiveSidechain()
{
    return yup::AudioBusLayout (
        { yup::AudioBus ("Main Input", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Input, 2),
          yup::AudioBus ("Sidechain Input", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Input, 1, yup::AudioBus::Role::Auxiliary, false) },
        { yup::AudioBus ("Main Output", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Output, 2) });
}

/** Convenience: a layout with an auxiliary output bus. */
inline yup::AudioBusLayout testPluginBusLayoutWithAuxOutput()
{
    return yup::AudioBusLayout (
        { yup::AudioBus ("Main Input", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Input, 2) },
        { yup::AudioBus ("Main Output", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Output, 2),
          yup::AudioBus ("Aux Output", yup::AudioBus::Type::Audio, yup::AudioBus::Direction::Output, 2, yup::AudioBus::Role::Auxiliary) });
}
