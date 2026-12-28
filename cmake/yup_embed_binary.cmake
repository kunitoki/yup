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
# Module resources are header-only so an optional module feature can omit
# both the lookup table and the data simply by not including the header.
function (_yup_module_bundle_resources module_name module_path)
    file (REAL_PATH "${module_path}" root)
    set (files "")
    foreach (item IN LISTS ARGN)
        if (IS_ABSOLUTE "${item}" OR item MATCHES "(^|/)\\.\\.(/|$)" OR NOT EXISTS "${module_path}/${item}")
            _yup_message (FATAL_ERROR "${module_name}: expected an existing module-relative bundled resource: ${item}")
        endif()
        if (IS_DIRECTORY "${module_path}/${item}")
            file (GLOB_RECURSE contents CONFIGURE_DEPENDS RELATIVE "${module_path}" "${module_path}/${item}/*")
            list (FILTER contents EXCLUDE REGEX "(^|/)\\.")
            list (APPEND files ${contents})
        else()
            cmake_path (NORMAL_PATH item)
            list (APPEND files "${item}")
        endif()
    endforeach()
    list (REMOVE_DUPLICATES files)
    if (NOT files)
        _yup_message (FATAL_ERROR "${module_name}: bundledResources contains no files")
    endif()

    set (include_dir "${CMAKE_CURRENT_BINARY_DIR}/yup_generated")
    set (output "${include_dir}/yup_module_resources/${module_name}.h")
    set (header "#pragma once\n#include <cstddef>\n#include <cstdint>\n\nnamespace yup::bundled::${module_name}\n{\n")
    string (APPEND header "struct Resource { const char* path; const std::uint8_t* data; std::size_t size; };\n")
    set (entries "")
    set (index 0)
    foreach (path IN LISTS files)
        set (file "${module_path}/${path}")
        file (REAL_PATH "${file}" resolved)
        cmake_path (IS_PREFIX root "${resolved}" NORMALIZE inside)
        if (NOT inside OR path MATCHES "[\"\\\\\r\n]")
            _yup_message (FATAL_ERROR "${module_name}: invalid bundled resource path: ${path}")
        endif()
        set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
        file (SIZE "${file}" size)
        if (size)
            _yup_file_to_byte_array ("${file}" bytes)
        else()
            set (bytes "0")
        endif()
        string (APPEND header "inline constexpr std::uint8_t data${index}[] = { ${bytes} };\n")
        string (APPEND entries "    { \"${path}\", data${index}, ${size} },\n")
        math (EXPR index "${index} + 1")
    endforeach()
    string (APPEND header "inline constexpr Resource files[] = {\n${entries}};\n}\n")
    file (CONFIGURE OUTPUT "${output}" CONTENT "@header@" @ONLY)
    target_include_directories (${module_name} INTERFACE "${include_dir}")
endfunction()

#==============================================================================
# Embeds files into an OBJECT library that can be linked into a target, as byte
# arrays declared by a generated header.
#
# Usage:
#   yup_add_embedded_binary_resources (<library_name>
#       OUT_DIR        <subdir>         # of CMAKE_CURRENT_BINARY_DIR, for the generated sources
#       HEADER         <file name>      # of the generated header
#       [NAMESPACE     <namespace>]     # default: the global namespace
#       RESOURCE_NAMES <symbol>...      # of the RESOURCES, then of the INCLUDES
#       [RESOURCES     <file>...]
#       [INCLUDES      <file>...])
#
# RESOURCES are embedded when configuring: the byte array of a file is only
# generated again when its content changed. INCLUDES are byte arrays generated
# at build time by custom commands of the same directory, as the initializer
# list `yup_shader_bundler --output-inc` writes: the library is built after
# them. A library can hold both. RESOURCE_NAMES names every one of them, in
# order: the RESOURCES first, then the INCLUDES. Configuring fails when there
# are more or fewer names than files.
#
# After the call, link against <library_name> and include the generated header,
# which exposes for each name:
#     extern const uint8_t     <symbol>_data[];
#     extern const std::size_t <symbol>_size;

function (yup_add_embedded_binary_resources library_name)
    set (options "")
    set (one_value_args OUT_DIR HEADER NAMESPACE)
    set (multi_value_args RESOURCE_NAMES RESOURCES INCLUDES)

    cmake_parse_arguments (YUP_ARG "${options}" "${one_value_args}" "${multi_value_args}" ${ARGN})

    # ==== RESOURCE_NAMES names the RESOURCES files, then the INCLUDES: byte arrays generated at build time
    set (resource_inputs ${YUP_ARG_RESOURCES} ${YUP_ARG_INCLUDES})

    list (LENGTH YUP_ARG_RESOURCE_NAMES resource_names_count)
    list (LENGTH resource_inputs resource_inputs_count)
    if (NOT resource_names_count EQUAL resource_inputs_count)
        _yup_message (FATAL_ERROR "yup_add_embedded_binary_resources: ${library_name} has ${resource_names_count} RESOURCE_NAMES "
            "for ${resource_inputs_count} RESOURCES and INCLUDES: each of them needs a name, and no more")
    endif()

    set (binary_output_path "${CMAKE_CURRENT_BINARY_DIR}/${YUP_ARG_OUT_DIR}")
    set (binary_scratch_path "${CMAKE_CURRENT_BINARY_DIR}/${YUP_ARG_OUT_DIR}/scratch")
    set (binary_header_path "${binary_output_path}/${YUP_ARG_HEADER}")
    set (binary_scratch_header_path "${binary_scratch_path}/${YUP_ARG_HEADER}")
    set (binary_sources "")
    set (resources_hex_files "")

    add_library (${library_name} OBJECT)

    target_include_directories (${library_name} PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_features (${library_name} PUBLIC cxx_std_17)

    set_target_properties (${library_name} PROPERTIES
        POSITION_INDEPENDENT_CODE ON)

    file (MAKE_DIRECTORY "${binary_scratch_path}")

    file (WRITE "${binary_scratch_header_path}"
        "#pragma once\n"
        "\n"
        "#include <cstddef>\n"
        "#include <cstdint>\n"
        "\n")

    if (DEFINED YUP_ARG_NAMESPACE)
        file (APPEND "${binary_scratch_header_path}"
            "namespace ${YUP_ARG_NAMESPACE}\n"
            "{\n"
            "\n")
    endif()

    foreach (resource_name resource IN ZIP_LISTS YUP_ARG_RESOURCE_NAMES resource_inputs)
        set (full_resource_unit_path "${binary_output_path}/${resource_name}.cpp")
        set (full_resource_hex_path "${binary_output_path}/${resource_name}.inc")
        set (resource_include "${resource_name}.inc")
        if (resource IN_LIST YUP_ARG_INCLUDES)
            set (full_resource_hex_path "${resource}")
            set (resource_include "${resource}")
        endif()
        set (scratch_resource_unit_path "${binary_scratch_path}/${resource_name}.cpp")
        set (scratch_resource_hex_path "${binary_scratch_path}/${resource_name}.inc")

        # Add symbol to header
        file (APPEND "${binary_scratch_header_path}"
            "extern const uint8_t ${resource_name}_data[];\n"
            "extern const std::size_t ${resource_name}_size;\n"
            "\n")

        # Write .cpp
        file (WRITE "${scratch_resource_unit_path}"
            "#include \"${YUP_ARG_HEADER}\"\n"
            "\n"
            "#include <cstdint>\n"
            "\n")

        if (DEFINED YUP_ARG_NAMESPACE)
            file (APPEND "${scratch_resource_unit_path}"
                "namespace ${YUP_ARG_NAMESPACE}\n"
                "{\n"
                "\n")
        endif()

        file (APPEND "${scratch_resource_unit_path}"
            "const uint8_t ${resource_name}_data[] = \n"
            "{\n"
            "    #include \"${resource_include}\"\n"
            "};\n"
            "\n"
            "const std::size_t ${resource_name}_size = sizeof (${resource_name}_data);\n"
            "\n")

        if (DEFINED YUP_ARG_NAMESPACE)
            file (APPEND "${scratch_resource_unit_path}"
                "\n"
                "} // namespace ${YUP_ARG_NAMESPACE}\n")
        endif()

        # Regenerate the byte array only when the input changed since the last run
        if (NOT resource IN_LIST YUP_ARG_INCLUDES)
            set (resource_hash_path "${full_resource_hex_path}.md5")
            file (MD5 "${resource}" resource_hash)

            set (resource_needs_update TRUE)
            if (EXISTS "${full_resource_hex_path}" AND EXISTS "${resource_hash_path}")
                file (READ "${resource_hash_path}" previous_resource_hash)
                string (STRIP "${previous_resource_hash}" previous_resource_hash)

                if (resource_hash STREQUAL previous_resource_hash)
                    set (resource_needs_update FALSE)
                endif()
            endif()

            if (resource_needs_update)
                _yup_file_to_byte_array (${resource} resource_byte_array)
                file (WRITE "${scratch_resource_hex_path}" "${resource_byte_array}")
                configure_file ("${scratch_resource_hex_path}" "${full_resource_hex_path}" COPYONLY)
                file (WRITE "${resource_hash_path}" "${resource_hash}")
            endif()
        endif()

        # Copy only if content differs, to avoid recompilation
        configure_file ("${scratch_resource_unit_path}" "${full_resource_unit_path}" COPYONLY)

        list (APPEND binary_sources "${full_resource_unit_path}")
        list (APPEND resources_hex_files "${full_resource_hex_path}")
    endforeach()

    if (DEFINED YUP_ARG_NAMESPACE)
        file (APPEND "${binary_scratch_header_path}"
            "} // namespace ${YUP_ARG_NAMESPACE}\n")
    endif()

    configure_file ("${binary_scratch_header_path}" "${binary_header_path}" COPYONLY)

    target_sources (${library_name}
        PUBLIC "${binary_header_path}"
        PRIVATE "${binary_sources}")

    target_include_directories (${library_name} PUBLIC "${binary_output_path}")

    add_custom_target ("${library_name}_content" DEPENDS "${resources_hex_files}")
    add_dependencies (${library_name} "${library_name}_content")

    set_target_properties ("${library_name}_content" PROPERTIES FOLDER "EmbeddedResources")
    set_target_properties (${library_name} PROPERTIES FOLDER "EmbeddedResources")

endfunction()
