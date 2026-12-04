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

#if YUP_MODULE_AVAILABLE_yup_audio_graph
constexpr float audioGraphNodeBaseHeaderHeight = 32.0f;
constexpr float audioGraphNodeBaseParameterRowHeight = 25.0f;
constexpr float audioGraphNodeBaseCornerRadius = 7.0f;
constexpr float audioGraphNodeBaseContentHeight = 8.0f;

Rectangle<float> audioGraphEllipseBounds (Point<float> center, float radius)
{
    return { center.getX() - radius, center.getY() - radius, radius * 2.0f, radius * 2.0f };
}

void fillAudioGraphFeatheredRoundedRect (Graphics& g, Rectangle<float> bounds, float corner, Color color, float viewScale)
{
    constexpr int numLayers = 5;

    for (int i = numLayers; i > 0; --i)
    {
        const auto amount = static_cast<float> (i) * 1.4f * viewScale;
        const auto alpha = 0.020f + (static_cast<float> (numLayers - i) * 0.018f);
        g.setFillColor (color.withAlpha (alpha));
        g.fillRoundedRect (bounds.reduced (-amount), corner + amount);
    }
}

void strokeAudioGraphBezierHalf (Graphics& g, Point<float> p0, Point<float> p1, Point<float> p2, Point<float> p3, Color color, float strokeWidth, bool firstHalf)
{
    const auto p01 = (p0 + p1) * 0.5f;
    const auto p12 = (p1 + p2) * 0.5f;
    const auto p23 = (p2 + p3) * 0.5f;
    const auto p012 = (p01 + p12) * 0.5f;
    const auto p123 = (p12 + p23) * 0.5f;
    const auto midpoint = (p012 + p123) * 0.5f;

    Path path;
    if (firstHalf)
        path.moveTo (p0).cubicTo (p01, p012.getX(), p012.getY(), midpoint.getX(), midpoint.getY());
    else
        path.moveTo (midpoint).cubicTo (p123, p23.getX(), p23.getY(), p3.getX(), p3.getY());

    g.setStrokeColor (color);
    g.setStrokeWidth (strokeWidth);
    g.setStrokeCap (StrokeCap::Round);
    g.strokePath (path);
}

void paintAudioGraphConnection (Graphics& g, const AudioGraphComponent& graph, const AudioGraphConnection& connection, float opacity)
{
    const auto zoom = graph.getZoom();
    const auto start = graph.getEndpointScreenPosition (connection.source);
    const auto end = graph.getEndpointScreenPosition (connection.destination);

    if (! graph.getLocalBounds().reduced (-200.0f).contains (start) && ! graph.getLocalBounds().reduced (-200.0f).contains (end))
        return;

    const auto controlOffset = jmax (60.0f * zoom, std::abs (end.getX() - start.getX()) * 0.5f);
    const auto cp1 = Point<float> { start.getX() + controlOffset, start.getY() };
    const auto cp2 = Point<float> { end.getX() - controlOffset, end.getY() };
    const auto strokeWidth = jmax (1.5f, 3.0f * zoom);

    strokeAudioGraphBezierHalf (g, start, cp1, cp2, end, graph.getEndpointColor (connection.source).withMultipliedAlpha (opacity), strokeWidth, true);
    strokeAudioGraphBezierHalf (g, start, cp1, cp2, end, graph.getEndpointColor (connection.destination).withMultipliedAlpha (opacity), strokeWidth, false);
}

void paintAudioGraphPendingWire (Graphics& g, const AudioGraphComponent& graph)
{
    if (! graph.isPendingWireVisible())
        return;

    const auto activeEndpoint = graph.getPendingWireEndpoint();
    if (! activeEndpoint.has_value())
        return;

    const auto zoom = graph.getZoom();
    const auto start = graph.getEndpointScreenPosition (*activeEndpoint);
    const auto end = graph.getPendingWireEndPosition();
    const auto controlOffset = jmax (60.0f * zoom, std::abs (end.getX() - start.getX()) * 0.5f);
    const auto cp1 = Point<float> { start.getX() + (activeEndpoint->isSource() ? controlOffset : -controlOffset), start.getY() };
    const auto cp2 = Point<float> { end.getX() - (activeEndpoint->isSource() ? controlOffset : -controlOffset), end.getY() };

    Path path;
    path.moveTo (start).cubicTo (cp1, cp2.getX(), cp2.getY(), end.getX(), end.getY());

    const auto endpointColor = graph.getEndpointColor (*activeEndpoint);
    g.setStrokeColor (endpointColor.withAlpha (0.55f));
    g.setStrokeWidth (jmax (1.5f, 2.5f * zoom));
    g.setStrokeCap (StrokeCap::Round);
    g.strokePath (path);

    g.setFillColor (endpointColor.withAlpha (0.20f));
    const auto center = graph.getEndpointScreenPosition (*activeEndpoint);
    const auto radius = 14.0f * zoom;
    g.fillEllipse (center.getX() - radius, center.getY() - radius, radius * 2.0f, radius * 2.0f);
}

void paintAudioGraphComponent (Graphics& g, const ApplicationTheme& theme, const AudioGraphComponent& graph)
{
    const auto zoom = graph.getZoom();
    const auto canvasOffset = graph.getCanvasOffset();
    const auto& palette = theme.getPalette (graph);
    const auto backgroundColor = theme.findColor (graph, AudioGraphComponent::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::background));
    const auto gridColor = theme.findColor (graph, AudioGraphComponent::Style::gridColorId).value_or (palette.getColor (PaletteRole::text).withAlpha (0.05f));

    g.setFillColor (backgroundColor);
    g.fillAll();

    const auto baseSpacing = 24.0f * zoom;
    if (baseSpacing >= 1.0f && ! gridColor.isTransparent())
    {
        constexpr float minGridSpacing = 18.0f;
        constexpr int maxGridDots = 6000;

        auto gridStep = jmax (1, static_cast<int> (std::ceil (minGridSpacing / baseSpacing)));
        auto spacing = baseSpacing * static_cast<float> (gridStep);
        auto estimatedDots = static_cast<int> (std::ceil (static_cast<float> (graph.getWidth()) / spacing))
                           * static_cast<int> (std::ceil (static_cast<float> (graph.getHeight()) / spacing));

        while (estimatedDots > maxGridDots)
        {
            ++gridStep;
            spacing = baseSpacing * static_cast<float> (gridStep);
            estimatedDots = static_cast<int> (std::ceil (static_cast<float> (graph.getWidth()) / spacing))
                          * static_cast<int> (std::ceil (static_cast<float> (graph.getHeight()) / spacing));
        }

        const auto startX = std::fmod (canvasOffset.getX(), spacing);
        const auto startY = std::fmod (canvasOffset.getY(), spacing);
        const auto dotRadius = spacing >= 28.0f ? 1.0f : 0.75f;

        g.setFillColor (gridColor);

        for (auto x = startX; x < graph.getWidth(); x += spacing)
        {
            for (auto y = startY; y < graph.getHeight(); y += spacing)
                g.fillEllipse (x - dotRadius, y - dotRadius, dotRadius * 2.0f, dotRadius * 2.0f);
        }
    }

    if (const auto* model = graph.getGraphModel())
    {
        for (const auto& connection : model->getConnections())
            paintAudioGraphConnection (g, graph, connection, 1.0f);
    }

    paintAudioGraphPendingWire (g, graph);
}

void paintAudioGraphPort (Graphics& g,
                          const ApplicationTheme& theme,
                          const AudioGraphNodeView& node,
                          const Font& labelFont,
                          const AudioGraphNodeView::PortInfo& info,
                          Point<float> center,
                          float viewScale,
                          bool isInput)
{
    const auto portRadius = node.getPortRadius();
    const auto portHoleColor = theme.findColor (node, AudioGraphNodeView::Style::portHoleColorId).value_or (theme.getPalette (node).getColor (PaletteRole::background));
    const auto textColor = theme.findColor (node, AudioGraphNodeView::Style::textColorId).value_or (theme.getPalette (node).getColor (PaletteRole::text));

    g.setFillColor (info.color.withAlpha (0.24f));
    g.fillEllipse (audioGraphEllipseBounds (center, portRadius * 1.8f));
    g.setFillColor (info.color);
    g.fillEllipse (audioGraphEllipseBounds (center, portRadius));
    g.setFillColor (portHoleColor);
    g.fillEllipse (audioGraphEllipseBounds (center, portRadius * 0.45f));

    g.setFillColor (textColor);

    if (isInput)
        g.fillFittedText (info.name, labelFont, { center.getX() + 12.0f * viewScale, center.getY() - 8.0f * viewScale, 72.0f * viewScale, 16.0f * viewScale }, Justification::left);
    else
        g.fillFittedText (info.name, labelFont, { center.getX() - 84.0f * viewScale, center.getY() - 8.0f * viewScale, 72.0f * viewScale, 16.0f * viewScale }, Justification::right);
}

void paintAudioGraphNodeView (Graphics& g, const ApplicationTheme& theme, const AudioGraphNodeView& node)
{
    const auto viewScale = node.getViewScale();
    const auto bounds = node.getLocalBounds().reduced (node.getPortRadius() * 0.5f, 0.0f);
    const auto bodyBounds = bounds.reduced (2.0f * viewScale);
    const auto corner = audioGraphNodeBaseCornerRadius * viewScale;
    const auto accent = node.getNodeColor();
    const auto headerHeight = audioGraphNodeBaseHeaderHeight * viewScale;

    const auto& palette = theme.getPalette (node);

    const auto shadowColor = theme.findColor (node, AudioGraphNodeView::Style::shadowColorId).value_or (Colors::black);
    const auto accentBackgroundColor = theme.findColor (node, AudioGraphNodeView::Style::accentBackgroundColorId).value_or (accent);
    const auto bodyBackgroundColor = theme.findColor (node, AudioGraphNodeView::Style::bodyBackgroundColorId).value_or (palette.getColor (PaletteRole::surface));
    const auto headerBackgroundColor = theme.findColor (node, AudioGraphNodeView::Style::headerBackgroundColorId).value_or (palette.getColor (PaletteRole::background));
    const auto textColor = theme.findColor (node, AudioGraphNodeView::Style::textColorId).value_or (palette.getColor (PaletteRole::text));
    const auto subtitleTextColor = theme.findColor (node, AudioGraphNodeView::Style::subtitleTextColorId).value_or (palette.getColor (PaletteRole::textMuted));
    const auto parameterBackgroundColor = theme.findColor (node, AudioGraphNodeView::Style::parameterBackgroundColorId).value_or (palette.getColor (PaletteRole::surfaceRaised));
    const auto parameterValueBackgroundColor = theme.findColor (node, AudioGraphNodeView::Style::parameterValueBackgroundColorId).value_or (palette.getColor (PaletteRole::background));

    fillAudioGraphFeatheredRoundedRect (g, bodyBounds.translated (0.0f, 3.0f * viewScale), corner, shadowColor, viewScale);

    g.setFillColor (accentBackgroundColor.withAlpha (0.11f));
    g.fillRoundedRect (bodyBounds.reduced (-1.5f * viewScale), corner + 2.0f * viewScale);

    g.setFillColor (bodyBackgroundColor);
    g.fillRoundedRect (bodyBounds, corner);

    auto headerBounds = bodyBounds.withHeight (headerHeight);
    g.setFillColor (headerBackgroundColor);
    g.fillRoundedRect (headerBounds, corner, corner, 0.0f, 0.0f);

    g.setStrokeColor (accent.withAlpha (0.70f));
    g.setStrokeWidth (1.35f * viewScale);
    g.strokeRoundedRect (bodyBounds, corner);

    const auto headerInner = headerBounds.reduced (9.0f * viewScale, 5.0f * viewScale);
    const auto font = theme.getDefaultFont();

    g.setFillColor (accent);
    g.fillFittedText (node.getNodeTitle(), font.withHeight (12.0f * viewScale), headerInner.withHeight (18.0f * viewScale), Justification::left);

    const auto subtitle = node.getNodeSubtitle();
    if (subtitle.isNotEmpty())
    {
        g.setFillColor (subtitleTextColor);
        g.fillFittedText (subtitle, font.withHeight (9.0f * viewScale), headerInner.withHeight (18.0f * viewScale), Justification::right);
    }

    const auto ruleY = bodyBounds.getY() + headerHeight;
    g.setStrokeColor (accent.withAlpha (0.16f));
    g.strokeLine ({ bodyBounds.getX(), ruleY }, { bodyBounds.getRight(), ruleY });

    auto contentBounds = bodyBounds.reduced (10.0f * viewScale, 0.0f);
    contentBounds = contentBounds.withY (ruleY + 4.0f * viewScale).withHeight (audioGraphNodeBaseContentHeight * viewScale);
    node.paintNodeContent (g, contentBounds);

    auto parameterBounds = bodyBounds.reduced (10.0f * viewScale, 0.0f);
    parameterBounds = parameterBounds.withY (ruleY + (audioGraphNodeBaseContentHeight + 5.0f) * viewScale);

    const auto parameterFont = font.withHeight (9.5f * viewScale);
    for (int i = 0; i < node.getNumParameterRows(); ++i)
    {
        const auto info = node.getParameterInfo (i);
        auto row = parameterBounds.removeFromTop (audioGraphNodeBaseParameterRowHeight * viewScale).reduced (0.0f, 2.0f * viewScale);
        auto valueBox = row.removeFromRight (58.0f * viewScale);

        g.setFillColor (parameterBackgroundColor);
        g.fillRoundedRect (row.reduced (0.0f, 1.0f * viewScale), 3.0f * viewScale);

        if (info.normalizedValue >= 0.0f)
        {
            const auto fillWidth = row.getWidth() * jlimit (0.0f, 1.0f, info.normalizedValue);
            g.setFillColor (info.color.withAlpha (0.20f));
            g.fillRoundedRect (row.withWidth (fillWidth).reduced (0.0f, 1.0f * viewScale), 3.0f * viewScale);
        }

        g.setFillColor (textColor);
        g.fillFittedText (info.name, parameterFont, row.reduced (6.0f * viewScale, 0.0f), Justification::left);

        g.setFillColor (parameterValueBackgroundColor);
        g.fillRoundedRect (valueBox.reduced (0.0f, 1.0f * viewScale), 3.0f * viewScale);
        g.setFillColor (info.color);
        g.fillFittedText (info.value, parameterFont, valueBox.reduced (5.0f * viewScale, 0.0f), Justification::right);
    }

    const auto labelFont = font.withHeight (10.5f * viewScale);

    for (int i = 0; i < node.getNumInputPorts(); ++i)
        paintAudioGraphPort (g, theme, node, labelFont, node.getInputPortInfo (i), node.getInputPortCenter (i), viewScale, true);

    for (int i = 0; i < node.getNumOutputPorts(); ++i)
        paintAudioGraphPort (g, theme, node, labelFont, node.getOutputPortInfo (i), node.getOutputPortCenter (i), viewScale, false);
}
#endif

//==============================================================================

void paintMidiKeyboard (Graphics& g, const ApplicationTheme& theme, const MidiKeyboardComponent& keyboard)
{
    auto bounds = keyboard.getLocalBounds();

    if (bounds.isEmpty())
        return;

    enum class Side
    {
        left,
        top,
        right,
        bottom
    };

    // Keys hang from their back edge, and run from the leading to the trailing edge along the axis.
    struct KeyEdges
    {
        Side back, front, leading, trailing;
    };

    const auto orientation = keyboard.getOrientation();
    const auto isHorizontal = orientation == MidiKeyboardComponent::horizontalKeyboard;

    const auto edges = [orientation]() -> KeyEdges
    {
        switch (orientation)
        {
            case MidiKeyboardComponent::verticalKeyboardFacingLeft:
                return { Side::right, Side::left, Side::top, Side::bottom };

            case MidiKeyboardComponent::verticalKeyboardFacingRight:
                return { Side::left, Side::right, Side::bottom, Side::top };

            default:
                return { Side::top, Side::bottom, Side::left, Side::right };
        }
    }();

    const auto slice = [] (Rectangle<float> area, Side side, float amount)
    {
        switch (side)
        {
            case Side::left:
                return area.removeFromLeft (amount);

            case Side::top:
                return area.removeFromTop (amount);

            case Side::right:
                return area.removeFromRight (amount);

            default:
                return area.removeFromBottom (amount);
        }
    };

    const auto keyWidth = keyboard.getKeyWidth();
    const auto keyRange = keyboard.getKeyStartRange();
    const auto keysArea = isHorizontal ? Rectangle<float> (keyRange.getStart(), 0.0f, keyRange.getLength(), bounds.getHeight())
                                       : Rectangle<float> (0.0f, keyRange.getStart(), bounds.getWidth(), keyRange.getLength());

    // Base colors from theme
    const auto whiteKeyColor = theme.findColor (keyboard, MidiKeyboardComponent::Style::whiteKeyColorId).value_or (Color());
    const auto pressedColor = theme.findColor (keyboard, MidiKeyboardComponent::Style::whiteKeyPressedColorId).value_or (Color());
    const auto outlineColor = theme.findColor (keyboard, MidiKeyboardComponent::Style::keyOutlineColorId).value_or (Color());

    const auto font = theme.getDefaultFont().withHeight (11.0f);

    // Paint white keys first
    for (int note = keyboard.getLowestVisibleKey(); note <= keyboard.getHighestVisibleKey(); ++note)
    {
        if (keyboard.isBlackKey (note))
            continue;

        const auto keyArea = keyboard.getRectangleForKey (note);

        auto isPressed = keyboard.isNoteOn (note);
        auto isOver = keyboard.isMouseOverNote (note);

        // Determine fill color based on state
        Color fillColor = whiteKeyColor;
        if (isPressed)
            fillColor = pressedColor;
        if (isOver && ! isPressed)
            fillColor = whiteKeyColor.blendedWith (pressedColor.withAlpha (0.3f), BlendMode::SrcOver);

        // Fill the key
        g.setFillColor (fillColor);
        g.fillRect (keyArea);

        // Draw key separator line on the leading edge, and on the trailing edge of the last key
        if (! outlineColor.isTransparent())
        {
            g.setFillColor (outlineColor);
            g.fillRect (slice (keyArea, edges.leading, 1.0f));

            if (note == keyboard.getHighestVisibleKey())
                g.fillRect (slice (keyArea, edges.trailing, 1.0f));
        }

        // Draw note text near the front edge if there's space
        if (keyRange.getLength() > 100.0f && keyWidth > 15.0f)
        {
            auto noteText = keyboard.getWhiteNoteText (note);

            if (noteText.isNotEmpty())
            {
                auto textColor = outlineColor.contrasting (0.8f);
                if (isPressed)
                    textColor = pressedColor.contrasting (0.8f);

                g.setFillColor (textColor);

                if (isHorizontal)
                    g.fillFittedText (noteText, font, keyArea.reduced (2.0f).removeFromBottom (16.0f), Justification::center);
                else
                    g.fillFittedText (noteText, font, keyArea.reduced (2.0f), edges.front == Side::left ? Justification::centerLeft : Justification::centerRight);
            }
        }
    }

    // Draw subtle shadow gradient along the back edge for depth
    auto shadowColor = theme.findColor (keyboard, MidiKeyboardComponent::Style::whiteKeyShadowColorId).value_or (Color());

    if (! shadowColor.isTransparent())
    {
        const auto shadowArea = slice (keysArea, edges.back, 5.0f);

        ColorGradient shadowGradient;
        shadowGradient.addColorStop (shadowColor, slice (shadowArea, edges.back, 0.0f).getCenter(), 0.0f);
        shadowGradient.addColorStop (shadowColor.withAlpha (0.0f), slice (shadowArea, edges.front, 0.0f).getCenter(), 1.0f);

        g.setFillColorGradient (shadowGradient);
        g.fillRect (shadowArea);
    }

    // Draw separator line along the front edge
    if (! outlineColor.isTransparent())
    {
        g.setFillColor (outlineColor);
        g.fillRect (slice (keysArea, edges.front, 1.0f));
    }

    const auto blackKeyColor = theme.findColor (keyboard, MidiKeyboardComponent::Style::blackKeyColorId).value_or (Color());
    const auto blackPressedColor = theme.findColor (keyboard, MidiKeyboardComponent::Style::blackKeyPressedColorId).value_or (Color());

    // Paint black keys on top
    for (int note = keyboard.getLowestVisibleKey(); note <= keyboard.getHighestVisibleKey(); ++note)
    {
        if (! keyboard.isBlackKey (note))
            continue;

        const auto keyArea = keyboard.getRectangleForKey (note);

        auto isPressed = keyboard.isNoteOn (note);
        auto isOver = keyboard.isMouseOverNote (note);

        // Determine fill color based on state
        Color fillColor = blackKeyColor;
        if (isPressed)
            fillColor = blackPressedColor;
        if (isOver && ! isPressed)
            fillColor = blackKeyColor.blendedWith (blackPressedColor.withAlpha (0.3f), BlendMode::SrcOver);

        // Fill the key
        g.setFillColor (fillColor);
        g.fillRect (keyArea);

        if (isPressed)
        {
            // Draw pressed outline
            g.setStrokeColor (blackKeyColor);
            g.setStrokeWidth (1.0f);
            g.strokeRect (keyArea);
        }
        else
        {
            // Draw 3D highlight effect for unpressed keys
            auto highlightColor = fillColor.brighter (0.4f);
            g.setFillColor (highlightColor);

            // Create highlight area - back portion and side edges
            auto sideIndent = (isHorizontal ? keyArea.getWidth() : keyArea.getHeight()) * 0.125f;
            auto keyLength = isHorizontal ? keyArea.getHeight() : keyArea.getWidth();
            auto highlightArea = isHorizontal ? keyArea.reduced (sideIndent, 0.0f) : keyArea.reduced (0.0f, sideIndent);

            g.fillRect (slice (highlightArea, edges.back, keyLength * 0.875f));
        }
    }
}

void paintMidiKeyboardScrollButton (Graphics& g, const ApplicationTheme& theme, const MidiKeyboardComponent::ScrollButton& button)
{
    const auto bounds = button.getLocalBounds();

    if (bounds.isEmpty())
        return;

    g.setFillColor (theme.findColor (button, MidiKeyboardComponent::Style::scrollButtonBackgroundColorId).value_or (Color()));
    g.fillRect (bounds);

    // Turns of a triangle pointing right, so the arrow points along the keys it scrolls to
    auto angle = button.isScrollingUp() ? 0.0f : 0.5f;

    switch (button.getKeyboard().getOrientation())
    {
        case MidiKeyboardComponent::verticalKeyboardFacingLeft:
            angle = button.isScrollingUp() ? 0.25f : 0.75f;
            break;

        case MidiKeyboardComponent::verticalKeyboardFacingRight:
            angle = button.isScrollingUp() ? 0.75f : 0.25f;
            break;

        default:
            break;
    }

    auto arrowAlpha = 0.4f;
    if (! button.isEnabled())
        arrowAlpha = 0.15f;
    else if (button.isButtonDown())
        arrowAlpha = 1.0f;
    else if (button.isButtonOver())
        arrowAlpha = 0.6f;

    const auto arrowSize = jmin (bounds.getWidth(), bounds.getHeight()) * 0.6f;

    Path arrow;
    arrow.addTriangle (0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.5f);
    arrow.transform (AffineTransform::rotation (MathConstants<float>::twoPi * angle, 0.5f, 0.5f)
                         .scaled (arrowSize)
                         .translated (bounds.getCenterX() - arrowSize * 0.5f, bounds.getCenterY() - arrowSize * 0.5f));

    auto arrowColor = theme.findColor (button, MidiKeyboardComponent::Style::scrollButtonArrowColorId).value_or (Color());
    g.setFillColor (arrowColor.withMultipliedAlpha (arrowAlpha));
    g.fillPath (arrow);
}

void paintVectorWheel (Graphics& g, Rectangle<float> bounds, float normalizedValue, Color topColor, Color bottomColor, Color outlineColor, Color gripColor)
{
    if (bounds.isEmpty())
        return;

    const auto contentBounds = bounds.reduced (0.5f);

    ColorGradient bodyGradient;
    bodyGradient.addColorStop (topColor, Point<float> (contentBounds.getX(), contentBounds.getY()), 0.0f);
    bodyGradient.addColorStop (bottomColor, Point<float> (contentBounds.getX(), contentBounds.getBottom()), 1.0f);
    g.setFillColorGradient (bodyGradient);
    g.fillRect (contentBounds);

    const float realValue = 1.0f - normalizedValue;
    const float sinDelta = std::sin (realValue * MathConstants<float>::pi);

    const float travelTop = contentBounds.getY() + contentBounds.getHeight() * 0.04f;
    const float travel = contentBounds.getHeight() * 0.9f;
    const float gripY = travelTop + realValue * travel;

    const float bandHalfHeight = (contentBounds.getHeight() * 0.075f + sinDelta * contentBounds.getHeight() * 0.175f) * 0.5f;
    const float bandTop = jlimit (contentBounds.getY(), contentBounds.getBottom(), gripY - bandHalfHeight);
    const float bandBottom = jlimit (contentBounds.getY(), contentBounds.getBottom(), gripY + bandHalfHeight);

    ColorGradient bandGradient;
    bandGradient.addColorStop (bottomColor.withAlpha (0.5f), Point<float> (contentBounds.getX(), bandTop), 0.0f);
    bandGradient.addColorStop (topColor.withAlpha (0.5f), Point<float> (contentBounds.getX(), bandBottom), 1.0f);
    g.setFillColorGradient (bandGradient);
    g.fillRect (Rectangle<float> (contentBounds.getX(), bandTop, contentBounds.getWidth(), bandBottom - bandTop));

    const float gripThickness = jmax (1.0f, contentBounds.getHeight() * 0.015f + contentBounds.getHeight() * 0.015f * sinDelta);
    g.setFillColor (gripColor);
    g.fillRect (Rectangle<float> (contentBounds.getX(), gripY - gripThickness * 0.5f, contentBounds.getWidth(), gripThickness));

    g.setStrokeColor (outlineColor);
    g.setStrokeWidth (1.0f);
    g.strokeRect (contentBounds);
}

// One painter for the two wheels, each with the colors of its own type
template <class WheelType>
void paintMidiWheel (Graphics& g, const ApplicationTheme& theme, const WheelType& wheel)
{
    using Style = typename WheelType::Style;

    const auto& palette = theme.getPalette (wheel);
    const auto topColor = theme.findColor (wheel, Style::bodyTopColorId).value_or (palette.getColor (PaletteRole::surfaceRaised));
    const auto bottomColor = theme.findColor (wheel, Style::bodyBottomColorId).value_or (palette.getColor (PaletteRole::background));
    const auto outlineColor = theme.findColor (wheel, Style::outlineColorId).value_or (palette.getColor (PaletteRole::outline));
    const auto gripColor = theme.findColor (wheel,
                                            wheel.isCurrentlyBeingDragged() ? Style::gripDownColorId
                                            : wheel.isMouseOver()           ? Style::gripOverColorId
                                                                            : Style::gripColorId)
                               .value_or (palette.getColor (PaletteRole::accent));

    paintVectorWheel (g, wheel.getLocalBounds(), static_cast<float> (wheel.getNormalizedValue()), topColor, bottomColor, outlineColor, gripColor);
}

void paintKMeter (Graphics& g, const ApplicationTheme& theme, const KMeterComponent& meter)
{
    const auto bounds = meter.getLocalBounds();
    const auto width = bounds.getWidth();
    const auto height = bounds.getHeight();

    if (bounds.isEmpty())
        return;

    // Get colors from theme
    const auto& palette = theme.getPalette (meter);
    const auto backgroundColor = theme.findColor (meter, KMeterComponent::Style::backgroundColorId).value_or (palette.getColor (PaletteRole::surface));
    const auto greenColor = theme.findColor (meter, KMeterComponent::Style::greenZoneColorId).value_or (Color (0xff00cc00));
    const auto amberColor = theme.findColor (meter, KMeterComponent::Style::amberZoneColorId).value_or (Color (0xffffaa00));
    const auto redColor = theme.findColor (meter, KMeterComponent::Style::redZoneColorId).value_or (Color (0xffcc0000));
    const auto averageColor = theme.findColor (meter, KMeterComponent::Style::averageLevelColorId).value_or (Color (0xccffffff));
    const auto peakColor = theme.findColor (meter, KMeterComponent::Style::peakLevelColorId).value_or (palette.getColor (PaletteRole::text));
    const auto peakClipColor = theme.findColor (meter, KMeterComponent::Style::peakLevelClipColorId).value_or (Color (0xffff0000));
    const auto peakHoldColor = theme.findColor (meter, KMeterComponent::Style::peakHoldColorId).value_or (Color (0xffffff00));

    // Draw background with subtle depth
    {
        ColorGradient backgroundGradient;
        backgroundGradient.addColorStop (backgroundColor.darker (0.15f),
                                         Point<float> (bounds.getX(), bounds.getY()),
                                         0.0f);
        backgroundGradient.addColorStop (backgroundColor,
                                         Point<float> (bounds.getX(), bounds.getY() + height * 0.5f),
                                         0.5f);
        backgroundGradient.addColorStop (backgroundColor.darker (0.25f),
                                         Point<float> (bounds.getX(), bounds.getBottom()),
                                         1.0f);

        g.setFillColorGradient (backgroundGradient);
        g.fillRect (bounds);
    }

    // Get K-System scale range for the meter state, the one of K-20 without a state
    const auto scale = meter.getScale();
    const float rangeMin = KMeterState::rangeMinForScale (scale);
    const float rangeMax = KMeterState::rangeMaxForScale (scale);

    // The meter lays its scale out, linear or with the segments of the K-System
    const auto dbToY = [&meter] (float db)
    {
        return meter.getPositionForLevel (db);
    };

    // Get current levels
    const float averageDb = meter.getAverageLevel();
    const float peakDb = meter.getPeakLevel();
    const float peakHoldDb = meter.getPeakHoldLevel();
    const bool isClipping = meter.isClipping();

    // Draw average level (filled bar from bottom with gradient)
    if (averageDb > rangeMin)
    {
        const float clampedAverageDb = jlimit (rangeMin, rangeMax, averageDb);
        const float barLeft = bounds.getX() + 2.0f;
        const float barWidth = width - 4.0f;
        const float barBottom = dbToY (rangeMin);
        const float barTop = dbToY (clampedAverageDb);
        const float fillHeight = barBottom - barTop;

        if (fillHeight > 0.0f)
        {
            const float barCenterX = barLeft + barWidth * 0.5f;
            const Point<float> gradientStart (barCenterX, bounds.getBottom());
            const Point<float> gradientEnd (barCenterX, bounds.getY());

            auto positionForDb = [&] (float db) -> float
            {
                const float y = dbToY (db);
                return jlimit (0.0f, 1.0f, (bounds.getBottom() - y) / height);
            };

            std::vector<ColorGradient::ColorStop> gradientStops;
            gradientStops.emplace_back (greenColor, gradientStart, positionForDb (rangeMin));

            if (rangeMax >= 0.0f)
            {
                const float zeroPos = positionForDb (0.0f);
                if (zeroPos > 0.0f && zeroPos < 1.0f)
                    gradientStops.emplace_back (amberColor, Point<float> (barCenterX, dbToY (0.0f)), zeroPos);
            }

            if (rangeMax >= 4.0f)
            {
                const float fourPos = positionForDb (4.0f);
                if (fourPos > 0.0f && fourPos < 1.0f)
                    gradientStops.emplace_back (redColor, Point<float> (barCenterX, dbToY (4.0f)), fourPos);
            }

            gradientStops.emplace_back (redColor, gradientEnd, positionForDb (rangeMax));

            ColorGradient gradient (ColorGradient::Type::Linear, std::move (gradientStops));
            g.setFillColorGradient (gradient.withMultipliedAlpha (averageColor.getAlphaFloat()));
            g.fillRect (barLeft, barTop, barWidth, fillHeight);
        }
    }

    // Draw peak hold marker first
    if (meter.getShowPeakHold() && peakHoldDb > rangeMin)
    {
        const float holdY = dbToY (peakHoldDb);
        if (holdY >= bounds.getY() && holdY <= bounds.getBottom())
        {
            g.setFillColor (peakHoldColor);
            const float lineTop = jlimit (bounds.getY(), bounds.getBottom() - 2.0f, holdY - 1.0f);
            g.fillRect (bounds.getX(), lineTop, width, 2.0f);
        }
    }

    // Draw peak level indicator
    if (meter.getShowPeak() && peakDb > rangeMin)
    {
        const float peakY = dbToY (peakDb);
        if (peakY >= bounds.getY() && peakY <= bounds.getBottom())
        {
            g.setFillColor (isClipping ? peakClipColor : peakColor);
            const float lineTop = jlimit (bounds.getY(), bounds.getBottom() - 2.0f, peakY - 1.0f);
            g.fillRect (bounds.getX(), lineTop, width, 2.0f);
        }
    }

    // Draw scale markers and labels
    {
        const auto font = theme.getDefaultFont().withHeight (12.0f);
        g.setFillColor (palette.getColor (PaletteRole::text).withAlpha (0.7f));

        for (const auto& tick : meter.getScaleTicks())
        {
            g.fillRect (bounds.getX(), tick.y - 0.5f, 4.0f, 1.0f);

            if (tick.label.isNotEmpty())
                g.fillFittedText (tick.label, font, tick.labelBounds, Justification::left);
        }
    }

    // Draw 0dB reference line
    {
        const float zeroDbY = dbToY (0.0f);
        g.setStrokeColor (palette.getColor (PaletteRole::text).withAlpha (0.5f));
        g.setStrokeWidth (1.5f);
        g.strokeLine (Point<float> (bounds.getX(), zeroDbY), Point<float> (bounds.getRight(), zeroDbY));
    }
}

//==============================================================================

void mapAudioGuiPaletteThemeVersion1 (const ThemePalette& palette, ApplicationTheme& theme)
{
    const auto background = palette.getColor (PaletteRole::background);
    const auto surface = palette.getColor (PaletteRole::surface);
    const auto surfaceRaised = palette.getColor (PaletteRole::surfaceRaised);
    const auto outline = palette.getColor (PaletteRole::outline);
    const auto text = palette.getColor (PaletteRole::text);
    const auto textMuted = palette.getColor (PaletteRole::textMuted);
    const auto accent = palette.getColor (PaletteRole::accent);
    const auto lightest = palette.getMode() == ThemePalette::Mode::dark ? text : background;
    const auto darkest = palette.getMode() == ThemePalette::Mode::dark ? background : text;

    const auto set = [&theme] (const Identifier& colorId, Color color)
    {
        theme.setPaletteColor (colorId, color);
    };

    set (MidiKeyboardComponent::Style::whiteKeyColorId, lightest);
    set (MidiKeyboardComponent::Style::whiteKeyPressedColorId, accent);
    set (MidiKeyboardComponent::Style::whiteKeyShadowColorId, Color (0x40000000));
    set (MidiKeyboardComponent::Style::blackKeyColorId, darkest);
    set (MidiKeyboardComponent::Style::blackKeyPressedColorId, accent);
    set (MidiKeyboardComponent::Style::blackKeyShadowColorId, Color (0x80000000));
    set (MidiKeyboardComponent::Style::keyOutlineColorId, textMuted);
    set (MidiKeyboardComponent::Style::scrollButtonBackgroundColorId, surfaceRaised);
    set (MidiKeyboardComponent::Style::scrollButtonArrowColorId, text);

    set (PitchWheelComponent::Style::bodyTopColorId, surfaceRaised);
    set (PitchWheelComponent::Style::bodyBottomColorId, background);
    set (PitchWheelComponent::Style::outlineColorId, outline);
    set (PitchWheelComponent::Style::gripColorId, accent);
    set (PitchWheelComponent::Style::gripOverColorId, accent.brighter (0.2f));
    set (PitchWheelComponent::Style::gripDownColorId, accent.brighter (0.4f));

    set (ModWheelComponent::Style::bodyTopColorId, surfaceRaised);
    set (ModWheelComponent::Style::bodyBottomColorId, background);
    set (ModWheelComponent::Style::outlineColorId, outline);
    set (ModWheelComponent::Style::gripColorId, accent);
    set (ModWheelComponent::Style::gripOverColorId, accent.brighter (0.2f));
    set (ModWheelComponent::Style::gripDownColorId, accent.brighter (0.4f));

    set (KMeterComponent::Style::backgroundColorId, surface);
    set (KMeterComponent::Style::peakLevelColorId, text);

    set (SpectrumAnalyzerComponent::Style::backgroundTopColorId, surface);
    set (SpectrumAnalyzerComponent::Style::backgroundBottomColorId, background);
    set (SpectrumAnalyzerComponent::Style::outlineColorId, accent);
    set (SpectrumAnalyzerComponent::Style::fillColorId, accent.withAlpha (0.75f));
    set (SpectrumAnalyzerComponent::Style::gridColorId, text.withAlpha (0.375f));
    set (SpectrumAnalyzerComponent::Style::textColorId, textMuted);

#if YUP_MODULE_AVAILABLE_yup_audio_graph
    set (AudioGraphComponent::Style::backgroundColorId, background);
    set (AudioGraphComponent::Style::gridColorId, text.withAlpha (0.05f));

    set (AudioGraphNodeView::Style::shadowColorId, Colors::black);
    set (AudioGraphNodeView::Style::bodyBackgroundColorId, surface);
    set (AudioGraphNodeView::Style::headerBackgroundColorId, background.mixedWith (surface, 0.5f, ColorSpace::SRGB));
    set (AudioGraphNodeView::Style::textColorId, text);
    set (AudioGraphNodeView::Style::subtitleTextColorId, textMuted);
    set (AudioGraphNodeView::Style::parameterBackgroundColorId, surfaceRaised);
    set (AudioGraphNodeView::Style::parameterValueBackgroundColorId, background);
    set (AudioGraphNodeView::Style::portHoleColorId, background);
#endif
}

void installAudioGuiThemeVersion1 (ApplicationTheme& theme)
{
    theme.setComponentStyle<MidiKeyboardComponent> (ComponentStyle::createStyle<MidiKeyboardComponent> (paintMidiKeyboard));
    theme.setComponentStyle<MidiKeyboardComponent::ScrollButton> (ComponentStyle::createStyle<MidiKeyboardComponent::ScrollButton> (paintMidiKeyboardScrollButton));
    theme.setComponentStyle<PitchWheelComponent> (ComponentStyle::createStyle<PitchWheelComponent> (paintMidiWheel<PitchWheelComponent>));
    theme.setComponentStyle<ModWheelComponent> (ComponentStyle::createStyle<ModWheelComponent> (paintMidiWheel<ModWheelComponent>));

    // Meter zones carry meaning, so they don't follow the palette
    theme.setComponentStyle<KMeterComponent> (ComponentStyle::createStyle<KMeterComponent> (paintKMeter));
    theme.setColor (KMeterComponent::Style::greenZoneColorId, Color (0xff00cc00));
    theme.setColor (KMeterComponent::Style::amberZoneColorId, Color (0xffffaa00));
    theme.setColor (KMeterComponent::Style::redZoneColorId, Color (0xffcc0000));
    theme.setColor (KMeterComponent::Style::averageLevelColorId, Color (0xccffffff));
    theme.setColor (KMeterComponent::Style::peakLevelClipColorId, Color (0xffff0000));
    theme.setColor (KMeterComponent::Style::peakHoldColorId, Color (0xffffff00));

#if YUP_MODULE_AVAILABLE_yup_audio_graph
    theme.setComponentStyle<AudioGraphComponent> (ComponentStyle::createStyle<AudioGraphComponent> (paintAudioGraphComponent));
    theme.setComponentStyle<AudioGraphNodeView> (ComponentStyle::createStyle<AudioGraphNodeView> (paintAudioGraphNodeView));
#endif
}

} // namespace
} // namespace yup
