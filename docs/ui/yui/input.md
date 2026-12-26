# Input and behavior

A `.yui` document decides what a component does with the pointer, the keys and
what is dropped on it. Every component emits a signal for each of these, with
an event telling what happened, and a handler adds to what the component does
or takes its place.

```yui
component Knob : Component {
    property value: number = 0.5;

    drawing: KnobFace;
    hitShape: HitShape.ellipse;
    wantsKeyboardFocus: true;

    Menu {
        id: menu;
        MenuItem { text: "Reset"; onClick: set (root.value, 0.5); }
        MenuItem { text: "MIDI learn"; onClick: action ("learn"); }
    }

    onPress: (e) => {
        if (e.right) { take (); set (menu.open, true); }
        else if (e.alt) set (root.value, 0.5);
        else drag (root.value, clamp (start - dy * (shift ? 0.0005 : 0.005), 0, 1));
    }

    onDoubleClick: edit (root.value);
    onWheel:    (e) => { take (); set (root.value, clamp (root.value + e.deltaY * 0.02, 0, 1)); }
    onKeyPress: (e) => if (e.key == "up") { take (); set (root.value, min (root.value + 0.01, 1)); }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/input_knob_light.jpg#gh-light-mode-only" alt="Three knobs made of a plain component and a drawing, at three values" width="480">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/input_knob_dark.jpg#gh-dark-mode-only" alt="Three knobs made of a plain component and a drawing, at three values" width="480">
</p>

A plain `Component` and a [drawing](drawing.md) are a control here: a drag
with a fine key, a reset on an alt click, a menu on a right press, the wheel,
a key and a double click to type the value. The same handlers work on the
built-in widgets:

```yui
Slider { onPress: (e) => if (e.right) { take (); action ("sliderMenu"); } }
```

## The signals of every component

| Signal | Emitted when | Taken |
|---|---|---|
| `onEnter`, `onExit` | The pointer enters or leaves the component. | - |
| `onMove` | The pointer moves over it with no button down. | - |
| `onPress` | A button goes down on it. | The component gets nothing of the press: neither its drags nor its release. |
| `onDrag` | The pointer moves during a press. | - |
| `onRelease` | The button of the press goes up, wherever the pointer is. | - |
| `onClick` | A press is released over the component without having moved. | - |
| `onDoubleClick` | The component is double clicked. | Taken unless passed: the component does not do what it does on a double click. |
| `onLongPress` | A press is held still for half a second. No `onClick` follows. | - |
| `onWheel` | The wheel turns over the component, or over what it holds. | Neither the component nor its parents get the wheel. |
| `onPinch`, `onRotate`, `onPan`, `onSwipe` | A [gesture](../gestures.md) of that kind runs on the component. | - |
| `onKeyPress`, `onKeyRelease` | A key goes down or up while the component, or one inside it, has the keyboard focus. | The key goes no further. |
| `onDropEnter`, `onDropMove`, `onDropExit` | A drag the component takes comes over it, moves or leaves. | - |
| `onDrop` | What is dragged is dropped on the component. | Taken unless passed: the components around are not offered the drop. |
| `onDragEnd` | A drag the component started with `startDrag` ends, dropped or not. | - |

- A handler runs before the component gets the event, and the component then
  does what it always does. `take ()` is the one way to replace it.
- A signal a type declares itself wins over the one of every component with
  the same name: the `onClick` of a button stays the button's, with no event.
  Read the event of a button in `onPress` and `onRelease`.
- The pointer signals are those of the component under the pointer: a
  container does not hear the presses of what it holds. The wheel and the keys
  go up from where they start until a component takes them, and each
  component on the way emits its signal.
- Nothing is emitted while the component is disabled.
- A gesture handler makes the component want its gesture, with no
  `setWantedGestures` call.
- A component gets keys while it, or one inside it, has the keyboard focus.
  `wantsKeyboardFocus: true` makes a component take it on a click.

## Keyboard navigation

Tab moves forward, Shift+Tab back. The focused control and its parents get
the key first: a slider can keep its arrows, and `take ()` in `onKeyPress`
stops automatic navigation. Leave Tab untaken to let the user move on.

```yui
Row {
    TextButton { text: "Start"; tabStop: false; onClick: field.focus (); }
    Row {
        id: panel;
        focusDirection: FocusDirection.rtl;
        TextEditor { text: "Third"; }
        TextEditor { id: field; text: "First"; focusOrder: 1; onReturnKey: panel.moveFocus (FocusMove.next); }
        TextEditor { text: "Second"; }
    }
}
```

Click Start to focus the middle field. Return moves to the right field,
then Tab visits the left one: the explicit priority comes first, then the
remaining fields in right-to-left order.

| Property | Effect |
|---|---|
| `tabStop` | Defaults to `true`. Set it to `false` to skip this component, not its children. Clicks and direct requests can still focus it. It must want keyboard focus either way. |
| `focusOrder` | Positive integers come first among siblings, lowest first. Equal priorities and the remaining siblings (`0`) follow visual order, row by row. |
| `focusDirection` | Reading order for children: `FocusDirection.inherit` (default), `FocusDirection.ltr` or `FocusDirection.rtl`. The root starts left to right. |
| `focusGroup` | `true` makes the subtree one Tab stop. It remembers its last focused member, otherwise entering at the first or last member according to direction. Use arrows inside and Tab to leave. |
| `spatialNavigation` | `true` enables unmodified arrows between controls without grouping their Tab stops. Groups already do this. Left and right stay physical in either reading order. |

Use `field.focus ()` to focus that exact control. For navigation, pass a
qualified enum value to `panel.moveFocus (FocusMove.next)`, not `next` or `"next"`.

- `FocusMove.first` and `FocusMove.last` jump to the first or last Tab stop
  inside the panel, even when focus is already inside. Groups remember their last member.
- `FocusMove.next` and `FocusMove.previous` follow Tab order from the focused
  control. If focus is outside the panel they enter at the first or last stop.
- `FocusMove.left`, `FocusMove.right`, `FocusMove.up` and `FocusMove.down`
  move from a focused control in the given physical direction without wrapping.

Neither call replaces `take ()` or `pass ()`.

Read `focused` in a drawing, or use the [style selectors](styles.md#selectors)
`:focus` on a control and `:focus-within` on its container. C++ and `.yui`
components share the same [navigation order](../component-basics.md#keyboard-navigation).

## The event

A handler names the event to read it, as `e` above, by its fields only: the
event alone is no value, and a field its signal does not have is reported. Its
fields depend on the signal:

| Fields | Signals |
|---|---|
| `x`, `y`, `position` (a point), in the component | The pointer, gesture and drop signals |
| `shift`, `ctrl`, `alt`, `command` | The pointer, gesture and key signals |
| `left`, `right`, `middle`, `touch`, `touchIndex` (-1 for the mouse), `pressure` | The pointer signals |
| `dx`, `dy`, how far the pointer went on the screen since the event before, `startX`, `startY`, where the press began | `onDrag`, `onRelease`, `onClick` |
| `clicks`, 2 for the second click in a row at the same place | `onClick` |
| `deltaX`, `deltaY` | `onWheel` |
| `began`, `changed`, `ended`, `touches`, `scale`, `scaleDelta`, `rotation`, `rotationDelta`, `dx`, `dy`, `velocityX`, `velocityY`, `direction` (`left`, `right`, `up`, `down` or `none`) | The gesture signals |
| `key`, a name: `"a"`, `"7"`, `"space"`, `"return"`, `"escape"`, `"up"`, `"pageDown"`, `"f1"` | The key signals |
| `type`, `text`, `number`, `files` (the paths of the files dropped) | The drop signals and `onDragEnd` |
| `dropped`, whether a component took the drop | `onDragEnd` |

- A release and a click tell the button that was pressed.
- An action called with no argument gets the event itself, with one more
  member, `value`, in a drop event: what was dragged, as it was given.

```cpp
document.setAction ("pressed", [] (const Array<var>& arguments)
{
    const auto& event = arguments[0];
    YUP_DBG ("pressed at " << static_cast<float> (event["x"]) << ", " << static_cast<float> (event["y"]));
});
```

```yui
Component { onPress: action ("pressed"); }
```

## Conditions, `take` and `pass`

A handler is a call, a block of calls, or a condition choosing between two of
them:

```yui
onPress: (e) => if (e.right) action ("menu"); else if (e.shift) action ("extend");
onClick: (e) => if (e.clicks > 1) action ("open"); else action ("select");
onClick: { if (enabled) action ("save"); action ("done"); }
```

`if (condition) statement else statement` takes any boolean expression, and
each statement is a call, a block in braces or another `if`.

- `take ()` takes the event of `onPress`, `onWheel`, `onKeyPress` or
  `onKeyRelease` from the component.
- `pass ()` gives back an event that is taken by default: the double click of
  `onDoubleClick` and the drop of `onDrop`.
- Both are reported as a problem in the handler of a signal with nothing to
  take.

A press is taken whole. A `Slider` whose right press is taken never starts a
drag with it, and the mouse listeners added from C++ are still told. A second
button going down during a press is one more `onPress` of the same press,
which stays taken or not as its first button made it, until the last button
is up: `onRelease` is emitted for each, and two buttons are no click.

## Dragging a value

`drag (element.property, value)`, in a handler of `onPress`, drives a number
for as long as the press lasts. The value is an expression evaluated at each
move of the pointer, which reads:

| Name | Is |
|---|---|
| `start` | The value of the property when the press began |
| `dx`, `dy` | How far the pointer went on the screen since |
| `shift`, `ctrl`, `alt`, `command` | The keys held now |

```yui
onPress: drag (root.value, clamp (start - dy * 0.005, 0, 1));                       // a knob, 200 pixels for its range
onPress: drag (root.step, clamp (start + int (dx / 12), 1, 16));                    // a stepper, 12 pixels a step
onPress: drag (root.value, clamp (start - dy * (shift ? 0.0005 : 0.005), 0, 1));    // ten times finer with shift
```

- The range, the steps, the sensitivity and the fine key are the formula.
  `drag (element.property)` alone is a value from 0 to 1 that goes up with the
  pointer going up or right, 200 pixels for the range, ten times finer with
  shift.
- When a key is pressed or released during the drag, the value reached becomes
  `start` and the distances count from there, so the value never jumps.
- The value is written through the property: a property linked to a
  [model](documents.md#models) with `<=>` tells it one gesture for the whole
  drag, which a host records as one automation move and an undo manager
  reverts at once.
- The property is one of an element or of a model, a `number` or an `integer`.
- The drag goes on while the document makes its components again, as when
  the value dragged is the end of a `repeat` or the condition of an `if`, or
  when a list changes meanwhile: it ends with the press, as its gesture does.

## Hit shapes

`hitShape` is the area of a component that takes the pointer:

| Value | The pointer is taken |
|---|---|
| `HitShape.bounds` | Anywhere in the bounds, the default |
| `HitShape.ellipse` | In the ellipse fitting the bounds |
| `HitShape.drawing` | Where the shapes of the [drawing](drawing.md) of the component are painted |
| `HitShape.none` | Nowhere: the pointer goes to what is behind the component, or to what holds it |

```yui
style {
    .knob  { hitShape: HitShape.ellipse; }
    .gauge { drawing: Gauge; hitShape: HitShape.drawing; }
    .label { hitShape: HitShape.none; }
}
```

- With `drawing`, the shapes are the ones the drawing paints now, under the
  transforms of its groups and viewports, and the areas of its images. A text
  takes the pointer over the box of its glyphs, and what a shader or a part
  paints has no outline. The outline is made once, then again after the
  component is repainted.
- With `none`, what the component holds takes no pointer either.
- A widget with a shape of its own keeps it: a `SwitchButton`, a
  `JoystickComponent` and the elements of a [3D scene](scenes.md).

## Menus

A `Menu` written in a component describes a popup menu. It paints nothing and
takes no room:

```yui
Component {
    Menu {
        id: menu;
        MenuItem { text: "Copy"; shortcut: "Ctrl+C"; onClick: action ("copy"); }
        MenuItem { text: "Paste"; enabled: clipboard.full; onClick: action ("paste"); }
        MenuSeparator { }
        MenuItem { text: "Snap"; ticked: grid.snap; onClick: set (grid.snap, ! grid.snap); }
        Menu { text: "Zoom"; repeat i in 1 .. 5 { MenuItem { text: format ("%d00%%", i); onClick: action ("zoom", i); } } }
    }

    onPress: (e) => if (e.right) { take (); set (menu.open, true); }
}
```

| Element | Properties |
|---|---|
| `Menu` | `open`, `placement` (`pointer`, `below`, `above`, `toRight`, `toLeft`), `text` (its name as a submenu) |
| `MenuItem` | `text`, `ticked`, `shortcut` (shown, not bound to a key), `enabled`, `visible`, and the signal `onClick` |
| `MenuSeparator` | - |

- Setting `open` to true shows the menu, at the pointer or beside the
  component holding it. It is false again once an item is chosen or the menu
  is dismissed, so a binding can read it.
- An item that is not visible is left out, and a `repeat` makes items from a
  range.
- The popup is a `PopupMenu`: the [rules and drawings](widgets.md#menus)
  styling popup menus apply, with the functions of the document, wherever the
  menu opens and whatever window the document is a part of.

## Drag and drop

A handler starts a drag of its component, and the components that name its
type take the drop:

```yui
component Chip : Component {
    property name: string;
    onDrag: (e) => startDrag ("sample", root.name);
    onDragEnd: (e) => if (e.dropped) set (root.visible, false);
}

component Slot : Component {
    property name: string = "empty";
    dropTypes: ["sample", "files"];
    onDrop: (e) => set (root.name, e.type == "files" ? e.files[0] : e.text);
}

style {
    Slot:dropHovered { opacity: 0.6; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/input_drag-and-drop_light.jpg#gh-light-mode-only" alt="Two chips to drag and two slots to drop them on, one holding a chip already" width="480">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/input_drag-and-drop_dark.jpg#gh-dark-mode-only" alt="Two chips to drag and two slots to drop them on, one holding a chip already" width="480">
</p>

- `startDrag (type, value)` is called in a handler of `onPress`, `onDrag` or
  `onLongPress`. The component stays where it is, and a picture of it follows
  the pointer inside its window.
  While a drag is under way another call does nothing, so `onDrag` starts one
  at the first move.
- `onDragEnd` is emitted on the component the drag started from once it is
  over, with what was dragged and `dropped`, true when a component took it:
  here the chip moves to the slot, hidden once it is dropped.
- `dropTypes` lists what the drop handlers of a component take: the types
  given to `startDrag`, and `files` and `text` for what comes from another
  application. Everything when it is not set.
- The event tells the `type`, and the value as a `text` and as a `number`.
- `dropHovered` is true while a drag the component takes is over it, a state
  as `hovered` is: `:dropHovered` in a selector, `dropHovered` in a drawing.
- A drag from another application tells what it carries only when it is
  dropped: it is over every component with drop handlers meanwhile.

Dragging something to another application, and the full API, are in
[Component drag and drop](../component-drag-and-drop.md).

## From C++

The signals are those of the type info of `Component`, so code connects to
them as a document does:

```cpp
const auto* signal = knob.getTypeInfo().findSignal ("onPress");

signal->connect (knob, [] (const Array<var>& arguments)
{
    if (arguments[0]["right"])
        arguments[0].getDynamicObject()->setProperty ("taken", true);    // what take () does
});
```

- A signal has one handler: connecting another replaces it, and a null one
  disconnects it.
- `Component::setHitShape` is the `hitShape` property, and a `ComponentStyle`
  tells the outline of what it paints by overriding `getOutline`.
- `MenuComponent`, `MenuItemComponent` and `MenuSeparatorComponent` are the
  menu elements.
- `PointerSimulator` plays presses, drags, keys held and gestures on a tree
  with no window, which is how these handlers are tested.

## Limits

- A long press is one of the mouse or of one finger. Taps of several fingers
  have no signal.
- Gestures can't be taken.
- A component with a handler of a signal makes an event object each time the
  signal is emitted, which matters for `onMove` and `onDrag` on many
  components at once.

## See also

- [Complete UIs in `.yui`](documents.md#handlers-and-actions) - handlers,
  actions and models.
- [Data-driven drawing](drawing.md) - painting a control from its properties.
- [Touch and trackpad gestures](../gestures.md) - the gestures and their
  phases.
- [Component drag and drop](../component-drag-and-drop.md) - sources, targets
  and drags between applications.
- [Tools for `.yui` files](tooling.md#playing-pointer-events) - playing
  pointer events on a document without a window.
