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

#==============================================================================
# Bundles files with a target, where File::bundleDirectory finds them at
# runtime. Takes "<source>@<relative destination>" pairs. A source can be the
# output of a custom command in the same directory: it's built before the
# target. Directory sources are expanded at configure time, so they must exist.

function (yup_add_bundled_resources target_name)
    set (options "")
    set (one_value_args "")
    set (multi_value_args RESOURCES)

    cmake_parse_arguments (YUP_ARG "${options}" "${one_value_args}" "${multi_value_args}" ${ARGN})

    set (expanded_resources "")
    foreach (resource_pair IN LISTS YUP_ARG_RESOURCES)
        string (REPLACE "@" ";" resource_pair_parts "${resource_pair}")
        list (GET resource_pair_parts 0 source_file)
        list (GET resource_pair_parts 1 dest_path)

        if (IS_DIRECTORY "${source_file}")
            file (GLOB_RECURSE source_sub_files CONFIGURE_DEPENDS RELATIVE "${source_file}" "${source_file}/*")
            foreach (source_sub_file IN LISTS source_sub_files)
                list (APPEND expanded_resources "${source_file}/${source_sub_file}@${dest_path}/${source_sub_file}")
            endforeach()
        else()
            list (APPEND expanded_resources "${resource_pair}")
        endif()
    endforeach()

    foreach (resource_pair IN LISTS expanded_resources)
        string (REPLACE "@" ";" resource_pair_parts "${resource_pair}")
        list (GET resource_pair_parts 0 source_file)
        list (GET resource_pair_parts 1 dest_path)

        if (YUP_PLATFORM_APPLE)
            get_filename_component (source_name "${source_file}" NAME)
            get_filename_component (dest_name "${dest_path}" NAME)
            get_filename_component (dest_dir "${dest_path}" DIRECTORY)

            if (NOT source_name STREQUAL dest_name)
                set (staged_file "${CMAKE_CURRENT_BINARY_DIR}/bundled_resources/${dest_path}")
                add_custom_command (
                    OUTPUT "${staged_file}"
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${source_file}" "${staged_file}"
                    DEPENDS "${source_file}"
                    VERBATIM)
                set (source_file "${staged_file}")
            endif()

            if (YUP_PLATFORM_IOS)
                if (dest_dir)
                    set (macosx_package_location "${dest_dir}")
                else()
                    set (macosx_package_location ".")
                endif()
            elseif (dest_dir)
                set (macosx_package_location "Resources/${dest_dir}")
            else()
                set (macosx_package_location "Resources")
            endif()

            set_source_files_properties ("${source_file}" PROPERTIES
                MACOSX_PACKAGE_LOCATION "${macosx_package_location}")

            target_sources (${target_name} PRIVATE "${source_file}")

        elseif (YUP_PLATFORM_ANDROID)
            if (NOT YUP_ANDROID_ASSETS_DIR)
                _yup_message (FATAL_ERROR "yup_add_bundled_resources: YUP_ANDROID_ASSETS_DIR is not set, build through the generated gradle project")
            endif()

            set (asset_file "${YUP_ANDROID_ASSETS_DIR}/${dest_path}")
            add_custom_command (
                OUTPUT "${asset_file}"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${source_file}" "${asset_file}"
                DEPENDS "${source_file}"
                VERBATIM)

            set_source_files_properties ("${asset_file}" PROPERTIES HEADER_FILE_ONLY ON)
            target_sources (${target_name} PRIVATE "${asset_file}")

        elseif (YUP_PLATFORM_EMSCRIPTEN)
            target_link_options (${target_name} PRIVATE "--preload-file=${source_file}@${dest_path}")
            set_property (TARGET ${target_name} APPEND PROPERTY LINK_DEPENDS "${source_file}")
            set_source_files_properties ("${source_file}" PROPERTIES HEADER_FILE_ONLY ON)
            target_sources (${target_name} PRIVATE "${source_file}")

        else()
            # Read in place at runtime: only make sure generated resources are built
            set_source_files_properties ("${source_file}" PROPERTIES HEADER_FILE_ONLY ON)
            target_sources (${target_name} PRIVATE "${source_file}")
        endif()
    endforeach()
endfunction()
