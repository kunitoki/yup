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

/**
    An AudioProcessor that wraps a loaded third-party plugin.

    Concrete subclasses are created by AudioPluginFormat::loadPlugin() - callers
    never instantiate this directly. Interact with the plugin through the
    AudioProcessor interface; format-specific behaviour stays in the subclass.

    Ownership: returned as std::unique_ptr<AudioPluginInstance> from loadPlugin().
*/
class AudioPluginInstance : public AudioProcessor
{
public:
    //==============================================================================

    /** @internal Used by format backends. */
    AudioPluginInstance (const AudioPluginDescription& description,
                         AudioBusLayout busLayout);

    ~AudioPluginInstance() override;

    //==============================================================================

    /** Returns the description that was used to load this instance. */
    const AudioPluginDescription& getDescription() const noexcept;

    //==============================================================================

    /** Returns the format type of this instance. */
    AudioPluginFormatType getFormatType() const noexcept;

    //==============================================================================

    /** Sets whether this instance should render in offline/non-realtime mode. */
    void setNonRealtime (bool shouldBeNonRealtime) noexcept;

    /** Returns true when this instance is rendering in offline/non-realtime mode. */
    bool isNonRealtime() const noexcept;

    /** Sets whether processBlock() should render the hosted plugin bypassed.

        When the hosted plugin exposes its own bypass parameter, the instance drives that
        parameter instead, so the plugin keeps processing and handles latency and tails.
        Edits of that parameter from the plugin editor or automation update this state too.
    */
    void setBypassed (bool shouldBeBypassed) noexcept;

    /** Returns true when this instance is currently bypassed. */
    bool isBypassed() const noexcept;

    /** Processes a bypassed single-precision block by copying matching inputs to
        outputs and clearing outputs without matching inputs.
    */
    void processBlockBypassed (AudioProcessContext<float>& context) override;

    /** Processes a bypassed double-precision block by copying matching inputs to
        outputs and clearing outputs without matching inputs.
    */
    void processBlockBypassed (AudioProcessContext<double>& context) override;

protected:
    AudioPluginDescription pluginDescription;

    /** Records a native preparation without re-entering prepareToPlay(). */
    void preparePlugin (const AudioSpec& spec, bool preferDoublePrecision = false);

    /** Silences both flat and separate outputs when native processing fails. */
    template <typename Sample>
    static void clearPluginBlock (AudioProcessContext<Sample>& context) noexcept
    {
        context.audio.clear();
        for (auto& bus : context.outputs)
            for (int channel = 0; channel < bus.getNumChannels(); ++channel)
                if (auto* output = bus.getWritePointer (channel))
                    FloatVectorOperations::clear (output, context.audio.getNumSamples());

        context.midi.clear();
    }

    /** Preallocated conversion storage for plugins running in double precision. */
    class DoublePrecisionBuffer
    {
    public:
        void prepare (const AudioBusLayout& layout, int maxBlockSize);

        template <typename Render>
        void process (AudioProcessContext<float>& context, Render render)
        {
            AudioProcessContext<double> converted { audio, context.midi, context.params, context.playHead };
            if (! convert (context, converted))
                return clearPluginBlock (context);

            render (converted);
            copyOutputs (context);
        }

    private:
        bool convert (AudioProcessContext<float>& context, AudioProcessContext<double>& converted);
        void copyOutputs (AudioProcessContext<float>& context) const;

        AudioBuffer<double> audio, buses;
        std::vector<AudioBusBufferView<const double>> inputs;
        std::vector<AudioBusBufferView<double>> outputs;
        int maxInputs = 0;
        int maxChannels = 0;
    };

    /** Called after setNonRealtime() changes state. */
    virtual void nonRealtimeStateChanged() {}

    /** Called after setBypassed() changes state. */
    virtual void bypassStateChanged() {}

private:
    bool nonRealtime = false;
    std::atomic<bool> bypassed { false };

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioPluginInstance)
};

} // namespace yup
