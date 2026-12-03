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
    Edits a value as a text over a component, for the `edit (...)` calls of a `.yui` document.

    A YuiBuilder asks it to open over the component a handler names, with the text of the value,
    and writes the value of what was typed when the edit is committed. One edit is open at a time.

    In the applications linking yup_gui_widgets a builder comes with one showing an
    InPlaceTextEditor. Give it another with YuiBuilder::setValueEditor to edit values another way,
    as in a popup of the application, or to edit them without that module.

    @see YuiBuilder::setValueEditor, YuiDocument::setValueEditor

    @tags{UI}
*/
class YUP_API YuiValueEditor
{
public:
    /** Called with the text of an edit that was committed. */
    using Commit = std::function<void (const String& text)>;

    virtual ~YuiValueEditor() = default;

    /** Opens the editor over a component, in place of the edit under way, which is dropped.

        @param anchor    The component showing what is edited, which the editor covers.
        @param text      The text the editor opens with.
        @param parent    The component the editor is added to, which is the anchor or holds it.
        @param onCommit  Called once the edit is committed with another text than the one it opened
                         with, and never after close().
    */
    virtual void open (Component& anchor, const String& text, Component* parent, Commit onCommit) = 0;

    /** Closes the editor, dropping what was typed. */
    virtual void close() = 0;
};

} // namespace yup
