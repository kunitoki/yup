/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

namespace yup
{

//==============================================================================

namespace
{

struct TreeItemIds
{
    static inline const Identifier text { "text" };
    static inline const Identifier open { "open" };
    static inline const Identifier selected { "selected" };
};

} // namespace

//==============================================================================
/* The item of a tree showing a component, with the items of its sub-items. */
class TreeItemComponent::Node final : public TreeViewItem
{
public:
    explicit Node (TreeItemComponent& componentToShow)
        : component (std::addressof (componentToShow))
    {
        component->node = this;
    }

    ~Node() override
    {
        if (component != nullptr)
            component->node = nullptr;
    }

    /* Makes the sub-items those of the component, keeping the ones that already are. */
    void update()
    {
        if (component == nullptr)
            return;

        int index = 0;

        for (const auto& reference : component->subItems)
        {
            auto* subItem = static_cast<TreeItemComponent*> (reference.get());

            if (subItem == nullptr)
                continue;

            if (subItem->node == nullptr || subItem->node->getParentItem() != this)
                addSubItem (subItem->createNode(), index);
            else if (const auto current = subItem->node->getIndexInParent(); current != index)
                moveSubItem (current, index);

            ++index;
        }

        while (getNumSubItems() > index)
            removeSubItem (getNumSubItems() - 1);
    }

    String getItemText() const override
    {
        return component != nullptr ? component->text : String();
    }

    float getItemHeight() const override
    {
        return toldHeight = measureHeight();
    }

    /* The row is laid out again once the component asks for another height than the tree was told. */
    void layoutChanged()
    {
        if (measureHeight() != toldHeight)
            itemChanged();
    }

    float measureHeight() const
    {
        if (component == nullptr || ! component->hasContent())
            return 0.0f;

        if (const auto preferred = RowContentHolder::getPreferredLength (*component, true))
            return *preferred;

        // What the item holds is given the room it needs, in a row no shorter than the others
        const auto content = component->getContentSize();
        const auto needed = content.has_value() ? content->getHeight() : 0.0f;
        const auto* view = getOwnerView();

        return view != nullptr ? jmax (needed, view->getDefaultItemHeight()) : needed;
    }

    void refreshItemComponent (std::unique_ptr<Component>& content) override
    {
        if (component == nullptr || ! component->hasContent())
        {
            content.reset();
            return;
        }

        auto& holder = reuseOrCreate<RowContentHolder> (content);
        holder.show (component);

        // A press on a control of an item selects the item, as one beside the control does
        holder.onPress = [this]
        {
            if (! isSelected())
                setSelected (true);
        };

        holder.onLayoutChanged = [this] (Component&) { layoutChanged(); };
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (component != nullptr)
            component->openChanged (isNowOpen);
    }

    void itemSelectionChanged (bool isNowSelected) override
    {
        if (component != nullptr)
            component->selectionChanged (isNowSelected);
    }

    TreeItemComponent* component;
    mutable float toldHeight = 0.0f;
};

//==============================================================================

TreeItemComponent::TreeItemComponent()
{
    setWantsMouseEvents (false, true);
}

TreeItemComponent::~TreeItemComponent()
{
    // The tree shows the item no longer, and its row goes now: the item is not asked anything from here on
    if (auto* shown = std::exchange (node, nullptr))
    {
        shown->component = nullptr;

        if (auto* parent = shown->getParentItem())
            parent->removeSubItem (shown->getIndexInParent());
    }
}

//==============================================================================

void TreeItemComponent::setText (const String& newText)
{
    if (text == newText)
        return;

    text = newText;
    notifyPropertyChanged (TreeItemIds::text);

    if (node != nullptr)
        node->itemChanged();
}

void TreeItemComponent::setOpen (bool shouldBeOpen)
{
    if (open == shouldBeOpen)
        return;

    // The tree opens the item, and tells it when it is
    if (node != nullptr)
        node->setOpen (shouldBeOpen);
    else
        openChanged (shouldBeOpen);
}

void TreeItemComponent::openChanged (bool isNowOpen)
{
    if (std::exchange (open, isNowOpen) != isNowOpen)
        notifyPropertyChanged (TreeItemIds::open);
}

void TreeItemComponent::selectionChanged (bool isNowSelected)
{
    if (std::exchange (selected, isNowSelected) != isNowSelected)
        notifyPropertyChanged (TreeItemIds::selected);
}

//==============================================================================

void TreeItemComponent::setSubItems (Span<TreeItemComponent* const> newSubItems)
{
    const auto isGiven = [this] (const Component* subItem)
    {
        return std::any_of (subItems.begin(), subItems.end(), [subItem] (const auto& given)
        {
            return given.get() == subItem;
        });
    };

    const auto previous = std::exchange (subItems, {});

    for (auto* subItem : newSubItems)
    {
        if (subItem == nullptr || subItem == this || isGiven (subItem))
            continue;

        // One that another item kept is taken from it
        if (auto* other = static_cast<TreeItemComponent*> (subItem->keeper.get()); other != nullptr && other != this)
            other->letGoOf (*subItem);

        subItem->keeper = this;

        // One that is nowhere is kept here until a row shows it
        if (subItem->getParentComponent() == nullptr)
            getStore().addChildComponent (*subItem);

        subItems.emplace_back (subItem);
    }

    if (node != nullptr)
        node->update();

    // A component that is a sub-item no longer is let go of, unless another item took it since
    for (const auto& reference : previous)
    {
        auto* subItem = static_cast<TreeItemComponent*> (reference.get());

        if (subItem != nullptr && ! isGiven (subItem) && subItem->keeper.get() == this)
            letGoOf (*subItem);
    }
}

/* Gives up a sub-item: the row that showed it shows nothing, and it is kept here no longer. */
void TreeItemComponent::letGoOf (TreeItemComponent& subItem)
{
    const auto isSubItem = [&subItem] (const auto& given)
    {
        return given.get() == std::addressof (subItem);
    };

    const bool wasGiven = std::erase_if (subItems, isSubItem) > 0;

    subItem.keeper = nullptr;

    if (auto* holder = dynamic_cast<RowContentHolder*> (subItem.getParentComponent()))
        holder->show (nullptr);

    if (store != nullptr && subItem.getParentComponent() == store.get())
        store->removeChildComponent (subItem);

    if (wasGiven && node != nullptr)
        node->update();
}

void TreeItemComponent::layoutChanged()
{
    if (node != nullptr)
        node->layoutChanged();
}

int TreeItemComponent::getNumSubItems() const noexcept
{
    return static_cast<int> (std::count_if (subItems.begin(), subItems.end(), [] (const auto& subItem)
    {
        return subItem != nullptr;
    }));
}

TreeViewItem* TreeItemComponent::getTreeViewItem() const noexcept
{
    return node;
}

//==============================================================================

/* Where the sub-items are while no row shows them: inside the item, showing nothing. */
Component& TreeItemComponent::getStore()
{
    if (store == nullptr)
    {
        auto kept = std::make_unique<RowContentHolder::Store>();
        kept->onLayoutChanged = [] (Component& subItem)
        {
            if (auto* item = dynamic_cast<TreeItemComponent*> (&subItem))
                item->layoutChanged();
        };

        store = std::move (kept);
        addChildComponent (*store);
    }

    return *store;
}

std::unique_ptr<TreeViewItem> TreeItemComponent::createNode()
{
    // An item shown elsewhere is shown there no longer
    if (auto* shown = std::exchange (node, nullptr))
    {
        shown->component = nullptr;

        if (auto* parent = shown->getParentItem())
            parent->removeSubItem (shown->getIndexInParent());
    }

    auto created = std::make_unique<Node> (*this);
    created->update();
    created->setOpen (open);

    return created;
}

std::vector<TreeItemComponent*> TreeItemComponent::findItems (Span<Component* const> components)
{
    std::vector<TreeItemComponent*> items;

    for (auto* component : components)
        if (auto* item = dynamic_cast<TreeItemComponent*> (component))
            items.push_back (item);

    return items;
}

bool TreeItemComponent::hasContent() const
{
    for (int index = 0; index < getNumChildComponents(); ++index)
        if (getChildComponent (index)->isVisible())
            return true;

    return false;
}

//==============================================================================

const ComponentTypeInfo& TreeItemComponent::getClassTypeInfo()
{
    static const auto info = ComponentTypeBuilder<TreeItemComponent> (Identifier ("TreeItem"), RowComponent::getClassTypeInfo())
                                 .description ("An item of a TreeView. The TreeItem elements it holds are its sub-items, and what else it holds is shown in its row in place of its text, laid out as a Row lays it out.")
                                 .property (TreeItemIds::text, &TreeItemComponent::getText, &TreeItemComponent::setText, String(), "The text of the item, shown when it holds nothing to show in its place.")
                                 .state (TreeItemIds::open, &TreeItemComponent::isOpen, &TreeItemComponent::setOpen, false, "Whether the sub-items are shown, also when it was the user who opened the item.")
                                 .state (TreeItemIds::selected, &TreeItemComponent::isSelected, false, "Whether the item is selected.")
                                 .childAttacher ([] (Component& parent, Component& child)
                                 {
                                     // A sub-item is inside the item from the start, to be a row once the others are made
                                     if (dynamic_cast<TreeItemComponent*> (&child) != nullptr)
                                         static_cast<TreeItemComponent&> (parent).getStore().addChildComponent (child);
                                     else
                                         parent.addAndMakeVisible (child);
                                 })
                                 .childArranger ([] (Component& parent, Span<Component* const> children)
                                 {
                                     const auto items = findItems (children);
                                     static_cast<TreeItemComponent&> (parent).setSubItems (items);
                                 })
                                 .build();

    return info;
}

} // namespace yup
