# Complete UIs in `.yui`

A `.yui` document can describe a whole interface: the component tree with its
layout, reusable composite components, shared tokens, event handlers and the
application data the widgets edit. `YuiDocument` loads such a document and
gives back a live component tree.

```yui
tokens { property spacing: number = 10; }

component LabeledKnob : Column {
    property label: string = "VALUE";
    property alias value <=> knob.value;
    signal onChanged (value: number);

    Slider { id: knob; sliderType: SliderType.rotaryVerticalDrag; flexGrow: 1; onValueChanged: root.onChanged (value); }
    Label  { text: root.label; preferredHeight: 24; }
}

Row {
    padding: spacing;
    gap: spacing;

    LabeledKnob { id: cutoff; label: "CUTOFF"; value <=> params.cutoff;
                  onChanged: action ("changed", "Cutoff", value); }
    TextButton  { text: "Reset"; onClick: action ("reset"); }
}
```

## Loading a document

```cpp
#include <yup_gui_widgets/yup_gui_widgets.h> // the widgets the document writes
#include <yup_gui_markup/yup_gui_markup.h>

YuiDocument document;
document.setModel ("params", paramsProvider);
document.setAction ("reset", [this] (const Array<var>&) { resetParams(); });

const auto result = document.loadFromString (text, [&] (const String& path) -> std::optional<String>
{
    return folder.getChildFile (path).loadFileAsString();
});

if (result.wasOk())
    addAndMakeVisible (*document.getRoot());
```

`loadFromString` parses the text and its imports, builds the stylesheet of its
`palette` and `style` blocks, creates the components and attaches the
stylesheet to the root. The document owns the components: keep it alive as long
as the root is shown, and lay the root out like any other child.

When the text has a syntax error, an invalid stylesheet or an unknown component
type, the interface already loaded is kept, so a live editor keeps showing the
last good version, and the failed result carries the error with its location.
Values that can't be applied, such as an unknown property, don't make loading
fail. Both are listed by `getDiagnostics()`, each a `DataTreeDiagnostic` holding the
message, the import path (empty for the main text), the line and the column:

```cpp
for (const auto& problem : document.getDiagnostics())
    editor.setErrorLine (problem.line - 1, true); // lines and columns start at 1

DBG (DataTreeDiagnostic::join (document.getDiagnostics())); // "style.yui:7:9: Unknown cursor 'finger'"
```

Style rules are checked when they start matching, so a `:hover` rule with a bad
value is only met once the pointer is over a component. Such late problems are
added to the list and reported to `YuiDocument::Listener::documentDiagnosed`,
once each, while the problems of a load come with `documentLoaded`.

Elements with an `id` are found from C++ with `findById`. Only the IDs of the
document itself are visible, not those inside `component` blocks:

```cpp
if (auto* cutoff = document.findById ("cutoff"))
    cutoff->setProperty ("label", "FREQ");
```

## Showing a document

`YuiView` is a component owning a document and a [`YuiLoader`](hot-reload.md)
filling it. After each load the root is its child, filling its bounds, so the
interface follows the size and the enabled state of the view, and a root
replaced by a reload takes the place of the previous one:

```cpp
YuiView view;
view.getDocument().setModel ("params", paramsProvider);
view.getLoader().loadFile (folder.getChildFile ("ui.yui"));
addAndMakeVisible (view);

enabledToggle.onClick = [&] { view.setEnabled (enabledToggle.getToggleState()); };
```

To host the root another way, a `YuiDocument::Listener` hears about every load,
successful or not, including the loads of undo and redo, and about each time
the interface is built again without one, for a change made to its tree or to
the range of a [`repeat`](#repeating-components).

## Reloading

Loading again updates the interface in place, which makes live editing cheap
and safe for the application:

- Elements are matched by `id`, then by type and position, so the components
  still in the document are kept with their pointers. A pointer from
  `findById` stays valid across reloads as long as its element is there.
- A constant value written the same way as before isn't set again, so what the
  user changed since, such as a dragged slider, is kept. Change the text of a
  value to apply it again.
- Expressions, `<=>` links and handlers are always applied again.
- A value the document no longer writes goes back to what a new component has,
  and the components of removed elements are destroyed.
- Changing the type of an element creates a new component.
- The stylesheet is kept when the `style`, `palette`, `drawing`, `shader` and
  `keyframes` blocks are unchanged, the `tokens` and `component` blocks still
  declare the same properties with the same types, and each of these blocks is
  still at the same place among the blocks of the document: running transitions
  and animations go on, and a class changed by the reload transitions as it
  would from code. What else a `tokens` or `component` block holds, the value of
  a token or the components a `component` is made of, can change too. Any other
  change to these blocks restyles the interface from scratch.

Reloads can be undone. With an `UndoManager` set, each successful load is one
transaction, and undoing it loads the previous document in place:

```cpp
document.setUndoManager (&undoManager);
document.loadFromString (editedText);

undoManager.undo(); // back to the previous document, keeping the components
```

`YuiTreeDiff::apply` is the patch behind this, usable on its own to update any
`.yui` tree from another, optionally recording the changes in an
`UndoManager`.

The loaded tree, `document.getTree()`, can also be changed in place, as a
visual editor does to write an edit without going through the text. The
interface is built again once the changes are over, from the message loop,
whatever their number, and the listeners are told as for a load. A tool or a
test with no message loop calls `document.applyPendingChanges()` to have it
done at once. The stylesheet is kept as it is by a reload, so an edit that
leaves the style alone restarts no transition. Problems found after an element
was added, removed or moved this way have no line and column until a text is
loaded again, and until then each change makes the stylesheet again.

To load from files, reload when they change on disk, or load files embedded in
the binary, use a `YuiLoader`, see [Hot reloading](hot-reload.md).

## Reading files through the document

A document also reads the files its elements name: the shaders of `shader`
blocks, the images, the models and the textures of a [3D scene](scenes.md). They are read
through the document, so they come from where its text comes from, and code
reads its own files the same way:

```cpp
// From anything that has a component of the document
if (const auto bytes = YuiDocument::readAssetFor (&component, "tables/curve.bin"))
    load (*bytes);

// Reading again when the file changes
struct CurveUser : YuiDocument::Listener
{
    void documentLoaded (YuiDocument&, const Result&) override {}

    void documentAssetChanged (YuiDocument& document, const String& path) override
    {
        if (path != "tables/curve.bin")                 // the path as it was read
            return;

        if (const auto bytes = document.readAsset (path))
            load (*bytes);
    }
};
```

- `readAsset (path)` asks the asset reader of the document first, which a
  `YuiLoader` installs to serve its files, its overrides and its embedded
  resources. Else it reads the file: an absolute path as it is, a relative one
  under the folder of the main file, then under the working directory.
- `setAssetReader()` serves files from anywhere else, an archive for example,
  for a document loaded without a `YuiLoader`. Returning nothing leaves the
  file to be read as usual.
- `getAssetFile (path)` is the file a path stands for, for what has to follow
  the references of a file. It is no file for a document loaded from embedded
  resources.
- `notifyAssetChanged (path)` tells the listeners that a file changed. A
  `YuiLoader` calls it for the files it watches, and then loads the document
  again. Call it yourself for what nobody else watches.

## Tokens

A `tokens` block declares typed values shared by the whole document:

```yui
tokens {
    property spacing: number = 10;
    property rowHeight: number = 24;
}
```

Any element reads a token by its bare name, as in `gap: spacing;`, unless it
has a property of the same name. Tokens are properties of the root component,
so changing one from C++ updates everything reading it:

```cpp
document.getRoot()->setProperty ("spacing", 16);
```

Style rules read them too, so a document keeps its sizes and colors in one
place:

```yui
tokens {
    property spacing: number = 12;
    property radius: number = 14;
    property brand: color = #ff8800;
}

style {
    TextButton { cornerRadius: radius; }
    .brand     { backgroundColor: brand; textColor: #1b1b1e; }
}

Row {
    gap: spacing;

    TextButton { text: "Open"; flexGrow: 1; }
    TextButton { text: "Save"; flexGrow: 1; }
    TextButton { text: "Export"; class: brand; flexGrow: 1; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/documents_tokens_light.jpg#gh-light-mode-only" alt="Three buttons whose gap, corner radius and one color come from the tokens of the document" width="560">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/documents_tokens_dark.jpg#gh-dark-mode-only" alt="Three buttons whose gap, corner radius and one color come from the tokens of the document" width="560">
</p>

## Functions

A `function` statement names a formula the expressions of the document use
more than once:

```yui
tokens { property unit: string = "dB"; }

function decibels (level): lerp (-60.0, 6.0, level);
function readout (level): format ("%.1f ", decibels (level)) + unit;

style {
    Slider { trackWidth: 4 + (decibels (value) + 60) / 11; }
}

Row {
    Slider { id: gain; value: 0.25; flexGrow: 1; }
    Label  { text: readout (gain.value); }
}
```

- It is a name, parameters and one expression of them:
  `function name (first, second): expression;`, among the blocks of a
  document. A file that is imported brings its functions with it.
- It is called from any expression of the document: a property or a binding
  of a component, a handler, a rule of the stylesheet, a drawing.
- It is no code of its own: where it is called, the call is replaced by its
  expression, with the arguments in place of the parameters. So it is worth
  whatever its expression is, a number, a text or a color, and what it reads
  besides its parameters, as the token `unit` above, is read where it is
  called and followed as if it were written there.
- A function calls the others, not itself. One given the name of a built-in
  function is called in its place.
- A call giving another number of arguments than the function takes is
  reported where it is written.

From C++, `PropertyFunctions` holds such functions and `attachTo()` gives them
to a component and to what it holds, with no document:

```cpp
yup::PropertyFunctions::Ptr functions = new yup::PropertyFunctions();
functions->add ("decibels", { "level" }, "lerp (-60, 6, level)");
functions->attachTo (editor);
```

## Composite components

A `component` block declares a new type made of other components:

```yui
component LabeledKnob : Column {
    property label: string = "VALUE";
    property alias value <=> knob.value;
    signal onChanged (value: number);

    class: labeled;
    gap: 2;

    Slider { id: knob; ... }
    Label  { text: root.label; }
}
```

- An instance *is* a component of the base type (here a `Column`), with extra
  properties, so stylesheets match it as `LabeledKnob` or `Column`, and C++
  reaches it as a `ColumnComponent`.
- `property name: type = default;` declares a typed property, such as a
  `number`, `integer`, `boolean`, `string`, `color`, `point`, `rectangle`,
  `transform`, `font`, `drawing` (the name of a drawing or of a shader),
  `any`, or an array of expression types (`number[]`, `transform[]`, ...). Inside the block it is read as
  `root.label`; from outside it is set like any other property.
- `property alias value <=> knob.value;` exposes a property of a part under a
  new name, with the type of the original.
- `signal onChanged (value: number);` declares a signal, emitted by a handler
  inside the block and handled where the component is used.
- Inside the block, `root` is the instance and the IDs are private: every
  instance has its own `knob`, and the document can't see it.

Where the component is used, values override those written in the block,
classes add to the block's, and children are added after the block's own:

```yui
LabeledKnob { label: "RESO"; class: accent; value <=> params.resonance; }
```

### A place for children

`children;` in the block says where the children written at each use go,
instead of after the block's own:

```yui
component Section : Column {
    property title: string = "";

    Label { text: root.title; }
    Row { gap: 8; children; }
}

Section {
    title: "Filter";

    Slider { id: cutoff; }
    Label  { text: format ("%.2f", cutoff.value); }
}
```

- It is written once, among the components of the block: in the block itself
  or in any component it holds, also inside a `repeat` or an `if`, which makes
  the children as many times, or only while the condition holds: they are
  nowhere else meanwhile.
- The children stay those of the document: their IDs are seen where the
  component is used (`cutoff` above), and `root` is not the `Section`. Made
  once a turn by a `repeat`, they have the IDs of their turn, as everything a
  `repeat` makes: they read one another, and are not seen from outside.
- A component made of another one passes its children on by writing
  `children;` among the children of that one:
  `component Card : Section { title: "Card"; children; }`.

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/documents_composite_light.jpg#gh-light-mode-only" alt="Three instances of a composite component made of a rotary slider and a label" width="560">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/documents_composite_dark.jpg#gh-dark-mode-only" alt="Three instances of a composite component made of a rotary slider and a label" width="560">
</p>

`document.findTypeInfo ("LabeledKnob")` returns the declared type, to list its
properties and signals from C++.

## Handlers and actions

A property named after a signal is a handler, run every time the signal is
emitted. It holds one call, a block of calls run in order, or a condition
choosing between them:

```yui
TextButton { text: "Reset"; onClick: action ("reset"); }
TextButton { text: "Mute"; onClick: set (params.mute, ! params.mute); }
Label      { text: "Cutoff"; onDoubleClick: edit (params.cutoff); }
Slider     { onValueChanged: action ("changed", "Cutoff", value); }
Slider     { onValueChanged: (v) => root.onChanged (v * 100); }
TextButton { onClick: { action ("save"); root.onDone (); } }
Slider     { onValueChanged: (v) => if (v > 0.9) action ("hot"); else action ("fine"); }
```

- `action ("name", arguments...)` runs the function registered with
  `setAction`, passing the values of the arguments. With no arguments, the
  action receives the arguments of the signal instead.
- `set (element.property, value)` writes a property, with no code in the
  application: one of an element, as `knob.value` or `self.text`, or one of a
  [model](#models), as `params.mute`. The value is an expression, converted to
  the type of the property. A model takes the write as a gesture of its own,
  so a host records it and it is undone in one step.
- `edit (element.property)` opens a text editor to type the value of a
  property, see [Editing a value as text](#editing-a-value-as-text).
- `field.focus ()` and `panel.moveFocus (FocusMove.next)` move the
  [keyboard focus](input.md#keyboard-navigation).
- `root.signal (arguments...)` or `id.signal (...)` emits a signal declared by
  a `component` block, converting the arguments to the types it declares.
- `(a, b) => call` names the arguments of the signal, in order. The names hide
  the properties of the component with the same name, and a handler may name
  fewer arguments than the signal has.
- `{ call; call; }` runs each call in order, `{ }` does nothing. The `;` after
  a block is optional.
- `if (condition) statement else statement` runs one statement or the other,
  each a call, a block or another `if`. The condition is a boolean expression
  evaluated when the signal fires, and the `else` is optional.
- `take ()`, `pass ()`, `drag (...)` and `startDrag (...)` are the calls of the
  pointer, key and drop signals, see [Input and behavior](input.md).

Arguments are expressions evaluated when the signal fires, against the
component the handler is written on, so `value` above is the slider's current
value. Actions are looked up when they run, so they can be registered before or
after loading.

| Component      | Signal                  | Arguments          |
|----------------|-------------------------|--------------------|
| any            | `onPress`, `onDrag`, `onRelease`, `onClick`, `onDoubleClick` and the other [input signals](input.md#the-signals-of-every-component) | an event |
| `TextButton`   | `onClick`               |                    |
| `ToggleButton` | `onClick`               |                    |
| `SwitchButton` | `onClick`               |                    |
| `Slider`       | `onValueChanged`        | `value` (number)   |
| `TextEditor`   | `onTextChange`          |                    |
| `TextEditor`   | `onReturnKey`           |                    |
| `TextEditor`   | `onEscapeKey`           |                    |
| `TextEditor`   | `onFocusLost`           |                    |
| `ComboBox`     | `onSelectedItemChanged` |                    |
| `ListBox`      | `onSelectionChanged`    |                    |
| `TabComponent` | `onTabChanged`          | `tab` (string, id) |

Every component has the signals of the pointer, the keys and what is dropped
on it, each emitted with an event: see [Input and behavior](input.md). A
button keeps its own `onClick`, which has no event. The handler of
`onDoubleClick` runs in place of what the component does itself on a double
click, so a `Slider` with one no longer goes back to its default value, unless
the handler calls `pass ()`. None runs while the component is disabled. A
single line `TextEditor` keeps Return and Escape only while `onReturnKey` and
`onEscapeKey` have a handler.

`changed property: handler;` runs a handler whenever a property of the element
changes, from the user, code or a binding, with the new value as its argument:

```yui
Slider { id: cutoff; changed value: (v) => action ("log", v); }
Label  { changed text: { action ("textChanged"); } }
```

```cpp
document.setAction ("changed", [this] (const Array<var>& args)
{
    status.setText (args[0].toString() + " changed to " + args[1].toString());
});
```

An action can change the tree of the document: the change is applied once the
handler is over (see [Reloading](#reloading)). Don't load a document again
synchronously from inside an action: it ends the handler, whose calls left are
not run, and the component emitting the signal may be destroyed while it runs.

## Two-way bindings

`x <=> a.b;` links two properties both ways. The property first takes the value
it is linked to, then a change on either side is copied to the other:

```yui
Slider { id: fine; }
Slider { value <=> fine.value; }
```

Unlike the one-way bindings described in [Reactive
bindings](reactivity.md), a link is not broken when either property is
written: dragging either slider moves the other. It goes away with either
component.

The other side can be one element of a list, as in
`checked <=> seq.steps[2];`. The index is any expression, read once when the
link is made, and a change of the property replaces that element only. An
index outside the list links to nothing.

## Models

A model exposes application data to the document under a name, so widgets bind
to it like to any other element:

```yui
LabeledKnob { value <=> params.cutoff; }
Label       { text: format ("cutoff %.0f%%", params.cutoff * 100); }
```

A model is a `BindingProvider`: a set of typed values that can be read, written
and observed. `DataTreeBindingProvider` exposes the properties of a `DataTree`,
typed from the values it holds when it is created. A value holding an array
becomes an array property, of the type its elements share, read with
`params.names[0]` and `len (params.names)`:

```cpp
DataTree params ("params");
UndoManager undoManager;

{
    auto transaction = params.beginTransaction();
    transaction.setProperty ("cutoff", 0.65);
    transaction.setProperty ("resonance", 0.3);
}

DataTreeBindingProvider provider (params, &undoManager);

YuiDocument document;
document.setModel ("params", provider);
```

Set models before loading. The data lives outside the document, so values
survive any reload, even one that creates the components again, and changes
made to the tree by anything else, such as undo or loading a preset, show up in
the UI immediately.

A provider can also expose values it does not list, such as the ones it only
finds by name or makes when they are first asked for. A link, a handler or an
expression naming `params.cutoff` asks the provider's `findProperty` for
`cutoff` when `getProperties` does not list it, and the model keeps what it
finds from then on.

A press on a component linked to the model starts a *gesture*, which ends on
release. Any other change, from the keyboard, the mouse wheel or code, is a
gesture of its own. `DataTreeBindingProvider` starts a new undo transaction for
each gesture, so `undoManager.undo()` reverts a whole knob drag, or one arrow
key step, at once. Other providers can use gestures to tell a host a parameter
is being automated.

### Audio parameters

In a plugin editor, `AudioParameterBindingProvider` (in `yup_audio_gui`)
exposes the parameters of a processor, each named after its ID and holding its
real value:

```cpp
MyEditor (MyProcessor& processor)
    : params (*this, processor.getParameters())
{
    startParameterListening (processor);
    document.setModel ("params", params);
}
```

```yui
Slider { minimum: 20; maximum: 20000; skew: 0.25; value <=> params.cutoff; }
```

A drag, a key press or a wheel step becomes a change gesture of the parameter,
so the host records automation, and changes made by the host or the audio
thread reach the UI on the editor's parameter dispatch. Writes and gestures on
read-only parameters, such as meters, are ignored. Give a slider the range of its parameter with `minimum`,
`maximum`, `interval` and `skew`; `minValue` and `maxValue` are the thumbs of a
two-value slider, not its range.

## State machines

A top-level `machine` exposes one read-only string on the document root.
Use `root.job` in expressions and `:root[job=busy]` in selectors. The state
name is separate from the value stored by the application.

```yui
machine job {
    initial: idle;
    value <=> work.phase;

    state idle {
        value: 0;
        transition busy {
            event: start;
            when: work.ready;
            onTransition: action ("submit");
        }
    }
    state busy {
        value: 1;
        onEnter: action ("started");
        onExit: action ("stopped");
        transition idle { when: work.cancelled; }
        transition done { finished: lamp.pulse; }
    }
    state done {
        value: 2;
        transition idle { after: 2s; }
    }
}

style {
    :root[job=busy] #lamp { animation: pulse 400ms easeInOut 2 AnimationDirection.alternate; }
    @keyframes pulse { from { opacity: 0.4; } to { opacity: 1; } }
}

Row {
    TextButton { text: "Run"; onClick: send ("job", "start"); }
    Label { id: lamp; text: root.job; }
}
```

Register `work` with `setModel` before loading. A linked machine requires
one distinct literal per state, all booleans, integers or strings. A number
must match an integer exactly. For a local machine omit the link and the
state values. Names must not hide root properties or tokens.

The model selects a state directly, including on undo. An unmapped value
produces a diagnostic without rewriting the model. On load the machine
uses the mapped value, otherwise its previous state if still present, or
`initial`. It follows guard-only transitions silently: no handlers or
writes, even if that leaves the displayed name different from the model.

Each transition names its destination. The first eligible one in source
order wins. A transition to the current state does not re-enter it.

| Trigger | When it is considered |
|---|---|
| `when: expression;` alone | On entry or a change to an input of the guard |
| `event: start;` | When a handler calls `send ("job", "start")` |
| `finished: lamp.pulse;` | When that component's finite named animation ends naturally |
| `after: 500ms;` | After the state has accumulated that much UI frame time |

Use at most one of `event`, `finished` and `after`. Any can have a `when`
guard. An event or completion is consumed even if the guard is false.
A deadline stays eligible until the guard becomes true or the state changes.

A local transition first asks the linked model to accept the destination.
It then runs `onExit`, runs `onTransition`, publishes the new name and runs
`onEnter`. A direct model change skips the edge action and does not echo
the write. These handlers use the same calls, conditions and blocks as
button handlers. Their writes are ordinary model edits, not one undo step.
Changes they cause are queued in order. Once the queue drains, a machine
that received model changes follows the model's current value, even if an
earlier event overwrote a queued value. A chain exceeding 16 transitions
stops with a diagnostic; independent changes still run.

Try **Machines** in the YUI graphics example. Press **Record** to start a
count-in. After 1.5 seconds the `recording` style starts a single sweep of
the waveform. When it finishes, **Auto-play** selects a repeating sweep
instead of returning to idle. The highlighted button follows `root.transport`;
click any state button to write `demo.mode` directly.

## Runtime pages

`PageSlot` fills its bounds with another `.yui` document. Place it in a
`Column` for a wizard or above other content in a `Stack` for an inline
panel. It does not open a window, make the panel modal or intercept clicks
when empty.

```yui
// main.yui, with wizard.page initially "steps/details.yui"
Column {
    PageSlot {
        id: pages;
        source <=> wizard.page;
        flexGrow: 1;
        onEvent: (e) => if (e.name == "next") pages.push (e.text);
                        else if (e.name == "done") pages.close ();
    }
    TextButton { text: "Back"; visible: pages.canGoBack; onClick: pages.pop (); }
    TextButton { text: "Retry"; visible: pages.canRetry; onClick: pages.retry (); }
}
```

```yui
// steps/details.yui
Row {
    TextEditor { text <=> wizard.name; flexGrow: 1; }
    TextButton { text: "Next"; onClick: emit ("next", "steps/review.yui"); }
}
```

```yui
// steps/review.yui
Row {
    Label { text: wizard.name; }
    TextButton { text: "Done"; onClick: emit ("done"); }
}
```

Models and actions are shared live. A child has separate IDs, bindings,
styles, machines and history. `emit` sends only to the immediate hosting
slot. The handler receives `name`, `kind` (`none`, `string`, `number` or
`boolean`) and the payload as `text`, `number` or `boolean`. The host above
interprets the path in `e.text` relative to **main.yui**, not details.yui.

| Operation | Result |
|---|---|
| Set `source` or call `pages.replace (path)` | Show the page, keeping Back history. Selecting the same page keeps its instance. |
| `pages.push (path)` | Show a different page and remember the previous nonempty path. |
| `pages.pop ()` | Reload the last path and remove it from history. At the bottom, do nothing. |
| `pages.close ()` or select `""` | Destroy the page and clear history. Hiding the slot does neither. |
| `pages.retry ()` | Retry the last failed request, including a failed push or pop. |

History holds paths, not live views or snapshots, and has no fixed length.
Keep data that must survive Back in the model. Navigation runs after the
handler returns. Commands publish to a linked model only after the page
loads. If loading fails, the old page and history stay put. `source` is
the request, so an external model change can leave it different from
`currentSource`, the path actually displayed. The read-only `canRetry` is
true while the slot has a failed request to retry.

For a computed source, change its inputs rather than issuing commands:
`PageSlot { source: root.job == "busy" ? "progress.yui" : ""; }`.
Navigation commands cannot overwrite a live expression. A machine can
also map the same path property as a slot with string-valued states.
See [loading runtime files](hot-reload.md#runtime-pages) for packaging,
file permissions and reload behavior.

## Editing a value as text

`edit (element.property)` in a handler opens a single line text editor over
the component the handler is on, to type the value of a property: a number, an
integer or a string, of an element or of a [model](#models). With
`onDoubleClick` it makes a knob and its labels editable, with no code in the
application:

```yui
component Knob : Column {
    property label: string;
    property scale: number = 1;
    property alias value <=> dial.value;

    Label  { text: root.label; onDoubleClick: readout.edit (dial.value); }
    Slider { id: dial; sliderType: SliderType.rotaryVerticalDrag;
             onDoubleClick: readout.edit (dial.value, dial.value * root.scale, input / root.scale); }
    Label  { id: readout; text: format ("%.0f", dial.value * root.scale); onDoubleClick: edit (dial.value); }
}

Knob { label: "MIX"; scale: 100; value <=> params.mix; }
```

- `edit (element.property)` opens the editor over the component the handler
  is on, and `id.edit (element.property)` over another one, as `readout`
  above. A signal named `edit` that a `component` block declares is still
  emitted by `id.edit (...)`.
- The editor opens with the text of the value selected. That is the text the
  model shows the value with when the property is linked to one that has
  texts of its own, as `params.mix` is through `root.value` above, and the
  value with no zero after it otherwise.
- `edit (element.property, shown, parsed)` gives both: `shown` is the text, or
  the number, the editor opens with, and `parsed` the value of what was typed.
  `parsed` reads `text`, what was typed, and `input`, the number it starts
  with: `"440 Hz"` gives 440.
- Return and a press anywhere else commit, as does the editor losing the
  keyboard focus. Escape cancels. A text left as it opened, and one with no
  number to read, write nothing.
- The value is written through the property, so a slider keeps it in its range
  and on its steps as it does a drag, and a model takes it as one gesture.
- Nothing opens while the component holding the property is disabled.

One editor is open at a time, and it closes when the document is loaded again.
It is the `InPlaceTextEditor` of `yup_gui_widgets`, a `TextEditor` of class
`edit`, styled as the others unless a rule says otherwise. An application edits
the values another way, or without that module, by giving the document a
`YuiValueEditor` of its own before loading it:

```cpp
struct PopupValueEditor final : YuiValueEditor
{
    void open (Component& anchor, const String& text, Component* parent, Commit onCommit) override;
    void close() override;
};

document.setValueEditor (std::make_unique<PopupValueEditor>());
```

With no value editor, a document calling `edit` is reported. The stock one is
styled like this:

```yui
style {
    TextEditor.edit { backgroundColor: palette.surface; cornerRadius: 2; }
}
```

An `AudioParameterBindingProvider` shows and reads a value with
`AudioParameter::convertToString` and `convertFromString`, so the editor of a
parameter opens with its unit. Another provider does the same by overriding
`BindingProvider::getTextForValue` and `getValueForText`.

A slider has what goes with it. `dragSensitivity` is how far a drag moves the
value: 1 crosses the range in the length of the slider, and a rotary slider
made in C++ has 0.3. While the `fineDragModifier` key is held (`none`,
`shift`, `ctrl`, `alt` or `command`, `shift` by default) a drag and the wheel
are `fineDragScale` times as fast, 0.1 by default. A click with the
`resetModifier` key, `alt` by default, brings `defaultValue` back, which a
double click no longer does on a slider with an `onDoubleClick` handler. With
`unboundedDrag` the cursor is hidden while the slider is dragged, and the drag
goes on past the edges of the screen:

```yui
Slider { sliderType: SliderType.rotaryVerticalDrag; dragSensitivity: 0.3; fineDragScale: 0.1; fineDragModifier: FineDragModifier.shift;
         resetModifier: ResetModifier.alt; defaultValue: 0.5; unboundedDrag: true; }
```

## Setting up components from C++

Some components show something a document can't write: the state a keyboard
plays into, the levels a meter reads, the audio a waveform draws. It belongs to
the application, which hands it over with an *initializer*, a function run on
each component of a type when the document creates it:

```cpp
document.setInitializer<MidiKeyboardComponent> ([this] (MidiKeyboardComponent& keyboard)
{
    keyboard.setState (&processor.getKeyboardState());
});
```

```yui
Row {
    gap: 8;

    ModWheel   { preferredWidth: 36; }
    PitchWheel { preferredWidth: 36; }

    MidiKeyboard { rangeStart: 48; rangeEnd: 84; flexGrow: 1; }
}
```

A call made once after loading, on what `findById` returns, would not last: a
reload, or a `repeat` whose range changes, creates components again, and the
new ones would be left without what the first ones were given.

With an ID, the initializer only runs on the components written with it, which
tells apart two components of one type:

```cpp
document.setInitializer<SpectrumAnalyzerComponent> ("input", [this] (SpectrumAnalyzerComponent& analyzer)
{
    analyzer.setState (&processor.getInputAnalyzerState());
});

document.setInitializer<SpectrumAnalyzerComponent> ("output", [this] (SpectrumAnalyzerComponent& analyzer)
{
    analyzer.setState (&processor.getOutputAnalyzerState());
});
```

```yui
Row {
    SpectrumAnalyzer { id: input; }
    SpectrumAnalyzer { id: output; displayType: SpectrumDisplay.lines; }
}
```

- An initializer runs once the whole tree is created and before the values of
  the document are applied, so what the document writes wins over what the
  initializer sets.
- It runs on the components of the type and of the types derived from it,
  which the instances of a `component` block based on the type are.
- The initializers of an ID run after the ones without, whatever the order
  they were set in, so the more specific one wins. Those of one kind run in
  the order they were set.
- The ID is the one the element is written with, so an initializer reaches the
  components inside a `component` block or a `repeat`, which `findById` does
  not.
- A component a reload keeps isn't set up again, unless its ID changed.
- Initializers are set before or after loading: one set later runs right away
  on the components already there. `clear()` keeps them, and setting a null
  function removes one.
- What a function captures must outlive the document.

Initializers work for any component, yours included once its type is
registered with `ComponentTypeRegistry` or it is
[created by a factory](#components-created-in-c). The components of
`yup_audio_gui` a document creates are listed in
[Audio GUI](../../audio/audio-gui.md#in-yui-documents).

## Components created in C++

Some components can't be created by a document: they take what they show in
their constructor, or they are a class of the application made for one place.
The element then names what the application provides with `custom`, and is
written as the type that component derives from:

```yui
drawing ScopePreview {
    property custom: string;

    rect { bounds: bounds.reduced (0.5); cornerRadius: 6; fill: palette.surface;
           stroke: palette.outline; strokeWidth: 1; dash: dash (4, 3); }
    text { bounds: bounds; text: custom; fill: palette.textMuted; }
}

Row {
    gap: 8;

    Component { custom: Scope; placeholder: ScopePreview; flexGrow: 2; }
    Component { custom: Meter; preferredWidth: 96; }
}
```

The application creates each of them with a *factory*, a function set for the
name:

```cpp
document.setFactory ("Scope", [this] { return std::make_unique<ScopeComponent> (processor); });
document.setFactory ("Meter", [this] { return std::make_unique<MeterComponent> (processor.getMeterSource()); });
```

`setFactoryForId` sets the factory of the custom element written with an ID.
It wins over the one of the name, which tells apart two components of one
name:

```cpp
document.setFactoryForId ("output", [this] { return std::make_unique<ScopeComponent> (processor, outputBus); });
```

```yui
Row {
    Component { id: input;  custom: Scope; }
    Component { id: output; custom: Scope; }
}
```

- What a factory creates is of the type the element is written as, or of a
  class deriving from it: a `Component` element takes any component, a
  `Slider` element a slider of yours. Stylesheets select it by that type, its
  ID and its classes.
- It is given the values the element writes, those of the properties its own
  type info declares included, and is set up by the
  [initializers](#setting-up-components-from-c) as any other component.
- `custom` is a name, written bare or in a string, as `id` is. A factory only
  creates the elements written with it.
- Factories are set before loading: one set later creates the components of
  the next load. `clear()` keeps them, and setting a null function removes
  one.
- A reload keeps a custom component for as long as the same factory creates
  its element.
- A custom component with no factory, or whose factory creates nothing of the
  type of the element, is listed by `getDiagnostics()` and is a plain
  component of that type. Loading doesn't fail.
- Inside a `component` block, write the custom element in the body rather than
  as the body: an instance takes the type of its block, which hides what the
  class of the component declares.
- The ID of `setFactoryForId` is the one the custom element itself is written
  with, so it reaches the elements inside a `component` block or a `repeat`.
- What a function captures must outlive the document.

### Placeholders

A tool showing the document has none of the factories of the application.
[`yup_yui_tool`](tooling.md) and the preview of the VS Code extension show
each custom component as a *placeholder*: a component of the type of the
element, painted by the `drawing` it names with `placeholder`, or by a dashed
box with its name when it names none. `placeholder: none;` leaves it unpainted.

- The drawing reads the name of the component as `custom`, a property it
  declares (`property custom: string;`), so one drawing stands in for several
  components.
- What the element writes that its type doesn't declare belongs to the class
  the application creates, which nothing describes there: such properties and
  handlers are not reported.
- An application doesn't show placeholders. With a factory `placeholder` isn't
  read, and without one the component is reported as above.
- A tool of your own turns them on with
  `document.setShowingPlaceholders (true)` before loading.

## Repeating components

The `repeat` and `if` headers define their ranges, lists and conditions. Put
properties on the components inside the block, not on the block itself:
members such as `from:`, `list:` or `condition:` cannot redefine the header.

`repeat name in from .. to { ... }` makes the components it holds once for
each integer from `from` to `to - 1`, where it is written among the children
of its parent:

```yui
Row {
    repeat i in 0 .. seq.length {
        ToggleButton {
            class: step;
            text: format ("%d", i + 1);
            checked <=> seq.steps[i];
            onClick: action ("step", i);
        }
    }
}
```

- The index is an integer, read by its name in every value, link and handler
  of the body, and in the range of a `repeat` inside it. The body holds
  components and other `repeat`s.
- An `id` in the body is local to its turn: what the turn holds reads the
  component of that turn, nothing outside the `repeat` sees it and `findById`
  does not find it. The ids around the `repeat` are read from inside.
- The range reads whatever an expression reads, such as a model, a token or a
  property. When it changes, the components are made again once the change is
  over, from the message loop: those still described are kept as they are,
  the others are added or removed.
- A `repeat` runs at most 1024 times, counted together for repeats inside one
  another: 32 turns of 32. A longer range is reported as a problem and cut
  there.
- In the body of a `component`, the range can read the properties of the
  component, as in `repeat i in 0 .. root.count`.

Here the range reads a stepper, so its buttons add and remove the ones below
it:

```yui
Column {
    gap: 10;

    Slider { id: steps; sliderType: SliderType.incDecButtons; minimum: 1; maximum: 8; interval: 1; value: 6; preferredHeight: 28; }

    Row {
        gap: 4; flexGrow: 1;

        repeat i in 0 .. steps.value {
            ToggleButton { text: format ("%d", i + 1); checked: i % 3 == 0; flexGrow: 1; }
        }
    }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/documents_repeat_light.jpg#gh-light-mode-only" alt="A stepper showing 6 over a row of six numbered toggle buttons made by a repeat" width="560">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/documents_repeat_dark.jpg#gh-dark-mode-only" alt="A stepper showing 6 over a row of six numbered toggle buttons made by a repeat" width="560">
</p>

A tool or a test with no message loop calls
`document.applyPendingChanges()` to have the components made again at once. It
applies the changes made to the tree of the document too.

### Over the records of a list

`repeat name in model.list { ... }` makes the components it holds once for
each record of a list of a model, such as the tracks of a session:

```yui
Column {
    repeat track in session.tracks {
        Row {
            Label  { text: track.name; }
            Slider { value <=> track.volume; enabled: ! track.muted; }
            ToggleButton { text: "Mute"; checked <=> track.muted; }

            repeat clip in track.clips {
                TextButton { text: clip.name; onClick: action ("clip", track.name, clip.name); }
            }
        }
    }
}
```

- A record is read and written as a model is, by the name the repeat gives
  it: in expressions, in links with `<=>`, in handlers with `set`. What it
  holds follows the values of the record as they change.
- A record has lists of its own, which a `repeat` inside runs over, with the
  records around it still in reach.
- What is made for a record is kept with it. When records are added, removed
  or moved, the components of the ones still there are the ones they had,
  with what they show, placed where their records now are.
- A list with no record makes nothing. A name that is no list of the model,
  or of the record, is reported: a record with no clips has an empty list of
  them.
- The limit of 1024 turns holds for the records too.
- `repeat track, place in session.tracks` names the place of each record in
  its list too, an integer from 0, read as the index of a range is.

Written in a `ListBox`, components are its rows, one each, which the list
scrolls and selects. A row is as tall as its `preferredHeight`, or as its
content needs, or else as the `rowSize` of the list, and `rowSpacing` is the
space between two rows. A row follows its component when that changes, and a
style rule can set `rowSize` and `rowSpacing`:

```yui
ListBox {
    id: strips; rowSpacing: 4;

    repeat track, place in session.tracks {
        Row {
            preferredHeight: 48;

            Label  { text: format ("%d", place + 1); }
            Label  { text: track.name; }
            Slider { value <=> track.volume; flexGrow: 1; }
        }
    }
}

Label { text: strips.selectedRow < 0 ? "no track" : format ("track %d", strips.selectedRow + 1); }
```

A press on a row selects it, a press on a control it holds too. Every row is
made, whether it is in view or not: a list of thousands of plain texts is
better given as `items`.

Written in a `TreeView`, `TreeItem` elements are its items, and the `TreeItem`
elements inside one are the items under it. Lists of records inside one
another make a tree:

```yui
TreeView {
    repeat track in session.tracks {
        TreeItem {
            open: true;

            Label { text: track.name; flexGrow: 1; }
            Label { text: format ("%.0f %%", track.volume * 100); }

            repeat clip in track.clips {
                TreeItem { text: clip.name; }
            }
        }
    }
}
```

- What else a `TreeItem` holds is shown in its row, after the indentation and
  the button opening the item, laid out as a `Row` lays it out. An item
  holding nothing shows its `text`, as the tree paints it.
- `open` tells whether the items under it are shown. It is set, linked with
  `<=>` and matched by a style rule as `:open`, and follows the user opening
  and closing the item. `selected` tells whether the item is selected, and is
  matched as `:selected`.
- A row is as tall as the `preferredHeight` of its item, or as what the item
  holds needs and no less than the `defaultItemHeight` of the tree, and
  follows them when they change.
- An item is kept with its record: moved with it, it stays open and selected.
- As for a `ListBox`, every item is made, whether its row is in view or not.

In C++ a list is what a `BindingProvider` answers `getNumItems()` and
`getItem()` for, each record being a provider of its own, and tells with
`notifyListChanged()` when its records change. With a
`DataTreeBindingProvider` a list is a child of the tree, and its records the
children of that child:

```cpp
yup::DataTree track ("track");
track.beginTransaction().setProperty ("name", "Kick");
track.beginTransaction().setProperty ("volume", 0.8);
track.beginTransaction().addChild (yup::DataTree ("clips"));

yup::DataTree tracks ("tracks");
tracks.beginTransaction().addChild (track);

yup::DataTree session ("session");
session.beginTransaction().addChild (tracks);

yup::DataTreeBindingProvider provider (session);
document.setModel ("session", provider);

// Later: the document gets a strip for it
tracks.beginTransaction().addChild (anotherTrack);
```

## Conditional components

`if (condition) { ... }` makes the components it holds while its condition
holds, where it is written among the children of its parent. `else if` and
`else` follow it with the components made otherwise:

```yui
Column {
    ToggleButton { id: advanced; text: "Advanced"; }

    if (advanced.checked) {
        Slider { value <=> params.detune; }
        Slider { value <=> params.spread; }
    }
    else if (params.voices > 1) {
        Label { text: format ("%d voices", params.voices); }
    }
    else {
        Label { text: "Mono"; }
    }
}
```

- Where `visible: false` hides a component that is still made, laid out and
  bound, a condition that does not hold makes nothing: no component, no
  binding, no handler.
- The condition reads whatever an expression reads. When it changes, the
  components are made again once the change is over, as for a `repeat`: those
  still described are kept as they are, the others are added or removed.
- The first condition of a chain that holds has its block made, the `else`
  with no condition when none does.
- An `id` in a block is local to it, as in a `repeat`: what the block holds
  reads it, nothing outside does and `findById` does not find it. The ids
  around the block are read from inside, and so is the index of a `repeat`
  the condition is written in.
- A block holds components, `repeat`s and other conditions. A drawing has no
  `if`: its elements have `visible`.

## Exclusive buttons and steppers

Buttons with the same `radioGroup` in the same parent are exclusive: turning
one on turns the others off, and a click on the one that is on leaves it on.
Each keeps its own `checked`, so each binds to a property of its own. It works
for `ToggleButton` and `SwitchButton`, together or apart:

```yui
Row {
    ToggleButton { text: "LFO";  radioGroup: 1; checked <=> mod.lfo; }
    ToggleButton { text: "STEP"; radioGroup: 1; checked <=> mod.step; }
}
```

Buttons that stand for the values of one property share it instead. Each has a
`value`, and links its `selection` to the property: it is checked while the
selection is its value, and a click selects that value. They are exclusive
whatever their parents, and none needs a `checked` of its own to bind:

```yui
Row {
    ToggleButton { text: "LFO";  value: 1; selection <=> mod.source; }
    ToggleButton { text: "STEP"; value: 2; selection <=> mod.source; }
}

Row {
    repeat note in 1 .. 13 {
        ToggleButton { value: note; selection <=> params.rootNote; offValue: 0; }
    }
}
```

- A value is a number, a text or a boolean. Numbers are compared by what they
  are worth: `2` is `2.0`.
- A click on the button that is checked leaves it checked. With an
  `offValue` it selects that value instead, so no button is left checked.
- The buttons follow the property whoever changes it: another button, a
  handler calling `set (mod.source, 2)`, a preset or a host.
- Don't set `checked` or a `radioGroup` on a button that has a value: the
  selection decides.

A `Slider` of type `incDecButtons` is a stepper: a button at each end with the
value between them, on a line when it is wider than tall and one above the
other otherwise. A press steps the value by the `interval`, or by a hundredth
of the range when there is none, and keeps stepping while it is held. The
wheel, and a drag up or down between the buttons, change it as on other
sliders:

```yui
Slider { sliderType: SliderType.incDecButtons; minimum: 1; maximum: 16; interval: 1; value <=> seq.length; }
```

Both in a row, with no model:

```yui
Row {
    gap: 8;

    ToggleButton { text: "LFO";  radioGroup: 1; checked: true; flexGrow: 1; }
    ToggleButton { text: "STEP"; radioGroup: 1; flexGrow: 1; }
    ToggleButton { text: "ENV";  radioGroup: 1; flexGrow: 1; }

    Slider { sliderType: SliderType.incDecButtons; minimum: 1; maximum: 16; interval: 1; value: 8; preferredWidth: 150; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/documents_radio_light.jpg#gh-light-mode-only" alt="Three exclusive toggle buttons, the first one on, beside a stepper showing 8" width="560">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/documents_radio_dark.jpg#gh-dark-mode-only" alt="Three exclusive toggle buttons, the first one on, beside a stepper showing 8" width="560">
</p>

## See also

- [How YUI fits together](architecture.md) - diagrams of the classes a
  document builds and how they relate.
- [Reactive bindings](reactivity.md) - how expression values stay up to
  date.
- [Hot reloading `.yui` files](hot-reload.md) - loading files and
  resources, and watching files while developing.
- [The `.yui` language](language.md) - the syntax of every block.
- [Stylesheets](styles.md) - selectors, palettes and transitions.
- [Data-driven drawing](drawing.md) - drawings and their properties.
- [Component Layout](../component-layout.md) - the `Row`, `Column`, `Grid` and
  `Stack` containers and their item properties.
- [Tools for `.yui` files](tooling.md) - checking and previewing documents
  outside the application.
- [`.yui` interfaces from Python](../../scripting/python-yui.md) - documents,
  actions and models from the Python bindings.

The `YuiDrawing` graphics example (the `YUI` page) edits a complete UI built
this way, its Filter, split across `ui.yui`, `components.yui`, four knob
drawings (`knob.yui`, `haloknob.yui`, `flutedknob.yui`, `brushedknob.yui`),
`palette.yui` and `style.yui` in
[`examples/graphics/data/yui/filter`](https://github.com/kunitoki/yup/tree/main/examples/graphics/data/yui/filter).
It rebuilds shortly after each keystroke, and on desktop it reloads when one
of the files is saved in another editor.

The other pages of the example are single files, each complete by itself and
covering one area:

| Page | File | Shows |
| --- | --- | --- |
| Widgets | `widgets.yui` | Every control as the theme paints it, with the readout of what it tells: buttons, sliders, editors, `ListBox`, `TreeView`, `TabComponent`, `Viewport`, `CodeEditor` |
| Skins | `skins.yui` | The same controls painted by drawings, from their geometry and their `part` elements, a menu from its item series |
| Layout | `layout.yui` | `Row`, `Column`, `FlexBox`, `Grid`, `Stack`, item properties, and items as large as their text or their drawing |
| Styles | `styles.yui` | Selectors, tokens, scoped palettes, transitions, animations, effects |
| Animation | `animation.yui` | Transitions and `@keyframes` on components (colors, geometry, opacity, transform) and on the properties drawings are made from |
| Machines | `machines.yui` | A simulated looper with state selectors, two-way model updates, a timed count-in and a transition triggered by the waveform animation |
| Bindings | `bindings.yui` | Expressions, links, texts and lists in expressions, functions, composite components and the place of their children, handlers, `repeat`, `if` |
| Lists | `lists.yui` | A `repeat` over the tracks of a model and over the clips of each track, strips kept with their records as the rows of a `ListBox` and as the items of a `TreeView`, actions adding, removing and moving them |
| Input | `input.yui` | Pointer, key and drop signals, keyboard navigation, `take`, `drag`, a menu, hit shapes, drag and drop |
| Drawing | `drawing.yui` | Shapes, paints, text, scopes, filters, patterns and markers |
| Series | `series.yui` | `vertex` lines, areas and bands, `sample`, `min`, `max` and `mean` |
| Audio | `audio.yui` | The analyzer, the meter and the keyboard painted from what they tell |
| Shaders | `shaders.yui` | A series sampled by a shader as a texture |

The page gives the documents what they can't write, with
[initializers](#setting-up-components-from-c): the states of the audio
widgets. The tests load and paint every page
(`YuiExamplePagesTests`), so they are the first place to look when a widget,
a part or a series stops working.
