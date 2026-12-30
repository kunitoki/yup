<picture>
  <source media="(prefers-color-scheme: dark)" srcset="./docs/_static/images/backdrop.jpg">
  <img src="./docs/_static/images/backdrop_light.jpg" alt="YUP logo with a flowing blue and violet wireframe ribbon" width="100%">
</picture>

# YUP! Graphics, multimedia and real-time audio in C++20

YUP is a modular C++20 framework for building interactive applications on **Windows, macOS, Linux, iOS, Android and the web**. Draw GPU-accelerated interfaces, animate 3D scenes, process images or build audio plugins. Use each part independently or combine them in one application.

<p align="center">
  <a href="#platform-support"><img src="./docs/_static/images/icons/windows.svg" width="48" height="48" alt="Windows"></a>&nbsp;
  <a href="#platform-support"><img src="./docs/_static/images/icons/macos.svg" width="48" height="48" alt="macOS"></a>&nbsp;
  <a href="#platform-support"><img src="./docs/_static/images/icons/linux.svg" width="48" height="48" alt="Linux"></a>&nbsp;
  <a href="#platform-support"><img src="./docs/_static/images/icons/ios.svg" width="48" height="48" alt="iOS"></a>&nbsp;
  <a href="#platform-support"><img src="./docs/_static/images/icons/android.svg" width="48" height="48" alt="Android"></a>&nbsp;
  <a href="#platform-support"><img src="./docs/_static/images/icons/wasm.svg" width="48" height="48" alt="WebAssembly"></a>
</p>

[**Start a project**](#start-a-project) · [Python](#python) · [Documentation](https://yup.readthedocs.io/en/latest/) · [Examples](#example-gallery) · [Platform support](#platform-support) · [Build from source](#build-from-source)

[![CI](https://github.com/kunitoki/yup/actions/workflows/ci.yml/badge.svg)](https://github.com/kunitoki/yup/actions/workflows/ci.yml)
[![Coverage Report](https://codecov.io/gh/kunitoki/yup/branch/main/graph/badge.svg?token=IO71C3DR1A)](https://codecov.io/gh/kunitoki/yup)
[![Documentation](https://app.readthedocs.org/projects/yup/badge/?version=latest)](https://yup.readthedocs.io/en/latest)
[![License: ISC](https://img.shields.io/badge/license-ISC-blue)](./LICENSE)
[![Discord](https://img.shields.io/discord/1533809375762976908?logo=discord)](https://discord.gg/E6pSdcj4R)

| [Try vector drawing](https://kunitoki.github.io/yup-demos/demos/yui-drawing/) | [Explore a 3D scene](https://kunitoki.github.io/yup-demos/demos/scene3d/) | [Play a synthesizer](https://kunitoki.github.io/yup-demos/demos/ydsp-synths/) |
| :---: | :---: | :---: |
| [![Editable vector paths](./docs/_static/images/yup_advanced_vectors.jpg)](https://kunitoki.github.io/yup-demos/demos/yui-drawing/) | [![A glTF scene with deferred lighting](./docs/_static/images/yup_deferred_renderer.jpg)](https://kunitoki.github.io/yup-demos/demos/scene3d/) | [![Analog Saw synthesizer with a playable keyboard](./docs/_static/images/yup_dsp_jit.jpg)](https://kunitoki.github.io/yup-demos/demos/ydsp-synths/) |

> [!NOTE]
> YUP is in early development. APIs may change between releases.

## What you can build

| Project | Building blocks | Example source |
| --- | --- | --- |
| Desktop and mobile apps | [Widgets](./docs/ui/widgets.md), flexible layouts, themes, gestures and a [code editor](./docs/ui/code-editor.md) | [Layout demo](./examples/graphics/source/examples/Layout.h) |
| Illustration and animation tools | [Vector paths](./docs/graphics/drawing.md), typography, SVG, Lottie and interactive [Rive artboards](./docs/ui/artboard.md) | [Path editor](./examples/graphics/source/examples/Paths.h) |
| Image editors | [Pixel access and image codecs](./docs/imaging/index.md), mesh deformation and GPU effects | [Image mesh](./examples/graphics/source/examples/images/ImageMeshPage.h) |
| Interactive 3D viewers | [glTF models](./docs/3d/meshes-and-gltf.md), animation, lighting, shadows and custom materials | [Scene viewer](./examples/graphics/source/examples/Scene3D.h) |
| Multimedia visualizers | Waveforms, [onset detection](./docs/audio/dsp/onsets.md), live spectra and scrolling spectrograms | [Spectrum analyzer](./examples/graphics/source/examples/SpectrumAnalyzer.h) |
| Instruments and effects | [DSP](./docs/audio/dsp/index.md), MIDI, [MPE](./docs/audio/mpe.md), automation, presets and [browser audio](./docs/audio/web.md) | [Synth plugin](./examples/plugin) |
| Plugin hosts | Audio and MIDI routing, [latency compensation](./docs/audio/audio-graph.md#latency-compensation) and [process isolation](./docs/audio/plugin-hosting.md#running-plugins-out-of-process) | [Audio graph editor](./examples/audiograph) |

## Start a project

With a C++20 compiler and CMake 3.31 or newer installed, [install the `yup` CLI](./docs/build-system/cli.md#install) and create a standalone application:

```sh
yup new MyApp --template app
cd MyApp
yup run
```

Use `--template plugin` for an audio plugin or `--template app-plugin` to build both from the same source tree. The [CLI](https://github.com/kunitoki/yup-cli) pins dependencies in `yup.lock`, so teammates and CI can build with CMake and Git alone.

**Need a community module?** Browse the [YUP Marketplace](https://kunitoki.github.io/yup-marketplace/) or search from your project directory. For example, to find and add Bullet physics:

```sh
yup search physics
yup add bullet3
```

**Already using CMake?** Add YUP with `FetchContent` and select the [modules](./docs/modules.md) your target needs. For example, an image converter can use `yup_image_formats` without a window or a GPU renderer.

[Your first window](./docs/build-system/building-standalone.md) · [Building plugins](./docs/build-system/building-plugins.md) · [CMake API](./docs/build-system/cmake-api.md) · [Marketplace registry](https://github.com/kunitoki/yup-marketplace)

## Audio Plugins

Build an instrument or effect once and share its processor, parameters and editor across plugin formats and a standalone app. The [synth example](./examples/plugin) shows how to connect MIDI input, host automation and preset recall. See the [plugin guide](./docs/build-system/building-plugins.md) for packaging and [platform support](#platform-support) for available formats.

<p align="center">
  <a href="https://kunitoki.github.io/yup-demos/demos/retrace/"><img src="./docs/_static/images/yup_retrace_plugin.jpg" alt="Retrace spectral FM synthesizer built with YUP" width="100%"></a>
  <br>
  <strong>Retrace</strong> · A spectral FM synthesizer built with YUP · <a href="https://kunitoki.github.io/yup-demos/demos/retrace/">Play in the browser</a> · <a href="https://github.com/kunitoki/retrace">View source</a>
</p>

To [host plugins](./docs/audio/plugin-hosting.md) in your own application, explore the [audio graph editor](./examples/audiograph). It lets you connect processors and route audio and MIDI between them.

## Graphics and multimedia

The same component can draw a 2D interface, display a live visualization or act as the screen of a 3D model. In the [3D components example](./examples/graphics/source/examples/Component3D.h), YUP renders the interface into a texture and maps pointer input back to the controls. You can drag a slider on the model without writing a separate 3D input handler.

<p align="center">
  <a href="./docs/3d/components-in-a-scene.md"><img src="./docs/_static/images/yup_3d_components.jpg" alt="Interactive controls on the screen of a 3D computer model" width="48%"></a>
  <a href="./examples/graphics/source/examples/SpectrumAnalyzer.h"><img src="./docs/_static/images/yup_spectrogram.jpg" alt="A scrolling spectrogram showing how frequency content changes over time" width="48%"></a>
</p>

For a visualization like the [spectrogram](./examples/graphics/source/examples/SpectrumAnalyzer.h), combine audio analysis with [image drawing](./docs/imaging/drawing.md). For custom shaders, render passes or compute workloads, use the [rendering hardware interface](./docs/graphics/rhi/index.md) directly.

## YUI: declarative interfaces and 3D scenes

[YUI](./docs/ui/yui/index.md) describes the same component tree you can build in C++. A `.yui` file can define a single reusable widget, a complete window or a [3D scene](./docs/ui/yui/scenes.md).

<p align="center">
  <a href="https://kunitoki.github.io/ceezy/"><img src="./docs/_static/images/yup_ceezy_plugin.jpg" alt="Ceezy in Perform mode, with a 3D control panel, envelope sliders and playable keyboard" width="100%"></a>
  <br>
  <a href="https://github.com/kunitoki/ceezy"><strong>Ceezy</strong></a> · A phase distortion synthesizer with a 3D front panel · <a href="https://kunitoki.github.io/ceezy/">Play in the browser</a> · <a href="https://github.com/kunitoki/ceezy/blob/main/ui/ceezy.yui">View the YUI source</a>
</p>

The [desktop hot reload](./docs/ui/yui/hot-reload.md) feature lets you edit a running interface without rebuilding the app. If a change fails to parse, the last working layout stays on screen.

<details>
<summary><strong>YUI example:</strong> define one rotary control and reuse it three times</summary>

```yui
component LabeledKnob : Column {
    property label: string = "VALUE";
    property alias value <=> dial.value;

    align: LayoutAlignment.stretch;
    gap: 4;

    Slider { id: dial; sliderType: SliderType.rotaryVerticalDrag; flexGrow: 1; }
    Label  { text: root.label; justification: Justification.center; preferredHeight: 18; }
}

Row {
    justify: LayoutJustification.center;
    gap: 24;

    LabeledKnob { label: "CUTOFF";    value: 0.7; preferredWidth: 90; }
    LabeledKnob { label: "RESONANCE"; value: 0.3; preferredWidth: 90; }
    LabeledKnob { label: "DRIVE";     value: 0.5; preferredWidth: 90; }
}
```

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="./docs/_static/images/ui/yui/documents_composite_dark.jpg">
    <img src="./docs/_static/images/ui/yui/documents_composite_light.jpg" alt="Three rotary controls labeled Cutoff, Resonance and Drive" width="560">
  </picture>
</p>

The `<=>` alias works both ways: drag the dial to change `value`, or set `value` to move the dial.

[Open the `.yui` source](./examples/docsimg/figures/ui/yui/documents_composite.yui) | [Try custom knob drawings](https://kunitoki.github.io/yup-demos/demos/yui-drawing/)

</details>

## YDSP: real-time audio processing

Write audio processors in C++ or use [YDSP](./docs/audio/ydsp/index.md) to describe a signal path. A `processor` generates or transforms sound. A `graph` connects processors, from a single effect to a polyphonic instrument.

<p align="center">
  <a href="https://kunitoki.github.io/yup-demos/demos/ydsp-synths/"><img src="./docs/_static/images/yup_dsp_jit.jpg" alt="Analog Saw with filter and envelope controls above a playable keyboard" width="100%"></a>
  <br>
  <strong>Analog Saw</strong> · <a href="https://kunitoki.github.io/yup-demos/demos/ydsp-synths/">Play and edit in the browser</a> · <a href="./examples/graphics/data/synths/AnalogSaw.ydsp">View the YDSP patch</a>
</p>

<details>
<summary><strong>YDSP example:</strong> edit an eight-voice synth in the browser</summary>

[Open the synth](https://kunitoki.github.io/yup-demos/demos/ydsp-synths/), click to enable audio and select **Analog Saw**. Play a note and sweep **Cutoff**. The [YUI panel](./examples/graphics/data/synths/ui/AnalogSaw.yui) binds the dial to `params.voices_cutoff`, which the [demo](./examples/graphics/source/examples/YdspPanel.h) maps to the `voices.cutoff` filter parameter.

This excerpt from [AnalogSaw.ydsp](./examples/graphics/data/synths/AnalogSaw.ydsp) sends MIDI to eight voices, each with seven detuned saws. The full patch defines `SawVoice` and imports the distortion and master bus.

```ydsp
graph AnalogSaw {
    input event midi;
    output stream out;

    node voices = SawVoice[8] [[ mode: poly, stealing: oldest ]];
    node distortion = fx.Distortion (drive = 1.0, tone = 0.45, mix = 0.35);

    node master = bus.MasterBus (threshold = -24.0, reverbMix = 0.18);

    connection {
        midi -> voices.midi;

        voices.out -> distortion.in;
        distortion.out -> master.in;
        master.out -> out;
    }
}
```

Click the pencil to open the editor, change `mix = 0.35` to `mix = 1.0` and press **Compile**. Play another note to hear the distortion without the dry signal. If the patch fails to compile, the previous one keeps playing.

</details>

<details>
<summary><strong>YDSP benchmarks:</strong> render speed, startup, RAM and bundle size vs Faust, Cmajor and onda</summary>

**What ships with the app?** The JIT lets users edit a patch at runtime. For a fixed patch, YDSP [generates C11](./docs/audio/ydsp/generated-c.md) that links into a C++ host without the compiler. On the eight-stage `biquad8` filter, the host was 2.62 MiB with the JIT, 346 KiB with the AOT graph runtime and 33.2 KiB calling the generated kernel directly.

These are local Apple M2 Max measurements using [audio-dsl-bench](https://github.com/sletz/audio-dsl-bench) ports. All runs used float32, 48 kHz, 256-frame blocks and fixed controls. Lower is better.

**Just-in-time compilation (JIT)**

| Engine | 38 programs (ns/sample) | `biquad8` (ns/sample) | First block | Recompile (median / p95, ms) | Peak RSS | Shipped size |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| <img src="./docs/_static/images/icons/yup.svg" width="16" alt=""> **YDSP JIT (AsmJit)** | **4.88** | **3.81** | **1.64 ms** | **1.19 / 1.35** | **11.9 MiB** | **2.62 MiB** |
| <img src="./docs/_static/images/icons/faust.svg" width="16" alt=""> Faust LLVM JIT (`-scal`) | 14.16 | 7.10 | 18.74 ms | 15.69 / 16.36 | 44.6 MiB | 101.86 MiB |
| <img src="./docs/_static/images/icons/cmajor.svg" width="16" alt=""> Cmajor LLVM JIT | 15.72 | 12.20 | 37.44 ms | 29.38 / 33.80 | 41.8 MiB | 51.36 MiB |
| <img src="./docs/_static/images/icons/onda.svg" width="16" alt=""> onda JIT (`libonda`) | 10.78 | 9.11 | 35.00 ms | 31.30 / 32.63 | 40.8 MiB | 67.67 MiB |

**Recompile** measures 50 distinct edits to the `biquad8` cutoff formula after five warm-up edits in one process per engine. The timer starts when the host reads the edited source and stops when the replacement is ready to render. The previous instance stays alive. File writes, rendering, state transfer and switching patches are excluded.

**Ahead-of-time compilation (AOT)**

| Engine | 38 programs (ns/sample) | `biquad8` (ns/sample) | First block | Peak RSS | Shipped size |
| --- | ---: | ---: | ---: | ---: | ---: |
| <img src="./docs/_static/images/icons/yup.svg" width="16" alt=""> **YDSP AOT (C11, graph)** | **4.69** | **3.79** | **42 µs** | **8.4 MiB** | **346 KiB** |
| <img src="./docs/_static/images/icons/yup.svg" width="16" alt=""> **YDSP AOT (C11, direct kernel)** | **4.47** | **3.64** | **1.1 µs** | **1.4 MiB** | **33.2 KiB** |
| <img src="./docs/_static/images/icons/faust.svg" width="16" alt=""> Faust AOT (C++, `-scal`) | 10.05 | 7.56 | 2.6 µs | 1.4 MiB | 33.6 KiB |
| <img src="./docs/_static/images/icons/cmajor.svg" width="16" alt=""> Cmajor AOT (C++) | 18.86 | 35.13 | 11 µs | 1.4 MiB | 35.3 KiB |
| <img src="./docs/_static/images/icons/onda.svg" width="16" alt=""> onda AOT (native object) | 10.74 | 6.45 | 1.9 µs | 1.4 MiB | 33.3 KiB |

**38 programs** is the geometric mean of per-program median render times with fast math. Results come from the same 21 shuffled rounds on December 29, 2026 (YUP `3a7fb2ef1`, Faust 2.98.3, Cmajor 1.0.3209, onda 0.9.4, Apple Clang 21, Apple Clang 21, fast math on). Faust's tuned `ocpp` backend reached 6.18 ns/sample; choosing the fastest Faust build separately for each program gave 6.00 ns/sample. The direct and graph C11 outputs matched bit for bit over four seconds per program.

**Single-filter measurements** used `biquad8` on December 29, 2026 (YUP `3a7fb2ef1`, Faust 2.98.3, Cmajor 1.0.3209, onda 0.9.4, Apple Clang 21, fast math off). Except for warm recompiles, render time, first block and peak resident memory are medians of nine fresh processes with warm file caches. First block measures initialization through the first 256 frames, including JIT compilation but excluding process launch. Render timing covers 16,384 blocks after warm-up.

**Direct kernel** uses a custom host that supplies state, parameters and buffers through `YdspKernelContext` instead of running `YdspAudioGraph`. For `biquad8` that means two parameters and 64 bytes of state. The host calls one processing kernel for 36 programs and connects three in sequence or parallel for `autopan` and `bubble`. It does not provide automation or voice management.

Shipped size counts the stripped, dead-code-eliminated arm64 host, non-system dependencies and JIT patch source. JIT dependencies include Cmajor's performer library, onda's `libonda.dylib`, and Faust's linked LLVM compiler, zstd, ncurses and standard `.lib` files.

**Offline compiler cost** for the same filter, paid on the build machine rather than by the user:

| Generator | Output | Generation time | Peak RSS | Tool + dependencies |
| --- | --- | ---: | ---: | ---: |
| <img src="./docs/_static/images/icons/yup.svg" width="16" alt=""> **YDSP** | C11 + header | **16.0 ms** | **12.9 MiB** | **3.17 MiB** |
| <img src="./docs/_static/images/icons/faust.svg" width="16" alt=""> Faust | C++ | 13.2 ms | 9.8 MiB | 12.03 MiB |
| <img src="./docs/_static/images/icons/cmajor.svg" width="16" alt=""> Cmajor | C++ | 106.2 ms | 55.5 MiB | 106.02 MiB |
| <img src="./docs/_static/images/icons/onda.svg" width="16" alt=""> onda | Native object + metadata | 48.2 ms | 48.6 MiB | 123.48 MiB |

Generation includes CLI startup (median of five warm-cache runs). It excludes the downstream C/C++ toolchain, compilation and linking. Unlike the source generators, onda already produces machine code here.

</details>

## Python

[yup-audio](https://pypi.org/project/yup-audio/) provides Python bindings for YUP's audio, MIDI, graphics and UI APIs. Install the package with Python 3.11 or newer, then import it as `yup`:

```sh
uv pip install yup-audio
```

```python
import yup

gain = yup.Decibels.decibelsToGain(-6.0)
print(f"{gain:.3f}")  # 0.501
```

Explore the [Python demos](./python/demos), including an [audio player](./python/demos/audio_player.py), a [wavetable oscillator](./python/demos/wavetable_oscillator.py) and an [animated component](./python/demos/animated_component.py).

## Example gallery

Select a screenshot to open its source. To run the examples locally, see [Build from source](#build-from-source).

<details>
<summary><strong>Audio analysis, synthesis and plugin hosting</strong></summary>

<div>
  <a href="./examples/graphics/source/examples/YdspSynths.h"><img src="./docs/_static/images/yup_dsp_jit_2.jpg" alt="YDSP synthesizer and keyboard" width="48%"></a>
  <a href="./examples/graphics/source/examples/AudioFile.h"><img src="./docs/_static/images/yup_waveform_onsets.jpg" alt="Audio waveform with detected onsets" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Filter.h"><img src="./docs/_static/images/yup_dsp_filter.jpg" alt="Filter frequency response" width="48%"></a>
  <a href="./examples/graphics/source/examples/Crossover.h"><img src="./docs/_static/images/yup_dsp_crossover.jpg" alt="Linkwitz-Riley crossover bands" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/SpectrumAnalyzer.h"><img src="./docs/_static/images/yup_spectrum.jpg" alt="Realtime spectrum analyzer" width="48%"></a>
  <a href="./examples/graphics/source/examples/SpectrumAnalyzer.h"><img src="./docs/_static/images/yup_spectrogram.jpg" alt="Scrolling spectrogram" width="48%"></a>
</div>

<div>
  <a href="./examples/audiograph/"><img src="./docs/_static/images/yup_audio_graph.jpg" alt="Audio graph editor with connected processor nodes" width="98%"></a>
</div>

</details>

<details>
<summary><strong>3D rendering, shaders, vector graphics and SVG</strong></summary>

<div>
  <a href="./examples/graphics/source/examples/Scene3D.h"><img src="./docs/_static/images/yup_deferred_renderer.jpg" alt="glTF scene with deferred rendering" width="48%"></a>
  <a href="./examples/graphics/source/examples/Pbr.h"><img src="./docs/_static/images/yup_rhi_pbr.jpg" alt="Spheres with physically based materials" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/SpinningCube.h"><img src="./docs/_static/images/yup_rhi_cube.jpg" alt="Spinning cube" width="48%"></a>
  <a href="./examples/graphics/source/examples/FluidSimulation.h"><img src="./docs/_static/images/yup_rhi_fluid.jpg" alt="GPU fluid simulation" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Component3D.h"><img src="./docs/_static/images/yup_3d_components.jpg" alt="Interactive UI components on a 3D model" width="48%"></a>
  <a href="./examples/graphics/source/examples/Shaders.h"><img src="./docs/_static/images/yup_shaders.jpg" alt="Live fragment shader editor" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Paths.h"><img src="./docs/_static/images/yup_advanced_vectors.jpg" alt="Editable vector paths" width="48%"></a>
  <a href="./examples/graphics/source/examples/Artboard.h"><img src="./docs/_static/images/yup_rive_artboard.jpg" alt="Rive artboard" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_tiger.jpg" alt="Tiger drawn with SVG" width="23%"></a>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_lambo.jpg" alt="Lamborghini drawn with SVG" width="23%"></a>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_yellow_car.jpg" alt="Yellow car drawn with SVG" width="23%"></a>
  <a href="./examples/graphics/source/examples/Svg.h"><img src="./docs/_static/images/yup_svg_scimitar.jpg" alt="Scimitar drawn with SVG" width="23%"></a>
</div>

</details>

<details>
<summary><strong>Widgets, layout, imaging and animation</strong></summary>

<div>
  <a href="./examples/graphics/source/examples/Widgets.h"><img src="./docs/_static/images/yup_widgets.jpg" alt="Widgets in the default theme" width="48%"></a>
  <a href="./examples/graphics/source/examples/Themes.h"><img src="./docs/_static/images/yup_themes.jpg" alt="Interface with a custom color palette" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/CodeEditor.h"><img src="./docs/_static/images/yup_code_editor.jpg" alt="Source code editor" width="48%"></a>
  <a href="./examples/graphics/source/common/PaintProfilerPanel.h"><img src="./docs/_static/images/yup_component_profiler.jpg" alt="Paint times for individual components" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Layout.h"><img src="./docs/_static/images/yup_flex_grid_layouts.jpg" alt="Flexbox and grid layouts" width="48%"></a>
  <a href="./examples/graphics/source/examples/ComponentEffects.h"><img src="./docs/_static/images/yup_component_effects.jpg" alt="Shader effect on a UI component" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/images/ImageMeshPage.h"><img src="./docs/_static/images/yup_image_mesh.jpg" alt="Image warped on a mesh" width="48%"></a>
  <a href="./examples/graphics/source/examples/ListBox.h"><img src="./docs/_static/images/yup_list_box.jpg" alt="List box controls" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/ColorLab.h"><img src="./docs/_static/images/yup_gradient_editor.jpg" alt="Gradient editor" width="48%"></a>
  <a href="./examples/graphics/source/examples/Lottie.h"><img src="./docs/_static/images/yup_lottie.jpg" alt="Lottie animation" width="48%"></a>
</div>

<div>
  <a href="./examples/graphics/source/examples/Emoji.h"><img src="./docs/_static/images/yup_emojis.jpg" alt="Emoji rendering" width="48%"></a>
  <a href="./examples/graphics/source/examples/TouchTrails.h"><img src="./docs/_static/images/yup_multitouch.jpg" alt="Touch trails following several fingers" width="48%"></a>
</div>

</details>

## Platform support

| Target | Graphics | Audio | Plugins |
| --- | --- | --- | --- |
| <img src="./docs/_static/images/icons/windows.svg" width="20" height="20" align="absmiddle" alt="">&nbsp;Windows | Direct3D 11, OpenGL 4.2 | WASAPI, ASIO, DirectSound, JACK | CLAP, VST3, AAX, LV2 |
| <img src="./docs/_static/images/icons/macos.svg" width="20" height="20" align="absmiddle" alt="">&nbsp;macOS | Metal | Core Audio, JACK | CLAP, VST3, AUv2, AUv3, LV2, AAX |
| <img src="./docs/_static/images/icons/linux.svg" width="20" height="20" align="absmiddle" alt="">&nbsp;Linux | OpenGL 4.2 | ALSA, JACK | CLAP, VST3, LV2 |
| <img src="./docs/_static/images/icons/ios.svg" width="20" height="20" align="absmiddle" alt="">&nbsp;iOS | Metal | Core Audio | - |
| <img src="./docs/_static/images/icons/android.svg" width="20" height="20" align="absmiddle" alt="">&nbsp;Android | Vulkan, OpenGL ES 3.1 | Oboe, OpenSL | - |
| <img src="./docs/_static/images/icons/wasm.svg" width="20" height="20" align="absmiddle" alt="">&nbsp;WebAssembly | WebGPU, WebGL 2 | [AudioWorklet](./docs/audio/web.md#build-requirements) | - |

**Plugins** lists build targets. See [plugin hosting](./docs/audio/plugin-hosting.md) for formats you can load.

Vulkan is in development on Windows and Linux, as is OpenGL ES 3.1 on Linux.

[Web audio](./docs/audio/web.md#build-requirements) requires a threaded Wasm build and a cross-origin isolated page. The default Emscripten shell handles isolation through a service worker.

<details>
<summary><strong>Audio and image file formats</strong></summary>

:white_check_mark: Supported | :construction: In progress

### Supported Sound Formats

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

### Supported Image Formats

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

</details>

## Build from source

To work on YUP itself or run the [examples](./examples), clone the repository and use the [build recipes](./justfile) or CMake directly.

<details>
<summary><strong>Prerequisites and commands for desktop, mobile and WebAssembly</strong></summary>

### Prerequisites

All targets require a C++20 compiler and CMake 3.31 or later.

#### Windows

Visual Studio 2022 or later. The `just win` recipe targets Visual Studio 2026.

#### macOS and iOS

Xcode 15.2 (and command-line tools).

#### Linux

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

#### Wasm

Emscripten SDK (at least version 4.0.22).

To use the **WebGPU** backend on Wasm, the Emdawnwebgpu port is required (enabled
by default via the `ENABLE_EMSCRIPTEN_WEBGPU` parameter of `yup_standalone_app`).
Emscripten fetches the port automatically during the build.

#### Android

JDK 17, Android SDK, and NDK (at least r27c).

### Installation

Clone the YUP repository:

```bash
git clone https://github.com/kunitoki/yup.git
cd yup
```

### Using just

Run [`just`](https://github.com/casey/just) in the repository root to list the [recipes](./justfile) for your host. Use `just mac` for Xcode, `just win` for Visual Studio or `just linux` for Ninja. On Linux, `just build` and `just test` use the resulting `build/linux` directory.

### Configure and build with CMake

To use CMake directly, create a build directory and follow the instructions for your target:

```bash
mkdir -p build
```

#### Windows / Linux / macOS

For a standard desktop build with tests and examples enabled, run:

```bash
cmake -S . -B build -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cmake --build build --config Release --parallel 4
```

#### Android

Configure the Android project with CMake, then build the graphics example with Gradle:

```bash
cmake -G "Ninja Multi-Config" -S . -B build -DYUP_TARGET_ANDROID=ON -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cd build/examples/graphics
./gradlew assembleRelease
# ./gradlew assembleDebug
```

From the repository root, configure the tests directly with the NDK toolchain to build them as shared libraries without running them:

```bash
cmake -G "Ninja Multi-Config" -S . -B build_android_tests -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21 -DANDROID_STL=c++_shared -DANDROID_CPP_FEATURES="rtti exceptions" \
  -DYUP_ANDROID_ASSETS_DIR=build_android_tests/assets -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=OFF
cmake --build build_android_tests --config Release --target yup_tests
```

#### iOS

Use Ninja as shown here, or replace `"Ninja Multi-Config"` with `Xcode`:

```bash
cmake -G "Ninja Multi-Config" -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/ios.cmake -DPLATFORM=OS64 -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cmake --build build --config Release --parallel 4
```

#### Wasm

[Install and activate the Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html), then use `emcmake`:

```bash
emcmake cmake -G "Ninja Multi-Config" -S . -B build -DYUP_BUILD_TESTS=ON -DYUP_BUILD_EXAMPLES=ON
cmake --build build --config Release --parallel 4
python3 -m http.server -d build
```

Replace `Release` with `Debug` for a debug build. For single-configuration generators, set `-DCMAKE_BUILD_TYPE=Release` or `-DCMAKE_BUILD_TYPE=Debug` when configuring.

</details>

## Community and contributing

Join [Discord](https://discord.gg/E6pSdcj4R) to discuss a design or share what you're building. To [report a bug](https://github.com/kunitoki/yup/issues), include the smallest example that reproduces it, your platform and the graphics or audio backend you used.

Contributions are welcome, from examples and documentation to platform fixes and new [modules](./docs/build-system/module-format.md). For a behavior change, include a [focused test](./docs/build-system/cmake-api.md#yup_test_modules) with your [pull request](https://github.com/kunitoki/yup/pulls).

## License and acknowledgments

You can use, modify and distribute YUP for personal and commercial projects under the [ISC License](./LICENSE).

YUP builds on the ISC-licensed modules of JUCE 7 and the work of the JUCE community. Its vector graphics renderer uses [Rive](https://rive.app/).
