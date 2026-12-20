# Tools for `.yui` files

`yup_yui_tool` checks `.yui` files outside the application: on the command
line, while building, and, [built for the web](#the-tool-for-the-web),
behind the diagnostics, completions and live preview of the VS Code extension.
It also renders documents to images, describes their layout, answers what an
[editor asks](#answering-an-editor) of a document being typed, imports SVG
artwork as drawings and gives all of this to [coding agents](#tools-for-agents).
The tool lives in `cmake/tools/yui_tool`, and loads documents with the same
`YuiDocument` and `YuiLoader` an application uses, so it reports what the
application would.

```sh
just yui_tool --help
```

builds it as `cmake/tools/yui_tool/build/yup_yui_tool` and runs it with the
arguments given. Every command takes `--help` too, which prints the usage of
them all. The tool sets itself up as an application does, default theme
included, but never opens a window, so it also runs on machines without a
display such as build servers. `yup_yui_tool --version` prints its version.

## Checking files

Supply model values for linked machines and page paths in the document's
[models file](#models). Checking loads the selected pages, not every path a handler
might compute. Check other routes with the corresponding model values.
Static previews settle visual animations without advancing machine timers
or dispatching completion handlers.

```sh
yup_yui_tool verify ui/main.yui ui/parts/style.yui
yup_yui_tool lint ui/main.yui
yup_yui_tool lint --strict ui/main.yui
```

`verify` reports the errors: what stops a document from loading, and what it
loads without, such as a binding to a property that doesn't exist. `lint`
reports the warnings too, for example a property set on a component that
doesn't declare it. Problems are written to the standard error, one per line:

```text
/project/ui/main.yui:12:9: error: Unknown component type 'Slidr'
/project/ui/parts/style.yui:4:5: warning: Undeclared property 'glow' on Slider
```

Imports resolve relative to the file, as `YuiLoader` resolves them, and a
problem in an imported file is reported at that file. The parser stops at the
first syntax error, so a file shows one syntax error at a time, then every
other problem once it parses.

A file without a root component, holding only what other files import (styles,
palettes, drawings, components), is valid: it is checked as the declarations of
an empty interface.

`verify` also loads what the document reads, with no GPU:

- every [`shader` block](shaders.md), used or not, compiling its GLSL. What
  the compiler says is reported at the block, on one line;
- the models, the textures and the material shaders of every
  [`Scene3D`](scenes.md), with the meshes its `Mesh3D` elements describe.

```text
/project/ui/main.yui:3:5: error: shader Crt: ShaderBundleCompiler: SPIR-V compilation failed for stage fragment: ERROR: 0:3: 'missingValue' : undeclared identifier
/project/ui/main.yui:8:14: error: The uniform block of the shader 'Crt' has no member 'gain'
/project/ui/main.yui:21:19: error: Model3D.source: the file 'models/knob.glb' can't be read
```

The shaders of a file of declarations are checked with the file importing it,
at their line in the imported file, since their paths are relative to the main
file.

| Exit code | Meaning |
|---|---|
| `0` | No error. Warnings don't fail `lint` unless `--strict` is given. |
| `1` | Errors were found (or warnings, with `--strict`). |
| `2` | The arguments are wrong, or a file can't be read. |

### Models

A binding like `value <=> params.cutoff` needs a model that the application
normally supplies in C++. To check or preview the document without running the
application, generate a models file next to it:

```sh
yup_yui_tool init-models ui/main.yui --format yaml
yup_yui_tool verify ui/main.yui
```

`init-models` writes `main.models.yaml` here. Omit `--format` or pass
`--format json` for `main.models.json`. It infers sample values from bindings,
or writes an empty `models` tree if none are needed. If errors remain after
inference, it reports them without writing. It won't overwrite a file or create a second
format next to the first. In VS Code, **YUI: Initialize Models** offers the
same choice using the current editor contents.

Commands and agent tools use the sole `.models.json` or `.models.yaml` sibling
with the document's base name, if present. Two siblings are ambiguous. Select
a file explicitly with `--models`, the agent's `models` argument or the
`yui.lint.models` setting to override discovery. An unreadable or invalid file
is an error, not a reason to try another file.

```sh
yup_yui_tool verify --models ui/models.json ui/main.yui
```

#### File format

Both formats store one `DataTree` of type `models`. Each immediate child's
`type` is a unique model name. Put values under that child's `properties`;
root properties are reserved for editor metadata such as `$ranges`.
The old compact format is no longer accepted. For example, replace
`{"params":{"cutoff":0.65}}` with:

```json
{
    "type": "models",
    "children": [
        { "type": "params", "properties": { "cutoff": 0.65 } }
    ]
}
```

A binding to a property the file doesn't list is then an error, which catches
misspelled names. Actions need no declaration, since they are looked up when
they run.

Keep arrays of primitive values in `properties`, even when empty. For a
`repeat track in session.tracks`, replace the old array of records with a
`tracks` child whose children are the records in order. A record can have
lists of its own. Here `steps` is an empty array and `clips` an empty list:

```yaml
type: models
children:
  - type: session
    properties: { tempo: 120, steps: [] }
    children:
      - type: tracks
        children:
          - type: track
            properties: { name: Kick, volume: 0.8, muted: false }
            children:
              - type: clips
                children: []
```

#### Using the same file in C++

Applications don't load sibling files automatically. Parse the text, validate
the tree with `YuiDocument::parseModels`, then bind the child before loading
the document. For the JSON example above:

```cpp
yup::var data;
if (auto result = yup::JSON::parse (modelsText, data); result.failed())
    return result;

auto models = yup::YuiDocument::parseModels (data);
if (models.failed())
    return yup::Result::fail (models.getErrorMessage());

auto params = models.getValue().getChildWithName ("params");
if (! params.isValid())
    return yup::Result::fail ("Missing params model");

yup::DataTreeBindingProvider provider (params);
yup::YuiDocument document;
document.setModel ("params", provider);
if (auto result = document.loadFromString (yuiText); result.failed())
    return result;
```

The document borrows the provider. Keep both alive while using the UI, with
the provider declared first so it outlives the document. For YAML, add the
`yup_yaml` module and use `yup::YAML::parse (modelsText, data)` instead.

### Machine readable output

`--json` prints the problems to the standard output instead, for editors and
scripts. The exit codes stay the same:

```json
{
    "diagnostics": [
        { "file": "/project/ui/main.yui", "line": 12, "column": 9, "severity": "error", "message": "Unknown component type 'Slidr'" }
    ]
}
```

`file` is the absolute path of the file the problem is in, `line` and `column`
start at 1 and are both 0 when the position isn't known, and `severity` is
`error` or `warning`.

`lint --stdin --path ui/main.yui` reads the text of the document from the
standard input rather than from the file, which doesn't have to exist, while
its imports are still read next to it. This is how an editor checks unsaved
changes.

### What the tool can't know

- Component types registered by the application with `ComponentTypeRegistry`
  are unknown to the tool, which only has the types of `yup_gui`,
  `yup_gui_widgets`, `yup_gui_code`, `yup_gui_dialogs`, `yup_renderer` and
  `yup_audio_gui`.
- The components an application creates for the elements written with
  `custom` aren't there either. Each is checked and shown as a
  [placeholder](documents.md#placeholders): a component of the type of its
  element, painted by the drawing it names with `placeholder`. What the
  element writes that this type doesn't declare isn't checked.
- What the application gives a component in C++ isn't there: the
  [audio components](../../audio/audio-gui.md#in-yui-documents) are checked
  and shown with no state.
- Values are checked against the default theme: properties an application adds
  to its own theme aren't there.
- Textures and the images of models are decoded as PNG, JPEG and WebP, the
  formats the tool links: an application linking others decodes more.

## Checking while building

`PRECOMPILE` asks `yup_add_yui_resources` to run `yup_yui_tool precompile`
for each `.yui` entry. It checks syntax and resolves imports from `FILES`,
without requiring sample models. Use it together with `VERIFY` to also
check the interface, bindings and assets. See
[embedding binary trees](hot-reload.md#embedded-resources) for the runtime trade-offs.

`yup_add_yui_resources` runs `verify` on the files it embeds when given
`VERIFY`, so an invalid file fails the build instead of shipping:

```cmake
yup_add_yui_resources (MyAppUi
    BASE_DIR "${CMAKE_CURRENT_LIST_DIR}/ui"
    VERIFY
    VERIFY_MODELS ui/models.json
    FILES
        ui/main.yui
        ui/parts/style.yui
    ASSETS
        ui/models/knob.glb
    SHADERS
        ui/fx/crt.frag)
```

The documents are loaded as the library will serve them: with the files the
call lists and no other, and their shaders compiled from their GLSL. So a file
a document imports or reads that is not listed fails the build, as a shader
that does not compile does, instead of being missing when the application
runs. Saving a file checks them again on the next build, without configuring
the project.

The tool is built for the host into the build tree by the first build, which
takes as long as building `yup_gui` with its theme, widgets, code editor and
dialogs, `yup_gui_markup`, `yup_renderer`, `yup_audio_gui` and the shader
compiler. See the
[CMake API](../../build-system/cmake-api.md#yup_add_yui_resources).

The same check is available on the command line:

```sh
yup_yui_tool verify --embedded-base ui --embedded embedded.txt ui/main.yui
```

`--embedded-base` is the folder the embedded paths are relative to, and
`--embedded` a text file listing them, one a line, a shader as the GLSL its
block names:

```text
main.yui
parts/style.yui
models/knob.glb
fx/crt.frag
```

```text
ui/main.yui: error: 'textures/wood.png' is read by 'main.yui' but is not embedded
```

Paths are compared exactly, their case included, as the embedded files are
found when the application runs.

## The schema

```sh
yup_yui_tool schema --output yui-schema.json
```

writes every component type a `.yui` file can name, as registered in
`ComponentTypeRegistry`, with the properties and signals it declares, the
palette roles and the names of the `colors.` constants. Editors build their completions from it:

```json
{
    "version": 1,
    "types": [
        {
            "name": "Slider",
            "base": "Component",
            "instantiable": true,
            "properties": [
                { "name": "value", "type": "number", "state": false, "styleable": false, "inherited": true, "readOnly": false },
                { "name": "dragging", "type": "boolean", "default": false, "state": true, "styleable": false, "inherited": true, "readOnly": true }
            ],
            "signals": [
                { "name": "onValueChanged", "description": "Emitted with the new value when the value changes", "arguments": [ { "name": "value", "type": "number" } ] }
            ]
        }
    ],
    "paletteRoles": ["background", "surface", "surfaceRaised", "outline", "text", "textMuted", "accent", "onAccent"],
    "namedColors": ["black", "white", "transparentBlack", "transparentWhite", "aliceblue", "..."]
}
```

- `properties` and `signals` are the ones the type declares itself. The others
  come from its `base`, which the root type doesn't have.
- An argument of a signal that is an object, as the event of `onPress`, lists
  its members as `fields`, each with a `name` and a `type`. A signal whose
  handler can take what it tells from the component has `canBeTaken`. See
  [Input and behavior](input.md).
- `description` tells what the type is, when the type says so, as the elements
  of a 3D scene do.
- `type` is `number`, `integer`, `boolean`, `string`, `color`, `point`,
  `rectangle`, `transform`, `enumeration`, `font`, `drawing`, `array` or `any`.
  An `array` has an `elementType` when its elements are typed, an
  `enumeration` lists its `values`, and a `drawing` is the name of a drawing
  or of a shader.
- The elements of a [3D scene](scenes.md), from `Scene3D` to `Material3D`, are
  types like the others, and so are the
  [audio components](../../audio/audio-gui.md#in-yui-documents), from
  `MidiKeyboard` to `CartesianPlane`.
- `default` is given when it can be written as a `.yui` literal, colors as
  `#rrggbbaa`.
- `state` marks a boolean usable as a pseudo-class in a selector (`:dragging`),
  `styleable` a property a stylesheet may set, and `inherited` a value that
  also applies to the descendants of the component it is set on.
- `version` changes when a field is removed or changes meaning, not when one
  is added, so readers ignore the fields they don't know.

## Rendering a preview

```sh
yup_yui_tool render ui/main.yui --output main.png
yup_yui_tool render ui/main.yui --output main.png --size 640x760 --theme light --models ui/models.json
```

draws the interface of a document into a PNG, without opening a window. The
size of the image, in logical pixels, is the first of:

1. `--size <width>x<height>`, each side from 1 to 4096;
2. the `width` and `height` the root component asks for;
3. `--default-size <width>x<height>`, for a caller with a size to offer when
   the document has none;
4. 640 by 400, or a smaller size when a declaration is shown alone.

`--scale` is the number of pixels per logical pixel, 2 by default so the image
is sharp on high density displays, and `--theme` is the mode of the default
theme, `dark` or `light`. The image is filled behind the interface with the
background of the palette its root is drawn with, the one of the theme unless
the document sets another. A document that sets its own palette looks the same
in both modes, unless the palette has a dark and a light version or the
document reads `theme.dark` (see [Palettes](styles.md#palettes)).

A container gives no size to a child that asks for none: a `Row` in a `Column`
needs a `preferredHeight` or a `flexGrow`, or it is laid out with no height
and nothing of it shows in the image.

What a file declares can be previewed too:

```sh
yup_yui_tool render ui/main.yui --output knob.png --drawing Knob
yup_yui_tool render ui/main.yui --output dial.png --as LabeledKnob
yup_yui_tool render ui/knob.yui --output knob.png --drawing Knob --as Slider
yup_yui_tool render ui/palette.yui --output palette.png --palette Ember
```

- `--drawing <Name>` shows the drawing **where the interface uses it**: the
  file is loaded as it is, and the image is the first component the drawing
  paints, with its paint margin. There the drawing has the palette, the style
  rules, the models and the kind of component it was made for, which a
  component standing in for them lacks.
- `--as <Type>` alone does the same for a component type, such as a composite
  declared with `component`: the image is the first one of the interface.
- `--drawing <Name> --as <Type>` shows the drawing alone, painting one
  component of that type in place of the interface. So is a drawing, or a
  type, the interface does not use: on a plain `Component`, given the first
  palette of the file, and at the size of the `viewBox` of the drawing when it
  sets one with plain numbers, else 200 by 200. A drawing reading the
  properties of a widget, such as the `value` of a `Slider`, then needs it as
  its host, which the tool says.
- `--palette <Name>` shows a few widgets and a swatch of each role in the
  palette.

A file without a root and without these options shows its first drawing, or
its first palette when it declares no drawing.

A part of the interface is drawn in place of all of it with:

- `--element <id|path>`, a component named by its id or by the path `inspect`
  gives it, with `--margin <pixels>` around it (8 when not given). It also
  picks another component a drawing paints than the first;
- `--region <x>,<y>,<width>,<height>`, in logical pixels of the interface.

`--guides <id|path>[,<id|path>...]` draws guides over the components named:
the bounds of each, the area it paints when it has a
[paint margin](styles.md), dotted, and its distances to the bounds of what
holds it. What a [`Scene3D`](scenes.md) shows is outlined where the scene shows
it: a part of the scene by the box around the meshes it draws, with its size in
the units of the scene, or by a cross where it is when it draws none, and a
component shown on a mesh by its bounds as the mesh shows them.

A [`Scene3D`](scenes.md) is drawn until it shows its final picture, for 64
frames at most, after which a warning tells that it is still changing. What is
animated is shown where it starts: a clip that plays, a shader given the time
and an animation are at their first frame.

The problems of the document are printed as for `lint`, its warnings included.
The image is still written when the document loads despite them.

| Exit code | Meaning |
|---|---|
| `0` | The image was written. |
| `1` | The document can't be loaded, there is nothing to render, or a `Scene3D` of the document can't be drawn. |
| `2` | The arguments are wrong, or a file can't be read or written. |
| `3` | There is no graphics device to render with. |

Rendering draws on the GPU, which `verify`, `lint` and `schema` never need. It
works on macOS, through Metal, with no display attached. On Windows it uses
Direct3D without a window. It isn't available on Linux yet, where OpenGL needs
a context that the tool doesn't create.

## Inspecting the layout

```sh
yup_yui_tool inspect ui/main.yui
yup_yui_tool inspect ui/main.yui --size 640x760 --models ui/models.json
```

prints the layout of a document as JSON, without drawing it, so it needs no
graphics device and works everywhere. It takes the options of `render` saying
what to show and how (`--size`, `--default-size`, `--theme`, `--models`,
`--drawing`, `--as`, `--palette`, `--element`), and exits with the same codes.
With `--element`, or a drawing or a type shown where the interface uses it,
`root` is that component alone with what it holds.

```json
{
    "file": "/project/ui/main.yui",
    "width": 640,
    "height": 400,
    "root": {
        "type": "Column", "path": "", "line": 3, "column": 1, "bounds": [0, 0, 640, 400],
        "children": [
            { "type": "Row", "id": "toolbar", "path": "0", "line": 6, "column": 5, "bounds": [0, 0, 640, 0] }
        ]
    },
    "warnings": [
        { "message": "Row #toolbar has no height, so nothing of it shows: inside a Row or a Column it needs a preferred size or a flexGrow", "path": "0", "line": 6, "column": 5 }
    ]
}
```

- A component has its `type`, its `id` when it has one, the `line` and `column`
  it was written at (and the `file`, for one of an imported file), its `text`
  when it has one, and `visible: false` when it is hidden.
- `bounds` are `[x, y, width, height]` in logical pixels, from the top left of
  the interface. A component with a paint margin also has `paintBounds`, the
  area it may paint.
- `path` names a component by its place among the `children`: `0/2` is the
  third child of the first child of the root.
- `warnings` tell what is laid out with no width or no height, or outside the
  interface. Once for a component, not again for what it holds. The elements
  of a 3D scene have no place in the layout, and no warning.

Only the components the document describes are listed. Those a widget creates
for itself are left out, and what they hold is listed in their place.

The layout is the one the interface settles in: its styles are brought up to
date with its size, and their transitions to their end.

## Answering an editor

An editor shows more of a document than its problems: its outline, what can be
written where the caret is, where a name is declared. The tool answers these in
JSON, so they are the same in every editor, and the [VS Code](#vs-code)
extension only passes them on:

```sh
yup_yui_tool outline ui/main.yui
yup_yui_tool complete ui/main.yui --at 42:17 --models ui/models.json
yup_yui_tool definition ui/main.yui --at 42:17
yup_yui_tool hover ui/main.yui --at 42:17
yup_yui_tool symbols ui/main.yui
yup_yui_tool signature ui/main.yui --source ui/parts.yui --at 5:24
```

`--at <line>:<column>` is a place of the file, both whole numbers from 1. The file is read
without being loaded, so these also answer for one that has errors, as a
document being typed has most of the time. The files it imports are read with
it. Give `--source` with a position to ask about an imported file in the
context of the main file.

`symbols` lists the `files` read, the `symbols` they declare and the
`references` to each declaration, excluding the declaration itself. Each
location has a `file` and a `range`. A declaration also has a `selection`
for its name. Editors use `complete`, `renamable` and `reservedNames` to
guard against partial or conflicting edits. `signature` gives the
`signatures` of the enclosing call and its zero-based `activeParameter`.

`outline` tells what the file is made of:

```json
{
    "file": "/project/ui/main.yui",
    "imports": [ { "path": "parts.yui", "file": "/project/ui/parts.yui", "range": [1, 9, 1, 18] } ],
    "symbols": [
        { "name": "Knob", "kind": "drawing", "range": [7, 1, 14, 2], "selection": [7, 1, 7, 13],
          "children": [ { "name": "ring", "kind": "property", "detail": "color", "range": [8, 14, 8, 18], "selection": [8, 14, 8, 18] } ] }
    ],
    "colors": [ { "range": [5, 37, 5, 44], "color": [0.106, 0.106, 0.118, 1.0] } ],
    "targets": [ { "id": "drawing:Knob", "label": "Drawing: Knob", "drawing": "Knob", "palette": "", "component": "" } ],
    "hosts": ["Component", "Button", "Slider"]
}
```

- A `range` is `[line, column, endLine, endColumn]`.
- The `kind` of a symbol describes the declaration, for example `drawing`,
  `component`, `property` or `function`.
- `colors` are the color literals, each with its red, green, blue and alpha
  from 0 to 1.
- `targets` are what `render` can show of the file: its interface, then the
  drawings, palettes and components it and the files it imports declare.
  `hosts` are the types a drawing can be shown alone as, which the 3D types
  are not.

`complete` lists what can be written at the place as `items`, each with a
`label`, a `kind` (`type`, `property`, `signal`, `keyword`, `element`, `value`,
`color`, `constant`, `field`, `drawing`, `shader` or `palette`) and, when
known, a `detail` and a `documentation`: the component types and the
properties and signals of the one the place is in, the elements and properties
of a drawing, the values of an enumeration, the drawings, shaders and palettes
declared, the properties of the shader a rule or a `use` names, the colors
after `palette.`, the tokens after `tokens.`, the properties of a model, the
fields of an event after the name its handler gives it, and the calls a block
of a handler holds.
Without `--models`, the editor commands use [models file discovery](#models).

`definition` answers the `file`, `line` and `column` what is named at the place
is declared at: a drawing, a shader (after `effect:`, `use` and `shader:`), a
component, a palette, a color of a palette, a token, an id, a custom member,
a function, a local name or the file of an import.
`hover` answers what the property or the signal a statement starts with is:
its `code`, its `text` and the `values` of an enumeration. On the name of a
shader it answers its block, and on the type a component starts with what the
type says it is. Both answer `{}` when there is nothing to tell.

## Tools for agents

A coding agent writing `.yui` files, such as Claude Code or GitHub Copilot,
can't see what it wrote. The tool gives it what `lint`, `inspect`, `render`
and `schema` give, as tools of the
[Model Context Protocol](https://modelcontextprotocol.io/):

| Tool | Answers |
|---|---|
| `yui_check` | The problems of a file and of the files it imports, and the models it binds to that its models file lacks. |
| `yui_inspect` | The layout, as `inspect` prints it, with the problems. Also where the elements of drawings land, and what pointer events did. |
| `yui_render` | A PNG of the interface, or of a drawing, a palette or a component of the file, with the problems. All of it, or a part drawn larger, under a grid, or next to a reference it is compared with. |
| `yui_schema` | What a file can name: the component types, the properties and signals of one, the elements of drawings, what styles take, the functions of expressions. |
| `yui_capture_preview` | A PNG of the live preview of VS Code as it is now, with the values of its models, a long list told by its length. Only the [extension](#vs-code) has it. |

The tools taking a `file` also take what `render` takes, under the same names:
`drawing`, `palette`, `as`, `size`, `theme`, `models`, and `scale` for those
giving an image (1 by default, 4 at most). A `drawing`, or a type given as
`as` alone, is shown where the interface uses it, and the answer names that
component as `use`. A drawing shown on a plain component that reads what it
lacks gets a `hint`. Without `models`, the tools use
[models file discovery](#models). Answers are
JSON on one line.

### The state shown

- `values` overrides live values: `{ "params": { "cutoff": 0.9 } }`.
  This compact form is for overrides, not the models file.
- `states` shows components as their `:hover` or `:pressed` rules style them,
  each named by its `id` or by the `path` `yui_inspect` gives it:
  `[{ "id": "play", "state": "hover" }]`. The focus can't be shown, as it
  needs a window.
- `events` plays pointer events, see [below](#playing-pointer-events).

`yui_inspect` and `yui_render` show the interface as it settles: its styles up
to date with its size and its states, and their transitions at their end.

### Looking closer

`yui_render` draws a part of the interface in place of all of it:

```json
{ "file": "ui/main.yui", "region": [320, 80, 160, 100], "scale": 4, "grid": 20 }
{ "file": "ui/main.yui", "element": "cutoff", "margin": 12, "scale": 8 }
```

- `region` is `[x, y, width, height]` in logical pixels of the interface.
- `element` is the `id` of a component, or its `path`, drawn with a `margin`
  around it (8 when not given). The answer tells the `region` that was drawn.
- `scale` goes up to 8 for a part. An image is at most 4096 pixels a side.
- `grid` draws lines that many logical pixels apart, each with the coordinate
  of the interface it is at, so places and sizes are read off the image, a
  part of the interface included.
- `guides` draws guides over the components it lists by id or path, as
  `--guides` does: their bounds, their paint margin and their distances to
  what holds them, and the parts of a scene where the scene shows them.

The interface is laid out at its size whatever part of it is drawn.

### Comparing with a reference

```json
{ "file": "ui/main.yui", "reference": "design/main.png" }
```

`reference` names an image of what the interface is meant to look like. The
image returned then holds three panels of the size of the render: the
reference, the render, and their difference, where what differs goes from
yellow to red as it differs more. They are side by side, or one above the
other for an interface wider than tall. The answer adds:

```json
"comparison": {
    "similarity": 0.953, "differentPixels": 0.081,
    "reference": [1280, 800], "resized": false, "stretched": false,
    "panels": ["reference", "render", "difference"], "arrangement": "column", "panel": [1280, 800],
    "worst": [ { "region": [320, 80, 160, 100], "error": 0.31 } ]
}
```

- `similarity` is 1 for two images that are the same. `differentPixels` is
  the share of the pixels a person would see differ.
- `worst` are the parts differing most, as regions to draw next with
  `region` and a `scale`, where the reference is compared part for part.
- A reference of another size is brought to the size of the render
  (`resized`), and `stretched` tells one of other proportions.
- An interface with no size of its own, and no `size` given, takes the size
  of the reference.
- The reference is a file inside the folder of the project, as `output` is.

The comparison is pixel by pixel: sharp text one pixel off scores badly, and
the difference panel tells that from a real difference better than the score.

### Saving the image

`output` names a `.png` file the image of `yui_render` or of
`yui_capture_preview` is also written to. It must be inside the folder of the
project, with no link on the way to it, its folders are made and a file there
is replaced. The image is still returned.

### Playing pointer events

```json
"events": [ { "id": "play", "type": "click" },
            { "id": "cutoff", "type": "drag", "by": [0, -40] },
            { "id": "cutoff", "type": "wheel", "delta": [0, 1] } ]
```

`events` are played in order before `yui_inspect` tells the layout or
`yui_render` draws. A `type` is `click`, `doubleClick`, `longPress`, `drag`,
`wheel`, `hover`, `press` or `release`, on a component named by its `id` or
its `path`. A long press is not waited for.
`at` is a point in the component, its middle when not given. A drag goes `by`
a distance or `to` a point of the component, and a wheel turns by a `delta`.

A click, a long press, a drag and a press take a `button`, `left` when not given, `right` or
`middle`, and the `modifiers` held, a list of `shift`, `ctrl`, `alt` and
`command`, which the [handlers](input.md) of the interface read. A `press`
holds its button until a `release`, so what is between them is shown pressed:

```json
"events": [ { "id": "knob", "type": "click", "button": "right" },
            { "id": "knob", "type": "drag", "by": [0, -40], "modifiers": ["shift"] },
            { "id": "pad", "type": "press", "at": [10, 10] } ]
```

An event goes where a pointer at that place would, so the answer tells what
it did:

```json
"events":  [ { "type": "click", "received": { "type": "ToggleButton", "id": "play", "path": "0/2" } } ],
"changed": { "params": { "playing": [false, true] } },
"actions": [ { "name": "started", "arguments": [] } ]
```

- `received` is the component that got the event. A `warning` tells when it
  is not the one named: another one is over it, or it is disabled or hidden.
- `changed` are the model values the events changed, each with the value
  before and the one after. Of a list, the elements that changed.
- `actions` are the `action ("name", ...)` the interface called, in order.
- An event changing the range of a [`repeat` of
  components](documents.md#repeating-components) has them made again before
  the next event, which can be on one of the new ones by its `path`.

The pointer stays where the last event left it, so the component under it is
drawn hovered. There are no key events, and a popup does not open, as both
need a window.

### Inside the layout

Two arguments of `yui_inspect`:

- `element` describes one component, named by its `id` or its `path`, with
  what it holds, in place of the whole interface.
- `drawings: true` adds, to each component a drawing paints, the elements of
  the drawing that have an `id`:

```json
"drawing": [ { "type": "arc", "id": "value", "line": 46, "bounds": [212, 96, 44, 44] },
             { "type": "rect", "id": "tick", "line": 51, "bounds": [200, 150, 68, 4], "rows": 12 },
             { "type": "text", "id": "caption", "line": 60, "bounds": [200, 160, 68, 16], "text": [222, 162, 24, 12] } ]
```

`bounds` are in the interface, under the transforms of the groups and the
viewports around the element, so they can be given to `yui_render` as a
`region`. An element inside a `repeat` covers all its copies and tells their
number as `rows`. A `text` also tells the area its glyphs cover.

### What a file can name

`yui_schema` answers from the tables the files are checked with, so it can't
tell what the tool does not accept:

| Arguments | Answers |
|---|---|
| none | The component types and the palette roles. |
| `type` | The properties and signals a type declares, with the `bases` declaring the others. `inherited: true` lists those too. |
| `topic: "drawing"` | The elements of a drawing: the geometry and the properties of each, what it can hold, and the paint every shape takes. |
| `topic: "styles"` | The declarations of a rule that are not properties, the pseudo-classes and the palette roles. |
| `topic: "expressions"` | The functions, the members and methods of each type, and the values of the enumerations. |
| `topic: "shaders"` | The `shader` block, where a shader is used, the types of its properties, a complete fragment and a complete material. |
| `topic: "scenes"` | The elements of a 3D scene, with a complete example. |

### The models a file lacks

When a file binds to models, or to properties, that its models file does not
declare, `yui_check` returns the missing entries as a native tree. Use it as
a new models file or merge the missing properties into the matching children
of an existing file:

```json
{
    "missingModels": {
        "type": "models",
        "children": [
            { "type": "seq", "properties": { "tempo": 0, "running": false, "steps": [false] } }
        ]
    },
    "errorsWithMissingModels": 0
}
```

Each has a sample value of the kind the file reads it as: a number, `false`,
`""`, or an array of one of these. `errorsWithMissingModels` is how many errors
the file still has once they are added, 0 when it then loads clean.

### Serving the tools

There are two ways to serve them. Both are listed in the `.mcp.json` at the root
of the project, which Claude Code and GitHub Copilot read:

```json
{
    "mcpServers": {
        "yui": { "type": "stdio", "command": "/path/to/yup_yui_tool", "args": ["mcp"] }
    }
}
```

`yup_yui_tool mcp` serves them by itself, on its standard input and output,
with no editor. Paths are relative to the folder it is started in, which the
files it reads and writes have to be inside of, with no link on the way.
`yui_render`
needs a graphics device, as `render` does, so it fails on Linux, where
`yui_inspect` still answers.

```json
{
    "mcpServers": {
        "yui": {
            "type": "http",
            "url": "http://127.0.0.1:7391/mcp",
            "headers": { "Authorization": "Bearer <token>" }
        }
    }
}
```

The [VS Code extension](#vs-code) serves them from the editor, with no native
tool to build: it checks the documents as they are in their editors, unsaved
changes included, and draws in its preview panel on every platform. It only
answers the requests sending its token, which its `YUI: Set Up Agent Tools`
command writes there, once git is known not to commit that file (see
[VS Code](#vs-code)).

## Importing an SVG

In Figma, select the artwork and **Copy as SVG**. In Illustrator, export the
selection as SVG, or copy it with SVG clipboard output enabled. In VS Code use
`YUI: Paste SVG as Drawing` for SVG text or `YUI: Import SVG as Drawing` for
an exported file. Keep layer IDs and groups when exporting so you can find
them by name. Outlining text preserves its shape but removes editable text.

Name the drawing and optionally search the group list by layer or ancestor.
Select the groups you also want as reusable [components](documents.md#composite-components).
Save the definitions together in a new file or insert them at the end of the
active `.yui` file. No root instance is added. For example, selecting `Power`
in a drawing named `Panel` gives you `Panel`, `PanelPowerFace` and `PanelPower`.
Use the component as often as needed:

```yui
Row {
    PanelPower { preferredWidth: 24; preferredHeight: 24; }
    PanelPower { preferredWidth: 48; preferredHeight: 48; }
}
```

The full drawing and each extracted drawing are independent copies. Colors
stay as exported unless you opt into color properties. Check YUI Output for
warnings about fonts, missing resources and groups that kept the original
viewBox. A flat SVG still imports as a drawing, but has no groups to select.
SVG does not carry over auto layout or control behavior.

When the SVG contains embedded raster images, **Extract Images** saves the
original bytes once per image in a new folder beside the document (for
example `Panel_assets/image1.png`). Keep that folder with the `.yui` file.
**Embed Images** keeps the document self-contained instead. Repeated uses
of the same image within a drawing share a single data URI. Both choices
keep the surrounding vector shapes, clips and filters editable.

From the command line:

```sh
yup_yui_tool import-svg logo.svg --name Logo --output ui/logo.yui
yup_yui_tool import-svg logo.svg --color-properties
yup_yui_tool import-svg panel.svg --name Panel --list-groups
yup_yui_tool import-svg panel.svg --name Panel --component-group 0/1 --output ui/panel.yui
```

`--list-groups` prints a JSON array of `key`, `label` and `name` records.
Use a key from the same SVG in place of `0/1`. Repeat `--component-group`
for more than one group. Without `--list-groups`, the tool writes the SVG
as a `drawing` of native elements, to the standard output
without `--output`. `--name` is the name of the drawing (`Imported` by
default), and `--color-properties` declares every color the SVG is painted with
as a `color` property, so the component styled with the drawing can change
them. What can't be painted exactly as the SVG is listed as warnings. This is
`YuiSvgImporter`, described in [Data-driven drawing](drawing.md).

For editor integrations, `--inspect-svg` returns JSON with `groups` and
`images`. Each image has a generated `name` and base64 `data`. Decode and
save those files in a new folder beside the document, then pass the folder's
relative path to `--image-folder` when converting the same SVG. This flag
only changes the generated references; the tool doesn't write image files.
Omit it to keep images embedded.

## The tool for the web

```sh
just yui_tool_wasm
```

builds the tool with Emscripten, whose SDK must be activated, as
`cmake/tools/yui_tool/build_wasm/yup_yui_tool.js` and `yup_yui_tool.wasm`. It is
the same tool as one module for every platform, which a host loads and calls
into instead of starting a process:

- an editor extension runs the commands with it. The module has no disk, so the
  host gives it the files, and gets back what the native tool prints. `render`
  is left to the native tool, the only one with an image file to write;
- a page runs the application of the module, which shows an interface live in a
  canvas: it answers the mouse and the keyboard, and is told what to show.

The module links the renderer, the glTF loader, the PNG, JPEG and WebP decoders
and the shader compiler, so it loads the [shaders](shaders.md) and the
[scenes](scenes.md) of a document as the native tool does: `lint` compiles
the GLSL of the `shader` blocks, materials included, and reads the models and
the textures. It links `yup_audio_gui` too, without the device settings that
need `yup_audio_devices` and its threads. The module is 22.9 MB as it is built by default, and 16.1 MB
without the shader compiler, which an option leaves out:

```sh
just yui_tool_wasm Release -DYUP_YUI_TOOL_WEB_SHADER_COMPILER=OFF
```

That module only loads the shaders a build compiled into `.ysl` bundles, and
reports those it is given as GLSL alone.

| Entry point | Purpose |
|---|---|
| `createYuiTool (options)` | Loads the module. With `noInitialRun` the application isn't started, and the module only runs commands. |
| `yuiToolAllocate (size)`, `yuiToolWriteFile (path)` | Give a file: its bytes are copied to the memory returned, then it is named with a path relative to the folder of the files. |
| `yuiToolRemoveFile (path)` | Forgets a file given before, which the host no longer has. |
| `yuiToolRun (arguments)` | Runs a command in the folder of the files. The arguments are a JSON array of strings, the result is the exit code, and the output goes to `print` and `printErr`. |
| `yuiToolMissingFiles ()` | Returns, as a JSON array, the files the documents loaded since the last call name and were not given: shader sources and the bundles compiled from them, models, textures. Each is the folder of its document followed by the path as the document writes it. The host gives those it has and runs again. |
| `yuiPreviewShow (path, drawing, palette, type, use, models, light)` | Shows a file in the canvas, or a drawing, a palette or a component type of it, once the application called `yuiPreviewReady`. `use` is the path of the component a drawing or a type is framed on. The outcome is given to `yuiPreviewShown`: the problems, the size the interface asks for, and the `uses` it can be framed on. |
| `yuiPreviewSetView (width, height)` | Lays the interface out at a size, gives the canvas the size of what is shown of it and draws it, so a canvas that changed size is never shown empty. `yuiPreviewFramed (x, y, width, height)` is called with that part first, and returns how many times larger it is seen. `yuiPreviewDrawn (problem)` is called once it drew, with why a scene could not be drawn, or an empty string. |
| `yuiPreviewSetGuides (on)`, `yuiPreviewSetCaret (line, column)` | Shows the guides over the interface, and tells where the caret of the editor is. |
| `yuiPreviewSetStats (on)`, `yuiPreviewStats ()` | Starts or stops measuring how long the components take to paint, and returns how the interface is drawn in three lines of text: the frames a second and the time painting one takes, the pixels and the GPU, and the components taking the longest. |
| `yuiAgentTools ()` | Returns the [tools for agents](#tools-for-agents) as JSON: `tools`, each with its `name`, `description` and `inputSchema`, `drawing`, the names of those only a page can run, and `instructions`. |
| `yuiAgentCall (name, arguments)` | Runs one of them on the files given, with its arguments as a JSON object. The answer is JSON: `text`, `isError`, and `image`, a PNG in base64 that is empty when the tool gives none. |

The module is built without threads (see `YUP_ENABLE_EMSCRIPTEN_THREADS` in the
[CMake API](../../build-system/cmake-api.md)), so it runs in pages that can't be
cross-origin isolated, which the webview of an editor is.

## VS Code

The `vscode-yui` extension in `modules/yup_gui_markup/tools/vscode-yui` adds `.yui`
support to VS Code:

- syntax highlighting, `shader` blocks included, and snippets, among them
  `shader`, `scene` and `model`;
- problems as you type, from `lint`, including those in imported files, in
  shaders and in models;
- completions, signature help, the outline, go to definition, hovers and color swatches, which
  are what the tool [answers an editor](#answering-an-editor);
- Peek Definition, Find All References, Go to Symbol in Workspace and Rename Symbol;
- `YUI: Open Preview`, a panel beside the editor running the interface, a
  drawing, a palette or a component of the file;
- `YUI: Import SVG as Drawing` and `YUI: Paste SVG as Drawing` for
  [drawings and components from SVG](#importing-an-svg);
- the [tools for agents](#tools-for-agents), once `YUI: Set Up Agent Tools` was
  run in a workspace.

Open the main `.yui` file to navigate its imports. In `cutoff.value`, F12 on
`cutoff` selects the `id` and typing `cutoff.` suggests its members. If two
open documents import a fragment and supply different definitions, VS Code
can show both destinations.

**Open all relevant entry points before renaming.** Search, references and
rename cover open documents and their transitive imports, not every file on
disk. F2 edits only unambiguous YUI symbols, not built-ins, paths or external
model keys. An unopened importer outside this set will not be updated.

```sh
just vscode_yui
```

builds the tool for the web, which needs the Emscripten SDK activated, packages
it with the extension and installs it. The extension holds no native binary, so
the same package works on every platform. The settings are `yui.lint.enabled`, `yui.lint.models`, the path of
the [models](#models) file of the workspace, `yui.files.readOutsideWorkspace`,
`yui.preview.size`, `yui.preview.theme`, `yui.mcp.enabled` and `yui.mcp.port`.

Documents are checked and shown as they are in their editors, so what is typed
counts before it is saved. The preview is live: the interface answers the mouse
and the keyboard, plays its transitions, and keeps the state of its components
while the document changes under it, as [hot reload](hot-reload.md) does in
an application, and while its theme is switched. The problems of the document
are listed under it.

What an application gives its components from C++ has no one to give it in the
preview, so the preview makes it up: a `SpectrumAnalyzer`, a `Spectrogram` and
a `KMeter` are fed a generated signal, so that a drawing or a shader made of
their levels is seen moving. A `MidiKeyboard` shows the keys held on it, and a
`TreeView` the `items` the document writes.

What a document reads beside its texts is given to the tool with it: the
sources of its shaders or the bundles compiled from them, its models with
their buffers and images, and its textures. They count for the problems, the
preview and the tools for agents, as they are in their editors while unsaved,
and again when they change in the workspace. A file over 16 MB, and what a
document reads beyond 64 MB together, is left out with a warning and counts
as missing. So does a file that is neither in the workspace nor in the folder
of the document, where it really is: a link leading elsewhere is not followed.
The `yui.files.readOutsideWorkspace` setting lifts that, for a font or an image
kept above the workspace. It is off by default and unsafe, as a document then
reads any file it names: it is ignored in a workspace that is not trusted, and
the tools for agents stay held to the workspace.

The preview draws a [`Scene3D`](scenes.md) with the
[raster tier](../../3d/platform-tiers.md) of the renderer, on WebGL 2: without
the temporal anti-aliasing, the ambient occlusion, the soft shadows and the
screen-space reflections the full tier adds on a desktop. A scene it can't
draw is listed with the problems of the document.

The toolbar of the preview chooses what it shows and how:

- **Show**: the interface, or one of the drawings, palettes and components the
  file and the files it imports declare;
- **as**: the component of the interface a drawing or a component is shown as,
  where it is used, or the type a drawing is shown alone as;
- **Size**: `Auto` shows an interface at the `width` and `height` its root
  sets, and otherwise at the size of the panel, `Panel` is always the size of
  the panel, both following it as it is resized, and a listed or typed size
  such as `640x400` is fixed;
- **Zoom**: `Fit` scales what is shown to the panel, up or down, and a
  percentage from 50% to 400% shows it at that scale. Either way it is drawn
  at the size it is seen at, not stretched;
- **Theme**: the default theme in its light or dark mode, or the one matching
  the editor while neither is pressed. It changes what the document takes
  from the theme: its palette where the document sets none, the version of a
  [palette declared for both modes](styles.md#palettes), and `theme.dark`;
- **Models**: edit the [models](#models) live, reset to the file's values or
  save the tree in its original format. Saving preserves nested records and
  ranges but may change formatting and remove YAML comments;
- **Guides**: the bounds of the components clicked in the preview, or of the
  one the caret of the editor is in, with their paint margin, dotted, and
  their distances to what holds them. While they show, a click picks a
  component instead of reaching the interface, with the shift key for several.
  In a [`Scene3D`](scenes.md) a click picks the part of the scene under it,
  outlined by the box around its meshes, or the component a mesh shows there:
  clicking that one again picks the part showing it;
- **Statistics**: how the interface is drawn, told once a second: the frames a
  second, the time painting one takes on the processor, how much of the panel
  the last one painted again, the pixels and the GPU it is drawn with, and the
  components taking the longest to paint. The times are measured by the
  `PaintProfiler` while this is on, and nothing is measured while it is off;
- **Refresh**: shows the document again.

The size and the theme are the two `yui.preview` settings, which the toolbar
writes.

`YUI: Set Up Agent Tools` turns `yui.mcp.enabled` on for the workspace and
adds the server to its `.mcp.json`, keeping what the file holds. The server
only listens on this machine, at `http://127.0.0.1:<yui.mcp.port>/mcp`, and
only answers the requests sending its token as `Authorization: Bearer <token>`:
the port can be reached by every user and program of the machine. The token
is made once, kept in the secret storage of VS Code and written to `.mcp.json`
as the `headers` of the server, so that file is made readable by its owner
only.

The token is a secret and `.mcp.json` is a file projects commit, to share
their servers. So the extension asks git about the file before it writes the
token to it:

- a file git neither tracks nor ignores is first ignored for your clone only,
  by a line naming it in `.git/info/exclude`, which is never committed. The
  `.gitignore` of the project is left alone;
- a file git already ignores is written;
- a file git tracks, or that a rule of the project keeps from being ignored
  (`!.mcp.json`), is left as it is, as is one git could not be told to ignore.
  The extension tells so, and offers to copy
  the entry of the server, token included, for you to add to your own agent
  configuration, which is outside the repository;
- outside a git repository the file is written, and keeping it out of version
  control is left to you.

Both agents have a command adding a server to your own configuration:

```sh
copilot mcp add --transport http --header "Authorization: Bearer <token>" yui http://127.0.0.1:7391/mcp
claude mcp add --transport http yui http://127.0.0.1:7391/mcp --header "Authorization: Bearer <token>"
```

A `.mcp.json` listing the server without its token is brought up to date in
the same way when the server starts, and the agents started before that need
to read it again. One that is tracked is told about until the entry of the
server is taken out of it.

The server only reads the files of the workspace: a document importing a file
outside of it is checked without that file. The models of the
`yui.lint.models` setting are read wherever they are. It writes one kind of
file, the `.png` a call names as [`output`](#saving-the-image), inside the
workspace, and is only served from a workspace that is trusted. Each window
serving a workspace needs a port of its own, which the command finds when the
one set is taken. A tool that draws opens the preview panel beside the editor
when it is closed, and leaves what it shows alone. Without a `theme`, it draws
in the one the preview shows.

There is no formatter yet: writing a document back from its tree would lose
its comments.

## Testing the tool

```sh
just yui_tool_test
```

builds the tool and runs `cmake/tools/yui_tool/tests/test_cli.py` against it.

```sh
just yui_tool_wasm_test
```

builds the tool for the web and runs `cmake/tools/yui_tool/tests/test_web.js`
with Node, which loads the module and runs the commands the way an editor does.

```sh
just vscode_yui_test
```

checks the types of the extension, then runs its tests that need no editor:
those of the server its tools for agents are reached through and of its token,
of the file holding that token being kept out of the commits, of the files
given to the tool, of the problems several documents tell of a file, of the
columns of the tool as an editor counts them, of the grammar and of the
snippets.

## See also

- [The `.yui` language](language.md) - the syntax the tool checks.
- [Complete UIs in `.yui`](documents.md) - models, actions and diagnostics.
- [Hot reloading `.yui` files](hot-reload.md) - embedding files with
  `yup_add_yui_resources`.
- [Shaders](shaders.md) and [3D scenes](scenes.md) - what `verify` loads and
  `render` draws of them.
