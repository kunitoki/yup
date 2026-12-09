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

namespace yup
{

//==============================================================================
/**
    An AudioProcessor running a Cmajor program.

    The endpoints of the main processor of the patch become what a host sees:

    - audio streams (`float32` or `float64`, mono or vectors) are the audio buses, in the order
      they are declared: the first input and the first output are the main ones, the others
      auxiliary;
    - `std::midi::Message` endpoints are the MIDI input and output, sample accurate;
    - the inputs Cmajor treats as parameters are AudioParameter objects with the ID of their
      endpoint, built from their annotation: `name`, `min`, `max`, `step`, `mid`, `init`,
      `unit`, `group`, `boolean`, `automatable`, `rampFrames` and `text`, either a format or a
      list of options;
    - output values and output events of a scalar type are read-only meter parameters, clamped
      to the `min` and `max` of their annotation (0 to 1 without one);
    - the other output events are queued for dispatchOutputEvents();
    - `std::timeline` tempo, time signature, transport and position inputs follow the play head.

    Parameters get a host ID hashed from their endpoint ID, so automation survives endpoints
    being added or reordered. AAX identifies parameters by position: keep their order there.

    Parameter values are sent at the start of each block, `value` endpoints ramping over their
    `rampFrames`. The state is the parameter values. The `view` and `worker` of a patch are not
    used, nor are its other input events.

    @code
    class MySynthPlugin final : public yup::CmajorProcessor
    {
    public:
        MySynthPlugin()
            : CmajorProcessor (yup::CmajorProgram::fromGenerated<MySynth>())
        {
        }
    };
    @endcode

    Without an editor of its own, the processor opens a GenericAudioProcessorEditor when
    `yup_audio_gui` is part of the build. Override hasEditor() and createEditor() for a custom
    one: a `.yui` document binds its controls to `params.<endpointID>` through an
    AudioParameterBindingProvider, meters included.

    @see CmajorProgram, AudioParameterBindingProvider
*/
class YUP_API CmajorProcessor : public AudioProcessor
{
public:
    //==============================================================================
    /** Creates the processor of a program. */
    explicit CmajorProcessor (const CmajorProgram& program);

    /** Destructor. */
    ~CmajorProcessor() override;

    //==============================================================================
    /** Receives an output event: the ID of its endpoint, the index of its type and its packed data. */
    using OutputEventCallback = std::function<void (const String& endpointID, uint32 typeIndex, const void* data, size_t size)>;

    /** Calls a function with the events written since the last call by the output endpoints
        that are neither MIDI nor meter parameters.

        Call it regularly from a single thread that is not the audio thread, such as a timer of
        the editor: events are dropped once 255 of them are pending.
    */
    void dispatchOutputEvents (const OutputEventCallback& callback);

    //==============================================================================
    /** @internal */
    void prepareToPlay (const AudioSpec& spec) override;
    /** @internal */
    void releaseResources() override;
    /** @internal */
    void processBlock (AudioProcessContext<float>& context) override;
    /** @internal */
    void flush() override;

    //==============================================================================
    /** @internal */
    int getCurrentPreset() const noexcept override { return 0; }
    /** @internal */
    void setCurrentPreset (int) noexcept override {}
    /** @internal */
    int getNumPresets() const override { return 0; }
    /** @internal */
    String getPresetName (int) const override { return {}; }
    /** @internal */
    void setPresetName (int, StringRef) override {}

    //==============================================================================
    /** @internal */
    bool supportsDataTreeState() const noexcept override { return true; }
    /** @internal */
    Result loadStateFromDataTree (const DataTree& state) override;
    /** @internal */
    Result saveStateIntoDataTree (DataTree& state) override;

    //==============================================================================
    /** Returns true when `yup_audio_gui` is part of the build, for the generic editor. */
    bool hasEditor() const override;

    /** Creates a GenericAudioProcessorEditor. */
    AudioProcessorEditor* createEditor() override;

private:
    //==============================================================================
    class Engine;

    explicit CmajorProcessor (std::unique_ptr<Engine> engineToUse);

    std::unique_ptr<Engine> engine;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CmajorProcessor)
};

} // namespace yup
