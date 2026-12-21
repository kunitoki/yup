# Dialog window

`DialogWindow` is a dialog drawn by YUP: an alert, a question, a text input, or
any mix of an icon, a title, a message, your own components, text fields and
buttons. It never blocks: `show()` returns at once and the answer arrives in a
callback on the message thread.

```cpp
DialogWindow::showAlert ("Export finished", "The file was written.", DialogWindow::IconType::success, this);

DialogWindow::showQuestion ("Delete preset", "This cannot be undone.", DialogWindow::ButtonSet::yesNo, this,
                            [this] (int buttonId, const StringArray&)
{
    if (buttonId == DialogWindow::okButtonId)
        deletePreset();
});
```

The callback gets the id of the button that was chosen and the text of the text
fields. Closing the window, pressing Escape and `dismiss()` report
`DialogWindow::cancelButtonId`; Return chooses the first button.

A shown dialog is kept alive until it is answered, so the pointer the show
functions return can be dropped.

**Module:** `yup_gui_dialogs`, on top of `yup_gui_widgets`. Add it to the
`MODULES` of your target and include `<yup_gui_dialogs/yup_gui_dialogs.h>`.

## Asking for a name

`showTextInput` is a dialog with one text field, OK and Cancel. The field has
the keyboard focus with its text selected:

```cpp
DialogWindow::showTextInput ("New preset", "Choose a name for the preset.", "Name", "Untitled", this,
                             [this] (int buttonId, const StringArray& values)
{
    if (buttonId == DialogWindow::okButtonId && values[0].isNotEmpty())
        savePreset (values[0]);
});
```

The text is reported as it was typed, an empty one included: refusing it is up
to the callback.

## Inside a parent or as a window

Where a dialog shows depends on the component given to it, the one it is opened
from:

- **With a component**, the dialog is added where the popups of that component
  go (`getPopupParentComponent()`): the top level component, so it covers the
  whole window. What is behind is blurred and dimmed, clicks on it are
  swallowed, and the panel sits in the middle and follows the window when it is
  resized. The blur is of the parent as it was when the dialog opened. The
  dialog is always on top in that component: what the interface adds or brings
  to the front meanwhile stays behind it, and the menus it opens go above it.
- **Without a component**, the dialog is a window of its own, centered on the
  screen the mouse pointer is on. The window of the application that has the
  keyboard focus owns it: the dialog stays in front of it while the application
  is active, and goes behind the other applications with it. With no such
  window, or where a window can't be owned (Wayland), it is in front of every
  window. It has the title bar and
  the frame of the system, or with `withDecoration (false)` none: the window is
  then transparent around the panel, which has its round corners and casts its
  shadow.

To keep the dialogs opened inside a part of the interface within its bounds,
mark that part as a popup container:

```cpp
editorPanel.setPopupContainer (true); // the dialogs of its components now cover the panel only
```

The show functions take the component as an argument. For anything else, build
the dialog from its `Options`:

```cpp
auto dialog = DialogWindow::create (DialogWindow::Options()
                                        .withWindowTitle ("MyApp")
                                        .withTitle ("File exists")
                                        .withMessage ("A file with this name is already in the folder.")
                                        .withIcon (DialogWindow::IconType::warning)
                                        .withButton ("Replace", 1)
                                        .withButton ("Keep Both", 2)
                                        .withButton ("Cancel", DialogWindow::cancelButtonId));

dialog->show ([] (int buttonId, const StringArray&) { /* 1, 2 or cancelButtonId */ });
```

| Option | Sets |
| ------ | ---- |
| `withParentComponent` | the component the dialog is opened from; none for a window |
| `withTitle`, `withMessage` | the heading and the message, which wraps at the width of the dialog |
| `withIcon`, `withCustomIcon` | an icon of the theme (`info`, `warning`, `error`, `question`, `success`), or an `Image` or a `Drawable` of yours |
| `withButtons`, `withButton` | a standard set of buttons, or buttons of yours, which replace the set |
| `withTextInput` | a text field with its caption and starting text; call it once per field |
| `withPosition` | the top left corner, in the coordinates of the component holding the dialog or of the screen, instead of centering |
| `withMinimumWidth`, `withMaximumWidth` | the limits of the width, 320 and 520 by default |
| `withWindowTitle`, `withDecoration` | the title bar text of a window dialog, and whether it has the title bar and frame of the system (it has by default) |

The standard sets report these ids:

| Set | Buttons |
| --- | ------- |
| `ButtonSet::ok` | OK = `okButtonId` |
| `ButtonSet::okCancel` | OK = `okButtonId`, Cancel = `cancelButtonId` |
| `ButtonSet::yesNo` | Yes = `okButtonId`, No = `noButtonId` |
| `ButtonSet::yesNoCancel` | Yes = `okButtonId`, No = `noButtonId`, Cancel = `cancelButtonId` |

## Components of your own

`addCustomComponent` puts any component in a dialog, which owns it. The
components are stacked between the message and the text fields in the order
they are added. Each keeps the height it has when it is added and is given the
width of the dialog, which grows up to its maximum width to fit the widest one.
Add them before showing the dialog.

```cpp
auto dialog = DialogWindow::create (DialogWindow::Options()
                                        .withParentComponent (this)
                                        .withTitle ("Export")
                                        .withButtons (DialogWindow::ButtonSet::okCancel));

auto quality = std::make_unique<Slider> (Slider::LinearHorizontal);
quality->setRange (0.0, 100.0, 1.0);
quality->setSize (360.0f, 28.0f);

dialog->addCustomComponent (std::move (quality));

dialog->show ([this, dialog = dialog.get()] (int buttonId, const StringArray&)
{
    if (buttonId == DialogWindow::okButtonId)
        exportFile (static_cast<Slider*> (dialog->getCustomComponent (0))->getValue());
});
```

The dialog and its components are alive while the callback runs, so the
callback can read them.

## When the callback is not called

A dialog is closed without calling its callback when the component it was
opened from, or the one holding it, is deleted, and so are the dialogs still
shown when the application quits: what the callback refers to is likely to be
gone as well.

A dialog shown as a window has no component to go away with. If its callback
refers to something that can be deleted while the dialog is open, keep the
pointer to the dialog and call `dismiss()` from the destructor of that thing.

## Styling

The default theme paints the dialog from these colors, which follow the
palette:

| `DialogWindow::Style` | `.yui` property | Palette role |
| --------------------- | --------------- | ------------ |
| `backgroundColorId` | `backgroundColor` | `surface` |
| `borderColorId` | `borderColor` | `outline` |
| `titleTextColorId` | `titleTextColor` | `text` |
| `messageTextColorId` | `messageTextColor` | `textMuted` |
| `iconColorId` | `iconColor` | `accent` |
| `scrimColorId` | `scrimColor` | none: half transparent black |
| `defaultButtonColorId` | `defaultButtonColor` | `accent` |
| `defaultButtonTextColorId` | `defaultButtonTextColor` | `onAccent` |

The panel is one step above the background, so the buttons and the slider
tracks of the components it holds stand out on it. The first button, the one
Return chooses, is filled with the default button color. The icon is drawn in
a round badge of its own color, faded.

`cornerRadius` (12) and `outlineWidth` (1) shape the panel inside a parent and
in a window without decoration. A decorated window has the corners and the
border of the system. `backdropBlur` (8) is the radius the parent is blurred
with behind a dialog inside it, 0 for none.

```cpp
dialog->setColor (DialogWindow::Style::iconColorId, Colors::orange);
```

```yui
style {
    DialogWindow { cornerRadius: 12; scrimColor: #000000a0; backdropBlur: 4; }
}
```

The buttons, the text fields and their captions are a `TextButton`, a
`TextEditor` and a `Label`, styled as everywhere else.

## Native message box

`NativeMessageBox` shows the message box of the operating system instead. It
has a title, a message, an icon and a standard set of buttons, and reports the
same button ids:

```cpp
NativeMessageBox::create (NativeMessageBox::Options()
                              .withTitle ("Quit")
                              .withMessage ("Save the changes before quitting?")
                              .withIcon (DialogWindow::IconType::question)
                              .withButtons (DialogWindow::ButtonSet::yesNoCancel))
    ->show ([] (int buttonId)
{
    if (buttonId == DialogWindow::okButtonId)
        saveAndQuit();
    else if (buttonId == DialogWindow::noButtonId)
        quit();
});
```

`show()` returns at once and can be called from any thread. Presentation is
queued on the message thread, where the callback also runs. If the box cannot
be shown, the callback receives `DialogWindow::cancelButtonId`.

| Platform | Backend |
| -------- | ------- |
| macOS | `NSAlert`, as a sheet of the key window or an application-modal alert without one |
| iOS | `UIAlertController` |
| Windows | `MessageBoxW`, owned by the active window |
| Linux | `zenity`, falling back to `kdialog` |
| Android | `AlertDialog` |
| Web | `alert()` and `confirm()` |

Limits:

- The box is modal the way the system makes it, to its window or to the
  application. Only the call is asynchronous.
- Buttons of your own, text fields and components are not available: use
  `DialogWindow`.
- `IconType::success` is shown as `info`. iOS, Android and the web show no
  icon, and on Linux a box with more than one button shows a question mark.
- On the web a box has two buttons at most: `yesNoCancel` is shown as OK and
  Cancel, reporting `okButtonId` or `cancelButtonId`.
- A box that is closed, or that the system could not show (no `zenity` or
  `kdialog` on Linux), reports `cancelButtonId`. Closing a Yes and No box on
  Linux reports `noButtonId`.
