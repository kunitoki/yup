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

cmake_minimum_required(VERSION 3.31)

enable_testing()

option (YUP_TEST_ALLOCATION_HOOKS "Enable allocation-count assertions in realtime tests" OFF)
set (YUP_TEST_LINK_JOBS 2 CACHE STRING "Maximum number of test runners linked at once by Ninja generators (0 for no limit)")
set (YUP_TEST_WASM_DEBUG_INFO NAMES CACHE STRING "Debug information of the Emscripten Debug test runners: NAMES (fast link) or FULL (DWARF and source maps)")
set_property (CACHE YUP_TEST_WASM_DEBUG_INFO PROPERTY STRINGS NAMES FULL)

# ==== Setup googletests
if (YUP_PLATFORM_EMSCRIPTEN)
    set (gtest_disable_pthreads ON CACHE BOOL "" FORCE)
    set (gtest_disable_warnings ON CACHE BOOL "" FORCE)
    set (gtest_hide_internal_symbols ON CACHE BOOL "" FORCE)
    add_definitions (-DTEST_HAS_PTHREAD=0)
endif()

set (gtest_force_shared_crt ON CACHE BOOL "" FORCE)

_yup_fetchcontent_declare (googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.17.0)

FetchContent_MakeAvailable (googletest)

if (YUP_PLATFORM_EMSCRIPTEN)
    foreach (gtest_target gtest gtest_main gmock gmock_main)
        target_compile_options (${gtest_target} PRIVATE -pthread -fexceptions)
    endforeach()
endif()

set_target_properties (gtest PROPERTIES FOLDER "Tests")
set_target_properties (gtest_main PROPERTIES FOLDER "Tests")
set_target_properties (gmock PROPERTIES FOLDER "Tests")
set_target_properties (gmock_main PROPERTIES FOLDER "Tests")

# ==== Modules linked by the test runners
set (target_name yup_tests)
set (target_version "3.0.0")
set (target_console OFF)
set (target_gtest_modules "")
set (target_modules
    yup_core
    yup_javascript
    yup_yaml
    yup_expression
    yup_simd
    yup_audio_basics
    yup_audio_mpe
    yup_audio_devices
    yup_audio_formats
    yup_audio_processors
    yup_audio_graph
    yup_ai
    yup_dsp
    yup_events
    yup_data_model
    yup_image_formats
    yup_graphics
    yup_animation
    yup_rhi
    yup_shading
    dr_libs
    pffft_library
    opus_library
    flac_library
    hmp3_library
    bungee_library
    sqlite3_library
    libpng
    libwebp
    libjpeg
    libgif
    libtiff
    glslang
    spirv_cross)

set (target_gtest_modules
    GTest::gtest
    GTest::gmock)

# Modules left out on a platform must be listed as "untested" for it in .github/smart_ci_config.json
if (YUP_PLATFORM_DESKTOP OR YUP_PLATFORM_EMSCRIPTEN)
    list (APPEND target_modules
        yup_dsp_jit)

    if (YUP_PLATFORM_DESKTOP)
        list (APPEND target_modules
            yup_audio_plugin_host
            yup_audio_plugin_client)
    endif()
endif()

if (NOT YUP_PLATFORM_EMSCRIPTEN)
    list (APPEND target_modules yup_gui yup_gui_theme yup_gui_widgets yup_gui_code yup_gui_dialogs yup_gui_markup yup_artboard yup_audio_gui yup_3d yup_renderer tinygltf)
    if (YUP_PLATFORM_DESKTOP AND NOT YUP_PLATFORM_WINDOWS)
        list (APPEND target_modules yup_python)
    endif()
else()
    set (target_console ON)
endif()

set (target_bundle_resources "")
if (YUP_PLATFORM_MOBILE OR YUP_PLATFORM_EMSCRIPTEN)
    list (APPEND target_bundle_resources
        "${CMAKE_CURRENT_LIST_DIR}/data@data"
        "${CMAKE_CURRENT_LIST_DIR}/../examples/graphics/data/synths@data/synths")
endif()

# ==== Restrict the modules under test (used by the smart CI workflow).
#      Empty builds every module above; otherwise only the listed modules have
#      their tests compiled, linking just what they and the test runner need.
set (YUP_TEST_MODULES "" CACHE STRING "Semicolon-separated list of modules to test; empty builds all")

set (target_test_modules ${target_modules})
if (YUP_TEST_MODULES)
    set (platform_modules ${target_modules})

    set (target_test_modules "")
    foreach (test_module IN LISTS YUP_TEST_MODULES)
        if (test_module IN_LIST platform_modules)
            list (APPEND target_test_modules ${test_module})
        elseif (test_module)
            _yup_message (WARNING "Skipping YUP_TEST_MODULES entry '${test_module}' (not available on this platform)")
        endif()
    endforeach()

    # The test runner needs the application layer; optional and test deps are
    # linked so guarded features and cross-module tests compile in.
    if (YUP_PLATFORM_EMSCRIPTEN)
        set (target_modules yup_events)
    else()
        set (target_modules yup_gui yup_gui_theme)
    endif()

    foreach (test_module IN LISTS target_test_modules)
        list (APPEND target_modules ${test_module})

        get_target_property (optional_modules ${test_module} YUP_MODULE_OPTIONAL_DEPENDENCIES)
        get_target_property (test_dependency_modules ${test_module} YUP_MODULE_TEST_DEPENDENCIES)
        foreach (extra_module IN LISTS optional_modules test_dependency_modules)
            if (TARGET ${extra_module} AND (NOT extra_module MATCHES "^yup_" OR extra_module IN_LIST platform_modules))
                list (APPEND target_modules ${extra_module})
            endif()
        endforeach()
    endforeach()

    # Linked modules (and their required deps) also get their third-party optional
    # deps, so guarded features match a full build (e.g. dr_libs for WAV reading).
    set (modules_to_visit ${target_modules})
    set (visited_modules "")
    while (modules_to_visit)
        list (POP_FRONT modules_to_visit current_module)
        if (current_module IN_LIST visited_modules OR NOT TARGET ${current_module})
            continue()
        endif()
        list (APPEND visited_modules ${current_module})

        get_target_property (required_modules ${current_module} YUP_MODULE_DEPENDENCIES)
        get_target_property (optional_modules ${current_module} YUP_MODULE_OPTIONAL_DEPENDENCIES)
        list (APPEND modules_to_visit ${required_modules})
        foreach (extra_module IN LISTS optional_modules)
            if (TARGET ${extra_module} AND NOT extra_module MATCHES "^yup_")
                list (APPEND target_modules ${extra_module})
                list (APPEND modules_to_visit ${extra_module})
            endif()
        endforeach()
    endwhile()

    list (REMOVE_DUPLICATES target_modules)
endif()

if (YUP_PLATFORM_MAC AND "yup_python" IN_LIST target_modules)
    set (python_tools_path "${CMAKE_CURRENT_LIST_DIR}/../python/tools")
    set (python_target_name "${target_name}_python_stdlib")

    yup_prepare_python_stdlib (${python_target_name} ${python_tools_path} python_standard_library)

    yup_add_embedded_binary_resources (
        ${target_name}_python_stdlib_binary
        OUT_DIR PythonStandardLibrary
        HEADER PythonStandardLibrary.h
        NAMESPACE yup
        RESOURCE_NAMES
            PythonStandardLibrary
        RESOURCES
            ${python_standard_library})

    list (APPEND target_modules "${target_name}_python_stdlib_binary")
endif()

if ("yup_gui_markup" IN_LIST target_modules)
    set (yui_resources_dir "${CMAKE_CURRENT_LIST_DIR}/data/yui")

    yup_add_yui_resources (YuiTestResources
        BASE_DIR "${yui_resources_dir}"
        FILES
            "${yui_resources_dir}/ui.yui"
            "${yui_resources_dir}/parts/style.yui"
            "${yui_resources_dir}/effects.yui"
        ASSETS
            "${yui_resources_dir}/assets/blob.bin"
        SHADERS
            "${yui_resources_dir}/fx/tint.frag"
        MATERIAL_SHADERS
            "${yui_resources_dir}/fx/rim.glsl")

    yup_add_yui_resources (yui-nested-resources
        PRECOMPILE
        BASE_DIR "${yui_resources_dir}"
        FILES
            "${yui_resources_dir}/parts/panel.yui"
            "${yui_resources_dir}/parts/style.yui")

    list (APPEND target_modules YuiTestResources yui-nested-resources)
endif()

# ==== The example patches as generated programs, which the tests run beside the JIT:
#      as the compiler generates them, and without fast math
if ("yup_dsp_jit" IN_LIST target_modules)
    set (ydsp_patches_dir "${CMAKE_CURRENT_LIST_DIR}/../examples/graphics/data/synths")
    set (ydsp_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/YdspGeneratedPatches")

    file (GLOB ydsp_patches CONFIGURE_DEPENDS "${ydsp_patches_dir}/*.ydsp")
    list (SORT ydsp_patches)

    set (ydsp_includes "")
    set (ydsp_entries "")

    foreach (ydsp_patch IN LISTS ydsp_patches)
        cmake_path (GET ydsp_patch STEM LAST_ONLY ydsp_name)
        cmake_path (GET ydsp_patch FILENAME ydsp_file)

        yup_add_ydsp_patch (ydsp_generated_${ydsp_name}
            PATCH "${ydsp_patch}"
            CLASS_NAME YdspGenerated${ydsp_name})

        yup_add_ydsp_patch (ydsp_generated_${ydsp_name}_strict
            PATCH "${ydsp_patch}"
            CLASS_NAME YdspGenerated${ydsp_name}Strict
            OPTIONS --no-fast-math)

        list (APPEND target_modules ydsp_generated_${ydsp_name} ydsp_generated_${ydsp_name}_strict)

        string (APPEND ydsp_includes
            "#include \"YdspGenerated${ydsp_name}.h\"\n"
            "#include \"YdspGenerated${ydsp_name}Strict.h\"\n")
        string (APPEND ydsp_entries
            "    { \"${ydsp_file}\", &yup::YdspPatch::fromGenerated<YdspGenerated${ydsp_name}>, &yup::YdspPatch::fromGenerated<YdspGenerated${ydsp_name}Strict> },\n")
    endforeach()

    file (CONFIGURE
        OUTPUT "${ydsp_generated_dir}/YdspGeneratedPatches.h"
        CONTENT "// Written when configuring the tests: the example patches as generated programs.

#pragma once

@ydsp_includes@
struct YdspGeneratedPatch
{
    const char* file;
    yup::YdspPatch (*program)();
    yup::YdspPatch (*strictProgram)();
};

inline const YdspGeneratedPatch ydspGeneratedPatches[] = {
@ydsp_entries@};
"
        @ONLY)

    # ==== The patch of the YdspProcessor tests
    yup_add_ydsp_patch (ydsp_test_patch PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspTestPatch.ydsp")
    list (APPEND target_modules ydsp_test_patch)

    yup_add_ydsp_patch (ydsp_power_patch PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspPowerPatch.ydsp")
    list (APPEND target_modules ydsp_power_patch)

    yup_add_ydsp_patch (ydsp_delay_bank PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspDelayBank.ydsp")
    yup_add_ydsp_patch (ydsp_delay_bank_strict PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspDelayBank.ydsp"
        CLASS_NAME YdspDelayBankStrict OPTIONS --no-fast-math)
    list (APPEND target_modules ydsp_delay_bank ydsp_delay_bank_strict)

    yup_add_ydsp_patch (ydsp_sampler_patch PATCH "${ydsp_patches_dir}/samples/StereoSampler.ydsp" CLASS_NAME YdspSamplerPatch)
    list (APPEND target_modules ydsp_sampler_patch)

    yup_add_ydsp_patch (ydsp_convolution_patch PATCH "${ydsp_patches_dir}/samples/StereoConvolution.ydsp" CLASS_NAME YdspConvolutionPatch)
    list (APPEND target_modules ydsp_convolution_patch)

    yup_add_ydsp_patch (ydsp_fft_patch PATCH "${CMAKE_CURRENT_LIST_DIR}/../modules/yup_dsp_jit/stdlib/math/FFT.ydsp" CLASS_NAME YdspFftPatch)
    yup_add_ydsp_patch (ydsp_inverse_fft_patch PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspInverseFftPatch.ydsp")
    yup_add_ydsp_patch (ydsp_neural_patch PATCH "${ydsp_patches_dir}/samples/Neural.ydsp" CLASS_NAME YdspNeuralPatch)
    list (APPEND target_modules ydsp_fft_patch ydsp_inverse_fft_patch ydsp_neural_patch)

    yup_add_ydsp_patch (ydsp_transport_patch PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspTransportPatch.ydsp")
    list (APPEND target_modules ydsp_transport_patch)

    yup_add_ydsp_patch (ydsp_voice_steps PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspVoiceSteps.ydsp")
    yup_add_ydsp_patch (ydsp_rate_feedback PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspRateFeedback.ydsp")
    list (APPEND target_modules ydsp_voice_steps ydsp_rate_feedback)

    if (CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64" OR
        (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$"
         AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "^(ARM|Win32)"))
        yup_add_ydsp_patch (ydsp_avx2_voices PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspVoiceSteps.ydsp"
            CLASS_NAME YdspAvx2Voices C11_TARGET avx2)
        yup_add_ydsp_patch (ydsp_avx2_gain PATCH "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch/YdspTestPatch.ydsp"
            CLASS_NAME YdspAvx2Gain C11_TARGET avx2 OPTIONS --no-fast-math)
        list (APPEND target_modules ydsp_avx2_voices ydsp_avx2_gain)
    endif()

    add_library (ydsp_generated_patches INTERFACE)
    target_include_directories (ydsp_generated_patches INTERFACE "${ydsp_generated_dir}")
    list (APPEND target_modules ydsp_generated_patches)
endif()

# ==== Shared runtime: the linked modules are compiled once into a static library,
#      so every test runner only links the objects its tests actually reference.
set (runtime_target_name ${target_name}_runtime)

if (YUP_PLATFORM_DESKTOP AND YUP_AUDIO_PLUGIN_HOST_ENABLE_LV2 AND "yup_audio_plugin_host" IN_LIST target_modules)
    set (lv2_test_definition YUP_AUDIO_PLUGIN_HOST_ENABLE_LV2=1)
endif()

yup_standalone_app (
    TARGET_NAME ${runtime_target_name}
    TARGET_VERSION ${target_version}
    TARGET_IDE_GROUP "Tests"
    TARGET_CONSOLE ${target_console}
    TARGET_STATIC_LIBRARY ON
    DEFINITIONS
        ${lv2_test_definition}
        YUP_ENABLE_ALLOCATION_HOOKS=$<BOOL:${YUP_TEST_ALLOCATION_HOOKS}>
        YUP_USE_CURL=0
        YUP_MODAL_LOOPS_PERMITTED=$<NOT:$<BOOL:${YUP_PLATFORM_ANDROID}>>
    COMPILE_OPTIONS
        $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:GNU>>:-Wno-subobject-linkage>
    MODULES
        ${target_modules}
        ${target_gtest_modules})

# The GoogleTest runner is the same for every test runner: compiled once here, they only define the entry point
yup_add_test_runner (${runtime_target_name})

# ==== One test runner per module, all built by the yup_tests target and run by ctest
if (YUP_TEST_LINK_JOBS GREATER 0)
    set_property (GLOBAL APPEND PROPERTY JOB_POOLS ${target_name}_link=${YUP_TEST_LINK_JOBS})
endif()

add_custom_target (${target_name})
set_target_properties (${target_name} PROPERTIES FOLDER "Tests" XCODE_GENERATE_SCHEME ON)

add_custom_target (${target_name}_run
    COMMAND "${CMAKE_CTEST_COMMAND}" --test-dir "${CMAKE_CURRENT_BINARY_DIR}" -C "$<CONFIG>" --output-on-failure
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    USES_TERMINAL
    VERBATIM)
add_dependencies (${target_name}_run ${target_name})
set_target_properties (${target_name}_run PROPERTIES FOLDER "Tests" XCODE_GENERATE_SCHEME ON)

foreach (module ${target_test_modules})
    set (module_main "${CMAKE_CURRENT_LIST_DIR}/${module}/module.cpp")
    if (NOT EXISTS "${module_main}")
        continue()
    endif()

    set (module_target_name ${module}_tests)

    set (sources "${module_main}" "${CMAKE_CURRENT_LIST_DIR}/main.cpp")
    if (YUP_PLATFORM_APPLE AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/${module}/module.mm")
        list (APPEND sources "${CMAKE_CURRENT_LIST_DIR}/${module}/module.mm")
    endif()

    file (GLOB imported_sources "${CMAKE_CURRENT_LIST_DIR}/${module}/*.cpp")
    list (REMOVE_ITEM imported_sources "${module_main}")

    # Only module.cpp and module.mm are compiled: a test file they don't include would
    # silently never be built nor run, so it is an error
    file (READ "${module_main}" module_includes)
    if (EXISTS "${CMAKE_CURRENT_LIST_DIR}/${module}/module.mm")
        file (READ "${CMAKE_CURRENT_LIST_DIR}/${module}/module.mm" module_mm_includes)
        string (APPEND module_includes "\n${module_mm_includes}")
    endif()

    file (GLOB module_test_files RELATIVE "${CMAKE_CURRENT_LIST_DIR}/${module}" "${CMAKE_CURRENT_LIST_DIR}/${module}/yup_*.cpp")
    foreach (test_file ${module_test_files})
        if (NOT module_includes MATCHES "#[ \t]*include[ \t]+\"${test_file}\"")
            _yup_message (FATAL_ERROR "tests/${module}/${test_file} is never compiled: add #include \"${test_file}\" to tests/${module}/module.cpp")
        endif()
    endforeach()

    set (module_resources ${target_bundle_resources})
    if (YUP_PLATFORM_EMSCRIPTEN AND module STREQUAL "yup_dsp_jit")
        list (APPEND module_resources "${CMAKE_CURRENT_LIST_DIR}/yup_dsp_jit/patch@data/ydsp")
    endif()

    yup_standalone_app (
        TARGET_NAME ${module_target_name}
        TARGET_VERSION ${target_version}
        TARGET_IDE_GROUP "Tests"
        TARGET_CONSOLE ${target_console}
        INITIAL_MEMORY 268435456   # 256MB: enlarged for wasm pthread stress tests (CI stability)
        MAXIMUM_MEMORY 1073741824  # 1GB:  cap for ALLOW_MEMORY_GROWTH under node/wasm
        STACK_SIZE 1048576         # 1MB:  per-thread stack for concurrent stress tests
        EMSCRIPTEN_DEBUG_INFO ${YUP_TEST_WASM_DEBUG_INFO}
        BUNDLE_RESOURCES
            ${module_resources}
        MODULES
            ${runtime_target_name})

    target_sources (${module_target_name} PRIVATE ${sources} ${imported_sources})
    source_group (TREE ${CMAKE_CURRENT_LIST_DIR}/ FILES ${sources} ${imported_sources})
    set_source_files_properties (${imported_sources} PROPERTIES HEADER_FILE_ONLY TRUE)

    set_target_properties (${module_target_name} PROPERTIES
        XCODE_SCHEME_ARGUMENTS "--gtest_filter=*"
        VS_DEBUGGER_COMMAND_ARGUMENTS "--gtest_filter=*")

    if (YUP_TEST_LINK_JOBS GREATER 0)
        set_target_properties (${module_target_name} PROPERTIES JOB_POOL_LINK ${target_name}_link)
    endif()

    add_dependencies (${target_name} ${module_target_name})

    # Runs from the folder holding the runners, emscripten runners go through CMAKE_CROSSCOMPILING_EMULATOR (node)
    if (YUP_PLATFORM_MAC)
        set (module_working_directory "$<TARGET_BUNDLE_DIR:${module_target_name}>/..")
    else()
        set (module_working_directory "$<TARGET_FILE_DIR:${module_target_name}>")
    endif()

    add_test (NAME ${module} COMMAND ${module_target_name} WORKING_DIRECTORY "${module_working_directory}")
    set_tests_properties (${module} PROPERTIES LABELS "${module}")

    # Debug wasm frames are large: the default ~1MB V8 stack of node
    # overflows on deep recursion tests, so give the main thread 4MB of its 8MB native stack
    if (YUP_PLATFORM_EMSCRIPTEN AND CMAKE_CROSSCOMPILING_EMULATOR)
        set_target_properties (${module_target_name} PROPERTIES
            CROSSCOMPILING_EMULATOR "${CMAKE_CROSSCOMPILING_EMULATOR};--stack-size=4096")
    endif()
endforeach()

if (TARGET yup_python_tests)
    target_compile_definitions (yup_python_tests PRIVATE YUP_TEST_PYTHON_EXECUTABLE="$<TARGET_FILE:Python::Interpreter>")
endif()

if (YUP_PLATFORM_APPLE)
    set_source_files_properties ("${CMAKE_CURRENT_LIST_DIR}/yup_rhi/module.mm" PROPERTIES COMPILE_FLAGS "-fobjc-arc")
endif()

# ==== Plugin wrapper standalone test TUs (compiled directly, not HEADER_FILE_ONLY)
if (lv2_test_definition AND TARGET yup_audio_plugin_host_tests)
    add_library (lv2_test_plugin MODULE yup_audio_plugin_host/lv2/plugin.cpp)
    target_link_libraries (lv2_test_plugin PRIVATE lv2-headers)
    set_target_properties (lv2_test_plugin PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/Test Plugin.lv2")
    file (GENERATE OUTPUT "$<TARGET_FILE_DIR:lv2_test_plugin>/manifest.ttl"
        INPUT "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_host/lv2/manifest.ttl.in")
    add_dependencies (yup_audio_plugin_host_tests lv2_test_plugin)
    target_compile_definitions (yup_audio_plugin_host_tests PRIVATE
        YUP_LV2_TEST_BUNDLE="$<TARGET_FILE_DIR:lv2_test_plugin>")
endif()

set (plugin_client_target_name yup_audio_plugin_client_tests)
if (YUP_PLATFORM_DESKTOP AND TARGET ${plugin_client_target_name})
    if (TARGET lv2-headers)
        target_link_libraries (${plugin_client_target_name} PRIVATE lv2-headers)
        target_sources (${plugin_client_target_name} PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_lv2.cpp")
        set_source_files_properties (
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_lv2.cpp"
            PROPERTIES HEADER_FILE_ONLY FALSE)
    endif()

    if (TARGET clap)
        target_link_libraries (${plugin_client_target_name} PRIVATE clap)
        target_sources (${plugin_client_target_name} PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_clap.cpp")
        set_source_files_properties (
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_clap.cpp"
            PROPERTIES HEADER_FILE_ONLY FALSE)
    endif()

    target_sources (${plugin_client_target_name} PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_standalone.cpp")
    set_source_files_properties (
        "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_standalone.cpp"
        PROPERTIES HEADER_FILE_ONLY FALSE)

    if (TARGET sdk)
        target_link_libraries (${plugin_client_target_name} PRIVATE sdk)
        target_sources (${plugin_client_target_name} PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_vst3.cpp")
        set_source_files_properties (
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_vst3.cpp"
            PROPERTIES HEADER_FILE_ONLY FALSE)
        if (TARGET sdk_hosting)
            target_link_libraries (${plugin_client_target_name} PRIVATE sdk_hosting)
        endif()
    endif()

    if (TARGET yup_audio_plugin_client_aaxsdk)
        target_link_libraries (${plugin_client_target_name} PRIVATE yup_audio_plugin_client_aaxsdk)
        target_sources (${plugin_client_target_name} PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_aax.cpp")
        set_source_files_properties (
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_aax.cpp"
            PROPERTIES HEADER_FILE_ONLY FALSE)
    endif()

    if (YUP_PLATFORM_MAC AND TARGET base-sdk-auv2)
        target_link_libraries (${plugin_client_target_name} PRIVATE base-sdk-auv2)
        target_sources (${plugin_client_target_name} PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_au.mm")
        set_source_files_properties (
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_au.mm"
            PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    endif()

    if (YUP_PLATFORM_MAC)
        target_sources (${plugin_client_target_name} PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_auv3.mm")
        set_source_files_properties (
            "${CMAKE_CURRENT_LIST_DIR}/yup_audio_plugin_client/module_auv3.mm"
            PROPERTIES COMPILE_FLAGS "-fobjc-arc")
        target_link_libraries (${plugin_client_target_name} PRIVATE
            "-framework CoreAudioKit"
            "-framework AVFoundation")
    endif()
endif()

# ==== Setup coverage support
if (YUP_ENABLE_COVERAGE)
    _yup_setup_coverage_flags (${runtime_target_name})
    foreach (module ${target_modules})
        _yup_setup_coverage_flags (${module})
    endforeach()

    _yup_setup_coverage_targets (${target_name} "${target_modules}")
endif()
