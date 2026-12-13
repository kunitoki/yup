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

# Called from the plugin format functions, so it reads their parsed YUP_ARG_* arguments directly.
function (_yup_configure_audio_plugin_bundle_info_plist output_file package_type)
    set (YUP_AUDIO_PLUGIN_BUNDLE_PACKAGE_TYPE "${package_type}")
    if ("${package_type}" STREQUAL "TDMw")
        configure_file ("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/platforms/mac/AudioPluginInfo_AAX.plist.in" "${output_file}" @ONLY)
    else()
        configure_file ("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/platforms/mac/AudioPluginInfo.plist.in" "${output_file}" @ONLY)
    endif()
    _yup_apple_set_plist_entries ("${output_file}" ${YUP_ARG_PLIST_ENTRIES})
endfunction()

#==============================================================================

function (yup_audio_plugin)
    # ==== Parse all known keywords so nothing leaks into unparsed.
    _yup_plugin_shared_args (one_value_args multi_value_args)
    cmake_parse_arguments (YUP_ARG "" "${one_value_args}" "${multi_value_args}" ${ARGN})

    _yup_set_default (YUP_ARG_TARGET_CXX_STANDARD 20)

    set (target_name "${YUP_ARG_TARGET_NAME}")
    set (target_ide_group "${YUP_ARG_TARGET_IDE_GROUP}")
    set (target_cxx_standard "${YUP_ARG_TARGET_CXX_STANDARD}")
    set (target_app_id "${YUP_ARG_TARGET_APP_ID}")
    set (target_bundle_id "${target_app_id}")

    set (additional_definitions "${YUP_ARG_DEFINITIONS}")
    set (additional_options "${YUP_ARG_COMPILE_OPTIONS}")
    set (additional_libraries "${YUP_ARG_ADDITIONAL_LIBRARIES}")

    string (REGEX REPLACE "[^A-Za-z0-9.-]" "-" target_bundle_id "${target_bundle_id}")

    # ==== Validation stage
    if (YUP_PLATFORM_EMSCRIPTEN)
        if (NOT YUP_ARG_PLUGIN_CREATE_STANDALONE)
            _yup_message (FATAL_ERROR "Only the standalone plugin format is supported on emscripten.")
            return()
        endif()

        _yup_message (STATUS "Building only the standalone plugin format on emscripten")
        foreach (plugin_format CLAP VST3 AU AUv3 AAX LV2)
            set (YUP_ARG_PLUGIN_CREATE_${plugin_format} OFF)
        endforeach()
    elseif (NOT YUP_PLATFORM_DESKTOP)
        if (NOT YUP_ARG_PLUGIN_CREATE_STANDALONE)
            _yup_message (FATAL_ERROR "Only the standalone plugin format is supported on mobile.")
            return()
        endif()

        _yup_message (STATUS "Building only the standalone plugin format on mobile")
        foreach (plugin_format CLAP VST3 AU AUv3 AAX LV2)
            set (YUP_ARG_PLUGIN_CREATE_${plugin_format} OFF)
        endforeach()
    endif()

    if (NOT YUP_ARG_PLUGIN_CREATE_CLAP AND NOT YUP_ARG_PLUGIN_CREATE_VST3 AND NOT YUP_ARG_PLUGIN_CREATE_STANDALONE AND NOT YUP_ARG_PLUGIN_CREATE_AU AND NOT YUP_ARG_PLUGIN_CREATE_AUv3 AND NOT YUP_ARG_PLUGIN_CREATE_AAX AND NOT YUP_ARG_PLUGIN_CREATE_LV2)
        _yup_message (FATAL_ERROR "At least one plugin type must be enabled (CLAP, VST3, AU, AUv3, AAX, or Standalone).")
        return()
    endif()

    set (target_modules "${YUP_ARG_MODULES}")
    list (APPEND target_modules yup_audio_plugin_client)
    if (YUP_ARG_PLUGIN_CREATE_STANDALONE)
        # The core is shared by all formats, so the standalone modules are part of every format binary
        list (APPEND target_modules yup_audio_devices yup_audio_gui)
    endif()
    _yup_module_check_circular_dependencies ("${target_name} audio plugin" "${target_modules}")
    _yup_module_check_theme_providers ("${target_name} audio plugin" "${target_modules}")

    # ==== Find dependencies
    include (FetchContent)
    _yup_fetch_sdl()

    _yup_target_list_contains ("${YUP_ARG_MODULES}" yup_audio_plugin_host has_audio_plugin_host)
    if (has_audio_plugin_host)
        _yup_collect_audio_plugin_host_dependencies ("${YUP_ARG_DEFINITIONS}" audio_plugin_host_libraries)
        list (APPEND additional_libraries ${audio_plugin_host_libraries})
    endif()

    # ==== Create the plugin core, compiled once and linked into every plugin format binary
    _yup_message (STATUS "Creating shared plugin core for user's plugin code")
    add_library (${target_name}_shared OBJECT)

    _yup_audio_plugin_common_definitions (plugin_definitions
        PLUGIN_ID ${YUP_ARG_PLUGIN_ID}
        PLUGIN_NAME ${YUP_ARG_PLUGIN_NAME}
        PLUGIN_VENDOR ${YUP_ARG_PLUGIN_VENDOR}
        PLUGIN_EMAIL ${YUP_ARG_PLUGIN_EMAIL}
        PLUGIN_VERSION ${YUP_ARG_PLUGIN_VERSION}
        PLUGIN_DESCRIPTION ${YUP_ARG_PLUGIN_DESCRIPTION}
        PLUGIN_URL ${YUP_ARG_PLUGIN_URL}
        PLUGIN_IS_SYNTH ${YUP_ARG_PLUGIN_IS_SYNTH}
        PLUGIN_IS_MONO ${YUP_ARG_PLUGIN_IS_MONO})

    set (core_definitions "")
    set (core_options "")
    set (core_libraries "")

    if (YUP_PLATFORM_EMSCRIPTEN)
        # Only the standalone format exists on emscripten, so the core is part of a standalone app
        _yup_emscripten_get_compile_settings (ON core_definitions core_options)
        list (APPEND core_definitions YUP_STANDALONE_APPLICATION=1)
    elseif (NOT YUP_PLATFORM_DESKTOP)
        # Only the standalone format exists on mobile, so the core is part of a standalone app
        list (APPEND core_definitions YUP_STANDALONE_APPLICATION=1)
    endif()

    if (YUP_ENABLE_PROFILING)
        list (APPEND core_definitions YUP_ENABLE_PROFILING=1)
        list (APPEND core_libraries perfetto::perfetto)
    endif()

    target_compile_features (${target_name}_shared PRIVATE cxx_std_${target_cxx_standard})

    target_compile_definitions (${target_name}_shared PRIVATE
        $<IF:$<CONFIG:Debug>,DEBUG=1,NDEBUG=1>
        YUP_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        YUP_MODAL_LOOPS_PERMITTED=1
        ${plugin_definitions}
        ${core_definitions}
        ${additional_definitions})

    target_compile_options (${target_name}_shared PRIVATE
        ${core_options}
        ${additional_options})

    target_link_libraries (${target_name}_shared PRIVATE
        $<COMPILE_ONLY:sdl::sdl>
        ${core_libraries}
        ${additional_libraries}
        ${target_modules})

    if (TARGET sdl_headers_copy)
        add_dependencies (${target_name}_shared sdl_headers_copy)
    endif()

    _yup_module_apply_arc_to_target_sources (${target_name}_shared
        ${additional_libraries}
        ${target_modules})

    if (YUP_ARG_PRECOMPILE_HEADERS)
        _yup_module_precompile_target_headers (${target_name}_shared "${YUP_ARG_PRECOMPILE_HEADERS}"
            ${additional_libraries}
            ${target_modules})
    endif()

    # Format binaries link the core objects, so they must not see the module INTERFACE_SOURCES
    # again: export the resolved compile settings for the per-format wrapper sources instead.
    foreach (compile_property IN ITEMS COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES INCLUDE_DIRECTORIES)
        set_property (TARGET ${target_name}_shared APPEND PROPERTY
            INTERFACE_${compile_property} "$<TARGET_PROPERTY:${target_name}_shared,${compile_property}>")
    endforeach()

    set (system_include_dirs "")
    set (visited_targets "")
    _yup_collect_system_include_directories (system_include_dirs visited_targets
        ${additional_libraries}
        ${target_modules})

    if (system_include_dirs)
        list (REMOVE_DUPLICATES system_include_dirs)
        set_property (TARGET ${target_name}_shared APPEND PROPERTY
            INTERFACE_SYSTEM_INCLUDE_DIRECTORIES ${system_include_dirs})
    endif()

    # OBJECT libraries linked PRIVATE into another OBJECT library only supply compile usage
    # requirements; forward them on INTERFACE so every plugin format binary links their objects.
    set (shared_object_libraries "")
    set (visited_object_targets "")
    _yup_collect_object_libraries (shared_object_libraries visited_object_targets
        ${core_libraries}
        ${additional_libraries}
        ${target_modules})

    if (shared_object_libraries)
        list (REMOVE_DUPLICATES shared_object_libraries)
        target_link_libraries (${target_name}_shared INTERFACE ${shared_object_libraries})
    endif()

    set_target_properties (${target_name}_shared PROPERTIES
        FOLDER "${YUP_ARG_TARGET_IDE_GROUP}"
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        OBJC_VISIBILITY_PRESET hidden
        OBJCXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC ON
        XCODE_GENERATE_SCHEME ON)

    # ==== Build CLAP plugin target
    if (YUP_ARG_PLUGIN_CREATE_CLAP)
        _yup_audio_plugin_create_clap(
            TARGET_BUNDLE_ID ${target_bundle_id}
            ${ARGN})
    endif()

    # ==== Build VST3 plugin target
    if (YUP_ARG_PLUGIN_CREATE_VST3)
        _yup_audio_plugin_create_vst3(
            TARGET_BUNDLE_ID ${target_bundle_id}
            ${ARGN})
    endif()

    # ==== Build standalone plugin target
    if (YUP_ARG_PLUGIN_CREATE_STANDALONE)
        _yup_audio_plugin_create_standalone(
            TARGET_BUNDLE_ID ${target_bundle_id}
            ${ARGN})
    endif()

    # ==== Build AUv2 plugin target (macOS only)
    if (YUP_ARG_PLUGIN_CREATE_AU AND YUP_PLATFORM_MAC)
        _yup_audio_plugin_create_au(
            TARGET_BUNDLE_ID ${target_bundle_id}
            ${ARGN})
    endif()

    # ==== Build AUv3 plugin target (macOS only for now, iOS support is planned)
    if (YUP_ARG_PLUGIN_CREATE_AUv3 AND YUP_PLATFORM_MAC)
        set (auv3_has_standalone OFF)
        set (auv3_standalone_target "")
        if (YUP_ARG_PLUGIN_CREATE_STANDALONE)
            set (auv3_has_standalone ON)
            set (auv3_standalone_target "${target_name}_standalone_plugin")
        endif()

        yup_plugin_auv3(
            TARGET_BUNDLE_ID ${target_bundle_id}
            HAS_STANDALONE ${auv3_has_standalone}
            STANDALONE_TARGET ${auv3_standalone_target}
            SHARED_LIBS ${target_name}_shared
            ${ARGN})
    endif()

    # ==== Build AAX plugin target
    if (YUP_ARG_PLUGIN_CREATE_AAX)
        _yup_audio_plugin_create_aax(
            TARGET_BUNDLE_ID ${target_bundle_id}
            ${ARGN})
    endif()

    # ==== Build LV2 plugin target
    if (YUP_ARG_PLUGIN_CREATE_LV2)
        _yup_audio_plugin_create_lv2 (
            TARGET_BUNDLE_ID ${target_bundle_id}
            ${ARGN})
    endif()

    # ==== Create composite target for all enabled plugin formats
    set (_all_plugin_targets "")
    if (YUP_ARG_PLUGIN_CREATE_CLAP)
        list (APPEND _all_plugin_targets ${target_name}_clap_plugin)
    endif()
    if (YUP_ARG_PLUGIN_CREATE_VST3)
        list (APPEND _all_plugin_targets ${target_name}_vst3_plugin)
    endif()
    if (YUP_ARG_PLUGIN_CREATE_STANDALONE)
        list (APPEND _all_plugin_targets ${target_name}_standalone_plugin)
    endif()
    if (YUP_ARG_PLUGIN_CREATE_AU AND YUP_PLATFORM_MAC)
        list (APPEND _all_plugin_targets ${target_name}_au_plugin)
    endif()
    if (YUP_ARG_PLUGIN_CREATE_AUv3 AND YUP_PLATFORM_MAC)
        list (APPEND _all_plugin_targets ${target_name}_auv3_plugin)
    endif()
    if (YUP_ARG_PLUGIN_CREATE_AAX AND TARGET ${target_name}_aax_plugin)
        list (APPEND _all_plugin_targets ${target_name}_aax_plugin)
    endif()
    if (YUP_ARG_PLUGIN_CREATE_LV2)
        list (APPEND _all_plugin_targets ${target_name}_lv2_plugin)
    endif()

    add_custom_target (${target_name} DEPENDS ${_all_plugin_targets})
    set_target_properties (${target_name} PROPERTIES
        FOLDER "${YUP_ARG_TARGET_IDE_GROUP}"
        XCODE_GENERATE_SCHEME ON)

endfunction()

#==============================================================================

function (yup_audio_plugin_copy_bundle target_name plugin_type plugin_product_name)
    if (NOT YUP_PLATFORM_MAC AND NOT YUP_PLATFORM_LINUX)
        return()
    endif()

    if (YUP_PLATFORM_LINUX AND "$ENV{HOME}" STREQUAL "")
        return()
    endif()

    # Parse optional LV2 arguments
    cmake_parse_arguments (ARG "" "LV2_BUNDLE_DIR;LV2_BUNDLE_NAME" "" ${ARGN})

    string (TOUPPER "${plugin_type}" plugin_type_upper)
    set (dependency_target ${target_name}_${plugin_type}_plugin)

    if (YUP_PLATFORM_LINUX)
        if ("${plugin_type}" STREQUAL "clap" OR "${plugin_type}" STREQUAL "vst3" OR "${plugin_type}" STREQUAL "lv2")
            set (target_file_name "${plugin_product_name}.${plugin_type}")
            set (plugin_target_path "$ENV{HOME}/.${plugin_type}")
        else()
            return()
        endif()
    elseif ("${plugin_type}" STREQUAL "au")
        set (target_file_name "${plugin_product_name}.component")
        set (plugin_target_path "$ENV{HOME}/Library/Audio/Plug-Ins/Components")
    elseif ("${plugin_type}" STREQUAL "auv3")
        set (target_file_name "${plugin_product_name}.appex")
        set (plugin_target_path "$ENV{HOME}/Library/Audio/Plug-Ins/AppExtensions")
    elseif ("${plugin_type}" STREQUAL "aax")
        set (target_file_name "${plugin_product_name}.aaxplugin")
        set (plugin_target_path "/Library/Application Support/Avid/Audio/Plug-Ins")
    else()
        set (target_file_name "${plugin_product_name}.${plugin_type}")
        set (plugin_target_path "$ENV{HOME}/Library/Audio/Plug-Ins/${plugin_type_upper}")
    endif()

    set (plugin_path "${plugin_target_path}/${target_file_name}")

    _yup_message (STATUS "Generating rule to copy ${plugin_type} plugin ${target_name}")

    if ("${plugin_type}" STREQUAL "clap")
        if (YUP_PLATFORM_MAC)
            set (source_plugin_path "$<TARGET_BUNDLE_DIR:${dependency_target}>")
        else()
            set (source_plugin_path "$<TARGET_FILE:${dependency_target}>")
        endif()

        add_custom_command(TARGET ${dependency_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${plugin_target_path}"
            COMMAND ${CMAKE_COMMAND} -E rm -rf "${plugin_path}"
            COMMAND ${CMAKE_COMMAND} -E create_symlink "${source_plugin_path}" "${plugin_path}"
            COMMENT "Symlinking CLAP plugin ${plugin_type_upper} plugin to ${plugin_path}"
            VERBATIM)
    elseif ("${plugin_type}" STREQUAL "vst3")
        if (YUP_PLATFORM_MAC AND NOT XCODE)
            set (source_plugin_path "$<TARGET_BUNDLE_DIR:${dependency_target}>")
        else()
            get_target_property (source_plugin_path ${dependency_target} SMTG_PLUGIN_PACKAGE_PATH)
            if (NOT source_plugin_path)
                set (source_plugin_path "$<TARGET_BUNDLE_DIR:${dependency_target}>")
            endif()
        endif()

        add_custom_command(TARGET ${dependency_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${plugin_target_path}"
            COMMAND ${CMAKE_COMMAND} -E rm -rf "${plugin_path}"
            COMMAND ${CMAKE_COMMAND} -E create_symlink "${source_plugin_path}" "${plugin_path}"
            COMMENT "Symlinking VST3 plugin ${plugin_type_upper} plugin to ${plugin_path}"
            VERBATIM)
    elseif ("${plugin_type}" STREQUAL "au")
        add_custom_command(TARGET ${dependency_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${plugin_target_path}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "$<TARGET_BUNDLE_DIR:${dependency_target}>" "${plugin_path}"
            COMMAND /bin/sh -c "killall -9 AudioComponentRegistrar 2>/dev/null; sleep 2; true"
            COMMENT "Copying AU plugin ${plugin_type_upper} to ${plugin_path}"
            VERBATIM)
    elseif ("${plugin_type}" STREQUAL "auv3")
        add_custom_command(TARGET ${dependency_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${plugin_target_path}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "$<TARGET_BUNDLE_DIR:${dependency_target}>" "${plugin_path}"
            COMMAND /bin/sh -c "killall -9 AudioComponentRegistrar 2>/dev/null; sleep 2; true"
            COMMENT "Copying AUv3 plugin ${plugin_type_upper} to ${plugin_path}"
            VERBATIM)
    elseif ("${plugin_type}" STREQUAL "aax")
        add_custom_command(TARGET ${dependency_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${plugin_target_path}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "$<TARGET_BUNDLE_DIR:${dependency_target}>" "${plugin_path}"
            COMMENT "Copying AAX plugin ${plugin_type_upper} to ${plugin_path}"
            VERBATIM)
    elseif ("${plugin_type}" STREQUAL "lv2")
        set (lv2_ds_store_cleanup "")
        if (YUP_PLATFORM_MAC)
            set (lv2_ds_store_cleanup COMMAND ${CMAKE_COMMAND} -E rm -rf "${plugin_target_path}/.DS_Store")
        endif()

        # The .lv2 bundle is already assembled in the build dir; copy it into the user location
        add_custom_command(TARGET ${dependency_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${plugin_target_path}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${ARG_LV2_BUNDLE_DIR}" "${plugin_path}"
            ${lv2_ds_store_cleanup}
            COMMENT "Copying LV2 bundle to ${plugin_path}"
            VERBATIM)
    else()
        _yup_message (FATAL_ERROR "Unsupported plugin type ${plugin_type} for copying bundle")
    endif()
endfunction()
