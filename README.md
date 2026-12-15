<img src="./backdrop.jpg" />

# YUP! The modern framework optimized for realtime audio and GPU-native creative software

YUP is a C++20 framework for building native applications, audio tools, and audio plugins with one codebase across desktop, mobile, and the web. It combines permissively licensed JUCE7-derived foundations with modern rendering through the open source [Rive](https://rive.app/) renderer and YUP's own evolving graphics, GUI, DSP, audio graph, and plugin layers.

[![CI](https://github.com/kunitoki/yup/actions/workflows/ci.yml/badge.svg)](https://github.com/kunitoki/yup/actions/workflows/ci.yml)
[![Coverage Job](https://github.com/kunitoki/yup/actions/workflows/coverage.yml/badge.svg)](https://github.com/kunitoki/yup/actions/workflows/coverage.yml)
[![Coverage Report](https://codecov.io/gh/kunitoki/yup/branch/main/graph/badge.svg?token=IO71C3DR1A)](https://codecov.io/gh/kunitoki/yup)
[![Documentation](https://app.readthedocs.org/projects/yup/badge/?version=latest)](https://yup.readthedocs.io/en/latest)
[![Top Language](https://img.shields.io/github/languages/top/kunitoki/yup)](https://github.com/kunitoki/yup)
[![Commit Activity](https://img.shields.io/github/commit-activity/w/kunitoki/yup)](https://github.com/kunitoki/yup/commits/main)
[![Discord](https://img.shields.io/discord/1533809375762976908?logo=discord)](https://discord.gg/E6pSdcj4R)

> [!WARNING]
> YUP is under active early-stage development. APIs may change while the framework is being shaped, but the repository already contains working examples, tests, and platform builds.

## Why YUP?

- **Permissive by default:** ISC-licensed project code, with dependencies chosen for liberal licensing or public-domain availability.
- **Modern vector rendering:** GPU-backed rendering through the Rive renderer, with Metal, Direct3D, OpenGL, WebGL/WebGPU, and Vulkan.
- **Audio-first application stack:** Audio devices, MIDI, formats, DSP, audio graph components, plugin hosting, and plugin client wrappers live in the same framework.
- **Native and web targets:** Windows, macOS, Linux, Wasm, Android, and iOS are part of the regular CI surface.
- **CMake-first workflow:** Use YUP as a standalone repository or bring it into your own app/plugin project with `FetchContent`.

## Documentation

Start with browsing the [documentation](https://yup.readthedocs.io/).

## Try It

- Create an app/plugin with the [`yup` CLI](https://github.com/kunitoki/yup-cli): `yup new MySynth --template plugin`
- Find community modules in the [marketplace](https://kunitoki.github.io/yup-marketplace/), and add one with `yup add <name>`.
- Explore the example apps: [graphics](./examples/graphics), [audio graph](./examples/audiograph), [plugin](./examples/plugin), [console](./examples/console).
- See a full plugin built with YUP: [Retrace](https://github.com/kunitoki/retrace), a spectral FM synthesiser.
- Read the build guides: [standalone applications](./docs/build-system/building-standalone.md), [audio plugins](./docs/build-system/building-plugins.md), [module format](./docs/build-system/module-format.md).

## Screenshots

<div>
  <a href="https://kunitoki.github.io/yup-demos/demos/retrace"><img src="./docs/_static/images/yup_retrace_plugin.jpg" style="width:98%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/YdspSynths.h"><img src="./docs/_static/images/yup_dsp_jit.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/AudioFile.h"><img src="./docs/_static/images/yup_waveform_onsets.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Filter.h"><img src="./docs/_static/images/yup_dsp_filter.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/Crossover.h"><img src="./docs/_static/images/yup_dsp_crossover.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/SpectrumAnalyzer.h"><img src="./docs/_static/images/yup_spectrum.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/SpectrumAnalyzer.h"><img src="./docs/_static/images/yup_spectrogram.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/audiograph/"><img src="./docs/_static/images/yup_audio_graph.jpg" style="width:98%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Scene3D.h"><img src="./docs/_static/images/yup_deferred_renderer.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/Pbr.h"><img src="./docs/_static/images/yup_rhi_pbr.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/SpinningCube.h"><img src="./docs/_static/images/yup_rhi_cube.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/FluidSimulation.h"><img src="./docs/_static/images/yup_rhi_fluid.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Component3D.h"><img src="./docs/_static/images/yup_3d_components.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/Shaders.h"><img src="./docs/_static/images/yup_shaders.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Paths.h"><img src="./docs/_static/images/yup_advanced_vectors.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/Artboard.h"><img src="./docs/_static/images/yup_rive_artboard.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_tiger.jpg" style="width:24.25%;" /></a>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_lambo.jpg" style="width:24.25%;" /></a>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_yellow_car.jpg" style="width:24.25%;" /></a>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_scimitar.jpg" style="width:24.25%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Widgets.h"><img src="./docs/_static/images/yup_widgets.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/Themes.h"><img src="./docs/_static/images/yup_themes.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/CodeEditor.h"><img src="./docs/_static/images/yup_code_editor.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/PaintProfiler.h"><img src="./docs/_static/images/yup_component_profiler.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Layout.h"><img src="./docs/_static/images/yup_flex_grid_layouts.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/ComponentEffects.h"><img src="./docs/_static/images/yup_component_effects.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/images/ImageMeshPage.h"><img src="./docs/_static/images/yup_image_mesh.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/ListBox.h"><img src="./docs/_static/images/yup_list_box.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/ColorLab.h"><img src="./docs/_static/images/yup_gradient_editor.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/Lottie.h"><img src="./docs/_static/images/yup_lottie.jpg" style="width:48.75%;" /></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Emoji.h"><img src="./docs/_static/images/yup_emojis.jpg" style="width:48.75%;" /></a>
  <a href="./examples/graphics/source/examples/TouchTrails.h"><img src="./docs/_static/images/yup_multitouch.jpg" style="width:48.75%;" /></a>
</div>

<details>
<summary>Coverage drilldown</summary>

[![Coverage Drilldown](https://codecov.io/gh/kunitoki/yup/graphs/tree.svg?token=IO71C3DR1A)](https://codecov.io/gh/kunitoki/yup)

</details>

## Project Status

YUP is usable for experimentation, examples, prototypes, and contributors who are comfortable with a fast-moving framework. The areas most ready for feedback are:

- graphics and GUI rendering across desktop and Wasm;
- DSP and audio analysis components;
- audio graph editing and visualization;
- CLAP/VST3 plugin creation and hosting;
- documentation, examples, and platform coverage.


## Supported Platforms
| **Windows**        | **macOS**          | **Linux**          | **WASM**           | **Android**        | **iOS**            |
|:------------------:|:------------------:|:------------------:|:------------------:|:------------------:|:------------------:|
| :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |


## Supported Rendering Backends
|                          | **Windows**        | **macOS**          | **Linux**          | **WASM**           | **Android**               | **iOS**               |
|--------------------------|:------------------:|:------------------:|:------------------:|:------------------:|:-------------------------:|:---------------------:|
| **OpenGL 4.2**           | :white_check_mark: |                    | :white_check_mark: |                    |                           |                       |
| **OpenGL ES3.1**         |                    |                    | :construction:     |                    | :white_check_mark:        |                       |
| **WebGL2 (GLES3.1)**     |                    |                    |                    | :white_check_mark: |                           |                       |
| **Metal**                |                    | :white_check_mark: |                    |                    |                           | :white_check_mark:    |
| **Direct3D 11**          | :white_check_mark: |                    |                    |                    |                           |                       |
| **Vulkan**               | :construction:     |                    | :construction:     |                    | :white_check_mark:        |                       |
| **WebGPU**               |                    |                    |                    | :white_check_mark: |                           |                       |


## Supported Audio Backends
|                  | **Windows**        | **macOS**          | **Linux**          | **WASM**           | **Android**               | **iOS**               |
|------------------|:------------------:|:------------------:|:------------------:|:------------------:|:-------------------------:|:---------------------:|
| **CoreAudio**    |                    | :white_check_mark: |                    |                    |                           | :white_check_mark:    |
| **ASIO**         | :white_check_mark: |                    |                    |                    |                           |                       |
| **DirectSound**  | :white_check_mark: |                    |                    |                    |                           |                       |
| **WASAPI**       | :white_check_mark: |                    |                    |                    |                           |                       |
| **ALSA**         |                    |                    | :white_check_mark: |                    |                           |                       |
| **JACK**         | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |                           |                       |
| **Oboe**         |                    |                    |                    |                    | :white_check_mark:        |                       |
| **OpenSL**       |                    |                    |                    |                    | :white_check_mark:        |                       |
| **AudioWorklet** |                    |                    |                    | :white_check_mark: |                           |                       |


## Supported Plugin Formats
|             | **CLAP**           | **VST3**           | **VST2**           | **AUv3**           | **AUv2**                  | **AAX**               | **LV2**               |
|-------------|:------------------:|:------------------:|:------------------:|:------------------:|:-------------------------:|:---------------------:|:---------------------:|
| **Windows** | :white_check_mark: | :white_check_mark: |                    |                    |                           | :construction:        | :construction:        |
| **macOS**   | :white_check_mark: | :white_check_mark: |                    | :white_check_mark: | :white_check_mark:        | :construction:        | :white_check_mark:        |
| **Linux**   | :construction:     | :construction:     |                    |                    |                           |                       | :construction:        |


## Supported Plugin Hosting Formats
|             | **CLAP**           | **VST3**           | **VST2**           | **AUv3**           | **AUv2**                  | **AAX**               | **LV2**               |
|-------------|:------------------:|:------------------:|:------------------:|:------------------:|:-------------------------:|:---------------------:|:---------------------:|
| **Windows** | :white_check_mark: | :white_check_mark: |                    |                    |                           |                       |                       |
| **macOS**   | :white_check_mark: | :white_check_mark: |                    | :construction:     | :white_check_mark:        |                       |                       |
| **Linux**   | :construction:     | :construction:     |                    |                    |                           |                       |                       |


## Supported Sound Formats
|                   | **Wav**            | **Wav64**          | **Mp3**            | **OGG**            | **Flac**           | **Opus**           | **AAC**            | **WMF**            |
|-------------------|:------------------:|:------------------:|:------------------:|:------------------:|:------------------:|:------------------:|:------------------:|:------------------:|
| **Windows** (enc) | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |
| **Windows** (dec) | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |
| **macOS** (enc)   | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |
| **macOS** (dec)   | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |
| **Linux** (enc)   | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |                    |
| **Linux** (dec)   | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |                    |
| **WASM** (enc)    | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |                    |
| **WASM** (dec)    | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |                    |
| **Android** (enc) | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :construction:     |                    |
| **Android** (dec) | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :construction:     |                    |
| **iOS** (enc)     | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |
| **iOS** (dec)     | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    |

## Supported Image Formats
|                   | **Read**           | **Write**          | **Read Animated**  | **Write Animated** | **Metadata R/W**   | **Dependent on module** |
|-------------------|:------------------:|:------------------:|:------------------:|:------------------:|:------------------:|:-----------------------:|
| **BMP**           | :white_check_mark: | :white_check_mark: |                    |                    |                    |                         |
| **PPM**           | :white_check_mark: | :white_check_mark: |                    |                    |                    |                         |
| **TGA**           | :white_check_mark: | :white_check_mark: |                    |                    | :white_check_mark: |                         |
| **TIFF**          | :white_check_mark: | :white_check_mark: |                    |                    | :white_check_mark: | libtiff                 |
| **JPG**           | :white_check_mark: | :white_check_mark: |                    |                    | :white_check_mark: | libjpeg                 |
| **PNG**           | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | libpng                  |
| **GIF**           | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: |                    | libgif                  |
| **WEBP**          | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | :white_check_mark: | libwebp                 |

## Prerequisites
Before building, make sure you have:
- C++20-compliant compiler
- CMake 3.31 or later


### Windows
Visual Studio 2022.


### macOS and iOS
Xcode 15.2 (and command-line tools).


### Linux
Required packages (Ubuntu/Debian):

```bash
sudo apt-get update && sudo apt-get install -y \
    libasound2-dev libjack-jackd2-dev ladspa-sdk libcurl4-openssl-dev libfreetype6-dev \
    libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxi-dev libxinerama-dev \
    libxrandr-dev libxrender-dev libxfixes-dev libxkbcommon-dev \
    libglu1-mesa-dev libegl1-mesa-dev mesa-common-dev zenity
```

On Arch-based distributions (Arch, Artix):

```bash
sudo pacman -S --needed \
    alsa-lib jack ladspa curl freetype2 \
    libx11 libxcomposite libxcursor libxext libxi libxinerama \
    libxrandr libxrender libxfixes libxkbcommon \
    mesa glu zenity
```


### Wasm
Emscripten SDK (at least version 4.0.22).

To use the **WebGPU** backend on Wasm, the Emdawnwebgpu port is required (enabled
by default via the `ENABLE_EMSCRIPTEN_WEBGPU` parameter of `yup_standalone_app`).
No additional setup is needed — Emscripten fetches the port automatically during the build.


### Android
JDK 17, Android SDK, and NDK (at least r27c).


## Installation
Clone the YUP repository:

```bash
git clone https://github.com/kunitoki/yup.git
cd yup
```

## Using just
To ease bootstrapping, the provided `justfile` wraps common CMake workflows (see https://github.com/casey/just for more information):

```bash
❯ just
Available recipes:
    android                                      # generate and open project for Android using Android Studio (macos)
    build PLATFORM=host_platform CONFIG="Debug" TARGET="yup_tests" # build project using cmake
    clean PLATFORM=host_platform                 # clean single platform build artifacts [alias: c]
    cleanall                                     # clean project build artifacts
    default                                      # list available recipes
    emscripten CONFIG="Debug" TARGET="yup_tests" # generate and build project for WASM
    emscripten_serve                             # serve project for WASM
    emscripten_test_debug GTEST_FILTER="*" MODULE=""   # run Debug tests for WASM (MODULE selects a single module, e.g. yup_core)
    emscripten_test_release GTEST_FILTER="*" MODULE="" # run Release tests for WASM (MODULE selects a single module, e.g. yup_core)
    fetch_coverage PR                            # fetch missing coverage lines for a pull request
    ios IOS_PLATFORM="OS64"                      # generate and open project for iOS using Xcode
    ios_simulator IOS_PLATFORM="SIMULATORARM64"  # generate and open project for iOS Simulator macOS using Xcode
    mac PROFILING="OFF"                          # generate and open project in macOS using Xcode
    ninja PROFILING="OFF"                        # generate and open project using Ninja multi config
    python_install                               # install python wheel for yup_python bindings
    python_test *TEST_OPTS                       # run tests for yup_python bindings
    python_uninstall                             # uninstall python wheel for yup_python bindings
    python_wheel                                 # generate python wheel for yup_python bindings
    rive_shaders_update                          # update rive shaders
    rive_update REF="runtime-v0.1.62"            # update rive runtime
    shader_bundler *COMPILE_ARGS                 # compile and invoke shader_bundler tool
    test CONFIG="Debug" GTEST_FILTER="*" MODULE=""     # execute unit tests using cmake and ctest (MODULE selects a single module, e.g. yup_core)
```

The list depends on the host, here macOS. On Linux, `just linux` generates `build/linux`, which `just build` and `just test` then use.


## Preparing the build directory
Create a dedicated build directory:

```bash
mkdir -p build
```


## Configure and Build
Generate the build system files with CMake.


### Windows / Linux / macOS
For a standard desktop build with tests and examples enabled, run:

```bash
cmake -S . -B build -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cmake --build build --config Release --parallel 4
```


### Android
Android will rely on cmake for configuration and gradlew will again call into cmake to build the native part of yup:

```bash
cmake -G "Ninja Multi-Config" -S . -B build -DYUP_TARGET_ANDROID=ON -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cd build/examples/graphics
./gradlew assembleRelease
# ./gradlew assembleDebug
```

The tests are configured directly with the NDK toolchain instead, and built (not run) as shared libraries:

```bash
cmake -G "Ninja Multi-Config" -S . -B build_android_tests -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21 -DANDROID_STL=c++_shared -DANDROID_CPP_FEATURES="rtti exceptions" \
  -DYUP_ANDROID_ASSETS_DIR=build_android_tests/assets -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=OFF
cmake --build build_android_tests --config Release --target yup_tests
```


### iOS
You can either use Ninja or Xcode:

```bash
cmake -G "Ninja Multi-Config" -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/ios.cmake -DPLATFORM=OS64 -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cmake --build build --config Release --parallel 4
```


### Wasm
Use Emscripten’s helper command, after having activated the emsdk (refer to https://emscripten.org/docs/getting_started/downloads.html how to install and activate Emscripten):

```bash
emcmake cmake -G "Ninja Multi-Config" -S . -B build -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cmake --build build --config Release --parallel 4
python3 -m http.server -d build
```

These commands build the project in Release mode. Replace `Release` with `Debug` if you need a debug build.


## Running Tests and Examples
After compilation, you can validate the build and explore YUP’s features:

- Run tests:
Build the `yup_tests` target, which builds one `<module>_tests` runner per tested module, then run them all with `ctest --test-dir <build>/tests -C <config> --output-on-failure` (add `-R yup_core` to run a single module). Building the `yup_tests_run` target does both in one step on every platform and IDE. Set the `GTEST_FILTER` environment variable to filter tests across all runners.

- Build examples:
Compile example targets like `example_app`, `example_console`, or `example_graphics` to see practical implementations.
Pass `--demo NAME` to `example_graphics` to open a demo directly, e.g. `example_graphics --demo "Fluid Simulation"`.


## Running Your First Application
Here is a simple example of creating a basic window using YUP, save this as `main.cpp`:

```cpp
#include <yup_core/yup_core.h>
#include <yup_events/yup_events.h>
#include <yup_graphics/yup_graphics.h>
#include <yup_gui/yup_gui.h>

class MyWindow : public yup::DocumentWindow
{
public:
    MyWindow()
        : yup::DocumentWindow (yup::ComponentNative::Options(), {})
    {
        setTitle ("MyWindow");

        takeFocus();
    }

    void paint (yup::Graphics& g) override
    {
        g.setFillColor (0xffffffff);
        g.fillAll();
    }

    void userTriedToCloseWindow() override
    {
        yup::YUPApplication::getInstance()->systemRequestedQuit();
    }
};

struct MyApplication : yup::YUPApplication
{
    MyApplication() = default;

    const yup::String getApplicationName() override
    {
        return "MyApplication";
    }

    const yup::String getApplicationVersion() override
    {
        return "1.0";
    }

    void initialise (const yup::String& commandLineParameters) override
    {
        window = std::make_unique<MyWindow>();
        window->centreWithSize ({ 1080, 2400 });
        window->setVisible (true);
        window->toFront (true);
    }

    void shutdown() override
    {
        window.reset();
    }

private:
    std::unique_ptr<MyWindow> window;
};

START_YUP_APPLICATION (MyApplication)
```

And add this as `CMakeLists.txt`:

```cmake
cmake_minimum_required (VERSION 3.31)

set (target_name my_app)
set (target_version "0.0.1")
project (${target_name} VERSION ${target_version})

include (FetchContent)

FetchContent_Declare(
  yup
  GIT_REPOSITORY https://github.com/kunitoki/yup.git
  GIT_TAG        main)

set (YUP_BUILD_EXAMPLES OFF)
set (YUP_BUILD_TESTS OFF)
FetchContent_MakeAvailable(yup)

yup_standalone_app (
    TARGET_NAME ${target_name}
    TARGET_VERSION ${target_version}
    TARGET_IDE_GROUP "MyApp"
    TARGET_APP_ID "my.company.${target_name}"
    TARGET_APP_NAMESPACE "my.company"
    TARGET_CXX_STANDARD 20
    INITIAL_MEMORY 268435456
    MODULES
        yup::yup_gui
        yup::yup_gui_theme)

if (NOT YUP_TARGET_ANDROID)
    file (GLOB sources "${CMAKE_CURRENT_LIST_DIR}/*.cpp")
    source_group (TREE ${CMAKE_CURRENT_LIST_DIR}/ FILES ${sources})
    target_sources (${target_name} PRIVATE ${sources})
endif()
```

`MODULES` lists what the application uses, and their dependencies come along. `yup_gui` is the kernel of the toolkit and `yup_gui_theme` gives it the stock look and its fonts: without a theme module the application runs unstyled, and the build warns about it. Add `yup::yup_gui_widgets` for buttons, sliders, text editors, lists and tabs, `yup::yup_gui_code` for the code editor and `yup::yup_gui_dialogs` for dialogs and file choosers, each with its `<module/module.h>` header. See the [module catalog](https://yup.readthedocs.io/en/latest/modules.html).


## Contributing
YUP is looking for collaborators who want to help shape a permissively licensed C++ app, graphics, audio, and plugin framework. Useful contributions include:

- testing examples on real hardware and DAWs;
- improving platform-specific build and packaging paths;
- writing focused examples and tutorials;
- reporting API friction while building real applications;
- contributing DSP, GUI, audio graph, and plugin-hosting fixes.

Open an [issue](https://github.com/kunitoki/yup/issues) or [pull request](https://github.com/kunitoki/yup/pulls) on the [repository](https://github.com/kunitoki/yup).


## License
YUP is distributed under the ISC License, supporting both personal and commercial use, modification, and distribution without restrictions.


## Acknowledgments
YUP continues from the ISC-licensed JUCE7 modules and builds on the work of the JUCE community. The goal is to preserve that permissive foundation while evolving the rendering, audio, plugin, and cross-platform application layers in a direction that remains open for commercial and non-commercial projects.
