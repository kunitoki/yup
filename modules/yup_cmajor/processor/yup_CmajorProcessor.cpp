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

//==============================================================================

enum class CmajorScalar
{
    none,
    float32,
    float64,
    integer32,
    integer64,
    boolean
};

namespace
{

//==============================================================================

CmajorScalar getCmajorScalar (const var& dataType)
{
    const auto type = dataType["type"].toString();

    if (type == "float32")
        return CmajorScalar::float32;

    if (type == "float64")
        return CmajorScalar::float64;

    if (type == "int32")
        return CmajorScalar::integer32;

    if (type == "int64")
        return CmajorScalar::integer64;

    if (type == "bool")
        return CmajorScalar::boolean;

    return CmajorScalar::none;
}

// Scalars are packed as Cmajor lays them out: a bool takes 4 bytes and is read from the first
void writeCmajorScalar (CmajorScalar type, float value, void* destination) noexcept
{
    const auto write = [destination] (auto scalar)
    {
        std::memcpy (destination, &scalar, sizeof (scalar));
    };

    switch (type)
    {
        case CmajorScalar::float32:
            write (value);
            break;

        case CmajorScalar::float64:
            write (static_cast<double> (value));
            break;

        case CmajorScalar::integer32:
            write (static_cast<int32> (roundToInt (value)));
            break;

        case CmajorScalar::integer64:
            write (static_cast<int64> (roundToInt (value)));
            break;

        case CmajorScalar::boolean:
            write (static_cast<int32> (value >= 0.5f ? 1 : 0));
            break;

        case CmajorScalar::none:
            break;
    }
}

float readCmajorScalar (CmajorScalar type, const void* source) noexcept
{
    const auto read = [source] (auto scalar)
    {
        std::memcpy (&scalar, source, sizeof (scalar));
        return static_cast<float> (scalar);
    };

    switch (type)
    {
        case CmajorScalar::float32:
            return read (float());

        case CmajorScalar::float64:
            return read (double());

        case CmajorScalar::integer32:
            return read (int32());

        case CmajorScalar::integer64:
            return read (int64());

        case CmajorScalar::boolean:
            return read (uint8()) != 0.0f ? 1.0f : 0.0f;

        case CmajorScalar::none:
            break;
    }

    return 0.0f;
}

float getCmajorNumber (const var& annotation, const char* name, float fallback)
{
    const auto& value = annotation[name];
    return value.isVoid() ? fallback : static_cast<float> (value);
}

AudioParameter::ParameterUnit getCmajorUnit (const String& unit)
{
    if (unit == "dB")
        return AudioParameter::ParameterUnit::Decibels;

    if (unit == "Hz")
        return AudioParameter::ParameterUnit::Hertz;

    if (unit == "%")
        return AudioParameter::ParameterUnit::Percent;

    if (unit == "ms")
        return AudioParameter::ParameterUnit::Milliseconds;

    if (unit == "s")
        return AudioParameter::ParameterUnit::Seconds;

    return AudioParameter::ParameterUnit::Custom;
}

// Stable across builds, as hosts store it: FNV-1a of the endpoint ID
uint32 getCmajorHostParameterID (const String& endpointID) noexcept
{
    uint32 hash = 2166136261u;

    for (auto* text = endpointID.toRawUTF8(); *text != 0; ++text)
        hash = (hash ^ static_cast<uint8> (*text)) * 16777619u;

    return hash & AudioParameter::maximumHostParameterID;
}

// The `text` of a parameter: %d and %f print the value, with an optional + for the sign and a
// number of digits, the decimal places of %f: at most that many, or exactly with a leading 0
String formatCmajorValue (const std::string& format, float value)
{
    std::string result;

    for (size_t index = 0; index < format.size(); ++index)
    {
        if (format[index] != '%')
        {
            result += format[index];
            continue;
        }

        auto position = index + 1;
        const auto peek = [&]
        {
            return position < format.size() ? format[position] : '\0';
        };

        const auto showSign = peek() == '+';
        if (showSign)
            ++position;

        const auto exactDigits = peek() == '0';

        int digits = 0;
        for (; peek() >= '0' && peek() <= '9'; ++position)
            digits = digits * 10 + (peek() - '0');

        char number[64] = {};

        if (peek() == 'd')
        {
            std::snprintf (number, sizeof (number), showSign ? "%+0*lld" : "%0*lld", exactDigits ? digits : 0, static_cast<int64> (std::llround (value)));
        }
        else if (peek() == 'f')
        {
            std::snprintf (number, sizeof (number), showSign ? "%+.*f" : "%.*f", digits > 0 ? digits : 2, static_cast<double> (value));
        }
        else
        {
            result += '%';
            continue;
        }

        std::string text (number);
        if (peek() == 'f' && ! exactDigits)
        {
            text.erase (text.find_last_not_of ('0') + 1);
            if (text.back() == '.')
                text.pop_back();
        }

        result += text;
        index = position;
    }

    return String::fromUTF8 (result.c_str());
}

AudioParameter::Ptr makeCmajorParameter (const var& endpoint, CmajorScalar type, bool isMeter, std::unordered_set<uint32>& hostParameterIDs)
{
    const auto endpointID = endpoint["endpointID"].toString();
    const auto& annotation = endpoint["annotation"];
    const auto name = annotation["name"].toString();
    const auto text = annotation["text"].toString();
    const auto unit = annotation["unit"].toString();
    const auto isBoolean = type == CmajorScalar::boolean || static_cast<bool> (annotation["boolean"]);
    const auto isInteger = type == CmajorScalar::integer32 || type == CmajorScalar::integer64;

    StringArray options;
    if (text.containsChar ('|'))
    {
        options = StringArray::fromTokens (text, "|", "");
        options.trim();
    }
    else if (isBoolean)
    {
        options = StringArray ("Off", "On");
    }

    auto minimum = getCmajorNumber (annotation, "min", 0.0f);
    auto maximum = getCmajorNumber (annotation, "max", 1.0f);
    auto interval = getCmajorNumber (annotation, "step", isInteger ? 1.0f : 0.0f);

    if (isBoolean)
    {
        minimum = 0.0f;
        maximum = 1.0f;
    }
    else if (! options.isEmpty() && ! (annotation.hasProperty ("min") && annotation.hasProperty ("max")))
    {
        minimum = 0.0f;
        maximum = static_cast<float> (options.size() - 1);
    }

    if (maximum <= minimum)
        maximum = minimum + 1.0f;

    // Options are spread over the range, one per step
    if (! options.isEmpty())
        interval = (maximum - minimum) / static_cast<float> (jmax (1, options.size() - 1));

    NormalisableRange<float> range (minimum, maximum, interval);
    if (const auto middle = getCmajorNumber (annotation, "mid", minimum); middle > minimum && middle < maximum)
        range.setSkewForCentre (middle);

    // Two IDs hashing alike is unlikely: the one built later takes the next free ID
    auto hostParameterID = getCmajorHostParameterID (endpointID);
    while (! hostParameterIDs.insert (hostParameterID).second)
        hostParameterID = (hostParameterID + 1) & AudioParameter::maximumHostParameterID;

    AudioParameterBuilder builder;
    builder.withID (endpointID)
        .withName (name.isNotEmpty() ? name : endpointID)
        .withHostID (hostParameterID)
        .withRange (range)
        .withDefault (getCmajorNumber (annotation, "init", minimum))
        .withModulePath (annotation["group"].toString())
        .withStepped (interval > 0.0f)
        .withEnum (! options.isEmpty())
        .withAutomatable (! annotation.hasProperty ("automatable") || static_cast<bool> (annotation["automatable"]));

    if (unit.isNotEmpty())
        builder.withUnit (getCmajorUnit (unit), unit);

    if (isMeter)
        builder.withCategory (AudioParameter::Category::OtherMeter);

    builder.withValueToString ([options, minimum, interval, isInteger, unit, format = options.isEmpty() ? text.toStdString() : std::string()] (float value) -> String
    {
        if (! options.isEmpty())
            return options[jlimit (0, options.size() - 1, roundToInt ((value - minimum) / interval))];

        if (! format.empty())
            return formatCmajorValue (format, value);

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

template <typename SampleType>
void interleaveCmajorChannel (const float* source, void* frames, int channel, int numChannels, int numFrames) noexcept
{
    auto* destination = static_cast<SampleType*> (frames) + channel;

    for (int frame = 0; frame < numFrames; ++frame)
        destination[frame * numChannels] = source != nullptr ? static_cast<SampleType> (source[frame]) : SampleType (0);
}

template <typename SampleType>
void deinterleaveCmajorChannel (const void* frames, float* destination, int channel, int numChannels, int numFrames) noexcept
{
    const auto* source = static_cast<const SampleType*> (frames) + channel;

    for (int frame = 0; frame < numFrames; ++frame)
        destination[frame] = static_cast<float> (source[frame * numChannels]);
}

} // namespace

//==============================================================================

class CmajorProcessor::Engine
{
public:
    explicit Engine (const CmajorProgram& program);

    void prepare (double sampleRate);
    void reset();
    void process (AudioProcessContext<float>& context);
    void dispatchOutputEvents (const OutputEventCallback& callback);

    String name;
    AudioBusLayout busLayout;
    std::vector<AudioParameter::Ptr> parameters;
    int latency = 0;

private:
    struct Stream
    {
        uint32 handle = 0;
        int numChannels = 0;
        bool isDouble = false;
    };

    struct Input
    {
        uint32 handle = 0;
        CmajorScalar type = CmajorScalar::none;
        bool isEvent = false;
        int32 rampFrames = 0;
        AudioParameter::Ptr parameter;
        float sentValue = 0.0f;
        bool wasSent = false;
    };

    struct Meter
    {
        uint32 handle = 0;
        CmajorScalar type = CmajorScalar::none;
        bool isEvent = false;
        AudioParameter::Ptr parameter;
    };

    struct EventOutput
    {
        uint32 handle = 0;
        String endpointID;
    };

    struct EventHeader
    {
        uint32 endpoint = 0;
        uint32 type = 0;
        uint32 size = 0;
    };

    static constexpr size_t eventHeaderSize = sizeof (EventHeader);

    void sendEverythingAgain() noexcept;
    void sendParameters();
    void sendTimeline (AudioPlayHead* playHead);
    void sendMidi (const MidiMessageMetadata& event);
    void render (AudioProcessContext<float>& context, int position, int numFrames);
    void readOutputEvents (int position);
    void queueOutputEvent (size_t endpoint, const CmajorProgram::OutputEvent& event);

    template <typename Function>
    void forEachOutputEvent (uint32 handle, Function&& function)
    {
        const auto numEvents = jmin (performer->getNumOutputEvents (handle), eventBufferSize);

        for (uint32 index = 0; index < numEvents; ++index)
            function (performer->readOutputEvent (handle, index, scalarData.data()));

        performer->resetOutputEvents (handle);
    }

    std::unique_ptr<CmajorProgram::Performer> performer;
    int maxFramesPerBlock = 1;
    uint32 eventBufferSize = 0;
    bool canRender = false;

    std::vector<Stream> inputStreams;
    std::vector<Stream> outputStreams;
    std::vector<uint32> midiInputs;
    std::vector<uint32> midiOutputs;
    std::vector<Input> inputs;
    std::vector<Meter> meters;
    std::vector<EventOutput> eventOutputs;

    uint32 tempoInput = 0;
    uint32 timeSignatureInput = 0;
    uint32 transportInput = 0;
    uint32 positionInput = 0;
    float sentTempo = -1.0f;
    std::array<int32, 2> sentTimeSignature {};
    int32 sentTransport = -1;

    std::vector<uint8> frameData;
    std::vector<uint8> scalarData;
    MidiBuffer midiOutput;

    AbstractFifo eventFifo { 256 };
    size_t eventSlotSize = 0;
    std::vector<uint8> eventSlots;
};

//==============================================================================

CmajorProcessor::Engine::Engine (const CmajorProgram& program)
    : performer (program.createPerformer())
    , maxFramesPerBlock (static_cast<int> (jmax (uint32 (1), program.maxFramesPerBlock)))
    , eventBufferSize (program.eventBufferSize)
{
    const auto details = JSON::parse (program.details);

    name = details["mainProcessor"].toString();
    latency = roundToInt (program.latency);

    std::vector<AudioBus> inputBuses, outputBuses;
    std::unordered_set<uint32> hostParameterIDs;
    int maxChannels = 1;

    const auto addStream = [&maxChannels] (std::vector<Stream>& streams, std::vector<AudioBus>& buses, AudioBus::Direction direction, const var& endpoint, uint32 handle)
    {
        const auto& dataType = endpoint["dataType"];
        const auto numChannels = jmax (1, static_cast<int> (endpoint["numAudioChannels"]));
        const auto isDouble = dataType["type"].toString() == "float64" || dataType["element"]["type"].toString() == "float64";
        const auto role = streams.empty() ? AudioBus::Role::Main : AudioBus::Role::Auxiliary;

        buses.emplace_back (endpoint["endpointID"].toString(), AudioBus::Type::Audio, direction, numChannels, role);
        streams.push_back ({ handle, numChannels, isDouble });
        maxChannels = jmax (maxChannels, numChannels);
    };

    for (const auto& endpoint : details["inputs"])
    {
        const auto handle = performer->getEndpointHandle (endpoint["endpointID"].toString());
        const auto purpose = endpoint["purpose"].toString();
        const auto type = getCmajorScalar (endpoint["dataType"]);

        if (handle == 0)
            continue;

        if (purpose == "audio in")
        {
            addStream (inputStreams, inputBuses, AudioBus::Direction::Input, endpoint, handle);
        }
        else if (purpose == "midi in")
        {
            midiInputs.push_back (handle);
        }
        else if (purpose == "tempo")
        {
            tempoInput = handle;
        }
        else if (purpose == "time signature")
        {
            timeSignatureInput = handle;
        }
        else if (purpose == "transport state")
        {
            transportInput = handle;
        }
        else if (purpose == "timeline position")
        {
            positionInput = handle;
        }
        else if (purpose == "parameter" && type != CmajorScalar::none)
        {
            Input input;
            input.handle = handle;
            input.type = type;
            input.isEvent = endpoint["endpointType"].toString() == "event";
            input.rampFrames = static_cast<int32> (getCmajorNumber (endpoint["annotation"], "rampFrames", 0.0f));
            input.parameter = makeCmajorParameter (endpoint, type, false, hostParameterIDs);

            parameters.push_back (input.parameter);
            inputs.push_back (std::move (input));
        }
    }

    for (const auto& endpoint : details["outputs"])
    {
        const auto endpointID = endpoint["endpointID"].toString();
        const auto handle = performer->getEndpointHandle (endpointID);
        const auto purpose = endpoint["purpose"].toString();
        const auto endpointType = endpoint["endpointType"].toString();
        const auto type = getCmajorScalar (endpoint["dataType"]);

        if (handle == 0)
            continue;

        if (purpose == "audio out")
        {
            addStream (outputStreams, outputBuses, AudioBus::Direction::Output, endpoint, handle);
        }
        else if (purpose == "midi out")
        {
            midiOutputs.push_back (handle);
        }
        else if (endpointType != "stream" && type != CmajorScalar::none)
        {
            Meter meter;
            meter.handle = handle;
            meter.type = type;
            meter.isEvent = endpointType == "event";
            meter.parameter = makeCmajorParameter (endpoint, type, true, hostParameterIDs);

            parameters.push_back (meter.parameter);
            meters.push_back (std::move (meter));
        }
        else if (endpointType == "event")
        {
            eventOutputs.push_back ({ handle, endpointID });
        }
    }

    if (! midiInputs.empty())
        inputBuses.emplace_back ("MIDI In", AudioBus::Type::Midi, AudioBus::Direction::Input, 0);

    if (! midiOutputs.empty())
        outputBuses.emplace_back ("MIDI Out", AudioBus::Type::Midi, AudioBus::Direction::Output, 0);

    busLayout = AudioBusLayout (std::move (inputBuses), std::move (outputBuses));

    frameData.resize (static_cast<size_t> (maxFramesPerBlock) * static_cast<size_t> (maxChannels) * sizeof (double));
    scalarData.resize (jmax (size_t (8), static_cast<size_t> (program.maxOutputEventSize)));
    midiOutput.ensureSize (2048);

    eventSlotSize = eventHeaderSize + scalarData.size();
    eventSlots.resize (eventSlotSize * static_cast<size_t> (eventFifo.getTotalSize()));
}

//==============================================================================

void CmajorProcessor::Engine::prepare (double sampleRate)
{
    // The generated class refuses a rate above its maximum: silence is rendered then
    canRender = sampleRate <= performer->getMaxSampleRate();

    if (canRender)
        performer->initialise (Random::getSystemRandom().nextInt (0xfffff) + 1, sampleRate);

    sendEverythingAgain();
}

void CmajorProcessor::Engine::reset()
{
    if (canRender)
        performer->reset();

    sendEverythingAgain();
}

void CmajorProcessor::Engine::sendEverythingAgain() noexcept
{
    for (auto& input : inputs)
        input.wasSent = false;

    sentTempo = -1.0f;
    sentTimeSignature = {};
    sentTransport = -1;
}

//==============================================================================

void CmajorProcessor::Engine::process (AudioProcessContext<float>& context)
{
    const auto numSamples = context.audio.getNumSamples();

    if (! canRender)
    {
        context.audio.clear();
        context.midi.clear();
        return;
    }

    sendParameters();
    sendTimeline (context.playHead);

    auto midiEvent = context.midi.begin();
    const auto midiEnd = context.midi.end();

    // A block is rendered in chunks: of the size the program allows, and starting at each MIDI event
    for (int position = 0; position < numSamples;)
    {
        auto numFrames = jmin (numSamples - position, maxFramesPerBlock);

        if (! midiInputs.empty())
        {
            for (; midiEvent != midiEnd && (*midiEvent).samplePosition <= position; ++midiEvent)
                sendMidi (*midiEvent);

            if (midiEvent != midiEnd)
                numFrames = jmin (numFrames, (*midiEvent).samplePosition - position);
        }

        render (context, position, numFrames);
        position += numFrames;
    }

    for (auto& meter : meters)
    {
        if (meter.isEvent)
            continue;

        performer->copyOutputValue (meter.handle, scalarData.data());
        meter.parameter->setValue (readCmajorScalar (meter.type, scalarData.data()));
    }

    context.midi.clear();
    context.midi.addEvents (midiOutput, 0, numSamples, 0);
    midiOutput.clear();
}

void CmajorProcessor::Engine::sendParameters()
{
    for (auto& input : inputs)
    {
        const auto value = input.parameter->getValue();
        if (input.wasSent && value == input.sentValue)
            continue;

        writeCmajorScalar (input.type, value, scalarData.data());

        if (input.isEvent)
            performer->addEvent (input.handle, scalarData.data());
        else
            performer->setValue (input.handle, scalarData.data(), input.wasSent ? input.rampFrames : 0);

        input.sentValue = value;
        input.wasSent = true;
    }
}

void CmajorProcessor::Engine::sendTimeline (AudioPlayHead* playHead)
{
    if (playHead == nullptr || (tempoInput | timeSignatureInput | transportInput | positionInput) == 0)
        return;

    const auto info = playHead->getPosition();
    if (! info.has_value())
        return;

    if (const auto bpm = info->getBpm(); tempoInput != 0 && bpm.has_value() && static_cast<float> (*bpm) != sentTempo)
    {
        sentTempo = static_cast<float> (*bpm);
        performer->addEvent (tempoInput, &sentTempo);
    }

    if (const auto signature = info->getTimeSignature(); timeSignatureInput != 0 && signature.has_value())
    {
        const std::array<int32, 2> packed { signature->numerator, signature->denominator };

        if (packed != sentTimeSignature)
        {
            sentTimeSignature = packed;
            performer->addEvent (timeSignatureInput, sentTimeSignature.data());
        }
    }

    if (transportInput != 0)
    {
        const int32 flags = (info->getIsPlaying() ? 1 : 0) | (info->getIsRecording() ? 2 : 0) | (info->getIsLooping() ? 4 : 0);

        if (flags != sentTransport)
        {
            sentTransport = flags;
            performer->addEvent (transportInput, &sentTransport);
        }
    }

    if (positionInput != 0)
    {
        struct Position
        {
            int64 frame;
            double quarterNote;
            double barStartQuarterNote;
        };

        static_assert (sizeof (Position) == 24, "std::timeline::Position is packed as 3 values of 8 bytes");

        const Position packed {
            static_cast<int64> (info->getTimeInSamples().value_or (0)),
            info->getPpqPosition().value_or (0.0),
            info->getPpqPositionOfLastBarStart().value_or (0.0)
        };

        performer->addEvent (positionInput, &packed);
    }
}

void CmajorProcessor::Engine::sendMidi (const MidiMessageMetadata& event)
{
    // A std::midi::Message holds a short message only
    if (event.numBytes < 1 || event.numBytes > 3)
        return;

    int32 packed = 0;
    for (int index = 0; index < 3; ++index)
        packed = (packed << 8) | (index < event.numBytes ? event.data[index] : 0);

    for (const auto handle : midiInputs)
        performer->addEvent (handle, &packed);
}

void CmajorProcessor::Engine::render (AudioProcessContext<float>& context, int position, int numFrames)
{
    // A bus is read from its view when the host gives them, and from the flat buffer otherwise
    int flatChannel = 0;
    for (size_t bus = 0; bus < inputStreams.size(); ++bus)
    {
        const auto& stream = inputStreams[bus];

        for (int channel = 0; channel < stream.numChannels; ++channel, ++flatChannel)
        {
            const float* source = nullptr;
            if (! context.inputs.empty())
                source = bus < context.inputs.size() ? context.inputs[bus].getReadPointer (channel) : nullptr;
            else if (flatChannel < context.audio.getNumChannels())
                source = context.audio.getReadPointer (flatChannel);

            if (source != nullptr)
                source += position;

            if (stream.isDouble)
                interleaveCmajorChannel<double> (source, frameData.data(), channel, stream.numChannels, numFrames);
            else
                interleaveCmajorChannel<float> (source, frameData.data(), channel, stream.numChannels, numFrames);
        }

        performer->setInputFrames (stream.handle, frameData.data(), static_cast<uint32> (numFrames));
    }

    performer->advance (static_cast<uint32> (numFrames));

    flatChannel = 0;
    for (size_t bus = 0; bus < outputStreams.size(); ++bus)
    {
        const auto& stream = outputStreams[bus];

        performer->copyOutputFrames (stream.handle, frameData.data(), static_cast<uint32> (numFrames));

        for (int channel = 0; channel < stream.numChannels; ++channel, ++flatChannel)
        {
            float* destination = nullptr;
            if (! context.outputs.empty())
                destination = bus < context.outputs.size() ? context.outputs[bus].getWritePointer (channel) : nullptr;
            else if (flatChannel < context.audio.getNumChannels())
                destination = context.audio.getWritePointer (flatChannel);

            if (destination == nullptr)
                continue;

            if (stream.isDouble)
                deinterleaveCmajorChannel<double> (frameData.data(), destination + position, channel, stream.numChannels, numFrames);
            else
                deinterleaveCmajorChannel<float> (frameData.data(), destination + position, channel, stream.numChannels, numFrames);
        }
    }

    readOutputEvents (position);
}

void CmajorProcessor::Engine::readOutputEvents (int position)
{
    for (const auto handle : midiOutputs)
    {
        forEachOutputEvent (handle, [this, position] (const CmajorProgram::OutputEvent& event)
        {
            int32 packed = 0;
            std::memcpy (&packed, scalarData.data(), sizeof (packed));

            const uint8 bytes[] = { static_cast<uint8> (packed >> 16), static_cast<uint8> (packed >> 8), static_cast<uint8> (packed) };
            midiOutput.addEvent (bytes, 3, position + static_cast<int> (event.frame));
        });
    }

    for (auto& meter : meters)
    {
        if (! meter.isEvent)
            continue;

        forEachOutputEvent (meter.handle, [this, &meter] (const CmajorProgram::OutputEvent&)
        {
            meter.parameter->setValue (readCmajorScalar (meter.type, scalarData.data()));
        });
    }

    for (size_t endpoint = 0; endpoint < eventOutputs.size(); ++endpoint)
    {
        forEachOutputEvent (eventOutputs[endpoint].handle, [this, endpoint] (const CmajorProgram::OutputEvent& event)
        {
            queueOutputEvent (endpoint, event);
        });
    }
}

void CmajorProcessor::Engine::queueOutputEvent (size_t endpoint, const CmajorProgram::OutputEvent& event)
{
    const auto scope = eventFifo.write (1);
    if (scope.blockSize1 != 1)
        return;

    EventHeader header;
    header.endpoint = static_cast<uint32> (endpoint);
    header.type = event.type;
    header.size = jmin (event.size, static_cast<uint32> (scalarData.size()));

    auto* slot = eventSlots.data() + static_cast<size_t> (scope.startIndex1) * eventSlotSize;
    std::memcpy (slot, &header, eventHeaderSize);
    std::memcpy (slot + eventHeaderSize, scalarData.data(), header.size);
}

void CmajorProcessor::Engine::dispatchOutputEvents (const OutputEventCallback& callback)
{
    const auto scope = eventFifo.read (eventFifo.getNumReady());

    scope.forEach ([this, &callback] (int index)
    {
        const auto* slot = eventSlots.data() + static_cast<size_t> (index) * eventSlotSize;

        EventHeader header;
        std::memcpy (&header, slot, eventHeaderSize);

        if (callback != nullptr)
            callback (eventOutputs[header.endpoint].endpointID, header.type, slot + eventHeaderSize, header.size);
    });
}

//==============================================================================

CmajorProcessor::CmajorProcessor (const CmajorProgram& program)
    : CmajorProcessor (std::make_unique<Engine> (program))
{
}

CmajorProcessor::CmajorProcessor (std::unique_ptr<Engine> engineToUse)
    : AudioProcessor (engineToUse->name, engineToUse->busLayout)
    , engine (std::move (engineToUse))
{
    for (const auto& parameter : engine->parameters)
        addParameter (parameter);

    setLatencySamples (engine->latency);
}

CmajorProcessor::~CmajorProcessor() = default;

//==============================================================================

void CmajorProcessor::dispatchOutputEvents (const OutputEventCallback& callback)
{
    engine->dispatchOutputEvents (callback);
}

//==============================================================================

void CmajorProcessor::prepareToPlay (const AudioSpec& spec)
{
    engine->prepare (spec.sampleRate);
}

void CmajorProcessor::releaseResources()
{
}

void CmajorProcessor::processBlock (AudioProcessContext<float>& context)
{
    engine->process (context);
}

void CmajorProcessor::flush()
{
    engine->reset();
}

//==============================================================================

Result CmajorProcessor::loadStateFromDataTree (const DataTree& state)
{
    for (const auto& parameter : getParameters())
    {
        const auto id = parameter->getID();

        if (! parameter->isReadOnly() && state.hasProperty (id))
            parameter->setValue (static_cast<float> (state.getProperty (id)));
    }

    return Result::ok();
}

Result CmajorProcessor::saveStateIntoDataTree (DataTree& state)
{
    state = DataTree ("CmajorState");
    auto transaction = state.beginTransaction();

    for (const auto& parameter : getParameters())
    {
        if (! parameter->isReadOnly())
            transaction.setProperty (parameter->getID(), parameter->getValue());
    }

    return Result::ok();
}

//==============================================================================

bool CmajorProcessor::hasEditor() const
{
#if YUP_MODULE_AVAILABLE_yup_audio_gui
    return true;
#else
    return false;
#endif
}

AudioProcessorEditor* CmajorProcessor::createEditor()
{
#if YUP_MODULE_AVAILABLE_yup_audio_gui
    return new GenericAudioProcessorEditor (*this);
#else
    return nullptr;
#endif
}

} // namespace yup
