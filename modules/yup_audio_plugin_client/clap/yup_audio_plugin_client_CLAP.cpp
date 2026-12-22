/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

#if ! defined(YUP_AUDIO_PLUGIN_ENABLE_CLAP)
#error "YUP_AUDIO_PLUGIN_ENABLE_CLAP must be defined"
#endif

#include <array>
#include <optional>
#include <string_view>

#include <clap/clap.h>

extern "C" yup::AudioProcessor* YUP_AUDIO_PLUGIN_CREATE_FUNCTION();

namespace yup
{

//==============================================================================

std::optional<MidiMessage> clapEventToMidiMessage (const clap_event_header_t* event)
{
    const auto clampMidiChannel = [] (int channel) noexcept
    {
        return jlimit (1, 16, channel < 0 ? 1 : channel + 1);
    };

    const auto clampMidiValue = [] (double value) noexcept
    {
        if (! (value >= 0.0))
            return 0;

        if (value >= 127.0)
            return 127;

        return static_cast<int> (value);
    };

    switch (event->type)
    {
        case CLAP_EVENT_NOTE_ON:
        {
            const auto* noteEvent = reinterpret_cast<const clap_event_note_t*> (event);
            if (! isPositiveAndBelow (noteEvent->key, 128))
                return std::nullopt;

            return MidiMessage::noteOn (clampMidiChannel (noteEvent->channel),
                                        noteEvent->key,
                                        static_cast<uint8> (clampMidiValue (noteEvent->velocity * 127.0)));
        }

        case CLAP_EVENT_NOTE_OFF:
        {
            const auto* noteEvent = reinterpret_cast<const clap_event_note_t*> (event);
            if (! isPositiveAndBelow (noteEvent->key, 128))
                return std::nullopt;

            return MidiMessage::noteOff (clampMidiChannel (noteEvent->channel),
                                         noteEvent->key,
                                         static_cast<uint8> (clampMidiValue (noteEvent->velocity * 127.0)));
        }

        case CLAP_EVENT_NOTE_CHOKE:
        {
            const auto* noteEvent = reinterpret_cast<const clap_event_note_t*> (event);
            if (! isPositiveAndBelow (noteEvent->key, 128))
                return std::nullopt;

            return MidiMessage::noteOff (clampMidiChannel (noteEvent->channel), noteEvent->key);
        }

        case CLAP_EVENT_MIDI:
        {
            const auto* midiEvent = reinterpret_cast<const clap_event_midi_t*> (event);
            if (midiEvent->data[0] < 0x80)
                return std::nullopt;

            const int messageLength = MidiMessage::getMessageLengthFromFirstByte (midiEvent->data[0]);
            if (messageLength <= 0 || messageLength > 3)
                return std::nullopt;

            for (int byteIndex = 1; byteIndex < messageLength; ++byteIndex)
                if (midiEvent->data[byteIndex] >= 0x80)
                    return std::nullopt;

            return MidiMessage (midiEvent->data, messageLength);
        }

        case CLAP_EVENT_MIDI_SYSEX:
        {
            const auto* sysexEvent = reinterpret_cast<const clap_event_midi_sysex_t*> (event);
            if (sysexEvent->buffer == nullptr || sysexEvent->size == 0)
                return std::nullopt;

            return MidiMessage (sysexEvent->buffer, static_cast<int> (sysexEvent->size));
        }

        default:
            break;
    }

    return std::nullopt;
}

//==============================================================================

std::optional<NoteExpression> clapEventToNoteExpression (const clap_event_note_expression_t& event, int sampleOffset)
{
    NoteExpression expression;
    expression.sampleOffset = sampleOffset;
    expression.noteId = event.note_id;
    expression.channel = static_cast<int8> (isPositiveAndBelow (event.channel, 16) ? event.channel + 1 : -1);
    expression.key = static_cast<int8> (isPositiveAndBelow (event.key, 128) ? event.key : -1);
    expression.value = static_cast<float> (event.value);

    switch (event.expression_id)
    {
        case CLAP_NOTE_EXPRESSION_VOLUME:
            expression.type = NoteExpression::Type::volume;
            break;
        case CLAP_NOTE_EXPRESSION_PAN:
            expression.type = NoteExpression::Type::pan;
            break;
        case CLAP_NOTE_EXPRESSION_TUNING:
            expression.type = NoteExpression::Type::tuning;
            break;
        case CLAP_NOTE_EXPRESSION_VIBRATO:
            expression.type = NoteExpression::Type::vibrato;
            break;
        case CLAP_NOTE_EXPRESSION_EXPRESSION:
            expression.type = NoteExpression::Type::expression;
            break;
        case CLAP_NOTE_EXPRESSION_BRIGHTNESS:
            expression.type = NoteExpression::Type::brightness;
            break;
        case CLAP_NOTE_EXPRESSION_PRESSURE:
            expression.type = NoteExpression::Type::pressure;
            break;
        default:
            return std::nullopt;
    }

    return expression;
}

//==============================================================================

void clapEventToParameterChange (const clap_event_header_t* event, AudioProcessor& audioProcessor)
{
    if (event->type != CLAP_EVENT_PARAM_VALUE)
        return;

    const clap_event_param_value_t* paramEvent = reinterpret_cast<const clap_event_param_value_t*> (event);

    auto parameterIndex = audioProcessor.getParameterIndexByHostID (paramEvent->param_id);
    auto parameters = audioProcessor.getParameters();
    if (! isPositiveAndBelow (parameterIndex, static_cast<int> (parameters.size())))
        return;

    if (parameters[parameterIndex]->isReadOnly()
        || parameters[parameterIndex]->isPerformingChangeGesture())
    {
        return;
    }

    parameters[parameterIndex]->setValue (static_cast<float> (paramEvent->value));
}

bool addParameterModByCLAPEvent (AudioProcessor& processor,
                                 ParameterChangeBuffer& changes,
                                 const clap_event_param_mod_t* modEvent,
                                 int sampleOffset)
{
    if (modEvent->note_id != -1 || modEvent->key != -1)
        return false; // per-voice modulation needs voice infrastructure

    const auto parameters = processor.getParameters();
    const auto parameterIndex = processor.getParameterIndexByHostID (modEvent->param_id);

    if (! isPositiveAndBelow (parameterIndex, static_cast<int> (parameters.size())))
        return false;

    const auto& param = parameters[parameterIndex];

    if (! param->isModulatable() || param->isReadOnly())
        return false;

    const auto modulatedValue = jlimit (param->getMinimumValue(),
                                        param->getMaximumValue(),
                                        param->getValue() + static_cast<float> (modEvent->amount));

    return changes.addChange (parameterIndex,
                              param->convertToNormalizedValue (modulatedValue),
                              sampleOffset, true);
}

bool addParameterChangeByCLAPValue (AudioProcessor& processor,
                                    ParameterChangeBuffer& changes,
                                    uint32 hostParameterID,
                                    float value,
                                    int sampleOffset)
{
    const auto parameters = processor.getParameters();
    const auto parameterIndex = processor.getParameterIndexByHostID (hostParameterID);

    if (! isPositiveAndBelow (parameterIndex, static_cast<int> (parameters.size())))
        return false;

    if (parameters[parameterIndex]->isReadOnly()
        || parameters[parameterIndex]->isPerformingChangeGesture())
    {
        return false;
    }

    return changes.addChange (parameterIndex,
                              parameters[parameterIndex]->convertToNormalizedValue (value),
                              sampleOffset);
}

clap_param_info_flags getCLAPParameterFlags (const AudioParameter& parameter) noexcept
{
    clap_param_info_flags flags = 0;

    if (parameter.isStepped() || parameter.isEnum())
        flags |= CLAP_PARAM_IS_STEPPED;

    if (parameter.isEnum())
        flags |= CLAP_PARAM_IS_ENUM;

    if (parameter.isReadOnly())
        flags |= CLAP_PARAM_IS_READONLY;

    if (parameter.isAutomatable() && ! parameter.isReadOnly())
        flags |= CLAP_PARAM_IS_AUTOMATABLE;

    if (parameter.isModulatable())
        flags |= CLAP_PARAM_IS_MODULATABLE;

    if (parameter.isPerNoteModulatable())
        flags |= CLAP_PARAM_IS_MODULATABLE | CLAP_PARAM_IS_MODULATABLE_PER_NOTE_ID;

    if (parameter.isBypass())
        flags |= CLAP_PARAM_IS_BYPASS;

    return flags;
}

constexpr int clapWrapperStateMagic = 0x504c4359; // "YCLP"
constexpr int clapWrapperStateVersion = 1;

static bool writeAllToCLAPStream (const clap_ostream_t* stream, const void* data, size_t dataSize)
{
    const auto* bytes = static_cast<const char*> (data);
    size_t bytesWritten = 0;

    while (bytesWritten < dataSize)
    {
        const auto remaining = dataSize - bytesWritten;
        const auto written = stream->write (stream, bytes + bytesWritten, static_cast<uint64_t> (remaining));

        if (written <= 0 || static_cast<uint64_t> (written) > remaining)
            return false;

        bytesWritten += static_cast<size_t> (written);
    }

    return true;
}

//==============================================================================

/*
void pluginSyncMainToAudio (AudioProcessor& audioProcessor, const clap_output_events_t* out)
{
    auto sl = CriticalSection::ScopedLockType (plugin->syncParameters);

    for (uint32_t i = 0; i < P_COUNT; i++)
    {
        if (plugin->mainChanged[i])
        {
            plugin->parameters[i] = plugin->mainParameters[i];
            plugin->mainChanged[i] = false;

            clap_event_param_value_t event = {};
            event.header.size = sizeof(event);
            event.header.time = 0;
            event.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            event.header.type = CLAP_EVENT_PARAM_VALUE;
            event.header.flags = 0;
            event.param_id = i;
            event.cookie = NULL;
            event.note_id = -1;
            event.port_index = -1;
            event.channel = -1;
            event.key = -1;
            event.value = plugin->parameters[i];
            out->try_push(out, &event.header);
        }
    }
}

bool pluginSyncAudioToMain (AudioProcessor& audioProcessor)
{
    bool anyChanged = false;
    auto sl = CriticalSection::ScopedLockType (plugin->syncParameters);

    for (uint32_t i = 0; i < P_COUNT; i++)
    {
        if (plugin->changed[i])
        {
            plugin->mainParameters[i] = plugin->parameters[i];
            plugin->changed[i] = false;
            anyChanged = true;
        }
    }

    return anyChanged;

    return false;
}
*/

//==============================================================================

#ifdef YupPlugin_CLAP_Features
static const char* pluginFeatures[] = { YupPlugin_CLAP_Features nullptr };
#else
static const char* pluginFeatures[] = {
#if YupPlugin_IsSynth
    CLAP_PLUGIN_FEATURE_INSTRUMENT,
    CLAP_PLUGIN_FEATURE_SYNTHESIZER,
#else
    CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
#endif
#if YupPlugin_IsMono
    CLAP_PLUGIN_FEATURE_MONO,
#else
    CLAP_PLUGIN_FEATURE_STEREO,
#endif
    nullptr
};
#endif

static const clap_plugin_descriptor_t pluginDescriptor = {
    .clap_version = CLAP_VERSION_INIT,
    .id = YupPlugin_Id,
    .name = YupPlugin_Name,
    .vendor = YupPlugin_Vendor,
    .url = YupPlugin_URL,
    .manual_url = YupPlugin_URL,
    .support_url = YupPlugin_URL,
    .version = YupPlugin_Version,
    .description = YupPlugin_Description,
    .features = pluginFeatures,
};

#if YUP_MAC
static const char* const preferredApi = CLAP_WINDOW_API_COCOA;
#elif YUP_WINDOWS
static const char* const preferredApi = CLAP_WINDOW_API_WIN32;
#elif YUP_LINUX
static const char* const preferredApi = CLAP_WINDOW_API_X11;
#endif

//==============================================================================

class AudioPluginProcessorCLAP;

//==============================================================================

class AudioPluginPlayHeadCLAP final : public AudioPlayHead
{
public:
    explicit AudioPluginPlayHeadCLAP (float sampleRate, const clap_process_t* process)
        : process (process)
        , sampleRate (sampleRate)
    {
    }

    bool canControlTransport() override
    {
        return false;
    }

    void transportPlay (bool shouldSartPlaying) override
    {
        if (! canControlTransport())
            return;
    }

    void transportRecord (bool shouldStartRecording) override
    {
        if (! canControlTransport())
            return;
    }

    void transportRewind() override
    {
        if (! canControlTransport())
            return;
    }

    std::optional<PositionInfo> getPosition() const override
    {
        if (process == nullptr || process->transport == nullptr)
            return {};

        const auto& transport = *process->transport;
        PositionInfo result;

        if ((transport.flags & CLAP_TRANSPORT_HAS_SECONDS_TIMELINE) != 0)
        {
            const auto timeInSeconds = transport.song_pos_seconds / (double) CLAP_SECTIME_FACTOR;
            result.setTimeInSeconds (timeInSeconds);
            result.setTimeInSamples ((int64) (sampleRate * timeInSeconds));
        }

        if ((transport.flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0)
        {
            result.setPpqPosition (transport.song_pos_beats / (double) CLAP_BEATTIME_FACTOR);
            result.setPpqPositionOfLastBarStart (transport.bar_start / (double) CLAP_BEATTIME_FACTOR);
            result.setBarCount (transport.bar_number);
        }

        if ((transport.flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE) != 0)
            result.setTimeSignature (TimeSignature { transport.tsig_num, transport.tsig_denom });

        if ((transport.flags & CLAP_TRANSPORT_HAS_TEMPO) != 0)
            result.setBpm (transport.tempo);

        result.setIsPlaying ((transport.flags & CLAP_TRANSPORT_IS_PLAYING) != 0);
        result.setIsRecording ((transport.flags & CLAP_TRANSPORT_IS_RECORDING) != 0);
        result.setIsLooping ((transport.flags & CLAP_TRANSPORT_IS_LOOP_ACTIVE) != 0);

        if ((transport.flags & CLAP_TRANSPORT_IS_LOOP_ACTIVE) != 0)
            result.setLoopPoints (LoopPoints {
                transport.loop_start_beats / (double) CLAP_BEATTIME_FACTOR,
                transport.loop_end_beats / (double) CLAP_BEATTIME_FACTOR });

        result.setFrameRate (AudioPlayHead::fpsUnknown);

        return result;
    }

private:
    const clap_process_t* process = nullptr;
    float sampleRate = 44100.0f;
};

//==============================================================================

class AudioPluginEditorCLAP final
    : public Component
    , private AudioProcessorEditor::HostContext
    , private ComponentListener
{
public:
    AudioPluginEditorCLAP (AudioPluginProcessorCLAP* wrapper, AudioProcessorEditor* editor)
        : wrapper (wrapper)
        , processorEditor (editor)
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

        processorEditor->addComponentListener (this);
        processorEditor->setHostContext (this);
    }

    ~AudioPluginEditorCLAP() override
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "destroying editor: onDesktop=" << String (isOnDesktop() ? "true" : "false") << ", hasProcessorEditor=" << String (processorEditor != nullptr ? "true" : "false"));

        if (processorEditor != nullptr)
        {
            setVisible (false);
            removeFromDesktop();

            processorEditor->removeComponentListener (this);
            processorEditor->setHostContext (nullptr);
            resizableCorner.reset();
            removeChildComponent (processorEditor.get());
            processorEditor.reset();
        }
    }

    AudioProcessorEditor* getAudioProcessorEditor() { return processorEditor.get(); }

    void contentScaleChanged (float dpiScale) override;

    void resized() override;

    void paint (Graphics& g) override
    {
        // Only the area left uncovered by a fitted editor needs painting
        if (processorEditor == nullptr || processorEditor->getBounds() == getLocalBounds())
            return;

        g.setFillColor (Colors::black);
        g.fillAll();
    }

    /** Called after the host resized the editor, so a resizable editor snaps to its constraints once the user stops dragging. */
    void hostResized()
    {
        if (processorEditor != nullptr && processorEditor->isResizable())
            hostResizeSnapper.hostResized();
    }

private:
    bool showParameterContextMenu (const AudioParameter::Ptr& parameter, Point<float> position) override;

    void componentResized (Component& component) override
    {
        if (fittingEditor)
            return;

        const auto editorSize = component.getBounds().getSize();

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "editor componentResized: editorSize=" << editorSize.toString() << ", wrapperSize=" << getBounds().getSize().toString());

        if (editorSize != getBounds().getSize())
            setSize (editorSize);
    }

    ScopedYupInitialiser_Windowing scopeInitialiser;
    AudioPluginProcessorCLAP* wrapper = nullptr;
    std::unique_ptr<AudioProcessorEditor> processorEditor;
    std::unique_ptr<ResizableCorner> resizableCorner;
    bool fittingEditor = false;
    HostResizeSnapper hostResizeSnapper { [this]
                                          {
                                              snapToConstrainedSize();
                                          } };

    void snapToConstrainedSize();
};

//==============================================================================

class AudioPluginProcessorCLAP final
    : private AudioParameter::Listener
    , private AudioProcessor::Listener
{
public:
    AudioPluginProcessorCLAP (const clap_host_t* host);
    ~AudioPluginProcessorCLAP();

    bool initialise();
    void destroy();

    bool activate (float sampleRate, int samplesPerBlock);
    void deactivate();

    bool startProcessing();
    void stopProcessing();

    void reset();

    void registerTimer (uint32_t periodMs, clap_id* timerId);
    void unregisterTimer (clap_id timerId);

    const void* getExtension (std::string_view id);
    const clap_plugin_t* getPlugin() const;
    AudioProcessor* getProcessor() const noexcept;

    void editorResized();
    ScopedValueSetter<bool> scopedHostEditorResizing();

    bool showHostParameterContextMenu (const AudioParameter::Ptr& parameter, Point<float> editorPosition);

private:
    void addParameterListeners();
    void removeParameterListeners();
    bool ownsParameter (const AudioParameter& parameter) const;

    void parameterValueChanged (const AudioParameter::Ptr& parameter, int indexInContainer) override;
    void parameterGestureBegin (const AudioParameter::Ptr& parameter, int indexInContainer) override;
    void parameterGestureEnd (const AudioParameter::Ptr& parameter, int indexInContainer) override;

    void audioProcessorChanged (AudioProcessorBase* processor, const AudioProcessor::ChangeDetails& details) override;

    void enqueueParameterEvent (uint16 eventType, clap_id parameterId, double value = 0.0) noexcept;
    void drainParameterEvents (const clap_output_events_t* out) noexcept;
    void requestParameterFlush() const noexcept;
    void updateHostTrackInfo();
    void requestMainThreadCallback() const noexcept;
    void handleMainThreadNotifications() noexcept;
    void handleAudioThreadNotifications() noexcept;
    void addUniversalMidiPacket (const uint32* words, int numWords, int sampleOffset, MidiBuffer& midiBuffer);
    std::vector<AudioParameter::Ptr> getRemoteControlParameters() const;

    bool isCLAPAudioBusMain (uint32_t clapAudioBusIndex, bool isInput) const noexcept
    {
        return audioProcessor->getBusLayout().getAudioBusRole (static_cast<int> (clapAudioBusIndex), isInput) == AudioBus::Role::Main;
    }

    ScopedYupInitialiser_GUI scopeInitialiser;
    WrapperWindowing windowing;

    std::unique_ptr<AudioProcessor> audioProcessor;
    std::unique_ptr<AudioPluginEditorCLAP> audioPluginEditor;
    WrapperViewScale editorViewScale;

    const clap_host_t* host = nullptr;

    clap_plugin_t plugin;

    clap_plugin_note_ports_t extensionNotePorts;
    clap_plugin_audio_ports_t extensionAudioPorts;
    clap_plugin_params_t extensionParams;
    clap_plugin_state_t extensionState;
    clap_plugin_tail_t extensionTail;
    clap_plugin_latency_t extensionLatency;
    clap_plugin_timer_support_t extensionTimerSupport;
    clap_plugin_gui_t extensionGUI;
    clap_plugin_render_t extensionRender;
    clap_plugin_voice_info_t extensionVoiceInfo;
    clap_plugin_track_info_t extensionTrackInfo;
    clap_plugin_state_context_t extensionStateContext;
    clap_plugin_remote_controls_t extensionRemoteControls;

    const clap_host_params_t* hostParams = nullptr;
    const clap_host_state_t* hostState = nullptr;
    const clap_host_tail_t* hostTail = nullptr;
    const clap_host_latency_t* hostLatency = nullptr;
    const clap_host_timer_support_t* hostTimerSupport = nullptr;
    const clap_host_gui_t* hostGUI = nullptr;
    const clap_host_track_info_t* hostTrackInfo = nullptr;
    const clap_host_context_menu_t* hostContextMenu = nullptr;

    clap_id guiTimerId;
    bool hostTriggeredResizing = false;

    MidiBuffer midiEvents;
    WrapperNoteExpressions noteExpressions;
    ump::ToBytestreamConverter umpConverter { 2048 };
    ParameterChangeBuffer paramChangeBuffer;
    std::vector<AudioParameter::Ptr> listenedParameters;
    std::vector<float*> outputChannelsFloat;
    std::vector<double*> outputChannelsDouble;

    std::vector<AudioBusBufferView<const float>> inputBusViewsFloat;
    std::vector<AudioBusBufferView<float>> outputBusViewsFloat;
    std::vector<AudioBusBufferView<const double>> inputBusViewsDouble;
    std::vector<AudioBusBufferView<double>> outputBusViewsDouble;

    WrapperBypass bypass;
    std::atomic<bool> isActive { false };
    bool processingStopped = false;

    std::atomic<bool> isInsideProcessBlock { false };
    std::atomic<bool> callLatencyChangeOnNextActivate { false };
    std::atomic<bool> tailChangedPending { false };
    std::atomic<bool> stateDirtyPending { false };
    std::atomic<uint32> parameterRescanFlagsPending { 0 };

    struct QueuedParameterEvent
    {
        uint16 eventType = 0;
        clap_id parameterId = CLAP_INVALID_ID;
        double value = 0.0;
    };

    static constexpr int parameterEventQueueSize = 4096;
    AbstractFifo parameterEventFifo { parameterEventQueueSize };
    std::array<QueuedParameterEvent, parameterEventQueueSize> parameterEvents {};

    static std::atomic_int instancesCount;
};

//==============================================================================

std::atomic_int AudioPluginProcessorCLAP::instancesCount = 0;

//==============================================================================

AudioPluginProcessorCLAP* getWrapper (const clap_plugin_t* plugin)
{
    return reinterpret_cast<AudioPluginProcessorCLAP*> (plugin->plugin_data);
}

//==============================================================================

AudioPluginProcessorCLAP::AudioPluginProcessorCLAP (const clap_host_t* host)
    : host (host)
{
    jassert (host != nullptr);

    plugin.desc = &pluginDescriptor;
    plugin.plugin_data = this;

    plugin.init = [] (const clap_plugin* plugin) -> bool
    {
        return getWrapper (plugin)->initialise();
    };

    plugin.destroy = [] (const clap_plugin* plugin)
    {
        getWrapper (plugin)->destroy();
    };

    plugin.activate = [] (const clap_plugin* plugin, double sampleRate, uint32_t minimumFramesCount, uint32_t maximumFramesCount) -> bool
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "activate requested: sampleRate=" << String (sampleRate) << ", minFrames=" << String (static_cast<int64> (minimumFramesCount)) << ", maxFrames=" << String (static_cast<int64> (maximumFramesCount)));

        return getWrapper (plugin)->activate (static_cast<float> (sampleRate), static_cast<int> (maximumFramesCount));
    };

    plugin.deactivate = [] (const clap_plugin* plugin)
    {
        getWrapper (plugin)->deactivate();
    };

    plugin.start_processing = [] (const clap_plugin* plugin) -> bool
    {
        return getWrapper (plugin)->startProcessing();
    };

    plugin.stop_processing = [] (const clap_plugin* plugin)
    {
        getWrapper (plugin)->stopProcessing();
    };

    plugin.reset = [] (const clap_plugin* plugin)
    {
        getWrapper (plugin)->reset();
    };

    plugin.process = [] (const clap_plugin* plugin, const clap_process_t* process) -> clap_process_status
    {
        auto wrapper = getWrapper (plugin);

        auto& audioProcessor = *wrapper->audioProcessor;
        auto& midiBuffer = wrapper->midiEvents;

        wrapper->handleAudioThreadNotifications();
        wrapper->drainParameterEvents (process->out_events);

        auto lock = CriticalSection::ScopedTryLockType (audioProcessor.getProcessLock());
        if (! lock.isLocked() || audioProcessor.isSuspended())
        {
            for (uint32 bus = 0; bus < process->audio_outputs_count; ++bus)
            {
                const auto& output = process->audio_outputs[bus];
                for (uint32 ch = 0; ch < output.channel_count; ++ch)
                {
                    if (output.data32 != nullptr)
                        std::fill_n (output.data32[ch], process->frames_count, 0.0f);
                    else if (output.data64 != nullptr)
                        std::fill_n (output.data64[ch], process->frames_count, 0.0);
                }
            }

            return CLAP_PROCESS_CONTINUE;
        }

        jassert (process->audio_outputs_count == audioProcessor.getNumAudioOutputs());
        jassert (process->audio_inputs_count == audioProcessor.getNumAudioInputs());

        // Process incoming parameter and MIDI events (CLAP guarantees time-sorted order)
        midiBuffer.clear();
        wrapper->paramChangeBuffer.clear();
        wrapper->noteExpressions.clear();

        bool bypassed = wrapper->bypass.isBypassed();
        const auto bypassParameterID = wrapper->bypass.getHostParameterID();
        const int lastSampleOffset = jmax (0, static_cast<int> (process->frames_count) - 1);

        const uint32_t inputEventCount = process->in_events->size (process->in_events);
        for (uint32_t eventIndex = 0; eventIndex < inputEventCount; ++eventIndex)
        {
            const clap_event_header_t* event = process->in_events->get (process->in_events, eventIndex);

            if (event->space_id != CLAP_CORE_EVENT_SPACE_ID)
                continue;

            const int sampleOffset = jlimit (0, lastSampleOffset, static_cast<int> (event->time));

            if (event->type == CLAP_EVENT_PARAM_VALUE)
            {
                const auto* paramEvent = reinterpret_cast<const clap_event_param_value_t*> (event);

                if (paramEvent->param_id == bypassParameterID)
                {
                    bypassed = paramEvent->value >= 0.5;
                    wrapper->bypass.setBypassed (bypassed);
                    continue;
                }

                addParameterChangeByCLAPValue (audioProcessor,
                                               wrapper->paramChangeBuffer,
                                               paramEvent->param_id,
                                               static_cast<float> (paramEvent->value),
                                               sampleOffset);

                clapEventToParameterChange (event, audioProcessor);
            }
            else if (event->type == CLAP_EVENT_PARAM_MOD)
            {
                const auto* modEvent = reinterpret_cast<const clap_event_param_mod_t*> (event);
                addParameterModByCLAPEvent (audioProcessor, wrapper->paramChangeBuffer, modEvent, sampleOffset);
            }
            else if (event->type == CLAP_EVENT_NOTE_EXPRESSION)
            {
                if (const auto expression = clapEventToNoteExpression (*reinterpret_cast<const clap_event_note_expression_t*> (event), sampleOffset))
                    wrapper->noteExpressions.add (*expression);
            }
            else if (event->type == CLAP_EVENT_MIDI2)
            {
                const auto* midi2Event = reinterpret_cast<const clap_event_midi2_t*> (event);
                wrapper->addUniversalMidiPacket (midi2Event->data, 4, sampleOffset, midiBuffer);
            }
            else if (auto convertedEvent = clapEventToMidiMessage (event))
            {
                midiBuffer.addEvent (*convertedEvent, sampleOffset);
            }
        }

        const auto* noteExpressionBuffer = wrapper->noteExpressions.apply (midiBuffer);

        AudioPluginPlayHeadCLAP playHead (audioProcessor.getSampleRate(), process);
        auto* const playHeadPtr = process->transport != nullptr ? &playHead : nullptr;

        const bool useDoublePrecision = audioProcessor.supportsDoublePrecisionProcessing()
                                     && process->audio_outputs_count > 0
                                     && process->audio_outputs[0].data64 != nullptr;

        if (useDoublePrecision)
        {
            // Copy main input audio into matching main output buffers for effects.
            // Auxiliary (sidechain) inputs are NOT copied to outputs.
            for (uint32_t busIdx = 0; busIdx < std::min (process->audio_inputs_count, process->audio_outputs_count); ++busIdx)
            {
                if (! wrapper->isCLAPAudioBusMain (busIdx, true))
                    continue;

                const auto& inBus = process->audio_inputs[busIdx];
                const auto& outBus = process->audio_outputs[busIdx];
                const uint32_t chCount = std::min (inBus.channel_count, outBus.channel_count);

                for (uint32_t ch = 0; ch < chCount; ++ch)
                {
                    const auto* in = inBus.data64[ch];
                    auto* out = outBus.data64[ch];
                    if (in != out)
                        std::memcpy (out, in, process->frames_count * sizeof (double));
                }
            }

            wrapper->outputChannelsDouble.clear();
            for (uint32_t busIdx = 0; busIdx < process->audio_outputs_count; ++busIdx)
                for (uint32_t ch = 0; ch < process->audio_outputs[busIdx].channel_count; ++ch)
                    wrapper->outputChannelsDouble.push_back (process->audio_outputs[busIdx].data64[ch]);

            AudioBuffer<double> audioBuffer (wrapper->outputChannelsDouble.data(),
                                             static_cast<int> (wrapper->outputChannelsDouble.size()),
                                             0,
                                             static_cast<int> (process->frames_count));

            // Build per-bus input views (all input buses)
            wrapper->inputBusViewsDouble.clear();
            for (uint32_t busIdx = 0; busIdx < process->audio_inputs_count; ++busIdx)
            {
                const auto& inBus = process->audio_inputs[busIdx];
                const bool isSilent = inBus.constant_mask != 0; // CLAP silence flag
                wrapper->inputBusViewsDouble.emplace_back (
                    isSilent ? nullptr : reinterpret_cast<const double* const*> (inBus.data64),
                    static_cast<int> (inBus.channel_count),
                    audioProcessor.getBusLayout().getAudioBusRole (static_cast<int> (busIdx), true));
            }

            // Build per-bus output views (all output buses)
            wrapper->outputBusViewsDouble.clear();
            for (uint32_t busIdx = 0; busIdx < process->audio_outputs_count; ++busIdx)
            {
                const auto& outBus = process->audio_outputs[busIdx];
                wrapper->outputBusViewsDouble.emplace_back (
                    reinterpret_cast<double* const*> (outBus.data64),
                    static_cast<int> (outBus.channel_count),
                    audioProcessor.getBusLayout().getAudioBusRole (static_cast<int> (busIdx), false));
            }

            AudioProcessContext<double> context {
                audioBuffer,
                midiBuffer,
                wrapper->paramChangeBuffer,
                playHeadPtr,
                { wrapper->inputBusViewsDouble.data(), wrapper->inputBusViewsDouble.size() },
                { wrapper->outputBusViewsDouble.data(), wrapper->outputBusViewsDouble.size() }
            };
            context.noteExpressions = noteExpressionBuffer;

            wrapper->isInsideProcessBlock.store (true);
            processAudioBlock (audioProcessor, context, bypassed);
            wrapper->isInsideProcessBlock.store (false);
        }
        else
        {
            // Copy main input audio into matching main output buffers for effects.
            // Auxiliary (sidechain) inputs are NOT copied to outputs.
            for (uint32_t busIdx = 0; busIdx < std::min (process->audio_inputs_count, process->audio_outputs_count); ++busIdx)
            {
                if (! wrapper->isCLAPAudioBusMain (busIdx, true))
                    continue;

                const auto& inBus = process->audio_inputs[busIdx];
                const auto& outBus = process->audio_outputs[busIdx];
                const uint32_t chCount = std::min (inBus.channel_count, outBus.channel_count);

                for (uint32_t ch = 0; ch < chCount; ++ch)
                {
                    const auto* in = inBus.data32[ch];
                    auto* out = outBus.data32[ch];
                    if (in != out)
                        std::memcpy (out, in, process->frames_count * sizeof (float));
                }
            }

            wrapper->outputChannelsFloat.clear();
            for (uint32_t busIdx = 0; busIdx < process->audio_outputs_count; ++busIdx)
                for (uint32_t ch = 0; ch < process->audio_outputs[busIdx].channel_count; ++ch)
                    wrapper->outputChannelsFloat.push_back (process->audio_outputs[busIdx].data32[ch]);

            AudioSampleBuffer audioBuffer (wrapper->outputChannelsFloat.data(),
                                           static_cast<int> (wrapper->outputChannelsFloat.size()),
                                           0,
                                           static_cast<int> (process->frames_count));

            // Build per-bus input views (all input buses)
            wrapper->inputBusViewsFloat.clear();
            for (uint32_t busIdx = 0; busIdx < process->audio_inputs_count; ++busIdx)
            {
                const auto& inBus = process->audio_inputs[busIdx];
                const bool isSilent = inBus.constant_mask != 0; // CLAP silence flag
                wrapper->inputBusViewsFloat.emplace_back (
                    isSilent ? nullptr : reinterpret_cast<const float* const*> (inBus.data32),
                    static_cast<int> (inBus.channel_count),
                    audioProcessor.getBusLayout().getAudioBusRole (static_cast<int> (busIdx), true));
            }

            // Build per-bus output views (all output buses)
            wrapper->outputBusViewsFloat.clear();
            for (uint32_t busIdx = 0; busIdx < process->audio_outputs_count; ++busIdx)
            {
                const auto& outBus = process->audio_outputs[busIdx];
                wrapper->outputBusViewsFloat.emplace_back (
                    reinterpret_cast<float* const*> (outBus.data32),
                    static_cast<int> (outBus.channel_count),
                    audioProcessor.getBusLayout().getAudioBusRole (static_cast<int> (busIdx), false));
            }

            AudioProcessContext<float> context {
                audioBuffer,
                midiBuffer,
                wrapper->paramChangeBuffer,
                playHeadPtr,
                { wrapper->inputBusViewsFloat.data(), wrapper->inputBusViewsFloat.size() },
                { wrapper->outputBusViewsFloat.data(), wrapper->outputBusViewsFloat.size() }
            };
            context.noteExpressions = noteExpressionBuffer;

            wrapper->isInsideProcessBlock.store (true);
            processAudioBlock (audioProcessor, context, bypassed);
            wrapper->isInsideProcessBlock.store (false);
        }

        wrapper->handleAudioThreadNotifications();
        wrapper->drainParameterEvents (process->out_events);

        // Send output events back to host
        if (process->out_events != nullptr)
        {
            for (const MidiMessageMetadata metadata : midiBuffer)
            {
                const auto& message = metadata.getMessage();

                if (message.isNoteOff())
                {
                    clap_event_note_t ev = {};
                    ev.header.size = sizeof (ev);
                    ev.header.time = static_cast<uint32_t> (metadata.samplePosition);
                    ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    ev.header.type = CLAP_EVENT_NOTE_END;
                    ev.header.flags = 0;
                    ev.note_id = -1;
                    ev.key = message.getNoteNumber();
                    ev.channel = message.getChannel() - 1;
                    ev.port_index = 0;
                    process->out_events->try_push (process->out_events, &ev.header);
                }
                else if (message.getRawDataSize() > 0 && message.getRawDataSize() <= 3)
                {
                    clap_event_midi_t ev = {};
                    ev.header.size = sizeof (ev);
                    ev.header.time = static_cast<uint32_t> (metadata.samplePosition);
                    ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    ev.header.type = CLAP_EVENT_MIDI;
                    ev.header.flags = 0;
                    ev.port_index = 0;
                    std::memcpy (ev.data, message.getRawData(), static_cast<size_t> (message.getRawDataSize()));
                    process->out_events->try_push (process->out_events, &ev.header);
                }
                else if (message.isSysEx())
                {
                    clap_event_midi_sysex_t ev = {};
                    ev.header.size = sizeof (ev);
                    ev.header.time = static_cast<uint32_t> (metadata.samplePosition);
                    ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    ev.header.type = CLAP_EVENT_MIDI_SYSEX;
                    ev.header.flags = 0;
                    ev.port_index = 0;
                    ev.buffer = metadata.data;
                    ev.size = static_cast<uint32_t> (metadata.numBytes);
                    process->out_events->try_push (process->out_events, &ev.header);
                }
            }
        }

        const auto tailSamples = audioProcessor.getTailSamples();
        if (tailSamples < 0 || tailSamples == AudioProcessorBase::infiniteTailSamples)
            return CLAP_PROCESS_CONTINUE;

        if (audioProcessor.getBusLayout().getNumAudioInputChannels() == 0)
            return CLAP_PROCESS_CONTINUE_IF_NOT_QUIET;

        return CLAP_PROCESS_TAIL;
    };

    plugin.get_extension = [] (const clap_plugin* plugin, const char* id) -> const void*
    {
        return getWrapper (plugin)->getExtension (id);
    };

    plugin.on_main_thread = [] (const clap_plugin* plugin)
    {
        getWrapper (plugin)->handleMainThreadNotifications();
    };
}

//==============================================================================

AudioPluginProcessorCLAP::~AudioPluginProcessorCLAP()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "destroying processor instance: wrapper=" << describePointer (this) << ", processor=" << describePointer (audioProcessor.get()));

    endActiveParameterGestures (audioProcessor.get());
}

//==============================================================================

bool AudioPluginProcessorCLAP::initialise()
{
    jassert (audioProcessor == nullptr);

    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "init requested: wrapper=" << describePointer (this) << ", host=" << describePointer (host));

    audioProcessor.reset (yup::createPluginProcessorForWrapper (yup::AudioPluginWrapperType::clap, ::YUP_AUDIO_PLUGIN_CREATE_FUNCTION, host->name != nullptr ? host->name : ""));
    if (audioProcessor == nullptr)
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "init failed: createPluginProcessor returned null");
        return false;
    }

    bypass.attach (*audioProcessor);

    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "created processor instance: wrapper=" << describePointer (this) << ", processor=" << describePointer (audioProcessor.get()));

    // ==== Setup extensions: parameters
    extensionParams.count = [] (const clap_plugin_t* plugin) -> uint32_t
    {
        const auto wrapper = getWrapper (plugin);
        return static_cast<uint32_t> (wrapper->audioProcessor->getParameters().size() + (wrapper->bypass.isProcessorOwned() ? 0 : 1));
    };

    extensionParams.get_info = [] (const clap_plugin_t* plugin, uint32_t index, clap_param_info_t* information) -> bool
    {
        std::memset (information, 0, sizeof (clap_param_info_t));

        auto wrapper = getWrapper (plugin);
        auto parameters = wrapper->audioProcessor->getParameters();

        if (index > static_cast<uint32_t> (parameters.size()))
            return false;

        if (index == static_cast<uint32_t> (parameters.size()))
        {
            if (wrapper->bypass.isProcessorOwned())
                return false;

            information->id = wrapper->bypass.getHostParameterID();
            information->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_BYPASS;
            information->min_value = 0.0;
            information->max_value = 1.0;
            information->default_value = 0.0;
            std::snprintf (information->name, sizeof (information->name), "%s", "Bypass");
            return true;
        }

        auto& parameter = parameters[index];

        information->id = wrapper->audioProcessor->getHostParameterID (*parameter);
        information->cookie = parameter.get();
        information->flags = getCLAPParameterFlags (*parameter);
        information->min_value = parameter->getMinimumValue();
        information->max_value = parameter->getMaximumValue();
        information->default_value = parameter->getDefaultValue();
        parameter->getName().copyToUTF8 (information->name, CLAP_NAME_SIZE);
        parameter->getModulePath().copyToUTF8 (information->module, CLAP_PATH_SIZE);

        return true;
    };

    extensionParams.get_value = [] (const clap_plugin_t* plugin, clap_id parameterId, double* value) -> bool
    {
        auto wrapper = getWrapper (plugin);
        auto parameters = wrapper->audioProcessor->getParameters();

        const auto parameterIndex = wrapper->audioProcessor->getParameterIndexByHostID (parameterId);
        if (! isPositiveAndBelow (parameterIndex, static_cast<int> (parameters.size())))
        {
            if (wrapper->bypass.isSyntheticParameter (parameterId))
            {
                *value = wrapper->bypass.isBypassed() ? 1.0 : 0.0;
                return true;
            }

            return false;
        }

        *value = parameters[parameterIndex]->getValue();

        return true;
    };

    extensionParams.value_to_text = [] (const clap_plugin_t* plugin, clap_id parameterId, double value, char* display, uint32_t size) -> bool
    {
        auto wrapper = getWrapper (plugin);
        auto parameters = wrapper->audioProcessor->getParameters();

        const auto parameterIndex = wrapper->audioProcessor->getParameterIndexByHostID (parameterId);
        if (! isPositiveAndBelow (parameterIndex, static_cast<int> (parameters.size())))
        {
            if (wrapper->bypass.isSyntheticParameter (parameterId))
            {
                const auto text = value >= 0.5 ? String ("On") : String ("Off");
                text.copyToUTF8 (display, size);
                return true;
            }

            return false;
        }

        const auto text = parameters[parameterIndex]->convertToString (static_cast<float> (value));
        text.copyToUTF8 (display, size);

        return true;
    };

    extensionParams.text_to_value = [] (const clap_plugin_t* plugin, clap_id parameterId, const char* display, double* value) -> bool
    {
        auto wrapper = getWrapper (plugin);
        auto parameters = wrapper->audioProcessor->getParameters();

        const auto parameterIndex = wrapper->audioProcessor->getParameterIndexByHostID (parameterId);
        if (! isPositiveAndBelow (parameterIndex, static_cast<int> (parameters.size())))
        {
            if (wrapper->bypass.isSyntheticParameter (parameterId))
            {
                const String text (display);
                *value = (text == "On" || text == "1") ? 1.0 : 0.0;
                return true;
            }

            return false;
        }

        *value = static_cast<double> (parameters[parameterIndex]->convertFromString (display));

        return true;
    };

    extensionParams.flush = [] (const clap_plugin_t* plugin, const clap_input_events_t* in, const clap_output_events_t* out)
    {
        auto wrapper = getWrapper (plugin);

        wrapper->drainParameterEvents (out);

        if (in == nullptr)
            return;

        const uint32_t count = in->size (in);
        const auto bypassParameterID = wrapper->bypass.getHostParameterID();

        for (uint32_t i = 0; i < count; ++i)
        {
            const clap_event_header_t* event = in->get (in, i);

            if (event->space_id != CLAP_CORE_EVENT_SPACE_ID)
                continue;

            if (event->type == CLAP_EVENT_PARAM_VALUE)
            {
                const auto* paramEvent = reinterpret_cast<const clap_event_param_value_t*> (event);

                if (paramEvent->param_id == bypassParameterID)
                {
                    wrapper->bypass.setBypassed (paramEvent->value >= 0.5);
                    continue;
                }

                clapEventToParameterChange (event, *wrapper->audioProcessor);
            }
            else if (event->type == CLAP_EVENT_PARAM_MOD)
            {
                // Modulation is transient audio-block data; there is no processor context during flush().
            }
        }
    };

    // ==== Setup extensions: note ports
    extensionNotePorts.count = [] (const clap_plugin_t* plugin, bool isInput) -> uint32_t
    {
        auto wrapper = getWrapper (plugin);
        const auto& busses = isInput
                               ? wrapper->audioProcessor->getBusLayout().getInputBuses()
                               : wrapper->audioProcessor->getBusLayout().getOutputBuses();

        uint32_t count = 0;
        for (const auto& bus : busses)
            if (bus.getType() == AudioBus::Type::Midi)
                ++count;

        // Fallback: synths with no declared MIDI input bus always get one
        if (isInput && count == 0 && YupPlugin_IsSynth)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "note ports count: isInput=true, count=1 (synth fallback)");
            return 1;
        }

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "note ports count: isInput=" << String (isInput ? "true" : "false") << ", count=" << String (static_cast<int> (count)));

        return count;
    };

    extensionNotePorts.get = [] (const clap_plugin_t* plugin, uint32_t index, bool isInput, clap_note_port_info_t* info) -> bool
    {
        auto wrapper = getWrapper (plugin);
        const auto& busses = isInput
                               ? wrapper->audioProcessor->getBusLayout().getInputBuses()
                               : wrapper->audioProcessor->getBusLayout().getOutputBuses();

        uint32_t midiIndex = 0;
        for (const auto& bus : busses)
        {
            if (bus.getType() != AudioBus::Type::Midi)
                continue;

            if (midiIndex == index)
            {
                info->id = index;
                info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | (isInput ? CLAP_NOTE_DIALECT_MIDI2 : 0u);
                info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
                bus.getName().copyToUTF8 (info->name, sizeof (info->name));
                YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "note port info: index=" << String (static_cast<int> (index)) << ", isInput=" << String (isInput ? "true" : "false") << ", name=" << bus.getName());
                return true;
            }

            ++midiIndex;
        }

        // Fallback port for synths without declared MIDI buses
        if (isInput && index == 0 && midiIndex == 0 && YupPlugin_IsSynth)
        {
            info->id = 0;
            info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI2;
            info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
            std::snprintf (info->name, sizeof (info->name), "%s", "Midi In");
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "note port info: index=0, isInput=true, name=Midi In (synth fallback)");
            return true;
        }

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "note port info failed: index=" << String (static_cast<int> (index)) << ", isInput=" << String (isInput ? "true" : "false") << " out of range");
        return false;
    };

    // ==== Setup extensions: audio ports
    extensionAudioPorts.count = [] (const clap_plugin_t* plugin, bool isInput) -> uint32_t
    {
        auto wrapper = getWrapper (plugin);
        auto* audioProcessor = wrapper->audioProcessor.get();

        Span<const AudioBus> busses = isInput
                                        ? audioProcessor->getBusLayout().getInputBuses()
                                        : audioProcessor->getBusLayout().getOutputBuses();

        uint32_t count = 0;
        for (const auto& bus : busses)
            if (bus.getType() == AudioBus::Type::Audio)
                ++count;

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "audio ports count: isInput=" << String (isInput ? "true" : "false") << ", count=" << String (static_cast<int> (count)));

        return count;
    };

    extensionAudioPorts.get = [] (const clap_plugin_t* plugin, uint32_t index, bool isInput, clap_audio_port_info_t* info) -> bool
    {
        auto wrapper = getWrapper (plugin);
        auto* audioProcessor = wrapper->audioProcessor.get();

        Span<const AudioBus> busses = isInput
                                        ? audioProcessor->getBusLayout().getInputBuses()
                                        : audioProcessor->getBusLayout().getOutputBuses();

        const AudioBus* audioBus = nullptr;
        uint32_t audioBusIndex = 0;

        for (const auto& bus : busses)
        {
            if (bus.getType() != AudioBus::Type::Audio)
                continue;

            if (audioBusIndex == index)
            {
                audioBus = &bus;
                break;
            }

            ++audioBusIndex;
        }

        if (audioBus == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "audio port info failed: index=" << String (static_cast<int> (index)) << ", isInput=" << String (isInput ? "true" : "false") << " out of range");
            return false;
        }

        info->id = index;
        info->channel_count = audioBus->getNumChannels();

        uint32_t flags = audioBus->getRole() == AudioBus::Role::Main
                           ? CLAP_AUDIO_PORT_IS_MAIN
                           : 0;
        if (audioProcessor->supportsDoublePrecisionProcessing())
            flags |= CLAP_AUDIO_PORT_SUPPORTS_64BITS | CLAP_AUDIO_PORT_PREFERS_64BITS | CLAP_AUDIO_PORT_REQUIRES_COMMON_SAMPLE_SIZE;
        info->flags = flags;

        info->port_type = audioBus->isStereo() ? CLAP_PORT_STEREO : CLAP_PORT_MONO;

        const auto& busLayout = audioProcessor->getBusLayout();
        const auto busIndex = static_cast<int> (index);
        const bool canProcessInPlace = audioBus->getRole() == AudioBus::Role::Main
                                    && busIndex < busLayout.getNumAudioBuses (! isInput)
                                    && busLayout.getAudioBusRole (busIndex, ! isInput) == AudioBus::Role::Main
                                    && busLayout.getAudioBusNumChannels (busIndex, ! isInput) == audioBus->getNumChannels();

        info->in_place_pair = canProcessInPlace ? static_cast<clap_id> (index) : CLAP_INVALID_ID;

        audioBus->getName().copyToUTF8 (info->name, sizeof (info->name));

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "audio port info: index=" << String (static_cast<int> (index)) << ", isInput=" << String (isInput ? "true" : "false") << ", name=" << audioBus->getName() << ", channels=" << String (static_cast<int> (info->channel_count)) << ", main=" << String ((flags & CLAP_AUDIO_PORT_IS_MAIN) != 0 ? "true" : "false") << ", inPlacePair=" << String (static_cast<int64> (info->in_place_pair)));

        return true;
    };

    // ==== Setup extensions: state
    extensionState.save = [] (const clap_plugin_t* plugin, const clap_ostream_t* stream) -> bool
    {
        auto wrapper = getWrapper (plugin);
        MemoryBlock data;

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state save requested");

        wrapper->audioProcessor->suspendProcessing (true);
        const auto saveResult = wrapper->audioProcessor->saveStateIntoMemory (data);
        const bool saved = saveResult.wasOk();
        wrapper->audioProcessor->suspendProcessing (false);

        if (! saved)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state save without processor state: " << saveResult.getErrorMessage());
        }

        const auto wrapperState = writeWrapperBypassState (clapWrapperStateMagic,
                                                           clapWrapperStateVersion,
                                                           wrapper->bypass.isBypassed(),
                                                           data,
                                                           saved);

        const bool written = writeAllToCLAPStream (stream, wrapperState.getData(), wrapperState.getSize());

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state save " << String (written ? "completed" : "failed: stream write error") << ": processorBytes=" << String (static_cast<int64> (data.getSize())) << ", totalBytes=" << String (static_cast<int64> (wrapperState.getSize())));

        return written;
    };

    extensionState.load = [] (const clap_plugin_t* plugin, const clap_istream_t* stream) -> bool
    {
        auto wrapper = getWrapper (plugin);
        MemoryBlock data;

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state load requested");

        char buf[4096];
        for (;;)
        {
            const int64_t n = stream->read (stream, buf, sizeof (buf));
            if (n < 0)
            {
                YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state load failed: stream read error after bytes=" << String (static_cast<int64> (data.getSize())));
                return false;
            }

            if (n == 0)
                break;

            data.append (buf, static_cast<size_t> (n));
        }

        if (data.isEmpty())
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state load failed: stream is empty");
            return false;
        }

        const auto wrapperState = readWrapperBypassState (data, clapWrapperStateMagic, clapWrapperStateVersion);
        if (wrapperState.hasWrapperState)
        {
            wrapper->bypass.setBypassed (wrapperState.isBypassed);

            if (! wrapperState.hasProcessorState)
            {
                YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state load completed without processor state: bytes=" << String (static_cast<int64> (data.getSize())) << ", bypassed=" << String (wrapperState.isBypassed ? "true" : "false"));
                return true;
            }
        }

        const auto& processorState = wrapperState.hasWrapperState ? wrapperState.processorState : data;

        wrapper->audioProcessor->suspendProcessing (true);
        const auto loadResult = wrapper->audioProcessor->loadStateFromMemory (processorState);
        const bool ok = loadResult.wasOk();

        if (wrapperState.hasWrapperState)
            wrapper->bypass.setBypassed (wrapperState.isBypassed);

        wrapper->audioProcessor->suspendProcessing (false);

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "state load " << String (ok ? "completed" : "failed") << ": bytes=" << String (static_cast<int64> (data.getSize())) << ", processorBytes=" << String (static_cast<int64> (processorState.getSize())) << ", wrapperState=" << String (wrapperState.hasWrapperState ? "true" : "false") << (ok ? String() : ", error=" + loadResult.getErrorMessage()));

        return ok;
    };

    // ==== Setup extensions: tail
    extensionTail.get = [] (const clap_plugin_t* plugin) -> uint32_t
    {
        auto wrapper = getWrapper (plugin);
        return static_cast<uint32_t> (wrapper->audioProcessor->getTailSamples());
    };

    // ==== Setup extensions: latency
    extensionLatency.get = [] (const clap_plugin_t* plugin) -> uint32_t
    {
        auto wrapper = getWrapper (plugin);
        const auto latencySamples = wrapper->audioProcessor->getLatencySamples();
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "latency get: samples=" << String (latencySamples));
        return static_cast<uint32_t> (latencySamples);
    };

    // ==== Setup extensions: timer support
    extensionTimerSupport.on_timer = [] (const clap_plugin_t* plugin, clap_id timerId)
    {
#if YUP_LINUX
        if (auto wrapper = getWrapper (plugin); wrapper->guiTimerId == timerId)
            dispatchPendingMessagesFromHostTimer();
#endif
    };

    // ==== Setup extensions: render
    extensionRender.has_hard_realtime_requirement = [] (const clap_plugin_t*) -> bool
    {
        return false;
    };

    extensionRender.set = [] (const clap_plugin_t* plugin, clap_plugin_render_mode mode) -> bool
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "render set: offline=" << String (mode == CLAP_RENDER_OFFLINE ? "true" : "false"));
        getWrapper (plugin)->audioProcessor->setOfflineProcessing (mode == CLAP_RENDER_OFFLINE);
        return true;
    };

    // ==== Setup extensions: voice info
    extensionVoiceInfo.get = [] (const clap_plugin_t* plugin, clap_voice_info_t* info) -> bool
    {
        const int voices = getWrapper (plugin)->audioProcessor->getNumVoices();
        if (voices <= 0)
            return false;

        info->voice_count = static_cast<uint32_t> (voices);
        info->voice_capacity = static_cast<uint32_t> (voices);
        info->flags = CLAP_VOICE_INFO_SUPPORTS_OVERLAPPING_NOTES;
        return true;
    };

    // ==== Setup extensions: track info
    extensionTrackInfo.changed = [] (const clap_plugin_t* plugin)
    {
        getWrapper (plugin)->updateHostTrackInfo();
    };

    // ==== Setup extensions: state context (every context stores the full state)
    extensionStateContext.save = [] (const clap_plugin_t* plugin, const clap_ostream_t* stream, uint32_t contextType) -> bool
    {
        ignoreUnused (contextType);
        return getWrapper (plugin)->extensionState.save (plugin, stream);
    };

    extensionStateContext.load = [] (const clap_plugin_t* plugin, const clap_istream_t* stream, uint32_t contextType) -> bool
    {
        ignoreUnused (contextType);
        return getWrapper (plugin)->extensionState.load (plugin, stream);
    };

    // ==== Setup extensions: remote controls (automatable parameters in pages of eight)
    extensionRemoteControls.count = [] (const clap_plugin_t* plugin) -> uint32_t
    {
        const auto numParameters = getWrapper (plugin)->getRemoteControlParameters().size();
        return static_cast<uint32_t> ((numParameters + CLAP_REMOTE_CONTROLS_COUNT - 1) / CLAP_REMOTE_CONTROLS_COUNT);
    };

    extensionRemoteControls.get = [] (const clap_plugin_t* plugin, uint32_t pageIndex, clap_remote_controls_page_t* page) -> bool
    {
        const auto parameters = getWrapper (plugin)->getRemoteControlParameters();
        const auto first = static_cast<size_t> (pageIndex) * CLAP_REMOTE_CONTROLS_COUNT;
        if (page == nullptr || first >= parameters.size())
            return false;

        *page = {};
        page->page_id = pageIndex;
        page->is_for_preset = false;
        std::snprintf (page->section_name, sizeof (page->section_name), "%s", "Parameters");
        std::snprintf (page->page_name, sizeof (page->page_name), "Page %u", static_cast<unsigned int> (pageIndex + 1));

        for (size_t slot = 0; slot < CLAP_REMOTE_CONTROLS_COUNT; ++slot)
        {
            page->param_ids[slot] = first + slot < parameters.size()
                                      ? getWrapper (plugin)->audioProcessor->getHostParameterID (*parameters[first + slot])
                                      : CLAP_INVALID_ID;
        }

        return true;
    };

    // ==== Setup extensions: gui
    extensionGUI.is_api_supported = [] (const clap_plugin_t* plugin, const char* api, bool isFloating) -> bool
    {
        auto wrapper = getWrapper (plugin);
        if (wrapper->audioProcessor == nullptr || ! wrapper->audioProcessor->hasEditor())
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui is_api_supported: false, processor=" << describePointer (wrapper->audioProcessor.get()) << ", hasEditor=" << String (wrapper->audioProcessor != nullptr && wrapper->audioProcessor->hasEditor() ? "true" : "false"));
            return false;
        }

        const bool supported = std::string_view (api) == preferredApi && ! isFloating;
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui is_api_supported: api=" << String (api) << ", floating=" << String (isFloating ? "true" : "false") << ", supported=" << String (supported ? "true" : "false"));
        return supported;
    };

    extensionGUI.get_preferred_api = [] (const clap_plugin_t* plugin, const char** api, bool* isFloating) -> bool
    {
        *api = preferredApi;
        *isFloating = false;
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui get_preferred_api: api=" << String (preferredApi) << ", floating=false");
        return true;
    };

    extensionGUI.create = [] (const clap_plugin_t* plugin, const char* api, bool isFloating) -> bool
    {
        if (api == nullptr || std::string_view (api) != preferredApi || isFloating)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui create rejected: api=" << String (api != nullptr ? api : "null") << ", floating=" << String (isFloating ? "true" : "false"));
            return false;
        }

        auto wrapper = getWrapper (plugin);

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui create: api=" << String (api) << ", hadEditor=" << String (wrapper->audioPluginEditor != nullptr ? "true" : "false"));

        wrapper->windowing.ensureInitialised();

        auto processorEditor = wrapper->audioProcessor->createEditor();
        if (processorEditor == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui create failed: processor returned null editor");
            return false;
        }

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "created editor: preferredSize=" << processorEditor->getPreferredSize().toString() << ", resizable=" << String (processorEditor->isResizable() ? "true" : "false") << ", editor=" << describePointer (processorEditor));

        wrapper->audioPluginEditor = std::make_unique<AudioPluginEditorCLAP> (wrapper, processorEditor);

        if (isFloating)
        {
            auto audioProcessorEditor = wrapper->audioPluginEditor->getAudioProcessorEditor();
            if (audioProcessorEditor == nullptr)
            {
                YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui create failed: wrapped editor is null");
                return false;
            }

            ComponentNative::Flags flags = ComponentNative::defaultFlags;

            if (audioProcessorEditor->shouldRenderContinuous())
                flags.set (ComponentNative::renderContinuous);

            auto options = ComponentNative::Options()
                               .withFlags (flags)
                               .withResizableWindow (audioProcessorEditor->isResizable());

            wrapper->audioPluginEditor->addToDesktop (options);
            wrapper->audioPluginEditor->setVisible (true);

            audioProcessorEditor->attachedToNative();
        }

        return true;
    };

    extensionGUI.destroy = [] (const clap_plugin_t* plugin)
    {
        auto wrapper = getWrapper (plugin);
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui destroy: hasEditor=" << String (wrapper->audioPluginEditor != nullptr ? "true" : "false"));
        endActiveParameterGestures (wrapper->audioProcessor.get());
        wrapper->audioPluginEditor.reset();
    };

    extensionGUI.set_scale = [] (const clap_plugin_t* plugin, double scale) -> bool
    {
        auto wrapper = getWrapper (plugin);
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui set_scale: scale=" << String (scale) << ", hasEditor=" << String (wrapper->audioPluginEditor != nullptr ? "true" : "false"));
        if (wrapper->audioPluginEditor == nullptr)
            return false;

#if YUP_MAC
        // Cocoa sizes are logical and the OS provides the backing scale, the spec asks to ignore the call
        ignoreUnused (scale);
        return false;
#else
        // Once attached the editor window follows its display scale, sizes are converted with it
        wrapper->editorViewScale.setHostScale (static_cast<float> (scale));
        return true;
#endif
    };

    extensionGUI.get_size = [] (const clap_plugin_t* plugin, uint32_t* width, uint32_t* height) -> bool
    {
        auto wrapper = getWrapper (plugin);
        if (wrapper->audioPluginEditor == nullptr)
            return false;

        auto audioProcessorEditor = wrapper->audioPluginEditor->getAudioProcessorEditor();

        const auto editorSize = audioProcessorEditor->isResizable() && audioProcessorEditor->getWidth() != 0
                                  ? audioProcessorEditor->getBounds().getSize().to<int>()
                                  : audioProcessorEditor->getConstrainedSize (audioProcessorEditor->getInitialSize());

        const auto hostSize = wrapper->editorViewScale.toHost (editorSize, *wrapper->audioPluginEditor);
        *width = static_cast<uint32_t> (hostSize.getWidth());
        *height = static_cast<uint32_t> (hostSize.getHeight());

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui get_size: " << static_cast<int> (*width) << "x" << static_cast<int> (*height));

        return true;
    };

    extensionGUI.can_resize = [] (const clap_plugin_t* plugin) -> bool
    {
        auto wrapper = getWrapper (plugin);
        if (wrapper->audioPluginEditor == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui can_resize: false, editor is null");
            return false;
        }

        const bool resizable = wrapper->audioPluginEditor->getAudioProcessorEditor()->isResizable();
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui can_resize: " << String (resizable ? "true" : "false"));
        return resizable;
    };

    extensionGUI.get_resize_hints = [] (const clap_plugin_t* plugin, clap_gui_resize_hints_t* hints) -> bool
    {
        auto wrapper = getWrapper (plugin);
        if (wrapper->audioPluginEditor == nullptr)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui get_resize_hints failed: editor is null");
            return false;
        }

        auto audioProcessorEditor = wrapper->audioPluginEditor->getAudioProcessorEditor();

        hints->can_resize_horizontally = audioProcessorEditor->isResizable();
        hints->can_resize_vertically = audioProcessorEditor->isResizable();
        hints->preserve_aspect_ratio = audioProcessorEditor->shouldPreserveAspectRatio();
        hints->aspect_ratio_width = static_cast<uint32_t> (audioProcessorEditor->getPreferredAspectRatioSize().getWidth());
        hints->aspect_ratio_height = static_cast<uint32_t> (audioProcessorEditor->getPreferredAspectRatioSize().getHeight());

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui get_resize_hints: resizable=" << String (hints->can_resize_horizontally ? "true" : "false") << ", preserveAspectRatio=" << String (hints->preserve_aspect_ratio ? "true" : "false") << ", aspectRatio=" << String (static_cast<int> (hints->aspect_ratio_width)) << ":" << String (static_cast<int> (hints->aspect_ratio_height)));

        return true;
    };

    extensionGUI.adjust_size = [] (const clap_plugin_t* plugin, uint32_t* width, uint32_t* height) -> bool
    {
        auto wrapper = getWrapper (plugin);
        if (wrapper->audioPluginEditor == nullptr)
            return false;

        auto audioProcessorEditor = wrapper->audioPluginEditor->getAudioProcessorEditor();

        // Resizable editors accept any host size while dragging, they are fitted inside and snapped afterwards
        const auto size = audioProcessorEditor->isResizable()
                            ? Size<int> { jmax (1, static_cast<int> (*width)), jmax (1, static_cast<int> (*height)) }
                            : wrapper->editorViewScale.toHost (audioProcessorEditor->getPreferredSize(), *wrapper->audioPluginEditor);

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui adjust_size: " << static_cast<int> (*width) << "x" << static_cast<int> (*height) << " -> " << size.getWidth() << "x" << size.getHeight());

        *width = static_cast<uint32_t> (size.getWidth());
        *height = static_cast<uint32_t> (size.getHeight());

        return true;
    };

    extensionGUI.set_size = [] (const clap_plugin_t* plugin, uint32_t width, uint32_t height) -> bool
    {
        auto wrapper = getWrapper (plugin);
        if (wrapper->audioPluginEditor == nullptr)
            return false;

        auto audioProcessorEditor = wrapper->audioPluginEditor->getAudioProcessorEditor();

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui set_size: " << static_cast<int> (width) << "x" << static_cast<int> (height) << ", current=" << wrapper->audioPluginEditor->getBounds().toString());

        const auto editorSize = audioProcessorEditor->isResizable()
                                  ? wrapper->editorViewScale.fromHost ({ static_cast<int> (width), static_cast<int> (height) }, *wrapper->audioPluginEditor)
                                  : audioProcessorEditor->getPreferredSize();

        {
            const auto scoped = wrapper->scopedHostEditorResizing();

            wrapper->audioPluginEditor->setSize (editorSize.to<float>());
        }

        wrapper->audioPluginEditor->hostResized();

        return true;
    };

    extensionGUI.set_parent = [] (const clap_plugin_t* plugin, const clap_window_t* window) -> bool
    {
        jassert (std::string_view (window->api) == preferredApi);

        auto wrapper = getWrapper (plugin);

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui set_parent: api=" << String (window->api) << ", hasEditor=" << String (wrapper->audioPluginEditor != nullptr ? "true" : "false"));

        if (wrapper->audioPluginEditor == nullptr)
            return false;

        auto audioProcessorEditor = wrapper->audioPluginEditor->getAudioProcessorEditor();
        if (audioProcessorEditor == nullptr)
            return false;

        ComponentNative::Flags flags = ComponentNative::defaultFlags & ~ComponentNative::decoratedWindow;

        if (audioProcessorEditor->shouldRenderContinuous())
            flags.set (ComponentNative::renderContinuous);

        auto options = ComponentNative::Options()
                           .withFlags (flags)
                           .withResizableWindow (audioProcessorEditor->isResizable());

        const auto scaleBeforeAttach = wrapper->editorViewScale.get (*wrapper->audioPluginEditor);

        wrapper->audioPluginEditor->addToDesktop (
            options,
#if YUP_MAC
            window->cocoa);
#elif YUP_WINDOWS
            window->win32);
#elif YUP_LINUX
            reinterpret_cast<void*> (window->x11));
#else
            nullptr);
#endif

        wrapper->audioPluginEditor->setVisible (true);

        audioProcessorEditor->attachedToNative();

        // Sizes reported before attaching used an estimated scale, the editor window may use another one
        if (wrapper->editorViewScale.get (*wrapper->audioPluginEditor) != scaleBeforeAttach)
            wrapper->editorResized();

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui set_parent attached: onDesktop=" << String (wrapper->audioPluginEditor->isOnDesktop() ? "true" : "false") << ", bounds=" << wrapper->audioPluginEditor->getBounds().toString());

        return true;
    };

    extensionGUI.set_transient = [] (const clap_plugin_t* plugin, const clap_window_t* window) -> bool
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui set_transient: not supported");
        return false;
    };

    extensionGUI.suggest_title = [] (const clap_plugin_t* plugin, const char* title) {};

    extensionGUI.show = [] (const clap_plugin_t* plugin) -> bool
    {
        auto wrapper = getWrapper (plugin);
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui show: hasEditor=" << String (wrapper->audioPluginEditor != nullptr ? "true" : "false"));
        if (wrapper->audioPluginEditor == nullptr)
            return false;

        wrapper->audioPluginEditor->setVisible (true);
        return true;
    };

    extensionGUI.hide = [] (const clap_plugin_t* plugin) -> bool
    {
        auto wrapper = getWrapper (plugin);
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "gui hide: hasEditor=" << String (wrapper->audioPluginEditor != nullptr ? "true" : "false"));
        if (wrapper->audioPluginEditor == nullptr)
            return false;

        wrapper->audioPluginEditor->setVisible (false);
        return true;
    };

    // ==== Setup extensions: host
    hostParams = reinterpret_cast<const clap_host_params_t*> (host->get_extension (host, CLAP_EXT_PARAMS));
    hostState = reinterpret_cast<const clap_host_state_t*> (host->get_extension (host, CLAP_EXT_STATE));
    hostTail = reinterpret_cast<const clap_host_tail_t*> (host->get_extension (host, CLAP_EXT_TAIL));
    hostLatency = reinterpret_cast<const clap_host_latency_t*> (host->get_extension (host, CLAP_EXT_LATENCY));
    hostTimerSupport = reinterpret_cast<const clap_host_timer_support_t*> (host->get_extension (host, CLAP_EXT_TIMER_SUPPORT));
    hostGUI = reinterpret_cast<const clap_host_gui_t*> (host->get_extension (host, CLAP_EXT_GUI));
    hostContextMenu = reinterpret_cast<const clap_host_context_menu_t*> (host->get_extension (host, CLAP_EXT_CONTEXT_MENU));
    if (hostContextMenu == nullptr)
        hostContextMenu = reinterpret_cast<const clap_host_context_menu_t*> (host->get_extension (host, CLAP_EXT_CONTEXT_MENU_COMPAT));

    hostTrackInfo = reinterpret_cast<const clap_host_track_info_t*> (host->get_extension (host, CLAP_EXT_TRACK_INFO));
    if (hostTrackInfo == nullptr)
        hostTrackInfo = reinterpret_cast<const clap_host_track_info_t*> (host->get_extension (host, CLAP_EXT_TRACK_INFO_COMPAT));

    updateHostTrackInfo();

    audioProcessor->addListener (this);
    addParameterListeners();

#if YUP_LINUX
    if (instancesCount.fetch_add (1) == 0)
        registerTimer (hostMessageTimerIntervalMs, &guiTimerId);
#endif

    return true;
}

//==============================================================================

void AudioPluginProcessorCLAP::destroy()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "plugin destroy: hasEditor=" << String (audioPluginEditor != nullptr ? "true" : "false"));

    removeParameterListeners();

    if (audioProcessor != nullptr)
        audioProcessor->removeListener (this);

#if YUP_LINUX
    if (instancesCount.fetch_sub (1) == 1)
        unregisterTimer (guiTimerId);
#endif

    plugin.plugin_data = nullptr;
    delete this;
}

//==============================================================================

bool AudioPluginProcessorCLAP::activate (float sampleRate, int samplesPerBlock)
{
    audioProcessor->setPlaybackConfiguration (sampleRate, samplesPerBlock);

    if (callLatencyChangeOnNextActivate.exchange (false)
        && hostLatency != nullptr
        && hostLatency->changed != nullptr)
    {
        hostLatency->changed (host);
    }

    midiEvents.ensureSize (4096);
    noteExpressions.prepare (*audioProcessor);
    paramChangeBuffer.reserve (getDefaultParameterChangeCapacity (*audioProcessor));

    const int totalOutputChannels = getTotalAudioOutputChannels (*audioProcessor);
    outputChannelsFloat.reserve (static_cast<size_t> (totalOutputChannels));
    outputChannelsDouble.reserve (static_cast<size_t> (totalOutputChannels));

    // Pre-allocate per-bus view storage
    {
        const auto numAudioInputs = static_cast<size_t> (audioProcessor->getNumAudioInputs());
        const auto numAudioOutputs = static_cast<size_t> (audioProcessor->getNumAudioOutputs());

        inputBusViewsFloat.reserve (numAudioInputs);
        outputBusViewsFloat.reserve (numAudioOutputs);
        inputBusViewsDouble.reserve (numAudioInputs);
        outputBusViewsDouble.reserve (numAudioOutputs);
    }

    isActive.store (true);

    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "activate completed: sampleRate=" << String (sampleRate) << ", samplesPerBlock=" << String (samplesPerBlock) << ", latency=" << String (audioProcessor->getLatencySamples()) << ", tail=" << String (audioProcessor->getTailSamples()) << ", outputChannels=" << String (totalOutputChannels));

    return true;
}

//==============================================================================

void AudioPluginProcessorCLAP::deactivate()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "deactivate requested");

    isActive.store (false);
    audioProcessor->releaseResources();
}

//==============================================================================

bool AudioPluginProcessorCLAP::startProcessing()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "start_processing requested");

    if (std::exchange (processingStopped, false))
        audioProcessor->suspendProcessing (false);
    return true;
}

//==============================================================================

void AudioPluginProcessorCLAP::stopProcessing()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "stop_processing requested");

    if (! std::exchange (processingStopped, true))
        audioProcessor->suspendProcessing (true);
}

//==============================================================================

void AudioPluginProcessorCLAP::reset()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "reset requested");

    audioProcessor->flush(); // TODO - should we just call releaseResources()?
    noteExpressions.reset();
    umpConverter.reset();
}

//==============================================================================

void AudioPluginProcessorCLAP::addUniversalMidiPacket (const uint32* words, int numWords, int sampleOffset, MidiBuffer& midiBuffer)
{
    const auto messageWords = static_cast<int> (ump::Utils::getNumWordsForMessageType (words[0]));
    if (messageWords > numWords)
        return;

    if (const auto expression = umpToNoteExpression (words, messageWords, sampleOffset))
    {
        noteExpressions.add (*expression);
        return;
    }

    umpConverter.convert (ump::View (words), static_cast<double> (sampleOffset), [&midiBuffer, sampleOffset] (const MidiMessage& message)
    {
        midiBuffer.addEvent (message, sampleOffset);
    });
}

std::vector<AudioParameter::Ptr> AudioPluginProcessorCLAP::getRemoteControlParameters() const
{
    std::vector<AudioParameter::Ptr> result;

    for (const auto& parameter : audioProcessor->getParameters())
        if (parameter->isAutomatable() && ! parameter->isReadOnly() && ! parameter->isBypass())
            result.push_back (parameter);

    return result;
}

bool AudioPluginProcessorCLAP::showHostParameterContextMenu (const AudioParameter::Ptr& parameter, Point<float> editorPosition)
{
    if (parameter == nullptr
        || audioPluginEditor == nullptr
        || hostContextMenu == nullptr
        || hostContextMenu->can_popup == nullptr
        || hostContextMenu->popup == nullptr
        || ! hostContextMenu->can_popup (host))
    {
        return false;
    }

    clap_context_menu_target_t target {};
    target.kind = CLAP_CONTEXT_MENU_TARGET_KIND_PARAM;
    target.id = audioProcessor->getHostParameterID (*parameter);

    const auto position = (editorPosition * editorViewScale.get (*audioPluginEditor)).to<int>();
    return hostContextMenu->popup (host, &target, 0, position.getX(), position.getY());
}

//==============================================================================

void AudioPluginProcessorCLAP::registerTimer (uint32_t periodMs, clap_id* timerId)
{
    if (hostTimerSupport != nullptr && hostTimerSupport->register_timer)
        hostTimerSupport->register_timer (host, periodMs, timerId);
}

void AudioPluginProcessorCLAP::unregisterTimer (clap_id timerId)
{
    if (hostTimerSupport != nullptr && hostTimerSupport->register_timer)
        hostTimerSupport->unregister_timer (host, timerId);
}

//==============================================================================

const void* AudioPluginProcessorCLAP::getExtension (std::string_view id)
{
    if (id == CLAP_EXT_NOTE_PORTS)
        return std::addressof (extensionNotePorts);
    if (id == CLAP_EXT_AUDIO_PORTS)
        return std::addressof (extensionAudioPorts);
    if (id == CLAP_EXT_PARAMS)
        return std::addressof (extensionParams);
    if (id == CLAP_EXT_STATE)
        return std::addressof (extensionState);
    if (id == CLAP_EXT_TAIL)
        return std::addressof (extensionTail);
    if (id == CLAP_EXT_LATENCY)
        return std::addressof (extensionLatency);
    if (id == CLAP_EXT_TIMER_SUPPORT)
        return std::addressof (extensionTimerSupport);
    if (id == CLAP_EXT_GUI)
        return std::addressof (extensionGUI);
    if (id == CLAP_EXT_RENDER)
        return std::addressof (extensionRender);
    if (id == CLAP_EXT_VOICE_INFO)
        return audioProcessor->getNumVoices() > 0 ? std::addressof (extensionVoiceInfo) : nullptr;
    if (id == CLAP_EXT_TRACK_INFO || id == CLAP_EXT_TRACK_INFO_COMPAT)
        return std::addressof (extensionTrackInfo);
    if (id == CLAP_EXT_STATE_CONTEXT)
        return std::addressof (extensionStateContext);
    if (id == CLAP_EXT_REMOTE_CONTROLS || id == CLAP_EXT_REMOTE_CONTROLS_COMPAT)
        return getRemoteControlParameters().empty() ? nullptr : std::addressof (extensionRemoteControls);

    return nullptr;
}

//==============================================================================

void AudioPluginProcessorCLAP::updateHostTrackInfo()
{
    if (audioProcessor == nullptr || hostTrackInfo == nullptr || hostTrackInfo->get == nullptr)
        return;

    clap_track_info_t trackInfo {};
    if (! hostTrackInfo->get (host, &trackInfo))
        return;

    AudioProcessorBase::HostInfo info;

    if ((trackInfo.flags & CLAP_TRACK_INFO_HAS_TRACK_NAME) != 0)
        info.trackName = String::fromUTF8 (trackInfo.name, static_cast<int> (strnlen (trackInfo.name, CLAP_NAME_SIZE)));

    if ((trackInfo.flags & CLAP_TRACK_INFO_HAS_TRACK_COLOR) != 0)
    {
        const auto& color = trackInfo.color;
        info.trackColor = (static_cast<uint32> (color.alpha) << 24)
                        | (static_cast<uint32> (color.red) << 16)
                        | (static_cast<uint32> (color.green) << 8)
                        | static_cast<uint32> (color.blue);
    }

    audioProcessor->setHostInfo (info);
}

//==============================================================================

const clap_plugin_t* AudioPluginProcessorCLAP::getPlugin() const
{
    return std::addressof (plugin);
}

//==============================================================================

AudioProcessor* AudioPluginProcessorCLAP::getProcessor() const noexcept
{
    return audioProcessor.get();
}

//==============================================================================

void AudioPluginProcessorCLAP::addParameterListeners()
{
    removeParameterListeners();

    if (audioProcessor == nullptr)
        return;

    for (const auto& parameter : audioProcessor->getParameters())
    {
        parameter->addListener (this);
        listenedParameters.push_back (parameter);
    }
}

void AudioPluginProcessorCLAP::removeParameterListeners()
{
    for (auto& parameter : listenedParameters)
        parameter->removeListener (this);

    listenedParameters.clear();
}

bool AudioPluginProcessorCLAP::ownsParameter (const AudioParameter& parameter) const
{
    return audioProcessor != nullptr && audioProcessor->getParameterIndex (parameter) >= 0;
}

void AudioPluginProcessorCLAP::parameterValueChanged (const AudioParameter::Ptr& parameter, int)
{
    if (! ownsParameter (*parameter))
        return;

    enqueueParameterEvent (CLAP_EVENT_PARAM_VALUE,
                           audioProcessor->getHostParameterID (*parameter),
                           static_cast<double> (parameter->getValue()));
    requestParameterFlush();
}

void AudioPluginProcessorCLAP::parameterGestureBegin (const AudioParameter::Ptr& parameter, int)
{
    if (! ownsParameter (*parameter))
        return;

    enqueueParameterEvent (CLAP_EVENT_PARAM_GESTURE_BEGIN, audioProcessor->getHostParameterID (*parameter));
    requestParameterFlush();
}

void AudioPluginProcessorCLAP::parameterGestureEnd (const AudioParameter::Ptr& parameter, int)
{
    if (! ownsParameter (*parameter))
        return;

    enqueueParameterEvent (CLAP_EVENT_PARAM_GESTURE_END, audioProcessor->getHostParameterID (*parameter));
    requestParameterFlush();
}

void AudioPluginProcessorCLAP::audioProcessorChanged (AudioProcessorBase* processor, const AudioProcessor::ChangeDetails& details)
{
    ignoreUnused (processor);

    if (details.latencyChanged)
    {
        callLatencyChangeOnNextActivate.store (true);

        if (isActive.load() && host != nullptr && host->request_restart != nullptr)
            host->request_restart (host);
    }

    if (details.tailChanged)
    {
        tailChangedPending.store (true);

        if (host != nullptr && host->request_process != nullptr)
            host->request_process (host);
    }

    uint32 parameterRescanFlags = 0;

    if (details.parameterValuesChanged)
        parameterRescanFlags |= CLAP_PARAM_RESCAN_VALUES;

    if (details.parameterInfoChanged)
        parameterRescanFlags |= CLAP_PARAM_RESCAN_VALUES
                              | CLAP_PARAM_RESCAN_TEXT
                              | CLAP_PARAM_RESCAN_INFO;

    if (parameterRescanFlags != 0)
    {
        parameterRescanFlagsPending.fetch_or (parameterRescanFlags);
        requestMainThreadCallback();
    }

    if (details.nonParameterStateChanged)
    {
        stateDirtyPending.store (true);
        requestMainThreadCallback();
    }
}

void AudioPluginProcessorCLAP::enqueueParameterEvent (uint16 eventType, clap_id parameterId, double value) noexcept
{
    int start1, size1, start2, size2;
    parameterEventFifo.prepareToWrite (1, start1, size1, start2, size2);

    ignoreUnused (start2, size2);

    if (size1 <= 0)
    {
        jassertfalse; // Increase parameterEventQueueSize if hosts drop CLAP parameter feedback.
        parameterEventFifo.finishedWrite (0);
        return;
    }

    parameterEvents[static_cast<size_t> (start1)] = { eventType, parameterId, value };
    parameterEventFifo.finishedWrite (1);
}

void AudioPluginProcessorCLAP::drainParameterEvents (const clap_output_events_t* out) noexcept
{
    if (out == nullptr)
        return;

    for (;;)
    {
        int start1, size1, start2, size2;
        parameterEventFifo.prepareToRead (1, start1, size1, start2, size2);

        ignoreUnused (start2, size2);

        if (size1 <= 0)
        {
            parameterEventFifo.finishedRead (0);
            return;
        }

        const auto event = parameterEvents[static_cast<size_t> (start1)];
        parameterEventFifo.finishedRead (1);

        if (event.eventType == CLAP_EVENT_PARAM_VALUE)
        {
            clap_event_param_value_t paramEvent {};
            paramEvent.header.size = sizeof (paramEvent);
            paramEvent.header.time = 0;
            paramEvent.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            paramEvent.header.type = CLAP_EVENT_PARAM_VALUE;
            paramEvent.header.flags = 0;
            paramEvent.param_id = event.parameterId;
            paramEvent.cookie = nullptr;
            paramEvent.note_id = -1;
            paramEvent.port_index = -1;
            paramEvent.channel = -1;
            paramEvent.key = -1;
            paramEvent.value = event.value;
            out->try_push (out, &paramEvent.header);
        }
        else if (event.eventType == CLAP_EVENT_PARAM_GESTURE_BEGIN
                 || event.eventType == CLAP_EVENT_PARAM_GESTURE_END)
        {
            clap_event_param_gesture_t gestureEvent {};
            gestureEvent.header.size = sizeof (gestureEvent);
            gestureEvent.header.time = 0;
            gestureEvent.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            gestureEvent.header.type = event.eventType;
            gestureEvent.header.flags = 0;
            gestureEvent.param_id = event.parameterId;
            out->try_push (out, &gestureEvent.header);
        }
    }
}

void AudioPluginProcessorCLAP::requestParameterFlush() const noexcept
{
    if (! isInsideProcessBlock.load()
        && hostParams != nullptr
        && hostParams->request_flush != nullptr)
    {
        hostParams->request_flush (host);
    }
}

void AudioPluginProcessorCLAP::requestMainThreadCallback() const noexcept
{
    if (host != nullptr && host->request_callback != nullptr)
        host->request_callback (host);
}

void AudioPluginProcessorCLAP::handleMainThreadNotifications() noexcept
{
    const auto parameterRescanFlags = parameterRescanFlagsPending.exchange (0);
    if (parameterRescanFlags != 0
        && hostParams != nullptr
        && hostParams->rescan != nullptr)
    {
        hostParams->rescan (host, parameterRescanFlags);
    }

    if (stateDirtyPending.exchange (false)
        && hostState != nullptr
        && hostState->mark_dirty != nullptr)
    {
        hostState->mark_dirty (host);
    }
}

void AudioPluginProcessorCLAP::handleAudioThreadNotifications() noexcept
{
    if (tailChangedPending.exchange (false)
        && hostTail != nullptr
        && hostTail->changed != nullptr)
    {
        hostTail->changed (host);
    }
}

//==============================================================================

void AudioPluginProcessorCLAP::editorResized()
{
    if (audioPluginEditor == nullptr || hostTriggeredResizing)
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "editorResized skipped: hasEditor=" << String (audioPluginEditor != nullptr ? "true" : "false") << ", hostTriggeredResizing=" << String (hostTriggeredResizing ? "true" : "false"));
        return;
    }

    if (hostGUI != nullptr && hostGUI->request_resize != nullptr)
    {
        const auto hostSize = editorViewScale.toHost (audioPluginEditor->getBounds().getSize().to<int>(), *audioPluginEditor);
        const bool accepted = hostGUI->request_resize (host, static_cast<uint32_t> (hostSize.getWidth()), static_cast<uint32_t> (hostSize.getHeight()));
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "host request_resize: " << hostSize.toString() << ", accepted=" << String (accepted ? "true" : "false"));
        ignoreUnused (accepted);
    }
    else
    {
        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "editorResized: host does not support request_resize");
    }
}

ScopedValueSetter<bool> AudioPluginProcessorCLAP::scopedHostEditorResizing()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "host triggered editor resizing begin");

    return { hostTriggeredResizing, true };
}

//==============================================================================

bool AudioPluginEditorCLAP::showParameterContextMenu (const AudioParameter::Ptr& parameter, Point<float> position)
{
    return wrapper->showHostParameterContextMenu (parameter, position + processorEditor->getPosition());
}

void AudioPluginEditorCLAP::contentScaleChanged (float dpiScale)
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "editor contentScaleChanged: scale=" << String (dpiScale) << ", hasProcessorEditor=" << String (processorEditor != nullptr ? "true" : "false"));

    if (processorEditor == nullptr)
        return;

    processorEditor->contentScaleChanged (dpiScale);
}

void AudioPluginEditorCLAP::resized()
{
    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "editor resized: bounds=" << getBounds().toString() << ", hasProcessorEditor=" << String (processorEditor != nullptr ? "true" : "false"));

    if (processorEditor == nullptr)
        return;

    {
        const auto size = processorEditor->getConstrainedSizeToFit (getBounds().getSize().to<int>());

        const auto scoped = ScopedValueSetter<bool> (fittingEditor, true);
        processorEditor->setBounds ({ 0.0f, 0.0f, size.to<float>() });
    }

    wrapper->editorResized();
}

void AudioPluginEditorCLAP::snapToConstrainedSize()
{
    if (processorEditor == nullptr)
        return;

    const auto size = processorEditor->getConstrainedSizeToFit (getBounds().getSize().to<int>()).to<float>();

    YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "snapping to constrained size: " << getBounds().getSize().toString() << " -> " << size.toString());

    if (size != getBounds().getSize())
        setSize (size);
}

} // namespace yup

//==============================================================================

static const clap_plugin_factory_t plugin_factory = []
{
    clap_plugin_factory_t factory;

    factory.get_plugin_count = [] (const clap_plugin_factory* factory) -> uint32_t
    {
        return 1;
    };

    factory.get_plugin_descriptor = [] (const clap_plugin_factory* factory, uint32_t index) -> const clap_plugin_descriptor_t*
    {
        return index == 0 ? &yup::pluginDescriptor : nullptr;
    };

    factory.create_plugin = [] (const clap_plugin_factory* factory, const clap_host_t* host, const char* pluginId) -> const clap_plugin_t*
    {
        if (! clap_version_is_compatible (host->clap_version) || std::string_view (pluginId) != yup::pluginDescriptor.id)
        {
            YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "create_plugin rejected: versionCompatible=" << yup::String (clap_version_is_compatible (host->clap_version) ? "true" : "false") << ", pluginId=" << yup::String (pluginId));
            return nullptr;
        }

        auto wrapper = new yup::AudioPluginProcessorCLAP (host);

        YUP_MODULE_DBG (PLUGIN_CLIENT_CLAP, "create_plugin: wrapper=" << yup::describePointer (wrapper) << ", host=" << yup::describePointer (host) << ", pluginId=" << yup::String (pluginId));

        return wrapper->getPlugin();
    };

    return factory;
}();

//==============================================================================

static bool clapInit (const char*) noexcept
{
    return true;
}

static void clapDeinit() noexcept
{
}

static const void* clapGetFactory (const char* factoryId) noexcept
{
    if (std::string_view (factoryId) == CLAP_PLUGIN_FACTORY_ID)
        return std::addressof (plugin_factory);

    return nullptr;
}

extern "C" YUP_PLUGIN_ENTRY_POINT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION_INIT,
    clapInit,
    clapDeinit,
    clapGetFactory
};
