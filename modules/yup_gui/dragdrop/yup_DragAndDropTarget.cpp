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

/** Runs the virtual first, then the std::function; the two OR together. */
bool queryInterestedInDragSource (DragAndDropTarget& target, const DragAndDropSourceDetails& details)
{
    if (target.isInterestedInDragSource (details))
        return true;

    return target.onIsInterestedInDragSource && target.onIsInterestedInDragSource (details);
}

/** Runs the virtual first, then the std::function; the two OR together. */
bool performItemDrop (DragAndDropTarget& target, const DragAndDropSourceDetails& details)
{
    if (target.itemDropped (details))
        return true;

    return target.onItemDropped && target.onItemDropped (details);
}

void notifyItemDragEnter (DragAndDropTarget& target, const DragAndDropSourceDetails& details)
{
    target.itemDragEnter (details);

    if (target.onItemDragEnter)
        target.onItemDragEnter (details);
}

void notifyItemDragMove (DragAndDropTarget& target, const DragAndDropSourceDetails& details)
{
    target.itemDragMove (details);

    if (target.onItemDragMove)
        target.onItemDragMove (details);
}

void notifyItemDragExit (DragAndDropTarget& target, const DragAndDropSourceDetails& details)
{
    target.itemDragExit (details);

    if (target.onItemDragExit)
        target.onItemDragExit (details);
}

} // namespace

//==============================================================================

bool DragAndDropTarget::isInterestedInDragSource (const DragAndDropSourceDetails&) { return false; }

void DragAndDropTarget::itemDragEnter (const DragAndDropSourceDetails&) {}

void DragAndDropTarget::itemDragMove (const DragAndDropSourceDetails&) {}

void DragAndDropTarget::itemDragExit (const DragAndDropSourceDetails&) {}

bool DragAndDropTarget::itemDropped (const DragAndDropSourceDetails&) { return false; }

//==============================================================================

Component* DragAndDropTarget::getTargetComponent()
{
    auto* target = dynamic_cast<Component*> (this);

    // A DragAndDropTarget is only meaningful when it is also a Component.
    jassert (target != nullptr);

    return target;
}

//==============================================================================

namespace
{

/* Walks from a component up through its parents, telling the ones that are visible and enabled until one answers
   true. What is told may remove the component it is told on: its parent is found before, and it is given as a
   reference that tells when it is gone. */
template <class Tell>
bool tellDropChain (Component& topmostComponent, Tell&& tell)
{
    for (WeakReference<Component> current (&topmostComponent); current != nullptr;)
    {
        const WeakReference<Component> parent (current->getParentComponent());

        if (current->isVisible() && current->isEnabled() && tell (current))
            return true;

        current = parent;
    }

    return false;
}

} // namespace

bool DragAndDropTarget::dispatchItemDrop (Component& topmostComponent,
                                          const DragAndDropData& data,
                                          const Point<float>& windowPosition)
{
    DragAndDropSourceDetails details;
    details.data = data;

    return tellDropChain (topmostComponent, [&] (const WeakReference<Component>& current)
    {
        details.localPosition = current->getLocalPointFromTopLevel (windowPosition);

        if (auto* target = dynamic_cast<DragAndDropTarget*> (current.get()))
            if (queryInterestedInDragSource (*target, details) && performItemDrop (*target, details))
                return true;

        return current != nullptr && current->internalDragAndDrop (Component::DropPhase::drop, details);
    });
}

//==============================================================================

std::vector<WeakReference<Component>> DragAndDropTarget::dispatchItemDragEnter (Component& topmostComponent,
                                                                                const DragAndDropData& data,
                                                                                const Point<float>& windowPosition)
{
    DragAndDropSourceDetails details;
    details.data = data;

    std::vector<WeakReference<Component>> told;

    tellDropChain (topmostComponent, [&] (const WeakReference<Component>& current)
    {
        details.localPosition = current->getLocalPointFromTopLevel (windowPosition);
        told.push_back (current);

        if (auto* target = dynamic_cast<DragAndDropTarget*> (current.get()))
            if (queryInterestedInDragSource (*target, details))
                notifyItemDragEnter (*target, details);

        if (current != nullptr)
            current->internalDragAndDrop (Component::DropPhase::enter, details);

        return false;
    });

    return told;
}

void DragAndDropTarget::dispatchItemDragMove (Component& topmostComponent,
                                              const DragAndDropData& data,
                                              const Point<float>& windowPosition)
{
    DragAndDropSourceDetails details;
    details.data = data;

    tellDropChain (topmostComponent, [&] (const WeakReference<Component>& current)
    {
        details.localPosition = current->getLocalPointFromTopLevel (windowPosition);

        if (auto* target = dynamic_cast<DragAndDropTarget*> (current.get()))
            if (queryInterestedInDragSource (*target, details))
                notifyItemDragMove (*target, details);

        if (current != nullptr)
            current->internalDragAndDrop (Component::DropPhase::move, details);

        return false;
    });
}

void DragAndDropTarget::dispatchItemDragExit (Component& topmostComponent,
                                              const DragAndDropData& data)
{
    std::vector<WeakReference<Component>> entered;

    tellDropChain (topmostComponent, [&entered] (const WeakReference<Component>& current)
    {
        entered.push_back (current);
        return false;
    });

    dispatchItemDragExit (entered, data);
}

void DragAndDropTarget::dispatchItemDragExit (Span<const WeakReference<Component>> entered,
                                              const DragAndDropData& data)
{
    DragAndDropSourceDetails details;
    details.data = data;

    // Each one told that the drag entered is told that it left, whatever became of it and of the ones around it
    for (const auto& current : entered)
    {
        if (current == nullptr)
            continue;

        if (auto* target = dynamic_cast<DragAndDropTarget*> (current.get()))
            if (queryInterestedInDragSource (*target, details))
                notifyItemDragExit (*target, details);

        if (current != nullptr)
            current->internalDragAndDrop (Component::DropPhase::exit, details);
    }
}

} // namespace yup
