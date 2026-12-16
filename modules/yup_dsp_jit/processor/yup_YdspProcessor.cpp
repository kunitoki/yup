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

//==============================================================================
uint32 allocateYdspHostID (StringRef name, std::unordered_set<uint32>& usedIDs)
{
    auto id = AudioParameter::makeHostParameterID (name);
    while (! usedIDs.insert (id).second)
        id = (id + 1) & AudioParameter::maximumHostParameterID;

    return id;
}

AudioParameter::Ptr makeYdspParameter (const YdspParameterInfo& info, std::unordered_set<uint32>& hostParameterIDs)
{
    const auto isBoolean = info.type == YdspElementType::boolean;
    const auto isInteger = info.type == YdspElementType::int32 || info.type == YdspElementType::int64;

    auto options = info.isDiscrete() ? info.discreteValues : StringArray();
    if (options.isEmpty() && isBoolean)
        options = StringArray ("Off", "On");

    auto minimum = isBoolean ? 0.0f : static_cast<float> (info.minValue);
    auto maximum = isBoolean ? 1.0f : static_cast<float> (info.maxValue);
    auto interval = static_cast<float> (info.stepSize);

    if (maximum <= minimum)
        maximum = minimum + 1.0f;

    if (interval <= 0.0f && isInteger)
        interval = 1.0f;

    // Options are spread over the range, one per step
    if (! options.isEmpty())
        interval = (maximum - minimum) / static_cast<float> (jmax (1, options.size() - 1));

    NormalisableRange<float> range (minimum, maximum, interval);
    if (const auto middle = static_cast<float> (info.midValue.value_or (info.minValue)); middle > minimum && middle < maximum)
        range.setSkewForCentre (middle);

    AudioParameterBuilder builder;
    builder.withID (info.name)
        .withName (info.displayName.isNotEmpty() ? info.displayName : info.name)
        .withHostID (allocateYdspHostID (info.name, hostParameterIDs))
        .withRange (range)
        .withDefault (jlimit (minimum, maximum, static_cast<float> (info.defaultValue)))
        .withModulePath (info.name.containsChar ('.') ? info.name.upToLastOccurrenceOf (".", false, false) : String())
        .withStepped (interval > 0.0f)
        .withEnum (! options.isEmpty());

    if (info.unit.isNotEmpty())
        builder.withUnit (AudioParameter::ParameterUnit::Custom, info.unit);

    builder.withValueToString ([options, minimum, interval, isInteger, unit = info.unit] (float value) -> String
    {
        if (! options.isEmpty())
            return options[jlimit (0, options.size() - 1, roundToInt ((value - minimum) / interval))];

        const auto number = isInteger ? String (roundToInt (value)) : String (value, 2);
        return unit.isEmpty() ? number : number + " " + unit;
    });

    builder.withStringToValue ([options, minimum, interval] (const String& string) -> float
    {
        const auto option = options.indexOf (string.trim(), true);
        return option >= 0 ? minimum + interval * static_cast<float> (option) : string.getFloatValue();
    });

    return builder.build();
}

AudioParameter::Ptr makeYdspMeter (const String& name, std::unordered_set<uint32>& hostParameterIDs)
{
    AudioParameterBuilder builder;
    builder.withID (name)
        .withName (name)
        .withHostID (allocateYdspHostID (name, hostParameterIDs))
        .withRange (NormalisableRange<float> (0.0f, 1.0f))
        .withDefault (0.0f)
        .withModulePath (name.containsChar ('.') ? name.upToLastOccurrenceOf (".", false, false) : String())
        .withCategory (AudioParameter::Category::OtherMeter);

    return builder.build();
}

} // namespace

//==============================================================================

class YdspProcessor::Engine
{
public:
    Engine (std::unique_ptr<YdspAudioGraph> graphToUse, const String& nameToUse);

    void prepare (double sampleRate, int maxBlockSizeToUse);
    void process (AudioProcessContext<float>& context, Span<const YdspTransportChange> changes);

    String name;
    AudioBusLayout busLayout;
    std::vector<AudioParameter::Ptr> parameters;
    std::unique_ptr<YdspAudioGraph> graph; // null for a patch that failed to instantiate
    bool isPrepared = false;

private:
    // The queue of the graph takes a bounded number of values a block: the others wait for the next one
    static constexpr int maxParameterUpdatesPerBlock = 64;

    using Samples = std::variant<std::vector<float>, std::vector<double>, std::vector<int32_t>, std::vector<int64_t>>;

    struct Input
    {
        AudioParameter::Ptr parameter;
        int slot = 0;
        YdspElementType type = YdspElementType::float32;
        float sentValue = 0.0f;
    };

    struct Meter
    {
        AudioParameter::Ptr parameter;
        int slot = 0;
    };

    static Samples makeSamples (YdspElementType type, int numSamples);

    void sendParameters();
    YdspProcessResult render (AudioProcessContext<float>& context, const YdspAudioGraph::MidiWindow& window, YdspProcessRequest& request);
    void readMeters();

    std::vector<Input> inputs;
    size_t nextInput = 0;
    std::vector<Meter> meters;

    // What a stream reads or writes when it is no float32 channel of the host: zeros, or its own type
    std::vector<Samples> inputSamples, outputSamples;
    std::vector<YdspInputBuffer> inputViews;
    std::vector<YdspOutputBuffer> outputViews;
    std::vector<const MidiBuffer*> eventInputs;

    bool floatOutputs = true;
    MidiBuffer midiOutput;
    std::vector<YdspTransportChange> chunkChanges;
    int maxBlockSize = 0;
};

//==============================================================================

YdspProcessor::Engine::Engine (std::unique_ptr<YdspAudioGraph> graphToUse, const String& nameToUse)
    : name (nameToUse)
    , graph (std::move (graphToUse))
{
    std::vector<AudioBus> inputBuses, outputBuses;
    std::unordered_set<uint32> hostParameterIDs;

    const auto numInputStreams = graph != nullptr ? graph->getInputStreamCount() : 0;
    const auto numOutputStreams = graph != nullptr ? graph->getOutputStreamCount() : 0;
    const auto numEventInputs = graph != nullptr ? graph->getEventInputCount() : 0;
    const auto numParameters = graph != nullptr ? graph->getParameterCount() : 0;
    const auto numMeters = graph != nullptr ? graph->getOutputValueCount() : 0;

    if (numInputStreams > 0)
        inputBuses.emplace_back ("Input", AudioBus::Type::Audio, AudioBus::Direction::Input, numInputStreams, AudioBus::Role::Main);

    if (numOutputStreams > 0)
        outputBuses.emplace_back ("Output", AudioBus::Type::Audio, AudioBus::Direction::Output, numOutputStreams, AudioBus::Role::Main);

    if (numEventInputs > 0)
        inputBuses.emplace_back ("MIDI In", AudioBus::Type::Midi, AudioBus::Direction::Input, 0);

    if (graph != nullptr && graph->hasEventOutput())
        outputBuses.emplace_back ("MIDI Out", AudioBus::Type::Midi, AudioBus::Direction::Output, 0);

    busLayout = AudioBusLayout (std::move (inputBuses), std::move (outputBuses));

    for (int slot = 0; slot < numParameters; ++slot)
    {
        const auto& info = graph->getParameterInfo (slot);

        Input input;
        input.slot = graph->getParameterSlot (info.name);
        input.type = info.type;
        input.parameter = makeYdspParameter (info, hostParameterIDs);
        input.sentValue = input.parameter->getValue();

        parameters.push_back (input.parameter);
        inputs.push_back (std::move (input));
    }

    for (int slot = 0; slot < numMeters; ++slot)
    {
        Meter meter;
        meter.slot = slot;
        meter.parameter = makeYdspMeter (graph->getOutputValueName (slot), hostParameterIDs);

        parameters.push_back (meter.parameter);
        meters.push_back (std::move (meter));
    }

    inputViews.resize (static_cast<size_t> (numInputStreams));
    outputViews.resize (static_cast<size_t> (numOutputStreams));
    eventInputs.resize (static_cast<size_t> (numEventInputs));
}

YdspProcessor::Engine::Samples YdspProcessor::Engine::makeSamples (YdspElementType type, int numSamples)
{
    const auto size = static_cast<size_t> (numSamples);

    switch (type)
    {
        case YdspElementType::float64:
            return std::vector<double> (size);

        case YdspElementType::int64:
            return std::vector<int64_t> (size);

        case YdspElementType::int32:
        case YdspElementType::boolean:
            return std::vector<int32_t> (size);

        case YdspElementType::float32:
            break;
    }

    return std::vector<float> (size);
}

//==============================================================================

void YdspProcessor::Engine::prepare (double sampleRate, int maxBlockSizeToUse)
{
    maxBlockSize = jmax (1, maxBlockSizeToUse);
    isPrepared = graph != nullptr && graph->prepare (sampleRate, maxBlockSize).wasOk();

    inputSamples.clear();
    outputSamples.clear();

    for (size_t stream = 0; stream < inputViews.size(); ++stream)
        inputSamples.push_back (makeSamples (graph->getInputStreamType (static_cast<int> (stream)), maxBlockSize));

    for (size_t stream = 0; stream < outputViews.size(); ++stream)
        outputSamples.push_back (makeSamples (graph->getOutputStreamType (static_cast<int> (stream)), maxBlockSize));

    floatOutputs = std::all_of (outputSamples.begin(), outputSamples.end(), [] (const auto& samples)
    {
        return std::holds_alternative<std::vector<float>> (samples);
    });

    if (isPrepared && graph->hasEventOutput())
        midiOutput.ensureSize (jmax (size_t (2048), graph->getMidiOutputBufferSizeBytes()));

    chunkChanges.reserve (static_cast<size_t> (maxBlockSize));

    // The values the graph had are sent again, whatever preparing it did with them
    nextInput = 0;
    for (auto& input : inputs)
        input.sentValue = std::numeric_limits<float>::quiet_NaN();
}

void YdspProcessor::Engine::process (AudioProcessContext<float>& context, Span<const YdspTransportChange> changes)
{
    const auto numSamples = context.audio.getNumSamples();

    const auto discardBlock = [&]
    {
        context.audio.clear();
        for (const auto& bus : context.outputs)
            for (int channel = 0; channel < bus.getNumChannels(); ++channel)
                if (auto* data = bus.getWritePointer (channel))
                    std::fill_n (data, numSamples, 0.0f);

        context.midi.clear();
    };

    if (! isPrepared || ! detail::validTransportChanges (changes, numSamples))
        return discardBlock();

    sendParameters();
    midiOutput.clear();

    const auto transport = context.playHead != nullptr ? context.playHead->getPosition() : std::nullopt;
    const auto* snapshot = transport ? &*transport : nullptr;
    int origin = 0;
    size_t cursor = 0;
    const bool chunked = numSamples > maxBlockSize;
    const bool hasMidi = ! eventInputs.empty() && ! context.midi.isEmpty();
    auto midi = chunked && hasMidi ? context.midi.findNextSamplePosition (0) : context.midi.end();
    if (! chunked && hasMidi)
        std::fill (eventInputs.begin(), eventInputs.end(), &context.midi);

    // A block longer than the one prepared for is rendered in chunks, each with its own events
    for (int position = 0; position < numSamples;)
    {
        const auto numFrames = jmin (numSamples - position, maxBlockSize);
        YdspProcessRequest request;
        request.numSamples = numFrames;
        request.transport = snapshot;
        request.transportSampleOffset = position - origin;
        request.transportChanges = changes;
        request.midiOut = graph->hasEventOutput() ? &midiOutput : nullptr;

        YdspAudioGraph::MidiWindow window;
        if (chunked)
        {
            window.origin = position;
            window.first = midi;
            while (midi != context.midi.end() && (*midi).samplePosition < position + numFrames)
                ++midi;
            window.last = midi;

            chunkChanges.clear();
            while (cursor < changes.size() && changes[cursor].sampleOffset < position + numFrames)
            {
                const auto& change = changes[cursor++];
                snapshot = change.position;
                origin = change.sampleOffset;
                chunkChanges.push_back ({ origin - position, snapshot });
            }
            request.transportChanges = chunkChanges;
        }
        else if (hasMidi)
        {
            request.eventInputs = eventInputs;
        }

        if (const auto result = render (context, window, request); result != YdspProcessResult::ok)
        {
            if (result == YdspProcessResult::kernelFailed)
                isPrepared = false;

            return discardBlock();
        }

        position += numFrames;
    }

    readMeters();

    context.midi.clear();
    // Keep both buffers' prepared capacity; swapping would hand our storage to the host.
    if (! midiOutput.isEmpty())
        context.midi.data.addArray (midiOutput.data.begin(), midiOutput.data.size());
}

void YdspProcessor::Engine::sendParameters()
{
    int numSent = 0;

    for (size_t remaining = inputs.size(); remaining != 0; --remaining)
    {
        auto& input = inputs[nextInput];
        if (++nextInput == inputs.size())
            nextInput = 0;

        const auto value = input.parameter->getValue();
        if (value == input.sentValue)
            continue;

        switch (input.type)
        {
            case YdspElementType::float32:
                graph->setParameterBySlot (input.slot, value);
                break;

            case YdspElementType::float64:
                graph->setDoubleParameterBySlot (input.slot, static_cast<double> (value));
                break;

            case YdspElementType::int32:
            case YdspElementType::int64:
            case YdspElementType::boolean:
                graph->setIntParameterBySlot (input.slot, static_cast<int64_t> (std::llround (value)));
                break;
        }

        input.sentValue = value;
        if (++numSent == maxParameterUpdatesPerBlock)
            break;
    }
}

YdspProcessResult YdspProcessor::Engine::render (AudioProcessContext<float>& context, const YdspAudioGraph::MidiWindow& window, YdspProcessRequest& request)
{
    const auto position = window.origin;
    const auto numFrames = request.numSamples;
    const auto frames = static_cast<size_t> (numFrames);

    // A bus is read from its view when the host gives them, and from the flat buffer otherwise
    const auto inputChannel = [&] (int channel) -> const float*
    {
        if (! context.inputs.empty())
            return channel < context.inputs[0].getNumChannels() ? context.inputs[0].getReadPointer (channel) + position : nullptr;

        return channel < context.audio.getNumChannels() ? context.audio.getReadPointer (channel) + position : nullptr;
    };

    const auto outputChannel = [&] (int channel) -> float*
    {
        if (! context.outputs.empty())
            return channel < context.outputs[0].getNumChannels() ? context.outputs[0].getWritePointer (channel) + position : nullptr;

        return channel < context.audio.getNumChannels() ? context.audio.getWritePointer (channel) + position : nullptr;
    };

    for (size_t stream = 0; stream < inputViews.size(); ++stream)
    {
        const auto* source = inputChannel (static_cast<int> (stream));
        auto& samples = inputSamples[stream];

        if (auto* floats = std::get_if<std::vector<float>> (&samples))
        {
            // Its own samples are the silence of a channel the host doesn't give
            inputViews[stream] = Span<const float> (source != nullptr ? source : floats->data(), frames);
        }
        else if (auto* doubles = std::get_if<std::vector<double>> (&samples))
        {
            for (size_t frame = 0; frame < frames; ++frame)
                (*doubles)[frame] = source != nullptr ? static_cast<double> (source[frame]) : 0.0;

            inputViews[stream] = Span<const double> (doubles->data(), frames);
        }
        else if (auto* integers = std::get_if<std::vector<int32_t>> (&samples))
        {
            inputViews[stream] = Span<const int32_t> (integers->data(), frames);
        }
        else if (auto* longIntegers = std::get_if<std::vector<int64_t>> (&samples))
        {
            inputViews[stream] = Span<const int64_t> (longIntegers->data(), frames);
        }
    }

    for (size_t stream = 0; stream < outputViews.size(); ++stream)
    {
        auto* destination = outputChannel (static_cast<int> (stream));
        auto& samples = outputSamples[stream];

        if (auto* floats = std::get_if<std::vector<float>> (&samples))
            outputViews[stream] = Span<float> (destination != nullptr ? destination : floats->data(), frames);
        else if (auto* doubles = std::get_if<std::vector<double>> (&samples))
            outputViews[stream] = Span<double> (doubles->data(), frames);
        else if (auto* integers = std::get_if<std::vector<int32_t>> (&samples))
            outputViews[stream] = Span<int32_t> (integers->data(), frames);
        else if (auto* longIntegers = std::get_if<std::vector<int64_t>> (&samples))
            outputViews[stream] = Span<int64_t> (longIntegers->data(), frames);
    }

    if (! inputViews.empty())
        request.inputs = Span<const YdspInputBuffer> (inputViews.data(), inputViews.size());

    if (! outputViews.empty())
        request.outputs = Span<YdspOutputBuffer> (outputViews.data(), outputViews.size());

    const auto result = graph->processInternal (request, window);
    if (result != YdspProcessResult::ok || floatOutputs)
        return result;

    for (size_t stream = 0; stream < outputViews.size(); ++stream)
    {
        auto* destination = outputChannel (static_cast<int> (stream));
        if (destination == nullptr)
            continue;

        if (const auto* doubles = std::get_if<std::vector<double>> (&outputSamples[stream]))
        {
            for (size_t frame = 0; frame < frames; ++frame)
                destination[frame] = static_cast<float> ((*doubles)[frame]);
        }
        else if (! std::holds_alternative<std::vector<float>> (outputSamples[stream]))
        {
            std::fill (destination, destination + frames, 0.0f);
        }
    }

    return result;
}

void YdspProcessor::Engine::readMeters()
{
    // A meter is of one type, and reads as zero through the getters of the others
    for (auto& meter : meters)
    {
        auto value = static_cast<double> (graph->getOutputValueBySlot (meter.slot));

        if (value == 0.0)
            value = graph->getDoubleOutputValueBySlot (meter.slot);

        if (value == 0.0)
            value = static_cast<double> (graph->getIntOutputValueBySlot (meter.slot));

        meter.parameter->setValue (static_cast<float> (value));
    }
}

//==============================================================================

YdspProcessor::YdspProcessor (const YdspPatch& patch, const String& name)
    : YdspProcessor (patch.instantiate().valueOr (nullptr), name)
{
}

YdspProcessor::YdspProcessor (std::unique_ptr<YdspAudioGraph> graph, const String& name)
    : YdspProcessor (std::make_unique<Engine> (std::move (graph), name))
{
}

YdspProcessor::YdspProcessor (std::unique_ptr<Engine> engineToUse)
    : AudioProcessor (engineToUse->name, engineToUse->busLayout)
    , engine (std::move (engineToUse))
{
    for (const auto& parameter : engine->parameters)
        addParameter (parameter);

    setLatencySamples (engine->graph != nullptr ? engine->graph->getLatencySamples() : 0);
}

YdspProcessor::~YdspProcessor() = default;

const YdspAudioGraph* YdspProcessor::getGraph() const noexcept
{
    return engine->graph.get();
}

bool YdspProcessor::transferPersistentStateFrom (const YdspProcessor& source) noexcept
{
    return engine->isPrepared && source.engine->isPrepared
        && engine->graph->transferPersistentStateFrom (*source.engine->graph);
}

Result YdspProcessor::bindSample (int slot, const AudioBuffer<float>& source, double sourceRate)
{
    return bindSample (slot, { source.getArrayOfReadPointers(), static_cast<size_t> (source.getNumChannels()) },
                       source.getNumSamples(), sourceRate);
}

Result YdspProcessor::bindSample (int slot, std::span<const float* const> channels, int frames, double sourceRate)
{
    if (engine->graph == nullptr)
        return Result::fail ("Cannot bind a sample without a YDSP graph");

    return engine->graph->bindSample (slot, channels, frames, sourceRate);
}

//==============================================================================

void YdspProcessor::prepareToPlay (const AudioSpec& spec)
{
    engine->prepare (static_cast<double> (spec.sampleRate), spec.maxBlockSize);
}

void YdspProcessor::releaseResources()
{
}

void YdspProcessor::processBlock (AudioProcessContext<float>& context)
{
    engine->process (context, {});
}

void YdspProcessor::processBlock (AudioProcessContext<float>& context, Span<const YdspTransportChange> changes)
{
    engine->process (context, changes);
}

void YdspProcessor::flush()
{
    if (engine->graph != nullptr)
        engine->graph->reset();
}

//==============================================================================

Result YdspProcessor::loadStateFromDataTree (const DataTree& state)
{
    for (const auto& parameter : getParameters())
    {
        const auto id = parameter->getID();

        if (! parameter->isReadOnly() && state.hasProperty (id))
            parameter->setValue (static_cast<float> (state.getProperty (id)));
    }

    return Result::ok();
}

Result YdspProcessor::saveStateIntoDataTree (DataTree& state)
{
    state = DataTree ("YdspState");
    auto transaction = state.beginTransaction();

    for (const auto& parameter : getParameters())
    {
        if (! parameter->isReadOnly())
            transaction.setProperty (parameter->getID(), parameter->getValue());
    }

    return Result::ok();
}

//==============================================================================

bool YdspProcessor::hasEditor() const
{
#if YUP_MODULE_AVAILABLE_yup_audio_gui
    return true;
#else
    return false;
#endif
}

AudioProcessorEditor* YdspProcessor::createEditor()
{
#if YUP_MODULE_AVAILABLE_yup_audio_gui
    return new GenericAudioProcessorEditor (*this);
#else
    return nullptr;
#endif
}

} // namespace yup
