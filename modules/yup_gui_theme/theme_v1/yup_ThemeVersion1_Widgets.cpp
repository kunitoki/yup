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

template <typename Widget>
void paintFocusOutline (Graphics& g, const ApplicationTheme& theme, const Widget& component, Rectangle<float> bounds, float radius)
{
    if (! component.hasKeyboardFocus())
        return;

    const auto color = theme.findColor (component, Widget::Style::focusedOutlineColorId).value_or (theme.getPalette (component).getColor (PaletteRole::accent));
    if (color.isTransparent())
        return;

    g.setStrokeColor (color);
    g.setStrokeWidth (2.0f);
    g.strokeRoundedRect (bounds.reduced (1.0f), radius);
}

struct SliderColors
{
    Color background;
    Color track;
    Color thumb;
    Color thumbOver;
    Color thumbDown;
    Color text;
};

SliderColors getSliderColors (const ApplicationTheme& theme, const Slider& slider)
{
    const auto& palette = theme.getPalette (slider);

    SliderColors colors;
    colors.background = theme.findColor (slider, Slider::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surface));
    colors.track = theme.findColor (slider, Slider::Style::trackColorId).value_or (palette.getColor (PaletteRole::surfaceRaised));
    colors.thumb = theme.findColor (slider, Slider::Style::thumbColorId).value_or (palette.getColor (PaletteRole::accent));
    colors.thumbOver = theme.findColor (slider, Slider::Style::thumbOverColorId).value_or (colors.thumb.brighter (0.3f));
    colors.thumbDown = theme.findColor (slider, Slider::Style::thumbDownColorId).value_or (colors.thumb.darker (0.2f));
    colors.text = theme.findColor (slider, Slider::Style::textColorId).value_or (palette.getColor (PaletteRole::text));
    return colors;
}

void paintRotarySlider (Graphics& g, const ApplicationTheme& theme, const Slider& slider, Rectangle<float> sliderBounds, float rotaryStartAngle, float rotaryEndAngle, float sliderValue)
{
    const auto colors = getSliderColors (theme, slider);

    // A dial is round whatever the shape of the slider: it takes the largest square in the middle of its bounds, and its
    // geometry is in proportion to the smaller side of the slider
    const auto dialSize = jmin (sliderBounds.getWidth(), sliderBounds.getHeight());
    const auto shortSide = jmin (slider.getWidth(), slider.getHeight());
    const auto proportionOfSide = [&] (const Identifier& property)
    {
        return shortSide * slider.findPropertyAs<float> (property);
    };

    auto bounds = sliderBounds.withSizeKeepingCenter (dialSize, dialSize).reduced (proportionOfSide (CuratedGeometry::rotaryInset));
    const auto center = bounds.getCenter();

    const auto fromRadians = rotaryStartAngle;
    const auto toRadians = rotaryEndAngle;
    const auto toCurrentRadians = fromRadians + (toRadians - fromRadians) * sliderValue;

    const auto arcWidth = proportionOfSide (CuratedGeometry::rotaryArcWidth);

    Path backgroundPath;
    backgroundPath.addEllipse (bounds.reduced (proportionOfSide (CuratedGeometry::rotaryDialInset)));

    g.setFillColor (colors.background);
    g.fillPath (backgroundPath);

    g.setStrokeColor (colors.background.darker (0.3f));
    g.setStrokeWidth (proportionOfSide (CuratedGeometry::rotaryDialOutlineWidth));
    g.strokePath (backgroundPath);

    const auto reducedBounds = bounds.reduced (proportionOfSide (CuratedGeometry::rotaryPointerInset));
    const auto pos = center.getPointOnCircumference (
        reducedBounds.getWidth() / 2.0f,
        reducedBounds.getHeight() / 2.0f,
        toCurrentRadians);

    Path foregroundLine;
    foregroundLine.addLine (Line<float> (pos, center).keepOnlyStart (0.25f));

    g.setStrokeCap (StrokeCap::Round);
    g.setStrokeColor (colors.text);
    g.setStrokeWidth (proportionOfSide (CuratedGeometry::rotaryPointerWidth));
    g.strokePath (foregroundLine);

    Path backgroundArc;
    backgroundArc.addCenteredArc (center,
                                  bounds.getWidth() / 2.0f,
                                  bounds.getHeight() / 2.0f,
                                  0.0f,
                                  fromRadians,
                                  toRadians,
                                  true);

    g.setStrokeCap (StrokeCap::Round);
    g.setStrokeColor (colors.track);
    g.setStrokeWidth (arcWidth);
    g.strokePath (backgroundArc);

    Path foregroundArc;
    foregroundArc.addCenteredArc (center,
                                  bounds.getWidth() / 2.0f,
                                  bounds.getHeight() / 2.0f,
                                  0.0f,
                                  fromRadians,
                                  toCurrentRadians,
                                  true);

    auto thumbColor = slider.isCurrentlyBeingDragged() ? colors.thumbDown : (slider.isMouseOver() ? colors.thumbOver : colors.thumb);
    if (! slider.isEnabled())
        thumbColor = thumbColor.withAlpha (0.3f);

    g.setStrokeCap (StrokeCap::Round);
    g.setStrokeColor (thumbColor);
    g.setStrokeWidth (arcWidth);
    g.strokePath (foregroundArc);
}

void paintLinearSlider (Graphics& g, const ApplicationTheme& theme, const Slider& slider, Rectangle<float> sliderBounds, Rectangle<float> thumbBounds, bool isHorizontal, float sliderValue, bool isMouseOver, bool isMouseDown)
{
    const auto colors = getSliderColors (theme, slider);
    const auto trackWidth = slider.findPropertyAs<float> (CuratedGeometry::trackWidth);
    const auto trackRadius = trackWidth * 0.5f;

    // Draw track background
    g.setFillColor (colors.track);
    if (isHorizontal)
        g.fillRoundedRect (sliderBounds.getX(), sliderBounds.getCenterY() - trackRadius, sliderBounds.getWidth(), trackWidth, trackRadius);
    else
        g.fillRoundedRect (sliderBounds.getCenterX() - trackRadius, sliderBounds.getY(), trackWidth, sliderBounds.getHeight(), trackRadius);

    // Draw value track
    g.setFillColor (isMouseDown ? colors.thumbDown : (isMouseOver ? colors.thumbOver : colors.thumb));

    const auto sliderType = slider.getSliderType();
    if (sliderType == Slider::LinearBarHorizontal || sliderType == Slider::LinearBarVertical)
    {
        if (isHorizontal)
            g.fillRoundedRect (sliderBounds.getX(), sliderBounds.getCenterY() - trackRadius, sliderValue * sliderBounds.getWidth(), trackWidth, trackRadius);
        else
            g.fillRoundedRect (sliderBounds.getCenterX() - trackRadius,
                               sliderBounds.getBottom() - (sliderValue * sliderBounds.getHeight()),
                               trackWidth,
                               sliderValue * sliderBounds.getHeight(),
                               trackRadius);
    }
    else
    {
        g.fillEllipse (thumbBounds);
    }
}

void paintTwoValueSlider (Graphics& g, const ApplicationTheme& theme, const Slider& slider, Rectangle<float> sliderBounds, Rectangle<float> minThumbBounds, Rectangle<float> maxThumbBounds, bool isHorizontal, float minValue, float maxValue, bool isMouseOverMinThumb, bool isMouseOverMaxThumb, bool isMouseDown)
{
    const auto colors = getSliderColors (theme, slider);
    const auto trackWidth = slider.findPropertyAs<float> (CuratedGeometry::trackWidth);
    const auto trackRadius = trackWidth * 0.5f;

    // Draw track background
    g.setFillColor (colors.background);
    if (isHorizontal)
        g.fillRoundedRect (sliderBounds.getX(), sliderBounds.getCenterY() - trackRadius, sliderBounds.getWidth(), trackWidth, trackRadius);
    else
        g.fillRoundedRect (sliderBounds.getCenterX() - trackRadius, sliderBounds.getY(), trackWidth, sliderBounds.getHeight(), trackRadius);

    // Draw selected range
    g.setFillColor (colors.track);
    if (isHorizontal)
    {
        const float startX = sliderBounds.getX() + (minValue * sliderBounds.getWidth());
        const float endX = sliderBounds.getX() + (maxValue * sliderBounds.getWidth());
        g.fillRoundedRect (startX, sliderBounds.getCenterY() - trackRadius, endX - startX, trackWidth, trackRadius);
    }
    else
    {
        const float startY = sliderBounds.getBottom() - (minValue * sliderBounds.getHeight());
        const float endY = sliderBounds.getBottom() - (maxValue * sliderBounds.getHeight());
        g.fillRoundedRect (sliderBounds.getCenterX() - trackRadius, endY, trackWidth, startY - endY, trackRadius);
    }

    // Draw the thumbs: the one under the pointer is told from the other, and from itself while it is dragged
    const auto thumbColor = [&] (bool isMouseOverThumb)
    {
        return ! isMouseOverThumb ? colors.thumb : (isMouseDown ? colors.thumbDown : colors.thumbOver);
    };

    g.setFillColor (thumbColor (isMouseOverMinThumb));
    g.fillEllipse (minThumbBounds);

    g.setFillColor (thumbColor (isMouseOverMaxThumb));
    g.fillEllipse (maxThumbBounds);
}

void paintStepperSlider (Graphics& g, const ApplicationTheme& theme, const Slider& slider, Rectangle<float> sliderBounds)
{
    const auto colors = getSliderColors (theme, slider);
    const auto decrement = slider.getDecrementBounds();
    const auto increment = slider.getIncrementBounds();
    const auto radius = jmin (4.0f, jmin (sliderBounds.getWidth(), sliderBounds.getHeight()) * 0.5f);

    g.setFillColor (colors.background);
    g.fillRoundedRect (sliderBounds, radius);

    const auto paintButton = [&] (const Rectangle<float>& bounds, int direction)
    {
        g.setFillColor (slider.getPressedStep() == direction ? colors.thumbDown : colors.track);
        g.fillRoundedRect (bounds.reduced (1.0f), radius);

        // A minus, crossed into a plus on the button raising the value
        const auto center = bounds.getCenter();
        const auto arm = jmin (bounds.getWidth(), bounds.getHeight()) * 0.22f;

        g.setStrokeColor (colors.text);
        g.setStrokeWidth (1.5f);
        g.strokeLine (center.getX() - arm, center.getY(), center.getX() + arm, center.getY());

        if (direction > 0)
            g.strokeLine (center.getX(), center.getY() - arm, center.getX(), center.getY() + arm);
    };

    paintButton (decrement, -1);
    paintButton (increment, 1);

    const auto valueBounds = slider.getTextBounds();

    if (valueBounds.isEmpty())
        return;

    // Whole steps can start at a fractional offset.
    const auto interval = slider.getInterval();
    const auto value = slider.getValue();
    const auto isWhole = interval > 0.0 && approximatelyEqual (interval, std::round (interval)) && exactlyEqual (value, std::round (value));
    const auto text = isWhole ? String::formatted ("%.0f", value) : String (value, jlimit (0, 3, slider.getNumDecimalPlacesToDisplay()));
    const auto font = theme.getDefaultFont().withHeight (jmin (14.0f, valueBounds.getHeight() * 0.6f));

    g.setFillColor (colors.text);
    g.fillFittedText (layoutKeptText (slider.getTextLayoutCache(), text, font, valueBounds.getSize(), StyledText::center, StyledText::middle, StyledText::visible, StyledText::wrap), valueBounds);
}

void paintSlider (Graphics& g, const ApplicationTheme& theme, const Slider& s)
{
    auto sliderBounds = s.getTrackBounds();
    const auto sliderType = s.getSliderType();
    const bool isMouseOver = s.isMouseOver();
    const bool isMouseDown = s.isCurrentlyBeingDragged();

    switch (sliderType)
    {
        case Slider::IncDecButtons:
            paintStepperSlider (g, theme, s, sliderBounds);
            break;

        case Slider::RotaryHorizontalDrag:
        case Slider::RotaryVerticalDrag:
        case Slider::Rotary:
        default:
        {
            constexpr float rotaryStartAngle = degreesToRadians (135.0f);
            constexpr float rotaryEndAngle = rotaryStartAngle + degreesToRadians (270.0f);
            paintRotarySlider (g, theme, s, sliderBounds, rotaryStartAngle, rotaryEndAngle, static_cast<float> (s.getValueNormalised()));
            break;
        }

        case Slider::LinearHorizontal:
        case Slider::LinearVertical:
        case Slider::LinearBarHorizontal:
        case Slider::LinearBarVertical:
        {
            const bool isHorizontal = (sliderType == Slider::LinearHorizontal || sliderType == Slider::LinearBarHorizontal);
            const float sliderValue = static_cast<float> (s.getValueNormalised());

            paintLinearSlider (g, theme, s, sliderBounds, s.getThumbBounds(), isHorizontal, sliderValue, isMouseOver, isMouseDown);
            break;
        }

        case Slider::TwoValueHorizontal:
        case Slider::TwoValueVertical:
        {
            const bool isHorizontal = (sliderType == Slider::TwoValueHorizontal);
            const float minNorm = static_cast<float> (s.getMinValueNormalised());
            const float maxNorm = static_cast<float> (s.getMaxValueNormalised());
            const auto hoveredThumb = s.getHoveredThumb();

            paintTwoValueSlider (g, theme, s, sliderBounds, s.getMinThumbBounds(), s.getMaxThumbBounds(), isHorizontal, minNorm, maxNorm, hoveredThumb == Slider::Thumb::minValue, hoveredThumb == Slider::Thumb::maxValue, isMouseDown);
            break;
        }
    }

    paintFocusOutline (g, theme, s, s.getLocalBounds(), widgetCornerRadius);
}

//==============================================================================

void paintTextEditorSelection (Graphics& g, const ApplicationTheme&, const TextEditor& t, const Rectangle<float>& area)
{
    if (! t.hasSelection())
        return;

    // The selection is told from where the text starts, and moves with it as it scrolls
    const auto offset = area.getTopLeft() - t.getScrollOffset();

    for (const auto& selected : t.getSelectedTextAreas())
        g.fillRect (selected.translated (offset));
}

void paintTextEditorText (Graphics& g, const ApplicationTheme&, const TextEditor& t, const Rectangle<float>& area)
{
    const auto offset = t.getScrollOffset();

    g.fillFittedText (t.getStyledText(), area.translated (-offset.getX(), -offset.getY()));
}

void paintTextEditorCaret (Graphics& g, const ApplicationTheme&, const TextEditor& t, const Rectangle<float>& area)
{
    if (t.hasKeyboardFocus() && t.isCaretVisible())
        g.fillRect (area);
}

void paintTextEditor (Graphics& g, const ApplicationTheme& theme, const TextEditor& t)
{
    auto bounds = t.getLocalBounds();
    const auto cornerRadius = t.findPropertyAs<float> (CuratedGeometry::cornerRadius);
    const auto& palette = theme.getPalette (t);

    // Draw background
    auto backgroundColor = theme.findColor (t, TextEditor::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surface));
    g.setFillColor (backgroundColor);
    g.fillRoundedRect (bounds.reduced (1.0f), cornerRadius);

    // Draw outline
    auto outlineColor = t.hasKeyboardFocus()
                          ? theme.findColor (t, TextEditor::Style::focusedOutlineColorId).value_or (palette.getColor (PaletteRole::accent))
                          : theme.findColor (t, TextEditor::Style::outlineColorId).value_or (palette.getColor (PaletteRole::outline));
    g.setStrokeColor (outlineColor);

    g.setStrokeWidth (CuratedGeometry::getOutlineWidth (t, t.hasKeyboardFocus()));

    g.strokeRoundedRect (bounds.reduced (1.0f), cornerRadius);

    // Draw selection background
    if (t.hasSelection())
    {
        auto selectionColor = theme.findColor (t, TextEditor::Style::selectionColorId).value_or (palette.getColor (PaletteRole::accent).withAlpha (0.4f));
        g.setFillColor (selectionColor);
        paintTextEditorSelection (g, theme, t, t.getTextBounds());
    }

    // Draw text with scroll offset
    auto textColor = theme.findColor (t, TextEditor::Style::textColorId).value_or (palette.getColor (PaletteRole::text));
    g.setFillColor (textColor);
    paintTextEditorText (g, theme, t, t.getTextBounds());

    // Draw caret
    if (t.hasKeyboardFocus() && t.isCaretVisible())
    {
        auto caretColor = theme.findColor (t, TextEditor::Style::caretColorId).value_or (palette.getColor (PaletteRole::text));
        g.setFillColor (caretColor);
        paintTextEditorCaret (g, theme, t, t.getCaretBounds());
    }
}

//==============================================================================

void paintTextButtonText (Graphics& g, const ApplicationTheme&, const TextButton& b, const Rectangle<float>& area)
{
    g.fillFittedText (b.getStyledText(), area);
}

void paintTextButton (Graphics& g, const ApplicationTheme& theme, const TextButton& b)
{
    auto bounds = b.getLocalBounds();
    const auto cornerRadius = b.findPropertyAs<float> (CuratedGeometry::cornerRadius);
    const auto& palette = theme.getPalette (b);

    Color backgroundColor, textColor;

    if (b.isButtonDown())
    {
        backgroundColor = theme.findColor (b, TextButton::Style::backgroundPressedColorId).value_or (palette.getColor (PaletteRole::accent));
        textColor = theme.findColor (b, TextButton::Style::textPressedColorId).value_or (palette.getColor (PaletteRole::onAccent));
    }
    else
    {
        backgroundColor = theme.findColor (b, TextButton::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surfaceRaised));
        textColor = theme.findColor (b, TextButton::Style::textColorId).value_or (palette.getColor (PaletteRole::text));
    }

    if (b.isButtonOver())
        backgroundColor = backgroundColor.mixedWith (palette.getColor (PaletteRole::text), 0.1f, ColorSpace::SRGB);

    // Draw background with flat color (no gradient for modern flat design)
    g.setFillColor (backgroundColor);
    g.fillRoundedRect (bounds.reduced (1.0f), cornerRadius);

    // Draw modern outline
    Color outlineColor = b.hasKeyboardFocus()
                           ? theme.findColor (b, TextButton::Style::focusedOutlineColorId).value_or (palette.getColor (PaletteRole::accent))
                           : theme.findColor (b, TextButton::Style::outlineColorId).value_or (palette.getColor (PaletteRole::outline));
    g.setStrokeColor (outlineColor);

    g.setStrokeWidth (CuratedGeometry::getOutlineWidth (b, b.hasKeyboardFocus()));

    g.strokeRoundedRect (bounds.reduced (1.0f), cornerRadius);

    // Draw text
    g.setFillColor (textColor);
    paintTextButtonText (g, theme, b, b.getTextBounds());
}

//==============================================================================

void paintToggleButtonText (Graphics& g, const ApplicationTheme&, const ToggleButton& b, const Rectangle<float>& area)
{
    if (b.getButtonText().isNotEmpty())
        g.fillFittedText (b.getStyledText(), area);
}

void paintToggleButton (Graphics& g, const ApplicationTheme& theme, const ToggleButton& b)
{
    auto bounds = b.getLocalBounds();
    const auto cornerRadius = b.findPropertyAs<float> (CuratedGeometry::cornerRadius);
    const auto& palette = theme.getPalette (b);

    // Get colors based on toggle state
    auto bgColor = b.getToggleState()
                     ? theme.findColor (b, ToggleButton::Style::backgroundToggledColorId).value_or (palette.getColor (PaletteRole::accent))
                     : theme.findColor (b, ToggleButton::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surfaceRaised));

    auto textColor = b.getToggleState()
                       ? theme.findColor (b, ToggleButton::Style::textToggledColorId).value_or (palette.getColor (PaletteRole::onAccent))
                       : theme.findColor (b, ToggleButton::Style::textColorId).value_or (palette.getColor (PaletteRole::text));

    auto borderColor = b.getToggleState()
                         ? theme.findColor (b, ToggleButton::Style::borderToggledColorId).value_or (palette.getColor (PaletteRole::accent))
                         : theme.findColor (b, ToggleButton::Style::borderColorId).value_or (palette.getColor (PaletteRole::outline));

    // Adjust colors for button state
    if (b.isButtonDown())
    {
        bgColor = bgColor.darker (0.1f);
        borderColor = borderColor.darker (0.1f);
    }
    else if (b.isButtonOver())
    {
        bgColor = bgColor.mixedWith (palette.getColor (PaletteRole::text), 0.1f, ColorSpace::SRGB);
    }

    // Draw background
    g.setFillColor (bgColor);
    g.fillRoundedRect (bounds, cornerRadius);

    const bool focused = b.hasKeyboardFocus();
    if (focused)
        borderColor = theme.findColor (b, ToggleButton::Style::focusedOutlineColorId).value_or (palette.getColor (b.getToggleState() ? PaletteRole::onAccent : PaletteRole::accent));

    g.setStrokeColor (borderColor);
    g.setStrokeWidth (CuratedGeometry::getOutlineWidth (b, focused));
    g.strokeRoundedRect (bounds.reduced (focused ? 1.0f : 0.5f), cornerRadius);

    // Draw text
    g.setFillColor (textColor);
    paintToggleButtonText (g, theme, b, b.getLocalBounds());
}

//==============================================================================

void paintSwitchButton (Graphics& g, const ApplicationTheme& theme, const SwitchButton& s)
{
    const auto switchBounds = s.getTrackBounds();

    // The slot and the handle have their whole inset in a switch as thick as it is by default, and less of it in a thinner one
    constexpr float thicknessOfWholeInset = 28.0f;
    const auto insetScale = jmin (1.0f, (s.isVertical() ? switchBounds.getWidth() : switchBounds.getHeight()) / thicknessOfWholeInset);

    const auto inset = 4.0f * insetScale;
    auto bounds = switchBounds.reduced (inset);
    auto cornerSize = CuratedGeometry::getCornerRadius (s, s.isVertical() ? bounds.getWidth() : bounds.getHeight());

    // Draw shadow/outline
    g.setStrokeColor (Colors::black.withAlpha (0.1f));
    g.setStrokeWidth (2.0f);
    g.strokeRoundedRect (bounds, cornerSize);

    // Fill background based on switch state
    const auto& palette = theme.getPalette (s);
    auto bgColor = s.getToggleState()
                     ? theme.findColor (s, SwitchButton::Style::switchOnBackgroundColorId).value_or (palette.getColor (PaletteRole::accent))
                     : theme.findColor (s, SwitchButton::Style::switchOffBackgroundColorId).value_or (palette.getColor (PaletteRole::surfaceRaised));

    g.setFillColor (bgColor);
    g.fillRoundedRect (bounds, cornerSize);

    // Draw handle
    auto circleBounds = s.getThumbBounds();
    circleBounds = circleBounds.reduced (jmin (s.findPropertyAs<float> (CuratedGeometry::thumbInset) * insetScale, circleBounds.getWidth() * 0.5f));
    auto circleColor = theme.findColor (s, SwitchButton::Style::switchColorId).value_or (palette.getColor (PaletteRole::text));

    g.setFillColor (circleColor);
    g.fillRoundedRect (circleBounds, cornerSize);

    // Add a subtle shadow
    g.setStrokeColor (Colors::black.withAlpha (0.2f));
    g.setStrokeWidth (1.0f);
    g.strokeRoundedRect (circleBounds.reduced (0.5f), cornerSize - 0.5f);

    paintFocusOutline (g, theme, s, switchBounds, jmax (0.0f, cornerSize + inset - 1.0f));
}

//==============================================================================

void paintComboBoxText (Graphics& g, const ApplicationTheme&, const ComboBox& c, const Rectangle<float>& area)
{
    if (! c.getStyledText().isEmpty())
        g.fillFittedText (c.getStyledText(), area);
}

void paintComboBox (Graphics& g, const ApplicationTheme& theme, const ComboBox& c)
{
    const auto bounds = c.getLocalBounds();
    const auto& palette = theme.getPalette (c);
    const auto cornerRadius = c.findPropertyAs<float> (CuratedGeometry::cornerRadius);

    // Draw background
    auto bgColor = theme.findColor (c, ComboBox::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surface));
    g.setFillColor (bgColor);
    g.fillRoundedRect (bounds, cornerRadius);

    // Draw border
    const bool hasFocus = c.hasKeyboardFocus() || c.isPopupShown();
    auto outlineColor = hasFocus
                          ? theme.findColor (c, ComboBox::Style::focusedOutlineColorId).value_or (palette.getColor (PaletteRole::accent))
                          : theme.findColor (c, ComboBox::Style::borderColorId).value_or (palette.getColor (PaletteRole::outline));

    g.setStrokeColor (outlineColor);
    g.setStrokeWidth (CuratedGeometry::getOutlineWidth (c, hasFocus));
    g.strokeRoundedRect (bounds.reduced (0.5f), cornerRadius);

    // Draw text
    auto textColor = theme.findColor (c, ComboBox::Style::textColorId).value_or (palette.getColor (PaletteRole::text));
    g.setFillColor (textColor);
    paintComboBoxText (g, theme, c, c.getTextBounds());

    // Draw arrow
    auto arrowColor = theme.findColor (c, ComboBox::Style::arrowColorId).value_or (palette.getColor (PaletteRole::textMuted));
    g.setFillColor (arrowColor);

    const auto arrowSize = 4.0f;
    const auto center = c.getArrowBounds().getCenter();

    // Draw simple triangle using lines instead of Path
    g.setStrokeColor (arrowColor);
    g.setStrokeWidth (2.0f);

    // Draw downward arrow as lines
    g.strokeLine (center.getX() - arrowSize, center.getY() - arrowSize * 0.5f, center.getX(), center.getY() + arrowSize * 0.5f);
    g.strokeLine (center.getX() + arrowSize, center.getY() - arrowSize * 0.5f, center.getX(), center.getY() + arrowSize * 0.5f);
}

//==============================================================================

void paintLabelText (Graphics& g, const ApplicationTheme&, const Label& l, const Rectangle<float>& area)
{
    if (! l.getStyledText().isEmpty())
        g.fillFittedText (l.getStyledText(), area);
}

void paintLabelTextOutline (Graphics& g, const ApplicationTheme&, const Label& l, const Rectangle<float>& area)
{
    if (! l.getStyledText().isEmpty())
        g.strokeFittedText (l.getStyledText(), area);
}

void paintLabel (Graphics& g, const ApplicationTheme& theme, const Label& l)
{
    const auto bounds = l.getLocalBounds();

    if (const auto backgroundColor = theme.findColor (l, Label::Style::backgroundColorId); backgroundColor && ! backgroundColor->isTransparent())
    {
        g.setFillColor (*backgroundColor);
        g.fillRoundedRect (bounds, widgetCornerRadius);
    }

    if (const auto outlineColor = theme.findColor (l, Label::Style::outlineColorId); outlineColor && ! outlineColor->isTransparent())
    {
        g.setStrokeColor (*outlineColor);
        g.setStrokeWidth (2.0f);
        g.strokeRoundedRect (bounds, widgetCornerRadius);
    }

    if (const auto strokeColor = theme.findColor (l, Label::Style::textStrokeColorId); strokeColor && ! strokeColor->isTransparent())
    {
        g.setStrokeColor (*strokeColor);
        g.setStrokeWidth (l.getStrokeWidth());
        paintLabelTextOutline (g, theme, l, bounds);
    }

    const auto fillColor = theme.findColor (l, Label::Style::textFillColorId).value_or (theme.getPalette (l).getColor (PaletteRole::text));
    g.setFillColor (fillColor);
    paintLabelText (g, theme, l, bounds);
}

//==============================================================================

void paintImageComponentImage (Graphics& g, const ApplicationTheme&, const ImageComponent& c, const Rectangle<float>& area)
{
    const auto imageOpacity = c.getImageOpacity();
    const auto& drawable = c.getDrawable();
    const auto& image = c.getImage();

    if (imageOpacity <= 0.0f || area.isEmpty() || (drawable == nullptr && ! image.isValid()))
        return;

    const auto savedState = g.saveState();
    if (imageOpacity < 1.0f)
        g.setOpacity (g.getOpacity() * imageOpacity);

    if (drawable != nullptr)
        drawable->paint (g, area, c.getFitting(), c.getJustification());
    else
        g.drawFittedImage (image, area, c.getFitting(), c.getJustification());
}

void paintImageComponent (Graphics& g, const ApplicationTheme& theme, const ImageComponent& c)
{
    paintImageComponentImage (g, theme, c, c.getLocalBounds());
}

//==============================================================================

void paintScrollBar (Graphics& g, const ApplicationTheme& theme, const ScrollBar& scrollBar)
{
    // Don't paint if hidden
    if (scrollBar.getVisibilityMode() == ScrollBar::VisibilityMode::alwaysHidden)
        return;

    // Don't paint in auto-hide mode if scrolling is not needed
    if (scrollBar.getVisibilityMode() == ScrollBar::VisibilityMode::autoHide && ! scrollBar.isScrollingNeeded())
        return;

    auto trackBounds = scrollBar.getTrackBounds();
    auto thumbBounds = scrollBar.getThumbBounds().reduced (scrollBar.findPropertyAs<float> (CuratedGeometry::thumbInset));
    auto cornerSize = CuratedGeometry::getCornerRadius (scrollBar, scrollBar.getScrollBarWidth());

    // Draw track (optional, usually invisible on macOS)
    if (const auto trackColor = theme.findColor (scrollBar, ScrollBar::Style::trackColorId); trackColor && ! trackColor->isTransparent())
    {
        g.setFillColor (*trackColor);
        g.fillRect (trackBounds);
    }

    // Draw thumb with rounded caps
    const auto mutedColor = theme.getPalette (scrollBar).getColor (PaletteRole::textMuted);

    Color thumbColor;
    if (scrollBar.isDragging())
        thumbColor = theme.findColor (scrollBar, ScrollBar::Style::thumbDraggingColorId).value_or (mutedColor.withAlpha (0.75f));
    else if (scrollBar.isThumbHovered())
        thumbColor = theme.findColor (scrollBar, ScrollBar::Style::thumbHoverColorId).value_or (mutedColor.withAlpha (0.55f));
    else
        thumbColor = theme.findColor (scrollBar, ScrollBar::Style::thumbColorId).value_or (mutedColor.withAlpha (0.35f));

    g.setFillColor (thumbColor);
    g.fillRoundedRect (thumbBounds, cornerSize);
}

//==============================================================================

void paintJoystickComponent (Graphics& g, const ApplicationTheme& theme, const JoystickComponent& joystick)
{
    const auto bounds = joystick.getLocalBounds();
    const auto& palette = theme.getPalette (joystick);
    const auto thumb = joystick.getThumbPosition();

    if (joystick.getGrabMode() == JoystickComponent::GrabMode::anywhere)
    {
        if (const auto backgroundColor = theme.findColor (joystick, JoystickComponent::Style::backgroundColorId); backgroundColor && ! backgroundColor->isTransparent())
        {
            g.setFillColor (*backgroundColor);
            g.fillRoundedRect (bounds, 4.0f);
        }

        g.setStrokeColor (theme.findColor (joystick, JoystickComponent::Style::guideColorId).value_or (palette.getColor (PaletteRole::textMuted).withAlpha (0.35f)));
        g.setStrokeWidth (1.0f);
        g.strokeLine (bounds.getX(), thumb.getY(), bounds.getRight(), thumb.getY());
        g.strokeLine (thumb.getX(), bounds.getY(), thumb.getX(), bounds.getBottom());

        const auto outlineColor = joystick.hasKeyboardFocus()
                                    ? theme.findColor (joystick, JoystickComponent::Style::focusedOutlineColorId).value_or (palette.getColor (PaletteRole::accent))
                                    : theme.findColor (joystick, JoystickComponent::Style::outlineColorId).value_or (palette.getColor (PaletteRole::outline));
        if (! outlineColor.isTransparent())
        {
            g.setStrokeColor (outlineColor);
            g.strokeRoundedRect (bounds.reduced (0.5f), 4.0f);
        }
    }

    Color thumbColor;
    if (joystick.isDragging())
        thumbColor = theme.findColor (joystick, JoystickComponent::Style::thumbDownColorId).value_or (palette.getColor (PaletteRole::accent));
    else if (joystick.isHovered())
        thumbColor = theme.findColor (joystick, JoystickComponent::Style::thumbOverColorId).value_or (palette.getColor (PaletteRole::accent).withAlpha (0.85f));
    else
        thumbColor = theme.findColor (joystick, JoystickComponent::Style::thumbColorId).value_or (palette.getColor (PaletteRole::text));

    g.setFillColor (thumbColor);
    g.fillEllipse (joystick.getThumbBounds());
}

void paintResizableDivider (Graphics& g, const ApplicationTheme& theme, const ResizableDivider& divider)
{
    const auto bounds = divider.getLocalBounds();
    const auto& palette = theme.getPalette (divider);

    if (const auto backgroundColor = theme.findColor (divider, ResizableDivider::Style::backgroundColorId); backgroundColor && ! backgroundColor->isTransparent())
    {
        g.setFillColor (*backgroundColor);
        g.fillRect (bounds);
    }

    const bool isVertical = divider.getOrientation() == ResizableDivider::Orientation::vertical;
    const bool isActive = divider.isDragging() || divider.isHovered() || divider.hasKeyboardFocus();
    const auto crossExtent = isVertical ? bounds.getWidth() : bounds.getHeight();
    const auto lineThickness = jmin (crossExtent, isActive ? divider.getActiveLineThickness() : divider.getLineThickness());

    Color lineColor;
    if (divider.isDragging())
        lineColor = theme.findColor (divider, ResizableDivider::Style::draggingColorId).value_or (palette.getColor (PaletteRole::accent));
    else if (isActive)
        lineColor = theme.findColor (divider, ResizableDivider::Style::hoverColorId).value_or (palette.getColor (PaletteRole::accent).withAlpha (0.75f));
    else
        lineColor = theme.findColor (divider, ResizableDivider::Style::lineColorId).value_or (palette.getColor (PaletteRole::outline));

    if (lineThickness > 0.0f)
    {
        const auto center = bounds.getCenter();

        g.setFillColor (lineColor);
        g.fillRect (isVertical ? Rectangle<float> (center.getX() - lineThickness * 0.5f, bounds.getY(), lineThickness, bounds.getHeight())
                               : Rectangle<float> (bounds.getX(), center.getY() - lineThickness * 0.5f, bounds.getWidth(), lineThickness));
    }

    if (divider.getGripStyle() == ResizableDivider::GripStyle::none)
        return;

    const auto center = bounds.getCenter();
    const auto mainExtent = isVertical ? bounds.getHeight() : bounds.getWidth();
    const auto gripColor = theme.findColor (divider, ResizableDivider::Style::gripColorId)
                               .value_or (palette.getColor (PaletteRole::textMuted).withAlpha (0.65f));

    g.setFillColor (gripColor);

    if (divider.getGripStyle() == ResizableDivider::GripStyle::pill)
    {
        const auto length = jmin (24.0f, mainExtent * 0.5f);
        const auto width = jmin (4.0f, crossExtent);
        auto pill = isVertical ? Rectangle<float> (0.0f, 0.0f, width, length) : Rectangle<float> (0.0f, 0.0f, length, width);

        g.fillRoundedRect (pill.withCenter (center), width * 0.5f);
        return;
    }

    const auto radius = jmin (1.5f, crossExtent * 0.5f);
    const auto spacing = radius * 4.0f;

    for (int i = -1; i <= 1; ++i)
    {
        const auto offset = spacing * static_cast<float> (i);
        const auto dotCenter = isVertical ? center.translated (0.0f, offset) : center.translated (offset, 0.0f);

        g.fillEllipse (Rectangle<float> (0.0f, 0.0f, radius * 2.0f, radius * 2.0f).withCenter (dotCenter));
    }
}

//==============================================================================

void paintProgressBar (Graphics& g, const ApplicationTheme& theme, const ProgressBar& progressBar)
{
    const auto bounds = progressBar.getLocalBounds();
    const auto cornerSize = CuratedGeometry::getCornerRadius (progressBar, bounds.getHeight());

    // Get colors
    const auto backgroundColor = theme.findColor (progressBar, ProgressBar::Style::backgroundColorId)
                                     .value_or (theme.getPalette (progressBar).getColor (PaletteRole::surfaceRaised));
    const auto foregroundColor = theme.findColor (progressBar, ProgressBar::Style::foregroundColorId)
                                     .value_or (theme.getPalette (progressBar).getColor (PaletteRole::accent));

    // Draw background track
    g.setFillColor (backgroundColor);
    g.fillRoundedRect (bounds, cornerSize);

    const auto progress = progressBar.getProgress();

    if (progressBar.isIndeterminate())
    {
        // The stripes are as wide as the bar is high: lower than a pixel it has none to draw
        if (bounds.getHeight() < 1.0f)
            return;

        // Indeterminate mode - draw animated diagonal stripes, moved by a pair of them in a cycle of the animation
        const auto stripeWidth = bounds.getHeight() * 2.0f;
        const auto halfStripeWidth = stripeWidth * 0.5f;
        // Reverse animation direction (right to left becomes left to right)
        const auto position = stripeWidth * (1.0f - static_cast<float> (progressBar.getAnimationPhase()));

        auto state = g.saveState();

        Path clipPath;
        clipPath.addRoundedRectangle (progressBar.getLocalBounds(), cornerSize);
        g.setClipPath (clipPath);

        // Build two separate paths for alternating solid color shades
        Path stripesLight;
        Path stripesDark;
        int stripeIndex = 0;

        // Use half stripe width for spacing so stripes are closer together
        for (auto x = -position; x < bounds.getWidth() + stripeWidth; x += halfStripeWidth)
        {
            // Alternate between the two paths
            Path& currentPath = (stripeIndex % 2 == 0) ? stripesLight : stripesDark;

            currentPath.addQuadrilateral (
                x, 0.0f, x + halfStripeWidth, 0.0f, x, bounds.getHeight(), x - halfStripeWidth, bounds.getHeight());

            ++stripeIndex;
        }

        // Draw all stripes with solid colors (no alpha blending)
        g.setFillColor (foregroundColor);
        g.fillPath (stripesLight);

        g.setFillColor (foregroundColor.darker (0.15f));
        g.fillPath (stripesDark);
    }
    else
    {
        // Normal mode - draw filled portion with rounded rect clipping
        const auto filledWidth = bounds.getWidth() * static_cast<float> (jlimit (0.0, 1.0, progress));

        if (filledWidth > 0.0f)
        {
            auto state = g.saveState();

            Path clipPath;
            clipPath.addRoundedRectangle (progressBar.getLocalBounds(), cornerSize);
            g.setClipPath (clipPath);

            // Draw the filled bar
            auto filledBounds = bounds.withWidth (filledWidth);
            g.setFillColor (foregroundColor);
            g.fillRect (filledBounds);
        }
    }
}

//==============================================================================

void paintListBox (Graphics& g, const ApplicationTheme& theme, const ListBox& listBox)
{
    const auto bounds = listBox.getLocalBounds();
    const auto& palette = theme.getPalette (listBox);

    g.setFillColor (theme.findColor (listBox, ListBox::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surface)));
    g.fillRect (bounds);

    g.setStrokeColor (theme.findColor (listBox, ListBox::Style::outlineColorId).value_or (palette.getColor (PaletteRole::outline)));
    g.setStrokeWidth (1.0f);
    g.strokeRect (bounds);

    // The pull-to-refresh indicator lives in the space the content reveals when pulled from its start.
    const auto progress = listBox.getPullToRefreshProgress();
    const auto revealed = -listBox.getScrollPosition();

    if (progress <= 0.0f || revealed <= 0.0f)
        return;

    const auto indicatorSize = listBox.getRefreshIndicatorSize();
    const auto along = jmin (revealed, indicatorSize) * 0.5f;
    const auto center = listBox.getOrientation() == ListBox::Orientation::vertical
                          ? Point<float> (bounds.getCenterX(), bounds.getY() + along)
                          : Point<float> (bounds.getX() + along, bounds.getCenterY());

    const auto radius = indicatorSize * 0.2f;
    const auto spin = listBox.isRefreshing()
                        ? static_cast<float> (Time::getMillisecondCounter() % 1000) / 1000.0f * MathConstants<float>::twoPi
                        : 0.0f;
    const auto startAngle = spin - MathConstants<float>::halfPi;

    Path arc;
    arc.addArc (center.getX() - radius, center.getY() - radius, radius * 2.0f, radius * 2.0f, startAngle, startAngle + progress * MathConstants<float>::twoPi * 0.8f, true);

    g.setStrokeColor (theme.findColor (listBox, ListBox::Style::refreshIndicatorColorId).value_or (palette.getColor (PaletteRole::accent)));
    g.setStrokeWidth (indicatorSize * 0.06f);
    g.strokePath (arc);
}

//==============================================================================

void paintListBoxItemIcon (Graphics& g, const ApplicationTheme&, const ListBoxItem& item, const Rectangle<float>& area)
{
    if (area.isEmpty())
        return;

    if (const auto drawable = item.getIconDrawable())
        drawable->paint (g, area, Fitting::scaleToFit, Justification::center);
    else if (const auto image = item.getIconImage(); image.isValid())
        g.drawImage (image, area);
}

void paintListBoxItemText (Graphics& g, const ApplicationTheme& theme, const ListBoxItem& item, const Rectangle<float>& area)
{
    const auto text = item.getText();

    if (text.isEmpty() || area.isEmpty())
        return;

    const auto font = theme.getDefaultFont();
    const auto fontSize = jmin (area.getHeight() * 0.6f, font.getHeight());

    g.fillFittedText (layoutKeptText (item.getTextLayoutCache(), text, font.withHeight (fontSize), area.getSize(), StyledText::left, StyledText::middle, StyledText::ellipsis, StyledText::noWrap), area);
}

void paintListBoxItem (Graphics& g, const ApplicationTheme& theme, const ListBoxItem& item)
{
    const auto& palette = theme.getPalette (item);

    // Determine background color
    Color backgroundColor;

    if (item.isSelected())
        backgroundColor = theme.findColor (item, ListBoxItem::Style::backgroundColorSelectedId).value_or (palette.getColor (PaletteRole::accent));
    else if (item.isHovered())
        backgroundColor = theme.findColor (item, ListBoxItem::Style::backgroundColorHoveredId).value_or (palette.getColor (PaletteRole::text).withAlpha (0.06f));
    else
        backgroundColor = theme.findColor (item, ListBoxItem::Style::backgroundColorId).value_or (Colors::transparentBlack);

    // Fill background
    if (backgroundColor.getAlpha() > 0)
    {
        g.setFillColor (backgroundColor);
        g.fillRect (item.getLocalBounds());
    }

    // Draw icon
    paintListBoxItemIcon (g, theme, item, item.getIconBounds());

    // Draw text
    auto text = item.getText();
    auto textBounds = item.getTextBounds();
    if (text.isNotEmpty() && ! textBounds.isEmpty())
    {
        Color textColor;

        if (item.isSelected())
            textColor = theme.findColor (item, ListBoxItem::Style::textColorSelectedId).value_or (palette.getColor (PaletteRole::onAccent));
        else
            textColor = theme.findColor (item, ListBoxItem::Style::textColorId).value_or (palette.getColor (PaletteRole::text));

        g.setFillColor (textColor);
        paintListBoxItemText (g, theme, item, textBounds);
    }
}

//==============================================================================

void paintTreeViewRowIcon (Graphics& g, const ApplicationTheme&, const TreeViewRow& row, const Rectangle<float>& area)
{
    if (row.getItem() != nullptr && row.hasItemIcon() && ! area.isEmpty())
        row.getItem()->paintItemIcon (g, area, row.isItemSelected());
}

void paintTreeViewRowText (Graphics& g, const ApplicationTheme& theme, const TreeViewRow& row, const Rectangle<float>& area)
{
    const auto& text = row.getItemText();

    if (text.isEmpty() || area.isEmpty())
        return;

    const auto font = theme.getDefaultFont().withHeight (jmin (area.getHeight() * 0.6f, 16.0f));

    g.fillFittedText (layoutKeptText (row.getTextLayoutCache(), text, font, area.getSize(), StyledText::left, StyledText::middle, StyledText::ellipsis, StyledText::noWrap), area);
}

void paintTreeViewRow (Graphics& g, const ApplicationTheme& theme, const TreeViewRow& row)
{
    const auto* view = row.getOwnerView();

    if (view == nullptr || row.getItem() == nullptr)
        return;

    const auto& palette = theme.getPalette (row);

    const auto indentSize = view->getIndentSize();

    // The selection is painted under the row by the list; the hover only shows on unselected rows.
    if (row.isItemHovered() && ! row.isItemSelected())
    {
        g.setFillColor (theme.findColor (row, TreeView::Style::itemHoveredColorId).value_or (palette.getColor (PaletteRole::text).withAlpha (0.06f)));
        g.fillRect (row.getLocalBounds());
    }

    // One guide per ancestor level, under the center of that ancestor's disclosure button.
    if (view->areIndentGuidesVisible() && indentSize > 0.0f)
    {
        g.setStrokeColor (theme.findColor (row, TreeView::Style::indentGuideColorId).value_or (palette.getColor (PaletteRole::textMuted).withAlpha (0.3f)));
        g.setStrokeWidth (1.0f);

        for (int level = 0; level < row.getDepth(); ++level)
        {
            const auto x = std::floor ((static_cast<float> (level) + 0.5f) * indentSize) + 0.5f;
            g.strokeLine (x, 0.0f, x, row.getHeight());
        }
    }

    if (const auto disclosureBounds = row.getDisclosureBounds(); ! disclosureBounds.isEmpty())
    {
        // A chevron pointing right, turning to point down as the item opens.
        const auto size = jmin (disclosureBounds.getWidth(), disclosureBounds.getHeight()) * 0.3f;
        const auto center = disclosureBounds.getCenter();

        Path chevron;
        chevron.moveTo (-0.25f, -0.5f);
        chevron.lineTo (0.25f, 0.0f);
        chevron.lineTo (-0.25f, 0.5f);
        chevron.transform (AffineTransform::rotation (row.getOpenFraction() * MathConstants<float>::halfPi)
                               .scaled (size)
                               .translated (center.getX(), center.getY()));

        g.setStrokeColor (theme.findColor (row, TreeView::Style::disclosureColorId).value_or (palette.getColor (PaletteRole::textMuted)));
        g.setStrokeWidth (1.5f);
        g.setStrokeCap (StrokeCap::Round);
        g.setStrokeJoin (StrokeJoin::Round);
        g.strokePath (chevron);
    }

    if (row.hasCustomContent())
        return;

    paintTreeViewRowIcon (g, theme, row, row.getIconBounds());

    const auto& text = row.getItemText();
    const auto textBounds = row.getTextBounds();

    if (text.isEmpty() || textBounds.isEmpty())
        return;

    const auto textColor = row.isItemSelected()
                             ? theme.findColor (row, TreeView::Style::itemTextSelectedColorId).value_or (palette.getColor (PaletteRole::onAccent))
                             : theme.findColor (row, TreeView::Style::itemTextColorId).value_or (palette.getColor (PaletteRole::text));

    g.setFillColor (textColor);
    paintTreeViewRowText (g, theme, row, textBounds);
}

//==============================================================================

constexpr float tabBarTrackCornerRadius = 8.0f;
constexpr float tabBarPillCornerRadius = 5.0f;

void paintTabBar (Graphics& g, const ApplicationTheme& theme, const TabBar& bar)
{
    const auto& palette = theme.getPalette (bar);
    auto bounds = bar.getLocalBounds();
    const auto indicator = bar.getIndicatorBounds();
    const auto trackColor = theme.findColor (bar, TabBar::Style::trackColorId).value_or (palette.getColor (PaletteRole::surface));
    const auto focusColor = theme.findColor (bar, TabBar::Style::focusedOutlineColorId).value_or (palette.getColor (PaletteRole::accent));

    if (bar.getVariant() == TabBar::Variant::pill)
    {
        g.setFillColor (trackColor);
        g.fillRoundedRect (bounds, tabBarTrackCornerRadius);

        if (indicator.isEmpty())
            return;

        // A soft shadow of layered fills, narrow enough to stay inside the track.
        constexpr int numShadowLayers = 3;

        for (int i = numShadowLayers; i > 0; --i)
        {
            const auto spread = static_cast<float> (i) * 0.7f;
            g.setFillColor (Colors::black.withAlpha (0.03f + static_cast<float> (numShadowLayers - i) * 0.02f));
            g.fillRoundedRect (indicator.reduced (-spread).translated (0.0f, 0.5f), tabBarPillCornerRadius + spread);
        }

        g.setFillColor (theme.findColor (bar, TabBar::Style::indicatorColorId).value_or (palette.getColor (PaletteRole::surfaceRaised)));
        g.fillRoundedRect (indicator, tabBarPillCornerRadius);

        if (bar.isFocusIndicatorVisible())
        {
            g.setStrokeColor (focusColor);
            g.setStrokeWidth (2.0f);
            g.strokeRoundedRect (indicator.reduced (-1.0f), tabBarPillCornerRadius + 1.0f);
        }

        return;
    }

    const auto vertical = bar.getOrientation() == TabBar::Orientation::vertical;
    const auto hairline = vertical ? (bar.isFlipped() ? bounds.removeFromLeft (1.0f) : bounds.removeFromRight (1.0f))
                                   : (bar.isFlipped() ? bounds.removeFromTop (1.0f) : bounds.removeFromBottom (1.0f));

    g.setFillColor (trackColor);
    g.fillRect (hairline);

    if (! indicator.isEmpty())
    {
        g.setFillColor (theme.findColor (bar, TabBar::Style::underlineColorId).value_or (palette.getColor (PaletteRole::accent)));
        g.fillRoundedRect (indicator, 1.0f);
    }

    if (bar.isFocusIndicatorVisible())
    {
        g.setStrokeColor (focusColor);
        g.setStrokeWidth (2.0f);
        g.strokeRoundedRect (bar.getLocalBounds().reduced (1.0f), widgetCornerRadius);
    }
}

void paintTabButtonIcon (Graphics& g, const ApplicationTheme& theme, const TabButton& button, const Rectangle<float>& area)
{
    if (area.isEmpty())
        return;

    if (button.getIconImage().isValid())
    {
        g.drawImage (button.getIconImage(), area);
        return;
    }

    // Never shortened: a glyph wider than its box would become an ellipsis the icon font doesn't have.
    g.fillFittedText (button.getIconGlyph(), theme.getDefaultIconFont().withHeight (area.getHeight() * 0.85f), area, Justification::center);
}

void paintTabButtonText (Graphics& g, const ApplicationTheme&, const TabButton& button, const Rectangle<float>& area)
{
    if (area.isEmpty())
        return;

    g.fillFittedText (layoutKeptText (button.getTextLayoutCache(), button.getText(), button.getFont (button.isSelected()), area.getSize(), StyledText::left, StyledText::middle, StyledText::ellipsis, StyledText::noWrap), area);
}

void paintTabButton (Graphics& g, const ApplicationTheme& theme, const TabButton& button)
{
    const auto& palette = theme.getPalette (button);
    const auto selected = button.isSelected();
    const auto alpha = button.isEnabled() ? 1.0f : 0.4f;
    const auto hoveredColor = theme.findColor (button, TabButton::Style::hoveredBackgroundColorId).value_or (palette.getColor (PaletteRole::text).withAlpha (0.06f));

    // The selected background is the indicator, painted by the bar so it can slide between tabs.
    if (button.isButtonOver() && ! selected && button.isEnabled())
    {
        g.setFillColor (hoveredColor);
        g.fillRoundedRect (button.getLocalBounds(), button.findPropertyAs<float> (CuratedGeometry::cornerRadius));
    }

    const auto textColor = (selected ? theme.findColor (button, TabButton::Style::textSelectedColorId).value_or (palette.getColor (PaletteRole::text))
                                     : theme.findColor (button, TabButton::Style::textColorId).value_or (palette.getColor (PaletteRole::textMuted)))
                               .withMultipliedAlpha (alpha);

    if (const auto iconBounds = button.getIconBounds(); ! iconBounds.isEmpty())
    {
        g.setFillColor (textColor);
        paintTabButtonIcon (g, theme, button, iconBounds);
    }

    if (const auto textBounds = button.getTextBounds(); ! textBounds.isEmpty())
    {
        g.setFillColor (textColor);
        paintTabButtonText (g, theme, button, textBounds);
    }

    if (const auto closeBounds = button.getCloseBounds(); ! closeBounds.isEmpty())
    {
        if (button.isCloseButtonOver())
        {
            g.setFillColor (hoveredColor.withMultipliedAlpha (2.0f));
            g.fillRoundedRect (closeBounds, closeBounds.getWidth() * 0.5f);
        }

        const auto cross = closeBounds.reduced (closeBounds.getWidth() * 0.3f);
        g.setStrokeColor (theme.findColor (button, TabButton::Style::closeButtonColorId).value_or (palette.getColor (PaletteRole::textMuted)).withMultipliedAlpha (alpha));
        g.setStrokeWidth (1.5f);
        g.setStrokeCap (StrokeCap::Round);
        g.strokeLine (cross.getTopLeft(), cross.getBottomRight());
        g.strokeLine (cross.getTopRight(), cross.getBottomLeft());
    }

    if (const auto arrowBounds = button.getArrowBounds(); ! arrowBounds.isEmpty())
    {
        const auto center = arrowBounds.getCenter();
        const auto size = arrowBounds.getWidth() * 0.35f;

        Path chevron;
        chevron.moveTo (center.getX() - size, center.getY() - size * 0.5f);
        chevron.lineTo (center.getX(), center.getY() + size * 0.5f);
        chevron.lineTo (center.getX() + size, center.getY() - size * 0.5f);

        g.setStrokeColor (textColor);
        g.setStrokeWidth (1.5f);
        g.setStrokeCap (StrokeCap::Round);
        g.setStrokeJoin (StrokeJoin::Round);
        g.strokePath (chevron);
    }
}

//==============================================================================

void mapWidgetsPaletteThemeVersion1 (const ThemePalette& palette, ApplicationTheme& theme)
{
    const auto background = palette.getColor (PaletteRole::background);
    const auto surface = palette.getColor (PaletteRole::surface);
    const auto surfaceRaised = palette.getColor (PaletteRole::surfaceRaised);
    const auto outline = palette.getColor (PaletteRole::outline);
    const auto text = palette.getColor (PaletteRole::text);
    const auto textMuted = palette.getColor (PaletteRole::textMuted);
    const auto accent = palette.getColor (PaletteRole::accent);
    const auto onAccent = palette.getColor (PaletteRole::onAccent);
    const auto hovered = text.withAlpha (0.06f);
    const auto lightest = palette.getMode() == ThemePalette::Mode::dark ? text : background;

    const auto set = [&theme] (const Identifier& colorId, Color color)
    {
        theme.setPaletteColor (colorId, color);
    };

    set (Slider::Style::backgroundColorId, surface);
    set (Slider::Style::trackColorId, surfaceRaised);
    set (Slider::Style::thumbColorId, accent);
    set (Slider::Style::thumbOverColorId, accent.brighter (0.3f));
    set (Slider::Style::thumbDownColorId, accent.darker (0.2f));
    set (Slider::Style::textColorId, text);
    set (Slider::Style::focusedOutlineColorId, accent);

    set (TextButton::Style::backgroundColorId, surfaceRaised);
    set (TextButton::Style::backgroundPressedColorId, accent);
    set (TextButton::Style::textColorId, text);
    set (TextButton::Style::textPressedColorId, onAccent);
    set (TextButton::Style::outlineColorId, outline);
    set (TextButton::Style::focusedOutlineColorId, accent);

    set (ToggleButton::Style::backgroundColorId, surfaceRaised);
    set (ToggleButton::Style::backgroundToggledColorId, accent);
    set (ToggleButton::Style::textColorId, text);
    set (ToggleButton::Style::textToggledColorId, onAccent);
    set (ToggleButton::Style::borderColorId, outline);
    set (ToggleButton::Style::borderToggledColorId, accent);

    set (SwitchButton::Style::switchOffBackgroundColorId, surfaceRaised);
    set (SwitchButton::Style::switchOnBackgroundColorId, accent);
    set (SwitchButton::Style::switchColorId, lightest);
    set (SwitchButton::Style::focusedOutlineColorId, accent);

    set (TextEditor::Style::backgroundColorId, surface);
    set (TextEditor::Style::textColorId, text);
    set (TextEditor::Style::caretColorId, text);
    set (TextEditor::Style::outlineColorId, outline);
    set (TextEditor::Style::focusedOutlineColorId, accent);
    set (TextEditor::Style::selectionColorId, accent.withAlpha (0.4f));

    set (ComboBox::Style::backgroundColorId, surface);
    set (ComboBox::Style::textColorId, text);
    set (ComboBox::Style::arrowColorId, textMuted);
    set (ComboBox::Style::borderColorId, outline);
    set (ComboBox::Style::focusedOutlineColorId, accent);

    set (Label::Style::textFillColorId, text);
    set (Label::Style::textStrokeColorId, Colors::transparentBlack);
    set (Label::Style::backgroundColorId, Colors::transparentBlack);
    set (Label::Style::outlineColorId, Colors::transparentBlack);

    set (ScrollBar::Style::trackColorId, Colors::transparentBlack);
    set (ScrollBar::Style::thumbColorId, textMuted.withAlpha (0.35f));
    set (ScrollBar::Style::thumbHoverColorId, textMuted.withAlpha (0.55f));
    set (ScrollBar::Style::thumbDraggingColorId, textMuted.withAlpha (0.75f));

    set (ProgressBar::Style::backgroundColorId, surfaceRaised);
    set (ProgressBar::Style::foregroundColorId, accent);

    set (ResizableDivider::Style::backgroundColorId, Colors::transparentBlack);
    set (ResizableDivider::Style::lineColorId, outline);
    set (ResizableDivider::Style::hoverColorId, accent.withAlpha (0.75f));
    set (ResizableDivider::Style::draggingColorId, accent);
    set (ResizableDivider::Style::gripColorId, textMuted.withAlpha (0.65f));

    set (JoystickComponent::Style::backgroundColorId, surface);
    set (JoystickComponent::Style::outlineColorId, outline);
    set (JoystickComponent::Style::focusedOutlineColorId, accent);
    set (JoystickComponent::Style::guideColorId, textMuted.withAlpha (0.35f));
    set (JoystickComponent::Style::thumbColorId, text);
    set (JoystickComponent::Style::thumbOverColorId, accent.withAlpha (0.85f));
    set (JoystickComponent::Style::thumbDownColorId, accent);

    set (ListBox::Style::backgroundColorId, surface);
    set (ListBox::Style::outlineColorId, outline);
    set (ListBox::Style::rowBackgroundColorId, Colors::transparentBlack);
    set (ListBox::Style::selectedRowBackgroundColorId, accent);
    set (ListBox::Style::hoveredRowBackgroundColorId, hovered);
    set (ListBox::Style::refreshIndicatorColorId, accent);

    set (ListBoxItem::Style::textColorId, text);
    set (ListBoxItem::Style::textColorSelectedId, onAccent);
    set (ListBoxItem::Style::backgroundColorId, Colors::transparentBlack);
    set (ListBoxItem::Style::backgroundColorSelectedId, accent);
    set (ListBoxItem::Style::backgroundColorHoveredId, hovered);

    set (TreeView::Style::indentGuideColorId, textMuted.withAlpha (0.3f));
    set (TreeView::Style::disclosureColorId, textMuted);
    set (TreeView::Style::itemTextColorId, text);
    set (TreeView::Style::itemTextSelectedColorId, onAccent);
    set (TreeView::Style::dropIndicatorColorId, accent);
    set (TreeView::Style::itemHoveredColorId, hovered);

    set (TabBar::Style::trackColorId, surface);
    set (TabBar::Style::indicatorColorId, surfaceRaised);
    set (TabBar::Style::underlineColorId, accent);
    set (TabBar::Style::focusedOutlineColorId, accent);

    set (TabButton::Style::textColorId, textMuted);
    set (TabButton::Style::textSelectedColorId, text);
    set (TabButton::Style::hoveredBackgroundColorId, hovered);
    set (TabButton::Style::closeButtonColorId, textMuted);
}

void installWidgetsThemeVersion1 (ApplicationTheme& theme)
{
    theme.setComponentStyle<Slider> (ComponentStyle::createStyle<Slider> (paintSlider));
    theme.setComponentStyle<TextButton> (ComponentStyle::createStyle<TextButton> (paintTextButton));
    theme.setComponentStyle<ToggleButton> (ComponentStyle::createStyle<ToggleButton> (paintToggleButton));
    theme.setComponentStyle<SwitchButton> (ComponentStyle::createStyle<SwitchButton> (paintSwitchButton));
    theme.setComponentStyle<TextEditor> (ComponentStyle::createStyle<TextEditor> (paintTextEditor));
    theme.setComponentStyle<ComboBox> (ComponentStyle::createStyle<ComboBox> (paintComboBox));
    theme.setComponentStyle<Label> (ComponentStyle::createStyle<Label> (paintLabel));
    theme.setComponentStyle<ImageComponent> (ComponentStyle::createStyle<ImageComponent> (paintImageComponent));
    theme.setComponentStyle<ScrollBar> (ComponentStyle::createStyle<ScrollBar> (paintScrollBar));
    theme.setComponentStyle<ProgressBar> (ComponentStyle::createStyle<ProgressBar> (paintProgressBar));
    theme.setComponentStyle<ResizableDivider> (ComponentStyle::createStyle<ResizableDivider> (paintResizableDivider));
    theme.setComponentStyle<JoystickComponent> (ComponentStyle::createStyle<JoystickComponent> (paintJoystickComponent));
    theme.setComponentStyle<ListBox> (ComponentStyle::createStyle<ListBox> (paintListBox));
    theme.setComponentStyle<ListBoxItem> (ComponentStyle::createStyle<ListBoxItem> (paintListBoxItem));
    theme.setComponentStyle<TabBar> (ComponentStyle::createStyle<TabBar> (paintTabBar));
    theme.setComponentStyle<TabButton> (ComponentStyle::createStyle<TabButton> (paintTabButton));
    theme.setComponentStyle<TreeViewRow> (ComponentStyle::createStyle<TreeViewRow> (paintTreeViewRow));

    // The parts the widgets declare, for whoever places them: the painters above and the drawings of a `.yui` file
    theme.setComponentPart<TextButton> (TextButton::Style::textPartId, paintTextButtonText);
    theme.setComponentPart<ToggleButton> (ToggleButton::Style::textPartId, paintToggleButtonText);
    theme.setComponentPart<ComboBox> (ComboBox::Style::textPartId, paintComboBoxText);
    theme.setComponentPart<Label> (Label::Style::textPartId, paintLabelText);
    theme.setComponentPart<Label> (Label::Style::textOutlinePartId, paintLabelTextOutline);
    theme.setComponentPart<ImageComponent> (ImageComponent::Style::imagePartId, paintImageComponentImage);
    theme.setComponentPart<TextEditor> (TextEditor::Style::selectionPartId, paintTextEditorSelection);
    theme.setComponentPart<TextEditor> (TextEditor::Style::textPartId, paintTextEditorText);
    theme.setComponentPart<TextEditor> (TextEditor::Style::caretPartId, paintTextEditorCaret);
    theme.setComponentPart<ListBoxItem> (ListBoxItem::Style::iconPartId, paintListBoxItemIcon);
    theme.setComponentPart<ListBoxItem> (ListBoxItem::Style::textPartId, paintListBoxItemText);
    theme.setComponentPart<TreeViewRow> (TreeViewRow::Style::iconPartId, paintTreeViewRowIcon);
    theme.setComponentPart<TreeViewRow> (TreeViewRow::Style::textPartId, paintTreeViewRowText);
    theme.setComponentPart<TabButton> (TabButton::Style::iconPartId, paintTabButtonIcon);
    theme.setComponentPart<TabButton> (TabButton::Style::textPartId, paintTabButtonText);
}

} // namespace
} // namespace yup
