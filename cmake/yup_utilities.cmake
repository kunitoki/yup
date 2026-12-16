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

function (_yup_set_default var value)
    if (NOT DEFINED ${var})
        set (${var} "${value}" PARENT_SCOPE)
    endif()
endfunction()

#==============================================================================

function (_yup_bool_to_string value output_variable)
    if (value)
        set (${output_variable} "true" PARENT_SCOPE)
    else()
        set (${output_variable} "false" PARENT_SCOPE)
    endif()
endfunction()

#==============================================================================

function (_yup_valid_identifier_string identifier output_variable)
    string (REPLACE "_" "-" identifier ${identifier})
    set (${output_variable} "${identifier}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_strip_list input_list output_variable)
    set (inner_list "")
    foreach (item ${input_list})
        string (STRIP ${item} stripped_item)
        if (${stripped_item} STREQUAL "")
            continue()
        endif()
        list (APPEND inner_list ${stripped_item})
    endforeach()
    set (${output_variable} "${inner_list}" PARENT_SCOPE)
endfunction()

function (_yup_comma_or_space_separated_list input_list output_variable)
    set (final_list "")
    list (LENGTH input_list input_list_len)
    if (${input_list_len} GREATER 1)
        string (REPLACE "," " " input_list ${input_list})
    endif()
    if (${input_list_len} GREATER 0)
        string (REPLACE " " ";" input_list ${input_list})
        _yup_strip_list ("${input_list}" final_list)
    endif()
    set (${output_variable} "${final_list}" PARENT_SCOPE)
endfunction()

function (_yup_join_list_with_separator input_list separator prefix suffix output_variable)
    set (result_string "")
    set (local_separator "")

    foreach (item ${input_list})
        string (APPEND result_string "${local_separator}${prefix}${item}${suffix}")
        set (local_separator "${separator}")
    endforeach()

    set (${output_variable} "${result_string}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_make_short_version version output_variable)
    string (REPLACE "." ";" version_list ${version})
    list (LENGTH version_list version_list_length)
    math (EXPR version_list_last_index "${version_list_length} - 1")
    list (REMOVE_AT version_list ${version_list_last_index})
    string (JOIN "." version_short ${version_list})
    set (${output_variable} "${version_short}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_get_project_version_string modules_path output_variable)
    get_filename_component (root_modules_path "${modules_path}" ABSOLUTE)
    file (STRINGS "${root_modules_path}/yup_core/system/yup_StandardHeader.h" YUP_CORE_MODULE)
    string (REGEX REPLACE "(.*)(YUP_MAJOR_VERSION )([0-9]+)(.*)" "\\3" MAJOR_NUMBER ${YUP_CORE_MODULE})
    string (REGEX REPLACE "(.*)(YUP_MINOR_VERSION )([0-9]+)(.*)" "\\3" MINOR_NUMBER ${YUP_CORE_MODULE})
    string (REGEX REPLACE "(.*)(YUP_BUILDNUMBER )([0-9]+)(.*)" "\\3" BUILD_NUMBER ${YUP_CORE_MODULE})
    set (${output_variable} "${MAJOR_NUMBER}.${MINOR_NUMBER}.${BUILD_NUMBER}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_boolean_property input_bool output_variable)
    string (STRIP "${input_bool}" input_value)
    string (TOLOWER "${input_value}" input_value)
    if ("${input_value}" STREQUAL "on" OR "${input_value}" STREQUAL "true" OR "${input_value}" STREQUAL "1")
        set (${output_variable} ON PARENT_SCOPE)
    else()
        set (${output_variable} OFF PARENT_SCOPE)
    endif()
endfunction()

#==============================================================================

function (_yup_version_string_to_version_code version_string output_variable)
    string (REPLACE "." ";" version_parts "${version_string}")
    list (LENGTH version_parts num_parts)
    set (major_version 0)
    set (minor_version 0)
    set (patch_version 0)

    if (${num_parts} GREATER 0)
        list (GET version_parts 0 major_version)
    endif()
    if (${num_parts} GREATER 1)
        list (GET version_parts 1 minor_version)
    endif()
    if (${num_parts} GREATER 2)
        list (GET version_parts 2 patch_version)
    endif()

    math (EXPR major_version_number "${major_version}")
    math (EXPR minor_version_number "${minor_version}")
    math (EXPR patch_version_number "${patch_version}")

    math (EXPR version_code "${major_version_number} * 100000 + ${minor_version_number} * 1000 + ${patch_version}")
    set (${output_variable} ${version_code} PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_file_to_byte_array file_path output_variable)
    file (READ "${file_path}" hex_contents HEX)
    string (REGEX MATCHALL "([A-Fa-f0-9][A-Fa-f0-9])" separated_hex ${hex_contents})

    list (JOIN separated_hex ",0x" formatted_hex)
    string (PREPEND formatted_hex "0x")
    string (APPEND formatted_hex "")

    set (${output_variable} "${formatted_hex}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_generate_random_filename prefix extension output_variable)
    # Generate a random number
    math (RANDOM random_number)

    # Format the filename
    set (random_filename "${prefix}${random_number}${extension}")

    # Return the generated filename
    set (${output_variable} "${random_filename}" PARENT_SCOPE)
endfunction()

#==============================================================================

macro (_yup_get_package_config_libs package_name output_variable)
    find_package (PkgConfig REQUIRED)
    pkg_check_modules (${package_name} REQUIRED IMPORTED_TARGET ${package_name})
    set (${output_variable} "PkgConfig::${package_name}")
endmacro()

#==============================================================================

function (_yup_glob_recurse folder output_variable)
    file (GLOB_RECURSE all_files "${folder}")
    list (FILTER all_files EXCLUDE REGEX "/node_modules/")

    set (non_hidden_files "")
    foreach (item ${all_files})
        get_filename_component (file_name ${item} NAME)
        if (NOT ${file_name} MATCHES "^\\..*$")
            list (APPEND non_hidden_files ${item})
        endif()
    endforeach()

    set (${output_variable} "${non_hidden_files}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_resolve_variable_path input_path output_variable)
    string (REPLACE "{HOME}" "$ENV{HOME}" input_path ${input_path})
    string (REPLACE "{ANDROID_NDK}" "${ANDROID_NDK}" input_path ${input_path})
    set (${output_variable} "${input_path}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_collect_upstream_candidate_paths module_name module_path output_variable)
    set (candidate_paths
        "${module_path}/upstream")

    get_filename_component (parent_candidate_path "${CMAKE_SOURCE_DIR}/../build/externals/${module_name}" REALPATH)
    list (APPEND candidate_paths "${parent_candidate_path}")

    set (candidate_root "${CMAKE_BINARY_DIR}")
    set (max_depth 10)
    while (max_depth GREATER 0)
        list (APPEND candidate_paths "${candidate_root}/externals/${module_name}")

        get_filename_component (candidate_parent "${candidate_root}" DIRECTORY)
        if ("${candidate_parent}" STREQUAL "${candidate_root}")
            break()
        endif()

        set (candidate_root "${candidate_parent}")
        math (EXPR max_depth "${max_depth} - 1")
    endwhile()

    set (${output_variable} "${candidate_paths}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_collect_system_include_directories output_variable visited_variable)
    set (system_include_dirs "${${output_variable}}")
    set (visited_targets "${${visited_variable}}")

    foreach (linked_target IN LISTS ARGN)
        if (NOT TARGET "${linked_target}")
            continue()
        endif()

        get_target_property (aliased_target "${linked_target}" ALIASED_TARGET)
        if (aliased_target)
            set (linked_target "${aliased_target}")
        endif()

        if ("${linked_target}" IN_LIST visited_targets)
            continue()
        endif()
        list (APPEND visited_targets "${linked_target}")

        get_target_property (target_system_dirs "${linked_target}" INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
        if (target_system_dirs)
            list (APPEND system_include_dirs ${target_system_dirs})
        endif()

        get_target_property (target_is_imported "${linked_target}" IMPORTED)
        get_target_property (target_is_system "${linked_target}" SYSTEM)
        if (target_is_system OR target_is_imported)
            get_target_property (target_include_dirs "${linked_target}" INTERFACE_INCLUDE_DIRECTORIES)
            if (target_include_dirs)
                list (APPEND system_include_dirs ${target_include_dirs})
            endif()
        endif()

        get_target_property (target_libraries "${linked_target}" INTERFACE_LINK_LIBRARIES)
        if (target_libraries)
            _yup_collect_system_include_directories (system_include_dirs visited_targets ${target_libraries})
        endif()
    endforeach()

    set (${output_variable} "${system_include_dirs}" PARENT_SCOPE)
    set (${visited_variable} "${visited_targets}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_collect_object_libraries output_variable visited_variable)
    set (object_libraries "${${output_variable}}")
    set (visited_targets "${${visited_variable}}")

    foreach (linked_target IN LISTS ARGN)
        if (NOT TARGET "${linked_target}")
            continue()
        endif()

        get_target_property (aliased_target "${linked_target}" ALIASED_TARGET)
        if (aliased_target)
            set (linked_target "${aliased_target}")
        endif()

        if ("${linked_target}" IN_LIST visited_targets)
            continue()
        endif()
        list (APPEND visited_targets "${linked_target}")

        get_target_property (target_type "${linked_target}" TYPE)
        get_target_property (target_is_imported "${linked_target}" IMPORTED)
        if ("${target_type}" STREQUAL "OBJECT_LIBRARY" AND NOT target_is_imported)
            list (APPEND object_libraries "${linked_target}")
        endif()

        get_target_property (target_libraries "${linked_target}" INTERFACE_LINK_LIBRARIES)
        if (target_libraries)
            _yup_collect_object_libraries (object_libraries visited_targets ${target_libraries})
        endif()
    endforeach()

    set (${output_variable} "${object_libraries}" PARENT_SCOPE)
    set (${visited_variable} "${visited_targets}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_target_list_contains target_list target_name output_variable)
    foreach (target IN LISTS target_list)
        if ("${target}" STREQUAL "${target_name}" OR "${target}" STREQUAL "yup::${target_name}")
            set (${output_variable} ON PARENT_SCOPE)
            return()
        endif()

        if (TARGET "${target}")
            get_target_property (aliased_target "${target}" ALIASED_TARGET)
            if ("${aliased_target}" STREQUAL "${target_name}")
                set (${output_variable} ON PARENT_SCOPE)
                return()
            endif()
        endif()
    endforeach()

    set (${output_variable} OFF PARENT_SCOPE)
endfunction()

#==============================================================================

# Tells whether one of the targets is target_name or links it, directly or through the targets it links.
function (_yup_target_list_links target_list target_name output_variable)
    set (visited_targets "")
    set (pending_targets ${target_list})

    while (pending_targets)
        list (POP_FRONT pending_targets linked_target)
        if (NOT TARGET "${linked_target}")
            continue()
        endif()

        get_target_property (aliased_target "${linked_target}" ALIASED_TARGET)
        if (aliased_target)
            set (linked_target "${aliased_target}")
        endif()

        if ("${linked_target}" STREQUAL "${target_name}")
            set (${output_variable} ON PARENT_SCOPE)
            return()
        endif()

        if ("${linked_target}" IN_LIST visited_targets)
            continue()
        endif()
        list (APPEND visited_targets "${linked_target}")

        foreach (link_property IN ITEMS INTERFACE_LINK_LIBRARIES LINK_LIBRARIES)
            get_target_property (target_libraries "${linked_target}" ${link_property})
            if (target_libraries)
                list (APPEND pending_targets ${target_libraries})
            endif()
        endforeach()
    endwhile()

    set (${output_variable} OFF PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_resolve_variable_paths input_list output_list)
    set (resolved_list "")

    foreach (item IN LISTS input_list)
        _yup_resolve_variable_path ("${item}" resolved_item)
        list (APPEND resolved_list "${resolved_item}")
    endforeach()

    set (${output_list} "${resolved_list}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_definitions_enable definitions definition_name output_variable)
    set (enabled OFF)

    foreach (definition IN LISTS definitions)
        string (REGEX REPLACE "^-D" "" normalized_definition "${definition}")

        if (normalized_definition MATCHES "^${definition_name}($|=)")
            set (enabled ON)

            if (normalized_definition MATCHES "^${definition_name}=")
                string (REGEX REPLACE "^${definition_name}=(.*)$" "\\1" definition_value "${normalized_definition}")
                string (STRIP "${definition_value}" definition_value)
                string (REGEX REPLACE "^\"(.*)\"$" "\\1" definition_value "${definition_value}")
                string (REGEX REPLACE "^'(.*)'$" "\\1" definition_value "${definition_value}")
                string (TOUPPER "${definition_value}" definition_value)

                if ("${definition_value}" STREQUAL "0"
                    OR "${definition_value}" STREQUAL "OFF"
                    OR "${definition_value}" STREQUAL "FALSE"
                    OR "${definition_value}" STREQUAL "NO")
                    set (enabled OFF)
                endif()
            endif()
        endif()
    endforeach()

    set (${output_variable} "${enabled}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_merge_plist original_plist subset_xml_string output_plist)
    if (NOT EXISTS "${original_plist}")
        _yup_message (FATAL_ERROR "Original plist file does not exist: ${original_plist}")
    endif()

    file (COPY "${original_plist}" DESTINATION "${output_plist}")

    _yup_generate_random_filename ("${CMAKE_BINARY_DIR}/temp_plist_" ".plist" temp_plist)
    file (WRITE "${temp_plist}" "${subset_xml_string}")

    execute_process(
        COMMAND /usr/libexec/PlistBuddy -c "Merge ${temp_plist}" "${output_plist}"
        RESULT_VARIABLE result
        ERROR_VARIABLE error_message)

    if (NOT result EQUAL 0)
        _yup_message (FATAL_ERROR "Failed to merge plist: ${error_message}")
    endif()

    file (REMOVE "${temp_plist}")
endfunction()

#==============================================================================

function (_yup_execute_process_or_fail)
    execute_process (
        COMMAND ${ARGN}
        RESULT_VARIABLE result
        ERROR_VARIABLE error_message
        OUTPUT_QUIET)

    if (NOT result EQUAL 0)
        _yup_join_list_with_separator ("${ARGN}" " " "" "" command_string)
        _yup_message (FATAL_ERROR "Failed to execute command '${command_string}': ${error_message}")
    endif()
endfunction()

#==============================================================================

function (_yup_download_file url file_path expected_sha256)
    set (max_attempts 4)
    string (TOLOWER "${expected_sha256}" expected_sha256)

    foreach (attempt RANGE 1 ${max_attempts})
        if (attempt GREATER 1)
            math (EXPR retry_delay "(${attempt} - 1) * 5")
            _yup_message (STATUS "Download of ${url} failed (${error_message}), retrying in ${retry_delay}s (attempt ${attempt}/${max_attempts})")
            execute_process (COMMAND "${CMAKE_COMMAND}" -E sleep ${retry_delay})
        endif()

        # EXPECTED_HASH is verified manually, as file (DOWNLOAD) hard-fails on it when the transfer itself fails
        file (DOWNLOAD "${url}" "${file_path}" STATUS download_status INACTIVITY_TIMEOUT 60)
        list (GET download_status 0 download_error)
        list (GET download_status 1 error_message)

        if (download_error EQUAL 0 AND expected_sha256)
            file (SHA256 "${file_path}" actual_sha256)
            if (NOT actual_sha256 STREQUAL expected_sha256)
                set (download_error 1)
                set (error_message "SHA256 mismatch, expected ${expected_sha256} but got ${actual_sha256}")
            endif()
        endif()

        if (download_error EQUAL 0)
            return()
        endif()

        file (REMOVE "${file_path}")
    endforeach()

    _yup_message (FATAL_ERROR "Failed to download ${url} after ${max_attempts} attempts: ${error_message}")
endfunction()

#==============================================================================

function (_yup_convert_png_to_icns png_path icons_path output_variable)
    set (temp_iconset_path "${icons_path}.iconset")
    set (output_iconset_path "${icons_path}.icns")
    set (${output_variable} "${output_iconset_path}" PARENT_SCOPE)

    # Converted again only when the image changes
    file (SHA256 "${png_path}" inputs_hash)
    _yup_is_cached_output ("${output_iconset_path}" "${inputs_hash}" is_cached)
    if (is_cached)
        return()
    endif()

    _yup_message (STATUS "Converting ${png_path} to the apple .icns format")
    file (REMOVE_RECURSE "${temp_iconset_path}")
    file (MAKE_DIRECTORY "${temp_iconset_path}")

    foreach (size IN ITEMS 16 32 128 256 512)
        _yup_execute_process_or_fail (/usr/bin/sips -z ${size} ${size} "${png_path}" --out "${temp_iconset_path}/icon_${size}x${size}.png")
    endforeach()
    _yup_execute_process_or_fail (/usr/bin/iconutil -c icns -o "${output_iconset_path}" "${temp_iconset_path}")

    file (REMOVE_RECURSE "${temp_iconset_path}")
    file (WRITE "${output_iconset_path}.inputs" "${inputs_hash}")
endfunction()

#==============================================================================

# True when an output exists and was made from inputs with the given hash, recorded beside it.
function (_yup_is_cached_output output_path inputs_hash output_variable)
    set (${output_variable} FALSE PARENT_SCOPE)

    if (EXISTS "${output_path}" AND EXISTS "${output_path}.inputs")
        file (READ "${output_path}.inputs" cached_hash)
        if ("${cached_hash}" STREQUAL "${inputs_hash}")
            set (${output_variable} TRUE PARENT_SCOPE)
        endif()
    endif()
endfunction()

#==============================================================================

function (_yup_compile_icon_composer icon_path output_path output_variable)
    set (${output_variable} "" PARENT_SCOPE)

    if (YUP_PLATFORM_IOS)
        set (actool_platform iphoneos)
        set (actool_devices --target-device iphone --target-device ipad)
        set (deployment_target 13.0)
    else()
        set (actool_platform macosx)
        set (actool_devices --target-device mac)
        set (deployment_target 11.0)
    endif()

    if (CMAKE_OSX_DEPLOYMENT_TARGET)
        set (deployment_target "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    endif()

    # Compiled again only when a file of the bundle, the platform or the deployment target changes
    set (asset_catalog "${output_path}/compiled/Assets.car")
    set (inputs "${actool_platform} ${deployment_target}")
    file (GLOB_RECURSE icon_files RELATIVE "${icon_path}" "${icon_path}/*")
    list (SORT icon_files)
    foreach (icon_file IN LISTS icon_files)
        file (SHA256 "${icon_path}/${icon_file}" icon_file_hash)
        string (APPEND inputs " ${icon_file} ${icon_file_hash}")
    endforeach()
    string (SHA256 inputs_hash "${inputs}")

    _yup_is_cached_output ("${asset_catalog}" "${inputs_hash}" is_cached)
    if (is_cached)
        set (${output_variable} "${asset_catalog}" PARENT_SCOPE)
        return()
    endif()

    # actool reads Icon Composer bundles from Xcode 26 on; older toolchains keep the .icns icon only.
    # Probing Xcode is slow, so its answer is kept in the cache of the build.
    if (NOT DEFINED YUP_ICON_COMPOSER_SUPPORTED)
        execute_process (COMMAND xcrun --find actool RESULT_VARIABLE actool_result OUTPUT_QUIET ERROR_QUIET)
        execute_process (COMMAND xcodebuild -version OUTPUT_VARIABLE xcode_version ERROR_QUIET)
        string (REGEX MATCH "Xcode ([0-9]+)" xcode_version "${xcode_version}")

        set (supported ON)
        if (NOT actool_result EQUAL 0 OR NOT xcode_version OR CMAKE_MATCH_1 LESS 26)
            set (supported OFF)
        endif()

        set (YUP_ICON_COMPOSER_SUPPORTED ${supported} CACHE INTERNAL "Whether actool compiles Icon Composer bundles (Xcode 26 or later)")
    endif()

    if (NOT YUP_ICON_COMPOSER_SUPPORTED)
        _yup_message (STATUS "Icon Composer icons need Xcode 26 or later, skipping ${icon_path}")
        return()
    endif()

    _yup_message (STATUS "Compiling Icon Composer icon ${icon_path} for Liquid Glass")

    # The bundle name is the icon name, CFBundleIconName in the Info.plist expects AppIcon
    file (REMOVE_RECURSE "${output_path}")
    file (MAKE_DIRECTORY "${output_path}/compiled")
    file (COPY "${icon_path}/" DESTINATION "${output_path}/AppIcon.icon")

    execute_process (
        COMMAND xcrun actool "${output_path}/AppIcon.icon"
            --compile "${output_path}/compiled"
            --output-format human-readable-text
            --errors --warnings --notices
            --output-partial-info-plist "${output_path}/partial.plist"
            --app-icon AppIcon
            --platform ${actool_platform}
            ${actool_devices}
            --minimum-deployment-target ${deployment_target}
        RESULT_VARIABLE actool_result
        OUTPUT_VARIABLE actool_output
        ERROR_VARIABLE actool_output)

    if (NOT actool_result EQUAL 0 OR NOT EXISTS "${asset_catalog}")
        _yup_message (WARNING "Failed compiling Icon Composer icon ${icon_path}, keeping the .icns icon only:\n${actool_output}")
        return()
    endif()

    file (WRITE "${asset_catalog}.inputs" "${inputs_hash}")
    set (${output_variable} "${asset_catalog}" PARENT_SCOPE)
endfunction()

#==============================================================================

function (_yup_setup_coverage_flags target_name)
    if (YUP_ENABLE_COVERAGE AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
        _yup_message (STATUS "Enabling coverage for target: ${target_name}")

        target_compile_options (${target_name} INTERFACE
            --coverage
            -fprofile-arcs
            -fprofile-update=atomic
            -ftest-coverage)

        target_compile_options (${target_name} INTERFACE
            "$<$<COMPILE_LANGUAGE:CXX>:-fno-elide-constructors>")

        target_link_options (${target_name} INTERFACE --coverage)

        if (CMAKE_CXX_COMPILER_ID MATCHES "GNU")
            target_link_libraries (${target_name} INTERFACE gcov)
        endif()
    endif()
endfunction()

#==============================================================================

function (_yup_setup_coverage_targets test_target_name modules_list)
    if (YUP_ENABLE_COVERAGE AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
        find_program (LCOV_PATH lcov)
        find_program (GENHTML_PATH genhtml)

        if (NOT LCOV_PATH)
            _yup_message (WARNING "lcov not found! Coverage reports will not be generated.")
            return()
        endif()

        # Create coverage directory
        file (MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/coverage)

        # Overall coverage target
        add_custom_target (coverage_clean
            COMMAND ${LCOV_PATH} --directory ${CMAKE_BINARY_DIR} --zerocounters
            COMMENT "Cleaning coverage data")

        # Per-module coverage targets
        foreach (module_name ${modules_list})
            set (module_coverage_dir ${CMAKE_BINARY_DIR}/coverage/${module_name})
            file (MAKE_DIRECTORY ${module_coverage_dir})

            add_custom_target (coverage_${module_name}
                COMMAND ${CMAKE_COMMAND} -E echo "Generating coverage for ${module_name}"
                COMMAND ${LCOV_PATH}
                    --directory ${CMAKE_BINARY_DIR} --capture
                    --output-file ${module_coverage_dir}/coverage.info
                    --ignore-errors mismatch,gcov,source,negative
                COMMAND ${LCOV_PATH}
                    --extract ${module_coverage_dir}/coverage.info "*/modules/${module_name}/*"
                    --output-file ${module_coverage_dir}/coverage_filtered.info
                    --ignore-errors mismatch,gcov,source,negative
                COMMAND ${LCOV_PATH}
                    --remove ${module_coverage_dir}/coverage_filtered.info "*/thirdparty/*" "*/build/*" "*/tests/*" "*/examples/*"
                    --output-file ${module_coverage_dir}/coverage_final.info
                    --ignore-errors mismatch,gcov,source,negative
                WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                DEPENDS ${test_target_name}
                COMMENT "Processing coverage data for ${module_name}")

            if (GENHTML_PATH)
                add_custom_target (coverage_html_${module_name}
                    COMMAND ${GENHTML_PATH}
                        ${module_coverage_dir}/coverage_final.info --output-directory ${module_coverage_dir}/html
                    DEPENDS coverage_${module_name}
                    COMMENT "Generating HTML coverage report for ${module_name}")
            endif()
        endforeach()

        # Combined coverage target
        add_custom_target (coverage_all
            COMMAND ${CMAKE_COMMAND} -E echo "Generating combined coverage report"
            COMMAND ${LCOV_PATH}
                --directory ${CMAKE_BINARY_DIR} --capture
                --output-file ${CMAKE_BINARY_DIR}/coverage/coverage.info
                --ignore-errors mismatch,gcov,source,negative
            COMMAND ${LCOV_PATH}
                --remove ${CMAKE_BINARY_DIR}/coverage/coverage.info "*/thirdparty/*" "*/build/*" "*/tests/*" "*/examples/*"
                --output-file ${CMAKE_BINARY_DIR}/coverage/coverage_final.info
                --ignore-errors mismatch,gcov,source,negative
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
            DEPENDS ${test_target_name}
            COMMENT "Processing combined coverage data")

        if (GENHTML_PATH)
            add_custom_target (coverage_html_all
                COMMAND ${GENHTML_PATH}
                    ${CMAKE_BINARY_DIR}/coverage/coverage_final.info --output-directory ${CMAKE_BINARY_DIR}/coverage/html
                DEPENDS coverage_all
                COMMENT "Generating combined HTML coverage report")
        endif()
    endif()
endfunction()
