# Getting Started

New to YUP? Start here.

## Create a project

The quickest way to start is the [`yup` CLI](../build-system/cli.md), which
creates a project from the
[YUP template](https://github.com/kunitoki/yup-template): one source tree that
builds a standalone application and an audio plugin (CLAP, VST3, AU, AUv3, LV2,
AAX and standalone), with tests, benchmarks, installer packaging and CI for
every platform already set up.

1. Install the tool, on macOS and Linux:

   ```sh
   curl -fsSL https://raw.githubusercontent.com/kunitoki/yup-cli/main/install.sh | sh
   ```

   or on Windows, in PowerShell:

   ```powershell
   irm https://raw.githubusercontent.com/kunitoki/yup-cli/main/install.ps1 | iex
   ```

2. Create the project, with your names in it. `--template` takes `plugin`,
   `app`, or `app-plugin` for both:

   ```sh
   yup new MySynth --template plugin
   cd MySynth
   ```

3. Build and run it, with the tool or with CMake alone:

   ```sh
   yup run
   ```

The names and the version of the project are in `yup.yaml`, with the modules it
depends on: `yup add yup_dsp` adds one, and `yup add <name>` takes a community
module from the [marketplace](https://kunitoki.github.io/yup-marketplace/).
YUP itself is pinned in `yup.lock`, and `yup update yup` moves it.
[Projects and packages](../build-system/cli.md) has the rest, and the template
[README](https://github.com/kunitoki/yup-template#readme) covers testing,
packaging and every configuration option.

## Try the examples

The repository ships with working example apps you can build immediately:

- [graphics](https://github.com/kunitoki/yup/tree/main/examples/graphics) - 2D
  vector rendering, SVG, Lottie, DSP visualizers, and the RHI spinning-cube demo.
- [audiograph](https://github.com/kunitoki/yup/tree/main/examples/audiograph) -
  a node-based audio graph editor and plugin host, with a browser of nodes and
  plugins, tabbed subgraph editing, settings, and sandboxed plugin loading.
- [plugin](https://github.com/kunitoki/yup/tree/main/examples/plugin) - a small
  polyphonic instrument plugin (CLAP, VST3, AU, LV2 and standalone) with host
  automation, saved state and a resizable editor with a playable keyboard. For a
  full product see [Retrace](https://github.com/kunitoki/retrace), a spectral FM synthesiser.
- [console](https://github.com/kunitoki/yup/tree/main/examples/console) - a
  headless command-line app.

## Build something

- [Projects and packages with the `yup` CLI](../build-system/cli.md)
- [Building standalone applications](../build-system/building-standalone.md)
- [Building audio plugins](../build-system/building-plugins.md)
- [CMake API reference](../build-system/cmake-api.md)

A target lists in `MODULES` the [modules](../modules.md) it uses, and nothing
else is compiled into it. A GUI application starts from `yup::yup_gui` and
`yup::yup_gui_theme`, the stock look and its fonts, and adds
`yup::yup_gui_widgets` for the buttons, sliders and lists: without a theme
module it runs unstyled, and the build warns about it.

## Learn the areas

Once you are building, dive into the area that matches your work:
[Graphics](../graphics/index.md), [UI](../ui/index.md),
[Audio](../audio/index.md), [Data](../data/index.md).

```{note}
A step-by-step "first project" walkthrough will be added here.
```
