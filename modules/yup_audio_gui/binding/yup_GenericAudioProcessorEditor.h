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
    An editor showing every parameter of a processor, for processors without one of their own.

    Each parameter is a row with its name and a control: a switch for a parameter of two
    values, a list for an enumerated one and a slider otherwise, with its value as text. A
    read-only parameter that is neither, such as a meter, is a bar. Rows come in the order of
    the parameters, under the module path of theirs when they have one, and scroll when they
    don't fit.

    The controls write their parameter inside a change gesture, so the host records them, and
    follow the changes made elsewhere.

    @code
    AudioProcessorEditor* MyProcessor::createEditor()
    {
        return new GenericAudioProcessorEditor (*this);
    }
    @endcode

    @see AudioProcessorEditor, AudioParameterAttachment

    @tags{UI}
*/
class YUP_API GenericAudioProcessorEditor : public AudioProcessorEditor
{
public:
    //==============================================================================
    /** Creates an editor for the parameters of a processor.

        @param processor      The processor, which must outlive the editor.
        @param refreshRateHz  How often the controls follow the parameters, as
                              AudioProcessorEditor::startParameterListening takes it.
    */
    explicit GenericAudioProcessorEditor (AudioProcessorBase& processor, int refreshRateHz = 60);

    /** Destructor. */
    ~GenericAudioProcessorEditor() override;

    //==============================================================================
    /** @internal */
    bool isResizable() const override { return true; }
    /** @internal */
    Size<int> getPreferredSize() const override;
    /** @internal */
    void resized() override;
    /** @internal */
    void paint (Graphics& g) override;

private:
    //==============================================================================
    class GroupHeader;
    class ParameterRow;

    static constexpr float sideMargin = 18.0f;
    static constexpr float topMargin = 4.0f;
    static constexpr float bottomMargin = 14.0f;

    float getContentHeight() const;

    // The viewport comes last: it lets go of the content before the content goes
    Component content;
    std::vector<std::unique_ptr<GroupHeader>> groupHeaders;
    std::vector<std::unique_ptr<ParameterRow>> rows;
    std::vector<std::pair<Component*, float>> items;
    Viewport viewport;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GenericAudioProcessorEditor)
};

} // namespace yup
