# ==============================================================================
#
#  This file is part of the YUP library.
#  Copyright (c) 2026 - kunitoki@gmail.com
#
#  YUP is an open source library subject to open-source licensing.
#
#  The code included in this file is provided under the terms of the ISC license
#  http://www.isc.org/downloads/software-support-policy/isc-license. Permission
#  to use, copy, modify, and/or distribute this software for any purpose with or
#  without fee is hereby granted provided that the above copyright notice and
#  this permission notice appear in all copies.
#
#  YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
#  EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
#  DISCLAIMED.
#
# ==============================================================================

# Generates the C++ class of a Cmajor patch at build time, with the cmaj tool.
#
#   cmake -DPATCH=<file.cmajorpatch> -DOUTPUT=<header> -DDEPFILE=<file> -DCACHE_DIR=<dir>
#       [-DTOOL=<cmaj>] [-DMAX_FRAMES_PER_BLOCK=<frames>] -P yup_cmajor_generate.cmake
#
# Without TOOL, the pinned Cmajor release is downloaded into CACHE_DIR, once. DEPFILE lists the files
# the patch names, so editing one of them generates again: nothing of the patch is known when configuring.

foreach (required_variable PATCH OUTPUT DEPFILE CACHE_DIR)
    if (NOT DEFINED ${required_variable})
        message (FATAL_ERROR "yup_cmajor_generate: ${required_variable} is required")
    endif()
endforeach()

set (cmajor_version "1.0.3372")
set (cmajor_url "https://github.com/cmajor-lang/cmajor/releases/download/${cmajor_version}")
set (cmajor_extension_url "https://CmajorSoftware.gallery.vsassets.io/_apis/public/gallery/publisher/CmajorSoftware/extension/cmajor-tools/${cmajor_version}/assetbyname/Microsoft.VisualStudio.Services.VSIXPackage")

function (_yup_message type)
    message (${type} ${ARGN})
endfunction()

include ("${CMAKE_CURRENT_LIST_DIR}/../yup_utilities.cmake")

# ==== Fetch the tool
if (NOT TOOL)
    cmake_host_system_information (RESULT host_processor QUERY OS_PLATFORM)
    string (TOLOWER "${host_processor}" host_processor)
    if (host_processor MATCHES "^(x86_64|amd64)$")
        set (host_processor "x64")
    elseif (host_processor MATCHES "^(aarch64|arm64)$")
        set (host_processor "arm64")
    endif()

    set (archive "")
    set (archive_members "")
    set (tool_name "cmaj")
    if (CMAKE_HOST_APPLE)
        set (archive "cmajor.dmg")
        set (archive_sha256 "4b48e8812e82d04fefe03af471843817618648ad6bee8039715cb1822ef48c46")
    elseif (CMAKE_HOST_WIN32)
        # The Windows release is an installer: the package of the VS Code extension is an archive holding the tool
        set (tool_name "cmaj.exe")
        set (archive_members PATTERNS "extension/bin/${tool_name}")
        if (host_processor STREQUAL "x64")
            set (archive "cmajor.win32-x64.vsix")
            set (archive_sha256 "65e000e4f0a914895d210b115d86abc652ddc08b9036747461cc137d7f994105")
        elseif (host_processor STREQUAL "arm64")
            set (archive "cmajor.win32-arm64.vsix")
            set (archive_sha256 "56fa9018dbfc771928d5b92f051327e0248222649a885800831eda831ffa48b3")
        endif()
    elseif (CMAKE_HOST_UNIX)
        if (host_processor STREQUAL "x64")
            set (archive "cmajor.linux.x64.zip")
            set (archive_sha256 "cecc6e6228b9ee5373f23c7ff088fd4ff6602a1554e8782bdef8d781c4130bf4")
        elseif (host_processor STREQUAL "arm64")
            set (archive "cmajor.linux.arm64.zip")
            set (archive_sha256 "64787b6d8564d7335ed7fa0f469125b9daca028a595951da990fa12932f4f7e1")
        endif()
    endif()

    if (NOT archive)
        message (FATAL_ERROR "yup_cmajor_generate: Cmajor ${cmajor_version} can't be downloaded for this host: "
            "install the Cmajor tools and set YUP_CMAJOR_TOOL to the cmaj executable")
    endif()

    set (archive_url "${cmajor_url}/${archive}")
    if (CMAKE_HOST_WIN32)
        set (archive_url "${cmajor_extension_url}?targetPlatform=win32-${host_processor}")
    endif()

    set (tool_dir "${CACHE_DIR}/${cmajor_version}")
    set (TOOL "${tool_dir}/${tool_name}")
    file (MAKE_DIRECTORY "${tool_dir}")

    # The patches of a first build would all download it
    file (LOCK "${tool_dir}" DIRECTORY)

    if (NOT EXISTS "${TOOL}")
        set (scratch_dir "${tool_dir}/scratch")
        set (partial_dir "${tool_dir}/partial")

        # A build stopped while copying leaves the image mounted
        if (CMAKE_HOST_APPLE)
            execute_process (COMMAND hdiutil detach "${scratch_dir}" OUTPUT_QUIET ERROR_QUIET)
        endif()

        file (REMOVE_RECURSE "${scratch_dir}" "${partial_dir}")
        file (MAKE_DIRECTORY "${scratch_dir}")

        message (STATUS "Downloading Cmajor ${cmajor_version}")
        _yup_download_file ("${archive_url}" "${tool_dir}/${archive}" "${archive_sha256}")

        if (CMAKE_HOST_APPLE)
            execute_process (
                COMMAND hdiutil attach -nobrowse -readonly -noverify -mountpoint "${scratch_dir}" "${tool_dir}/${archive}"
                RESULT_VARIABLE result
                OUTPUT_QUIET)

            if (NOT result EQUAL 0)
                message (FATAL_ERROR "yup_cmajor_generate: failed to mount ${tool_dir}/${archive}")
            endif()

            file (COPY "${scratch_dir}/cmaj" DESTINATION "${partial_dir}")
            execute_process (COMMAND hdiutil detach "${scratch_dir}" OUTPUT_QUIET)
        else()
            file (ARCHIVE_EXTRACT INPUT "${tool_dir}/${archive}" DESTINATION "${scratch_dir}" ${archive_members})
            file (GLOB_RECURSE extracted_tool "${scratch_dir}/${tool_name}")
            file (COPY ${extracted_tool} DESTINATION "${partial_dir}")
        endif()

        if (NOT EXISTS "${partial_dir}/${tool_name}")
            message (FATAL_ERROR "yup_cmajor_generate: ${tool_name} not found in ${archive}")
        endif()

        # Renamed last: a copy that was interrupted is never taken for the tool
        file (RENAME "${partial_dir}/${tool_name}" "${TOOL}")
        file (REMOVE_RECURSE "${scratch_dir}" "${partial_dir}" "${tool_dir}/${archive}")
    endif()

    file (LOCK "${tool_dir}" DIRECTORY RELEASE)
endif()

# ==== Generate the class
set (generate_arguments generate --target=cpp "--output=${OUTPUT}")
if (MAX_FRAMES_PER_BLOCK)
    list (APPEND generate_arguments "--maxFramesPerBlock=${MAX_FRAMES_PER_BLOCK}")
endif()

get_filename_component (output_dir "${OUTPUT}" DIRECTORY)
file (MAKE_DIRECTORY "${output_dir}")
file (REMOVE "${OUTPUT}")

execute_process (
    COMMAND "${TOOL}" ${generate_arguments} "${PATCH}"
    RESULT_VARIABLE result
    OUTPUT_QUIET)

if (NOT result EQUAL 0 OR NOT EXISTS "${OUTPUT}")
    message (FATAL_ERROR "yup_cmajor_generate: failed to generate C++ from ${PATCH}")
endif()

# The class is written without an include guard
file (READ "${OUTPUT}" generated_class)
file (WRITE "${OUTPUT}" "#pragma once\n\n${generated_class}")

# ==== List what the class was generated from: the manifest, and every string of it naming a file
#      beside it (sources, externals, view, worker)
file (READ "${PATCH}" manifest)
get_filename_component (patch_dir "${PATCH}" DIRECTORY)
string (REPLACE "\\\"" "" manifest_strings "${manifest}")
string (REGEX MATCHALL "\"[^\"\r\n]+\"" quoted_strings "${manifest_strings}")

set (dependencies "${PATCH}")
foreach (quoted_string IN LISTS quoted_strings)
    string (REPLACE "\"" "" candidate "${quoted_string}")
    if (EXISTS "${patch_dir}/${candidate}" AND NOT IS_DIRECTORY "${patch_dir}/${candidate}")
        list (APPEND dependencies "${patch_dir}/${candidate}")
    endif()
endforeach()
list (REMOVE_DUPLICATES dependencies)

string (REPLACE " " "\\ " depfile_content "${OUTPUT}:")
foreach (dependency IN LISTS dependencies)
    string (REPLACE " " "\\ " dependency "${dependency}")
    string (APPEND depfile_content " \\\n  ${dependency}")
endforeach()
file (WRITE "${DEPFILE}" "${depfile_content}\n")

if (manifest MATCHES "\"(view|worker)\"[ \t\r\n]*:")
    message (STATUS "The view and worker of ${PATCH} are not used: the editor is a YUP one")
endif()
