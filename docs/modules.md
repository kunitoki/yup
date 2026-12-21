# Modules

YUP is organized into focused modules. Each module is a self-contained unit with
its own [module declaration](build-system/module-format.md) and follows the
`yup_*` naming convention. You depend on exactly the modules you need; transitive
dependencies are pulled in automatically by the [CMake API](build-system/cmake-api.md).

```{note}
All `yup_*` modules share the same version number. Modules also depend on a few
bundled third-party libraries (`zlib`, `rive`, `libclipper2`,
`xsimd`), which are resolved for you by the build system.
```

## Required vs optional dependencies

Modules have two kinds of dependency:

- **Required (hard) dependencies** - declared in the module's
  [`dependencies:`](build-system/module-format.md) line and always linked. These
  are the solid arrows in the diagrams below (third-party ones drawn with a
  dashed outline).
- **Optional (soft) dependencies** - code guarded by
  `#if YUP_MODULE_AVAILABLE_<name>`. The feature is compiled in **only when that
  module/library is also present in the build**, and is silently skipped
  otherwise. There is no hard link, so optional deps never create dependency
  cycles. These are the dotted arrows labelled *optional*.

```{tip}
Optional dependencies are how you unlock extra features: link the optional
library into your target's `MODULES` and the guarded code activates
automatically. For example, adding `libpng` enables PNG support in
`yup_image_formats` (see [Imaging](imaging/index.md)).
```

Beyond the ones shown, some base modules also *soft-detect* higher-level modules
purely for platform glue (e.g. `yup_core` and `yup_events` adapt their
Android/iOS message-loop integration when `yup_gui` is present). These are
internal integration points, activated automatically when both modules are in
the build, and are not something you add explicitly.

Each module is listed below with its dependencies. Arrows point from a module to
the things it depends on.

## Core

Foundational modules used across the whole framework. See the [Core](core/index.md) area.

### yup_core

The foundation every other module builds on: strings, containers, files and
streams, memory management, math, time, threading, networking, and data
interchange. It has no YUP dependencies and only pulls in `zlib` for
compression. Optionally integrates `sqlite3_library` to enable `SqliteDatabase`.

```mermaid
flowchart LR
    yup_core:::self --> zlib:::ext
    yup_core -. optional .-> sqlite3_library:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_simd

Vectorized math primitives across SSE, AVX, FMA, NEON, and Apple's Accelerate
framework, wrapping the `xsimd` library behind a YUP-friendly API. Used wherever
tight numeric loops matter - DSP, audio, and graphics. Optionally provides
interop adapters for `eigen_library` when present.

```mermaid
flowchart LR
    yup_simd:::self --> yup_core
    yup_simd --> xsimd:::ext
    yup_simd -. optional .-> eigen_library:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_expression

A statically typed expression language compiled once and evaluated per row or
in batches without allocating, with registered custom types, used for formulas
and data-driven drawing. See [Expressions](core/expressions.md).

```mermaid
flowchart LR
    yup_expression:::self --> yup_core
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_javascript

`JavascriptEngine`, a small Javascript interpreter running scripts on YUP
variants and objects. It is opt-in: JSON stays in `yup_core`, and only what
runs scripts, as the expressions of a Lottie animation, links it.

To interrupt a running script from another thread, call `stop()`. The engine
checks for interruption at loops and function calls. The next execution starts
with a fresh timeout. Integer literals must fit in a signed 64-bit integer;
addition, subtraction and multiplication promote overflowing results to `double`.

```mermaid
flowchart LR
    yup_javascript:::self --> yup_core
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_yaml

`YAML`, parsing YAML text into variants and formatting variants back. It is
opt-in: link it where a project reads or writes YAML files.

```mermaid
flowchart LR
    yup_yaml:::self --> yup_core
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

## Events & multithreading

The event loop and messaging layer. See the [Multithreading](core/multithreading/index.md)
area; threading primitives themselves live in `yup_core`.

### yup_events

The application event loop and messaging layer: the message thread, timers,
async callbacks, and inter-object notifications. It underpins any interactive or
long-running YUP application.

```mermaid
flowchart LR
    yup_events:::self --> yup_core
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

## AI

LLM clients, embeddings, and MCP (Model Context Protocol). See the [AI](ai/index.md) area.

### yup_ai

Chat-completion clients for OpenAI, Anthropic, and Gemini; function-calling tools;
text embeddings; and MCP client/server for tool/resource bridging — all over
HTTP or custom transports.

```mermaid
flowchart LR
    yup_ai:::self --> yup_core
    yup_ai --> yup_events
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

## Graphics

The rendering stack. See the [Graphics](graphics/index.md) area; bitmap image
handling is documented separately in the [Imaging](imaging/index.md) area.

### yup_shading

Shader authoring support: shader-source containers, transpilation, and the
`.ysl` shader-bundle format consumed by the graphics RHI for
[offline shader compilation](graphics/rhi/offline-shaders.md). When both
`glslang` and `spirv_cross` are present, the runtime shader transpiler
(`YUP_ENABLE_SHADER_TRANSPILER`) is enabled.

```mermaid
flowchart LR
    yup_shading:::self --> yup_core
    yup_shading -. optional .-> glslang:::opt
    yup_shading -. optional .-> spirv_cross:::opt
    yup_shading -. optional .-> spirv_tools:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_rhi

The low-level GPU abstraction layer: device management, compute and render
pipelines, frames, render passes, buffers, textures, offscreen targets, and
image shaders drawn over a target with their parameters set by name.
This is the foundation for GPU work that does not require a window or Rive
vector rendering — use it directly for GPU compute (audio DSP, FFT) without
pulling in the 2D graphics stack.

```mermaid
flowchart LR
    yup_rhi:::self --> yup_core
    yup_rhi --> yup_shading
    yup_rhi --> rive:::ext
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_image_formats

CPU pixel buffers, metadata and [image codecs](imaging/loading.md#available-formats)
without graphics, RHI or Rive. BMP, PPM/PGM/PBM and TGA are built in. Link
the optional libraries below for PNG/APNG, JPEG, WebP, GIF and TIFF.

```mermaid
flowchart LR
    yup_image_formats:::self --> yup_core
    yup_image_formats --> yup_simd
    yup_image_formats -. optional .-> libpng:::opt
    yup_image_formats -. optional .-> libjpeg:::opt
    yup_image_formats -. optional .-> libwebp:::opt
    yup_image_formats -. optional .-> libgif:::opt
    yup_image_formats -. optional .-> libtiff:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_graphics

The 2D drawing stack and windowed rendering, layered on `yup_rhi` and the Rive
renderer. Covers the `GraphicsContext` (window + swapchain), `Graphics` (2D
drawing API), primitives, paths, fonts, SVG, `Image` and `GpuCanvas` (offscreen
2D surfaces). `Image` can [wrap decoded pixels](imaging/drawing.md#wrapping-decoded-pixels)
from `yup_image_formats` without copying them.

```mermaid
flowchart LR
    yup_graphics:::self --> yup_core
    yup_graphics --> yup_expression
    yup_graphics --> yup_image_formats
    yup_graphics --> yup_simd
    yup_graphics --> yup_rhi
    yup_graphics --> yup_shading
    yup_graphics --> rive:::ext
    yup_graphics --> libclipper2:::ext
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_animation

A Lottie-compatible animation model with playback, rendering, and export,
layered on top of the graphics stack.

```mermaid
flowchart LR
    yup_animation:::self --> yup_core
    yup_animation --> yup_graphics
    yup_animation --> yup_javascript
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

## Data

Structured, observable data models. See the [Data](data/index.md) area.

### yup_data_model

The `DataTree` data model: hierarchical, observable, transactional,
schema-validatable data with an XPath-like query engine.

```mermaid
flowchart LR
    yup_data_model:::self --> yup_events
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

## UI

The GUI toolkit. See the [UI](ui/index.md) area.

### yup_gui

The kernel of the GUI toolkit: components, windowing, events, layout, styling,
drawing, bindings, effects, drag and drop and menus, painting through the
graphics stack and binding to the data model. It knows no widget and no theme:
those are the modules below, and a product links the ones it uses.

```mermaid
flowchart LR
    yup_gui:::self --> yup_events
    yup_gui --> yup_data_model
    yup_gui --> yup_graphics
    yup_gui --> rive:::ext
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_gui_theme

The stock look: `createThemeVersion1()` with its painters, its palette mapping
and its embedded fonts (the `YUP_EMBED_DEFAULT_THEME_*` flags). It is the
[theme provider](ui/component-styling.md#theme-providers) of the YUP tree: list
it in `MODULES` and the windowing installs its theme when it starts. Without a
provider an application runs with an empty theme, unstyled and without fonts,
and the build warns about it. It styles the components of `yup_gui`, and those
of `yup_gui_widgets`, `yup_gui_code`, `yup_gui_dialogs` and `yup_audio_gui`
when they are in the build.

```mermaid
flowchart LR
    yup_gui_theme:::self --> yup_gui
    yup_gui_theme -. optional .-> yup_gui_widgets:::opt
    yup_gui_theme -. optional .-> yup_gui_code:::opt
    yup_gui_theme -. optional .-> yup_gui_dialogs:::opt
    yup_gui_theme -. optional .-> yup_audio_gui:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_gui_widgets

The widgets: buttons, `Label`, `TextEditor`, `Slider`, `ComboBox`,
`ProgressBar`, `ImageComponent`, `ScrollBar`, `Viewport`, `ResizableDivider`,
`JoystickComponent`, and the list, tree and tab components.

```mermaid
flowchart LR
    yup_gui_widgets:::self --> yup_gui
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_gui_code

The [code editor](ui/code-editor.md): `CodeEditor` with its `CodeDocument`,
tokenisers, syntax definitions, color schemes and find bar.

```mermaid
flowchart LR
    yup_gui_code:::self --> yup_gui_widgets
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_gui_dialogs

Dialogs: `DialogWindow`, built of widgets, and the native `FileChooser` and
`NativeMessageBox`.

```mermaid
flowchart LR
    yup_gui_dialogs:::self --> yup_gui_widgets
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_gui_markup

[YUI](ui/yui/index.md), the declarative language of `.yui` files: the parser
and the writer, the builder turning a document into components, model-driven
[state machines and runtime pages](ui/yui/documents.md#state-machines), `YuiDocument`,
`YuiLoader` and `YuiView` with hot reload, and the SVG importer. It is opt-in:
an interface written in C++ needs `yup_gui` and the widgets it uses only. Its
only hard dependency is `yup_gui`: link `yup_gui_widgets` next to it and a
document can write the widgets, link `yup_gui_code` or `yup_gui_dialogs` and
it can write a `CodeEditor` or a `DialogWindow`, link
`yup_renderer` and it can write
[3D scenes](ui/yui/scenes.md) too, link `yup_audio_gui` and it can write its
[audio components](audio/audio-gui.md#in-yui-documents).

```mermaid
flowchart LR
    yup_gui_markup:::self --> yup_gui
    yup_gui_markup -. optional .-> yup_gui_widgets:::opt
    yup_gui_markup -. optional .-> yup_gui_code:::opt
    yup_gui_markup -. optional .-> yup_gui_dialogs:::opt
    yup_gui_markup -. optional .-> yup_renderer:::opt
    yup_gui_markup -. optional .-> yup_audio_gui:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_artboard

[Rive artboards](ui/artboard.md) as components: `ArtboardFile` loads a `.riv`,
`Artboard` plays it with its state machines, `ArtboardNode` reaches its nodes
and `ArtboardViewModel` / `ArtboardViewModelInstance` drive its data bindings.
It is opt-in: an interface without Rive content needs `yup_gui` only.

```mermaid
flowchart LR
    yup_artboard:::self --> yup_gui
    yup_artboard --> rive:::ext
    yup_artboard --> yoga_library:::ext
    yup_artboard --> libhydrogen:::ext
    yup_artboard --> luau:::ext
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_audio_gui

Audio-specific GUI components - keyboards, meters, spectrum analyzers and
plots - bridging the UI and audio stacks. Link `yup_audio_devices` next to it
for the device settings panels, `yup_audio_formats` for the waveforms
(`AudioThumbnail`, `AudioViewComponent`) and `yup_audio_graph` for the
audio-graph editor views.

```mermaid
flowchart LR
    yup_audio_gui:::self --> yup_audio_basics
    yup_audio_gui --> yup_audio_processors
    yup_audio_gui --> yup_dsp
    yup_audio_gui --> yup_gui_widgets
    yup_audio_gui -. optional .-> yup_audio_devices:::opt
    yup_audio_gui -. optional .-> yup_audio_formats:::opt
    yup_audio_gui -. optional .-> yup_audio_graph:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

## 3D

3D scenes rendered through the RHI. See the [3D](3d/index.md) area.

### yup_3d

Scenes as a small entity-component system: entity trees with attached nodes
(transforms, meshes, cameras, lights, material overrides), views, collections,
signals and ordered systems, plus resources, animation (clips, CPU skinning
and morph targets) and glTF 2.0 loading through `tinygltf`. glTF textures are decoded
by `yup_image_formats`: link `libpng`, `libjpeg` and/or
`libwebp` for the textures your assets use.

```mermaid
flowchart LR
    yup_3d:::self --> yup_rhi
    yup_3d --> yup_graphics
    yup_3d --> tinygltf:::ext
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_renderer

The PBR scene renderer for `yup_3d` scenes: `SceneRenderer`, `SceneComponent`,
`RenderSettings` and `RenderCapabilities`, the scene feature nodes (background,
ambient light, exposure, tone mapping, default light, environment and fog,
resolved by `SceneSettings`), environment maps, reflection probes and
irradiance volumes, custom material shaders, and the components a
[`.yui` document](ui/yui/scenes.md) writes a scene with (`Scene3D`, `Node3D`,
`Camera3D`, `Light3D`, `Mesh3D`, `Model3D`, `Material3D`). Its shader bundles
are compiled at build time from the permutations declared in its module header.

```mermaid
flowchart LR
    yup_renderer:::self --> yup_3d
    yup_renderer --> yup_gui
    classDef self fill:#0a84ff,color:#fff,stroke:#0066cc;
```

## Audio

The audio-first stack. See the [Audio](audio/index.md) area.

### yup_audio_basics

Core audio and MIDI data types: audio buffers, MIDI messages, synthesis
helpers, and processing utilities.

```mermaid
flowchart LR
    yup_audio_basics:::self --> yup_core
    yup_audio_basics --> yup_simd
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_audio_mpe

MIDI Polyphonic Expression: zone layouts, the `MPEInstrument` tracking the
notes of a zone, and the MPE synthesiser classes. It is opt-in: an audio
product without MPE needs `yup_audio_basics` only.

```mermaid
flowchart LR
    yup_audio_mpe:::self --> yup_audio_basics
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_audio_devices

Real-time audio and MIDI I/O: enumerate, open, and stream from the platform's
audio and MIDI devices.

```mermaid
flowchart LR
    yup_audio_devices:::self --> yup_audio_basics
    yup_audio_devices --> yup_events
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_audio_formats

Reading and writing audio files across the supported sound formats. Codec
support is optional and enabled by linking the matching library: `dr_libs`
(WAV, MP3), `libvorbis` + `libogg` (Ogg Vorbis), `opus_library` (Opus),
`flac_library` (FLAC), plus `hmp3_library` as an alternative MP3 path. (CoreAudio
on Apple and Media Foundation on Windows are used automatically where available.)

```mermaid
flowchart LR
    yup_audio_formats:::self --> yup_audio_basics
    yup_audio_formats --> yup_simd
    yup_audio_formats -. optional .-> dr_libs:::opt
    yup_audio_formats -. optional .-> libvorbis:::opt
    yup_audio_formats -. optional .-> libogg:::opt
    yup_audio_formats -. optional .-> opus_library:::opt
    yup_audio_formats -. optional .-> flac_library:::opt
    yup_audio_formats -. optional .-> hmp3_library:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_dsp

DSP building blocks: filters and filter designers, crossovers, and spectral
analysis. Optionally uses `pffft_library` for fast FFTs and `bungee_library`
for time-stretching / pitch-shifting when linked.

```mermaid
flowchart LR
    yup_dsp:::self --> yup_core
    yup_dsp --> yup_audio_basics
    yup_dsp --> yup_simd
    yup_dsp -. optional .-> pffft_library:::opt
    yup_dsp -. optional .-> bungee_library:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_dsp_jit

YDSP, a realtime JIT-compiled audio DSP language: a lexer/parser, a type
system with realtime-safety enforcement, an optimiser, and an AsmJit backend
(x86-64 and AArch64) that compiles patches to native machine code running
zero-allocation in the audio callback. Transcendentals link the `sleef_library`
module for vectorized 4-lane math (`u35` under fastMath, `u10` otherwise);
`asmjit_library` provides the compiler and register allocator.

A patch can also be [compiled into the application](audio/ydsp/generated-c.md)
as C when it is built: `YdspPatch` runs it with nothing parsed or compiled,
and `YdspProcessor` shows it as an `AudioProcessor` when `yup_audio_processors`
is linked, with the generic editor when `yup_audio_gui` is. Defining
`YUP_DSP_JIT_ENABLE_COMPILER=0` then leaves the compiler out of the module,
which is how it builds for iOS.

```mermaid
flowchart LR
    yup_dsp_jit:::self --> yup_core
    yup_dsp_jit --> yup_yaml
    yup_dsp_jit --> yup_dsp
    yup_dsp_jit --> yup_audio_basics
    yup_dsp_jit --> yup_audio_mpe
    yup_dsp_jit --> asmjit_library:::ext
    yup_dsp_jit --> sleef_library:::ext
    yup_dsp_jit -. optional .-> yup_audio_processors:::opt
    yup_dsp_jit -. optional .-> yup_audio_gui:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_audio_processors

The `AudioProcessor` model - the unit of audio processing that plugins and the
audio graph are built from - plus parameter handling. Editors
(`AudioProcessorEditor`, `AudioParameterAttachment`) are compiled when `yup_gui`
is linked.

```mermaid
flowchart LR
    yup_audio_processors:::self --> yup_audio_basics
    yup_audio_processors --> yup_data_model
    yup_audio_processors --> yup_dsp
    yup_audio_processors -. optional .-> yup_gui:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_audio_graph

A node-based processing graph of `AudioProcessor`s for routing audio and MIDI,
backed by the data model.

```mermaid
flowchart LR
    yup_audio_graph:::self --> yup_audio_processors
    yup_audio_graph --> yup_data_model
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_cmajor

Runs [Cmajor](https://cmajor.dev) patches as `AudioProcessor`s, from the C++
class the Cmajor tools generate for them when building: no JIT and nothing of
Cmajor is linked. Without an editor of its own, a patch opens the generic
editor when `yup_audio_gui` is linked. See [Cmajor patches](audio/cmajor.md).

```mermaid
flowchart LR
    yup_cmajor:::self --> yup_audio_processors
    yup_cmajor -. optional .-> yup_audio_gui:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

### yup_audio_plugin_client

Wrap your own `AudioProcessor` as a CLAP or VST3 plugin (and a standalone app).
See [Building plugins](build-system/building-plugins.md).

```mermaid
flowchart LR
    yup_audio_plugin_client:::self --> yup_audio_processors
    yup_audio_plugin_client --> yup_gui
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

### yup_audio_plugin_host

In-process hosting of third-party VST3, CLAP, LV2, and AU (v2/v3) plugins.
Plugin editors are compiled when `yup_gui` is linked; without it plugins are
still scanned, loaded and processed (see [Headless audio](audio/headless.md)).
The stand-in editor of a plugin hosted out of process shows its hint with a
`Label` when `yup_gui_widgets` is linked too.

```mermaid
flowchart LR
    yup_audio_plugin_host:::self --> yup_audio_processors
    yup_audio_plugin_host -. optional .-> yup_gui:::opt
    yup_audio_plugin_host -. optional .-> yup_gui_widgets:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

## Scripting

Bindings for driving YUP from scripts. See the [Scripting](scripting/index.md) area.

### yup_python

Python bindings for creating and driving YUP applications from scripts. Its only
hard dependency is `yup_core`; it additionally generates bindings for
`yup_yaml`, `yup_events`, `yup_expression`, `yup_data_model`, `yup_image_formats`, `yup_graphics`, `yup_gui`, `yup_gui_widgets`,
`yup_gui_markup`, `yup_ai`, `yup_audio_basics`, `yup_audio_devices`, and `yup_audio_processors` when those
modules are present in the build.

```mermaid
flowchart LR
    yup_python:::self --> yup_core
    yup_python -. optional .-> yup_ai:::opt
    yup_python -. optional .-> yup_audio_basics:::opt
    yup_python -. optional .-> yup_audio_devices:::opt
    yup_python -. optional .-> yup_audio_gui:::opt
    yup_python -. optional .-> yup_audio_processors:::opt
    yup_python -. optional .-> yup_data_model:::opt
    yup_python -. optional .-> yup_events:::opt
    yup_python -. optional .-> yup_expression:::opt
    yup_python -. optional .-> yup_graphics:::opt
    yup_python -. optional .-> yup_gui:::opt
    yup_python -. optional .-> yup_gui_markup:::opt
    yup_python -. optional .-> yup_gui_theme:::opt
    yup_python -. optional .-> yup_gui_widgets:::opt
    yup_python -. optional .-> yup_image_formats:::opt
    yup_python -. optional .-> yup_yaml:::opt
    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
    classDef opt fill:#fff7ed,color:#9a3412,stroke:#fb923c,stroke-dasharray:2 2;
```

## Complete dependency graph

The full `yup_*` module graph of **required** dependencies in one view
(third-party and optional dependencies omitted for clarity).

```mermaid
flowchart TD
    simd[yup_simd] --> core[yup_core]
    events[yup_events] --> core
    expression[yup_expression] --> core
    javascript[yup_javascript] --> core
    yaml[yup_yaml] --> core
    shading[yup_shading] --> core
    rhi[yup_rhi] --> core
    rhi --> shading
    python[yup_python] --> core
    ai[yup_ai] --> core
    ai --> events

    images[yup_image_formats] --> core
    images --> simd
    graphics[yup_graphics] --> core
    graphics --> expression
    graphics --> images
    graphics --> simd
    graphics --> rhi
    graphics --> shading

    animation[yup_animation] --> core
    animation --> graphics
    animation --> javascript

    data[yup_data_model] --> events

    gui[yup_gui] --> events
    gui --> data
    gui --> graphics

    theme[yup_gui_theme] --> gui

    widgets[yup_gui_widgets] --> gui

    code[yup_gui_code] --> widgets

    dialogs[yup_gui_dialogs] --> widgets

    markup[yup_gui_markup] --> gui

    artboard[yup_artboard] --> gui

    three[yup_3d] --> rhi
    three --> graphics

    renderer[yup_renderer] --> three
    renderer --> gui

    ab[yup_audio_basics] --> core
    ab --> simd

    mpe[yup_audio_mpe] --> ab

    dsp[yup_dsp] --> core
    dsp --> ab
    dsp --> simd

    afmt[yup_audio_formats] --> ab
    afmt --> simd

    adev[yup_audio_devices] --> ab
    adev --> events

    aproc[yup_audio_processors] --> ab
    aproc --> data
    aproc --> dsp

    agraph[yup_audio_graph] --> aproc
    agraph --> data

    cmajor[yup_cmajor] --> aproc

    aclient[yup_audio_plugin_client] --> aproc
    aclient --> gui

    ahost[yup_audio_plugin_host] --> aproc

    agui[yup_audio_gui] --> ab
    agui --> aproc
    agui --> dsp
    agui --> widgets
```

## See also

- [Module format](build-system/module-format.md) - how a module is declared.
- [CMake API](build-system/cmake-api.md) - how to add modules to your target.
