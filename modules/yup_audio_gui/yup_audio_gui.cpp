/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

#ifdef YUP_AUDIO_GUI_H_INCLUDED
/* When you add this cpp file to your project, you mustn't include it in a file where you've
   already included any other headers - just put it inside a file on its own, possibly with your config
   flags preceding it, but don't include anything else. That also includes avoiding any automatic prefix
   header files that the compiler may be using.
*/
#error "Incorrect use of YUP cpp file"
#endif

#include "yup_audio_gui.h"

#include <bit>

#if YUP_MAC || YUP_IOS || YUP_LINUX || YUP_ANDROID || YUP_BSD
#include <sys/stat.h>
#include <unistd.h>
#endif

//==============================================================================

#include "keyboard/yup_MidiKeyboardComponent.cpp"
#include "keyboard/yup_MidiWheelComponent.cpp"
#include "keyboard/yup_PitchWheelComponent.cpp"
#include "keyboard/yup_ModWheelComponent.cpp"
#include "displays/yup_SpectrumBinMapping.cpp"
#include "displays/yup_SpectrumAnalysis.cpp"
#include "displays/yup_SpectrumDisplayHelpers.h"
#include "displays/yup_SpectrumAnalyzerComponent.cpp"
#include "displays/yup_SpectrogramComponent.cpp"
#include "displays/yup_CartesianPlane.cpp"
#include "metering/yup_KMeterComponent.cpp"
#include "binding/yup_AudioParameterBindingProvider.cpp"
#include "binding/yup_GenericAudioProcessorEditor.cpp"
#include "binding/yup_AudioGuiComponentTypes.cpp"

#if YUP_MODULE_AVAILABLE_yup_audio_formats
#include "waveform/yup_AudioPeakProfile.cpp"
#include "waveform/yup_AudioPeakProfileCache.cpp"
#include "waveform/yup_AudioThumbnail.cpp"
#include "displays/yup_AudioViewComponent.cpp"
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_graph
#include "graph/yup_AudioGraphNodeView.cpp"
#include "graph/yup_AudioGraphComponent.cpp"
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_devices
#include "device_manager/yup_DeviceTypeSelector.cpp"
#include "device_manager/yup_DeviceIOSelector.cpp"
#include "device_manager/yup_RateBufferSelector.cpp"
#include "device_manager/yup_ChannelSection.cpp"
#include "device_manager/yup_MidiSection.cpp"
#include "device_manager/yup_AudioDeviceManagerPanel.cpp"
#include "device_manager/yup_AudioDeviceManagerWindow.cpp"
#endif
