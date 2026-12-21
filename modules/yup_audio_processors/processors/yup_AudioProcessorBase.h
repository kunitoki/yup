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

namespace yup
{

class AudioProcessorEditor;

//==============================================================================
/**
    Base class for all audio domains processors.

    The AudioProcessorBase class is the base class for all audio processing domain modules
    in the framework. It provides a common interface for processing parameters, handling
    presets, dealing with latency and tails, suspending and resuming processing, and
    communicating with hosts.

    Threading: besides processBlock(), the audio thread may call what never locks or
    allocates here: getParameters(), getParameterByHostID(), getParameterIndexByHostID(),
    getParameterIndex(), getHostParameterID(),
    getLatencySamples(), getTailSamples(), isSuspended(), isOfflineProcessing(),
    getSampleRate() and getSamplesPerBlock(), plus the realtime-safe calls of AudioParameter.

    Keep the rest on a non-realtime thread, as it locks, allocates or calls listeners:
    updateHostDisplay(), setLatencySamples(), suspendProcessing(), addListener(),
    removeListener(), setHostInfo(), getParameterByID() (it builds a String), the preset
    functions and every state load or save.

    State loads and saves are not synchronized with processBlock(): a host may call them
    while audio is running. Parameter values written with AudioParameter::setValue() are
    safe at any time; guard any other state yourself, with atomics or a
    ScopedProcessSuspension.

    @see AudioProcessorEditor, AudioParameter, AudioParameterHandle
*/
class YUP_API AudioProcessorBase
{
public:
    //==============================================================================
    /** Details about a processor-level change notification. */
    struct ChangeDetails
    {
        /** Returns a copy of these details with the latency change flag set. */
        ChangeDetails withLatencyChanged (bool shouldBeLatencyChanged) const noexcept
        {
            auto copy = *this;
            copy.latencyChanged = shouldBeLatencyChanged;
            return copy;
        }

        /** Returns a copy of these details with the tail length change flag set. */
        ChangeDetails withTailChanged (bool shouldBeTailChanged) const noexcept
        {
            auto copy = *this;
            copy.tailChanged = shouldBeTailChanged;
            return copy;
        }

        /** Returns a copy of these details with the parameter value change flag set. */
        ChangeDetails withParameterValuesChanged (bool shouldBeParameterValuesChanged) const noexcept
        {
            auto copy = *this;
            copy.parameterValuesChanged = shouldBeParameterValuesChanged;
            return copy;
        }

        /** Returns a copy of these details with the parameter metadata change flag set. */
        ChangeDetails withParameterInfoChanged (bool shouldBeParameterInfoChanged) const noexcept
        {
            auto copy = *this;
            copy.parameterInfoChanged = shouldBeParameterInfoChanged;
            return copy;
        }

        /** Returns a copy of these details with the non-parameter state change flag set. */
        ChangeDetails withNonParameterStateChanged (bool shouldBeNonParameterStateChanged) const noexcept
        {
            auto copy = *this;
            copy.nonParameterStateChanged = shouldBeNonParameterStateChanged;
            return copy;
        }

        /** Returns a copy of these details with the program change flag set. */
        ChangeDetails withProgramChanged (bool shouldBeProgramChanged) const noexcept
        {
            auto copy = *this;
            copy.programChanged = shouldBeProgramChanged;
            return copy;
        }

        /** Returns a copy of these details with the bus layout change flag set. */
        ChangeDetails withBusLayoutChanged (bool shouldBeBusLayoutChanged) const noexcept
        {
            auto copy = *this;
            copy.busLayoutChanged = shouldBeBusLayoutChanged;
            return copy;
        }

        /** True when the processor latency may have changed. */
        bool latencyChanged = false;

        /** True when the processor tail length may have changed. */
        bool tailChanged = false;

        /** True when one or more parameter values may have changed without a host automation event. */
        bool parameterValuesChanged = false;

        /** True when one or more parameter names, ranges, or display conversions may have changed. */
        bool parameterInfoChanged = false;

        /** True when non-parameter processor state may have changed. */
        bool nonParameterStateChanged = false;

        /** True when the program/preset has changed. */
        bool programChanged = false;

        /** True when the bus layout (number of buses or channels) has changed. */
        bool busLayoutChanged = false;
    };

    //==============================================================================
    /** Receives processor-level change notifications. */
    class Listener
    {
    public:
        virtual ~Listener() = default;

        /** Called when a processor-level property changes. */
        virtual void audioProcessorChanged (AudioProcessorBase* processor, const ChangeDetails& details) = 0;
    };

    //==============================================================================
    /** Constructs an AudioProcessorBase. */
    AudioProcessorBase (StringRef name);

    /** Destructs an AudioProcessorBase.

        Editors must be destroyed first. Parameter writers must have stopped, including
        writers in other processors sharing any of this processor's parameters.
    */
    virtual ~AudioProcessorBase();

    //==============================================================================
    /** Returns the name of the processor. */
    String getName() const { return processorName; }

    //==============================================================================
    /** Returns the parameters. */
    Span<const AudioParameter::Ptr> getParameters() const { return parameters; }

    /** Returns a parameter by stable ID, or nullptr when no such parameter exists. */
    AudioParameter::Ptr getParameterByID (StringRef parameterID) const;

    /** Returns a parameter by host-facing automation ID, or nullptr when no such parameter exists. */
    AudioParameter::Ptr getParameterByHostID (uint32 hostParameterID) const;

    /** Returns a parameter index by host-facing automation ID, or -1 when no such parameter exists. */
    int getParameterIndexByHostID (uint32 hostParameterID) const;

    /** Returns this owner's index for a possibly shared parameter, or -1 if absent. */
    int getParameterIndex (const AudioParameter& parameter) const noexcept;

    /** Returns the explicit host ID or this owner's index, or invalidHostParameterID if absent. */
    uint32 getHostParameterID (const AudioParameter& parameter) const noexcept;

    /** Adds a parameter.

        Call while constructing the processor, with no concurrent parameter writers or
        change-queue consumers. Shared parameters notify each registered processor using
        that processor's own parameter index.
    */
    void addParameter (AudioParameter::Ptr parameter);

    /** Returns the first parameter flagged as the designated bypass switch, or nullptr.

        @see AudioParameterBuilder::withBypass
    */
    AudioParameter::Ptr getBypassParameter() const;

    //==============================================================================
    /** Returns the queue of changed parameter indices an editor drains to refresh its controls.

        Every parameter added with addParameter() marks itself here from setValue(), on any
        thread, so host automation, editor edits and preset loads are all reported whether or
        not audio is running. This queue has a single consumer. While editors are listening,
        only their shared message-thread dispatcher may drain it.

        @see AudioProcessorEditor::startParameterListening, AudioParameterAttachment
    */
    ParameterChangeQueue& getParameterChangeQueue() noexcept { return parameterChangeQueue; }

    //==============================================================================
    /** Information about the host track or channel this processor is placed on.

        Fields are empty or unset when the host doesn't provide them.
    */
    struct HostInfo
    {
        /** The host track or channel name. */
        String trackName;

        /** The host track or channel color as 0xAARRGGBB, when available. */
        std::optional<uint32> trackColor;

        /** Returns true when both infos describe the same track. */
        bool operator== (const HostInfo& other) const noexcept = default;
    };

    /** Returns the latest track information provided by the host. Call from the message thread. */
    const HostInfo& getHostInfo() const noexcept { return hostInfo; }

    /** Called on the message thread when the host provides new track information.

        The default implementation does nothing; getHostInfo() already returns the new values.
    */
    virtual void hostInfoChanged (const HostInfo& newInfo) { ignoreUnused (newInfo); }

    /** Provides new host track information and calls hostInfoChanged() when it differs.

        Plugin wrappers call this with the information they receive from their host, and
        hosts call it on hosted plugin instances to forward their own track information.
        Call from the message thread.
    */
    void setHostInfo (const HostInfo& newInfo);

    //==============================================================================
    /** Adds a processor-level change listener. */
    void addListener (Listener* listener);

    /** Removes a processor-level change listener. */
    void removeListener (Listener* listener);

    /** Notifies listeners that processor-level details have changed. */
    void updateHostDisplay (ChangeDetails details);

    //==============================================================================
    /** Returns the critical section used to protect the audio processing code. */
    CriticalSection& getProcessLock() { return processLock; }

    /** Returns true if the processor is currently suspended. */
    bool isSuspended() const;

    /** Suspends or resumes the processor. */
    virtual void suspendProcessing (bool shouldSuspend);

    /** RAII helper class to automatically suspend and resume processing.

        @code
        {
            AudioProcessorBase::ScopedProcessSuspension suspension (*this);
            // processing is suspended within this scope
        }
        // processing is resumed here
    */
    struct ScopedProcessSuspension
    {
        /** Constructs a ScopedProcessSuspension and suspends processing. */
        explicit ScopedProcessSuspension (AudioProcessorBase& processor, bool startSuspended = true)
            : processor (processor)
        {
            if (startSuspended)
                setSuspended();
        }

        /** Destructs a ScopedProcessSuspension and resumes processing. */
        ~ScopedProcessSuspension()
        {
            if (wasSuspended)
                processor.suspendProcessing (false);
        }

        /** Manually suspends processing if it wasn't already suspended in the constructor. */
        void setSuspended()
        {
            if (wasSuspended)
                return;

            processor.suspendProcessing (true);
            wasSuspended = true;
        }

    private:
        AudioProcessorBase& processor;
        bool wasSuspended = false;
    };

    //==============================================================================
    /** Returns the current sample rate. */
    float getSampleRate() const { return sampleRate; }

    /** Returns the current block size in samples. */
    int getSamplesPerBlock() const { return samplesPerBlock; }

    //==============================================================================
    /** The value getTailSamples() returns for a tail that never ends. */
    static constexpr int infiniteTailSamples = std::numeric_limits<int>::max();

    /** Returns the length of the tail in samples.

        The tail is the output the processor keeps producing after its input went silent
        (reverbs, delays), not counting the latency reported by getLatencySamples(). Return 0
        when there is none and infiniteTailSamples when the output never ends (a frozen
        reverb, a self-oscillating filter).

        Hosts and plugin wrappers may call this from any thread, including the audio thread,
        so it must not block or allocate: return a constant or an atomic value. When the value
        changes, call updateHostDisplay() with ChangeDetails::withTailChanged from a
        non-realtime thread.

        @see infiniteTailSamples, getLatencySamples, DomainProcessor::processBlock
    */
    virtual int getTailSamples() { return 0; }

    /** Returns the latency in samples. */
    virtual int getLatencySamples() { return latencySamples.load(); }

    /** Sets the processor latency in samples and notifies listeners when it changes. */
    void setLatencySamples (int newLatencySamples);

    //==============================================================================
    /** Returns true when the processor is running in offline (non-realtime) mode. */
    bool isOfflineProcessing() const noexcept { return offlineProcessing.load(); }

    /** Called by the plugin wrapper to indicate offline vs. realtime rendering. */
    void setOfflineProcessing (bool offline) { offlineProcessing.store (offline); }

    //==============================================================================
    /** Returns the current preset index. */
    virtual int getCurrentPreset() const noexcept = 0;

    /** Sets the current preset index.

        @param index The index of the preset to select.
    */
    virtual void setCurrentPreset (int index) noexcept = 0;

    /** Returns the number of available user presets. */
    virtual int getNumPresets() const = 0;

    /** Returns the name of a preset by index.
      
        @param index The index of the preset.

        @return The name of the preset.
    */
    virtual String getPresetName (int index) const = 0;

    /** Sets the name of a preset by index.

        @param index The index of the preset.
        @param newName The new name for the preset.
    */
    virtual void setPresetName (int index, StringRef newName) = 0;

    //==============================================================================
    /** Returns true when this processor supports structured DataTree state.

        Processors that return true can use the default binary state transport,
        which serializes the DataTree state as XML into a MemoryBlock.
    */
    virtual bool supportsDataTreeState() const noexcept { return false; }

    /** Loads a preset from a structured DataTree.

        The default implementation returns a failure. Override this together with
        saveStateIntoDataTree() and supportsDataTreeState() for processors that
        want XML-readable state while still using MemoryBlock transport in plugin
        wrappers.

        @param state The structured state to load.

        @return The result of the operation.
    */
    virtual Result loadStateFromDataTree (const DataTree& state);

    /** Saves the current state into a structured DataTree.

        The implementation should assign a valid DataTree to @p state.

        @param state The structured state destination.

        @return The result of the operation.
    */
    virtual Result saveStateIntoDataTree (DataTree& state);

    /** Loads a preset from a memory block.

        The default implementation is available to processors that return true
        from supportsDataTreeState(): it parses XML from the memory block and
        forwards the resulting DataTree to loadStateFromDataTree(). Processors
        that need opaque binary state should override this method.

        @param memoryBlock The memory block to load the state from.

        @return The result of the operation.
    */
    virtual Result loadStateFromMemory (const MemoryBlock& memoryBlock);

    /** Saves the current state as a memory block.

        The default implementation is available to processors that return true
        from supportsDataTreeState(): it calls saveStateIntoDataTree() and writes
        the resulting XML into the memory block. Processors that need opaque
        binary state should override this method.

        @param memoryBlock The memory block to save the state to.

        @return The result of the operation.
    */
    virtual Result saveStateIntoMemory (MemoryBlock& memoryBlock);

    //==============================================================================
    /** @internal Used by plugin wrappers. */
    virtual void setPlaybackConfiguration (float sampleRate, int samplesPerBlock);

private:
    friend class AudioProcessorEditor;
    friend class SpectralBridge;

    bool replaceParameters (int offset, int count, Span<const AudioParameter::Ptr> replacements);

#if YUP_MODULE_AVAILABLE_yup_gui
    void dispatchParameterChanges();
    ListenerList<AudioProcessorEditor> parameterEditors;
    bool dispatchingParameterChanges = false;
#endif

    String processorName;

    std::vector<AudioParameter::Ptr> parameters;
    std::unordered_map<String, AudioParameter::Ptr> parameterMap;
    std::unordered_map<uint32, int> parameterHostIDMap;
    ListenerList<Listener, Array<Listener*, CriticalSection>> listeners;
    HostInfo hostInfo;

    float sampleRate = 44100.0f;
    int samplesPerBlock = 1024;
    std::atomic<int> latencySamples { 0 };

    CriticalSection processLock;
    std::atomic<int> processIsSuspended { 0 };
    std::atomic<bool> offlineProcessing { false };

    ParameterChangeQueue parameterChangeQueue;
};

} // namespace yup
