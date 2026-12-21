# The YUP CMake API

## System Requirements

- All project types require CMake 3.31 or higher.
- Android and Emscripten targets are not currently supported for audio plugins.

Most system package managers have packages for CMake, but we recommend using the most recent release
from https://cmake.org/download.

## Getting Started

### Using FetchContent

The recommended way to include YUP in your project:

```cmake
cmake_minimum_required (VERSION 3.31)

set (target_name my_plugin)
set (target_version "0.0.1")
project (${target_name} VERSION ${target_version})

include (FetchContent)

FetchContent_Declare (
    yup
    GIT_REPOSITORY https://github.com/kunitoki/yup.git
    GIT_TAG main)

set (YUP_BUILD_EXAMPLES OFF)
set (YUP_BUILD_TESTS OFF)
FetchContent_MakeAvailable (yup)

yup_audio_plugin (
    TARGET_NAME ${target_name}
    TARGET_VERSION ${target_version}
    TARGET_APP_ID "com.mycompany.${target_name}"
    TARGET_APP_NAMESPACE "com.mycompany"
    PLUGIN_CREATE_CLAP ON
    PLUGIN_CREATE_VST3 ON
    MODULES yup::yup_gui yup::yup_gui_theme yup::yup_audio_processors)

file (GLOB sources "${CMAKE_CURRENT_LIST_DIR}/*.cpp")
target_sources (${target_name}_shared PRIVATE ${sources})
```

### Platform-Specific Build Commands

**macOS:**
```bash
cmake -G "Xcode" . -B build
cmake --build build --config Release
```

Xcode builds do not re-run CMake automatically (`CMAKE_SUPPRESS_REGENERATION` is set),
which keeps Xcode from cancelling builds when the project file would be rewritten
mid-build. Re-run `cmake -G "Xcode" . -B build` after editing any `CMakeLists.txt` or
`.cmake` file, otherwise the generated project stays stale.

**Windows:**
```bash
cmake -G "Visual Studio 17 2022" -A x64 . -B build
cmake --build build --config Release
```

**Linux:**
```bash
cmake -G "Ninja Multi-Config" . -B build
cmake --build build --config Release
```

Or with single-config Ninja:

```bash
cmake -G "Ninja" -DCMAKE_BUILD_TYPE=Release . -B build
cmake --build build
```

### Building universal binaries for macOS

```bash
cmake -B build -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
```

---

## CMake Cache Options

These flags can be enabled or disabled to change the behaviour of parts of the YUP build. They
would normally be configured by supplying an option in the form `-DNAME=ON/OFF` to the initial CMake
configuration call, or by calling `set(NAME ON/OFF)` before including YUP via `FetchContent`.

### `YUP_BUILD_EXAMPLES`

Controls whether targets are added for the example projects. OFF by default.

### `YUP_BUILD_TESTS`

Controls whether targets are added for test projects. OFF by default.

### `YUP_TEST_MODULES`

Semicolon-separated list of modules whose tests are built. Empty by default, which builds every module's tests. Each tested module gets its own `<module>_tests` runner, registered with `ctest` as `<module>`, and the `yup_tests` target builds them all. The `yup_tests_run` target builds them and then runs them all through `ctest`. When set, only the listed modules' runners are built, linking just what they need (the shared `yup_tests_runtime` library, plus each module's `optionalDeps` and `testDeps`), e.g. `-DYUP_TEST_MODULES="yup_core;yup_dsp"`.

Setting `GTEST_OUTPUT=xml:<folder>/` (or passing `--gtest_output=xml:<folder>/`) makes each runner write one `<runner>.xml` report covering all its suites. `python3 tools/print_slowest_tests.py <folder>` then lists the slowest tests and suites, as the CI workflows do after every test run.

### `YUP_TEST_LINK_JOBS`

Maximum number of test runners linked at the same time with Ninja generators, to bound the memory used by the links. `2` by default, `0` removes the limit.

### `YUP_HOST_TOOL_JOBS`

Number of sources compiled at the same time when a build compiles a host tool (`yup_shader_bundler`, `yup_yui_tool`), to bound the memory it uses. Empty by default, which takes the logical cores of the machine, lowered to one job for every 3 GiB of its memory. Set a lower number on a machine that runs out of memory, e.g. `-DYUP_HOST_TOOL_JOBS=2`.

### `YUP_TEST_WASM_DEBUG_INFO`

Debug information of the Emscripten Debug test runners, passed as `EMSCRIPTEN_DEBUG_INFO` to `yup_standalone_app`. `NAMES` by default, for fast links with function names in stack traces; set `FULL` to debug the runners with DWARF and source maps in a browser.

### `YUP_ENABLE_EMSCRIPTEN_THREADS`

Builds Emscripten targets with threads and shared memory. ON by default. A page only runs such a build when it is cross-origin isolated, which a page embedded by another one often can't be: the webview of an editor, or an `iframe` on a site that doesn't send the isolation headers. Set it to OFF for an interface that must run there. Timers and rendering then run on the main thread, a `Thread` can't be started, and a target using `yup_audio_devices` is refused while configuring, because audio is played by a worklet running on its own thread.

### `YUP_ENABLE_SDL_<SUBSYSTEM>`

Build SDL with a subsystem YUP does not use itself, for an application calling SDL directly. All OFF by default.

| Option | SDL subsystem | What the application adds |
|---|---|---|
| `YUP_ENABLE_SDL_CAMERA` | Cameras | Apple: `NSCameraUsageDescription` in the `PLIST_ENTRIES`, and the camera entitlement under the hardened runtime. Android: the `CAMERA` permission. |
| `YUP_ENABLE_SDL_JOYSTICK` | Joysticks and gamepads | - |
| `YUP_ENABLE_SDL_HAPTIC` | Force feedback, needs `YUP_ENABLE_SDL_JOYSTICK` | Android: the `VIBRATE` permission. |
| `YUP_ENABLE_SDL_HIDAPI` | HID devices, and the HIDAPI controller drivers of the joystick subsystem (libusb is not used) | iOS: `NSBluetoothAlwaysUsageDescription` in the `PLIST_ENTRIES`, as SDL then links CoreBluetooth. |
| `YUP_ENABLE_SDL_POWER` | Battery state | - |
| `YUP_ENABLE_SDL_SENSOR` | Accelerometers and gyroscopes (Android, iOS, Windows and the web) | - |
| `YUP_ENABLE_SDL_TRAY` | System tray icons (macOS, Windows and Linux) | Linux: GTK 3 and an AppIndicator library, loaded when the tray is created. |

SDL links the system libraries and frameworks of each subsystem, and every target linking SDL gets them: there is nothing to add to a target. The permissions above are not in the Android manifest YUP generates.

YUP starts the video and events subsystems only, so start the others with `SDL_InitSubSystem` (`SDL_INIT_GAMEPAD`, `SDL_INIT_CAMERA`, ...). YUP reads the SDL event queue: get their events with `SDL_AddEventWatch`.

### `YUP_BUILD_BENCHMARKS`

Controls whether targets are added for benchmark projects. OFF by default.

### `YUP_ENABLE_COVERAGE`

Enables code coverage instrumentation. OFF by default.

### `YUP_ENABLE_PLUGINVAL`

Enables pluginval validation as a post-build step for plugin targets. OFF by default.

### `YUP_PLUGINVAL_ARGUMENTS`

Semicolon-separated arguments passed to pluginval before `--validate <plugin>`. Defaults to
`--strictness-level;5;--validate-in-process;--skip-gui-tests`, for example
`-DYUP_PLUGINVAL_ARGUMENTS="--strictness-level;10;--validate-in-process"`.

### `YUP_ENABLE_CLAP_VALIDATOR`

Enables CLAP validator as a post-build step for CLAP plugin targets. OFF by default.

### `YUP_ENABLE_VST3_VALIDATOR`

Enables the SMTG VST3 validator as a post-build step for VST3 targets. OFF by default.

### `YUP_ENABLE_AUVAL_VALIDATOR`

Enables auval validation as a post-build step for AU/AUv3 targets. OFF by default. auval only sees installed components, so AU targets are validated (by auval and pluginval) only when `PLUGIN_COPY_AFTER_BUILD` is enabled, right after the copy.

---

## Functions

### `yup_audio_plugin`

```cmake
yup_audio_plugin(
    [KEY value]...
)
```

Adds a shared code object library target with name `<TARGET_NAME>_shared`, along with extra targets
for each of the specified plugin formats. The modules and the sources added to `<TARGET_NAME>_shared`
are compiled once and linked into every format; each format only compiles its own wrapper. Add your
sources as `PRIVATE`, as `PUBLIC` or `INTERFACE` sources would be compiled again by every format. All arguments are optional unless noted otherwise. Keys
that are not specified will fall back to sensible defaults.

Every format has a target of its own, `<TARGET_NAME>_<format>_plugin`, and builds a plugin named after
`PLUGIN_NAME`: `MyPlugin.vst3`, `MyPlugin.clap`, `MyPlugin.component`. As the formats share that name,
each one is built in a directory of its own: `CLAP`, `AU`, `AUv3`, `AAX` and `LV2` in the binary
directory of the plugin, `VST3` in the one of the whole build.

#### Target Globals

| Key | Type | Default | Description |
|---|---|---|---|
| `TARGET_NAME` | string | *(required)* | Base name for all generated targets. |
| `TARGET_VERSION` | string | *(required)* | Version in `major.minor.patch` format. |
| `TARGET_IDE_GROUP` | string | - | IDE folder group name (e.g. "Examples"). |
| `TARGET_APP_ID` | string | - | Bundle identifier (e.g. `com.mycompany.MyPlugin`). Used as the macOS bundle id. |
| `TARGET_APP_NAMESPACE` | string | - | App namespace (e.g. `com.mycompany`). |
| `TARGET_CXX_STANDARD` | integer | `20` | C++ standard version. |

#### Format Toggles

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_CREATE_CLAP` | ON\|OFF | OFF | Build a CLAP plugin target. |
| `PLUGIN_CREATE_VST3` | ON\|OFF | OFF | Build a VST3 plugin target. |
| `PLUGIN_CREATE_AU` | ON\|OFF | OFF | Build an AUv2 plugin target (macOS only). |
| `PLUGIN_CREATE_AUv3` | ON\|OFF | OFF | Build an AUv3 plugin target (macOS only). |
| `PLUGIN_CREATE_AAX` | ON\|OFF | OFF | Build an AAX plugin target. Requires AAX SDK. |
| `PLUGIN_CREATE_LV2` | ON\|OFF | OFF | Build an LV2 plugin target (in progress). |
| `PLUGIN_CREATE_STANDALONE` | ON\|OFF | OFF | Build a standalone executable. |

At least one format must be enabled, otherwise configuration fails with an error.

#### Plugin Metadata

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_ID` | string | - | Globally-unique plugin identifier (e.g. `com.mycompany.MyPlugin`). |
| `PLUGIN_NAME` | string | `<TARGET_NAME>` | Display name shown in DAWs, and the name of the built plugins (`<PLUGIN_NAME>.vst3`, `<PLUGIN_NAME>.clap`, ...). |
| `PLUGIN_VENDOR` | string | - | Vendor/company name. |
| `PLUGIN_EMAIL` | string | - | Contact email address. |
| `PLUGIN_VERSION` | string | `1` | Plugin version string. |
| `PLUGIN_DESCRIPTION` | string | - | Short description of the plugin. |
| `PLUGIN_URL` | string | - | Website URL for the plugin. |
| `PLUGIN_IS_SYNTH` | ON\|OFF | OFF | Whether the plugin is a synthesizer (affects format-specific defaults). |
| `PLUGIN_IS_MONO` | ON\|OFF | OFF | Whether the plugin is mono (affects CLAP feature defaults). |
| `PLUGIN_COPYRIGHT` | string | - | Copyright string added to Info.plist on macOS. |

#### AU-Specific

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_AU_SUBTYPE` | 4-char | `Dflt` | AudioUnit subtype code. Must be exactly 4 characters. |
| `PLUGIN_AU_MANUFACTURER` | 4-char | `Yup!` | AudioUnit manufacturer code. Must be exactly 4 characters. |
| `PLUGIN_AU_SANDBOX_SAFE` | ON\|OFF | OFF (AUv2), ON (AUv3) | Sets `sandboxSafe` in the AU Info.plist. Sandboxed hosts (App Store hosts, GarageBand, Logic) load sandbox-safe AUv2 plugins in-process, so only turn it ON for AUv2 when the plugin is signed with a real identity and never touches unsandboxed resources; otherwise they load it out-of-process. |

#### AAX-Specific

**Required** when `PLUGIN_CREATE_AAX` is ON. If not provided, configuration fails with a fatal error.

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_AAX_MANUFACTURER_ID` | 4-char | *(required)* | AAX manufacturer ID (e.g. `YUPP`). |
| `PLUGIN_AAX_PRODUCT_ID` | 4-char | *(required)* | AAX product ID (e.g. `YpSy`). |
| `PLUGIN_AAX_PLUGIN_ID_NATIVE` | 4-char | *(required)* | AAX native plugin ID (e.g. `YpSN`). |
| `PLUGIN_AAX_PLUGIN_ID_AUDIOSUITE` | 4-char | *(required)* | AAX AudioSuite plugin ID (e.g. `YpSA`). |
| `PLUGIN_AAX_CATEGORY` | string | *(auto)* | AAX plugin category (e.g. `AAX_ePlugInCategory_Example`). If omitted, auto-derived from `PLUGIN_IS_SYNTH`. |
| `PLUGIN_AAX_PAGE_TABLE_FILE` | path | - | Path to an AAX page table resource file. |

#### CLAP-Specific

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_CLAP_FEATURES` | list | *(auto)* | Space-separated list of CLAP plugin features. If omitted, auto-derived from `IS_SYNTH` and `IS_MONO`. |

Supported feature names are the standard features of `clap/plugin-features.h`, each one the value
of its `CLAP_PLUGIN_FEATURE_*` constant (`audio-effect` is `CLAP_PLUGIN_FEATURE_AUDIO_EFFECT`).
Any other name is skipped with a warning while configuring.

| Group | Values |
|---|---|
| Category | `instrument`, `audio-effect`, `note-effect`, `note-detector`, `analyzer` |
| Sub-category | `synthesizer`, `sampler`, `drum`, `drum-machine`, `filter`, `phaser`, `equalizer`, `de-esser`, `phase-vocoder`, `granular`, `frequency-shifter`, `pitch-shifter`, `distortion`, `transient-shaper`, `compressor`, `expander`, `gate`, `limiter`, `flanger`, `chorus`, `delay`, `reverb`, `tremolo`, `glitch`, `utility`, `pitch-correction`, `restoration`, `multi-effects`, `mixing`, `mastering` |
| Audio capabilities | `mono`, `stereo`, `surround`, `ambisonic` |

#### VST3-Specific

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_VST3_CATEGORIES` | list | *(auto)* | Space-separated list of VST3 subcategories. Pipe-joined at compile time. If omitted, auto-derived from `IS_SYNTH` (`Instrument|Synth` vs `Fx`). |
| `PLUGIN_VST3_AUTO_MANIFEST` | ON\|OFF | ON | Generate `moduleinfo.json` as a post-build step. Set OFF if the plugin needs custom post-processing before it can be loaded. |

Common VST3 categories: `Fx`, `Instrument`, `Analyzer`, `Delay`, `Distortion`, `Drum`, `Dynamics`, `EQ`, `Filter`, `Generator`, `Mastering`, `Modulation`, `Reverb`, `Sampler`, `Spatial`, `Stereo`, `Surround`, `Synth`, `Tools`.

Multiple categories are pipe-joined automatically. Example: `PLUGIN_VST3_CATEGORIES Fx Stereo` produces `"Fx|Stereo"`.

#### Standalone-Specific

| Key | Type | Default | Description |
|---|---|---|---|
| `MICROPHONE_USAGE` | string | `<app name> needs access to your audio inputs.` | Apple only: the reason shown when macOS or iOS asks the user to let the standalone record from an audio input, the `NSMicrophoneUsageDescription` of its `Info.plist`. |
| `TARGET_APP_CATEGORY` | string | `public.app-category.music` | Apple only: the category Finder and the App Store file the standalone under, the `LSApplicationCategoryType` of its `Info.plist`. |

#### Codesigning & Entitlements

All codesigning options are macOS-only and have no effect on other platforms.

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_CODESIGN_IDENTITY` | string | `-` | Codesigning identity. Default `-` means ad-hoc signing. Set to `"Developer ID Application: ..."` for distribution. |
| `PLUGIN_CODESIGN_TEAM` | string | - | 10-character Apple Developer Team ID. When set, configures `DEVELOPMENT_TEAM` Xcode attribute. |
| `PLUGIN_APPLE_ENTITLEMENTS` | path | *(built-in)* | Path to a custom entitlements plist file. If omitted, the built-in AUv3 entitlements are used for AUv3 targets; other formats have no entitlements by default. |
| `PLUGIN_HARDENED_RUNTIME` | ON\|OFF | OFF | Enable macOS hardened runtime (required for notarization). Adds `--options runtime` to codesign. |
| `PLUGIN_HARDENED_RUNTIME_OPTIONS` | list | - | Space-separated list of entitlement keys to add to the entitlements plist when hardened runtime is enabled (e.g. `com.apple.security.device.audio-input`). |

#### Copy & Install

| Key | Type | Default | Description |
|---|---|---|---|
| `PLUGIN_COPY_AFTER_BUILD` | ON\|OFF | ON | Automatically copy/symlink the built plugin to the system plugin directory after building. |

#### Icons

| Key | Type | Default | Description |
|---|---|---|---|
| `TARGET_ICON` | path | *(built-in)* | Path to the icon image of the plugin (PNG). The standalone application takes it, with the files beside it (see `yup_standalone_app`). On Windows the `<name>.ico` beside it is also the folder icon of the VST3 bundle, which otherwise has the one of the VST3 SDK. |

#### Custom Plist Injection

| Key | Type | Default | Description |
|---|---|---|---|
| `PLIST_ENTRIES` | list | - | Apple only: `key value` pairs merged into the `Info.plist` of the standalone and of each plugin bundle, written as for `yup_standalone_app`. |

#### Dependencies

| Key | Type | Default | Description |
|---|---|---|---|
| `MODULES` | list | *(required)* | YUP module dependencies (e.g. `yup::yup_gui yup::yup_gui_theme yup::yup_audio_processors`). A target linking `yup_gui` lists one [theme provider](../ui/component-styling.md#theme-providers): none is a warning, two an error. |
| `DEFINITIONS` | list | - | Additional compile definitions applied to all format targets. |
| `COMPILE_OPTIONS` | list | - | Additional compile options applied to all format targets. |
| `LINK_OPTIONS` | list | - | Additional linker options applied to all format targets. |
| `ADDITIONAL_LIBRARIES` | list | - | Extra libraries to link into all format targets (in addition to `MODULES`). |
| `PRECOMPILE_HEADERS` | list | - | Headers to precompile for the plugin's C++ sources, see [Precompiled headers](#precompiled-headers). |

---

### `yup_standalone_app`

```cmake
yup_standalone_app(
    [KEY value]...
)
```

Creates a standalone executable application. Used internally by `PLUGIN_CREATE_STANDALONE` but can
also be used independently for non-plugin GUI applications.

#### Arguments

| Key | Type | Default | Description |
|---|---|---|---|
| `TARGET_NAME` | string | *(required)* | Target name for the executable. |
| `TARGET_PRODUCT_NAME` | string | `<TARGET_NAME>` | Name of the built application: the executable, the `.app` bundle and the name macOS shows in the menu bar, and the `.html` page on Emscripten. Android and `TARGET_WHEEL` builds keep `<TARGET_NAME>`. |
| `TARGET_VERSION` | string | *(required)* | Version in `major.minor.patch` format. |
| `TARGET_CONSOLE` | ON\|OFF | OFF | Build a console app (no windowing/SDL, no macOS bundle). |
| `TARGET_IDE_GROUP` | string | - | IDE folder group name. |
| `TARGET_APP_NAMESPACE` | string | - | App namespace; the bundle id is `<namespace>.<TARGET_NAME>`. |
| `TARGET_CXX_STANDARD` | integer | `20` | C++ standard version. |
| `TARGET_ICON` | path | *(built-in)* | Path to an application icon image (PNG). Files beside it with the same name are picked up too: `<name>.ico` becomes the Windows executable icon, and `<name>-foreground.png` with `<name>-background.png` (432 x 432, the foreground within the middle 288) make an Android adaptive icon, themed from Android 13. |
| `TARGET_ICON_COMPOSER` | path | *(built-in when `TARGET_ICON` is not set)* | Apple only: an Icon Composer `.icon` bundle, the layered Liquid Glass icon of macOS and iOS 26. Needs Xcode 26; it is compiled into the app as `Assets.car`, while `TARGET_ICON` stays the icon on older systems. A `CUSTOM_PLIST` must set `CFBundleIconName` to `AppIcon`. |
| `TARGET_WHEEL` | ON\|OFF | OFF | Build as a loadable module (e.g. a Python wheel) instead of an executable. |
| `TARGET_STATIC_LIBRARY` | ON\|OFF | OFF | Build the `MODULES` once into a static library instead of an executable. Apps listing it in their `MODULES` link it and get the same compile settings, without compiling the modules again. |
| `DEFINITIONS` | list | - | Additional compile definitions. |
| `COMPILE_OPTIONS` | list | - | Additional compile options. |
| `MODULES` | list | - | YUP and thirdparty module dependencies, with or without the `yup::` prefix (e.g. `yup::yup_gui yup::yup_gui_theme yup::libpng`). A target linking `yup_gui` lists one [theme provider](../ui/component-styling.md#theme-providers): none is a warning, two an error. |
| `SOURCES` | list | - | Additional source files. |
| `PRECOMPILE_HEADERS` | list | - | Headers to precompile for the target's C++ sources, see [Precompiled headers](#precompiled-headers). |
| `LINK_OPTIONS` | list | - | Additional linker options. |
| `BUNDLE_RESOURCES` | list | - | Files to bundle for runtime access via `File::getSpecialLocation (File::bundleDirectory)`, as `"local/path@relative/dest"` pairs. See `yup_add_bundled_resources()` below. |

```{note}
`yup_standalone_app` derives the macOS/app bundle identifier from
`TARGET_APP_NAMESPACE` (as `<namespace>.<TARGET_NAME>`). Unlike `yup_audio_plugin`
it has **no** `TARGET_APP_ID` argument.
```

#### Precompiled headers

A source including `<yup_gui/yup_gui.h>` spends most of its compile time parsing it. With
`PRECOMPILE_HEADERS` the listed headers are parsed once for the C++ sources of the target, which
pays off from a handful of sources on and when editing one of them:

```cmake
yup_standalone_app (
    TARGET_NAME my_app
    TARGET_VERSION "1.0.0"
    PRECOMPILE_HEADERS
        <yup_gui/yup_gui.h>
    MODULES
        yup::yup_gui
        yup::yup_gui_theme)
```

List them in angle brackets or as absolute paths, and prefer the headers that rarely change:
every source is recompiled when one of them does. The precompiled header takes about 100 MB for
each build configuration. The YUP and thirdparty modules compiled into the target never use it, and
setting [`CMAKE_DISABLE_PRECOMPILE_HEADERS`](https://cmake.org/cmake/help/latest/variable/CMAKE_DISABLE_PRECOMPILE_HEADERS.html)
turns it off, for example on a build server using a compiler cache.

##### Emscripten / WebAssembly

These arguments only affect the Emscripten build and are ignored elsewhere. Release builds are linked without the Emscripten runtime assertions and stack overflow checks (`-sASSERTIONS=1 -sSTACK_OVERFLOW_CHECK=2`), which the other configurations keep.

| Key | Type | Default | Description |
|---|---|---|---|
| `INITIAL_MEMORY` | integer | `65536000` | Initial WASM heap size in bytes (`-sINITIAL_MEMORY`). |
| `MAXIMUM_MEMORY` | integer | *(unset)* | Maximum WASM heap size in bytes (`-sMAXIMUM_MEMORY`). Only applied when set; use with `ALLOW_MEMORY_GROWTH` to cap unbounded growth. |
| `PTHREAD_POOL_SIZE` | integer | `8` | Size of the pthread pool (`-sPTHREAD_POOL_SIZE`). Unused without `YUP_ENABLE_EMSCRIPTEN_THREADS`. |
| `STACK_SIZE` | integer | `2097152` | Stack size in bytes (`-sSTACK_SIZE`). |
| `EMSCRIPTEN_DEBUG_INFO` | FULL\|NAMES | `FULL` | Debug information of Debug links. `FULL` keeps DWARF and writes a source map (`-gsource-map -g`), `NAMES` keeps only function names (`-g2`) for much faster links, still enough for readable stack traces. |
| `CUSTOM_SHELL` | path | *(built-in)* | Custom Emscripten shell HTML (`--shell-file`). |
| `PRELOAD_FILES` | list | - | Files to preload into the virtual filesystem (`--preload-file`), e.g. `"local/path@/vfs/path"`. |
| `ENABLE_EMSCRIPTEN_WEBGPU` | boolean | `ON` | Enable the native WebGPU rendering backend via the Emdawnwebgpu port (`--use-port=emdawnwebgpu`). Per-target parameter on `yup_standalone_app`. Requires Emscripten 4.0.22+. A WebGPU build also holds the WebGL2 renderer and falls back to it in a browser without WebGPU; WebGL2 antialiases with 4x MSAA, so text and thin edges look rougher on displays with a device pixel ratio of 1. Set `OFF` to build for WebGL2 alone, which makes for a smaller download. |
| `ENABLE_EMSCRIPTEN_GL_DEBUGGING` | boolean | `OFF` | Enable OpenGL debugging assertions (`-sGL_ASSERTIONS=1 -sGL_DEBUG=1`). Per-target parameter on `yup_standalone_app`. |

##### Apple

| Key | Type | Default | Description |
|---|---|---|---|
| `CUSTOM_PLIST` | path | *(built-in)* | Custom `Info.plist` template for the app bundle. |
| `MICROPHONE_USAGE` | string | `<TARGET_PRODUCT_NAME> needs access to your audio inputs.` | The reason shown when macOS or iOS asks the user to let the app record from an audio input, the `NSMicrophoneUsageDescription` of the built-in `Info.plist`. A `CUSTOM_PLIST` sets the key itself. |
| `TARGET_APP_CATEGORY` | string | `public.app-category.developer-tools` | The category Finder and the App Store file the app under, the `LSApplicationCategoryType` of the built-in `Info.plist` (one of Apple's [category identifiers](https://developer.apple.com/documentation/bundleresources/information-property-list/lsapplicationcategorytype), e.g. `public.app-category.music`). A `CUSTOM_PLIST` sets the key itself. |
| `PLIST_ENTRIES` | list | - | `key value` pairs merged into the built-in `Info.plist`: new keys are added, the ones it has are replaced. A value is a string, or plist XML when it starts with `<`, and a key may be a key path into a dictionary (`Parent.Child`). A `CUSTOM_PLIST` sets its keys itself. |

```cmake
yup_standalone_app (
    TARGET_NAME my_app
    TARGET_VERSION "1.0.0"
    PLIST_ENTRIES
        NSLocalNetworkUsageDescription "MyApp finds other devices on your network."
        NSSupportsSuddenTermination "<true/>"
        NSBonjourServices "<array><string>_myapp._tcp</string></array>"
    MODULES
        yup::yup_gui
        yup::yup_gui_theme)
```

---

### `yup_add_bundled_resources`

```cmake
yup_add_bundled_resources(<target_name>
    RESOURCES <path>@<relative-dest>...)
```

Bundles arbitrary files next to a target so they are read back at runtime through the normal
`File`/`FileInputStream` API - via `File::getSpecialLocation (File::bundleDirectory)` - rather
than compiled into the binary. Unlike `yup_add_embedded_binary_resources`, this does real file
I/O at runtime (backed by `AAssetManager` on Android, with no first-run copy to disk), so bundled
files stay read-only and are best suited to large or user-replaceable assets rather than tiny
config blobs.

Each entry is a `<source-path>@<relative-dest>` pair, using the same convention as the
`PRELOAD_FILES` argument above. `relative-dest` is the path `getSpecialLocation
(File::bundleDirectory).getChildFile (relative-dest)` must be given to find the file again, and
it may rename the file relative to its source name.

#### Arguments

| Key | Type | Default | Description |
|---|---|---|---|
| `<target_name>` | string | *(required)* | Target to bundle the resources with (first positional argument). |
| `RESOURCES` | list | *(required)* | `<source-path>@<relative-dest>` pairs. |

#### Platform behavior

| Platform | Effect |
|---|---|
| macOS | `MACOSX_PACKAGE_LOCATION` is set to `Resources/<relative-dest-dir>`, so the file lands in the app/plugin bundle's `Contents/Resources` folder, preserving the destination's subdirectory structure. |
| iOS | `MACOSX_PACKAGE_LOCATION` is set to `<relative-dest-dir>` (no `Resources/` prefix) - iOS app bundles are flat and `[NSBundle resourcePath]` resolves to the bundle root itself, not a `Resources` subfolder. |
| Android | Copied at build time by the native build into `YUP_ANDROID_ASSETS_DIR/<relative-dest>`. The generated Gradle project sets it to `app/build/generated/yup/assets`, adds it to the APK assets and merges them after the native build. Building outside Gradle fails at configure time. FLAC and AIFF files stay uncompressed in the APK, so seeking in them stays fast. |
| Emscripten | Bridged to `--preload-file=<source>@<relative-dest>`, the same mechanism `PRELOAD_FILES` uses. A changed file relinks the target. |
| Other desktop platforms | Not copied - `bundleDirectory` there is the directory next to the executable, and desktop code typically reads assets straight from the source tree instead. Generated files are still built with the target. |

A source can be the output of a custom command (for example a shader bundle from
`yup_add_shader_bundle`), declared in the same directory as the target: it is built before the
target, and rebuilt when its inputs change, with no reconfigure. On Apple platforms a file whose
destination name differs from its source name is copied under a new name at build time. Directory
sources are expanded when configuring, so they must already exist in the source tree.

Normally called through `yup_standalone_app`'s `BUNDLE_RESOURCES` argument rather than directly;
call it directly only when bundling resources with a target `yup_standalone_app` doesn't own.

#### Example

```cmake
yup_standalone_app(
    # ...
    BUNDLE_RESOURCES
        "${CMAKE_CURRENT_LIST_DIR}/data/config.json@data/config.json"
        "${CMAKE_CURRENT_LIST_DIR}/data/logo.png@images/logo.png")
```

```cpp
auto config = yup::File::getSpecialLocation (yup::File::bundleDirectory).getChildFile ("data/config.json");
auto stream = config.createInputStream();
```

---

### `yup_add_embedded_binary_resources`

For files and folders owned by a module, the [module declaration](module-format.md)
also supports `bundledResources`. It generates a header-only table of paths
and bytes, without a separate library or manually assigned symbol names.

```cmake
yup_add_embedded_binary_resources(<library_name>
    OUT_DIR        <subdir>
    HEADER         <header_file_name>
    [NAMESPACE     <namespace>]
    RESOURCE_NAMES <symbol>...
    [RESOURCES     <path>...]
    [INCLUDES      <path>...])
```

Embeds one or more arbitrary binary files directly into the executable, with no
runtime file I/O. It generates C++ source at configure time and produces a
linkable `OBJECT` library that exposes each resource as a byte array. This is
the portable way to ship assets - images, fonts, `.riv`/`.lottie` files, shader
bundles, config blobs - including on platforms without a conventional
filesystem (Android, WebAssembly).

For each entry, a matching pair of symbols is emitted into the given namespace:

```cpp
extern const uint8_t     <RESOURCE_NAME>_data[];
extern const std::size_t <RESOURCE_NAME>_size;
```

#### Arguments

| Key | Type | Default | Description |
|---|---|---|---|
| `<library_name>` | string | *(required)* | Name of the generated `OBJECT` library target (first positional argument). |
| `OUT_DIR` | string | *(required)* | Subdirectory under the build tree where the generated `.cpp`/`.inc`/header are written. |
| `HEADER` | string | *(required)* | File name of the generated header declaring the symbols. |
| `NAMESPACE` | string | - | C++ namespace wrapping the declarations. Omit for the global namespace. |
| `RESOURCE_NAMES` | list | *(required)* | Symbol base names, one per resource: those of the `RESOURCES` first, then those of the `INCLUDES`. |
| `RESOURCES` | list | *(required without `INCLUDES`)* | Source file paths to embed when configuring. Paired positionally with `RESOURCE_NAMES`. |
| `INCLUDES` | list | - | Byte array initializers (`.inc`) generated at build time by a custom command in the same directory, as `yup_shader_bundler --output-inc` writes them. The library is built after them. It can be combined with `RESOURCES`. |

`RESOURCE_NAMES` and the files are parallel lists: the *n*-th name is bound to
the *n*-th file, the `RESOURCES` counting first and the `INCLUDES` after them.
Configuring fails when there are more or fewer names than files.
The library is regenerated only when a resource's bytes change, so incremental
builds stay fast. The target is placed in the `EmbeddedResources` IDE folder.

#### Example

```cmake
yup_add_embedded_binary_resources(
    "${target_name}_binary_data"
    OUT_DIR BinaryData
    HEADER  BinaryData.h
    NAMESPACE MyApp
    RESOURCE_NAMES
        Settings
        Logo
    RESOURCES
        "resources/config/settings.json"
        "resources/images/logo.png")

# Link the object library into your target.
yup_standalone_app(
    # ...
    MODULES
        yup::yup_gui
        yup::yup_gui_theme
        libpng
        "${target_name}_binary_data")   # << add the resources library
```

Consume the bytes at runtime through the generated header:

```cpp
#include <BinaryData.h>

yup::MemoryInputStream stream (MyApp::Settings_data, MyApp::Settings_size, false);

auto result = yup::Image::loadFromData (
    yup::Span<const uint8_t> (MyApp::Logo_data, MyApp::Logo_size));
```

```{tip}
To compile and embed GPU shaders offline, use the higher-level
`yup_add_shader_bundle()` helper, which builds a `.ysl` bundle at build time
and embeds it through this function. See
[Offline shader compilation](../graphics/rhi/offline-shaders.md).
```

---

### `yup_add_yui_resources`

```cmake
yup_add_yui_resources(<library_name>
    [BASE_DIR         <dir>]
    [NAMESPACE        <namespace>]
    [PRECOMPILE]
    [VERIFY [VERIFY_MODELS <file>]]
    FILES             <path>...
    [ASSETS           <path>...]
    [SHADERS          <path>...]
    [MATERIAL_SHADERS <path>...])
```

Embeds `.yui` files and the files they read through
`yup_add_embedded_binary_resources`, for `YuiLoader::loadResource`. Besides the
byte arrays, it generates a `<library_name>.h` header declaring a function that
finds a file by the `/` normalized path a document writes, in an `import` or in
a property naming a file, relative to `BASE_DIR` (every file must reside inside
`BASE_DIR`):

```cpp
namespace <namespace>
{
const uint8_t* <c_identifier>_find (const char* path, std::size_t& size);
}
```

`<c_identifier>` is `string(MAKE_C_IDENTIFIER)` applied to `<library_name>`, so
target names containing `-` remain valid C++. It returns `nullptr` for an
unknown path. Targets produced by `yup_add_yui_resources` can be passed in
`MODULES` of both `yup_standalone_app` and `yup_audio_plugin`.

What each argument embeds, and under which path the function finds it:

| Argument | Embeds | Found as |
|---|---|---|
| `FILES` | The `.yui` files, at build time. | `ui.yui`, `parts/style.yui` |
| `ASSETS` | The files a document reads besides its texts, as they are: models, textures, compiled shader bundles. At build time. | `models/knob.glb` |
| `SHADERS` | The GLSL fragment stages that `shader` blocks name with `fragment`. Each is compiled at build time by `yup_shader_bundler`, behind the vertex stage of `GpuImageShader`. | `fx/crt.frag.ysl` |
| `MATERIAL_SHADERS` | The GLSL materials that `shader` blocks name with `material`. Each is compiled at build time inside the material template of `yup_renderer`, once for each tier of the renderer. | `fx/hologram.glsl.raster.ysl`, `fx/hologram.glsl.full.ysl` |

- List every dependency: an imported `.yui` has to be in `FILES`, and a model or
  a texture a document names in `ASSETS`.
- The GLSL of a shader is not embedded. A document keeps naming the source and
  reads the compiled bundle first, so the application needs no shader
  transpiler. A shader that does not compile fails the build, with the message
  of the compiler.
- Shaders are compiled with the defaults of the tool: GLSL 450, every target
  language. A shader therefore stays within the GLSL the
  [WebGPU target](../graphics/rhi/wgsl-shaders.md) takes.
- A material is one file, which can include the shader library of the renderer
  (`lib/...`).
- Nothing is embedded when configuring: editing a file, an asset or a shader
  only builds what depends on it again. Adding or removing a file is what
  configures the project again.
- Every file is listed once, and two files can't differ by the case of their
  names alone: the file systems of macOS and Windows do not tell them apart.
- Embed a model as a `.glb`: the buffers and the images a `.gltf` keeps in
  other files are not read from embedded resources.

With `PRECOMPILE`, the host `yup_yui_tool` parses each entry in `FILES` and
merges its imports at build time. The generated finder returns a versioned
binary `DataTree` instead of text under the same `.yui` path. `YuiLoader`
and `PageSlot` recognize it automatically. Models, assets and shaders are
unchanged. A missing import or syntax error fails the build. Changing any
listed `.yui` regenerates the trees, and shared imports can appear in more
than one tree. Keep text for source locations or editing individual imports.

With `VERIFY`, the `FILES` are checked with
[`yup_yui_tool verify`](../ui/yui/tooling.md#checking-while-building) when the
library is built, and an invalid file fails the build with its errors, so a
broken interface never reaches a release build. The tool loads them as the
library serves them: it finds the files the call lists and no other, so a file
a document reads that is not listed fails the build, and it compiles the
shaders they name from their sources, so one that does not compile fails as
well. All are checked again when a listed file or a models file changed, and
not otherwise. The tool is built for the host into the build tree by the first
build that needs it. It links `yup_gui_markup`, `yup_renderer`, `yup_audio_gui`
and the shader transpiler, so that first build takes as long as building them.
For bindings such as `value <=> params.cutoff`, generate a
[models file](../ui/yui/tooling.md#models) with
`yup_yui_tool init-models ui/main.yui [--format json|yaml]`. Verification
tracks the selected file as a dependency.

#### Arguments

| Key | Type | Default | Description |
|---|---|---|---|
| `<library_name>` | string | *(required)* | Name of the generated `OBJECT` library target, also used for the header and function names. |
| `BASE_DIR` | path | current source dir | Folder the lookup paths are relative to. |
| `NAMESPACE` | string | `yup` | C++ namespace wrapping the function. |
| `PRECOMPILE` | flag | off | Embed parsed binary trees instead of source text. Independent of `VERIFY`. |
| `VERIFY` | flag | off | Check the `FILES` when building, loaded as the library serves them, failing on errors. |
| `VERIFY_MODELS` | path | *(none)* | With `VERIFY`, use this JSON or YAML `models` tree for all files. Otherwise each document uses its sibling `<name>.models.json` or `<name>.models.yaml`, if present. Having both without an explicit selection is an error. |
| `FILES` | list | *(required)* | The `.yui` files, relative to the current source dir or absolute. |
| `ASSETS` | list | - | Files embedded as they are: models, textures, compiled bundles, anything a document reads. |
| `SHADERS` | list | - | GLSL 450 fragment stages, the files `shader Name { fragment: "P"; }` names. Embedded as `P.ysl`. |
| `MATERIAL_SHADERS` | list | - | GLSL materials, the files `shader Name { material: "P"; }` names. Embedded as `P.raster.ysl` and `P.full.ysl`. |

#### Example

```cmake
yup_add_yui_resources (MyAppUi
    BASE_DIR "${CMAKE_CURRENT_LIST_DIR}/ui"
    VERIFY
    FILES
        ui/ui.yui
        ui/parts/style.yui
    ASSETS
        ui/models/knob.glb
        ui/textures/wood.png
    SHADERS
        ui/fx/crt.frag
    MATERIAL_SHADERS
        ui/fx/hologram.glsl)

yup_standalone_app (
    # ...
    MODULES yup::yup_gui_markup yup::yup_renderer MyAppUi)
```

```cpp
#include <MyAppUi.h>

yup::YuiLoader loader (document);
loader.loadResource ("ui.yui", yup::MyAppUi_find); // imports "parts/style.yui", reads "fx/crt.frag.ysl"
```

```{tip}
A shader that needs other options of the bundler is built with
`yup_add_shader_bundle()` and listed in `ASSETS` under the name the document
asks for, such as `fx/crt.frag.ysl`. See
[Offline shader compilation](../graphics/rhi/offline-shaders.md).
```

See [Hot reloading `.yui` files](../ui/yui/hot-reload.md),
[Shaders](../ui/yui/shaders.md#loading-and-shipping) and
[3D scenes](../ui/yui/scenes.md#assets-and-hot-reload).

---

### `yup_add_cmajor_patch`

```cmake
yup_add_cmajor_patch(<library_name>
    PATCH                  <file.cmajorpatch>
    [MAX_FRAMES_PER_BLOCK  <frames>])
```

Generates the C++ class of a [Cmajor patch](../audio/cmajor.md) with
`cmaj generate --target=cpp`, for `yup::CmajorProgram::fromGenerated`. Link
`<library_name>` and include `<patch>.h`, named after the patch file: it defines
a class named after the main processor of the patch, in the global namespace.

#### Arguments

| Argument | Meaning |
|----------|---------|
| `PATCH` | The manifest of the patch. |
| `MAX_FRAMES_PER_BLOCK` | The most frames the class renders at once, 512 by default. Longer blocks are rendered in several times. |

#### When it runs

The class is generated when building, and nothing is read from the patch when
configuring. Editing the manifest, a source or a file the patch loads generates
it again and builds what includes it, without CMake running again: the files
are tracked through a dependency file written with the class, so a source
added to the manifest is followed too.

#### The cmaj tool

| Host | Where `cmaj` comes from |
|------|-------------------------|
| macOS, Linux (x64, arm64) | The pinned Cmajor release, downloaded into the build tree by the first build needing it. On Linux it needs the WebKitGTK 4.0 runtime (`libwebkit2gtk-4.0-37`). |
| Windows (x64, arm64) | The package of the Cmajor VS Code extension at the same pinned version, downloaded the same way: the Cmajor release is an installer there. |

`YUP_CMAJOR_TOOL` is a cache variable holding the path of a `cmaj` executable to
use instead, on any host.

#### Example

```cmake
yup_add_cmajor_patch (my_synth_patch PATCH "patch/MySynth.cmajorpatch")

target_link_libraries (my_synth_shared PRIVATE my_synth_patch)
```

```cpp
#include "MySynth.h"

auto program = yup::CmajorProgram::fromGenerated<MySynth>();
```

---

### `yup_add_ydsp_patch`

```cmake
yup_add_ydsp_patch(<library_name>
    PATCH        <file.ydsp | file.ydsp-project>
    [CLASS_NAME  <name>]
    [MAIN        <name>]
    [C11_TARGET  portable|avx2]
    [OPTIONS     <option>...])
```

Compiles a [YDSP patch](../audio/ydsp/generated-c.md) into the application, for
`yup::YdspPatch::fromGenerated`. Link `<library_name>` and include
`<CLASS_NAME>.h`: it defines the class of that name, in the global namespace.
The library holds the kernels of the patch, generated as C by
`yup_dsp_compiler generate` and compiled on their own as
`<library_name>_kernels`. Their objects reach whatever is linked in the end,
also when `<library_name>` is linked into a static library or into the shared
core of a plugin.

#### Arguments

| Argument | Meaning |
|----------|---------|
| `PATCH` | The patch, or the manifest of a project. |
| `CLASS_NAME` | The name of the class and of the generated files, the name of the patch file by default. A C identifier, unique among the patches of the build: the kernels are functions named after it. |
| `MAIN` | Of a project: the processor or graph to run, in the place of its `main`. |
| `C11_TARGET` | `portable` (default) or `avx2`. The latter adds `-mavx2` or `/arch:AVX2` only to the generated C kernels. Use only for x86-64 deployment CPUs with AVX2. |
| `OPTIONS` | Options of [`yup_dsp_compiler generate`](../audio/ydsp/command-line.md#generated-c): `--no-fast-math`, `--trace`, `--no-line-directives`. |

#### When it runs

The files are generated when building, and nothing is read from the patch when
configuring. Editing the patch, a source of its project or a file one of them
imports generates them again and builds what includes the class, without CMake
running again: the files are tracked through a dependency file the compiler
writes.

`yup_dsp_compiler` is built for the host by the first build needing it, into
the build tree, also when the project is built for another platform.

#### How the kernels are compiled

The same way in every configuration, whatever the flags of the application:

- optimised, with debug information. `#line` directives map them to the
  statements of the patch, so a debugger steps through the `.ydsp` source;
- with the arithmetic the compiler wrote: no contraction, no fast math and no
  folding of the C library;
- with hidden visibility, so the patches of two plugins never meet in a host.

Loops calling a transcendental run four lanes at a time through `sleef_library`
on the platforms `yup_dsp_jit` links it for, and a sample at a time on
WebAssembly and iOS.

#### Example

```cmake
yup_add_ydsp_patch (my_synth_patch PATCH "patch/MySynth.ydsp")

target_link_libraries (my_synth_shared PRIVATE my_synth_patch)
```

```cpp
#include "MySynth.h"

auto patch = yup::YdspPatch::fromGenerated<MySynth>();
```

---

### `yup_add_ydsp_bundle`

```cmake
yup_add_ydsp_bundle(<library_name>
    SOURCE          <file.ydsp | file.ydsp-project>
    [TARGETS        <os>-<arch>...]
    [OUTPUT_NAME    <name>]
    [RESOURCE_NAME  <symbol>]
    [NAMESPACE      <namespace>]
    [OPTIONS        <option>...])
```

Compiles a YDSP source or project into a
[bundle](../audio/ydsp/bundle-format.md) and embeds it, for
`yup::YdspBundle::loadFromData`. Link `<library_name>` and include
`<OUTPUT_NAME>.h`, which declares `<RESOURCE_NAME>_data` and
`<RESOURCE_NAME>_size`.

#### Arguments

| Argument | Meaning |
|----------|---------|
| `SOURCE` | The source, or the manifest of a project. |
| `TARGETS` | The native targets to emit: `macos`, `linux` or `windows`, then `arm64` or `x64`. WebAssembly is always included. |
| `OUTPUT_NAME` | The name of the bundle and of the generated header, `<library_name>` by default. |
| `RESOURCE_NAME` | The symbol of the embedded bundle, `<library_name>` by default. |
| `NAMESPACE` | The namespace of the symbols, `yup` by default. |
| `OPTIONS` | Options of `yup_dsp_compiler`: `--fast-math`, `--main <name>`. |

The bundle is compiled when building, by the compiler built for the host by the
first build needing it. Editing the source, or a file it imports, compiles it
again without CMake running again.

#### Example

```cmake
yup_add_ydsp_bundle (MyPatch
    SOURCE "patch/MyPatch.ydsp"
    TARGETS macos-arm64 windows-x64)
```

```cpp
#include "MyPatch.h"

auto bundle = yup::YdspBundle::loadFromData (yup::MyPatch_data, yup::MyPatch_size);
```

---

### `yup_add_test_runner`

Adds YUP's shared GoogleTest runner to a test executable, so each test target
reuses the same entry point instead of inlining the bootstrapping logic.

```cmake
yup_add_test_runner(<target_name>)
```

The runner is shipped as source (under `cmake/tools/test_runner`) and compiled
into each test executable rather than linked as a prebuilt module. The helper
compiles the runner into `<target_name>`, exposes the `<yup_test_runner.h>`
header on its include path, and links the GoogleTest / GoogleMock targets when
they are available. Test executables sharing a `TARGET_STATIC_LIBRARY` add the
runner to that library instead, where it is compiled once for all of them.

The target must already link the YUP modules the runner needs (`yup_gui` on
desktop, `yup_events` on Emscripten). Define the entry point in one of the
target's translation units with the `YUP_IMPLEMENT_GTEST_MAIN()` macro, or call
`yup::runGoogleTests()` from a custom `main`:

```cpp
#include <yup_test_runner.h>

YUP_IMPLEMENT_GTEST_MAIN()
```

On desktop the tests run on the message thread (so GUI and audio features
initialise), one suite at a time, with a compact report and optional JUnit XML
output. On Emscripten they run synchronously with sharding support. The
`yup::getGoogleTestChildProcessEntryPoint()` hook lets tests take over the
process when it is relaunched as a child (for example to host out-of-process
plug-in scanners).

---

## Plugin Format-Specific Notes

### CLAP Features

When `PLUGIN_CLAP_FEATURES` is not specified, features are auto-derived:
- If `PLUGIN_IS_SYNTH ON`: `instrument`, `synthesizer`
- If `PLUGIN_IS_SYNTH OFF`: `audio-effect`
- If `PLUGIN_IS_MONO ON`: `mono`
- If `PLUGIN_IS_MONO OFF`: `stereo`

When `PLUGIN_CLAP_FEATURES` IS specified, the auto-derived features are bypassed entirely and only
the specified features are used.

### VST3 Categories

When `PLUGIN_VST3_CATEGORIES` is not specified, the category is auto-derived:
- If `PLUGIN_IS_SYNTH ON`: `Instrument|Synth`
- If `PLUGIN_IS_SYNTH OFF`: `Fx`

When `PLUGIN_VST3_CATEGORIES` IS specified, the auto-derived category is bypassed.

### AAX SDK & IDs

AAX plugin support requires the AAX SDK. Set `YUP_AAX_SDK_ROOT` (CMake variable or environment
variable) to the root of the AAX SDK installation. If `YUP_AAX_SDK_ROOT` is not set, AAX targets
are silently skipped.

All four AAX ID values (`PLUGIN_AAX_MANUFACTURER_ID`, `PLUGIN_AAX_PRODUCT_ID`,
`PLUGIN_AAX_PLUGIN_ID_NATIVE`, `PLUGIN_AAX_PLUGIN_ID_AUDIOSUITE`) are required when AAX is enabled.
If any is missing, configuration fails with a fatal error.

### AU Subtype & Manufacturer

The AU subtype and manufacturer codes must be exactly 4 characters each. These are used in the
`AudioComponents` Info.plist entry for AUv2 and in the `NSExtensionAttributes` for AUv3.

### AUv3 Entitlements

AUv3 plugins require an entitlements plist. By default, YUP provides a built-in entitlements file
at `cmake/platforms/mac/AudioUnitV3_Entitlements.plist` with:
- App Sandbox enabled
- Audio input access
- MIDI access

Override with `PLUGIN_APPLE_ENTITLEMENTS` pointing to a custom `.plist` file.

### Codesigning for Distribution

For local development, ad-hoc signing (`-`) is sufficient. For distribution (notarization, App
Store), you must set:

```text
PLUGIN_CODESIGN_IDENTITY "Developer ID Application: Your Name (TEAMID)"
PLUGIN_CODESIGN_TEAM "ABCDE12345"
PLUGIN_HARDENED_RUNTIME ON
```

On macOS, `PLUGIN_CODESIGN_TEAM` also sets the `DEVELOPMENT_TEAM` Xcode attribute on the target.

### Plugin Install Locations

Plugins are automatically copied/symlinked after building when `PLUGIN_COPY_AFTER_BUILD` is ON (the default). An installed
plugin of the same name is replaced: turn the option OFF to keep a build inside its build directory.

| Format | macOS | Linux |
|---|---|---|
| CLAP | `~/Library/Audio/Plug-Ins/CLAP/` | `~/.clap/` |
| VST3 | `~/Library/Audio/Plug-Ins/VST3/` | `~/.vst3/` |
| LV2 | `~/Library/Audio/Plug-Ins/LV2/` | `~/.lv2/` |
| AU | `~/Library/Audio/Plug-Ins/Components/` | - |
| AUv3 | `~/Library/Audio/Plug-Ins/AppExtensions/` | - |
| AAX | `/Library/Application Support/Avid/Audio/Plug-Ins/` | - |
