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
/** The size of a line of text, kept with the text and the font it was measured from.

    A widget telling the layout it is in how large its text is holds one of these: the text is measured again only
    when it or its font is another, and the widget learns whether a size it told before still holds.

    @code
    std::optional<Size<float>> MyWidget::getContentSize() const
    {
        return textSize.getSize (text, font);
    }

    void MyWidget::setText (String newText)
    {
        text = std::move (newText);

        if (textSize.hasSizeChanged (text, font))
            contentSizeChanged();
    }
    @endcode

    @see Component::getContentSize, TextLayoutCache
*/
class YUP_API TextSizeCache
{
public:
    TextSizeCache() = default;

    /** Returns the size a text takes on one line in a font.

        An empty text takes no width and the height of a line, so what shows it keeps its height.

        @param text  The text to measure.
        @param font  The font it is shown in.
    */
    Size<float> getSize (const String& text, const Font& font);

    /** Tells whether the size told last is no longer the one of a text in a font, which is then the one kept.

        Nothing is measured, and false is returned, as long as no size was asked: nothing depends on it.

        @param text  The text now shown.
        @param font  The font it is shown in.
    */
    bool hasSizeChanged (const String& text, const Font& font);

private:
    String measuredText;
    Font measuredFont;
    Size<float> size;
    bool isMeasured = false;
};

} // namespace yup
