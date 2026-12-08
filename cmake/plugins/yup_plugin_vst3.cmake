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

include_guard (GLOBAL)

#==============================================================================

function (_yup_fetch_vst3sdk)
    if (NOT TARGET sdk)
        _yup_message (STATUS "Fetching VST3 SDK")

        set (SMTG_CREATE_MODULE_INFO OFF)
        set (SMTG_ADD_VST3_UTILITIES OFF)
        set (SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF)
        set (SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF)
        set (SMTG_ENABLE_VSTGUI_SUPPORT OFF)
        set (SMTG_CREATE_PLUGIN_LINK OFF)

        if (CMAKE_OSX_ARCHITECTURES MATCHES "x86_64" AND CMAKE_OSX_ARCHITECTURES MATCHES "arm64")
            set (SMTG_BUILD_UNIVERSAL_BINARY ON CACHE BOOL "Build VST3 as a universal binary" FORCE)
        else()
            set (SMTG_BUILD_UNIVERSAL_BINARY OFF CACHE BOOL "Build VST3 as a universal binary" FORCE)
        endif()

        if (NOT YUP_PLATFORM_MAC OR XCODE)
            set (SMTG_RUN_VST_VALIDATOR ON)
        else()
            set (SMTG_RUN_VST_VALIDATOR OFF)
        endif()

        _yup_fetchcontent_declare (vst3sdk
            GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
            GIT_TAG        master
            GIT_SUBMODULES "base" "cmake" "pluginterfaces" "public.sdk")

        FetchContent_MakeAvailable (vst3sdk)

        foreach (vst3sdk_target base pluginterfaces sdk_common sdk sdk_hosting)
            if (TARGET ${vst3sdk_target})
                target_compile_options (${vst3sdk_target} PRIVATE
                    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wno-deprecated-declarations>)
            endif()
        endforeach()
    endif()

    if (NOT TARGET yup_audio_plugin_host_vst3sdk)
        add_library (yup_audio_plugin_host_vst3sdk INTERFACE)
        target_link_libraries (yup_audio_plugin_host_vst3sdk INTERFACE sdk)

        set (vst3sdk_source_dir "")
        if (DEFINED vst3sdk_SOURCE_DIR)
            set (vst3sdk_source_dir "${vst3sdk_SOURCE_DIR}")
        elseif (TARGET sdk)
            get_target_property (vst3sdk_source_dir sdk SOURCE_DIR)
        endif()

        set (vst3sdk_memorystream_source "${vst3sdk_source_dir}/public.sdk/source/common/memorystream.cpp")
        if (vst3sdk_source_dir AND EXISTS "${vst3sdk_memorystream_source}")
            target_sources (yup_audio_plugin_host_vst3sdk INTERFACE "${vst3sdk_memorystream_source}")
        endif()

        set (vst3sdk_parameterchanges_source "${vst3sdk_source_dir}/public.sdk/source/vst/hosting/parameterchanges.cpp")
        if (vst3sdk_source_dir AND EXISTS "${vst3sdk_parameterchanges_source}")
            target_sources (yup_audio_plugin_host_vst3sdk INTERFACE "${vst3sdk_parameterchanges_source}")
        endif()

        set (vst3sdk_eventlist_source "${vst3sdk_source_dir}/public.sdk/source/vst/hosting/eventlist.cpp")
        if (vst3sdk_source_dir AND EXISTS "${vst3sdk_eventlist_source}")
            target_sources (yup_audio_plugin_host_vst3sdk INTERFACE "${vst3sdk_eventlist_source}")
        endif()

        set (vst3sdk_moduleinfoparser_source "${vst3sdk_source_dir}/public.sdk/source/vst/moduleinfo/moduleinfoparser.cpp")
        if (vst3sdk_source_dir AND EXISTS "${vst3sdk_moduleinfoparser_source}")
            target_sources (yup_audio_plugin_host_vst3sdk INTERFACE "${vst3sdk_moduleinfoparser_source}")
        endif()
    endif()
endfunction()

#==============================================================================

function (_yup_audio_plugin_create_vst3)
    # ==== Parse arguments — recognise all possible keywords from parent call
    _yup_plugin_shared_args (one_value_args multi_value_args)
    cmake_parse_arguments (YUP_ARG "" "${one_value_args}" "${multi_value_args}" ${ARGN})

    # ==== Set defaults for optional args
    _yup_set_default (YUP_ARG_PLUGIN_VST3_AUTO_MANIFEST ON)
    _yup_set_default (YUP_ARG_PLUGIN_COPY_AFTER_BUILD ON)

    set (target_name "${YUP_ARG_TARGET_NAME}")
    set (target_version "${YUP_ARG_TARGET_VERSION}")
    set (target_ide_group "${YUP_ARG_TARGET_IDE_GROUP}")
    set (target_bundle_id "${YUP_ARG_TARGET_BUNDLE_ID}")
    set (target_app_namespace "${YUP_ARG_TARGET_APP_NAMESPACE}")
    set (target_cxx_standard "${YUP_ARG_TARGET_CXX_STANDARD}")
    _yup_audio_plugin_get_product_name (plugin_product_name)

    _yup_fetch_vst3sdk()

    _yup_message (STATUS "Setting up VST3 plugin client")
    get_directory_property (_yup_vst3_saved_compile_options COMPILE_OPTIONS)
    smtg_enable_vst3_sdk()
    set_directory_properties (PROPERTIES COMPILE_OPTIONS "${_yup_vst3_saved_compile_options}")

    _yup_module_setup_plugin_client (
        ${target_name}
        yup_audio_plugin_client
        ${target_ide_group}
        vst3
        PLUGIN_VST3_CATEGORIES ${YUP_ARG_PLUGIN_VST3_CATEGORIES})

    _yup_message (STATUS "Creating VST3 plugin target")

    _yup_audio_plugin_get_icon (plugin_icon)
    if (plugin_icon)
        cmake_path (REPLACE_EXTENSION plugin_icon LAST_ONLY ".ico" OUTPUT_VARIABLE plugin_folder_icon)
        if (EXISTS "${plugin_folder_icon}")
            set (SMTG_PACKAGE_ICON_PATH "${plugin_folder_icon}")
        endif()
    endif()

    smtg_add_vst3plugin (${target_name}_vst3_plugin PACKAGE_NAME "${plugin_product_name}")

    target_compile_features (${target_name}_vst3_plugin PRIVATE cxx_std_${target_cxx_standard})

    target_compile_definitions (${target_name}_vst3_plugin PRIVATE
        YUP_AUDIO_PLUGIN_ENABLE_VST3=1
        YUP_STANDALONE_APPLICATION=0)

    _yup_sdl_configure_private_static_target ("${target_name}_vst3_plugin" vst3_sdl_symbols_sdl_target)
    set (vst3_plugin_bundle_libraries
        ${vst3_sdl_symbols_sdl_target})

    target_link_libraries (${target_name}_vst3_plugin PRIVATE
        ${target_name}_shared
        sdk
        ${target_name}_vst3
        ${vst3_plugin_bundle_libraries})

    _yup_module_apply_arc_to_target_sources (${target_name}_vst3_plugin
        ${target_name}_shared
        sdk
        ${target_name}_vst3
        ${vst3_plugin_bundle_libraries})

    set_target_properties (${target_name}_vst3_plugin PROPERTIES
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        OBJC_VISIBILITY_PRESET hidden
        OBJCXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        FOLDER "${target_ide_group}"
        XCODE_GENERATE_SCHEME ON)

    if (YUP_PLATFORM_LINUX)
        smtg_get_linux_architecture_name()
        get_target_property (vst3_binary_dir ${target_name}_vst3_plugin SMTG_PLUGIN_BINARY_DIR)
        get_target_property (vst3_package_name ${target_name}_vst3_plugin SMTG_PLUGIN_PACKAGE_NAME)
        get_target_property (vst3_package_contents ${target_name}_vst3_plugin SMTG_PLUGIN_PACKAGE_CONTENTS)

        set_target_properties (${target_name}_vst3_plugin PROPERTIES
            PREFIX ""
            SUFFIX ".so"
            SMTG_PLUGIN_PACKAGE_PATH "${vst3_binary_dir}/$<CONFIG>/${vst3_package_name}")

        foreach (config ${CMAKE_CONFIGURATION_TYPES})
            string (TOUPPER ${config} config_upper)
            set_target_properties (${target_name}_vst3_plugin PROPERTIES
                LIBRARY_OUTPUT_DIRECTORY_${config_upper} "${vst3_binary_dir}/${config}/${vst3_package_name}/${vst3_package_contents}/${LINUX_ARCHITECTURE_NAME}")
        endforeach()
    else()
        set_target_properties (${target_name}_vst3_plugin PROPERTIES SUFFIX ".vst3")
    endif()

    if (YUP_PLATFORM_LINUX)
        _yup_audio_plugin_apply_binary_optimizations (${target_name}_vst3_plugin
            EXPORTED_SYMBOLS GetPluginFactory ModuleEntry ModuleExit)
    else()
        _yup_audio_plugin_apply_binary_optimizations (${target_name}_vst3_plugin)
    endif()

    set (vst3_plugin_binary_path "$<TARGET_FILE:${target_name}_vst3_plugin>")
    set (vst3_pluginval_path "${vst3_plugin_binary_path}")
    get_target_property (vst3_plugin_package_path ${target_name}_vst3_plugin SMTG_PLUGIN_PACKAGE_PATH)
    if (vst3_plugin_package_path)
        set (vst3_pluginval_path "${vst3_plugin_package_path}")
    else()
        set (vst3_plugin_package_path "${vst3_plugin_binary_path}")
    endif()
    if (YUP_PLATFORM_MAC)
        smtg_target_set_bundle (${target_name}_vst3_plugin
            BUNDLE_IDENTIFIER "${target_bundle_id}"
            COMPANY_NAME "kunitoki")

        set (vst3_plist_output "${CMAKE_CURRENT_BINARY_DIR}/${target_name}_vst3_plugin.plist")
        _yup_configure_audio_plugin_bundle_info_plist ("${vst3_plist_output}" "BNDL")

        set_target_properties (${target_name}_vst3_plugin PROPERTIES
            MACOSX_BUNDLE_INFO_PLIST "${vst3_plist_output}"
            MACOSX_BUNDLE_BUNDLE_NAME "${plugin_product_name}"
            MACOSX_BUNDLE_BUNDLE_VERSION "${target_version}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${target_version}"
            MACOSX_BUNDLE_GUI_IDENTIFIER "${target_bundle_id}"
            XCODE_ATTRIBUTE_INFOPLIST_FILE "${vst3_plist_output}"
            XCODE_ATTRIBUTE_GENERATE_PKGINFO_FILE YES
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_PACKAGE_TYPE BNDL)

        set (vst3_pkginfo_file "${CMAKE_CURRENT_BINARY_DIR}/${target_name}_vst3_plugin.PkgInfo")
        file (WRITE "${vst3_pkginfo_file}" "BNDL????")
        add_custom_command (TARGET ${target_name}_vst3_plugin POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${vst3_pkginfo_file}" "$<TARGET_BUNDLE_CONTENT_DIR:${target_name}_vst3_plugin>/PkgInfo"
            COMMENT "Generating VST3 PkgInfo"
            VERBATIM)

        if (XCODE)
            get_target_property (vst3_plugin_package_path ${target_name}_vst3_plugin SMTG_PLUGIN_PACKAGE_PATH)
        else()
            set (vst3_plugin_package_path "$<TARGET_BUNDLE_DIR:${target_name}_vst3_plugin>")
        endif()

        set (vst3_pluginval_path "${vst3_plugin_package_path}")
    endif()
    yup_validate_smtg_vst3_plugin (${target_name}_vst3_plugin "${vst3_plugin_package_path}")

    yup_validate_pluginval (${target_name}_vst3_plugin "${vst3_pluginval_path}")

    if (YUP_ARG_PLUGIN_COPY_AFTER_BUILD)
        yup_audio_plugin_copy_bundle (${target_name} vst3 "${plugin_product_name}")
    endif()
endfunction()
