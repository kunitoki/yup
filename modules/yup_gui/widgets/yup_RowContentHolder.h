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

#pragma once

namespace yup
{

//==============================================================================
/**
    The content of a row that is a component of someone else.

    The component fills the holder while it is shown. Once the holder shows another, or goes away, the component
    is given back to the one it was taken from, where it shows nothing and still reads what is around it: the
    tokens, the functions and the styles of the components it is in.

    A press on the component, or on anything it holds, is told through onPress, for the row to be selected by a
    press on a control it shows as it is by one beside it.

    @see ListBox::setRowComponents, TreeItemComponent
*/
class RowContentHolder final : public Component
{
public:
    //==============================================================================
    RowContentHolder();
    ~RowContentHolder() override;

    //==============================================================================
    /** Shows a component, or nothing, giving back the one shown before. */
    void show (Component* newContent);

    /** Called when a button goes down on what is shown. */
    std::function<void()> onPress;

    /** Called when what is shown asks for another size, as its preferred size or the size of its content. */
    std::function<void (Component&)> onLayoutChanged;

    //==============================================================================
    /** Where the components are kept while no row shows them: it shows nothing, and tells when one of them
        asks for another size.
    */
    class Store final : public Component
    {
    public:
        Store();

        /** Called when a component kept here asks for another size. */
        std::function<void (Component&)> onLayoutChanged;

        /** @internal */
        void childLayoutChanged (Component& child) override;
    };

    //==============================================================================
    /** Returns how long a component asks its row to be with its preferred size, or nothing when it does not ask. */
    static std::optional<float> getPreferredLength (const Component& component, bool isVertical);

    //==============================================================================
    /** @internal */
    void resized() override;
    /** @internal */
    void mouseDown (const MouseEvent& event) override;
    /** @internal */
    void childLayoutChanged (Component& child) override;

private:
    WeakReference<Component> content;
    WeakReference<Component> home;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RowContentHolder)
};

} // namespace yup
