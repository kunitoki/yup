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

namespace yup
{
namespace
{

//==============================================================================

void paintDialogWindow (Graphics& g, const ApplicationTheme& theme, const DialogWindow& d)
{
    const auto panel = d.getPanelBounds();
    const auto& palette = theme.getPalette (d);
    const bool insideParent = d.getParentComponent() != nullptr;
    const bool hasRoomAround = panel != d.getLocalBounds();
    const auto cornerRadius = hasRoomAround ? d.findPropertyAs<float> (CuratedGeometry::cornerRadius) : 0.0f;
    const auto outlineWidth = d.findPropertyAs<float> (CuratedGeometry::outlineWidth);

    // Inside a parent the dialog covers it: what is around the panel is dimmed
    if (insideParent)
    {
        g.setFillColor (theme.findColor (d, DialogWindow::Style::scrimColorId).value_or (Colors::black.withAlpha (0.5f)));
        g.fillAll();
    }

    // A panel with room around it casts a shadow: half as far in a window of its own, which has less room than a parent
    if (hasRoomAround)
    {
        const auto reach = insideParent ? 1.0f : 0.5f;

        g.setFillColor (Colors::black.withAlpha (0.35f));
        g.setFeather (40.0f * reach);
        g.fillRoundedRect (panel.translated (0.0f, 12.0f * reach), cornerRadius);

        g.setFillColor (Colors::black.withAlpha (0.25f));
        g.setFeather (6.0f);
        g.fillRoundedRect (panel.translated (0.0f, 2.0f), cornerRadius);
        g.setFeather (0.0f);
    }

    // One step above the background, so the buttons and the tracks of what the dialog holds stand out on it
    g.setFillColor (theme.findColor (d, DialogWindow::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surface)));
    g.fillRoundedRect (panel, cornerRadius);

    // A decorated window has the frame of the system
    const auto borderColor = theme.findColor (d, DialogWindow::Style::borderColorId).value_or (palette.getColor (PaletteRole::outline));
    if (hasRoomAround && outlineWidth > 0.0f && ! borderColor.isTransparent())
    {
        g.setStrokeColor (borderColor);
        g.setStrokeWidth (outlineWidth);
        g.strokeRoundedRect (panel.reduced (outlineWidth * 0.5f), cornerRadius);
    }

    if (! d.hasCustomIcon())
    {
        const char* glyph = nullptr;

        switch (d.getOptions().iconType)
        {
            case DialogWindow::IconType::info:
                glyph = YUP_ICON_INFO;
                break;

            case DialogWindow::IconType::warning:
                glyph = YUP_ICON_TRIANGLE_EXCLAMATION;
                break;

            case DialogWindow::IconType::error:
                glyph = YUP_ICON_XMARK;
                break;

            case DialogWindow::IconType::question:
                glyph = YUP_ICON_QUESTION;
                break;

            case DialogWindow::IconType::success:
                glyph = YUP_ICON_CHECK;
                break;

            case DialogWindow::IconType::noIcon:
                break;
        }

        // The glyph sits in a round badge of its own color, faded
        if (glyph != nullptr)
        {
            const auto badge = d.getIconBounds();
            const auto iconColor = theme.findColor (d, DialogWindow::Style::iconColorId).value_or (palette.getColor (PaletteRole::accent));

            g.setFillColor (iconColor.withAlpha (0.16f));
            g.fillEllipse (badge);

            g.setFillColor (iconColor);
            g.fillFittedText (String::fromUTF8 (glyph), theme.getDefaultIconFont().withHeight (badge.getHeight() * 0.45f), badge, Justification::center);
        }
    }

    g.setFillColor (theme.findColor (d, DialogWindow::Style::titleTextColorId).value_or (palette.getColor (PaletteRole::text)));
    g.fillFittedText (d.getTitleStyledText(), d.getTitleBounds());

    g.setFillColor (theme.findColor (d, DialogWindow::Style::messageTextColorId).value_or (palette.getColor (PaletteRole::textMuted)));
    g.fillFittedText (d.getMessageStyledText(), d.getMessageBounds());
}

//==============================================================================

void mapDialogsPaletteThemeVersion1 (const ThemePalette& palette, ApplicationTheme& theme)
{
    const auto surface = palette.getColor (PaletteRole::surface);
    const auto outline = palette.getColor (PaletteRole::outline);
    const auto text = palette.getColor (PaletteRole::text);
    const auto textMuted = palette.getColor (PaletteRole::textMuted);
    const auto accent = palette.getColor (PaletteRole::accent);
    const auto onAccent = palette.getColor (PaletteRole::onAccent);

    const auto set = [&theme] (const Identifier& colorId, Color color)
    {
        theme.setPaletteColor (colorId, color);
    };

    set (DialogWindow::Style::backgroundColorId, surface);
    set (DialogWindow::Style::borderColorId, outline);
    set (DialogWindow::Style::titleTextColorId, text);
    set (DialogWindow::Style::messageTextColorId, textMuted);
    set (DialogWindow::Style::iconColorId, accent);
    set (DialogWindow::Style::defaultButtonColorId, accent);
    set (DialogWindow::Style::defaultButtonTextColorId, onAccent);
}

void installDialogsThemeVersion1 (ApplicationTheme& theme)
{
    theme.setComponentStyle<DialogWindow> (ComponentStyle::createStyle<DialogWindow> (paintDialogWindow));

    // The scrim dims the parent of a dialog in a light palette as in a dark one, so it doesn't follow the palette
    theme.setColor (DialogWindow::Style::scrimColorId, Colors::black.withAlpha (0.5f));
}

} // namespace
} // namespace yup
