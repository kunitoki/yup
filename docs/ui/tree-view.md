# Tree View

`TreeView` (module `yup_gui_widgets`) shows a hierarchy of items as an indented,
scrollable list. You describe the hierarchy with `TreeViewItem` subclasses; the
view shows the items whose parents are open, one row each. The rows live in an
internal `ListBox`, so scrolling, recycling, selection and keyboard navigation
behave like in a [list box](list-box.md), and a tree of thousands of items
scrolls as fast as a list.

```cpp
class NoteItem : public yup::TreeViewItem
{
public:
    explicit NoteItem (yup::String text) : text (std::move (text)) {}

    yup::String getItemText() const override { return text; }

private:
    yup::String text;
};

auto root = std::make_unique<NoteItem> ("Notes");
auto& ideas = root->addSubItem (std::make_unique<NoteItem> ("Ideas"));
ideas.addSubItem (std::make_unique<NoteItem> ("A tree view"));

yup::TreeView tree;
tree.setRootItem (std::move (root));
tree.setRootItemVisible (false);
addAndMakeVisible (tree);
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/ui/tree-view_tree_light.jpg#gh-light-mode-only" alt="A tree view with an open and selected item, its two sub-items and two closed items" width="400">
  <img class="dark-only rounded" src="../_static/images/ui/tree-view_tree_dark.jpg#gh-dark-mode-only" alt="A tree view with an open and selected item, its two sub-items and two closed items" width="400">
</p>

## Items

An item owns its sub-items (`addSubItem`, `removeSubItem`, `moveSubItem`,
`clearSubItems`) and the tree owns its root. Every change made through an item
updates the tree on its own: rows are inserted or removed only where the change
is visible, and the selection and the scroll position stay where they were.
When what an item shows changes, call `itemChanged()`.

| Override | Purpose |
| --- | --- |
| `getItemText()`, `getItemIcon()` | What the built-in row shows. Long text is truncated with an ellipsis. |
| `hasItemIcon()`, `paintItemIcon (g, area, isSelected)` | Draws the built-in row's icon yourself, see below. |
| `mightContainSubItems()` | Whether the item has a disclosure button. Defaults to having sub-items. |
| `getItemHeight()` | The row height; 0 uses `TreeView::getDefaultItemHeight()`. |
| `refreshItemComponent (component)` | Custom row content, see below. |
| `itemOpennessChanged (isNowOpen)` | Called when the item opens or closes: create lazy sub-items here. |
| `itemClicked`, `itemDoubleClicked`, `itemSelectionChanged` | Interaction. A double-click toggles the item by default. |
| `itemEntered()`, `itemExited()` | The mouse moved onto or off the item's row, see below. |
| `getUniqueName()` | Identifies the item among its siblings when saving the openness state. |
| `getDragSourceDescription()`, `isInterestedInDragSource()`, `itemDropped()` | Drag and drop, see below. |

`setOpen`, `setOpenRecursively`, `setSelected` and `isSelected` drive the state
from code. Only visible items can be selected. Closing an item that holds the
selection moves the selection to the item.

A tree of plain texts needs no item class: `setItems()` takes the path of each
item, its levels separated by `/`, and makes the items under a root that has
no row. It is the `items` property a `.yui` document writes:

```cpp
tree.setItems ({ "Sources/main.cpp", "Sources/Editor.cpp", "README.md" });
```

```yui
TreeView { items: ["Sources/main.cpp", "Sources/Editor.cpp", "README.md"]; }
```

A path names one item: the same path given twice is still one item, and two
items with the same text cannot share a parent. The text of an item cannot
hold a `/`, which always separates two levels. A tree that needs either is
made of `TreeViewItem` objects.

## Opening and closing

The user opens and closes items with the disclosure buttons, with a
double-click, and with the keyboard:

| Key | Action |
| --- | --- |
| Right | Opens the item, or moves to its first sub-item when it is already open. |
| Left | Closes the item, or moves to its parent when it is already closed. |
| Alt + Right / Alt + Left | Opens or closes the whole branch. Alt-click on a disclosure button does the same. |
| Up, Down, Page Up, Page Down, Home, End, Space, Return, Delete | As in a `ListBox`. |

Opening and closing animate for 0.15 seconds: the rows of the sub-items grow
from nothing or shrink away. `setExpandAnimationTime (0.0)` turns the animation
off. It is skipped anyway when the item is out of view or when more than two
screens of rows would move.

## Lazy loading

Return `true` from `mightContainSubItems()` and create the sub-items the first
time the item opens. This is how a file browser avoids reading the whole disk:

```cpp
class FileItem : public yup::TreeViewItem
{
public:
    explicit FileItem (yup::File file) : file (std::move (file)) {}

    yup::String getItemText() const override { return file.getFileName(); }
    yup::String getUniqueName() const override { return file.getFullPathName(); }
    bool mightContainSubItems() const override { return file.isDirectory(); }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (! isNowOpen || getNumSubItems() > 0)
            return;

        for (const auto& child : file.findChildFiles (yup::File::findFilesAndDirectories, false))
            addSubItem (std::make_unique<FileItem> (child));
    }

private:
    yup::File file;
};
```

A hidden root is always open, so it gets its `itemOpennessChanged (true)` as
soon as it is set.

## Icons

The built-in row shows an icon before the text when the item has one. Return an
`Image` from `getItemIcon()`, or draw the icon yourself: return `true` from
`hasItemIcon()` and paint it in `paintItemIcon()`, which gets the square to draw
in and whether the item is selected, so vector shapes, icon font glyphs and
drawables can all follow the selection color:

```cpp
bool hasItemIcon() const override { return true; }

void paintItemIcon (yup::Graphics& g, yup::Rectangle<float> area, bool isSelected) const override
{
    yup::Path folder;
    folder.addRoundedRectangle (area.reduced (2.0f), 2.0f);

    g.setFillColor (isSelected ? yup::Colors::white : yup::Color (0xffe8b04a));
    g.fillPath (folder);
}
```

Call `itemChanged()` when the item gains or loses its icon.

## Hover

The item under the mouse is `TreeView::getHoveredItem()`, and
`TreeViewItem::isHovered()` tells an item whether it is the one. Moving onto a
row calls `itemEntered()` on its item and then `TreeView::onItemEntered`, and
leaving it calls `itemExited()` and `TreeView::onItemExited`. Moving onto a row's
own buttons still counts as being over the item, a wheel scroll updates the
hovered item as the content moves under the pointer, and fingers never hover.
An item removed from the tree while hovered gets no exit call.

The hovered row is painted with `TreeView::Style::itemHoveredColorId`; custom
content can read `isHovered()` to show extra controls only on the hovered row.

## Custom content

Override `refreshItemComponent()` to show your own component after the
indentation and the disclosure button. Rows are recycled, so the component
passed in may have shown another item: `reuseOrCreate<T>()` reuses it when it
already is a `T` and creates one otherwise.

```cpp
void refreshItemComponent (std::unique_ptr<yup::Component>& component) override
{
    auto& badge = reuseOrCreate<BadgeComponent> (component);
    badge.setText (getItemText());
    badge.setCount (unreadCount);
}
```

The content should call `setWantsMouseEvents (false, true)` on itself, so that
pressing it still selects the row and only its interactive children take the
press. Components are opaque by default: content that lets the row show
through (and its children, such as small icon buttons) must call
`setOpaque (false)`, or repainting it alone paints the list background over the
row's hover and selection. The default implementation resets the component,
which shows the built-in icon and text.

Custom content replaces the built-in icon and text, so it can lay out anything
along the row: the graphics example's widget tree draws a type icon and a name on
the left and puts buttons to add and remove widgets on the right. Read
`isSelected()` on the item when painting, to follow the selection: rows are
refreshed when it changes.

## Items made of components

`TreeItemComponent` is an item that is a component: the `TreeItemComponent`
objects it is given are its sub-items, and the other components it holds are
what its row shows, laid out as a `RowComponent` lays them out. With nothing
to show it has the built-in look, with its text. `setItemComponents()` shows
them under a root that has no row, with no `TreeViewItem` to write:

```cpp
yup::TreeItemComponent sources, mainFile, docs;
sources.setText ("Sources");
mainFile.setText ("main.cpp");
docs.addAndMakeVisible (docsLabel);     // shown in the row of the item

std::vector<yup::TreeItemComponent*> files { &mainFile };
sources.setSubItems (files);
sources.setOpen (true);

std::vector<yup::TreeItemComponent*> items { &sources, &docs };
treeView.setItemComponents (items);
```

- The tree does not own the components. One that is deleted loses its row,
  and one whose row is out of view, or closed, is kept inside the item
  holding it, where it shows nothing.
- Given again in another order, the items keep their rows, with what is open
  and selected.
- `isOpen()` and `isSelected()` follow the tree, and report their changes as
  the `open` and `selected` properties.
- A row is as tall as the `preferredHeight` of its item, or as what the item
  holds needs and no less than `getDefaultItemHeight()`, and follows them
  when they change.
- A press on a row selects it, also when it lands on a control the item
  holds.

This is what the `TreeItem` elements a `.yui` document writes in a `TreeView`
become, see [Over the records of a list](yui/documents.md#over-the-records-of-a-list).

## Drag and drop

Items are dragged out when their `getDragSourceDescription()` returns something:
the selected items travel together, and the drag carries their descriptions
(an array when there are several). Nothing is draggable by default.

The tree is also a drop target. As the pointer moves, the row under it decides
where the content would land: the top quarter inserts before the row, the
bottom quarter after it (or as the first sub-item of an open item), and the
middle into the item when it `mightContainSubItems()`. The item that would
receive the content answers `isInterestedInDragSource()`, and only then does
the tree show an insertion line or an outline. Hovering over a closed item opens
it after 0.6 seconds, and hovering near the top or bottom edge scrolls.

`TreeView::getDraggedItems()` returns the items being dragged when the drag
started from a tree, which makes reordering a few lines:

```cpp
bool isInterestedInDragSource (const yup::DragAndDropSourceDetails& details) const override
{
    return ! yup::TreeView::getDraggedItems (details).empty();
}

void itemDropped (const yup::DragAndDropSourceDetails& details, int insertIndex) override
{
    for (auto* item : yup::TreeView::getDraggedItems (details))
    {
        auto* oldParent = item->getParentItem();
        const auto oldIndex = item->getIndexInParent();

        if (oldParent == this)
        {
            const auto newIndex = yup::jmin (getNumSubItems() - 1, insertIndex > oldIndex ? insertIndex - 1 : insertIndex);
            moveSubItem (oldIndex, newIndex);
            insertIndex = newIndex + 1;
        }
        else
        {
            addSubItem (oldParent->removeSubItem (oldIndex), insertIndex++);
        }
    }
}
```

The tree never lets content be dropped into one of the dragged items or their
descendants.

## DataTree

`DataTreeViewItem` shows a `DataTree` node and follows it. Its sub-items are
created when it first opens, and from then on children added, removed and moved
in the `DataTree` - including by undo and redo - show up in the tree, and
property changes refresh the row. Override `getItemText()` to show something
other than the node type, and `createSubItem()` to use your own item type for
the children:

```cpp
class NodeItem : public yup::DataTreeViewItem
{
public:
    using DataTreeViewItem::DataTreeViewItem;

    yup::String getItemText() const override { return getDataTree().getProperty ("name").toString(); }

    std::unique_ptr<yup::TreeViewItem> createSubItem (const yup::DataTree& child) override
    {
        return std::make_unique<NodeItem> (child, getUndoManager());
    }
};

tree.setRootItem (std::make_unique<NodeItem> (document, undoManager));
```

Siblings of the same type would share the default unique name, so give them a
distinct `getItemText()` or `getUniqueName()` before saving the openness state.

Dragging and dropping `DataTreeViewItem`s moves their nodes. The move is
recorded in the `UndoManager` given to the item, as a single step even when the
nodes change parent, and the moved items are selected afterwards.

## Saving the openness state

`getOpennessState()` returns a `DataTree` recording which items are open and
selected, by `getUniqueName()`, optionally with the scroll position.
`restoreOpennessState()` applies it again, opening lazy items along the way so
a deep hierarchy comes back whole:

```cpp
const auto state = tree.getOpennessState (true);
// ... later, or after rebuilding the items
tree.restoreOpennessState (state, true);
```

## Styling

The rows use the `ListBox::Style` colors for the background and the selection.
`TreeView::Style` adds `indentGuideColorId`, `disclosureColorId`,
`itemTextColorId`, `itemTextSelectedColorId`, `dropIndicatorColorId` and
`itemHoveredColorId` (the hovered row). They follow the theme palette unless
set explicitly. Colors set on the
`TreeView` reach its rows. Themes paint the rows through the `ComponentStyle`
registered for `TreeViewRow`, which exposes the row's item, depth, open
fraction and layout. See [component styling](component-styling.md).

## Python

`TreeViewItem`, `DataTreeViewItem`, `TreeView` and `TreeViewRow` are available
in the `yup` Python module. Python subclasses of `TreeViewItem` are handed over
to `addSubItem` and `setRootItem` and stay alive with the tree.
`refreshItemComponent` and `DataTreeViewItem.createSubItem` are not bound, and
the item callbacks (`onItemClicked`, `onItemDoubleClicked`,
`onReturnKeyPressed`, `onDeleteKeyPressed`) can be set but not read back.
