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

AudioDeviceManagerWindow::AudioDeviceManagerWindow (AudioDeviceManager& manager,
                                                    const ComponentNative::Options& options,
                                                    bool showMidiSection)
    : DocumentWindow (ComponentNative::Options (options).withResizableWindow (true))
    , panel (std::make_unique<AudioDeviceManagerPanel> (manager, showMidiSection))
{
    setTitle ("Audio Device Settings");
    panel->onClose = [this]
    {
        setVisible (false);
    };
    addAndMakeVisible (*panel);
    midiDeviceListConnection = panel->makeMidiDeviceListConnection();
    const auto height = showMidiSection ? 680 : jmin (680, static_cast<int> (panel->getPreferredHeight()));
    centreWithSize ({ 520, height });
}

void AudioDeviceManagerWindow::resized()
{
    panel->setBounds (getLocalBounds());
}

void AudioDeviceManagerWindow::userTriedToCloseWindow()
{
    setVisible (false);
}

} // namespace yup
