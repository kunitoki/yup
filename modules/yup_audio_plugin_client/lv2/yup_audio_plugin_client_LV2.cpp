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

#include "../yup_audio_plugin_client.h"

#include "../common/yup_AudioPluginEntryPoint.h"
#include "../common/yup_AudioPluginUtilities.h"

#if ! defined(YUP_AUDIO_PLUGIN_ENABLE_LV2)
#error "YUP_AUDIO_PLUGIN_ENABLE_LV2 must be defined"
#endif

#include <lv2/core/lv2.h>
#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/atom/util.h>
#include <lv2/midi/midi.h>
#include <lv2/state/state.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/patch/patch.h>
#include <lv2/time/time.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/urid/urid.h>
#include <lv2/ui/ui.h>
#include <lv2/instance-access/instance-access.h>

#include <atomic>
#include <cstring>
#include <map>
#include <optional>
#include <vector>

//==============================================================================

extern "C" yup::AudioProcessor* YUP_AUDIO_PLUGIN_CREATE_FUNCTION();

namespace yup
{

//==============================================================================

static constexpr int lv2WrapperStateMagic = 0x564c5932; // "YLV2"
static constexpr int lv2WrapperStateVersion = 1;

//==============================================================================

/** Maps URIs through the host urid:map feature, so every URID matches the host's.

    A private table is only used when the host does not provide the features.
*/
struct UridMap
{
    explicit UridMap (const LV2_Feature* const* features)
        : map (makeMap (features))
        , unmap (makeUnmap (features))
    {
    }

    UridMap (const UridMap&) = delete;
    UridMap& operator= (const UridMap&) = delete;

    LV2_URID mapUri (const char* uri)
    {
        return uri != nullptr ? map.map (map.handle, uri) : 0;
    }

    const char* unmapUri (LV2_URID urid)
    {
        return unmap.unmap (unmap.handle, urid);
    }

private:
    template <class Feature>
    static const Feature* findFeature (const LV2_Feature* const* features, const char* uri)
    {
        for (auto* feature = features; feature != nullptr && *feature != nullptr; ++feature)
            if (std::strcmp ((*feature)->URI, uri) == 0)
                return static_cast<const Feature*> ((*feature)->data);

        return nullptr;
    }

    LV2_URID_Map makeMap (const LV2_Feature* const* features)
    {
        if (const auto* hostMap = findFeature<LV2_URID_Map> (features, LV2_URID__map); hostMap != nullptr && hostMap->map != nullptr)
            return *hostMap;

        return { this, [] (LV2_URID_Map_Handle handle, const char* uri) -> LV2_URID
                 {
                     auto& self = *static_cast<UridMap*> (handle);
                     const auto [it, inserted] = self.uriToUrid.try_emplace (String (uri), static_cast<LV2_URID> (self.uriToUrid.size() + 1));
                     if (inserted)
                         self.uridToUri[it->second] = it->first;
                     return it->second;
                 } };
    }

    LV2_URID_Unmap makeUnmap (const LV2_Feature* const* features)
    {
        if (const auto* hostUnmap = findFeature<LV2_URID_Unmap> (features, LV2_URID__unmap); hostUnmap != nullptr && hostUnmap->unmap != nullptr)
            return *hostUnmap;

        return { this, [] (LV2_URID_Unmap_Handle handle, LV2_URID urid) -> const char*
                 {
                     auto& self = *static_cast<UridMap*> (handle);
                     const auto it = self.uridToUri.find (urid);
                     return it != self.uridToUri.end() ? it->second.toRawUTF8() : nullptr;
                 } };
    }

    std::map<String, LV2_URID> uriToUrid;
    std::map<LV2_URID, String> uridToUri;

public:
    LV2_URID_Map map;
    LV2_URID_Unmap unmap;

    LV2_URID operator() (const char* uri) { return mapUri (uri); }

#define URID(name, uri) const LV2_URID name = mapUri (uri)

    URID (atom_Float, LV2_ATOM__Float);
    URID (atom_Int, LV2_ATOM__Int);
    URID (atom_URID, LV2_ATOM__URID);
    URID (atom_Long, LV2_ATOM__Long);
    URID (atom_Double, LV2_ATOM__Double);
    URID (atom_Bool, LV2_ATOM__Bool);
    URID (atom_Object, LV2_ATOM__Object);
    URID (atom_Blank, LV2_ATOM__Blank);
    URID (atom_Sequence, LV2_ATOM__Sequence);
    URID (atom_String, LV2_ATOM__String);
    URID (atom_eventTransfer, LV2_ATOM__eventTransfer);
    URID (midi_MidiEvent, LV2_MIDI__MidiEvent);
    URID (patch_Set, LV2_PATCH__Set);
    URID (patch_Get, LV2_PATCH__Get);
    URID (patch_property, LV2_PATCH__property);
    URID (patch_value, LV2_PATCH__value);
    URID (time_Position, LV2_TIME__Position);
    URID (time_frame, LV2_TIME__frame);
    URID (time_speed, LV2_TIME__speed);
    URID (time_bar, LV2_TIME__bar);
    URID (time_beat, LV2_TIME__beat);
    URID (time_beatUnit, LV2_TIME__beatUnit);
    URID (time_beatsPerBar, LV2_TIME__beatsPerBar);
    URID (time_beatsPerMinute, LV2_TIME__beatsPerMinute);
    URID (bufs_maxBlockLength, LV2_BUF_SIZE__maxBlockLength);
    URID (bufs_minBlockLength, LV2_BUF_SIZE__minBlockLength);
    URID (bufs_sequenceSize, LV2_BUF_SIZE__sequenceSize);
    URID (state_StateChanged, LV2_STATE__StateChanged);

#undef URID
};

//==============================================================================

enum class NonAudioPort
{
    seqInput,
    seqOutput,
    latencyOutput,
    freeWheelingInput,
    enabledInput,
    count
};

static constexpr int kNumNonAudioPorts = static_cast<int> (NonAudioPort::count);

//==============================================================================

struct PortIndices
{
    int numInputChannels = 0;
    int numOutputChannels = 0;

    int getAudioInputPort (int index) const noexcept { return index; }

    int getAudioOutputPort (int index) const noexcept { return index + numInputChannels; }

    int getMaxAudioPortIndex() const noexcept { return numInputChannels + numOutputChannels; }

    int getPortIndexFor (NonAudioPort p) const noexcept { return getMaxAudioPortIndex() + static_cast<int> (p); }
};

//==============================================================================

static void midiBufferToAtomSequence (const MidiBuffer& midi, LV2_Atom_Forge* forge, LV2_URID midiEventUrid)
{
    for (const auto& meta : midi)
    {
        const auto size = static_cast<uint32_t> (meta.numBytes);
        if (sizeof (LV2_Atom_Event) + lv2_atom_pad_size (size) > forge->size - forge->offset)
            break;

        lv2_atom_forge_frame_time (forge, static_cast<int64_t> (meta.samplePosition));
        lv2_atom_forge_atom (forge, size, midiEventUrid);
        lv2_atom_forge_write (forge, meta.data, size);
    }
}

//==============================================================================

class AudioPluginProcessorLV2 : private AudioProcessorBase::Listener
{
public:
    AudioPluginProcessorLV2 (double sampleRate,
                             const char* bundlePath,
                             const LV2_Feature* const* features)
        : urids (features)
        , sampleRate (sampleRate)
    {
        ignoreUnused (bundlePath);

        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "instantiate requested: sampleRate=" << String (sampleRate) << ", bundlePath=" << String (bundlePath != nullptr ? bundlePath : "<null>"));

        processFeatures (features);
        lv2_atom_forge_init (&outputForge, &urids.map);

        processor.reset (yup::createPluginProcessorForWrapper (yup::AudioPluginWrapperType::lv2, ::YUP_AUDIO_PLUGIN_CREATE_FUNCTION));
        jassert (processor != nullptr);

        if (processor == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "createPluginProcessor returned null");
            return;
        }

        processorBypass.attach (*processor);

        numInputChannels = processor->getBusLayout().getNumAudioInputChannels();
        numOutputChannels = processor->getBusLayout().getNumAudioOutputChannels();

        // Pre-allocate per-bus view storage so run() never allocates
        inputBusViews.reserve (static_cast<size_t> (processor->getNumAudioInputs()));
        outputBusViews.reserve (static_cast<size_t> (processor->getNumAudioOutputs()));
        inputChannelPtrStorage.resize (static_cast<size_t> (numInputChannels));
        outputChannelPtrStorage.resize (static_cast<size_t> (numOutputChannels));
        audioPorts.assign (static_cast<size_t> (PortIndices { numInputChannels, numOutputChannels }.getMaxAudioPortIndex()), nullptr);

        // Build parameter Urid maps
        const auto params = processor->getParameters();
        lastSentValues.resize (params.size(), -1.0f);

        for (std::size_t i = 0; i < params.size(); ++i)
        {
            const auto hostId = processor->getHostParameterID (*params[i]);
            const auto uri = String (YupPlugin_LV2URI) + ":param_" + String (static_cast<int> (hostId));
            const auto urid = urids.mapUri (uri.toRawUTF8());
            paramUridToIndex[urid] = i;
            indexToParamUrid[static_cast<int> (i)] = urid;
        }

        // Setup state URIs
        stateUri = String (YupPlugin_LV2URI) + ":state";
        stateUrid = urids (stateUri.toRawUTF8());

        programUri = String (YupPlugin_LV2URI) + ":program";
        programUrid = urids (programUri.toRawUTF8());

        // Setup state interface
        stateInterface.save = stateSave;
        stateInterface.restore = stateRestore;

        prepare();

        processor->addListener (this);

        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "created processor instance: wrapper=" << describePointer (this) << ", processor=" << describePointer (processor.get()) << ", inputs=" << String (numInputChannels) << ", outputs=" << String (numOutputChannels) << ", parameters=" << String (static_cast<int> (params.size())) << ", maxBlockSize=" << String (maxBlockSize));
    }

    ~AudioPluginProcessorLV2() override
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "destroying processor instance: wrapper=" << describePointer (this) << ", processor=" << describePointer (processor.get()));

        if (processor != nullptr)
        {
            processor->removeListener (this);
            processor.reset();
        }
    }

    void connectPort (uint32_t port, void* data)
    {
        PortIndices indices { numInputChannels, numOutputChannels };

        if (port == static_cast<uint32_t> (indices.getPortIndexFor (NonAudioPort::seqInput)))
        {
            inputSequence = static_cast<const LV2_Atom_Sequence*> (data);
        }
        else if (port == static_cast<uint32_t> (indices.getPortIndexFor (NonAudioPort::seqOutput)))
        {
            outputSequence = static_cast<LV2_Atom_Sequence*> (data);
        }
        else if (port == static_cast<uint32_t> (indices.getPortIndexFor (NonAudioPort::latencyOutput)))
        {
            latencyPort = static_cast<float*> (data);
        }
        else if (port == static_cast<uint32_t> (indices.getPortIndexFor (NonAudioPort::freeWheelingInput)))
        {
            freeWheelingPort = static_cast<const float*> (data);
        }
        else if (port == static_cast<uint32_t> (indices.getPortIndexFor (NonAudioPort::enabledInput)))
        {
            enabledPort = static_cast<const float*> (data);
        }
        else if (port < audioPorts.size())
        {
            audioPorts[port] = static_cast<float*> (data);
        }
    }

    void activate()
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "activate requested: sampleRate=" << String (sampleRate) << ", maxBlockSize=" << String (maxBlockSize));

        if (processor == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "activate skipped: processor is null");
            return;
        }

        processor->setPlaybackConfiguration (static_cast<float> (sampleRate), maxBlockSize);
        audioBuffer.setSize (jmax (numInputChannels, numOutputChannels), maxBlockSize, false, true, false);
        parameterChanges.reserve (getDefaultParameterChangeCapacity (*processor));
    }

    void run (uint32_t numSamples)
    {
        if (processor == nullptr)
            return;

        midiEvents.clear();
        playHead.invalidate();
        parameterChanges.clear();

        // The plugin requires bufsz:boundedBlockLength, so hosts never exceed maxBlockLength
        jassert (static_cast<int> (numSamples) <= maxBlockSize);

        const int numSamplesInt = static_cast<int> (numSamples);
        audioBuffer.setSize (jmax (numInputChannels, numOutputChannels), numSamplesInt, false, true, true);
        audioBuffer.clear();

        // Parse input atom sequence
        parseInputSequence (numSamplesInt);

        // Copy audio inputs
        PortIndices indices { numInputChannels, numOutputChannels };
        for (int ch = 0; ch < numInputChannels; ++ch)
        {
            const auto* src = audioPorts[static_cast<std::size_t> (indices.getAudioInputPort (ch))];
            if (src != nullptr)
                audioBuffer.copyFrom (ch, 0, src, numSamplesInt);
        }

        buildInputBusViews();
        buildOutputBusViews();

        // Apply offline processing state
        if (freeWheelingPort != nullptr)
            processor->setOfflineProcessing (*freeWheelingPort > 0.5f);

        const bool isEnabled = (enabledPort == nullptr) || (*enabledPort > 0.5f);
        isBypassed = ! isEnabled;

        // Build process context and process
        AudioProcessContext<float> context { audioBuffer,
                                             midiEvents,
                                             parameterChanges,
                                             &playHead,
                                             { inputBusViews.data(), inputBusViews.size() },
                                             { outputBusViews.data(), outputBusViews.size() } };

        processAudioBlock (*processor, context, isBypassed || processorBypass.isBypassed());

        // Copy audio outputs
        for (int ch = 0; ch < numOutputChannels; ++ch)
        {
            auto* dst = audioPorts[static_cast<std::size_t> (indices.getAudioOutputPort (ch))];
            if (dst != nullptr)
            {
                const auto* src = audioBuffer.getReadPointer (ch);
                std::copy_n (src, numSamplesInt, dst);
            }
        }

        // Write output atom sequence
        writeOutputSequence();

        // Write latency
        if (latencyPort != nullptr)
            *latencyPort = static_cast<float> (processor->getLatencySamples());
    }

    // Builds one AudioBusBufferView per audio input bus from the host input
    // port buffers. Channels are consumed in bus declaration order; ports not
    // connected by the host (null) become null channel pointers so processors
    // see deterministic silence.
    void buildInputBusViews()
    {
        inputBusViews.clear();

        PortIndices indices { numInputChannels, numOutputChannels };
        int chOffset = 0;

        for (const auto& bus : processor->getBusLayout().getInputBuses())
        {
            if (bus.getType() != AudioBus::Type::Audio)
                continue;

            const int numCh = bus.getNumChannels();
            auto* chPtrs = inputChannelPtrStorage.data() + chOffset;

            for (int ch = 0; ch < numCh; ++ch)
            {
                const auto port = indices.getAudioInputPort (chOffset + ch);
                const auto* src = (chOffset + ch < numInputChannels) ? audioPorts[static_cast<std::size_t> (port)] : nullptr;
                chPtrs[ch] = src;
            }

            inputBusViews.emplace_back (chPtrs, numCh, bus.getRole());

            chOffset += numCh;
        }
    }

    // Builds one AudioBusBufferView per audio output bus pointing into the
    // in-place processing buffer, which is copied to the output ports after
    // processing (the same memory the flat AudioProcessContext::audio exposes).
    void buildOutputBusViews()
    {
        outputBusViews.clear();

        int chOffset = 0;

        for (const auto& bus : processor->getBusLayout().getOutputBuses())
        {
            if (bus.getType() != AudioBus::Type::Audio)
                continue;

            const int numCh = bus.getNumChannels();
            auto* chPtrs = outputChannelPtrStorage.data() + chOffset;

            for (int ch = 0; ch < numCh; ++ch)
                chPtrs[ch] = (chOffset + ch < numOutputChannels)
                               ? audioBuffer.getWritePointer (chOffset + ch)
                               : nullptr;

            outputBusViews.emplace_back (chPtrs, numCh, bus.getRole());

            chOffset += numCh;
        }
    }

    void deactivate()
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "deactivate requested: wrapper=" << describePointer (this));
    }

    const void* extensionData (const char* uri) const
    {
        if (std::strcmp (uri, LV2_STATE__interface) == 0)
            return &stateInterface;

        return nullptr;
    }

private:
    void processFeatures (const LV2_Feature* const* features)
    {
        bool hasOptions = false;

        // Process options
        for (auto* feature = features; feature != nullptr && *feature != nullptr; ++feature)
        {
            if (std::strcmp ((*feature)->URI, LV2_OPTIONS__options) == 0)
            {
                hasOptions = true;

                auto* options = static_cast<const LV2_Options_Option*> ((*feature)->data);
                for (auto* opt = options; opt->key != 0 && opt->value != nullptr; ++opt)
                {
                    if (opt->key == urids.bufs_maxBlockLength && opt->type == urids.atom_Int)
                        maxBlockSize = static_cast<int> (*static_cast<const int32_t*> (opt->value));
                }
            }
        }

        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "host features: options=" << String (hasOptions ? "found" : "missing") << ", maxBlockSize=" << String (maxBlockSize));
        ignoreUnused (hasOptions);
    }

    void prepare()
    {
        if (processor == nullptr)
            return;

        const auto blockSize = jmax (maxBlockSize, 256);
        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "preparing processor: sampleRate=" << String (sampleRate) << ", blockSize=" << String (blockSize));
        processor->setPlaybackConfiguration (static_cast<float> (sampleRate), blockSize);
    }

    void parseInputSequence (int numSamplesInt)
    {
        if (inputSequence == nullptr)
            return;

        const LV2_Atom_Event* iter = lv2_atom_sequence_begin (&inputSequence->body);
        while (! lv2_atom_sequence_is_end (&inputSequence->body, inputSequence->atom.size, iter))
        {
            const auto* body = &iter->body;
            const auto sampleOffset = static_cast<int> (jlimit<int64> (0, jmax (0, numSamplesInt - 1), iter->time.frames));

            // MIDI events
            if (body->type == urids.midi_MidiEvent)
            {
                const auto* data = reinterpret_cast<const uint8_t*> (iter + 1);
                const auto size = static_cast<int> (body->size);

                if (size > 0 && size <= 3)
                    midiEvents.addEvent (data, size, sampleOffset);
                else if (size > 3)
                    midiEvents.addEvent (MidiMessage (data, size), sampleOffset);
            }
            // Patch Set / Get messages
            else if (body->type == urids.atom_Object || body->type == urids.atom_Blank)
            {
                const auto* obj = reinterpret_cast<const LV2_Atom_Object*> (body);

                if (obj->body.otype == urids.patch_Set)
                {
                    const LV2_Atom *propertyAtom = nullptr, *valueAtom = nullptr;
                    LV2_Atom_Object_Query query[] = {
                        { urids.patch_property, &propertyAtom },
                        { urids.patch_value, &valueAtom },
                        LV2_ATOM_OBJECT_QUERY_END
                    };
                    lv2_atom_object_query (obj, query);

                    if (propertyAtom != nullptr && propertyAtom->size == sizeof (LV2_URID)
                        && (propertyAtom->type == urids.atom_URID || propertyAtom->type == urids.atom_Int))
                    {
                        const auto urid = reinterpret_cast<const LV2_Atom_URID*> (propertyAtom)->body;
                        handleParameterSet (urid, valueAtom, sampleOffset);
                    }
                }
                // Time:Position
                else if (obj->body.otype == urids.time_Position)
                {
                    parsePosition (obj, numSamplesInt);
                }
            }

            iter = lv2_atom_sequence_next (iter);
        }
    }

    void handleParameterSet (LV2_URID paramUrid, const LV2_Atom* valueAtom, int sampleOffset)
    {
        auto it = paramUridToIndex.find (paramUrid);
        if (it == paramUridToIndex.end())
            return;

        const auto paramIndex = static_cast<int> (it->second);
        const auto& params = processor->getParameters();

        if (! isPositiveAndBelow (paramIndex, static_cast<int> (params.size())))
            return;

        if (params[paramIndex]->isReadOnly())
            return;

        if (const auto value = readAtomNumber (valueAtom); value && std::isfinite (static_cast<float> (*value)))
        {
            const auto& param = params[paramIndex];
            param->setValue (static_cast<float> (*value));
            parameterChanges.addChange (paramIndex, param->getNormalizedValue(), sampleOffset);
        }
    }

    std::optional<double> readAtomNumber (const LV2_Atom* atom) const
    {
        if (atom == nullptr)
            return std::nullopt;

        if (atom->type == urids.atom_Float)
            return reinterpret_cast<const LV2_Atom_Float*> (atom)->body;
        if (atom->type == urids.atom_Double)
            return reinterpret_cast<const LV2_Atom_Double*> (atom)->body;
        if (atom->type == urids.atom_Int)
            return reinterpret_cast<const LV2_Atom_Int*> (atom)->body;
        if (atom->type == urids.atom_Long)
            return static_cast<double> (reinterpret_cast<const LV2_Atom_Long*> (atom)->body);
        if (atom->type == urids.atom_Bool)
            return reinterpret_cast<const LV2_Atom_Bool*> (atom)->body != 0 ? 1.0 : 0.0;

        return std::nullopt;
    }

    void parsePosition (const LV2_Atom_Object* obj, int numSamples)
    {
        const LV2_Atom *frame = nullptr, *speed = nullptr, *bar = nullptr, *beat = nullptr;
        const LV2_Atom *beatUnit = nullptr, *beatsPerBar = nullptr, *beatsPerMinute = nullptr;

        LV2_Atom_Object_Query query[] = {
            { urids.time_frame, &frame },
            { urids.time_speed, &speed },
            { urids.time_bar, &bar },
            { urids.time_beat, &beat },
            { urids.time_beatUnit, &beatUnit },
            { urids.time_beatsPerBar, &beatsPerBar },
            { urids.time_beatsPerMinute, &beatsPerMinute },
            LV2_ATOM_OBJECT_QUERY_END
        };
        lv2_atom_object_query (obj, query);

        AudioPlayHead::PositionInfo info;

        const auto numerator = readAtomNumber (beatsPerBar);
        const auto denominator = readAtomNumber (beatUnit);
        if (numerator.has_value() && denominator.has_value())
            info.setTimeSignature (AudioPlayHead::TimeSignature { static_cast<int> (*numerator), static_cast<int> (*denominator) });

        if (const auto bpm = readAtomNumber (beatsPerMinute))
            info.setBpm (*bpm);

        if (const auto beats = readAtomNumber (beat))
            info.setPpqPosition (*beats);

        if (const auto transportSpeed = readAtomNumber (speed))
            info.setIsPlaying (*transportSpeed != 0.0);

        if (const auto bars = readAtomNumber (bar))
            info.setBarCount (static_cast<int64> (*bars));

        if (const auto frames = readAtomNumber (frame))
        {
            const auto frameVal = static_cast<int64> (*frames);
            info.setTimeInSamples (frameVal);
            if (sampleRate > 0.0)
                info.setTimeInSeconds (static_cast<double> (frameVal) / sampleRate);
        }

        lastPosition = info;
        playHead.setPosition (lastPosition);
    }

    void writeOutputSequence()
    {
        if (outputSequence == nullptr)
            return;

        auto& forge = outputForge;
        lv2_atom_forge_set_buffer (&forge,
                                   reinterpret_cast<uint8_t*> (outputSequence),
                                   sizeof (LV2_Atom) + outputSequence->atom.size);

        LV2_Atom_Forge_Frame seqFrame;
        if (! lv2_atom_forge_sequence_head (&forge, &seqFrame, 0))
            return;

        // Write parameter change events
        const auto& params = processor->getParameters();
        for (std::size_t i = 0; i < params.size(); ++i)
        {
            const auto& param = params[i];
            const auto currentValue = param->getValue();

            if (currentValue != lastSentValues[static_cast<int> (i)])
            {
                constexpr auto patchSize = sizeof (LV2_Atom_Event) + sizeof (LV2_Atom_Object_Body)
                                         + 2 * (sizeof (LV2_Atom_Property_Body) + 8);
                if (forge.size - forge.offset < patchSize)
                    break;

                lastSentValues[static_cast<int> (i)] = currentValue;

                lv2_atom_forge_frame_time (&forge, 0);

                LV2_Atom_Forge_Frame objFrame;
                lv2_atom_forge_object (&forge, &objFrame, 0, urids.patch_Set);

                lv2_atom_forge_key (&forge, urids.patch_property);
                lv2_atom_forge_urid (&forge, indexToParamUrid[static_cast<int> (i)]);

                lv2_atom_forge_key (&forge, urids.patch_value);
                lv2_atom_forge_float (&forge, currentValue);

                lv2_atom_forge_pop (&forge, &objFrame);
            }
        }

        // Write state change notification
        if (forge.size - forge.offset >= sizeof (LV2_Atom_Event) + sizeof (LV2_Atom_Object_Body)
            && shouldSendStateChange.exchange (false))
        {
            lv2_atom_forge_frame_time (&forge, 0);

            LV2_Atom_Forge_Frame objFrame;
            lv2_atom_forge_object (&forge, &objFrame, 0, urids.state_StateChanged);
            lv2_atom_forge_pop (&forge, &objFrame);
        }

        if (processor->producesMidi())
            midiBufferToAtomSequence (midiEvents, &forge, urids.midi_MidiEvent);

        lv2_atom_forge_pop (&forge, &seqFrame);
    }

    void audioProcessorChanged (AudioProcessorBase* processor, const AudioProcessor::ChangeDetails& details) override
    {
        if (details.nonParameterStateChanged)
            shouldSendStateChange.store (true);
    }

    ScopedYupInitialiser_GUI scopeInitialiser;

public:
    UridMap urids;
    double sampleRate = 44100.0;
    int maxBlockSize = 1024;
    int numInputChannels = 0;
    int numOutputChannels = 0;

    std::unique_ptr<AudioProcessor> processor;
    MidiBuffer midiEvents;
    LV2_Atom_Forge outputForge {};
    AudioBuffer<float> audioBuffer { 0, 0 };
    ParameterChangeBuffer parameterChanges;

    std::vector<float*> audioPorts;
    const LV2_Atom_Sequence* inputSequence = nullptr;
    LV2_Atom_Sequence* outputSequence = nullptr;
    float* latencyPort = nullptr;
    const float* freeWheelingPort = nullptr;
    const float* enabledPort = nullptr;

    // Per-bus view state, pre-allocated at construction so run() never allocates
    std::vector<AudioBusBufferView<const float>> inputBusViews;
    std::vector<AudioBusBufferView<float>> outputBusViews;
    std::vector<const float*> inputChannelPtrStorage;
    std::vector<float*> outputChannelPtrStorage;


    std::map<LV2_URID, std::size_t> paramUridToIndex;
    std::map<int, LV2_URID> indexToParamUrid;
    std::vector<float> lastSentValues;

    String stateUri;
    LV2_URID stateUrid = 0;
    String programUri;
    LV2_URID programUrid = 0;

    bool isBypassed = false; // Host-driven through the lv2:enabled port
    WrapperBypass processorBypass;
    std::atomic<bool> shouldSendStateChange { false };
    AudioPlayHead::PositionInfo lastPosition;

    class AudioPluginPlayHeadLV2 final : public AudioPlayHead
    {
    public:
        AudioPluginPlayHeadLV2() = default;

        void invalidate() { currentPosition.reset(); }

        void setPosition (const PositionInfo& info) { currentPosition = info; }

        std::optional<PositionInfo> getPosition() const override
        {
            return currentPosition;
        }

    private:
        std::optional<PositionInfo> currentPosition;
    };

    AudioPluginPlayHeadLV2 playHead;

    // State interface
    static LV2_State_Status stateSave (LV2_State_Handle instance,
                                       LV2_State_Store_Function store,
                                       LV2_State_Handle handle,
                                       uint32_t flags,
                                       const LV2_Feature* const* features)
    {
        auto* self = static_cast<AudioPluginProcessorLV2*> (instance);

        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state save requested: wrapper=" << describePointer (self));

        if (self == nullptr || self->processor == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state save failed: wrapper=" << describePointer (self) << ", processor is null");
            return LV2_STATE_ERR_UNKNOWN;
        }

        MemoryBlock processorState;
        const auto stateResult = self->processor->saveStateIntoMemory (processorState);
        const bool hasProcessorState = stateResult.wasOk() && ! processorState.isEmpty();

        if (stateResult.failed())
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state save without processor state: " << stateResult.getErrorMessage());
        }

        const auto data = writeWrapperBypassState (lv2WrapperStateMagic,
                                                   lv2WrapperStateVersion,
                                                   self->isBypassed,
                                                   processorState,
                                                   hasProcessorState);

        const auto base64 = data.toBase64Encoding();

        const auto status = store (handle,
                                   self->stateUrid,
                                   base64.toRawUTF8(),
                                   base64.getNumBytesAsUTF8() + 1,
                                   self->urids.atom_String,
                                   LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE);

        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state save completed: processorBytes=" << String (static_cast<int64> (processorState.getSize())) << ", wrapperBytes=" << String (static_cast<int64> (data.getSize())) << ", bypassed=" << String (self->isBypassed ? "true" : "false"));

        return status;
    }

    static LV2_State_Status stateRestore (LV2_State_Handle instance,
                                          LV2_State_Retrieve_Function retrieve,
                                          LV2_State_Handle handle,
                                          uint32_t flags,
                                          const LV2_Feature* const* features)
    {
        auto* self = static_cast<AudioPluginProcessorLV2*> (instance);

        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore requested: wrapper=" << describePointer (self));

        if (self == nullptr || self->processor == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore failed: wrapper=" << describePointer (self) << ", processor is null");
            return LV2_STATE_ERR_UNKNOWN;
        }

        size_t size = 0;
        uint32_t type = 0;
        uint32_t dataFlags = 0;

        // Try program preset first
        const auto* programData = retrieve (handle, self->programUrid, &size, &type, &dataFlags);

        if (programData != nullptr && type == self->urids.atom_Int && size == sizeof (int32_t))
        {
            const auto programIndex = *static_cast<const int32_t*> (programData);

            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore program requested: program=" << String (programIndex));

            if (! isPositiveAndBelow (programIndex, self->processor->getNumPresets()))
            {
                YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore failed: program out of range, numPresets=" << String (self->processor->getNumPresets()));
                return LV2_STATE_ERR_UNKNOWN;
            }

            self->processor->setCurrentPreset (programIndex);

            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore program completed");
            return LV2_STATE_SUCCESS;
        }

        // Try full state
        const auto* data = retrieve (handle, self->stateUrid, &size, &type, &dataFlags);

        if (data == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore failed: state property not found");
            return LV2_STATE_ERR_NO_PROPERTY;
        }

        if (type != self->urids.atom_String)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore failed: unexpected state type=" << String (static_cast<int64> (type)));
            return LV2_STATE_ERR_BAD_TYPE;
        }

        String text (static_cast<const char*> (data), size);
        MemoryBlock block;
        if (! block.fromBase64Encoding (text))
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore failed: invalid base64 data, size=" << String (static_cast<int64> (size)));
            return LV2_STATE_ERR_BAD_TYPE;
        }

        const auto wrapperState = readWrapperBypassState (block, lv2WrapperStateMagic, lv2WrapperStateVersion);

        Result result = Result::ok();
        int64 processorBytes = 0;

        if (wrapperState.hasWrapperState)
        {
            self->isBypassed = wrapperState.isBypassed;

            if (wrapperState.hasProcessorState && ! wrapperState.processorState.isEmpty())
            {
                processorBytes = static_cast<int64> (wrapperState.processorState.getSize());
                result = self->processor->loadStateFromMemory (wrapperState.processorState);
            }
        }
        else
        {
            processorBytes = static_cast<int64> (block.getSize());
            result = self->processor->loadStateFromMemory (block);
        }

        YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "state restore " << String (result.wasOk() ? "completed" : "failed") << ": wrapperState=" << String (wrapperState.hasWrapperState ? "true" : "false") << ", bypassed=" << String (self->isBypassed ? "true" : "false") << ", processorBytes=" << String (processorBytes) << (result.wasOk() ? String() : ", error=" + result.getErrorMessage()));
        ignoreUnused (result, processorBytes);

        return LV2_STATE_SUCCESS;
    }

    LV2_State_Interface stateInterface = { stateSave, stateRestore };
};

//==============================================================================
// LV2 UI
//==============================================================================

/** Hosts the processor editor inside the window handed over through ui:parent.

    The UI reaches the processor through instance-access, parameter changes made in the editor
    are reported to the host by the plugin through patch:Set messages on its output port.
*/
class AudioPluginEditorLV2 final
    : public Component
    , private ComponentListener
{
public:
    AudioPluginEditorLV2 (AudioProcessor& processor, AudioProcessorEditor* editor, const LV2UI_Resize* hostResize)
        : processor (processor)
        , processorEditor (editor)
        , hostResize (hostResize)
    {
        processorEditor->setSize (processorEditor->getConstrainedSize (processorEditor->getInitialSize()).to<float>());
        addAndMakeVisible (*processorEditor);

        if (processorEditor->shouldShowResizableCorner())
        {
            resizableCorner = std::make_unique<ResizableCorner>();
            resizableCorner->constrainSize = [this] (Size<float> size)
            {
                return processorEditor->getConstrainedSize (size.to<int>()).to<float>();
            };
            addAndMakeVisible (*resizableCorner);
        }

        setSize (processorEditor->getBounds().getSize());
        processorEditor->addComponentListener (this);
    }

    ~AudioPluginEditorLV2() override
    {
        endActiveParameterGestures (&processor);

        processorEditor->removeComponentListener (this);
        setVisible (false);
        removeFromDesktop();
        resizableCorner.reset();
        removeChildComponent (processorEditor.get());
    }

    bool attachToParent (void* parentWindow)
    {
        ComponentNative::Flags flags = ComponentNative::defaultFlags & ~ComponentNative::decoratedWindow;

        if (processorEditor->shouldRenderContinuous())
            flags.set (ComponentNative::renderContinuous);

        const auto options = ComponentNative::Options()
                                 .withFlags (flags)
                                 .withResizableWindow (processorEditor->isResizable());

        addToDesktop (options, parentWindow);
        setVisible (true);
        processorEditor->attachedToNative();

        notifyHostSize();
        return isOnDesktop();
    }

    int resizeFromHost (int width, int height)
    {
        if (! processorEditor->isResizable())
            return 1;

        // Fill exactly the area the host provides, the editor is fitted inside and snapped once the user stops dragging
        {
            const ScopedValueSetter<bool> scope (hostResizing, true);
            setSize (viewScale.fromHost ({ width, height }, *this).to<float>());
        }

        hostResizeSnapper.hostResized();
        return 0;
    }

    void resized() override
    {
        fitEditorInsideBounds();

        if (! hostResizing)
            notifyHostSize();
    }

    void paint (Graphics& g) override
    {
        // Only the area left uncovered by a fitted editor needs painting
        if (processorEditor->getBounds() == getLocalBounds())
            return;

        g.setFillColor (Colors::black);
        g.fillAll();
    }

private:
    void componentResized (Component& component) override
    {
        if (fittingEditor)
            return;

        const auto editorSize = component.getBounds().getSize();
        if (editorSize != getBounds().getSize())
            setSize (editorSize);
    }

    void fitEditorInsideBounds()
    {
        const auto size = processorEditor->getConstrainedSizeToFit (getBounds().getSize().to<int>());

        const ScopedValueSetter<bool> scope (fittingEditor, true);
        processorEditor->setBounds ({ 0.0f, 0.0f, size.to<float>() });
    }

    void snapToConstrainedSize()
    {
        const auto size = processorEditor->getConstrainedSizeToFit (getBounds().getSize().to<int>()).to<float>();

        if (size != getBounds().getSize())
            setSize (size);
    }

    void notifyHostSize()
    {
        if (hostResize == nullptr || hostResize->ui_resize == nullptr || ! isOnDesktop())
            return;

        const auto size = viewScale.toHost (getBounds().getSize().to<int>(), *this);
        hostResize->ui_resize (hostResize->handle, size.getWidth(), size.getHeight());
    }

    AudioProcessor& processor;
    std::unique_ptr<AudioProcessorEditor> processorEditor;
    std::unique_ptr<ResizableCorner> resizableCorner;
    const LV2UI_Resize* hostResize = nullptr;
    WrapperViewScale viewScale;
    bool fittingEditor = false;
    bool hostResizing = false;
    HostResizeSnapper hostResizeSnapper { [this]
                                          {
                                              snapToConstrainedSize();
                                          } };
};

struct AudioPluginUILV2
{
    WrapperWindowing windowing;
    std::unique_ptr<AudioPluginEditorLV2> editor;
};

static LV2UI_Handle lv2uiInstantiate (const LV2UI_Descriptor* descriptor,
                                      const char* pluginUri,
                                      const char* bundlePath,
                                      LV2UI_Write_Function writeFunction,
                                      LV2UI_Controller controller,
                                      LV2UI_Widget* widget,
                                      const LV2_Feature* const* features)
{
    ignoreUnused (descriptor, pluginUri, bundlePath, writeFunction, controller);

    AudioPluginProcessorLV2* plugin = nullptr;
    void* parentWindow = nullptr;
    const LV2UI_Resize* hostResize = nullptr;

    for (auto* feature = features; feature != nullptr && *feature != nullptr; ++feature)
    {
        if (std::strcmp ((*feature)->URI, LV2_INSTANCE_ACCESS_URI) == 0)
            plugin = static_cast<AudioPluginProcessorLV2*> ((*feature)->data);
        else if (std::strcmp ((*feature)->URI, LV2_UI__parent) == 0)
            parentWindow = (*feature)->data;
        else if (std::strcmp ((*feature)->URI, LV2_UI__resize) == 0)
            hostResize = static_cast<const LV2UI_Resize*> ((*feature)->data);
    }

    YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "ui instantiate: plugin=" << describePointer (plugin) << ", parent=" << describePointer (parentWindow) << ", resize=" << describePointer (hostResize));

    if (plugin == nullptr || plugin->processor == nullptr || parentWindow == nullptr || widget == nullptr)
        return nullptr;

    auto ui = std::make_unique<AudioPluginUILV2>();
    ui->windowing.ensureInitialised();

    auto* processorEditor = plugin->processor->createEditor();
    if (processorEditor == nullptr)
        return nullptr;

    ui->editor = std::make_unique<AudioPluginEditorLV2> (*plugin->processor, processorEditor, hostResize);
    if (! ui->editor->attachToParent (parentWindow))
        return nullptr;

    *widget = static_cast<LV2UI_Widget> (ui->editor->getNativeHandle());
    return ui.release();
}

static void lv2uiCleanup (LV2UI_Handle handle)
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "ui cleanup: handle=" << describePointer (handle));
    delete static_cast<AudioPluginUILV2*> (handle);
}

static void lv2uiPortEvent (LV2UI_Handle, uint32_t, uint32_t, uint32_t, const void*)
{
    // The editor observes the processor directly through instance-access
}

static int lv2uiIdle (LV2UI_Handle)
{
#if YUP_LINUX
    dispatchPendingMessagesFromHostTimer();
#endif
    return 0;
}

static int lv2uiResize (LV2UI_Feature_Handle handle, int width, int height)
{
    auto* ui = static_cast<AudioPluginUILV2*> (handle);
    return ui != nullptr && ui->editor != nullptr ? ui->editor->resizeFromHost (width, height) : 1;
}

static const void* lv2uiExtensionData (const char* uri)
{
    static const LV2UI_Idle_Interface idleInterface = { lv2uiIdle };
    static const LV2UI_Resize resizeInterface = { nullptr, lv2uiResize };

    if (std::strcmp (uri, LV2_UI__idleInterface) == 0)
        return &idleInterface;

    if (std::strcmp (uri, LV2_UI__resize) == 0)
        return &resizeInterface;

    return nullptr;
}

static const LV2UI_Descriptor lv2uiDescriptor = {
    YupPlugin_LV2URI ":ui",
    lv2uiInstantiate,
    lv2uiCleanup,
    lv2uiPortEvent,
    lv2uiExtensionData
};

//==============================================================================
// LV2 Descriptor
//==============================================================================

static LV2_Handle lv2Instantiate (const LV2_Descriptor* descriptor,
                                  double sampleRate,
                                  const char* bundlePath,
                                  const LV2_Feature* const* features)
{
    auto* instance = new AudioPluginProcessorLV2 (sampleRate, bundlePath, features);
    YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "instantiated: descriptor=" << describePointer (descriptor) << ", instance=" << describePointer (instance));
    return static_cast<LV2_Handle> (instance);
}

static void lv2ConnectPort (LV2_Handle instance, uint32_t port, void* data)
{
    if (auto* self = static_cast<AudioPluginProcessorLV2*> (instance))
        self->connectPort (port, data);
}

static void lv2Activate (LV2_Handle instance)
{
    if (auto* self = static_cast<AudioPluginProcessorLV2*> (instance))
        self->activate();
}

static void lv2Run (LV2_Handle instance, uint32_t sampleCount)
{
    if (auto* self = static_cast<AudioPluginProcessorLV2*> (instance))
        self->run (sampleCount);
}

static void lv2Deactivate (LV2_Handle instance)
{
    if (auto* self = static_cast<AudioPluginProcessorLV2*> (instance))
        self->deactivate();
}

static void lv2Cleanup (LV2_Handle instance)
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "cleanup requested: instance=" << describePointer (instance));
    delete static_cast<AudioPluginProcessorLV2*> (instance);
}

static const void* lv2ExtensionData (const char* uri)
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_LV2, "extension data requested: uri=" << String (uri != nullptr ? uri : "<null>"));

    if (std::strcmp (uri, LV2_STATE__interface) == 0)
    {
        static const LV2_State_Interface stateInterface = {
            AudioPluginProcessorLV2::stateSave,
            AudioPluginProcessorLV2::stateRestore
        };
        return &stateInterface;
    }

    return nullptr;
}

static const LV2_Descriptor lv2Descriptor = {
    YupPlugin_LV2URI,
    lv2Instantiate,
    lv2ConnectPort,
    lv2Activate,
    lv2Run,
    lv2Deactivate,
    lv2Cleanup,
    lv2ExtensionData
};

} // namespace yup

//==============================================================================
// Exported entry points
//==============================================================================

extern "C" YUP_PLUGIN_ENTRY_POINT const LV2_Descriptor* lv2_descriptor (uint32_t index)
{
    return (index == 0) ? &yup::lv2Descriptor : nullptr;
}

extern "C" YUP_PLUGIN_ENTRY_POINT const LV2UI_Descriptor* lv2ui_descriptor (uint32_t index)
{
    return (index == 0) ? &yup::lv2uiDescriptor : nullptr;
}
