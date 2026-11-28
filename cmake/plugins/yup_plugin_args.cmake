# ==============================================================================
#
#   This file is part of the YUP library.
#   Copyright (c) 2026 - kunitoki@gmail.com
#
#   YUP is an open source library subject to open-source licensing.
#
#   The code included in this file is provided under the terms of the ISC license
#   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
#   to use, copy, modify, and/or distribute this software for any purpose with or
#   without fee is hereby granted provided that the above copyright notice and
#   this permission notice appear in all copies.
#
#   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
#   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
#   DISCLAIMED.
#
# ==============================================================================

# Shared argument lists for all plugin functions (yup_audio_plugin and each
# _yup_audio_plugin_create_* / yup_plugin_auv3).
#
# Every function that receives user-facing keyword arguments must recognise
# the full set so that cmake_parse_arguments doesn't dump everything after the
# first unknown keyword into UNPARSED_ARGUMENTS.
#
# Call _yup_plugin_shared_args(one_value_args multi_value_args) to populate the base arg lists, then optionally
# append extra format-specific keywords before calling cmake_parse_arguments.

function (_yup_plugin_shared_args one_value_output multi_value_output)
    set (${one_value_output}
        TARGET_NAME TARGET_VERSION TARGET_APP_ID TARGET_APP_NAMESPACE TARGET_CXX_STANDARD TARGET_IDE_GROUP TARGET_BUNDLE_ID
        PLUGIN_CREATE_CLAP PLUGIN_CREATE_VST3 PLUGIN_CREATE_STANDALONE PLUGIN_CREATE_AU PLUGIN_CREATE_AUv3 PLUGIN_CREATE_AAX PLUGIN_CREATE_LV2
        PLUGIN_ID PLUGIN_NAME PLUGIN_VENDOR PLUGIN_EMAIL PLUGIN_VERSION PLUGIN_DESCRIPTION PLUGIN_URL
        PLUGIN_IS_SYNTH PLUGIN_IS_MONO
        PLUGIN_AU_SUBTYPE PLUGIN_AU_MANUFACTURER PLUGIN_AU_SANDBOX_SAFE
        PLUGIN_AAX_MANUFACTURER_ID PLUGIN_AAX_PRODUCT_ID PLUGIN_AAX_PLUGIN_ID_NATIVE PLUGIN_AAX_PLUGIN_ID_AUDIOSUITE
        PLUGIN_AAX_CATEGORY PLUGIN_AAX_PAGE_TABLE_FILE
        PLUGIN_VST3_AUTO_MANIFEST
        PLUGIN_CODESIGN_IDENTITY PLUGIN_CODESIGN_TEAM PLUGIN_APPLE_ENTITLEMENTS PLUGIN_HARDENED_RUNTIME
        PLUGIN_COPYRIGHT
        PLUGIN_COPY_AFTER_BUILD
        PLUGIN_ICON_BIG PLUGIN_ICON_SMALL
        PLUGIN_MICROPHONE_USAGE PLUGIN_APP_CATEGORY
        HAS_STANDALONE STANDALONE_TARGET
        CUSTOM_SHELL INITIAL_MEMORY PTHREAD_POOL_SIZE STACK_SIZE
        PARENT_SCOPE)

    set (${multi_value_output}
        DEFINITIONS OPTIONS PRECOMPILE_HEADERS
        MODULES LINK_OPTIONS SHARED_LIBS ADDITIONAL_LIBRARIES
        PLUGIN_CLAP_FEATURES PLUGIN_VST3_CATEGORIES PLUGIN_HARDENED_RUNTIME_OPTIONS PLUGIN_CUSTOM_PLIST
        PRELOAD_FILES
        PARENT_SCOPE)
endfunction()

#==============================================================================

# The name of the plugin on disk: PLUGIN_NAME, or the target name when the plugin has none.
# Called from the plugin format functions, so it reads their parsed YUP_ARG_* arguments directly.
function (_yup_audio_plugin_get_product_name output_variable)
    set (product_name "${YUP_ARG_PLUGIN_NAME}")
    if ("${product_name}" STREQUAL "")
        set (product_name "${YUP_ARG_TARGET_NAME}")
    endif()

    set (${output_variable} "${product_name}" PARENT_SCOPE)
endfunction()

# The icon of the plugin: PLUGIN_ICON_BIG, or PLUGIN_ICON_SMALL when it is the only one given.
# Called from the plugin format functions, so it reads their parsed YUP_ARG_* arguments directly.
function (_yup_audio_plugin_get_icon output_variable)
    set (plugin_icon "${YUP_ARG_PLUGIN_ICON_BIG}")
    if ("${plugin_icon}" STREQUAL "")
        set (plugin_icon "${YUP_ARG_PLUGIN_ICON_SMALL}")
    endif()

    if (NOT "${plugin_icon}" STREQUAL "")
        get_filename_component (plugin_icon "${plugin_icon}" ABSOLUTE)
    endif()

    set (${output_variable} "${plugin_icon}" PARENT_SCOPE)
endfunction()

# Builds a plugin format in the directory of that format. The formats share the plugin name, so
# apart they don't overwrite what the linker writes beside each binary (.pdb, .lib, .ilk).
function (_yup_audio_plugin_set_output_directory plugin_target plugin_format)
    set (output_directory "${CMAKE_CURRENT_BINARY_DIR}/${plugin_format}")

    set_target_properties (${plugin_target} PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${output_directory}"
        LIBRARY_OUTPUT_DIRECTORY "${output_directory}"
        RUNTIME_OUTPUT_DIRECTORY "${output_directory}")
endfunction()

#==============================================================================

# AudioUnit types, subtypes and manufacturers are OSType four character codes
function (_yup_audio_plugin_check_au_codes subtype manufacturer)
    foreach (code_name subtype manufacturer)
        string (LENGTH "${${code_name}}" code_length)
        if (NOT code_length EQUAL 4)
            string (TOUPPER "${code_name}" arg_name)
            _yup_message (FATAL_ERROR "PLUGIN_AU_${arg_name} must be exactly 4 characters, got \"${${code_name}}\"")
        endif()
    endforeach()
endfunction()

# Sets the AudioComponents plist values shared by AUv2 and AUv3: hosts listing components through
# AVAudioUnitComponentManager (FL Studio, Hosting AU) expect a "Vendor: Name" name, a
# 0xMMMMmmbb encoded version and a category tag
function (_yup_audio_plugin_set_au_component_values name vendor manufacturer version is_synth)
    if ("${vendor}" STREQUAL "")
        set (vendor "${manufacturer}")
    endif()

    string (REGEX MATCHALL "[0-9]+" version_parts "${version}")
    list (APPEND version_parts 0 0 0)
    list (GET version_parts 0 version_major)
    list (GET version_parts 1 version_minor)
    list (GET version_parts 2 version_patch)
    math (EXPR encoded_version "(${version_major} << 16) | ((${version_minor} & 255) << 8) | (${version_patch} & 255)")

    if (is_synth)
        set (PLUGIN_AU_TAG "Synthesizer" PARENT_SCOPE)
    else()
        set (PLUGIN_AU_TAG "Effects" PARENT_SCOPE)
    endif()

    set (PLUGIN_AU_COMPONENT_NAME "${vendor}: ${name}" PARENT_SCOPE)
    set (PLUGIN_AU_COMPONENT_VERSION "${encoded_version}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_apply_binary_optimizations target_name)
    cmake_parse_arguments (YUP_ARG "" "" "EXPORTED_SYMBOLS" ${ARGN})

    # Some platforms (e.g. the Android gradle standalone) expose the plugin as a
    # custom/utility target that is not compiled by CMake; skip those.
    if (NOT TARGET ${target_name})
        return()
    endif()

    get_target_property (target_type ${target_name} TYPE)
    if (target_type STREQUAL "UTILITY" OR target_type STREQUAL "INTERFACE_LIBRARY")
        return()
    endif()

    set (release_config "$<CONFIG:Release,MinSizeRel>")

    if (MSVC)
        target_compile_options (${target_name} PRIVATE
            $<${release_config}:/Gy>
            $<${release_config}:/Gw>)

        target_link_options (${target_name} PRIVATE
            $<${release_config}:/OPT:REF>
            $<${release_config}:/OPT:ICF>)
    else()
        target_compile_options (${target_name} PRIVATE
            $<${release_config}:-ffunction-sections>
            $<${release_config}:-fdata-sections>)

        if (YUP_PLATFORM_APPLE)
            target_link_options (${target_name} PRIVATE
                $<${release_config}:LINKER:-dead_strip>
                $<${release_config}:LINKER:-x>)

            foreach (exported_symbol ${YUP_ARG_EXPORTED_SYMBOLS})
                target_link_options (${target_name} PRIVATE
                    $<${release_config}:LINKER:-exported_symbol,_${exported_symbol}>)
            endforeach()
        elseif (YUP_PLATFORM_LINUX)
            target_link_options (${target_name} PRIVATE
                $<${release_config}:LINKER:--gc-sections>
                $<${release_config}:LINKER:-s>)

            if (YUP_ARG_EXPORTED_SYMBOLS)
                set (export_script "${CMAKE_CURRENT_BINARY_DIR}/${target_name}_exports.map")
                file (WRITE "${export_script}" "{\n  global:\n")

                foreach (exported_symbol ${YUP_ARG_EXPORTED_SYMBOLS})
                    file (APPEND "${export_script}" "    ${exported_symbol};\n")
                endforeach()

                file (APPEND "${export_script}" "  local:\n    *;\n};\n")

                target_link_options (${target_name} PRIVATE
                    $<${release_config}:LINKER:--version-script=${export_script}>)
            endif()
        endif()
    endif()
endfunction()

function (_yup_audio_plugin_apply_binary_optimizations target_name)
    _yup_apply_binary_optimizations (${target_name} ${ARGN})
endfunction()
