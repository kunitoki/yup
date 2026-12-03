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

RowContentHolder::RowContentHolder()
{
    setOpaque (false);
    setWantsMouseEvents (false, true);

    // The holder takes no press itself: it hears the ones of what it shows
    addMouseListener (this, true);
}

RowContentHolder::~RowContentHolder()
{
    removeMouseListener (this);
    show (nullptr);
}

void RowContentHolder::show (Component* newContent)
{
    // One that another row took since is no longer shown here, whatever this row remembers
    if (content.get() == newContent && (newContent == nullptr || newContent->getParentComponent() == this))
        return;

    // What was shown goes back where it came from, unless something else took it since
    if (auto* shown = content.get(); shown != nullptr && shown->getParentComponent() == this)
    {
        if (auto* kept = home.get())
            kept->addChildComponent (*shown);
        else
            removeChildComponent (*shown);
    }

    content = newContent;
    home = nullptr;

    if (newContent == nullptr)
        return;

    // Taken from another row, it goes back where that row would have given it
    auto* parent = newContent->getParentComponent();

    if (auto* other = dynamic_cast<RowContentHolder*> (parent))
        home = other->home;
    else
        home = parent;

    addAndMakeVisible (*newContent);
    newContent->setBounds (getLocalBounds());
}

std::optional<float> RowContentHolder::getPreferredLength (const Component& component, bool isVertical)
{
    const auto preferred = component.findProperty (isVertical ? Identifier ("preferredHeight") : Identifier ("preferredWidth"));

    if (preferred.isVoid() || static_cast<double> (preferred) < 0.0)
        return std::nullopt;

    return static_cast<float> (static_cast<double> (preferred));
}

void RowContentHolder::resized()
{
    if (auto* shown = content.get())
        shown->setBounds (getLocalBounds());
}

void RowContentHolder::mouseDown ([[maybe_unused]] const MouseEvent& event)
{
    if (onPress != nullptr)
        onPress();
}

void RowContentHolder::childLayoutChanged (Component& child)
{
    if (onLayoutChanged != nullptr)
        onLayoutChanged (child);
}

//==============================================================================

RowContentHolder::Store::Store()
{
    setOpaque (false);
    setWantsMouseEvents (false, false);
}

void RowContentHolder::Store::childLayoutChanged (Component& child)
{
    if (onLayoutChanged != nullptr)
        onLayoutChanged (child);
}

} // namespace yup
