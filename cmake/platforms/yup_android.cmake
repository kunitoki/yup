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

include_guard (DIRECTORY)

include (${CMAKE_CURRENT_LIST_DIR}/../yup_utilities.cmake)

#==============================================================================

function (_yup_android_prepare_gradle)
    set (options "")
    set (one_value_args
        BASE_PATH MIN_SDK_VERSION COMPILE_SDK_VERSION TARGET_SDK_VERSION NDK_VERSION
        TARGET_NAME TARGET_ICON ABI TOOLCHAIN PLATFORM STL CPP_VERSION CMAKE_VERSION
        APPLICATION_ID APPLICATION_NAMESPACE APPLICATION_CMAKELISTS_PATH APPLICATION_VERSION)
    set (multi_value_args "")

    cmake_parse_arguments (YUP_ANDROID "${options}" "${one_value_args}" "${multi_value_args}" ${ARGN})

    # Prepare variables
    _yup_set_default (YUP_ANDROID_MIN_SDK_VERSION "21")
    _yup_set_default (YUP_ANDROID_COMPILE_SDK_VERSION "34")
    _yup_set_default (YUP_ANDROID_TARGET_SDK_VERSION "${YUP_ANDROID_COMPILE_SDK_VERSION}")
    _yup_set_default (YUP_ANDROID_TARGET_NAME "default_app")
    _yup_set_default (YUP_ANDROID_TOOLCHAIN "clang")
    _yup_set_default (YUP_ANDROID_PLATFORM "android-${YUP_ANDROID_MIN_SDK_VERSION}")
    _yup_set_default (YUP_ANDROID_STL "c++_shared")
    _yup_set_default (YUP_ANDROID_CPP_VERSION "20")
    _yup_set_default (YUP_ANDROID_APPLICATION_NAMESPACE "audio.yup")
    _yup_set_default (YUP_ANDROID_APPLICATION_ID "audio.yup.default_app")
    _yup_set_default (YUP_ANDROID_APPLICATION_VERSION "1.0")
    _yup_set_default (YUP_ANDROID_APPLICATION_PATH "${CMAKE_CURRENT_SOURCE_DIR}")
    _yup_set_default (YUP_ANDROID_ABI "arm64-v8a")
    _yup_set_default (YUP_ANDROID_CMAKE_VERSION "${CMAKE_VERSION}")
    _yup_set_default (YUP_ANDROID_NDK_VERSION "27.2.12479018")

    if (YUP_ANDROID_VALIDATION_LAYERS)
        _yup_android_package_validation_layers ("${YUP_ANDROID_ABI}")
    endif()

    _yup_join_list_with_separator ("${YUP_ANDROID_ABI}" "\n            " "abiFilters += \"" "\"" YUP_ANDROID_ABI)
    _yup_version_string_to_version_code (${YUP_ANDROID_APPLICATION_VERSION} YUP_ANDROID_APPLICATION_VERSION_CODE)
    file (RELATIVE_PATH YUP_ANDROID_APPLICATION_PATH "${CMAKE_CURRENT_BINARY_DIR}/app" "${YUP_ANDROID_APPLICATION_PATH}")

    # Prepare files
    set (BASE_FILES_PATH "${YUP_ANDROID_BASE_PATH}/platforms/android")
    configure_file (${BASE_FILES_PATH}/build.gradle.kts.in ${CMAKE_CURRENT_BINARY_DIR}/build.gradle.kts)
    configure_file (${BASE_FILES_PATH}/settings.gradle.kts.in ${CMAKE_CURRENT_BINARY_DIR}/settings.gradle.kts)
    configure_file (${BASE_FILES_PATH}/app/build.gradle.kts.in ${CMAKE_CURRENT_BINARY_DIR}/app/build.gradle.kts)
    configure_file (${BASE_FILES_PATH}/app/proguard-rules.pro.in ${CMAKE_CURRENT_BINARY_DIR}/app/proguard-rules.pro)
    configure_file (${BASE_FILES_PATH}/app/src/main/java/audio/yup/YupActivity.java.in ${CMAKE_CURRENT_BINARY_DIR}/app/src/main/java/audio/yup/YupActivity.java)
    configure_file (${BASE_FILES_PATH}/app/src/main/AndroidManifest.xml.in ${CMAKE_CURRENT_BINARY_DIR}/app/src/main/AndroidManifest.xml)
    configure_file (${BASE_FILES_PATH}/gradle/libs.versions.toml.in ${CMAKE_CURRENT_BINARY_DIR}/gradle/libs.versions.toml COPYONLY)
    configure_file (${BASE_FILES_PATH}/gradle/wrapper/gradle-wrapper.jar.in ${CMAKE_CURRENT_BINARY_DIR}/gradle/wrapper/gradle-wrapper.jar COPYONLY)
    configure_file (${BASE_FILES_PATH}/gradle/wrapper/gradle-wrapper.properties.in ${CMAKE_CURRENT_BINARY_DIR}/gradle/wrapper/gradle-wrapper.properties COPYONLY)
    configure_file (${BASE_FILES_PATH}/gradlew.in ${CMAKE_CURRENT_BINARY_DIR}/gradlew COPYONLY)
    configure_file (${BASE_FILES_PATH}/gradlew.bat.in ${CMAKE_CURRENT_BINARY_DIR}/gradlew.bat COPYONLY)
    configure_file (${BASE_FILES_PATH}/gradle.properties.in ${CMAKE_CURRENT_BINARY_DIR}/gradle.properties COPYONLY)

    # Copy icons
    if (YUP_ANDROID_TARGET_ICON)
        set (base_icon_path "${CMAKE_CURRENT_BINARY_DIR}/app/src/main/res")

        find_program (sips_program sips)
        if (sips_program)
            file (MAKE_DIRECTORY ${base_icon_path}/mipmap-ldpi)
            _yup_execute_process_or_fail (${sips_program} -z 36 36 "${YUP_ANDROID_TARGET_ICON}" --out "${base_icon_path}/mipmap-ldpi/ic_launcher.png")
            file (MAKE_DIRECTORY ${base_icon_path}/mipmap-mdpi)
            _yup_execute_process_or_fail (${sips_program} -z 48 48 "${YUP_ANDROID_TARGET_ICON}" --out "${base_icon_path}/mipmap-mdpi/ic_launcher.png")
            file (MAKE_DIRECTORY ${base_icon_path}/mipmap-hdpi)
            _yup_execute_process_or_fail (${sips_program} -z 72 72 "${YUP_ANDROID_TARGET_ICON}" --out "${base_icon_path}/mipmap-hdpi/ic_launcher.png")
            file (MAKE_DIRECTORY ${base_icon_path}/mipmap-xhdpi)
            _yup_execute_process_or_fail (${sips_program} -z 96 96 "${YUP_ANDROID_TARGET_ICON}" --out "${base_icon_path}/mipmap-xhdpi/ic_launcher.png")
            file (MAKE_DIRECTORY ${base_icon_path}/mipmap-xxhdpi)
            _yup_execute_process_or_fail (${sips_program} -z 144 144 "${YUP_ANDROID_TARGET_ICON}" --out "${base_icon_path}/mipmap-xxhdpi/ic_launcher.png")
            file (MAKE_DIRECTORY ${base_icon_path}/mipmap-xxxhdpi)
            _yup_execute_process_or_fail (${sips_program} -z 192 192 "${YUP_ANDROID_TARGET_ICON}" --out "${base_icon_path}/mipmap-xxxhdpi/ic_launcher.png")
        else()
            configure_file (${YUP_ANDROID_TARGET_ICON} ${base_icon_path}/mipmap-xxxhdpi/ic_launcher.png COPYONLY)
        endif()

        # Layers next to the icon image, <name>-foreground.png and <name>-background.png (432 x 432, the
        # foreground inside the middle 288), make it an adaptive icon from Android 8 and a themed one from 13
        get_filename_component (icon_directory "${YUP_ANDROID_TARGET_ICON}" DIRECTORY)
        get_filename_component (icon_name "${YUP_ANDROID_TARGET_ICON}" NAME_WLE)
        set (icon_foreground "${icon_directory}/${icon_name}-foreground.png")
        set (icon_background "${icon_directory}/${icon_name}-background.png")

        if (EXISTS "${icon_foreground}" AND EXISTS "${icon_background}")
            configure_file ("${icon_foreground}" "${base_icon_path}/drawable-nodpi/ic_launcher_foreground.png" COPYONLY)
            configure_file ("${icon_background}" "${base_icon_path}/drawable-nodpi/ic_launcher_background.png" COPYONLY)

            set (icon_monochrome "")
            if (YUP_ANDROID_COMPILE_SDK_VERSION GREATER_EQUAL 33)
                set (icon_monochrome "    <monochrome android:drawable=\"@drawable/ic_launcher_foreground\" />\n")
            endif()

            file (WRITE "${base_icon_path}/mipmap-anydpi-v26/ic_launcher.xml"
                "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                "<adaptive-icon xmlns:android=\"http://schemas.android.com/apk/res/android\">\n"
                "    <background android:drawable=\"@drawable/ic_launcher_background\" />\n"
                "    <foreground android:drawable=\"@drawable/ic_launcher_foreground\" />\n"
                "${icon_monochrome}"
                "</adaptive-icon>\n")
        endif()
    endif()

endfunction()

#==============================================================================

function (_yup_android_package_validation_layers abis)
    # The NDK stopped shipping the layer, take it from the Vulkan-ValidationLayers Android release
    # archive (unzipped, one folder per ABI) when no path is given
    set (YUP_ANDROID_VALIDATION_LAYERS_PATH "${ANDROID_NDK}/sources/third_party/vulkan/src/build-android/jniLibs"
        CACHE PATH "Folder holding <abi>/libVkLayer_khronos_validation.so")

    foreach (abi IN LISTS abis)
        set (layer_file "${YUP_ANDROID_VALIDATION_LAYERS_PATH}/${abi}/libVkLayer_khronos_validation.so")
        if (NOT EXISTS "${layer_file}")
            _yup_message (WARNING "Vulkan validation layer not found for ${abi}: ${layer_file}")
            continue()
        endif()

        # Only the debug source set picks it up, release packages never carry the layer
        file (COPY "${layer_file}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/app/src/debug/jniLibs/${abi}")
        _yup_message (STATUS "Packaging Vulkan validation layer for ${abi}")
    endforeach()
endfunction()

#==============================================================================

function (_yup_android_copy_sdl_activity)
    set (JAVA_SOURCE_RELATIVE_FOLDER app/src/main/java)
    set (SOURCE_FOLDER ${CMAKE_BINARY_DIR}/externals/SDL3/android-project/${JAVA_SOURCE_RELATIVE_FOLDER}/org)
    file (COPY ${SOURCE_FOLDER} DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/${JAVA_SOURCE_RELATIVE_FOLDER})
endfunction()

# ==============================================================================

# Applies the platform settings of a yup_standalone_app target. Called from yup_standalone_app,
# so it reads its parsed YUP_ARG_* arguments and target_* variables directly.
function (_yup_platform_setup_standalone_app target_name)
    target_link_options (${target_name} PRIVATE
        "-Wl,-z,max-page-size=16384"
        "-Wl,-z,common-page-size=16384")

    if (YUP_ARG_BUNDLE_RESOURCES)
        yup_add_bundled_resources (${target_name} RESOURCES ${YUP_ARG_BUNDLE_RESOURCES})
    endif()
endfunction()
