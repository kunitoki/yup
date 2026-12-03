# Widgets

The components that ship with the framework, beyond the buttons, sliders,
labels and text editors covered by [component basics](component-basics.md).
They come with `yup_gui_widgets`, except the code editor (`yup_gui_code`), the
dialogs and the file chooser (`yup_gui_dialogs`), the artboards
(`yup_artboard`) and the MIDI keyboard (`yup_audio_gui`): list in `MODULES` the
ones you use.

- [Artboards (Rive)](artboard.md) - `ArtboardFile`, `Artboard`, `ArtboardNode`
  and ViewModel data binding.
- [Code editor](code-editor.md) - `CodeDocument`, `SyntaxDefinition`,
  `CodeTokeniser` and the syntax-highlighting `CodeEditor`.
- [Dialog window](dialog-window.md) - `DialogWindow`: alerts, questions, text
  inputs and dialogs with your own components, inside a component or as a
  window.
- [Joystick](joystick.md) - `JoystickComponent`, an XY pad moving a thumb over
  two ranged axes, with overlapping thumb-only joysticks for graph nodes.
- [List box](list-box.md) - `ListBox` and `ListBoxModel`, custom rows, change
  notifications, touch scrolling and pull-to-refresh.
- [MIDI keyboard](midi-keyboard.md) - `MidiKeyboardComponent`, multitouch
  playing, scroll buttons and the available / visible key ranges.
- [Resizable divider](resizable-divider.md) - `ResizableDivider`, a draggable
  bar splitting two panes, with limits, resize policies, snapping, collapsing
  and keyboard control.
- [Tabs](tabs.md) - `TabBar`, `TabButton` and `TabComponent`: segmented
  controls and tabbed pages with animated selection, reordering, overflow and
  closable tabs.
- [Tree view](tree-view.md) - `TreeView` and `TreeViewItem`, lazy loading,
  custom content, drag and drop reordering, `DataTree` mirroring and saved
  openness state.

## Typing the value of a control

A `Slider` drags finer while a modifier key is held, can drag past the edges
of the screen with its cursor hidden (see
[Unbounded mouse movement](component-basics.md#unbounded-mouse-movement)), and
goes back to its default value on a click with another key:

```cpp
slider.setMouseDragSensitivity (0.3);
slider.setFineDragScale (0.1);                         // ten times slower...
slider.setFineDragModifiers (KeyModifiers::shiftMask); // ...while Shift is held, for a drag and the wheel
slider.setUnboundedDrag (true);                        // no screen edge stops the drag, the cursor comes back on the thumb
slider.setResetModifiers (KeyModifiers::altMask);      // Alt+click brings the default value back
```

A double click does the same, unless a handler of the `onDoubleClick` signal,
which every component has, takes it in place of the component.
`InPlaceTextEditor` is what to open then: a single line `TextEditor` over a
component, in the interface that component is in. Return, a press elsewhere
and the loss of the keyboard focus commit, Escape cancels:

```cpp
slider.getTypeInfo().findSignal ("onDoubleClick")->connect (slider, [this] (const Array<var>&)
{
    editor.onCommit = [this] (const String& text) { slider.setValue (text.getDoubleValue()); };
    editor.open (valueLabel, String (slider.getValue()));
});
```

A `TextEditor` tells the same with `onReturnKey`, `onEscapeKey` and
`onFocusLost`. In `.yui` all of this is a handler, see
[Editing a value as text](yui/documents.md#editing-a-value-as-text).

Every widget can be painted by a `.yui` drawing instead of the theme:
[Widgets in drawings](yui/widgets.md) lists the geometry, the data series and
the parts each one gives a drawing.

```{toctree}
:hidden:
:maxdepth: 1

Artboards (Rive) <artboard>
Code Editor <code-editor>
Dialog Window <dialog-window>
Joystick <joystick>
List Box <list-box>
MIDI Keyboard <midi-keyboard>
Resizable Divider <resizable-divider>
Tabs <tabs>
Tree View <tree-view>
```
