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

Size<float> TextSizeCache::getSize (const String& text, const Font& font)
{
    if (isMeasured && measuredText == text && measuredFont == font)
        return size;

    StyledText styledText;
    {
        auto modifier = styledText.startUpdate();
        modifier.setWrap (StyledText::noWrap);
        modifier.appendText (text.isEmpty() ? String (" ") : text, font);
    }

    const auto bounds = styledText.getComputedTextBounds();

    measuredText = text;
    measuredFont = font;
    size = { text.isEmpty() ? 0.0f : bounds.getWidth(), bounds.getHeight() };
    isMeasured = true;

    return size;
}

bool TextSizeCache::hasSizeChanged (const String& text, const Font& font)
{
    if (! isMeasured)
        return false;

    const auto previous = size;
    return getSize (text, font) != previous;
}

} // namespace yup
