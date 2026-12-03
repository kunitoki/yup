/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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
namespace
{

using PaletteRole = ThemePalette::Role;

constexpr float widgetCornerRadius = 4.0f;
constexpr float defaultTextHeight = 14.0f;

// The curated geometry: the defaults live in the widget descriptors
struct CuratedGeometry
{
    static inline const Identifier cornerRadius { "cornerRadius" };
    static inline const Identifier outlineWidth { "outlineWidth" };
    static inline const Identifier focusedOutlineWidth { "focusedOutlineWidth" };
    static inline const Identifier trackWidth { "trackWidth" };
    static inline const Identifier thumbInset { "thumbInset" };
    static inline const Identifier rotaryInset { "rotaryInset" };
    static inline const Identifier rotaryDialInset { "rotaryDialInset" };
    static inline const Identifier rotaryDialOutlineWidth { "rotaryDialOutlineWidth" };
    static inline const Identifier rotaryPointerInset { "rotaryPointerInset" };
    static inline const Identifier rotaryPointerWidth { "rotaryPointerWidth" };
    static inline const Identifier rotaryArcWidth { "rotaryArcWidth" };

    static float getOutlineWidth (const Component& component, bool focused)
    {
        return component.findPropertyAs<float> (focused ? focusedOutlineWidth : outlineWidth);
    }

    // Unset, the corner radius makes a pill of the given size
    static float getCornerRadius (const Component& component, float pillSize)
    {
        const auto radius = component.findProperty (cornerRadius);
        return radius.isVoid() ? pillSize * 0.5f : VariantConverter<float>::fromVar (radius);
    }
};

//==============================================================================

/** Lays a text out in what its widget keeps for whoever paints it, and returns it laid out.

    The text is laid out again only when the text, the font, the size or the way it is laid out are not the ones of
    what is kept. That comparison is all there is to tell that a text changed: the widget tells nothing.
*/
const StyledText& layoutKeptText (TextLayoutCache& kept,
                                  const String& text,
                                  const Font& font,
                                  const Size<float>& size,
                                  StyledText::HorizontalAlign horizontalAlign,
                                  StyledText::VerticalAlign verticalAlign,
                                  StyledText::TextOverflow overflow,
                                  StyledText::TextWrap wrap)
{
    auto modifier = kept.styledText.startUpdate();
    modifier.setHorizontalAlign (horizontalAlign);
    modifier.setVerticalAlign (verticalAlign);
    modifier.setOverflow (overflow);
    modifier.setWrap (wrap);

    if (kept.text != text || kept.font != font || kept.styledText.getMaxSize() != size)
    {
        modifier.clear();
        modifier.setMaxSize (size);
        modifier.appendText (text, font);

        kept.text = text;
        kept.font = font;
    }

    return kept.styledText;
}

} // namespace
} // namespace yup
