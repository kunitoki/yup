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
/** A DocumentWindow that hosts an AudioDeviceManagerPanel.

    Construct once and reuse. Call setVisible(true) to open; the panel's Close
    button and the native close button both hide rather than destroy the window.
    The panel applies changes immediately, so closing the window keeps them.
*/
class YUP_API AudioDeviceManagerWindow : public DocumentWindow
{
public:
    //==============================================================================
    /** Pass false for showMidiSection if the application manages MIDI itself.
        The window then shows only audio settings and skips MIDI notifications. */
    explicit AudioDeviceManagerWindow (AudioDeviceManager& manager,
                                       const ComponentNative::Options& options = {},
                                       bool showMidiSection = true);

    //==============================================================================
    /** @internal */
    void resized() override;
    /** @internal */
    void userTriedToCloseWindow() override;

private:
    std::unique_ptr<AudioDeviceManagerPanel> panel;
    MidiDeviceListConnection midiDeviceListConnection;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioDeviceManagerWindow)
};

} // namespace yup
