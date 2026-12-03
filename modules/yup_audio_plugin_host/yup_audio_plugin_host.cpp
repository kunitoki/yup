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

#if YUP_MAC
#define YUP_CORE_INCLUDE_OBJC_HELPERS 1
#endif

#include "yup_audio_plugin_host.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>

#if YUP_MODULE_AVAILABLE_yup_gui && YUP_MODULE_AVAILABLE_yup_gui_widgets
#include <yup_gui_widgets/yup_gui_widgets.h>
#endif

#if YUP_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif YUP_MAC || YUP_LINUX
#include <cerrno>
#include <signal.h>
#include <unistd.h>
#endif

//==============================================================================
#include "host/yup_AudioPluginParameterMailbox.h"
#include "host/yup_AudioPluginBridgeProtocol.h"
#include "host/yup_AudioPluginFormat.cpp"
#include "host/yup_AudioPluginDatabase.cpp"
#include "host/yup_AudioPluginScannerWorker.cpp"
#include "host/yup_AudioPluginScanner.cpp"
#include "host/yup_AudioPluginInstance.cpp"

#if YUP_LINUX
#include <poll.h>
#include "native/yup_PluginFdDispatcher_linux.cpp"
#endif

#if YUP_DESKTOP
#include "host/yup_AudioPluginBridgeServer.cpp"
#include "host/yup_RemoteAudioPluginInstance.cpp"
#endif

//==============================================================================
#if YUP_AUDIO_PLUGIN_HOST_ENABLE_VST3
#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstprocesscontext.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivstmidicontrollers.h>
#include <pluginterfaces/vst/ivstnoteexpression.h>
#include <pluginterfaces/vst/ivstchannelcontextinfo.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivsthostapplication.h>
#include <pluginterfaces/vst/ivstunits.h>
#include <pluginterfaces/vst/vstpresetkeys.h>
#include <public.sdk/source/common/memorystream.h>
#include <public.sdk/source/vst/hosting/eventlist.h>
#include <public.sdk/source/vst/hosting/parameterchanges.h>
#include <public.sdk/source/vst/moduleinfo/moduleinfoparser.h>
#include <public.sdk/source/vst/vstpresetfile.h>

#if YUP_MODULE_AVAILABLE_yup_gui
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/gui/iplugviewcontentscalesupport.h>
#endif

#if YUP_MAC
#if YUP_MODULE_AVAILABLE_yup_gui
#import <AppKit/AppKit.h>
#endif
#include <CoreFoundation/CoreFoundation.h>
#endif

#include "native/yup_AudioPluginInstance_VST3.cpp"
#endif

//==============================================================================
#if YUP_AUDIO_PLUGIN_HOST_ENABLE_CLAP
#include <clap/clap.h>

#if YUP_MAC
#if YUP_MODULE_AVAILABLE_yup_gui
#import <AppKit/AppKit.h>
#endif
#include <CoreFoundation/CoreFoundation.h>
#endif

#if YUP_WINDOWS
#include <windows.h>
using CLAPModuleHandle = HMODULE;
#define clapLoadModule(p) LoadLibraryA (p)
#define clapGetAddress GetProcAddress
#define clapUnloadModule FreeLibrary
#else
#include <dlfcn.h>
using CLAPModuleHandle = void*;
#define clapLoadModule(p) dlopen (p, RTLD_LAZY | RTLD_LOCAL)
#define clapGetAddress dlsym
#define clapUnloadModule dlclose
#endif

#include "native/yup_AudioPluginInstance_CLAP.cpp"
#endif

//==============================================================================
#if YUP_AUDIO_PLUGIN_HOST_ENABLE_AU && YUP_MAC
#if YUP_MODULE_AVAILABLE_yup_gui
#import <AppKit/AppKit.h>
#endif
#import <AudioUnit/AudioUnit.h>
#if YUP_MODULE_AVAILABLE_yup_gui
#import <AudioUnit/AUCocoaUIView.h>
#endif
#import <AudioToolbox/AudioToolbox.h>
#import <AudioToolbox/AudioUnitUtilities.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreMIDI/CoreMIDI.h>

#include "native/yup_AudioPluginInstance_AU.mm"
#endif

//==============================================================================
#if YUP_AUDIO_PLUGIN_HOST_ENABLE_LV2
#include <lilv/lilv.h>

#include <lv2/core/lv2.h>
#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/atom/util.h>
#include <lv2/midi/midi.h>
#include <lv2/state/state.h>
#include <lv2/options/options.h>
#include <lv2/patch/patch.h>
#include <lv2/time/time.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/worker/worker.h>
#include <lv2/urid/urid.h>
#include <lv2/log/log.h>

#include "native/yup_AudioPluginInstance_LV2.cpp"
#endif
