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

set (YUP_CMAJOR_TOOL "" CACHE FILEPATH "The cmaj executable generating C++ from Cmajor patches (empty downloads the pinned release)")

#==============================================================================
# Generates the C++ class of a Cmajor patch, for yup::CmajorProgram::fromGenerated.
#
# Usage:
#   yup_add_cmajor_patch (<library_name>
#       PATCH                  <file.cmajorpatch>
#       [MAX_FRAMES_PER_BLOCK  <frames>])   # default: the one of cmaj, 512
#
# Link <library_name> and include "<patch>.h", named after the patch file: it
# defines a class named after the main processor of the patch, in the global
# namespace.
#
# The class is generated when building, by `cmaj generate --target=cpp`, and
# nothing is read from the patch when configuring. Editing the manifest, a
# source or a file it loads generates the class again and builds what includes
# it: they are tracked through a dependency file the generator writes, so a
# source added to the manifest needs no configuration either.
#
# The cmaj tool is YUP_CMAJOR_TOOL when set. Otherwise the pinned Cmajor release
# is downloaded by the first build needing it, into the build tree. On Linux
# hosts it needs the WebKitGTK 4.0 runtime (libwebkit2gtk-4.0-37). On Windows
# hosts, where the release is an installer, it comes from the package of the
# Cmajor VS Code extension.
#
# The generated code is yours, but the patch format is wider than what is
# generated: the `view` and the `worker` of a patch are not used.

function (yup_add_cmajor_patch library_name)
    set (one_value_args PATCH MAX_FRAMES_PER_BLOCK)
    cmake_parse_arguments (YUP_ARG "" "${one_value_args}" "" ${ARGN})

    if (NOT YUP_ARG_PATCH)
        _yup_message (FATAL_ERROR "yup_add_cmajor_patch: PATCH argument is required")
    endif()

    get_filename_component (patch_path "${YUP_ARG_PATCH}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    if (NOT EXISTS "${patch_path}")
        _yup_message (FATAL_ERROR "yup_add_cmajor_patch: patch not found: ${patch_path}")
    endif()

    if (YUP_CMAJOR_TOOL AND NOT EXISTS "${YUP_CMAJOR_TOOL}")
        _yup_message (FATAL_ERROR "yup_add_cmajor_patch: YUP_CMAJOR_TOOL not found: ${YUP_CMAJOR_TOOL}")
    endif()

    cmake_path (GET patch_path STEM LAST_ONLY patch_name)
    set (output_dir "${CMAKE_CURRENT_BINARY_DIR}/${library_name}")
    set (header_path "${output_dir}/${patch_name}.h")
    set (generate_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/yup_cmajor_generate.cmake")

    add_custom_command (
        OUTPUT "${header_path}"
        COMMAND "${CMAKE_COMMAND}"
            "-DPATCH=${patch_path}"
            "-DOUTPUT=${header_path}"
            "-DDEPFILE=${header_path}.d"
            "-DCACHE_DIR=${CMAKE_BINARY_DIR}/_yup_host_tools/cmajor"
            "-DTOOL=${YUP_CMAJOR_TOOL}"
            "-DMAX_FRAMES_PER_BLOCK=${YUP_ARG_MAX_FRAMES_PER_BLOCK}"
            -P "${generate_script}"
        DEPENDS "${patch_path}" "${generate_script}"
        DEPFILE "${header_path}.d"
        COMMENT "Generating C++ from Cmajor patch ${patch_name}"
        VERBATIM)

    add_custom_target (${library_name}_generate DEPENDS "${header_path}")
    set_target_properties (${library_name}_generate PROPERTIES FOLDER "Tools")

    add_library (${library_name} INTERFACE)
    add_dependencies (${library_name} ${library_name}_generate)
    target_include_directories (${library_name} INTERFACE "${output_dir}")
endfunction()
