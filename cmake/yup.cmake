# ==============================================================================
#
#   This file is part of the YUP library.
#   Copyright (c) 2024 - kunitoki@gmail.com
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

#==============================================================================

include_guard (GLOBAL)

#==============================================================================

include (FetchContent)

#==============================================================================

function (_yup_message type)
    list (JOIN ARGN "" final_message)
    message (${type} "YUP -- ${final_message}")
endfunction()

#==============================================================================

function (_yup_setup_platform)
    set (platforms "")

    if (IOS OR CMAKE_SYSTEM_NAME MATCHES "iOS" OR CMAKE_TOOLCHAIN_FILE MATCHES ".*ios\.cmake$")
        set (platform "ios")
        list (APPEND platforms "ios" "apple" "posix" "mobile")

    elseif (ANDROID OR YUP_TARGET_ANDROID OR CMAKE_TOOLCHAIN_FILE MATCHES ".*android\.toolchain\.cmake$")
        set (platform "android")
        list (APPEND platforms "android" "posix" "mobile")

    elseif (EMSCRIPTEN OR CMAKE_TOOLCHAIN_FILE MATCHES ".*Emscripten\.cmake$")
        set (platform "emscripten")
        list (APPEND platforms "emscripten" "posix" "web")

    elseif (APPLE)
        set (platform "mac")
        list (APPEND platforms "mac" "apple" "posix" "desktop")

    elseif (WIN32)
        if (CMAKE_SYSTEM_NAME MATCHES "WindowsStore")
            set (platform "uwp")
            list (APPEND platforms "uwp" "msft" "desktop")
        else()
            set (platform "windows")
            list (APPEND platforms "windows" "msft" "desktop")
        endif()

    elseif (UNIX)
        set (platform "linux")
        list (APPEND platforms "linux" "posix" "desktop")

    else()
        _yup_message (FATAL_ERROR "Invalid unsupported platform")

    endif()

    _yup_message (STATUS "Setting up for ${platform} platform")
    _yup_message (STATUS "Running on cmake ${CMAKE_VERSION}")

    set (YUP_PLATFORM "${platform}" CACHE STRING INTERNAL)

    foreach (platform_name ${platforms})
        string (TOUPPER "${platform_name}" platform_name_upper)
        set (YUP_PLATFORM_${platform_name_upper} ON CACHE BOOL INTERNAL)
    endforeach()

endfunction()

#==============================================================================

# Initialize platform settings
_yup_setup_platform()

#==============================================================================

# Platform specific settings
if (YUP_PLATFORM_ANDROID)
    set (yup_enable_vulkan_default ON)
else()
    set (yup_enable_vulkan_default OFF)
endif()

option (YUP_ENABLE_VULKAN "Build the Vulkan renderer backend (the loader is resolved at runtime, never linked)" ${yup_enable_vulkan_default})
option (YUP_ANDROID_VALIDATION_LAYERS "Package the Khronos validation layer from the NDK into Android debug builds" OFF)
option (YUP_ENABLE_EMSCRIPTEN_THREADS "Build Emscripten targets with threads and shared memory, which audio needs and only cross-origin isolated pages can run" ON)
set (YUP_HOST_TOOL_JOBS "" CACHE STRING "Sources compiled at once when building a host tool (empty to derive it from the cores and memory of the machine)")

# SDL subsystems YUP does not use itself, for applications calling SDL directly
option (YUP_ENABLE_SDL_CAMERA "Build SDL with its camera subsystem" OFF)
option (YUP_ENABLE_SDL_JOYSTICK "Build SDL with its joystick and gamepad subsystems" OFF)
option (YUP_ENABLE_SDL_HAPTIC "Build SDL with its haptic subsystem, which needs YUP_ENABLE_SDL_JOYSTICK" OFF)
option (YUP_ENABLE_SDL_HIDAPI "Build SDL with its HIDAPI subsystem, and the HIDAPI drivers of the joystick subsystem" OFF)
option (YUP_ENABLE_SDL_POWER "Build SDL with its power subsystem" OFF)
option (YUP_ENABLE_SDL_SENSOR "Build SDL with its sensor subsystem" OFF)
option (YUP_ENABLE_SDL_TRAY "Build SDL with its system tray subsystem" OFF)

#==============================================================================

# Common includes
include (${CMAKE_CURRENT_LIST_DIR}/yup_utilities.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_dependencies.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_args.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_clap.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_vst3.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_standalone.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_au.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_auv3.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_aax.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/plugins/yup_plugin_lv2.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_modules.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_codesign.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_sdl.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_standalone.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_pluginval.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_embed_binary.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_bundle_resources.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_shader_bundler.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_dsp_compiler.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_cmajor.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_yui_resources.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_python.cmake)
include (${CMAKE_CURRENT_LIST_DIR}/yup_test_runner.cmake)

# Platform specific includes
include ("${CMAKE_CURRENT_LIST_DIR}/platforms/yup_${YUP_PLATFORM}.cmake")
