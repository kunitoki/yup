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

namespace
{

template <typename FloatType>
void processPluginBypassedBlock (const AudioBusLayout& layout, AudioProcessContext<FloatType>& context) noexcept
{
    auto& audio = context.audio;
    if (context.inputs.empty() && context.outputs.empty())
    {
        const int outputs = jmin (audio.getNumChannels(), layout.getNumAudioOutputChannels());
        for (int channel = layout.getNumAudioInputChannels(); channel < outputs; ++channel)
            audio.clear (channel, 0, audio.getNumSamples());
        return;
    }

    audio.setNotClear();
    int inputOffset = 0, outputOffset = 0;
    const int numBuses = layout.getNumAudioBuses (false);
    for (int bus = 0; bus < numBuses; ++bus)
    {
        const auto index = static_cast<std::size_t> (bus);
        const int numInputs = layout.getAudioBusNumChannels (bus, true);
        const int numOutputs = layout.getAudioBusNumChannels (bus, false);
        for (int channel = 0; channel < numOutputs; ++channel)
        {
            FloatType* dest = nullptr;
            if (index < context.outputs.size())
                dest = context.outputs[index].getWritePointer (channel);
            else if (context.outputs.empty() && outputOffset + channel < audio.getNumChannels())
                dest = audio.getWritePointer (outputOffset + channel);

            if (dest == nullptr)
                continue;

            const FloatType* source = nullptr;
            if (channel < numInputs)
            {
                if (index < context.inputs.size())
                    source = context.inputs[index].getReadPointer (channel);
                else if (context.inputs.empty() && inputOffset + channel < audio.getNumChannels())
                    source = audio.getReadPointer (inputOffset + channel);
            }

            if (source == nullptr)
                FloatVectorOperations::clear (dest, audio.getNumSamples());
            else if (source != dest)
                FloatVectorOperations::copy (dest, source, audio.getNumSamples());
        }
        inputOffset += numInputs;
        outputOffset += numOutputs;
    }
}

} // namespace

AudioPluginInstance::AudioPluginInstance (const AudioPluginDescription& description,
                                          AudioBusLayout busLayout)
    : AudioProcessor (description.name, std::move (busLayout))
    , pluginDescription (description)
{
}

AudioPluginInstance::~AudioPluginInstance() = default;

void AudioPluginInstance::preparePlugin (const AudioSpec& spec, bool preferDoublePrecision)
{
    AudioProcessorBase::setPlaybackConfiguration (spec.sampleRate, spec.maxBlockSize);
    setProcessingPrecision (preferDoublePrecision && supportsDoublePrecisionProcessing()
                                ? ProcessingPrecision::doublePrecision
                                : ProcessingPrecision::singlePrecision);
}

void AudioPluginInstance::DoublePrecisionBuffer::prepare (const AudioBusLayout& layout, int maxBlockSize)
{
    maxInputs = layout.getNumAudioInputChannels();
    const int numOutputs = layout.getNumAudioOutputChannels();
    maxChannels = jmax (1, maxInputs, numOutputs);
    audio.setSize (maxChannels, maxBlockSize);
    buses.setSize (jmax (1, maxInputs + numOutputs), maxBlockSize);
    inputs.resize (static_cast<std::size_t> (layout.getNumAudioBuses (true)));
    outputs.resize (static_cast<std::size_t> (layout.getNumAudioBuses (false)));
}

bool AudioPluginInstance::DoublePrecisionBuffer::convert (AudioProcessContext<float>& context, AudioProcessContext<double>& converted)
{
    const int samples = context.audio.getNumSamples();
    if (samples > buses.getNumSamples() || context.inputs.size() > inputs.size() || context.outputs.size() > outputs.size())
        return false;

    const int channels = jmin (context.audio.getNumChannels(), maxChannels);
    audio.setSize (channels, samples, false, false, true);
    for (int channel = 0; channel < channels; ++channel)
    {
        if (context.inputs.empty() && channel < maxInputs)
            FloatVectorOperations::convertFloatToDouble (audio.getWritePointer (channel), context.audio.getReadPointer (channel), samples);
        else
            FloatVectorOperations::clear (audio.getWritePointer (channel), samples);
    }

    int offset = 0;
    auto convertBuses = [&] (auto source, auto& destination, bool isInput)
    {
        for (std::size_t i = 0; i < source.size(); ++i)
        {
            const auto& bus = source[i];
            const int count = bus.getNumChannels();
            if (count < 0 || count > buses.getNumChannels() - offset)
                return false;

            destination[i] = { buses.getArrayOfWritePointers() + offset, count, bus.getRole() };
            for (int channel = 0; channel < count; ++channel)
            {
                auto* dest = buses.getWritePointer (offset++);
                if (const auto* data = isInput ? bus.getReadPointer (channel) : nullptr)
                    FloatVectorOperations::convertFloatToDouble (dest, data, samples);
                else
                    FloatVectorOperations::clear (dest, samples);
            }
        }
        return true;
    };

    converted.noteExpressions = context.noteExpressions;
    converted.inputs = { inputs.data(), context.inputs.size() };
    converted.outputs = { outputs.data(), context.outputs.size() };
    return convertBuses (context.inputs, inputs, true) && convertBuses (context.outputs, outputs, false);
}

void AudioPluginInstance::DoublePrecisionBuffer::copyOutputs (AudioProcessContext<float>& context) const
{
    const int samples = audio.getNumSamples();
    if (context.outputs.empty())
    {
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            FloatVectorOperations::convertDoubleToFloat (context.audio.getWritePointer (channel), audio.getReadPointer (channel), samples);
        return;
    }

    context.audio.setNotClear();
    for (std::size_t i = 0; i < context.outputs.size(); ++i)
        for (int channel = 0; channel < context.outputs[i].getNumChannels(); ++channel)
            if (auto* dest = context.outputs[i].getWritePointer (channel))
                FloatVectorOperations::convertDoubleToFloat (dest, outputs[i].getReadPointer (channel), samples);
}

const AudioPluginDescription& AudioPluginInstance::getDescription() const noexcept
{
    return pluginDescription;
}

AudioPluginFormatType AudioPluginInstance::getFormatType() const noexcept
{
    return pluginDescription.formatType;
}

void AudioPluginInstance::setNonRealtime (bool shouldBeNonRealtime) noexcept
{
    if (nonRealtime == shouldBeNonRealtime)
        return;

    nonRealtime = shouldBeNonRealtime;
    nonRealtimeStateChanged();
}

bool AudioPluginInstance::isNonRealtime() const noexcept
{
    return nonRealtime;
}

void AudioPluginInstance::setBypassed (bool shouldBeBypassed) noexcept
{
    if (bypassed.exchange (shouldBeBypassed) == shouldBeBypassed)
        return;

    bypassStateChanged();
}

bool AudioPluginInstance::isBypassed() const noexcept
{
    return bypassed.load();
}

void AudioPluginInstance::processBlockBypassed (AudioProcessContext<float>& context)
{
    processPluginBypassedBlock (getBusLayout(), context);
}

void AudioPluginInstance::processBlockBypassed (AudioProcessContext<double>& context)
{
    processPluginBypassedBlock (getBusLayout(), context);
}

//==============================================================================

#if YUP_MODULE_AVAILABLE_yup_gui
namespace
{

/** Resizes the window holding a hosted editor so that the editor ends up with the given size. */
void setHostedEditorSize (Component& editor, Size<int> editorSize)
{
    auto* topLevel = editor.getTopLevelComponent();

    topLevel->setSize ({ topLevel->getWidth() - editor.getWidth() + static_cast<float> (editorSize.getWidth()),
                         topLevel->getHeight() - editor.getHeight() + static_cast<float> (editorSize.getHeight()) });
}

/** Detects whether a hosted editor locks its aspect ratio, for plugin formats which can't report it.

    Asks the plugin to constrain a size twice as wide as its current one: an editor which locks its aspect ratio
    grows the height as well. Returns the size to derive the aspect ratio from, or nothing for free resizing.
*/
std::optional<Size<int>> probeHostedEditorAspectRatio (Size<int> currentSize, const std::function<Size<int> (Size<int>)>& constrainSize)
{
    if (currentSize.getWidth() <= 0 || currentSize.getHeight() <= 0)
        return std::nullopt;

    const auto probed = constrainSize ({ currentSize.getWidth() * 2, currentSize.getHeight() });

    if (probed.getWidth() <= 0 || probed.getHeight() <= currentSize.getHeight())
        return std::nullopt;

    const auto ratio = currentSize.getWidth() / static_cast<double> (currentSize.getHeight());
    const auto probedRatio = probed.getWidth() / static_cast<double> (probed.getHeight());

    if (std::abs (probedRatio - ratio) > ratio * 0.02)
        return std::nullopt;

    return currentSize;
}

/** Makes the window holding a hosted editor follow the size the plugin settled on, when it differs from the editor's. */
void followHostedEditorSize (Component& editor, Size<int> editorSize)
{
    if (std::abs (editor.getWidth() - static_cast<float> (editorSize.getWidth())) <= 1.0f
        && std::abs (editor.getHeight() - static_cast<float> (editorSize.getHeight())) <= 1.0f)
    {
        return;
    }

    MessageManager::callAsync ([weakEditor = WeakReference<Component> (&editor), editorSize]
    {
        if (auto* editorToResize = weakEditor.get())
            setHostedEditorSize (*editorToResize, editorSize);
    });
}

} // namespace
#endif

} // namespace yup
