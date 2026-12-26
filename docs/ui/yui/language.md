# The `.yui` language

A `.yui` file describes an interface as text: how components paint
(`drawing` and `shader`), how they look in each state (`palette` and `style`),
and what the interface is made of (`tokens`, `component` and the root
instance). This page
is the reference of the syntax; the guides linked from each section describe
what the blocks do.

```yui
import "knob.yui";

palette Ember { colors: "#1b1b1e #ff8800 #f2efe9"; }

style {
    :root { palette: Ember; }
    .knob { drawing: Knob; }
}

tokens { property spacing: number = 8; }

component LabeledKnob : Column {
    property label: string = "VALUE";
    property alias value <=> knob.value;

    Slider { id: knob; class: knob; flexGrow: 1; }
    Label  { text: root.label; preferredHeight: 20; }
}

Row {
    gap: spacing;
    LabeledKnob { id: cutoff; label: "CUTOFF"; value <=> params.cutoff; }
}
```

## Files

A file is a sequence of blocks, in any order:

| Block | Holds | Guide |
|---|---|---|
| `import "path";` | The blocks of another file | [below](#imports) |
| `drawing Name { ... }` | Shapes painting a component | [Data-driven drawing](drawing.md) |
| `shader Name { ... }` | A GLSL shader and its inputs | [Shaders](shaders.md) |
| `palette Name { ... }` | A palette derived from source colors | [Stylesheets](styles.md#palettes) |
| `style { ... }` | Rules and `@keyframes` | [Stylesheets](styles.md) |
| `tokens { ... }` | Typed values shared by the document | [Tokens](documents.md#tokens) |
| `function name (a, b): expression;` | A formula the expressions of the document call | [Functions](documents.md#functions) |
| `machine name { ... }` | A named state with guarded transitions and an optional two-way model link | [State machines](documents.md#state-machines) |
| `component Name : Base { ... }` | A new component type | [Composite components](documents.md#composite-components) |
| `Type { ... }` | The root component instance, at most one per document, imports included | [Complete UIs](documents.md) |

Line comments (`// ...`) and block comments (`/* ... */`) can go anywhere
whitespace can. Names are case sensitive: component types start with an
uppercase letter (`Slider`, `LabeledKnob`), everything else is `camelCase`.
A name is declared once: a second `drawing`, `shader` or `component` of the
same name is reported as a problem, and so is a `property` declared again with
another type.

## Elements and properties

Every block other than `import` is an element with a body in braces. A body
holds properties, written `name: value;`, and child elements, written
`type { ... }`, in any order:

```yui
Column {
    gap: 4;                                                             // a property
    Slider { id: knob; value: 0.5; flexGrow: 1; }                       // a child element
    Label  { text: format ("%.2f", knob.value); preferredHeight: 20; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/language_elements_light.jpg#gh-light-mode-only" alt="A slider above a label showing its value" width="440">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/language_elements_dark.jpg#gh-dark-mode-only" alt="A slider above a label showing its value" width="440">
</p>

A property can be set once per element. Inside a `drawing` the children are
shapes and scopes (`circle`, `layer`, ...); in the instance tree and in
`component` blocks they are components, named by their registered type
(`Slider`, `Row`, ...) or by a `component` declared in the document. The
objects of a [3D scene](scenes.md) are such components too (`Scene3D`,
`Model3D`, `Light3D`, ...).

Two properties are special in the instance tree: `id` names an element so
expressions and C++ (`findById`) can reach it, and `class` gives it style
classes, separated by spaces or commas (`class: "knob large";`). Both are
names, written bare or in a string, not expressions: any other value is
reported as a problem and gives the element no id or no class.

Two more leave an element to the application: `custom` names the component it
creates in place of the one written, and `placeholder` the `drawing` a tool
paints it with, see
[Components created in C++](documents.md#components-created-in-c):

```yui
Component { custom: Scope; placeholder: ScopePreview; }
```

Most components simply parent their children, but a few take them in their own
way: `Viewport` makes its child the scrolled content, and `TabComponent` turns
each child into a page, with the child's `id` as the tab id and its `title` as
the text of the tab:

```yui
TabComponent {
    selectedTab: "mix";
    Column   { id: mix;  title: "Mix"; }
    Viewport { id: list; title: "List"; Column { height: 900; } }
}
```

Lists are filled from their `items` property (the items of a `TreeView` are
paths, `"Sources/main.cpp"` being an item inside another), or from what is
written in them: components are the rows of a `ListBox` and `TreeItem`
elements the items of a `TreeView`, see
[Over the records of a list](documents.md#over-the-records-of-a-list);
`Image` displays a raster or SVG file (`source`, `fitting`, `justification`,
`imageOpacity`), and `Window` can serve as the root element to carry window
metadata (`title`, `resizable`, `fullScreen`):

```yui
ComboBox { items: ["sine", "square"]; selectedId: 1; }
ListBox  { items: ["left", "right"]; selectedRow: 0; }
TreeView { items: ["Sources/main.cpp", "Sources/Editor.cpp", "README.md"]; }
Image    { source: "logo.svg"; fitting: ContentFit.scaleToFit; }
```

An element's values apply in the order its type declares the properties, base
types first, and `<=>` links after them, whatever the order in the document. A
property that constrains another therefore applies first:
`Slider { value: 1000; minimum: 20; maximum: 20000; }` sets the range before the
value.

## Values

A value is an expression of the [expression language](../../core/expressions.md),
with the [graphics types](../../graphics/expressions.md) available:

| Kind | Examples |
|---|---|
| Numbers, with units | `4`, `0.5`, `135deg`, `250ms`, `50%` |
| Booleans and strings | `true`, `false`, `"CUTOFF"` |
| Colors | `#ff8800`, `#ff880080`, `rgb (255, 136, 0)`, `colors.transparentBlack`, `palette.accent.darker (0.1)` |
| Enumerations | `StrokeCap.round`, `SliderType.rotaryVerticalDrag`, `Justification.center` |
| Graphics values | `bounds.center`, `rect (0, 0, 20, 20)`, `polar (bounds.center, r, a)`, `[10, 20]` and `[0, 0, 20, 20]` for a point and a rectangle |
| Arrays | `[0.25, 0.5]`, `["low", "high"]`, `lanes[0]`, `len (lanes)` |
| Operators and calls | `enabled ? 1 : 0.4`, `lerp (a0, a1, normalized)`, `min (width, height) / 2` |

Write enum literals without quotes, using the enum's full name, not the
property name. For example, use `type: LightType.point;` on `Light3D` and
`direction: FlexDirection.row;` on `FlexBox`. The same rule applies in styles and `set`
calls. Drawing expressions and handlers also require the type, for example
`cap: StrokeCap.round;` and `panel.moveFocus (FocusMove.first);`.

An expression reads the names around it: the properties of the component it
is written on (bare or prefixed by `self.`), `parent.`, the elements with an
`id`, `root` inside a `component` block, the document models and tokens,
`palette.` roles and the `theme.` ones. In the instance tree, a value that
reads anything is a [binding](reactivity.md), kept up to date while what it
reads changes.

A property that is an `integer` takes any number, cut to a whole one as
`int (...)` cuts it. The numbers of a model are never integers by type, so
`radioGroup: mode.group;` needs no cast.

The values of `style` and `palette` blocks are kept as written up to their `;`,
because some aren't expressions (`transition: bezelSize 150ms easeOut;`,
`drawing: Knob;`). They are compiled when the stylesheet applies them. The
`fragment` and the `material` of a `shader` block are kept as written too:
they are paths, in quotes.

## Declarations

`property` declares a typed value with an optional default expression. The
types are `number`, `integer`, `boolean`, `string`, `color`, `point`,
`rectangle`, `transform`, `font`, and an array of scalar types written `type[]`:

```yui
property bezelSize: number = 0.8;
property lanes: number[] = [0.25, 0.5];
property origin: point = point (1, 2);
```

An array holds one element type. Its elements are expressions, read with
`lanes[0]` and counted with `len (lanes)`, and an index outside the array
reads a zero value. `point` and `rectangle` values are written `point (x, y)`
and `rect (x, y, w, h)`, or as the array of their numbers, `[x, y]` and
`[x, y, w, h]`, and are stored as arrays of their components, so `<=>` links
and transitions see them change element by element. An array given to a
property of no type stays an array: declare the property a `point` or a
`rectangle` for it to be one. A `number[]` value is a point or a rectangle
where one is expected too. Read at an index, as in `[0.2, 0.5, 1][step]`, or
written inside an expression, `[a, b, ...]` is an array of numbers like any
other.

A `font` value can load a font file (TTF or OTF) with `font ("path")` or
`font ("path", height)`. A relative path is resolved against the folder of
the `.yui` file, and a file that can't be loaded gives the theme's default
font. Declare the font on a component and read it from its drawing by name:

```yui
component Title : Component {
    property titleFont: font = font ("fonts/Inter.ttf", 18);
    drawing: TitleText;
}

Title { titleFont: font ("fonts/Inter.ttf").withAxisValue ("wght", 700).withHeight (24); }
```

Font files load in component property values (instances, `component`
defaults, `tokens`, bindings), not in the property defaults at the top of a
`drawing`. A document loaded from embedded resources has no folder, so the
relative paths of its fonts resolve against the working directory.
The files a document reads through itself are found among the embedded
resources instead: the shaders of `shader` blocks, the files of `Image` and of
the `image` and `svg` elements of a drawing, and the models and textures
of a [3D scene](scenes.md#assets-and-hot-reload).

| Where | Declares |
|---|---|
| At the top of a `drawing` | An input the component, its parents or a stylesheet set ([Properties](drawing.md#properties)) |
| In a `shader` | An input of the shader, the member of its uniform block that has this name ([Properties and uniforms](shaders.md#properties-and-uniforms)) |
| In `tokens` | A value of the document root, read by bare name everywhere |
| In a `component` | A property of the new type, read inside as `root.name` |
| In a style rule | A default for the components the rule matches |

A `component` block also declares:

- `property alias name <=> id.property;`, exposing a property of a part;
- `signal name (argument: type, ...);`, a signal its parts emit with
  `root.name (...)`;
- `children;`, the place among its components where the children written at
  each use go, see [A place for children](documents.md#a-place-for-children).

## Scopes in drawings

`let name: value;` names a value for the elements after it, and
`repeat i in from .. to { ... }` draws what it holds once per integer from
`from` to `to - 1`, see [Scopes](drawing.md#scopes). A `let` only exists
inside drawings. A `repeat` among components makes the components it holds
once per integer, see [Repeating
components](documents.md#repeating-components), and `if (condition) { ... }`
makes them while its condition holds, see [Conditional
components](documents.md#conditional-components).

Inside a drawing, `drawing Name { ... }`, `pattern Name { ... }` and
`marker Name { ... }` define a drawing, a tile and a marker for the elements
after them, and `use Name { ... }` paints a drawing by name, see
[Reusing drawings](drawing.md#reusing-drawings) and
[Patterns and markers](drawing.md#patterns-and-markers). A `use` also paints a
`shader` of the document, or runs it in a filter, see
[Painting a shader](drawing.md#painting-a-shader).

## Bindings and handlers

`name <=> id.property;` links a property both ways to another, to a model
property (`value <=> params.cutoff;`) or to one element of a list
(`checked <=> seq.steps[i];`), see [Two-way
bindings](documents.md#two-way-bindings).

A property named after a signal is a handler: a call, either an action
registered by the application, a property to set or to edit as text, or a
signal of the enclosing component, a block of calls, or a condition written
`if (condition) statement else statement`. `(a, b) =>` names the signal's
arguments, and `changed property: handler;` runs a handler when a property
changes. Every component has signals for the pointer, the keys and what is
dropped on it, whose argument is an event read by its fields:

```yui
TextButton { text: "Reset"; onClick: action ("reset"); }
TextButton { text: "Mute"; onClick: set (params.mute, ! params.mute); }
Label      { text: "Cutoff"; onDoubleClick: edit (params.cutoff); }
Slider     { onValueChanged: (v) => root.onChanged (v); }
TextButton { onClick: { action ("save"); root.onDone (); } }
Slider     { changed value: (v) => action ("log", v); }
Component  { onPress: (e) => if (e.right) { take (); action ("menu", e.x, e.y); } else drag (self.opacity); }
```

`if` and `else` are keywords: a value can't start with them.

See [Handlers and actions](documents.md#handlers-and-actions),
[Input and behavior](input.md) and
[Editing a value as text](documents.md#editing-a-value-as-text).

## Imports

Use `import` to combine declarations into one document. To show a different
document at runtime, put a [PageSlot](documents.md#runtime-pages) in the
layout. Each page has its own root, styles, IDs and machines.

`import "path";` inserts the blocks of another file where it is written. Nested
imports resolve relative to the directory of the file importing them, and each
resolved path is imported once, the first time it is met, so shared files can
be imported from several places and cycles are harmless. `YuiLoader` resolves
the normalized path from the folder of the main file, or by name among embedded
resources (see [Hot reloading](hot-reload.md)), while
`YuiDocument::loadFromString` passes it to its import callback.

- A path starting with `/` is relative to the folder of the main file, whatever
  file imports it: `import "/parts/style.yui";`.
- The document has one root component with all it imports. A file with a root
  can be imported by one that has none, and a second root is an error, reported
  where it is written.
- A file importing the main file back imports nothing when the main file is
  loaded by a `YuiLoader`. A text given to `YuiDocument::loadFromString` has no
  path, so it is imported again, which is an error when it has a root.

## Errors

Syntax errors stop parsing at the first one, reported with its line and column,
prefixed by the import path when it is in an imported file:

```text
parts/style.yui:12:18: Expected ';'
```

Everything else is checked when the document is used: unknown component types
make loading fail, unknown properties and values that don't compile are
listed by `YuiDocument::getDiagnostics()`, and drawing errors name the path of
the element, as in `Knob/layer[0]/arc#value.to: Unknown symbol 'avv'`. The parser
records where each element and property is written (`ParseResult::sourceMap`),
so these problems carry a line and column too, the one of the value, the
declaration or the element they are about:

```text
style.yui:7:9: Unknown cursor 'finger'
```

## The document tree

`YuiParser::parse` turns the text into a `DataTree` of type `yui`, with one
child per block, the element types and property names as written, and the
values as their expression text. This tree is what the rest of YUI consumes,
so tools can create or edit interfaces without writing text.

`YuiWriter::write()` turns a parsed document, or any element of it, back into
text that parses to the same tree, so tools can load, edit and save `.yui`
files. Comments and the original layout are not preserved.

## See also

- [Complete UIs in `.yui`](documents.md) - loading documents, tokens,
  composite components, handlers and models.
- [Stylesheets](styles.md) - selectors, the cascade, palettes and
  transitions.
- [Data-driven drawing](drawing.md) - shapes, scopes and drawing
  properties.
- [Shaders](shaders.md) - the `shader` block and where a shader runs.
- [3D scenes](scenes.md) - the elements of a `Scene3D`.
- [Layout components](../component-layout.md#layout-components) - `Row`,
  `Column`, `Grid`, `Stack` and the item properties.
- [Hot reloading `.yui` files](hot-reload.md) - loading files and
  resources, and watching them while developing.
