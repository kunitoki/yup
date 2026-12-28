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

function (_yup_module_parse_config module_header output_module_configs output_module_user_configs)
    set (module_configs "")
    set (module_user_configs "")

    set (begin_decl OFF)
    set (end_decl OFF)
    set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${module_header}")
    file (STRINGS "${module_header}" module_header_lines)
    while (module_header_lines)
        list (POP_FRONT module_header_lines line)
        if (line MATCHES "^.*BEGIN_YUP_MODULE_DECLARATION.*")
            set (begin_decl ON)
        elseif (line MATCHES "^.*END_YUP_MODULE_DECLARATION.*")
            if (NOT begin_decl)
                _yup_message (FATAL_ERROR "Invalid module declaration")
            endif()
            set (begin_decl OFF)
        elseif (begin_decl)
            string (STRIP "${line}" stripped_line)
            if ("${stripped_line}" STREQUAL "")
                continue()
            endif()

            # A line without a key continues the value of the previous one, as a new comma separated item
            if (module_configs AND NOT stripped_line MATCHES "^[A-Za-z_][A-Za-z0-9_]*:([ \t]|$)")
                list (POP_BACK module_configs previous_config)
                set (stripped_line "${previous_config}, ${stripped_line}")
            endif()

            list (APPEND module_configs "${stripped_line}")
        elseif (line MATCHES "^.*Config:.*")
            string (STRIP "${line}" stripped_line)
            string (REGEX REPLACE "^.*Config:(.*)$" "\\1" user_config_name ${stripped_line})
            string (STRIP "${user_config_name}" stripped_user_config_name)
            if ("${stripped_user_config_name}" STREQUAL "")
                continue()
            endif()
            list (APPEND module_user_configs ${stripped_user_config_name})
        endif()
    endwhile()

    set (${output_module_configs} "${module_configs}" PARENT_SCOPE)
    set (${output_module_user_configs} "${module_user_configs}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_upstream_has_content module_name module_path output_variable)
    _yup_collect_upstream_candidate_paths ("${module_name}" "${module_path}" candidate_paths)
    foreach (candidate_path IN LISTS candidate_paths)
        if (EXISTS "${candidate_path}")
            file (GLOB upstream_items "${candidate_path}/*")
            list (LENGTH upstream_items upstream_items_len)
            if (upstream_items_len GREATER 0)
                set (${output_variable} ON PARENT_SCOPE)
                return()
            endif()
        endif()
    endforeach()

    set (${output_variable} OFF PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_get_upstream_path module_name module_path output_variable)
    _yup_collect_upstream_candidate_paths ("${module_name}" "${module_path}" candidate_paths)
    foreach (candidate_path IN LISTS candidate_paths)
        if (EXISTS "${candidate_path}")
            set (${output_variable} "${candidate_path}" PARENT_SCOPE)
            return()
        endif()
    endforeach()

    set (${output_variable} "" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_fetch_upstream module_name module_path module_upstream module_sha256 module_repository module_branch module_submodules output_target_variable)
    if (NOT YUP_FETCH_UPSTREAM_MODULES)
        return()
    endif()

    if (module_upstream AND module_repository)
        _yup_message (FATAL_ERROR "Module ${module_name} defines both upstream and repository sources")
    endif()

    if (NOT module_upstream AND NOT module_repository)
        return()
    endif()

    _yup_module_upstream_has_content ("${module_name}" "${module_path}" upstream_has_content)
    if (upstream_has_content)
        return()
    endif()

    _yup_message (STATUS "Fetching upstream sources for ${module_name}")

    set (upstream_target_dir "${CMAKE_BINARY_DIR}/externals/${module_name}")

    if (module_upstream)
        set (download_dir "${CMAKE_BINARY_DIR}/_yup_upstream_downloads")
        file (MAKE_DIRECTORY "${download_dir}")
        get_filename_component (archive_name "${module_upstream}" NAME)
        if ("${archive_name}" STREQUAL "")
            set (archive_name "${module_name}.archive")
        endif()
        set (archive_path "${download_dir}/${archive_name}")

        _yup_download_file ("${module_upstream}" "${archive_path}" "${module_sha256}")

        set (extract_dir "${CMAKE_BINARY_DIR}/_yup_upstream_extract/${module_name}")
        file (REMOVE_RECURSE "${extract_dir}")
        file (MAKE_DIRECTORY "${extract_dir}")
        file (ARCHIVE_EXTRACT INPUT "${archive_path}" DESTINATION "${extract_dir}")

        file (GLOB extracted_entries RELATIVE "${extract_dir}" "${extract_dir}/*")
        list (LENGTH extracted_entries extracted_entries_len)
        set (source_dir "${extract_dir}")
        if (extracted_entries_len EQUAL 1)
            list (GET extracted_entries 0 single_entry)
            if (IS_DIRECTORY "${extract_dir}/${single_entry}")
                set (source_dir "${extract_dir}/${single_entry}")
            endif()
        endif()

        file (GLOB extracted_items "${source_dir}/*")
        if (extracted_items)
            file (REMOVE_RECURSE "${upstream_target_dir}")
            file (MAKE_DIRECTORY "${upstream_target_dir}")
            file (COPY ${extracted_items} DESTINATION "${upstream_target_dir}")
        else()
            _yup_message (FATAL_ERROR "Upstream archive for ${module_name} extracted nothing: ${module_upstream}")
        endif()
    else()
        if (NOT module_branch)
            set (module_branch "HEAD")
        endif()

        if (module_submodules)
            set (module_submodules_recurse ON)
        else()
            set (module_submodules_recurse OFF)
        endif()

        file (REMOVE_RECURSE "${upstream_target_dir}")
        file (MAKE_DIRECTORY "${upstream_target_dir}")

        set (module_branch_value "${module_branch}")
        string (STRIP "${module_branch_value}" module_branch_value)
        string (REGEX REPLACE "^\"(.*)\"$" "\\1" module_branch_value "${module_branch_value}")
        string (REGEX REPLACE "^'(.*)'$" "\\1" module_branch_value "${module_branch_value}")

        if (module_branch_value AND NOT module_branch_value STREQUAL "HEAD")
            string (REGEX MATCH "^[0-9a-fA-F]+$" module_branch_is_hex "${module_branch_value}")
            string (LENGTH "${module_branch_value}" module_branch_length)
            if (module_branch_is_hex AND module_branch_length GREATER_EQUAL 7 AND module_branch_length LESS_EQUAL 40)
                set (module_branch_is_commit ON)
            else()
                set (module_branch_is_commit "")
            endif()
        else()
            set (module_branch_is_commit "")
        endif()

        if (module_branch_is_commit)
            execute_process (
                COMMAND git clone -q --no-checkout "${module_repository}" "${upstream_target_dir}"
                WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/externals/${module_name}"
                RESULT_VARIABLE clone_result)
            if (clone_result EQUAL 0)
                execute_process (
                    COMMAND git -c advice.detachedHead=false -C "${upstream_target_dir}" fetch -q --depth=1 origin "${module_branch_value}"
                    RESULT_VARIABLE fetch_result)
                execute_process (
                    COMMAND git -c advice.detachedHead=false -C "${upstream_target_dir}" checkout -q "${module_branch_value}"
                    RESULT_VARIABLE checkout_result)
                if (module_submodules_recurse AND fetch_result EQUAL 0 AND checkout_result EQUAL 0)
                    execute_process (
                        COMMAND git -c advice.detachedHead=false -C "${upstream_target_dir}" submodule update --init --recursive --depth=1
                        RESULT_VARIABLE submodule_result)
                endif()
            endif()
        else()
            set (clone_args git clone)
            if (module_submodules_recurse)
                list (APPEND clone_args --recurse-submodules --shallow-submodules)
            endif()
            list (APPEND clone_args -q --depth=1)
            if (module_branch_value AND NOT module_branch_value STREQUAL "HEAD")
                list (APPEND clone_args --branch "${module_branch_value}")
            endif()
            list (APPEND clone_args "${module_repository}" "${upstream_target_dir}")
            execute_process (
                COMMAND ${clone_args}
                WORKING_DIRECTORY "${upstream_target_dir}"
                RESULT_VARIABLE clone_result)
        endif()

        if (module_branch_is_commit)
            if (NOT clone_result EQUAL 0 OR NOT fetch_result EQUAL 0 OR NOT checkout_result EQUAL 0)
                _yup_message (FATAL_ERROR "Failed to clone ${module_repository} at commit ${module_branch} for ${module_name}")
            endif()
            if (module_submodules_recurse AND NOT submodule_result EQUAL 0)
                _yup_message (FATAL_ERROR "Failed to update submodules for ${module_repository} at commit ${module_branch}")
            endif()
        else()
            if (NOT clone_result EQUAL 0)
                _yup_message (FATAL_ERROR "Failed to clone ${module_repository} for ${module_name}")
            endif()
        endif()

        set (${output_target_variable} "" PARENT_SCOPE)
    endif()
endfunction()

#==============================================================================

function (_yup_module_collect_sources folder output_variable)
    set(source_extensions ".c;.cc;.cxx;.cpp;.h;.hh;.hxx;.hpp")
    if (APPLE)
        list (APPEND source_extensions ".m" ".mm")
    endif()

    set (base_path "${folder}/${module_name}")
    set (all_module_sources "")

    foreach (extension IN LISTS source_extensions)
        file (GLOB found_source_files "${base_path}*${extension}")

        if (NOT YUP_PLATFORM_MSFT)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_microsoft${extension}")
        endif()

        if (NOT YUP_PLATFORM_WINDOWS)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_windows${extension}")
        endif()

        if (NOT YUP_PLATFORM_UWP)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_uwp${extension}")
        endif()

        if (NOT YUP_PLATFORM_APPLE)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_apple${extension}")
        endif()

        if (NOT YUP_PLATFORM_IOS)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_ios${extension}")
        endif()

        if (NOT YUP_PLATFORM_MAC)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_mac${extension}")
        endif()

        if (NOT YUP_PLATFORM_LINUX)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_linux${extension}")
        endif()

        if (NOT YUP_PLATFORM_MOBILE)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_mobile${extension}")
        endif()

        if (NOT YUP_PLATFORM_ANDROID)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_android${extension}")
        endif()

        if (NOT YUP_PLATFORM_EMSCRIPTEN)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_emscripten${extension}")
        endif()

        if (NOT YUP_PLATFORM_POSIX)
            list (FILTER found_source_files EXCLUDE REGEX "${base_path}*_posix${extension}")
        endif()

        list (APPEND all_module_sources ${found_source_files})
    endforeach()

    set (module_sources "")
    foreach (module_source IN LISTS all_module_sources)
        if (APPLE)
            if (module_source MATCHES "^.*\.(cc|cxx|cpp)$")
                get_filename_component (source_directory ${module_source} DIRECTORY)
                get_filename_component (source_file ${module_source} NAME_WLE)
                set (imported_module_source "${source_directory}/${source_file}.mm")
                if (${imported_module_source} IN_LIST all_module_sources)
                    continue()
                endif()
            elseif (module_source MATCHES "^.*\.c$")
                get_filename_component (source_directory ${module_source} DIRECTORY)
                get_filename_component (source_file ${module_source} NAME_WLE)
                set (imported_module_source "${source_directory}/${source_file}.m")
                if (${imported_module_source} IN_LIST all_module_sources)
                    continue()
                endif()
            endif()
        endif()
        list (APPEND module_sources ${module_source})
    endforeach()

    set (${output_variable} "${module_sources}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_prepare_frameworks frameworks weak_frameworks output_variable)
    set (temp_frameworks "")
    foreach (framework IN LISTS frameworks)
        list (APPEND temp_frameworks "-framework ${framework}")
    endforeach()

    foreach (framework IN LISTS weak_frameworks)
        list (APPEND temp_frameworks "-weak_framework ${framework}")
    endforeach()

    list (JOIN temp_frameworks " " final_frameworks)
    set (${output_variable} "${final_frameworks}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_collect_objc_sources output_variable)
    set (objc_sources "")
    foreach (source_file IN LISTS ARGN)
        if (source_file MATCHES "^.*\\.(m|mm)$")
            list (APPEND objc_sources "${source_file}")
        endif()
    endforeach()

    set (${output_variable} "${objc_sources}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_apply_objc_arc_to_sources target_name)
    if (NOT YUP_PLATFORM_APPLE OR NOT TARGET "${target_name}")
        return()
    endif()

    set (objc_sources ${ARGN})
    if (NOT objc_sources)
        return()
    endif()

    set_property (SOURCE ${objc_sources}
        TARGET_DIRECTORY ${target_name}
        APPEND PROPERTY COMPILE_OPTIONS "-fobjc-arc")

    set_property (SOURCE ${objc_sources}
        TARGET_DIRECTORY ${target_name}
        APPEND PROPERTY XCODE_FILE_ATTRIBUTES "RequiresObjCArc")
endfunction()

#==============================================================================

# Collects a source list property (YUP_MODULE_SOURCES, YUP_MODULE_ARC_SOURCES) of the modules a target links, directly or not.
function (_yup_module_collect_sources_from_target target_name source_property output_variable visited_variable)
    set (sources "${${output_variable}}")
    set (visited_targets "${${visited_variable}}")

    if (NOT TARGET "${target_name}")
        set (${output_variable} "${sources}" PARENT_SCOPE)
        set (${visited_variable} "${visited_targets}" PARENT_SCOPE)
        return()
    endif()

    get_target_property (aliased_target "${target_name}" ALIASED_TARGET)
    if (aliased_target)
        set (target_name "${aliased_target}")
    endif()

    if ("${target_name}" IN_LIST visited_targets)
        set (${output_variable} "${sources}" PARENT_SCOPE)
        set (${visited_variable} "${visited_targets}" PARENT_SCOPE)
        return()
    endif()

    list (APPEND visited_targets "${target_name}")

    get_target_property (target_sources "${target_name}" ${source_property})
    if (target_sources)
        list (APPEND sources ${target_sources})
    endif()

    foreach (link_property IN ITEMS INTERFACE_LINK_LIBRARIES LINK_LIBRARIES)
        get_target_property (target_libraries "${target_name}" ${link_property})
        foreach (target_library IN LISTS target_libraries)
            _yup_module_collect_sources_from_target ("${target_library}" ${source_property} sources visited_targets)
        endforeach()
    endforeach()

    set (${output_variable} "${sources}" PARENT_SCOPE)
    set (${visited_variable} "${visited_targets}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_apply_arc_to_target_sources target_name)
    if (NOT YUP_PLATFORM_APPLE)
        return()
    endif()

    set (arc_sources "")
    set (visited_targets "")
    foreach (linked_target IN LISTS ARGN)
        _yup_module_collect_sources_from_target ("${linked_target}" YUP_MODULE_ARC_SOURCES arc_sources visited_targets)
    endforeach()

    if (arc_sources)
        list (REMOVE_DUPLICATES arc_sources)
        _yup_module_apply_objc_arc_to_sources ("${target_name}" ${arc_sources})
    endif()
endfunction()

#==============================================================================

# Precompiles headers for the C++ sources of a target compiling the given modules. The sources of the modules are
# left out: a module source refuses to compile after its own header, and the third party ones expect no prefix.
function (_yup_module_precompile_target_headers target_name headers)
    string (REPLACE ">" "$<ANGLE-R>" headers "${headers}")
    list (TRANSFORM headers REPLACE "^(.+)$" "$<$<COMPILE_LANGUAGE:CXX>:\\1>")
    target_precompile_headers (${target_name} PRIVATE ${headers})

    set (module_sources "")
    set (visited_targets "")
    foreach (linked_target IN LISTS ARGN)
        _yup_module_collect_sources_from_target ("${linked_target}" YUP_MODULE_SOURCES module_sources visited_targets)
    endforeach()

    if (module_sources)
        list (REMOVE_DUPLICATES module_sources)
        set_property (SOURCE ${module_sources}
            TARGET_DIRECTORY ${target_name}
            PROPERTY SKIP_PRECOMPILE_HEADERS ON)
    endif()
endfunction()

#==============================================================================

function (_yup_module_normalize_dependency_target dependency output_variable)
    set (normalized_dependency "${dependency}")

    if (TARGET "${normalized_dependency}")
        get_target_property (aliased_target "${normalized_dependency}" ALIASED_TARGET)
        if (aliased_target)
            set (normalized_dependency "${aliased_target}")
        endif()
    elseif ("${normalized_dependency}" MATCHES "^yup::(.+)$")
        string (REGEX REPLACE "^yup::" "" normalized_dependency "${normalized_dependency}")
    endif()

    set (${output_variable} "${normalized_dependency}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_module_check_dependency_cycle module_name context_name active_stack)
    _yup_module_normalize_dependency_target ("${module_name}" module_target)

    if (NOT TARGET "${module_target}")
        return()
    endif()

    get_target_property (module_path "${module_target}" YUP_MODULE_PATH)
    if (NOT module_path)
        return()
    endif()

    list (FIND active_stack "${module_target}" cycle_start)
    if (NOT cycle_start EQUAL -1)
        list (LENGTH active_stack active_stack_length)
        math (EXPR cycle_length "${active_stack_length} - ${cycle_start}")
        list (SUBLIST active_stack ${cycle_start} ${cycle_length} cycle_path)
        list (APPEND cycle_path "${module_target}")
        list (JOIN cycle_path " -> " cycle_message)

        _yup_message (FATAL_ERROR "${context_name} introduces a circular YUP module dependency: ${cycle_message}")
    endif()

    list (APPEND active_stack "${module_target}")

    get_target_property (module_dependencies "${module_target}" YUP_MODULE_DEPENDENCIES)
    foreach (module_dependency IN LISTS module_dependencies)
        _yup_module_check_dependency_cycle ("${module_dependency}" "${context_name}" "${active_stack}")
    endforeach()
endfunction()

#==============================================================================

function (_yup_module_check_circular_dependencies context_name module_targets)
    foreach (module_target IN LISTS module_targets)
        _yup_module_check_dependency_cycle ("${module_target}" "${context_name}" "")
    endforeach()
endfunction()

#==============================================================================

# Checks the theme providers among the modules of a target and their dependencies: a module
# tagged `providesTheme` defines the createApplicationTheme() hook that yup_gui installs at startup.
function (_yup_module_check_theme_providers context_name module_targets)
    set (modules_to_visit ${module_targets})
    set (visited_modules "")
    set (theme_providers "")

    while (modules_to_visit)
        list (POP_FRONT modules_to_visit module_name)
        _yup_module_normalize_dependency_target ("${module_name}" module_target)
        if (module_target IN_LIST visited_modules OR NOT TARGET "${module_target}")
            continue()
        endif()

        get_target_property (module_path "${module_target}" YUP_MODULE_PATH)
        if (NOT module_path)
            continue()
        endif()

        list (APPEND visited_modules "${module_target}")

        get_target_property (module_provides_theme "${module_target}" YUP_MODULE_PROVIDES_THEME)
        if (module_provides_theme)
            list (APPEND theme_providers "${module_target}")
        endif()

        get_target_property (module_dependencies "${module_target}" YUP_MODULE_DEPENDENCIES)
        list (APPEND modules_to_visit ${module_dependencies})
    endwhile()

    list (LENGTH theme_providers theme_providers_count)
    if (theme_providers_count GREATER 1)
        list (JOIN theme_providers ", " theme_providers_message)
        _yup_message (FATAL_ERROR "${context_name} links more than one theme provider (${theme_providers_message}): keep a single module tagged providesTheme in MODULES")
    elseif (theme_providers_count EQUAL 0 AND "yup_gui" IN_LIST visited_modules)
        _yup_message (WARNING "${context_name} links yup_gui with no theme provider, its components will render unstyled and without fonts: add yup_gui_theme (or another module tagged providesTheme) to MODULES")
    endif()
endfunction()

#==============================================================================

function (_yup_module_setup_target module_name
                                   module_path
                                   module_cpp_standard
                                   module_include_paths
                                   module_options
                                   module_defines
                                   module_sources
                                   module_libs
                                   module_libs_paths
                                   module_link_options
                                   module_frameworks
                                   module_dependencies)
    if (YUP_PLATFORM_MSFT)
        list (APPEND module_defines NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
        list (APPEND module_options /bigobj)
    endif()

    target_sources (${module_name} INTERFACE ${module_sources})

    set (module_objc_sources "")
    set (module_arc_sources "")
    _yup_module_collect_objc_sources (module_objc_sources ${module_sources})
    set (module_arc_sources "${module_objc_sources}")
    _yup_module_apply_objc_arc_to_sources ("${module_name}" ${module_arc_sources})

    if (module_cpp_standard)
        target_compile_features (${module_name} INTERFACE cxx_std_${module_cpp_standard})
    else()
        target_compile_features (${module_name} INTERFACE cxx_std_20)
    endif()

    set_target_properties (${module_name} PROPERTIES
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)

    set_target_properties (${module_name} PROPERTIES
        YUP_MODULE_ARC_SOURCES "${module_arc_sources}")

    if (YUP_PLATFORM_APPLE)
        set_target_properties (${module_name} PROPERTIES
            XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC ON
            XCODE_GENERATE_SCHEME OFF)
    endif()

    target_compile_options (${module_name} INTERFACE
        ${module_options})

    target_compile_definitions (${module_name} INTERFACE
        $<IF:$<CONFIG:Debug>,DEBUG=1,NDEBUG=1>
        YUP_MODULE_AVAILABLE_${module_name}=1
        YUP_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        ${module_defines})

    target_include_directories (${module_name} INTERFACE
        ${module_include_paths})

    target_link_directories (${module_name} INTERFACE
        ${module_libs_paths})

    target_link_libraries (${module_name} INTERFACE
        ${module_libs}
        ${module_frameworks}
        ${module_dependencies})

    target_link_options (${module_name} INTERFACE
        ${module_link_options})

    # Add coverage support if enabled
    if (YUP_ENABLE_COVERAGE)
        _yup_setup_coverage_flags (${module_name})
    endif()
endfunction()

#==============================================================================

function (_yup_audio_plugin_common_definitions output_variable)
    set (one_value_args
        PLUGIN_ID PLUGIN_NAME PLUGIN_VENDOR PLUGIN_VERSION PLUGIN_DESCRIPTION PLUGIN_URL PLUGIN_EMAIL
        PLUGIN_IS_SYNTH PLUGIN_IS_MONO)

    cmake_parse_arguments (YUP_ARG "" "${one_value_args}" "" ${ARGN})

    set (plugin_defines
        YupPlugin_Id="${YUP_ARG_PLUGIN_ID}"
        YupPlugin_Name="${YUP_ARG_PLUGIN_NAME}"
        YupPlugin_Version="${YUP_ARG_PLUGIN_VERSION}"
        YupPlugin_Vendor="${YUP_ARG_PLUGIN_VENDOR}"
        YupPlugin_Description="${YUP_ARG_PLUGIN_DESCRIPTION}"
        YupPlugin_URL="${YUP_ARG_PLUGIN_URL}"
        YupPlugin_Email="${YUP_ARG_PLUGIN_EMAIL}")

    if (YUP_ARG_PLUGIN_IS_SYNTH)
        list (APPEND plugin_defines YupPlugin_IsSynth=1)
    else()
        list (APPEND plugin_defines YupPlugin_IsSynth=0)
    endif()

    if (YUP_ARG_PLUGIN_IS_MONO)
        list (APPEND plugin_defines YupPlugin_IsMono=1)
    else()
        list (APPEND plugin_defines YupPlugin_IsMono=0)
    endif()

    set (${output_variable} "${plugin_defines}" PARENT_SCOPE)
endfunction()

#==============================================================================

# Creates the per-format wrapper target, compiled only into the plugin binary of that format.
# Common plugin metadata and the modules come from the shared plugin core instead.
function (_yup_module_setup_plugin_client target_name plugin_client_target folder_name plugin_type)
    # On non-desktop platforms (mobile, emscripten) only the standalone client is supported.
    if (NOT YUP_PLATFORM_DESKTOP AND NOT plugin_type STREQUAL "standalone")
        return()
    endif()

    set (options "")
    set (one_value_args
        PLUGIN_AU_SUBTYPE PLUGIN_AU_MANUFACTURER PLUGIN_AU_SANDBOX_SAFE
        PLUGIN_AAX_MANUFACTURER_ID PLUGIN_AAX_PRODUCT_ID
        PLUGIN_AAX_PLUGIN_ID_NATIVE PLUGIN_AAX_PLUGIN_ID_AUDIOSUITE
        PLUGIN_AAX_CATEGORY PLUGIN_AAX_PAGE_TABLE_FILE)
    set (multi_value_args
        PLUGIN_CLAP_FEATURES
        PLUGIN_VST3_CATEGORIES)

    cmake_parse_arguments (YUP_ARG "${options}" "${one_value_args}" "${multi_value_args}" ${ARGN})

    if (plugin_type STREQUAL "vst3")
        set (custom_target_name "${target_name}_vst3")
        set (plugin_define "YUP_AUDIO_PLUGIN_ENABLE_VST3=1")
    elseif (plugin_type STREQUAL "clap")
        set (custom_target_name "${target_name}_clap")
        set (plugin_define "YUP_AUDIO_PLUGIN_ENABLE_CLAP=1")
    elseif (plugin_type STREQUAL "standalone")
        set (custom_target_name "${target_name}_standalone")
        set (plugin_define "YUP_AUDIO_PLUGIN_ENABLE_STANDALONE=1")
    elseif (plugin_type STREQUAL "au")
        set (custom_target_name "${target_name}_au")
        set (plugin_define "YUP_AUDIO_PLUGIN_ENABLE_AU=1")
    elseif (plugin_type STREQUAL "auv3")
        set (custom_target_name "${target_name}_auv3")
        set (plugin_define "YUP_AUDIO_PLUGIN_ENABLE_AUv3=1")
    elseif (plugin_type STREQUAL "aax")
        set (custom_target_name "${target_name}_aax")
        set (plugin_define "YUP_AUDIO_PLUGIN_ENABLE_AAX=1")
    elseif (plugin_type STREQUAL "lv2")
        set (custom_target_name "${target_name}_lv2")
        set (plugin_define "YUP_AUDIO_PLUGIN_ENABLE_LV2=1")
    else()
        _yup_message (FATAL_ERROR "Invalid plugin type: ${plugin_type}. Must be either 'vst3', 'clap', 'au', 'auv3', 'aax', 'lv2' or 'standalone'")
    endif()

    add_library (${custom_target_name} INTERFACE)
    set_target_properties (${custom_target_name} PROPERTIES FOLDER "${folder_name}")

    get_target_property (module_path ${plugin_client_target} YUP_MODULE_PATH)
    get_target_property (module_cpp_standard ${plugin_client_target} YUP_MODULE_CPP_STANDARD)
    get_target_property (module_include_paths ${plugin_client_target} YUP_MODULE_INCLUDE_PATHS)
    get_target_property (module_defines ${plugin_client_target} YUP_MODULE_DEFINES)
    get_target_property (module_options ${plugin_client_target} YUP_MODULE_OPTIONS)
    get_target_property (module_libs ${plugin_client_target} YUP_MODULE_LIBS)
    get_target_property (module_libs_paths ${plugin_client_target} YUP_MODULE_LIBS_PATHS)
    get_target_property (module_link_options ${plugin_client_target} YUP_MODULE_LINK_OPTIONS)
    get_target_property (module_frameworks ${plugin_client_target} YUP_MODULE_FRAMEWORK)

    list (APPEND module_defines ${plugin_define})

    if (YUP_ARG_PLUGIN_AU_SUBTYPE)
        list (APPEND module_defines "YupPlugin_AUSubType=\"${YUP_ARG_PLUGIN_AU_SUBTYPE}\"")
    endif()

    if (YUP_ARG_PLUGIN_AU_MANUFACTURER)
        list (APPEND module_defines "YupPlugin_AUManufacturer=\"${YUP_ARG_PLUGIN_AU_MANUFACTURER}\"")
    endif()

    # -- AAX-specific defines
    if (plugin_type STREQUAL "aax")
        if (YUP_ARG_PLUGIN_AAX_MANUFACTURER_ID)
            list (APPEND module_defines "YupPlugin_AAX_ManufacturerID='${YUP_ARG_PLUGIN_AAX_MANUFACTURER_ID}'")
        endif()
        if (YUP_ARG_PLUGIN_AAX_PRODUCT_ID)
            list (APPEND module_defines "YupPlugin_AAX_ProductID='${YUP_ARG_PLUGIN_AAX_PRODUCT_ID}'")
        endif()
        if (YUP_ARG_PLUGIN_AAX_PLUGIN_ID_NATIVE)
            list (APPEND module_defines "YupPlugin_AAX_PlugInID_Native='${YUP_ARG_PLUGIN_AAX_PLUGIN_ID_NATIVE}'")
        endif()
        if (YUP_ARG_PLUGIN_AAX_PLUGIN_ID_AUDIOSUITE)
            list (APPEND module_defines "YupPlugin_AAX_PlugInID_AudioSuite='${YUP_ARG_PLUGIN_AAX_PLUGIN_ID_AUDIOSUITE}'")
        endif()
        if (YUP_ARG_PLUGIN_AAX_CATEGORY)
            list (APPEND module_defines "YupPlugin_AAXCategory=${YUP_ARG_PLUGIN_AAX_CATEGORY}")
        endif()
        if (YUP_ARG_PLUGIN_AAX_PAGE_TABLE_FILE)
            list (APPEND module_defines "YupPlugin_AAXPageTableFile=\"${YUP_ARG_PLUGIN_AAX_PAGE_TABLE_FILE}\"")
        endif()
    endif()

    # -- CLAP-specific defines
    if (plugin_type STREQUAL "clap" AND YUP_ARG_PLUGIN_CLAP_FEATURES)
        # The standard features of clap/plugin-features.h
        set (_clap_standard_features
            instrument audio-effect note-effect note-detector analyzer
            synthesizer sampler drum drum-machine
            filter phaser equalizer de-esser phase-vocoder granular frequency-shifter pitch-shifter
            distortion transient-shaper compressor expander gate limiter
            flanger chorus delay reverb tremolo glitch
            utility pitch-correction restoration multi-effects mixing mastering
            mono stereo surround ambisonic)

        set (_clap_features_str "")
        foreach (_feature IN LISTS YUP_ARG_PLUGIN_CLAP_FEATURES)
            if (_feature IN_LIST _clap_standard_features)
                # Each constant is the feature in upper case with underscores, except CLAP_PLUGIN_FEATURE_DEESSER
                string (REPLACE "de-esser" "deesser" _feature_constant "${_feature}")
                string (REPLACE "-" "_" _feature_constant "${_feature_constant}")
                string (TOUPPER "${_feature_constant}" _feature_constant)
                string (APPEND _clap_features_str "CLAP_PLUGIN_FEATURE_${_feature_constant},")
            else()
                _yup_message (WARNING "Unknown CLAP feature: ${_feature}")
            endif()
        endforeach()
        list (APPEND module_defines "YupPlugin_CLAP_Features=${_clap_features_str}")
    endif()

    # -- VST3-specific defines
    if (plugin_type STREQUAL "vst3" AND YUP_ARG_PLUGIN_VST3_CATEGORIES)
        list (JOIN YUP_ARG_PLUGIN_VST3_CATEGORIES "|" _vst3_categories_joined)
        list (APPEND module_defines "YupPlugin_VST3_Categories=\"${_vst3_categories_joined}\"")
    endif()

    if (YUP_PLATFORM_APPLE)
        _yup_glob_recurse ("${module_path}/${plugin_type}/*.mm" module_sources)
    else()
        _yup_glob_recurse ("${module_path}/${plugin_type}/*.cpp" module_sources)
    endif()

    _yup_module_setup_target ("${custom_target_name}"
                              "${module_path}"
                              "${module_cpp_standard}"
                              "${module_include_paths}"
                              "${module_options}"
                              "${module_defines}"
                              "${module_sources}"
                              "${module_libs}"
                              "${module_libs_paths}"
                              "${module_link_options}"
                              "${module_frameworks}"
                              "")

    _yup_glob_recurse ("${module_path}/${plugin_type}/*" all_module_files)
    target_sources (${custom_target_name} PRIVATE ${all_module_files})
    source_group (TREE ${module_path}/${plugin_type}/ FILES ${all_module_files})
    list (REMOVE_ITEM all_module_files ${module_sources})
    set_source_files_properties (${all_module_files} PROPERTIES HEADER_FILE_ONLY TRUE)
endfunction()

#==============================================================================

function (yup_add_module module_path modules_definitions module_group)
    get_filename_component (module_path ${module_path} ABSOLUTE)
    get_filename_component (module_name ${module_path} NAME)

    _yup_message (STATUS "Processing module " ${module_name} " at " ${module_path})
    set (${module_name}_Found OFF PARENT_SCOPE)

    if (NOT EXISTS ${module_path})
        _yup_message (FATAL_ERROR "Module location ${module_path} not found")
    endif()

    set (module_header "${module_path}/${module_name}.h")
    if (NOT EXISTS ${module_header})
        _yup_message (FATAL_ERROR "Module header ${module_header} in module ${module_path} not found")
    endif()

    # ==== Add module as library, built only when a target links it: an interface
    # library with sources is otherwise part of `all`, dragging in its shader bundles
    add_library (${module_name} INTERFACE EXCLUDE_FROM_ALL)
    set_target_properties (${module_name} PROPERTIES FOLDER "${module_group}")

    # ==== Parse module declaration string
    _yup_module_parse_config ("${module_header}" module_configs module_user_configs)

    # ==== Assign Configurations Dynamically
    set (global_properties "dependencies|defines|libs|options|searchpaths")
    set (platform_properties "^(.*)Deps$|^(.*)Defines$|^(.*)Libs$|^(.*)Frameworks$|^(.*)WeakFrameworks$|^(.*)Options$|^(.*)LinkOptions$|^(.*)Packages$|^(.*)Searchpaths$|^(.*)CppStandard$")

    set (parsed_config "")
    foreach (module_config IN LISTS module_configs)
        string (REGEX REPLACE "^(.+):[ \t\r\n]+(.+)$" "\\1;\\2" parsed_config ${module_config})
        list (GET parsed_config 0 key)
        list (LENGTH parsed_config parsed_config_len)
        if (parsed_config_len GREATER 1)
            list (GET parsed_config 1 value)
        else()
            set (value "")
        endif()

        if (${key} MATCHES "${global_properties}|${platform_properties}")
            _yup_comma_or_space_separated_list ("${value}" module_${key})
        elseif (${key} MATCHES "^minimumCppStandard$")
            set (module_cpp_standard "${value}")
        elseif (${key} MATCHES "^needsPython$")
            _yup_boolean_property ("${value}" module_needs_python)
        elseif (${key} MATCHES "^providesTheme$")
            _yup_boolean_property ("${value}" module_provides_theme)
        elseif (${key} MATCHES "^upstream$")
            set (module_upstream "${value}")
        elseif (${key} MATCHES "^sha256$")
            set (module_sha256 "${value}")
        elseif (${key} MATCHES "^repository$")
            set (module_repository "${value}")
        elseif (${key} MATCHES "^branch$")
            set (module_branch "${value}")
        elseif (${key} MATCHES "^submodules$")
            _yup_boolean_property ("${value}" module_submodules)
        elseif (${key} MATCHES "^vsToolOverrides$")
            _yup_comma_or_space_separated_list ("${value}" module_vs_tool_overrides)
        elseif (${key} STREQUAL "bundledResources")
            string (REGEX REPLACE "[, \t]+" ";" module_bundled_resources "${value}")
        elseif (${key} MATCHES "^shaderDirectory$")
            set (module_shader_directory "${value}")
        elseif (${key} MATCHES "^shaderIncludes$")
            _yup_comma_or_space_separated_list ("${value}" module_shader_includes)
        elseif (${key} MATCHES "^shaderDefinePrefix$")
            set (module_shader_define_prefix "${value}")
        elseif (${key} MATCHES "^shaderBundles$")
            set (module_shader_bundles "${value}")
        endif()
    endforeach()

    _yup_set_default (module_cpp_standard "20")
    _yup_set_default (module_needs_python OFF)
    _yup_set_default (module_provides_theme OFF)
    _yup_set_default (module_submodules ON)
    _yup_resolve_variable_paths ("${module_searchpaths}" module_searchpaths)

    set (module_upstream_target "")
    if (module_upstream OR module_repository)
        _yup_module_upstream_has_content ("${module_name}" "${module_path}" upstream_has_content)
        if (NOT upstream_has_content)
            if (YUP_FETCH_UPSTREAM_MODULES)
                _yup_module_fetch_upstream ("${module_name}" "${module_path}" "${module_upstream}" "${module_sha256}" "${module_repository}" "${module_branch}" "${module_submodules}" module_upstream_target)
            else()
                _yup_message (WARNING "Upstream sources for ${module_name} are missing and YUP_FETCH_UPSTREAM_MODULES is OFF")
            endif()
        endif()
    endif()

    # ==== Setup Platform-Specific Configurations
    if (YUP_PLATFORM_IOS)
        if (module_appleCppStandard)
            set (module_cpp_standard "${module_appleCppStandard}")
        endif()

        if (PLATFORM MATCHES "^(SIMULATOR.*)$")
            list (APPEND module_dependencies ${module_iosSimDeps})
            list (APPEND module_defines ${module_iosSimDefines})
            list (APPEND module_options ${module_iosSimOptions})
            list (APPEND module_libs ${module_iosSimLibs})
            list (APPEND module_link_options ${module_iosSimLinkOptions})
            _yup_resolve_variable_paths ("${module_iosSimSearchpaths}" module_iosSimSearchpaths)
            list (APPEND module_searchpaths ${module_iosSimSearchpaths})
            _yup_module_prepare_frameworks ("${module_iosSimFrameworks}" "${module_iosSimWeakFrameworks}" module_iosSimframeworks)
            list (APPEND module_frameworks ${module_iosSimframeworks})
            if (module_iosSimCppStandard)
                set (module_cpp_standard "${module_iosSimCppStandard}")
            endif()
        else()
            list (APPEND module_dependencies ${module_iosDeps})
            list (APPEND module_defines ${module_iosDefines})
            list (APPEND module_options ${module_iosOptions})
            list (APPEND module_libs ${module_iosLibs})
            list (APPEND module_link_options ${module_iosLinkOptions})
            _yup_resolve_variable_paths ("${module_iosSearchpaths}" module_iosSearchpaths)
            list (APPEND module_searchpaths ${module_iosSearchpaths})
            _yup_module_prepare_frameworks ("${module_iosFrameworks}" "${module_iosWeakFrameworks}" module_iosFrameworks)
            list (APPEND module_frameworks ${module_iosFrameworks})
            if (module_iosCppStandard)
                set (module_cpp_standard "${module_iosCppStandard}")
            endif()
        endif()

        list (APPEND module_dependencies ${module_appleDeps})
        list (APPEND module_defines ${module_appleDefines})
        list (APPEND module_options ${module_appleOptions})
        list (APPEND module_libs ${module_appleLibs})
        list (APPEND module_link_options ${module_appleLinkOptions})
        _yup_resolve_variable_paths ("${module_appleSearchpaths}" module_appleSearchpaths)
        list (APPEND module_searchpaths ${module_appleSearchpaths})
        _yup_module_prepare_frameworks ("${module_appleFrameworks}" "${module_appleWeakFrameworks}" module_appleFrameworks)
        list (APPEND module_frameworks ${module_appleFrameworks})

    elseif (YUP_PLATFORM_MAC)
        if (module_appleCppStandard)
            set (module_cpp_standard "${module_appleCppStandard}")
        endif()
        list (APPEND module_dependencies ${module_macDeps})
        list (APPEND module_dependencies ${module_appleDeps})
        list (APPEND module_defines ${module_macDefines})
        list (APPEND module_defines ${module_appleDefines})
        list (APPEND module_options ${module_macOptions})
        list (APPEND module_options ${module_appleOptions})
        list (APPEND module_libs ${module_macLibs})
        list (APPEND module_link_options ${module_macLinkOptions})
        list (APPEND module_libs ${module_appleLibs})
        list (APPEND module_link_options ${module_appleLinkOptions})
        _yup_resolve_variable_paths ("${module_macSearchpaths}" module_macSearchpaths)
        list (APPEND module_searchpaths ${module_macSearchpaths})
        _yup_resolve_variable_paths ("${module_appleSearchpaths}" module_appleSearchpaths)
        list (APPEND module_searchpaths ${module_appleSearchpaths})
        _yup_module_prepare_frameworks ("${module_macFrameworks}" "${module_macWeakFrameworks}" module_macFrameworks)
        list (APPEND module_frameworks ${module_macFrameworks})
        _yup_module_prepare_frameworks ("${module_appleFrameworks}" "${module_appleWeakFrameworks}" module_appleFrameworks)
        list (APPEND module_frameworks ${module_appleFrameworks})
        if (module_macCppStandard)
            set (module_cpp_standard "${module_macCppStandard}")
        endif()

    elseif (YUP_PLATFORM_LINUX)
        if (module_linuxCppStandard)
            set (module_cpp_standard "${module_linuxCppStandard}")
        endif()
        list (APPEND module_dependencies ${module_linuxDeps})
        list (APPEND module_defines ${module_linuxDefines})
        list (APPEND module_options ${module_linuxOptions})
        list (APPEND module_libs ${module_linuxLibs})
        list (APPEND module_link_options ${module_linuxLinkOptions})
        _yup_resolve_variable_paths ("${module_linuxSearchpaths}" module_linuxSearchpaths)
        list (APPEND module_searchpaths ${module_linuxSearchpaths})
        foreach (package IN LISTS module_linuxPackages)
            _yup_get_package_config_libs ("${package}" package_libs)
            list (APPEND module_libs ${package_libs})
        endforeach()

    elseif (YUP_PLATFORM_EMSCRIPTEN)
        if (module_wasmCppStandard)
            set (module_cpp_standard "${module_wasmCppStandard}")
        endif()
        list (APPEND module_dependencies ${module_wasmDeps})
        list (APPEND module_defines ${module_wasmDefines})
        list (APPEND module_options ${module_wasmOptions})
        list (APPEND module_libs ${module_wasmLibs})
        list (APPEND module_link_options ${module_wasmLinkOptions})
        _yup_resolve_variable_paths ("${module_wasmSearchpaths}" module_wasmSearchpaths)
        list (APPEND module_searchpaths ${module_wasmSearchpaths})

    elseif (YUP_PLATFORM_ANDROID)
        if (module_androidCppStandard)
            set (module_cpp_standard "${module_androidCppStandard}")
        endif()
        list (APPEND module_dependencies ${module_androidDeps})
        list (APPEND module_defines ${module_androidDefines})
        list (APPEND module_options ${module_androidOptions})
        list (APPEND module_libs ${module_androidLibs})
        list (APPEND module_link_options ${module_androidLinkOptions})
        _yup_resolve_variable_paths ("${module_androidSearchpaths}" module_androidSearchpaths)
        list (APPEND module_searchpaths ${module_androidSearchpaths})

    elseif (YUP_PLATFORM_MSFT)
        if (module_msftCppStandard)
            set (module_cpp_standard "${module_msftCppStandard}")
        endif()
        list (APPEND module_libs ${module_msftLibs})
        list (APPEND module_libs ${module_windowsLibs})
        list (APPEND module_dependencies ${module_msftDeps})
        list (APPEND module_dependencies ${module_windowsDeps})
        list (APPEND module_defines ${module_msftDefines})
        list (APPEND module_defines ${module_windowsDefines})
        list (APPEND module_options ${module_msftOptions})
        list (APPEND module_options ${module_windowsOptions})
        list (APPEND module_link_options ${module_msftLinkOptions})
        list (APPEND module_link_options ${module_windowsLinkOptions})
        _yup_resolve_variable_paths ("${module_msftSearchpaths}" module_msftSearchpaths)
        list (APPEND module_searchpaths ${module_msftSearchpaths})
        _yup_resolve_variable_paths ("${module_windowsSearchpaths}" module_windowsSearchpaths)
        list (APPEND module_searchpaths ${module_windowsSearchpaths})
        if (module_windowsCppStandard)
            set (module_cpp_standard "${module_windowsCppStandard}")
        endif()
    endif()

    # ==== Add module definitions
    foreach (module_definition IN LISTS modules_definitions)
        list (APPEND module_defines ${module_definition})
    endforeach()

    if (module_provides_theme)
        list (APPEND module_defines YUP_MODULE_PROVIDES_THEME=1)
    endif()

    if ("${module_name}" STREQUAL "yup_audio_plugin_host")
        _yup_collect_audio_plugin_host_dependencies ("${module_defines}" audio_plugin_host_dependencies)
        list (APPEND module_dependencies ${audio_plugin_host_dependencies})
    endif()

    # ==== Prepare include paths
    get_filename_component (module_include_path ${module_path} DIRECTORY)
    list (APPEND module_include_paths "${module_include_path}" "${module_path}")

    if (module_upstream OR module_repository)
        _yup_module_get_upstream_path ("${module_name}" "${module_path}" module_upstream_path)
        if (module_upstream_path)
            get_filename_component (module_upstream_include_path ${module_upstream_path} DIRECTORY)

            if (NOT module_searchpaths)
                list (APPEND module_include_paths "${module_upstream_path}")
            endif()

            list (APPEND module_include_paths "${module_upstream_include_path}")
        else()
            list (APPEND module_include_paths "${CMAKE_BINARY_DIR}/externals")
        endif()
    endif()

    foreach (searchpath IN LISTS module_searchpaths)
        if (module_upstream_path AND EXISTS "${module_upstream_path}/${searchpath}")
            list (APPEND module_include_paths "${module_upstream_path}/${searchpath}")
        elseif (module_upstream OR module_repository)
            if (EXISTS "${CMAKE_BINARY_DIR}/externals/${module_name}/${searchpath}")
                list (APPEND module_include_paths "${CMAKE_BINARY_DIR}/externals/${module_name}/${searchpath}")
            endif()
        elseif (EXISTS "${module_path}/${searchpath}")
            list (APPEND module_include_paths "${module_path}/${searchpath}")
        elseif (EXISTS "${searchpath}")
            list (APPEND module_include_paths "${searchpath}")
        endif()
    endforeach()

    # ==== Fetch Python if needed
    if (module_needs_python)
        if (YUP_ENABLE_STATIC_PYTHON_LIBS)
            list (APPEND module_libs ${Python_LIBRARIES})
        elseif (NOT YUP_BUILD_WHEEL)
            list (APPEND module_libs Python::Python)
            if (YUP_PLATFORM_MAC)
                list (APPEND module_link_options "-Wl,-weak_reference_mismatches,weak")
            endif()
        else()
            list (APPEND module_libs Python::Module)
        endif()

        if (NOT "${Python_INCLUDE_DIRS}" STREQUAL "")
            list (APPEND module_include_paths "${Python_INCLUDE_DIRS}")
        endif()
        if (NOT "${Python_LIBRARY_DIRS}" STREQUAL "")
            list (APPEND module_libs_paths "${Python_LIBRARY_DIRS}")
        endif()
    endif()

    # ==== Scan sources to include
    _yup_module_collect_sources ("${module_path}" module_sources)

    # ==== Setup module sources and properties
    _yup_module_setup_target ("${module_name}"
                              "${module_path}"
                              "${module_cpp_standard}"
                              "${module_include_paths}"
                              "${module_options}"
                              "${module_defines}"
                              "${module_sources}"
                              "${module_libs}"
                              "${module_libs_paths}"
                              "${module_link_options}"
                              "${module_frameworks}"
                              "${module_dependencies}")

    if (module_upstream_target)
        add_dependencies (${module_name} "${module_upstream_target}")
    endif()

    if (module_bundled_resources)
        _yup_module_bundle_resources ("${module_name}" "${module_path}" ${module_bundled_resources})
    endif()

    if (module_shader_bundles)
        _yup_module_add_shader_bundles ("${module_name}"
                                        "${module_path}"
                                        "${module_shader_directory}"
                                        "${module_shader_includes}"
                                        "${module_shader_define_prefix}"
                                        "${module_shader_bundles}")
    endif()

    #set (${module_name}_Configs "${module_user_configs}")
    #set (${module_name}_Configs ${${module_name}_Configs} PARENT_SCOPE)

    _yup_glob_recurse ("${module_path}/*" all_module_files)
    target_sources (${module_name} PRIVATE ${all_module_files})
    source_group (TREE ${module_path}/ FILES ${all_module_files})
    list (REMOVE_ITEM all_module_files ${module_sources})
    set_source_files_properties (${all_module_files} PROPERTIES HEADER_FILE_ONLY TRUE)

    foreach (vs_tool_override IN LISTS module_vs_tool_overrides)
        if (NOT vs_tool_override MATCHES "^([^=]+)=(.+)$")
            _yup_message (FATAL_ERROR "Invalid vsToolOverrides entry '${vs_tool_override}' in module ${module_name}, expected extension=Tool")
        endif()

        set (vs_tool_override_files ${all_module_files})
        list (FILTER vs_tool_override_files INCLUDE REGEX "\\.${CMAKE_MATCH_1}$")
        if (vs_tool_override_files)
            set_source_files_properties (${vs_tool_override_files} PROPERTIES VS_TOOL_OVERRIDE "${CMAKE_MATCH_2}")
        endif()
    endforeach()

    # ==== Setup parent scope variables
    set (${module_name}_Found ON PARENT_SCOPE)
    set_target_properties (${module_name} PROPERTIES
        YUP_MODULE_PATH "${module_path}"
        YUP_MODULE_HEADER "${module_header}"
        YUP_MODULE_CPP_STANDARD "${module_cpp_standard}"
        YUP_MODULE_INCLUDE_PATHS "${module_include_paths}"
        YUP_MODULE_OPTIONS "${module_options}"
        YUP_MODULE_DEFINES "${module_defines}"
        YUP_MODULE_SOURCES "${module_sources}"
        YUP_MODULE_LIBS "${module_libs}"
        YUP_MODULE_LIBS_PATHS "${module_libs_paths}"
        YUP_MODULE_LINK_OPTIONS "${module_link_options}"
        YUP_MODULE_FRAMEWORK "${module_frameworks}"
        YUP_MODULE_DEPENDENCIES "${module_dependencies}"
        YUP_MODULE_OPTIONAL_DEPENDENCIES "${module_optionalDeps}"
        YUP_MODULE_TEST_DEPENDENCIES "${module_testDeps}"
        YUP_MODULE_PROVIDES_THEME "${module_provides_theme}")
endfunction()

#==============================================================================

macro (yup_add_default_modules modules_path)
    get_filename_component (modules_path "${modules_path}" ABSOLUTE)
    _yup_message (STATUS "Adding default modules from ${modules_path}")

    # ==== Fetch options
    set (options "")
    set (one_value_args ENABLE_PYTHON)
    set (multi_value_args DEFINITIONS)
    cmake_parse_arguments (YUP_ARG "${options}" "${one_value_args}" "${multi_value_args}" ${ARGN})
    _yup_set_default (YUP_ARG_TARGET_DEFINITIONS "")
    _yup_set_default (YUP_ARG_ENABLE_PYTHON OFF)
    set (modules_definitions "${YUP_ARG_DEFINITIONS}")
    if (YUP_ENABLE_VULKAN)
        list (APPEND modules_definitions YUP_RIVE_USE_VULKAN=1)
    endif()

    # ==== Thirdparty modules
    set (thirdparty_group "Thirdparty")
    file (GLOB thirdparty_module_dirs "${modules_path}/thirdparty/*")
    foreach (thirdparty_module_dir IN LISTS thirdparty_module_dirs)
        if (IS_DIRECTORY "${thirdparty_module_dir}")
            get_filename_component (module_dir_name "${thirdparty_module_dir}" NAME)
            yup_add_module (${modules_path}/thirdparty/${module_dir_name} "${modules_definitions}" ${thirdparty_group})
            add_library (yup::${module_dir_name} ALIAS ${module_dir_name})
        endif()
    endforeach()

    # ==== Yup modules
    set (modules_group "Modules")
    file (GLOB yup_module_dirs "${modules_path}/modules/*")
    list (FILTER yup_module_dirs EXCLUDE REGEX ".*yup_python.*")
    foreach (yup_module_dir IN LISTS yup_module_dirs)
        if (IS_DIRECTORY "${yup_module_dir}")
            get_filename_component (module_dir_name "${yup_module_dir}" NAME)
            yup_add_module (${modules_path}/modules/${module_dir_name} "${modules_definitions}" ${modules_group})
            add_library (yup::${module_dir_name} ALIAS ${module_dir_name})
        endif()
    endforeach()

    if (YUP_ARG_ENABLE_PYTHON)
        if (NOT YUP_BUILD_WHEEL)
            set (python_modules "Interpreter;Development.Embed")
            if (NOT DEFINED Python_FIND_VIRTUALENV)
                set (Python_FIND_VIRTUALENV STANDARD)
            endif()
        else()
            set (python_modules "Interpreter;Development.Module")
        endif()

        _yup_fetch_python ("${YUP_ENABLE_STATIC_PYTHON_LIBS}" "${python_modules}")
        _yup_message (STATUS "Found python modules: ${python_modules}")
        _yup_message (STATUS "* Python_EXECUTABLE: ${Python_EXECUTABLE}")
        _yup_message (STATUS "* Python_VERSION_MAJOR: ${Python_VERSION_MAJOR}")
        _yup_message (STATUS "* Python_VERSION_MINOR: ${Python_VERSION_MINOR}")
        _yup_message (STATUS "* Python_INCLUDE_DIR: ${Python_INCLUDE_DIR}")
        _yup_message (STATUS "* Python_LIBRARY_DIRS: ${Python_LIBRARY_DIRS}")
        _yup_message (STATUS "* Python_ROOT_DIR: ${Python_ROOT_DIR}")

        yup_add_module (${modules_path}/modules/yup_python "${modules_definitions}" ${modules_group})
        add_library (yup::yup_python ALIAS yup_python)
    endif()
endmacro()
