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
# Adds the target that builds the host yup_dsp_compiler at build time, once per
# build tree, and returns the path of the executable it produces.
#
# Configuring a project never builds the tool: only building a target that
# needs a patch or a bundle does.

function (_yup_add_ydsp_compiler_host_target output_executable output_target)
    set (tool_target yup_dsp_compiler_host)
    set (tool_executable_name "yup_dsp_compiler")
    if (CMAKE_HOST_WIN32)
        string (APPEND tool_executable_name ".exe")
    endif()
    set (tool_executable "${CMAKE_BINARY_DIR}/_yup_host_tools/bin/${tool_executable_name}")

    if (NOT TARGET ${tool_target})
        get_filename_component (tool_source_dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/ydsp_compiler" ABSOLUTE)

        add_custom_target (${tool_target}
            COMMAND "${CMAKE_COMMAND}"
                -DSOURCE_DIR=${tool_source_dir}
                -DBUILD_DIR=${CMAKE_BINARY_DIR}/_yup_host_tools/ydsp_compiler
                -DEXECUTABLE_NAME=${tool_executable_name}
                -DOUTPUT=${tool_executable}
                -DJOBS=${YUP_HOST_TOOL_JOBS}
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/yup_build_host_tool.cmake"
            BYPRODUCTS "${tool_executable}"
            COMMENT "Building host yup_dsp_compiler"
            VERBATIM)

        set_target_properties (${tool_target} PROPERTIES FOLDER "Tools")
    endif()

    set (${output_executable} "${tool_executable}" PARENT_SCOPE)
    set (${output_target} "${tool_target}" PARENT_SCOPE)
endfunction()

#==============================================================================
# Compiles a YDSP patch into the application, for yup::YdspPatch::fromGenerated.
#
# Usage:
#   yup_add_ydsp_patch (<library_name>
#       PATCH        <file.ydsp | file.ydsp-project>
#       [CLASS_NAME  <name>]       # default: the name of the patch file
#       [MAIN        <name>]       # of a project: the processor or graph to run, in the place of its `main`
#       [C11_TARGET  portable|avx2] # default: portable. avx2 requires x86-64 with AVX2 and FMA.
#       [OPTIONS     <option>...]) # of `yup_dsp_compiler generate`: --no-fast-math, --trace, --no-line-directives
#
# Link <library_name> and include "<CLASS_NAME>.h": it defines the class of that
# name, in the global namespace. The library holds the kernels of the patch,
# generated as C by `yup_dsp_compiler generate` and compiled on their own as
# <library_name>_kernels. Their objects reach whatever is linked in the end,
# also through a static library or the shared core of a plugin. They are
# functions named after the class, hidden from other binaries: the patches of
# a build need a class name each, which is checked when configuring.
#
# Both are generated when building, and nothing is read from the patch when
# configuring. Editing the patch, a source of its project or a file one of them
# imports generates them again and builds what includes the class: they are
# tracked through a dependency file the compiler writes. The compiler is built
# for the host by the first build needing it, into the build tree.
#
# The generated files include nothing of YUP, and the kernels are compiled the
# same way whatever the configuration and the flags of the application:
#   - optimized, with debug information. Line directives map them to the
#     statements of the patch, so a debugger steps through the `.ydsp` source,
#     in the order optimized code runs them;
#   - with the arithmetic the compiler wrote: no contraction, no fast math and
#     no folding of the C library. A patch gives the samples its JIT gives.
#
# Loops calling a transcendental run four lanes at a time through sleef_library
# on the platforms yup_dsp_jit links it for, and a sample at a time elsewhere.

function (yup_add_ydsp_patch library_name)
    set (one_value_args PATCH CLASS_NAME MAIN C11_TARGET)
    set (multi_value_args OPTIONS)
    cmake_parse_arguments (YUP_ARG "" "${one_value_args}" "${multi_value_args}" ${ARGN})

    if (NOT YUP_ARG_PATCH)
        _yup_message (FATAL_ERROR "yup_add_ydsp_patch: PATCH argument is required")
    endif()

    if ("--c11-target" IN_LIST YUP_ARG_OPTIONS)
        _yup_message (FATAL_ERROR "yup_add_ydsp_patch: use C11_TARGET instead of OPTIONS --c11-target so the C compiler flags match")
    endif()
    if ("C11_TARGET" IN_LIST YUP_ARG_KEYWORDS_MISSING_VALUES OR (DEFINED YUP_ARG_C11_TARGET AND NOT YUP_ARG_C11_TARGET MATCHES "^(portable|avx2)$"))
        _yup_message (FATAL_ERROR "yup_add_ydsp_patch: C11_TARGET must be portable or avx2")
    endif()

    get_filename_component (patch_path "${YUP_ARG_PATCH}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    if (NOT EXISTS "${patch_path}")
        _yup_message (FATAL_ERROR "yup_add_ydsp_patch: patch not found: ${patch_path}")
    endif()

    cmake_path (GET patch_path STEM LAST_ONLY patch_name)
    _yup_set_default (YUP_ARG_CLASS_NAME "${patch_name}")

    if (NOT YUP_ARG_CLASS_NAME MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        _yup_message (FATAL_ERROR "yup_add_ydsp_patch: '${YUP_ARG_CLASS_NAME}' is not a class name: set CLASS_NAME")
    endif()

    # ==== The kernels of a patch are C functions named after its class: two patches of a name can't be linked together
    get_property (class_names GLOBAL PROPERTY YUP_YDSP_PATCH_CLASS_NAMES)
    if (YUP_ARG_CLASS_NAME IN_LIST class_names)
        _yup_message (FATAL_ERROR "yup_add_ydsp_patch: another patch is already generated as the class '${YUP_ARG_CLASS_NAME}': set CLASS_NAME")
    endif()
    set_property (GLOBAL APPEND PROPERTY YUP_YDSP_PATCH_CLASS_NAMES "${YUP_ARG_CLASS_NAME}")

    _yup_add_ydsp_compiler_host_target (compiler_executable compiler_target)

    set (output_dir "${CMAKE_CURRENT_BINARY_DIR}/${library_name}")
    if (YUP_ARG_C11_TARGET STREQUAL "avx2")
        string (APPEND output_dir "/avx2")
    endif()
    set (source_path "${output_dir}/${YUP_ARG_CLASS_NAME}.c")
    set (header_path "${output_dir}/${YUP_ARG_CLASS_NAME}.h")

    set (generate_arguments
        generate "${patch_path}"
        --output "${output_dir}"
        --name "${YUP_ARG_CLASS_NAME}"
        --depfile "${source_path}.d")

    if (YUP_ARG_MAIN)
        list (APPEND generate_arguments --main "${YUP_ARG_MAIN}")
    endif()

    if (YUP_ARG_C11_TARGET)
        list (APPEND generate_arguments --c11-target "${YUP_ARG_C11_TARGET}")
    endif()

    # ==== The platforms yup_dsp_jit links sleef_library for: elsewhere a transcendental has no lanes
    set (has_vector_math ON)
    if (YUP_PLATFORM_EMSCRIPTEN OR YUP_PLATFORM_IOS)
        set (has_vector_math OFF)
        list (APPEND generate_arguments --no-vector-math)
    endif()

    add_custom_command (
        OUTPUT "${source_path}" "${header_path}"
        COMMAND "${compiler_executable}" ${generate_arguments} ${YUP_ARG_OPTIONS}
        DEPENDS ${compiler_target} "${compiler_executable}" "${patch_path}"
        DEPFILE "${source_path}.d"
        COMMENT "Generating C from YDSP patch ${patch_name}"
        VERBATIM)

    # ==== The kernels are compiled on their own, with their own flags
    set (kernels_target "${library_name}_kernels")
    add_library (${kernels_target} OBJECT "${source_path}")

    # ==== What is linked carries the objects along, so they also get through a static or an object library
    add_library (${library_name} INTERFACE)
    target_include_directories (${library_name} INTERFACE "${output_dir}")
    target_link_libraries (${library_name} INTERFACE $<TARGET_OBJECTS:${kernels_target}>)
    add_dependencies (${library_name} ${kernels_target})

    set_target_properties (${kernels_target} PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET hidden
        MSVC_DEBUG_INFORMATION_FORMAT Embedded
        FOLDER "Tools")

    if (NOT has_vector_math)
        target_compile_definitions (${kernels_target} PRIVATE YDSP_KERNEL_HAS_SLEEF=0)
    endif()

    if (YUP_ARG_C11_TARGET STREQUAL "avx2")
        if (MSVC)
            target_compile_options (${kernels_target} PRIVATE /arch:AVX2)
        else()
            target_compile_options (${kernels_target} PRIVATE -mavx2 -mfma)
        endif()
    endif()

    # ==== Optimized with debug information in every configuration, and with the arithmetic as written
    if (MSVC)
        # /O2 can't follow the /RTC1 of a Debug build: the kernels turn their own optimization on
        target_compile_definitions (${kernels_target} PRIVATE YDSP_KERNEL_OPTIMIZE=1)
        target_compile_options (${kernels_target} PRIVATE /Ob2 /fp:precise)
    else()
        # The source holds all it could be written with: what a patch doesn't use is no warning
        set (kernel_options -O2 -g -ffp-contract=off -fno-fast-math -fno-math-errno -Wconversion -Werror=conversion -Wno-unused-function)

        # The C library is called for what the patch calls, never evaluated by the compiler
        foreach (function IN ITEMS sin cos tan asin acos atan sinh cosh tanh asinh acosh atanh exp log log10 pow atan2 fmod)
            list (APPEND kernel_options "-fno-builtin-${function}" "-fno-builtin-${function}f")
        endforeach()

        if (YUP_PLATFORM_EMSCRIPTEN)
            list (APPEND kernel_options -msimd128)

            if (YUP_ENABLE_EMSCRIPTEN_THREADS)
                list (APPEND kernel_options -pthread)
            endif()
        endif()

        target_compile_options (${kernels_target} PRIVATE ${kernel_options})
    endif()
endfunction()

#==============================================================================
# Compiles a YDSP source or project into a bundle embedded in the application,
# for yup::YdspBundle::loadFromData.
#
# Usage:
#   yup_add_ydsp_bundle (<library_name>
#       SOURCE          <file.ydsp | file.ydsp-project>
#       [TARGETS        <os>-<arch>...]  # the native targets to emit: macos, linux or windows, arm64 or x64
#       [OUTPUT_NAME    <name>]          # of the bundle and of the generated header (default: <library_name>)
#       [RESOURCE_NAME  <symbol>]        # default: <library_name>
#       [NAMESPACE      <namespace>]     # default: yup
#       [OPTIONS        <option>...])    # of yup_dsp_compiler: --fast-math, --main <name>
#
# Link <library_name> and include "<OUTPUT_NAME>.h", which declares
# <RESOURCE_NAME>_data and <RESOURCE_NAME>_size.
#
# The bundle is compiled when building, by the compiler built for the host by
# the first build needing it. Editing the source, or a file it imports,
# compiles it again: they are tracked through a dependency file.

function (yup_add_ydsp_bundle library_name)
    set (one_value_args SOURCE OUTPUT_NAME RESOURCE_NAME NAMESPACE)
    set (multi_value_args TARGETS OPTIONS)
    cmake_parse_arguments (YUP_ARG "" "${one_value_args}" "${multi_value_args}" ${ARGN})
    if (NOT YUP_ARG_SOURCE)
        _yup_message (FATAL_ERROR "yup_add_ydsp_bundle: SOURCE argument is required")
    endif()

    _yup_set_default (YUP_ARG_OUTPUT_NAME "${library_name}")
    _yup_set_default (YUP_ARG_RESOURCE_NAME "${library_name}")
    _yup_set_default (YUP_ARG_NAMESPACE yup)

    get_filename_component (source_path "${YUP_ARG_SOURCE}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    if (NOT EXISTS "${source_path}")
        _yup_message (FATAL_ERROR "yup_add_ydsp_bundle: source file not found: ${source_path}")
    endif()

    _yup_add_ydsp_compiler_host_target (compiler_executable compiler_target)

    set (target_arguments)
    foreach (target IN LISTS YUP_ARG_TARGETS)
        list (APPEND target_arguments --target "${target}")
    endforeach()

    set (bundle_path "${CMAKE_CURRENT_BINARY_DIR}/${YUP_ARG_OUTPUT_NAME}.ydsb")
    set (bundle_include "${CMAKE_CURRENT_BINARY_DIR}/YdspBundles/${YUP_ARG_RESOURCE_NAME}.inc")
    set (embed_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/yup_embed_file.cmake")
    file (MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/YdspBundles")

    add_custom_command (
        OUTPUT "${bundle_path}"
        COMMAND "${compiler_executable}" "${source_path}" --output "${bundle_path}" --depfile "${bundle_path}.d" ${target_arguments} ${YUP_ARG_OPTIONS}
        DEPENDS ${compiler_target} "${compiler_executable}" "${source_path}"
        DEPFILE "${bundle_path}.d"
        COMMENT "Compiling YDSP bundle ${YUP_ARG_OUTPUT_NAME}.ydsb"
        VERBATIM)

    add_custom_command (
        OUTPUT "${bundle_include}"
        COMMAND "${CMAKE_COMMAND}" "-DINPUT=${bundle_path}" "-DOUTPUT=${bundle_include}" -P "${embed_script}"
        DEPENDS "${bundle_path}" "${embed_script}"
        COMMENT "Embedding YDSP bundle ${YUP_ARG_OUTPUT_NAME}.ydsb"
        VERBATIM)

    yup_add_embedded_binary_resources (${library_name}
        OUT_DIR YdspBundles
        HEADER "${YUP_ARG_OUTPUT_NAME}.h"
        NAMESPACE ${YUP_ARG_NAMESPACE}
        RESOURCE_NAMES ${YUP_ARG_RESOURCE_NAME}
        INCLUDES "${bundle_include}")
endfunction()
