# ==============================================================================
#
#   This file is part of the YUP library.
#   Copyright (c) 2026 - kunitoki@gmail.com
#
#   YUP is an open source library subject to open-source licensing.
#
#   The code included in this file is provided under the terms of the ISC license
#   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
#   To use, copy, modify, and/or distribute this software for any purpose with or
#   without fee is hereby granted provided that the above copyright notice and
#   this permission notice appear in all copies.
#
#   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
#   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
#   DISCLAIMED.
#
# ==============================================================================

cmake_minimum_required(VERSION 3.31)

# ==== Prepare target
set (target_name example_ydsp)
set (target_version "2.0.1")

project (${target_name} VERSION ${target_version})

# ==== Generate the patch as C and compile it when building: editing it needs no configuration
yup_add_ydsp_patch (${target_name}_patch
    PATCH "${CMAKE_CURRENT_LIST_DIR}/patch/YdspExample.ydsp")

# ==== Define the audio plugin target and its properties
set (plugin_name "YupYdsp")
set (plugin_manufacturer "audio.yup")

yup_audio_plugin (
    TARGET_NAME ${target_name}
    TARGET_VERSION ${target_version}
    TARGET_APP_ID "${plugin_manufacturer}.${plugin_name}"
    TARGET_APP_NAMESPACE "${plugin_manufacturer}"
    TARGET_CXX_STANDARD 20
    TARGET_IDE_GROUP "Examples"
    PLUGIN_ID "${plugin_manufacturer}.${plugin_name}"
    PLUGIN_NAME "${plugin_name}"
    PLUGIN_VENDOR "${plugin_manufacturer}"
    PLUGIN_EMAIL "kunitoki@gmail.com"
    PLUGIN_VERSION "${target_version}"
    PLUGIN_DESCRIPTION "A small polyphonic synth written in YDSP."
    PLUGIN_URL "https://github.com/kunitoki/yup"
    PLUGIN_IS_SYNTH ON
    PLUGIN_IS_MONO OFF
    PLUGIN_CREATE_VST3 ON
    PLUGIN_CREATE_STANDALONE ON
    PLUGIN_AU_MANUFACTURER "Yup!"
    PLUGIN_AU_SUBTYPE "YpYd"
    PLUGIN_COPY_AFTER_BUILD OFF
    DEFINITIONS
        # The patch is compiled when building: nothing of the YDSP compiler is in the plugin
        YUP_DSP_JIT_ENABLE_COMPILER=0
    MODULES
        yup::yup_gui
        yup::yup_gui_theme
        yup::yup_audio_processors
        yup::yup_audio_gui
        yup::yup_dsp_jit)

# ==== Prepare sources
set (sources "${CMAKE_CURRENT_LIST_DIR}/source/YdspExamplePlugin.cpp")
source_group (TREE ${CMAKE_CURRENT_LIST_DIR}/ FILES ${sources})

# The plugin sources are compiled once into the shared plugin core, with the kernels of the patch
target_sources (${target_name}_shared PRIVATE ${sources})
target_link_libraries (${target_name}_shared PRIVATE ${target_name}_patch)
