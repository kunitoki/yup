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

bool DragAndDropTarget::dispatchItemDrop (Component& topmostComponent,
                                          const DragAndDropData& data,
                                          const Point<float>& windowPosition)
{
    DragAndDropSourceDetails details;
    details.data = data;

    for (Component* current = &topmostComponent; current != nullptr; current = current->getParentComponent())
    {
        if (current->isVisible() && current->isEnabled())
        {
            details.localPosition = current->getLocalPointFromTopLevel (windowPosition);

            if (auto* target = dynamic_cast<DragAndDropTarget*> (current))
                if (queryInterestedInDragSource (*target, details) && performItemDrop (*target, details))
                    return true;

            if (current->internalDragAndDrop (Component::DropPhase::drop, details))
                return true;
        }
    }

    return false;
}

//==============================================================================

void DragAndDropTarget::dispatchItemDragEnter (Component& topmostComponent,
                                               const DragAndDropData& data,
                                               const Point<float>& windowPosition)
{
    DragAndDropSourceDetails details;
    details.data = data;

    for (Component* current = &topmostComponent; current != nullptr; current = current->getParentComponent())
    {
        if (current->isVisible() && current->isEnabled())
        {
            details.localPosition = current->getLocalPointFromTopLevel (windowPosition);

            if (auto* target = dynamic_cast<DragAndDropTarget*> (current))
                if (queryInterestedInDragSource (*target, details))
                    notifyItemDragEnter (*target, details);

            current->internalDragAndDrop (Component::DropPhase::enter, details);
        }
    }
}

void DragAndDropTarget::dispatchItemDragMove (Component& topmostComponent,
                                              const DragAndDropData& data,
                                              const Point<float>& windowPosition)
{
    DragAndDropSourceDetails details;
    details.data = data;

    for (Component* current = &topmostComponent; current != nullptr; current = current->getParentComponent())
    {
        if (current->isVisible() && current->isEnabled())
        {
            details.localPosition = current->getLocalPointFromTopLevel (windowPosition);

            if (auto* target = dynamic_cast<DragAndDropTarget*> (current))
                if (queryInterestedInDragSource (*target, details))
                    notifyItemDragMove (*target, details);

            current->internalDragAndDrop (Component::DropPhase::move, details);
        }
    }
}

void DragAndDropTarget::dispatchItemDragExit (Component& topmostComponent,
                                              const DragAndDropData& data)
{
    DragAndDropSourceDetails details;
    details.data = data;

    for (Component* current = &topmostComponent; current != nullptr; current = current->getParentComponent())
    {
        if (current->isVisible() && current->isEnabled())
        {
            if (auto* target = dynamic_cast<DragAndDropTarget*> (current))
                if (queryInterestedInDragSource (*target, details))
                    notifyItemDragExit (*target, details);

            current->internalDragAndDrop (Component::DropPhase::exit, details);
        }
    }
}

} // namespace yup
