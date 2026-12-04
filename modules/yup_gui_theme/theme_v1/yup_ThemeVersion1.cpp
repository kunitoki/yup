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

//==============================================================================

#if YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT
extern const uint8_t MonaSansFont_data[];
extern const std::size_t MonaSansFont_size;
#endif

#if YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT
extern const uint8_t JetBrainsMonoFont_data[];
extern const std::size_t JetBrainsMonoFont_size;
#endif

#if YUP_EMBED_DEFAULT_THEME_ICON_FONT
extern const uint8_t FontAwesome7Font_data[];
extern const std::size_t FontAwesome7Font_size;
#endif

//==============================================================================

namespace
{

void paintPopupMenu (Graphics& g, const ApplicationTheme& theme, const PopupMenu& p)
{
    const auto localBounds = p.getLocalBounds();
    const auto cornerRadius = p.findPropertyAs<float> (CuratedGeometry::cornerRadius);
    const auto outlineWidth = p.findPropertyAs<float> (CuratedGeometry::outlineWidth);
    const auto itemCornerRadius = p.findPropertyAs<float> ("itemCornerRadius");
    const auto* styleState = p.getStyleState();
    const bool hasStyledShadows = styleState != nullptr && (! styleState->getShadows().empty() || ! styleState->getGlows().empty());

    // The drop shadow fills the paint margin the menu has around it inside a parent unless style rules supply shadows or glows.
    if (const auto paintBounds = p.getPaintBounds(); ! hasStyledShadows && paintBounds != localBounds)
    {
        const auto room = jmin (localBounds.getX() - paintBounds.getX(),
                                localBounds.getY() - paintBounds.getY(),
                                paintBounds.getRight() - localBounds.getRight(),
                                paintBounds.getBottom() - localBounds.getBottom());

        g.setFillColor (Colors::black.withAlpha (0.6f));
        g.setFeather (room * 0.6f);
        g.fillRoundedRect (localBounds.translated (0.0f, room * 0.25f), cornerRadius);

        g.setFillColor (Colors::black.withAlpha (0.35f));
        g.setFeather (room * 0.2f);
        g.fillRoundedRect (localBounds.translated (0.0f, 1.0f), cornerRadius);
        g.setFeather (0.0f);
    }

    const auto& palette = theme.getPalette (p);
    const auto borderColor = theme.findColor (p, PopupMenu::Style::menuBorder).value_or (palette.getColor (PaletteRole::outline));

    // Draw menu background
    g.setFillColor (theme.findColor (p, PopupMenu::Style::menuBackground).value_or (palette.getColor (PaletteRole::surfaceRaised)));
    g.fillRoundedRect (localBounds, cornerRadius);

    // Draw border
    if (outlineWidth > 0.0f && ! borderColor.isTransparent())
    {
        g.setStrokeColor (borderColor);
        g.setStrokeWidth (outlineWidth);
        g.strokeRoundedRect (localBounds.reduced (outlineWidth * 0.5f), cornerRadius);
    }

    // Draw items
    int itemIndex = -1;
    auto itemFont = theme.getDefaultFont();

    for (const auto& item : p)
    {
        ++itemIndex;
        const auto rect = item->area;

        if (rect.isEmpty())
            continue;

        // Skip custom components as they render themselves
        if (item->isCustomComponent())
            continue;

        g.setOpacity (1.0f);

        if (! item->isSeparator())
        {
            if (const auto itemBg = theme.findColor (p, PopupMenu::Style::menuItemBackground); itemBg && ! itemBg->isTransparent())
            {
                g.setFillColor (*itemBg);
                g.fillRoundedRect (rect.reduced (2.0f, 1.0f), itemCornerRadius);
            }
        }

        // Draw hover background or active submenu background
        if (item->isHovered && ! item->isSeparator() && item->isEnabled)
        {
            Color highlightColor;

            // Check if this item is currently showing its submenu (active submenu)
            if (p.isItemShowingSubmenu (itemIndex))
            {
                highlightColor = theme.findColor (p, PopupMenu::Style::menuItemBackgroundActiveSubmenu)
                                     .value_or (palette.getColor (PaletteRole::accent).withAlpha (0.15f));
            }
            else
            {
                highlightColor = theme.findColor (p, PopupMenu::Style::menuItemBackgroundHighlighted)
                                     .value_or (palette.getColor (PaletteRole::accent).withAlpha (0.3f));
            }

            g.setFillColor (highlightColor);
            g.fillRoundedRect (rect.reduced (2.0f, 1.0f), itemCornerRadius);
        }
        // Also highlight active submenu items even when not hovered
        else if (! item->isSeparator() && item->isEnabled && p.isItemShowingSubmenu (itemIndex))
        {
            auto activeSubmenuColor = theme.findColor (p, PopupMenu::Style::menuItemBackgroundActiveSubmenu)
                                          .value_or (palette.getColor (PaletteRole::accent).withAlpha (0.15f));

            g.setFillColor (activeSubmenuColor);
            g.fillRoundedRect (rect.reduced (2.0f, 1.0f), itemCornerRadius);
        }

        if (item->isSeparator())
        {
            // Draw separator line
            auto lineY = rect.getCenterY();
            g.setStrokeColor (borderColor);
            g.setStrokeWidth (1.0f);
            g.strokeLine (rect.getX() + 8.0f, lineY, rect.getRight() - 8.0f, lineY);
        }
        else
        {
            // Draw menu item text
            auto textColor = item->textColor.value_or (theme.findColor (p, PopupMenu::Style::menuItemText).value_or (palette.getColor (PaletteRole::text)));
            if (! item->isEnabled)
                textColor = theme.findColor (p, PopupMenu::Style::menuItemTextDisabled).value_or (palette.getColor (PaletteRole::textMuted));

            g.setFillColor (textColor);

            const auto textRect = p.getItemTextBounds (itemIndex);
            g.fillFittedText (layoutKeptText (item->textLayoutCache, item->text, itemFont, textRect.getSize(), StyledText::left, StyledText::top, StyledText::ellipsis, StyledText::noWrap), textRect);

            // Draw checkmark if ticked
            if (item->isTicked)
            {
                const auto checkRect = p.getItemTickBounds (itemIndex);
                g.setStrokeColor (textColor);
                g.setStrokeWidth (2.0f);
                g.strokeLine (checkRect.getX() + 2.0f, checkRect.getCenterY(), checkRect.getCenterX(), checkRect.getBottom() - 2.0f);
                g.strokeLine (checkRect.getCenterX(), checkRect.getBottom() - 2.0f, checkRect.getRight() - 2.0f, checkRect.getY() + 2.0f);
            }

            // Draw shortcut text
            if (item->shortcutKeyText.isNotEmpty())
            {
                const auto shortcutRect = p.getItemShortcutBounds (itemIndex);
                const auto shortcutFont = itemFont.withHeight (itemFont.getHeight() - 1.0f);

                g.setOpacity (0.7f);
                g.setFillColor (textColor);
                g.fillFittedText (layoutKeptText (item->shortcutKeyTextLayoutCache, item->shortcutKeyText, shortcutFont, shortcutRect.getSize(), StyledText::right, StyledText::top, StyledText::ellipsis, StyledText::noWrap), shortcutRect);
                g.setOpacity (1.0f);
            }

            // Draw submenu arrow
            if (item->isSubMenu())
            {
                const auto arrowRect = p.getItemArrowBounds (itemIndex);
                g.setStrokeColor (textColor);
                g.setStrokeWidth (1.5f);
                g.strokeLine (arrowRect.getX() + 2.0f, arrowRect.getY() + 2.0f, arrowRect.getRight() - 2.0f, arrowRect.getCenterY());
                g.strokeLine (arrowRect.getRight() - 2.0f, arrowRect.getCenterY(), arrowRect.getX() + 2.0f, arrowRect.getBottom() - 2.0f);
            }
        }
    }

    // Paint scroll indicators if needed
    if (p.needsScrolling())
    {
        g.setFillColor (theme.findColor (p, PopupMenu::Style::menuItemText).value_or (palette.getColor (PaletteRole::text)));

        // Up arrow
        if (p.canScrollUp())
        {
            auto upBounds = p.getScrollUpBounds();
            auto center = upBounds.getCenter();
            auto arrowSize = 4.0f;

            Path upArrow;
            upArrow.moveTo (center.getX(), center.getY() - arrowSize * 0.5f);
            upArrow.lineTo (center.getX() - arrowSize, center.getY() + arrowSize * 0.5f);
            upArrow.lineTo (center.getX() + arrowSize, center.getY() + arrowSize * 0.5f);
            upArrow.close();

            g.fillPath (upArrow);
        }

        // Down arrow
        if (p.canScrollDown())
        {
            auto downBounds = p.getScrollDownBounds();
            auto center = downBounds.getCenter();
            auto arrowSize = 4.0f;

            Path downArrow;
            downArrow.moveTo (center.getX(), center.getY() + arrowSize * 0.5f);
            downArrow.lineTo (center.getX() - arrowSize, center.getY() - arrowSize * 0.5f);
            downArrow.lineTo (center.getX() + arrowSize, center.getY() - arrowSize * 0.5f);
            downArrow.close();

            g.fillPath (downArrow);
        }
    }
}

//==============================================================================

void paintResizableCorner (Graphics& g, const ApplicationTheme& theme, const ResizableCorner& corner)
{
    const auto bounds = corner.getLocalBounds().reduced (2.0f);
    const auto lineColor = theme.findColor (corner, ResizableCorner::Style::lineColorId)
                               .value_or (theme.getPalette (corner).getColor (PaletteRole::textMuted));

    g.setStrokeColor (lineColor);
    g.setStrokeWidth (1.5f);
    g.setStrokeCap (StrokeCap::Round);

    for (int i = 1; i <= 3; ++i)
    {
        const auto offset = bounds.getWidth() * static_cast<float> (i) / 3.0f;
        g.strokeLine (bounds.getRight() - offset, bounds.getBottom(), bounds.getRight(), bounds.getBottom() - offset);
    }
}

//==============================================================================

void mapPaletteThemeVersion1 (const ThemePalette& palette, ApplicationTheme& theme)
{
    const auto background = palette.getColor (PaletteRole::background);
    const auto surfaceRaised = palette.getColor (PaletteRole::surfaceRaised);
    const auto outline = palette.getColor (PaletteRole::outline);
    const auto text = palette.getColor (PaletteRole::text);
    const auto textMuted = palette.getColor (PaletteRole::textMuted);
    const auto accent = palette.getColor (PaletteRole::accent);

    const auto set = [&theme] (const Identifier& colorId, Color color)
    {
        theme.setPaletteColor (colorId, color);
    };

    set (DocumentWindow::Style::backgroundColorId, background);

    set (PopupMenu::Style::menuBackground, surfaceRaised);
    set (PopupMenu::Style::menuBorder, outline);
    set (PopupMenu::Style::menuItemText, text);
    set (PopupMenu::Style::menuItemTextDisabled, textMuted);
    set (PopupMenu::Style::menuItemBackground, Colors::transparentBlack);
    set (PopupMenu::Style::menuItemBackgroundHighlighted, accent.withAlpha (0.3f));
    set (PopupMenu::Style::menuItemBackgroundActiveSubmenu, accent.withAlpha (0.15f));

    set (ResizableCorner::Style::lineColorId, textMuted.withAlpha (0.6f));

#if YUP_MODULE_AVAILABLE_yup_gui_widgets
    mapWidgetsPaletteThemeVersion1 (palette, theme);
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_dialogs
    mapDialogsPaletteThemeVersion1 (palette, theme);
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_gui
    mapAudioGuiPaletteThemeVersion1 (palette, theme);
#endif
}

} // namespace

//==============================================================================

ApplicationTheme::Ptr createThemeVersion1 (const ThemePalette& palette)
{
    ApplicationTheme::Ptr theme (new ApplicationTheme);

#if YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT
    {
        if (auto font = Font::loadFontFromData (Span (&MonaSansFont_data[0], MonaSansFont_size)); font.failed())
            yup::Logger::outputDebugString (font.getErrorMessage());
        else
            theme->setDefaultFont (font.getValue()
                .withAxisValue("wdth", 90.0f)
                .withAxisValue("wght", 290.0f));
    }
#else
    if (auto font = Font::loadSerifSystemTextFont(); font.wasOk())
        theme->setDefaultFont (font.getValue());
    else
        yup::Logger::outputDebugString (font.getErrorMessage());
#endif

#if YUP_EMBED_DEFAULT_THEME_ICON_FONT
    {
        if (auto font = Font::loadFontFromData (Span (&FontAwesome7Font_data[0], FontAwesome7Font_size)); font.failed())
            yup::Logger::outputDebugString (font.getErrorMessage());
        else
            theme->setDefaultIconFont (font.getValue());
    }
#endif

#if YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT
    {
        if (auto font = Font::loadFontFromData (Span (&JetBrainsMonoFont_data[0], JetBrainsMonoFont_size)); font.failed())
            yup::Logger::outputDebugString (font.getErrorMessage());
        else
            theme->setDefaultMonospaceFont (font.getValue());
    }
#else
    if (auto font = Font::loadMonospaceSystemTextFont(); font.wasOk())
        theme->setDefaultMonospaceFont (font.getValue());
    else
        yup::Logger::outputDebugString (font.getErrorMessage());
#endif

    theme->setDefaultFont (theme->getDefaultFont().withHeight (defaultTextHeight));
    theme->setDefaultMonospaceFont (theme->getDefaultMonospaceFont().withHeight (defaultTextHeight));

    theme->setComponentStyle<PopupMenu> (ComponentStyle::createStyle<PopupMenu> (paintPopupMenu));
    theme->setComponentStyle<ResizableCorner> (ComponentStyle::createStyle<ResizableCorner> (paintResizableCorner));

#if YUP_MODULE_AVAILABLE_yup_gui_widgets
    installWidgetsThemeVersion1 (*theme);
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_code
    installCodeThemeVersion1 (*theme);
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_dialogs
    installDialogsThemeVersion1 (*theme);
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_gui
    installAudioGuiThemeVersion1 (*theme);
#endif

    theme->setPaletteMapping (mapPaletteThemeVersion1);
    theme->setPalette (palette);

    return theme;
}

//==============================================================================

ApplicationTheme::Ptr createApplicationTheme()
{
    return createThemeVersion1();
}

} // namespace yup
