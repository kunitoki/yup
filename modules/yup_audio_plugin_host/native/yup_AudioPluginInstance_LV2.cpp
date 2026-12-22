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

// A private world keeps bundle selection independent of LV2_PATH, concurrent scans
// and the lifetime of the format that loaded the instance.
struct LV2Bundle
{
    using Node = std::unique_ptr<LilvNode, decltype (&lilv_node_free)>;

    explicit LV2Bundle (const File& file)
    {
        if (world == nullptr || ! file.isDirectory())
            return;

        const auto path = File::addTrailingSeparator (file.getFullPathName());
        Node bundle { lilv_new_file_uri (world.get(), nullptr, path.toRawUTF8()), lilv_node_free };
        if (bundle != nullptr)
        {
            lilv_world_load_bundle (world.get(), bundle.get());
            plugins = lilv_world_get_all_plugins (world.get());
        }
    }

    Node uri (const char* text) const
    {
        return { lilv_new_uri (world.get(), text), lilv_node_free };
    }

    AudioPluginDescription describe (const LilvPlugin* plugin, const String& path) const
    {
        AudioPluginDescription desc;
        desc.formatType = AudioPluginFormatType::lv2;
        desc.identifier = String::fromUTF8 (lilv_node_as_uri (lilv_plugin_get_uri (plugin)));
        desc.fileOrBundlePath = path;
        if (Node name { lilv_plugin_get_name (plugin), lilv_node_free })
            desc.name = String::fromUTF8 (lilv_node_as_string (name.get()));
        if (Node author { lilv_plugin_get_author_name (plugin), lilv_node_free })
            desc.vendor = String::fromUTF8 (lilv_node_as_string (author.get()));

        desc.isInstrument = lilv_world_ask (world.get(), lilv_plugin_get_uri (plugin),
                                            uri ("http://www.w3.org/1999/02/22-rdf-syntax-ns#type").get(),
                                            uri (LV2_CORE__InstrumentPlugin).get());
        desc.isEffect = ! desc.isInstrument;

        const auto audio = uri (LV2_CORE__AudioPort);
        const auto input = uri (LV2_CORE__InputPort);
        const auto midi = uri (LV2_MIDI__MidiEvent);
        for (uint32_t i = 0; i < lilv_plugin_get_num_ports (plugin); ++i)
        {
            const auto* port = lilv_plugin_get_port_by_index (plugin, i);
            const auto isInput = lilv_port_is_a (plugin, port, input.get());
            if (lilv_port_is_a (plugin, port, audio.get()))
                ++(isInput ? desc.numInputChannels : desc.numOutputChannels);
            else if (lilv_port_supports_event (plugin, port, midi.get()))
                ++(isInput ? desc.numMidiInputPorts : desc.numMidiOutputPorts);
        }
        return desc;
    }

    std::unique_ptr<LilvWorld, decltype (&lilv_world_free)> world { lilv_world_new(), lilv_world_free };
    const LilvPlugins* plugins = nullptr;
};

//==============================================================================

class LV2PluginInstance final : public AudioPluginInstance
{
public:
    LV2PluginInstance (const AudioPluginDescription& description, std::unique_ptr<LV2Bundle> bundleIn, const LilvPlugin* pluginIn)
        : AudioPluginInstance (description, makeLayout (description))
        , bundle (std::move (bundleIn))
        , plugin (pluginIn)
    {
        lv2_atom_forge_init (&forge, &mapFeature);
        discoverPorts();
    }

    ~LV2PluginInstance() override
    {
        releaseResources();
    }

    bool instantiate (double rate, int size)
    {
        if (rate <= 0 || size <= 0)
            return false;

        sampleRate = rate;
        blockSize = size;
        instance.reset (lilv_plugin_instantiate (plugin, rate, features));
        if (! instance)
            return false;

        for (auto& port : audioPorts)
        {
            port.samples.resize (static_cast<size_t> (size));
            lilv_instance_connect_port (instance.get(), port.index, port.samples.data());
        }
        for (auto& port : atomPorts)
            lilv_instance_connect_port (instance.get(), port.index, port.buffer.data());
        for (auto& [symbol, port] : controls)
            lilv_instance_connect_port (instance.get(), port.index, &port.value);
        return true;
    }

    void prepareToPlay (const AudioSpec& spec) override
    {
        const ScopedLock lock (getProcessLock());
        releaseResources();
        if (spec.sampleRate <= 0 || spec.maxBlockSize <= 0)
            return;
        preparePlugin (spec);

        // LV2 fixes the sample rate and buffer options at instantiation.
        if (! instance || sampleRate != spec.sampleRate || blockSize < spec.maxBlockSize)
        {
            MemoryBlock state;
            if (instance && saveStateIntoMemory (state).failed())
                return;
            if (! instantiate (spec.sampleRate, spec.maxBlockSize))
                return;
            if (! state.isEmpty() && loadStateFromMemory (state).failed())
                return;
        }

        lilv_instance_activate (instance.get());
        active = true;
    }

    void releaseResources() override
    {
        const ScopedLock lock (getProcessLock());
        if (active)
            lilv_instance_deactivate (instance.get());
        active = false;
    }

    void processBlock (AudioProcessContext<float>& context) override
    {
        ScopedNoDenormals noDenormals;
        const ScopedTryLock lock (getProcessLock());
        const int samples = context.audio.getNumSamples();
        if (! lock.isLocked() || isSuspended() || ! active || samples > blockSize || samples > getSamplesPerBlock())
            return clearPluginBlock (context);
        if (isBypassed())
            return processBlockBypassed (context);

        const auto params = getParameters();
        for (auto& property : properties)
            property.automated = false;
        for (const auto& change : context.params)
        {
            if (! isPositiveAndBelow (change.parameterIndex, static_cast<int> (params.size())))
                continue;
            if (! change.isModulation)
                params[change.parameterIndex]->setNormalizedValue (change.normalizedValue);
            if (change.parameterIndex >= firstProperty)
                properties[change.parameterIndex - firstProperty].automated = true;
        }
        for (auto& [symbol, port] : controls)
            if (port.parameter)
                port.value = port.parameter->getValue();

        for (auto& port : audioPorts)
        {
            if (! port.input)
                continue;

            const auto* src = ! context.inputs.empty() ? context.inputs[0].getReadPointer (port.channel)
                            : port.channel < context.audio.getNumChannels() ? context.audio.getReadPointer (port.channel)
                                                                          : nullptr;
            if (src != nullptr)
                std::copy_n (src, samples, port.samples.data());
            else
                std::fill_n (port.samples.data(), samples, 0.0f);
        }

        for (auto& port : atomPorts)
        {
            if (port.input)
                writeInput (port, context);
            else
                port.sequence()->atom = { atomCapacity - sizeof (LV2_Atom), forge.Chunk };
        }

        context.midi.clear();
        lilv_instance_run (instance.get(), static_cast<uint32_t> (samples));
        context.audio.setNotClear();

        for (const auto& port : audioPorts)
        {
            if (port.input)
                continue;
            auto* dst = ! context.outputs.empty() ? context.outputs[0].getWritePointer (port.channel)
                      : port.channel < context.audio.getNumChannels() ? context.audio.getWritePointer (port.channel)
                                                                    : nullptr;
            if (dst != nullptr)
                std::copy_n (port.samples.data(), samples, dst);
        }
        for (auto& port : atomPorts)
            if (! port.input)
                readOutput (port.sequence(), context);
    }

    bool hasEditor() const override { return false; }
    int getCurrentPreset() const noexcept override { return 0; }
    void setCurrentPreset (int) noexcept override {}
    int getNumPresets() const override { return 0; }
    String getPresetName (int) const override { return {}; }
    void setPresetName (int, StringRef) override {}

    Result saveStateIntoMemory (MemoryBlock& data) override
    {
        const ScopedLock lock (getProcessLock());
        if (! instance)
            return Result::fail ("No LV2 instance");

        const auto getControl = [] (const char* symbol, void* handle, uint32_t* size, uint32_t* type) -> const void*
        {
            auto& self = *static_cast<LV2PluginInstance*> (handle);
            *size = sizeof (float);
            *type = self.forge.Float;
            const auto it = self.controls.find (symbol);
            if (it == self.controls.end())
                return nullptr;
            if (it->second.parameter)
                it->second.value = it->second.parameter->getValue();
            return &it->second.value;
        };
        State state { lilv_state_new_from_instance (plugin, instance.get(), &mapFeature, nullptr, nullptr, nullptr, nullptr,
                                                    getControl, this, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE, features),
                      lilv_state_free };
        if (! state)
            return Result::fail ("Could not save LV2 state");

        std::unique_ptr<char, decltype (&lilv_free)> text {
            lilv_state_to_string (bundle->world.get(), &mapFeature, &unmapFeature, state.get(), "urn:yup:state", nullptr), lilv_free
        };
        if (! text)
            return Result::fail ("Could not serialize LV2 state");

        data = MemoryBlock (text.get(), std::strlen (text.get()));
        return Result::ok();
    }

    Result loadStateFromMemory (const MemoryBlock& data) override
    {
        const ScopedLock lock (getProcessLock());
        if (! instance || data.isEmpty())
            return Result::fail ("Missing LV2 instance or state");

        const std::string text (static_cast<const char*> (data.getData()), data.getSize());
        State state { lilv_state_new_from_string (bundle->world.get(), &mapFeature, text.c_str()), lilv_state_free };
        if (! state || ! lilv_state_get_plugin_uri (state.get())
            || ! lilv_node_equals (lilv_state_get_plugin_uri (state.get()), lilv_plugin_get_uri (plugin)))
            return Result::fail ("Invalid LV2 state");

        const auto setControl = [] (const char* symbol, void* handle, const void* value, uint32_t size, uint32_t type)
        {
            auto& self = *static_cast<LV2PluginInstance*> (handle);
            auto it = self.controls.find (symbol);
            if (it != self.controls.end() && size == sizeof (float) && type == self.forge.Float)
            {
                std::memcpy (&it->second.value, value, size);
                if (it->second.parameter)
                    it->second.parameter->setValue (it->second.value);
            }
        };
        lilv_state_restore (state.get(), instance.get(), setControl, this, 0, features);
        return Result::ok();
    }

private:
    using State = std::unique_ptr<LilvState, decltype (&lilv_state_free)>;
    static constexpr uint32_t atomCapacity = 32768;

    struct AudioPort
    {
        uint32_t index;
        bool input;
        int channel;
        std::vector<float> samples;
    };

    struct ControlPort
    {
        uint32_t index;
        float value;
        AudioParameter::Ptr parameter;
    };

    struct AtomPort
    {
        uint32_t index;
        bool input;
        bool midi;
        bool patch;
        alignas (8) std::array<uint8_t, atomCapacity> buffer {};

        LV2_Atom_Sequence* sequence() { return reinterpret_cast<LV2_Atom_Sequence*> (buffer.data()); }
    };

    static AudioBusLayout makeLayout (const AudioPluginDescription& desc)
    {
        std::vector<AudioBus> inputs, outputs;
        if (desc.numInputChannels > 0)
            inputs.emplace_back ("Input", AudioBus::Type::Audio, AudioBus::Direction::Input, desc.numInputChannels);
        if (desc.numOutputChannels > 0)
            outputs.emplace_back ("Output", AudioBus::Type::Audio, AudioBus::Direction::Output, desc.numOutputChannels);
        if (desc.numMidiInputPorts > 0)
            inputs.emplace_back ("MIDI Input", AudioBus::Type::Midi, AudioBus::Direction::Input, 1);
        if (desc.numMidiOutputPorts > 0)
            outputs.emplace_back ("MIDI Output", AudioBus::Type::Midi, AudioBus::Direction::Output, 1);
        return { std::move (inputs), std::move (outputs) };
    }

    void discoverPorts()
    {
        const auto input = bundle->uri (LV2_CORE__InputPort);
        const auto audio = bundle->uri (LV2_CORE__AudioPort);
        const auto atom = bundle->uri (LV2_ATOM__AtomPort);
        const auto control = bundle->uri (LV2_CORE__ControlPort);
        const auto midi = bundle->uri (LV2_MIDI__MidiEvent);
        const auto patch = bundle->uri (LV2_PATCH__Message);
        std::vector<float> defaults (lilv_plugin_get_num_ports (plugin));
        std::vector<float> minima (defaults.size()), maxima (defaults.size());
        lilv_plugin_get_port_ranges_float (plugin, minima.data(), maxima.data(), defaults.data());
        int inputs = 0, outputs = 0;
        for (uint32_t i = 0; i < defaults.size(); ++i)
        {
            const auto* port = lilv_plugin_get_port_by_index (plugin, i);
            const auto isInput = lilv_port_is_a (plugin, port, input.get());
            if (lilv_port_is_a (plugin, port, audio.get()))
                audioPorts.push_back ({ i, isInput, isInput ? inputs++ : outputs++, {} });
            else if (lilv_port_is_a (plugin, port, atom.get()))
                atomPorts.push_back ({ i, isInput, lilv_port_supports_event (plugin, port, midi.get()), lilv_port_supports_event (plugin, port, patch.get()) });
            else if (lilv_port_is_a (plugin, port, control.get()))
            {
                const auto* symbol = lilv_node_as_string (lilv_port_get_symbol (plugin, port));
                auto& entry = controls[symbol];
                entry.index = i;
                entry.value = std::isfinite (defaults[i]) ? defaults[i] : 0.0f;
                if (isInput && minima[i] < maxima[i])
                {
                    entry.parameter = AudioParameterBuilder().withID (symbol).withName (symbol).withRange (minima[i], maxima[i])
                                          .withDefault (jlimit (minima[i], maxima[i], entry.value)).build();
                    addParameter (entry.parameter);
                }
            }
        }

        firstProperty = static_cast<int> (getParameters().size());
        using Nodes = std::unique_ptr<LilvNodes, decltype (&lilv_nodes_free)>;
        Nodes writable { lilv_plugin_get_value (plugin, bundle->uri (LV2_PATCH__writable).get()), lilv_nodes_free };
        if (! writable)
            return;

        LILV_FOREACH (nodes, i, writable.get())
        {
            const auto* property = lilv_nodes_get (writable.get(), i);
            if (! lilv_node_is_uri (property))
                continue;
            const auto number = [&] (const char* key, float fallback)
            {
                LV2Bundle::Node node { lilv_world_get (bundle->world.get(), property, bundle->uri (key).get(), nullptr), lilv_node_free };
                return node && (lilv_node_is_float (node.get()) || lilv_node_is_int (node.get())) ? lilv_node_as_float (node.get()) : fallback;
            };
            const auto minimum = number (LV2_CORE__minimum, 0.0f);
            const auto maximum = number (LV2_CORE__maximum, 1.0f);
            if (minimum >= maximum)
                continue;
            const auto* uri = lilv_node_as_uri (property);
            const auto id = String::fromUTF8 (uri);
            const auto initial = jlimit (minimum, maximum, number (LV2_CORE__default, minimum));
            properties.push_back ({ map (uri), static_cast<int> (getParameters().size()), initial });
            addParameter (AudioParameterBuilder().withID (id).withName (id).withRange (minimum, maximum).withDefault (initial).build());
        }
    }

    void writeInput (AtomPort& port, const AudioProcessContext<float>& context)
    {
        lv2_atom_forge_set_buffer (&forge, port.buffer.data(), atomCapacity);
        LV2_Atom_Forge_Frame sequence;
        lv2_atom_forge_sequence_head (&forge, &sequence, 0);
        if (context.playHead != nullptr)
        {
            if (const auto position = context.playHead->getPosition())
            {
                lv2_atom_forge_frame_time (&forge, 0);
                LV2_Atom_Forge_Frame object;
                lv2_atom_forge_object (&forge, &object, 0, timePosition);
                lv2_atom_forge_key (&forge, timeFrame);
                lv2_atom_forge_long (&forge, position->getTimeInSamples().value_or (0));
                lv2_atom_forge_key (&forge, timeSpeed);
                lv2_atom_forge_float (&forge, position->getIsPlaying() ? 1.0f : 0.0f);
                if (const auto bpm = position->getBpm())
                {
                    lv2_atom_forge_key (&forge, timeBpm);
                    lv2_atom_forge_float (&forge, static_cast<float> (*bpm));
                }
                if (const auto signature = position->getTimeSignature())
                {
                    lv2_atom_forge_key (&forge, timeBeatsPerBar);
                    lv2_atom_forge_float (&forge, static_cast<float> (signature->numerator));
                    lv2_atom_forge_key (&forge, timeBeatUnit);
                    lv2_atom_forge_int (&forge, signature->denominator);
                }
                lv2_atom_forge_pop (&forge, &object);
            }
        }
        const auto params = getParameters();
        auto point = context.params.begin();
        const auto writeChanges = [&] (int until)
        {
            if (! port.patch)
                return;

            while (point != context.params.end() && point->sampleOffset <= until)
            {
                const auto& change = *point++;
                if (change.parameterIndex >= firstProperty && change.parameterIndex < static_cast<int> (params.size()))
                    sendProperty (properties[change.parameterIndex - firstProperty],
                                  params[change.parameterIndex]->convertToDenormalizedValue (change.normalizedValue), change.sampleOffset);
            }
        };
        if (port.patch)
            for (auto& property : properties)
                if (const auto value = params[property.index]->getValue(); ! property.automated && value != property.lastValue)
                    sendProperty (property, value, 0);

        if (port.midi)
        {
            for (const auto event : context.midi)
            {
                writeChanges (event.samplePosition);
                const auto size = static_cast<uint32_t> (event.numBytes);
                if (sizeof (LV2_Atom_Event) + lv2_atom_pad_size (size) > forge.size - forge.offset)
                    break;
                lv2_atom_forge_frame_time (&forge, event.samplePosition);
                lv2_atom_forge_atom (&forge, size, midiEvent);
                lv2_atom_forge_write (&forge, event.data, size);
            }
        }
        writeChanges (context.audio.getNumSamples() - 1);
        lv2_atom_forge_pop (&forge, &sequence);
    }

    struct Property
    {
        LV2_URID urid;
        int index;
        float lastValue;
        bool automated = false;
    };

    void sendProperty (Property& property, float value, int offset)
    {
        constexpr auto size = sizeof (LV2_Atom_Event) + sizeof (LV2_Atom_Object_Body) + 2 * (sizeof (LV2_Atom_Property_Body) + 8);
        if (forge.size - forge.offset < size)
            return;

        lv2_atom_forge_frame_time (&forge, offset);
        LV2_Atom_Forge_Frame object;
        lv2_atom_forge_object (&forge, &object, 0, patchSet);
        lv2_atom_forge_key (&forge, patchProperty);
        lv2_atom_forge_urid (&forge, property.urid);
        lv2_atom_forge_key (&forge, patchValue);
        lv2_atom_forge_float (&forge, value);
        lv2_atom_forge_pop (&forge, &object);
        property.lastValue = value;
    }

    void readOutput (const LV2_Atom_Sequence* seq, AudioProcessContext<float>& context)
    {
        if (seq->atom.type != forge.Sequence || seq->atom.size > atomCapacity - sizeof (LV2_Atom))
            return;

        auto offset = static_cast<uint32_t> (sizeof (LV2_Atom_Sequence_Body));
        while (offset + sizeof (LV2_Atom_Event) <= seq->atom.size)
        {
            const auto* event = reinterpret_cast<const LV2_Atom_Event*> (reinterpret_cast<const uint8_t*> (&seq->body) + offset);
            offset += sizeof (LV2_Atom_Event);
            if (event->body.size > seq->atom.size - offset)
                break;
            if (event->body.type == midiEvent && event->body.size > 0
                && event->time.frames >= 0 && event->time.frames < context.audio.getNumSamples())
                context.midi.addEvent (event + 1, static_cast<int> (event->body.size), static_cast<int> (event->time.frames));
            else if (event->body.type == forge.Object && event->body.size >= sizeof (LV2_Atom_Object_Body))
            {
                const auto* object = reinterpret_cast<const LV2_Atom_Object*> (&event->body);
                const LV2_Atom *key = nullptr, *value = nullptr;
                if (object->body.otype == patchSet
                    && lv2_atom_object_get (object, patchProperty, &key, patchValue, &value, 0) == 2
                    && key->type == forge.URID && key->size == sizeof (LV2_URID)
                    && value->type == forge.Float && value->size == sizeof (float))
                {
                    for (auto& property : properties)
                    {
                        if (property.urid != reinterpret_cast<const LV2_Atom_URID*> (key)->body)
                            continue;
                        property.lastValue = reinterpret_cast<const LV2_Atom_Float*> (value)->body;
                        getParameters()[property.index]->setValue (property.lastValue);
                    }
                }
            }
            offset += lv2_atom_pad_size (event->body.size);
        }
    }

    LV2_URID map (const char* uri)
    {
        const std::lock_guard lock (mapMutex);
        const auto [it, inserted] = urids.try_emplace (uri, static_cast<LV2_URID> (uris.size() + 1));
        if (inserted)
            uris.push_back (it->first.c_str());
        return it->second;
    }

    std::unique_ptr<LV2Bundle> bundle;
    const LilvPlugin* plugin;
    std::vector<AudioPort> audioPorts;
    std::vector<AtomPort> atomPorts;
    std::vector<Property> properties;
    int firstProperty = 0;
    std::map<std::string, ControlPort, std::less<>> controls;
    double sampleRate = 0;
    int32_t blockSize = 0;
    int32_t minBlock = 1;
    int32_t sequenceSize = atomCapacity;
    bool active = false;

    std::mutex mapMutex;
    std::map<std::string, LV2_URID> urids;
    std::vector<const char*> uris;
    LV2_URID_Map mapFeature { this, [] (void* h, const char* uri) { return static_cast<LV2PluginInstance*> (h)->map (uri); } };
    LV2_URID_Unmap unmapFeature { this, [] (void* h, LV2_URID id)
    {
        auto& self = *static_cast<LV2PluginInstance*> (h);
        const std::lock_guard lock (self.mapMutex);
        return id > 0 && id <= self.uris.size() ? self.uris[id - 1] : nullptr;
    } };
    LV2_Options_Option options[4] {
        { LV2_OPTIONS_INSTANCE, 0, map (LV2_BUF_SIZE__maxBlockLength), sizeof (int32_t), map (LV2_ATOM__Int), &blockSize },
        { LV2_OPTIONS_INSTANCE, 0, map (LV2_BUF_SIZE__minBlockLength), sizeof (int32_t), map (LV2_ATOM__Int), &minBlock },
        { LV2_OPTIONS_INSTANCE, 0, map (LV2_BUF_SIZE__sequenceSize), sizeof (int32_t), map (LV2_ATOM__Int), &sequenceSize },
        {}
    };
    LV2_Feature mapExtension { LV2_URID__map, &mapFeature };
    LV2_Feature unmapExtension { LV2_URID__unmap, &unmapFeature };
    LV2_Feature optionsExtension { LV2_OPTIONS__options, options };
    LV2_Feature boundedBlock { LV2_BUF_SIZE__boundedBlockLength, nullptr };
    const LV2_Feature* features[5] { &mapExtension, &unmapExtension, &optionsExtension, &boundedBlock, nullptr };
    LV2_Atom_Forge forge {};
    const LV2_URID midiEvent = map (LV2_MIDI__MidiEvent);
    const LV2_URID patchSet = map (LV2_PATCH__Set);
    const LV2_URID patchProperty = map (LV2_PATCH__property);
    const LV2_URID patchValue = map (LV2_PATCH__value);
    const LV2_URID timePosition = map (LV2_TIME__Position);
    const LV2_URID timeFrame = map (LV2_TIME__frame);
    const LV2_URID timeSpeed = map (LV2_TIME__speed);
    const LV2_URID timeBpm = map (LV2_TIME__beatsPerMinute);
    const LV2_URID timeBeatsPerBar = map (LV2_TIME__beatsPerBar);
    const LV2_URID timeBeatUnit = map (LV2_TIME__beatUnit);
    std::unique_ptr<LilvInstance, decltype (&lilv_instance_free)> instance { nullptr, lilv_instance_free };

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LV2PluginInstance)
};

//==============================================================================

AudioPluginFormatType LV2Format::getFormatType() const
{
    return AudioPluginFormatType::lv2;
}

String LV2Format::getFormatName() const
{
    return "LV2";
}

StringArray LV2Format::getFileExtensions() const
{
    return { ".lv2" };
}

FileSearchPath LV2Format::getDefaultSearchPaths() const
{
    FileSearchPath paths;

#if YUP_LINUX
    paths.add (File { "/usr/lib/lv2" });
    paths.add (File { "/usr/local/lib/lv2" });
    paths.add (File { "~/.lv2" });
#elif YUP_MAC
    paths.add (File { "/Library/Audio/Plug-Ins/LV2" });
    paths.add (File { "~/Library/Audio/Plug-Ins/LV2" });
#elif YUP_WINDOWS
    paths.add (File::getSpecialLocation (File::SpecialLocationType::commonApplicationDataDirectory).getChildFile ("LV2"));
    paths.add (File::getSpecialLocation (File::SpecialLocationType::userApplicationDataDirectory).getChildFile ("LV2"));
#endif

    return paths;
}

ResultValue<std::vector<AudioPluginDescription>> LV2Format::scanFile (const File& file)
{
    LV2Bundle bundle (file);
    if (! bundle.plugins)
        return makeResultValueFail ("Not an LV2 bundle: " + file.getFullPathName());

    std::vector<AudioPluginDescription> result;
    LILV_FOREACH (plugins, i, bundle.plugins)
    {
        const auto* plugin = lilv_plugins_get (bundle.plugins, i);
        if (lilv_plugin_verify (plugin))
            result.push_back (bundle.describe (plugin, file.getFullPathName()));
    }
    return makeResultValueOk (std::move (result));
}

ResultValue<std::unique_ptr<AudioPluginInstance>> LV2Format::loadPlugin (
    const AudioPluginDescription& description,
    const AudioPluginHostContext& context)
{
    auto bundle = std::make_unique<LV2Bundle> (File (description.fileOrBundlePath));
    if (! bundle->plugins || description.identifier.isEmpty())
        return makeResultValueFail ("Invalid LV2 bundle or identifier");

    auto uri = bundle->uri (description.identifier.toRawUTF8());
    const auto* plugin = uri ? lilv_plugins_get_by_uri (bundle->plugins, uri.get()) : nullptr;
    uri.reset();
    if (! plugin || ! lilv_plugin_verify (plugin))
        return makeResultValueFail ("Plugin not found: " + description.identifier);

    const auto desc = bundle->describe (plugin, description.fileOrBundlePath);
    auto result = std::make_unique<LV2PluginInstance> (desc, std::move (bundle), plugin);
    result->setNonRealtime (context.isNonRealtime);
    if (! result->instantiate (context.sampleRate, context.maxBlockSize))
        return makeResultValueFail ("Failed to instantiate LV2 plugin");

    return makeResultValueOk (std::move (result));
}

} // namespace yup
