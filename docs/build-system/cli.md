# Projects and Packages with the `yup` CLI

[`yup`](https://github.com/kunitoki/yup-cli) is the command line tool that
creates YUP projects and manages what they depend on: the framework itself, its
modules, and the community modules of the
[marketplace](https://kunitoki.github.io/yup-marketplace/).

```sh
yup new MySynth --template plugin     # a project, with the framework pinned
yup add acme_knobs                    # a module from the marketplace
yup build
```

One rule keeps it simple: **the CLI resolves, CMake builds.** `yup` turns the
manifest of a project, `yup.yaml`, into a pinned `yup.lock`, and one CMake file
committed in the project builds from that lock. A fresh clone builds with only
CMake and git, on CI and for people who never install the tool.

## Install

On macOS and Linux:

```sh
curl -fsSL https://raw.githubusercontent.com/kunitoki/yup-cli/main/install.sh | sh
```

On Windows, in PowerShell:

```powershell
irm https://raw.githubusercontent.com/kunitoki/yup-cli/main/install.ps1 | iex
```

Both put one self-contained binary in `~/.yup/bin`, after checking it against
the checksums of its release. `yup self update` moves it to the latest release,
and `yup doctor` tells whether the machine has what a YUP project builds with.

## Create a project

```sh
yup new MySynth --template plugin
cd MySynth
yup run
```

`--template` takes `app`, `plugin` or `app-plugin` (an application and a plugin
from one source tree, the default), or the repository or the folder of a
template of your own. The project is the
[YUP template](https://github.com/kunitoki/yup-template) with your names in
it: sources, tests, packaging and CI for every platform.

`yup init` does the same for a project that already exists: it adds the
manifest, the lock and the bootstrap, and leaves `CMakeLists.txt` to you.

## What a project is made of

| File | What it is |
| --- | --- |
| `yup.yaml` | The manifest, which you edit: what the project is and what it depends on. |
| `yup.lock` | What `yup sync` resolved: the commit of the framework and of every module, with their hashes. Commit it, never edit it. |
| `cmake/yup_bootstrap.cmake` | Reads the lock from CMake. Written by the tool, committed with the project. |
| `.yup/` | What was fetched. Not committed: it comes back from the lock. |

```yaml
manifest: 1

project:
  name: MySynth
  version: 1.0.0
  company: My Company
  bundleId: com.mycompany.mysynth

yup:
  version: ^2.0              # or `path: ../yup`, or `git:` with a `rev:`

dependencies:
  yup_gui:                   # a module of the framework
  yup_gui_theme:
  acme_knobs: ^0.4           # a module of the marketplace
  my_widgets: { path: ../my_widgets }
```

`CMakeLists.txt` stays yours. It includes the bootstrap before `project()`,
which gives it the values of the manifest, and adds the framework and the
modules after it:

```cmake
cmake_minimum_required (VERSION 3.31)

include (cmake/yup_bootstrap.cmake)

project (${YUP_PROJECT_NAME} VERSION ${YUP_PROJECT_VERSION})

yup_bootstrap_dependencies()

yup_standalone_app (
    TARGET_NAME ${YUP_PROJECT_NAME}
    TARGET_VERSION ${YUP_PROJECT_VERSION}
    MODULES ${YUP_PROJECT_MODULES})
```

`YUP_PROJECT_MODULES` is the list of dependencies of the manifest, so a target
is not edited when a module is added. The targets themselves are the ones of
[standalone applications](building-standalone.md) and
[audio plugins](building-plugins.md).

## Dependencies

| Command | Does |
| --- | --- |
| `yup add <module>` | Adds a module and fetches it: `yup add yup_dsp`, `yup add acme_knobs@^0.4`, `yup add my_widgets --path ../my_widgets`, or `--git <url>` with `--rev`, `--tag` or `--branch`. |
| `yup remove <module>` | Removes it. |
| `yup update [<module>...]` | Moves the lock to the newest versions the manifest allows. `yup update yup` moves the framework. |
| `yup sync` | Makes the lock and what is fetched match the manifest. `--locked` fails instead of changing the lock, which is what CI runs. |
| `yup list`, `yup tree`, `yup why <module>`, `yup outdated` | What is locked, what needs what, and what has a newer version. |
| `yup search <text>`, `yup info <module>` | What the marketplace has. |

A build holds one version of each module, so the tool picks one that every
requirement accepts, or tells which two disagree.

## Build

`yup configure`, `yup build`, `yup run` and `yup test` run CMake and CTest in
`build/<platform>`, after checking that the lock is the one of the manifest.
They are a convenience: CMake alone builds the project too.

```sh
yup build --config Release
yup run -- --my-argument
cmake -B build && cmake --build build     # the same build, without the tool
```

## Publish a module

A module of the marketplace is a [YUP module](module-format.md) with a
manifest of its own, in a repository of its author or kept in the marketplace.

```sh
yup module new acme_knobs     # the folder: header, source, manifest, README, LICENSE
yup module check acme_knobs   # its layout, its declaration and its manifest
yup publish acme_knobs        # the entry of the version, and the pull request that publishes it
```

- The name is the id of its vendor, alone or with an underscore and the rest:
  `acme_knobs` is a module of `acme`, and is linked as `acme::acme_knobs`. The
  first module of a vendor claims the id for its owners. `yup_` and the names
  of the modules of the framework are reserved.
- A version is a commit and the hash of its files. Once published it never
  changes: a fix is a new version, and `yup yank` marks one that should no
  longer be chosen.
- Every pull request is checked, built on the platforms the module supports
  and approved by a maintainer of the marketplace before it is merged.

The marketplace has the rules in full, in its
[contributing guide](https://github.com/kunitoki/yup-marketplace/blob/main/CONTRIBUTING.md).

## Scripts and agents

Every command prints one JSON document with `--json`, has documented exit
codes and never prompts when it is not on a terminal. `yup help --json`
describes the commands, `yup schema` prints the schemas of the formats, and
`yup mcp` serves the commands as tools of the
[Model Context Protocol](https://modelcontextprotocol.io).

The formats and every command are specified in the
[design documents](https://github.com/kunitoki/yup-cli/tree/main/docs/design)
of the tool.
