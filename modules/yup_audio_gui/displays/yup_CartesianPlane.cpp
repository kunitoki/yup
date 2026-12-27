/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

const ComponentTypeInfo& CartesianPlane::getClassTypeInfo()
{
    using C = CartesianPlane;

    // The ranges come before the scales, which are logarithmic for the ranges above zero only: the builder applies
    // values in declaration order. An end of a range written past the other one moves it out of its way, so that
    // they can be written in any order
    static const auto info = ComponentTypeBuilder<C> (Identifier ("CartesianPlane"))
                                 .property ("title", &Component::getTitle, &Component::setTitle, String(), "The title drawn above the plot, which is the title of the component.")
                                 .styleableProperty ("titleColor", &C::getTitleColor, &C::setTitleColor, Colors::white, "The color of the title.")
                                 .styleableProperty ("backgroundColor", &C::getBackgroundColor, &C::setBackgroundColor, Color (0xFF1E1E1E), "The color behind the plot.")
                                 .property ("xMin", [] (const C& c) { return c.getXRange().getStart(); }, [] (C& c, double v)
                                 {
                                     if (std::isfinite (v))
                                         c.setXRange (v, c.getXRange().getEnd() > v ? c.getXRange().getEnd() : v + 1.0);
                                 }, 0.0, "The value at the left of the plot.")
                                 .property ("xMax", [] (const C& c) { return c.getXRange().getEnd(); }, [] (C& c, double v)
                                 {
                                     if (std::isfinite (v))
                                         c.setXRange (c.getXRange().getStart() < v ? c.getXRange().getStart() : v - 1.0, v);
                                 }, 1.0, "The value at the right of the plot.")
                                 .property ("yMin", [] (const C& c) { return c.getYRange().getStart(); }, [] (C& c, double v)
                                 {
                                     if (std::isfinite (v))
                                         c.setYRange (v, c.getYRange().getEnd() > v ? c.getYRange().getEnd() : v + 1.0);
                                 }, 0.0, "The value at the bottom of the plot.")
                                 .property ("yMax", [] (const C& c) { return c.getYRange().getEnd(); }, [] (C& c, double v)
                                 {
                                     if (std::isfinite (v))
                                         c.setYRange (c.getYRange().getStart() < v ? c.getYRange().getStart() : v - 1.0, v);
                                 }, 1.0, "The value at the top of the plot.")
                                 .enumeration<AxisScaleType> (
                                     "xScaleType",
                                     { { "linear", AxisScaleType::linear },
                                       { "logarithmic", AxisScaleType::logarithmic } },
                                     &C::getXScaleType,
                                     &C::setXScaleType,
                                     "How the values are placed along the x axis. It is logarithmic for a range above zero only.", "AxisScale")
                                 .enumeration<AxisScaleType> (
                                     "yScaleType",
                                     { { "linear", AxisScaleType::linear },
                                       { "logarithmic", AxisScaleType::logarithmic } },
                                     &C::getYScaleType,
                                     &C::setYScaleType,
                                     "How the values are placed along the y axis. It is logarithmic for a range above zero only.", "AxisScale")
                                 .property ("legendVisible", &C::isLegendVisible, &C::setLegendVisible, true, "Whether the legend naming the signals is shown.")
                                 .property ("legendPosition", &C::getLegendPosition, &C::setLegendPosition, Point<float> (0.8f, 0.1f), "Where the legend is, as a fraction of the plot area.")
                                 .styleableProperty ("legendBackgroundColor", &C::getLegendBackgroundColor, &C::setLegendBackgroundColor, Color (0x80000000), "The color behind the legend.")
                                 .styleableProperty ("legendTextColor", &C::getLegendTextColor, &C::setLegendTextColor, Colors::white, "The color of the legend text, and of its border with a lower alpha.")
                                 .build();

    return info;
}

//==============================================================================

CartesianPlane::CartesianPlane()
{
    setOpaque (true);

    auto defaultFont = ApplicationTheme::getGlobalTheme()->getDefaultFont();
    titleFont = defaultFont.withHeight (14.0f);
}

//==============================================================================
// Axis configuration

void CartesianPlane::setXRange (double minX, double maxX)
{
    if (minX >= maxX)
        return;

    this->xMin = minX;
    this->xMax = maxX;
    repaint();
}

void CartesianPlane::setYRange (double minY, double maxY)
{
    if (minY >= maxY)
        return;

    this->yMin = minY;
    this->yMax = maxY;
    repaint();
}

void CartesianPlane::setXScaleType (AxisScaleType scaleType)
{
    xScaleType = scaleType;
    repaint();
}

void CartesianPlane::setYScaleType (AxisScaleType scaleType)
{
    yScaleType = scaleType;
    repaint();
}

//==============================================================================
// Margins configuration

void CartesianPlane::setMargins (int top, int left, int bottom, int right)
{
    margins = { jmax (0, left), jmax (0, top), jmax (0, right), jmax (0, bottom) };
    layoutAxisLabels();
    repaint();
}

void CartesianPlane::setMargins (const EdgeSpacing<int>& newMargins)
{
    margins = { jmax (0, newMargins.getLeft()),
                jmax (0, newMargins.getTop()),
                jmax (0, newMargins.getRight()),
                jmax (0, newMargins.getBottom()) };
    layoutAxisLabels();
    repaint();
}

//==============================================================================
// Title configuration

void CartesianPlane::setTitle (const String& title)
{
    const BailOutChecker bailOutChecker (this);

    Component::setTitle (title);

    if (! bailOutChecker.shouldBailOut())
        repaint();
}

void CartesianPlane::setTitleFont (const Font& font)
{
    titleFont = font;
    repaint();
}

void CartesianPlane::setTitleColor (const Color& color)
{
    titleColor = color;
    repaint();
}

void CartesianPlane::setTitleJustification (Justification justification)
{
    titleJustification = justification;
    repaint();
}

//==============================================================================
// Background and colors

void CartesianPlane::setBackgroundColor (const Color& color)
{
    backgroundColor = color;
    repaint();
}

//==============================================================================
// Grid lines

void CartesianPlane::clearVerticalGridLines()
{
    verticalGridLines.clear();
    repaint();
}

void CartesianPlane::addVerticalGridLine (double value, const Color& color, float strokeWidth, bool emphasize)
{
    verticalGridLines.emplace_back (value, color, strokeWidth, emphasize);
    repaint();
}

void CartesianPlane::setVerticalGridLines (const std::vector<double>& values, const Color& color, float strokeWidth)
{
    verticalGridLines.clear();
    for (auto value : values)
        verticalGridLines.emplace_back (value, color, strokeWidth, false);
    repaint();
}

void CartesianPlane::clearHorizontalGridLines()
{
    horizontalGridLines.clear();
    repaint();
}

void CartesianPlane::addHorizontalGridLine (double value, const Color& color, float strokeWidth, bool emphasize)
{
    horizontalGridLines.emplace_back (value, color, strokeWidth, emphasize);
    repaint();
}

void CartesianPlane::setHorizontalGridLines (const std::vector<double>& values, const Color& color, float strokeWidth)
{
    horizontalGridLines.clear();
    for (auto value : values)
        horizontalGridLines.emplace_back (value, color, strokeWidth, false);
    repaint();
}

//==============================================================================
// Axis labels

void CartesianPlane::clearXAxisLabels()
{
    xAxisLabels.clear();
    xAxisLabelTexts.clear();
    repaint();
}

void CartesianPlane::addXAxisLabel (double value, const String& text, const Color& color, float fontSize)
{
    xAxisLabels.emplace_back (value, text, color, fontSize);
    layoutAxisLabels();
    repaint();
}

void CartesianPlane::setXAxisLabels (const std::vector<double>& values, const Color& color, float fontSize)
{
    xAxisLabels.clear();
    xAxisLabelTexts.clear();
    if (! values.empty())
    {
        int precision = determineAxisPrecision (values, getXScaleType());
        for (auto value : values)
        {
            String text = formatAxisValueWithPrecision (value, getXScaleType(), precision);
            xAxisLabels.emplace_back (value, text, color, fontSize);
        }
    }
    layoutAxisLabels();
    repaint();
}

void CartesianPlane::clearYAxisLabels()
{
    yAxisLabels.clear();
    yAxisLabelTexts.clear();
    repaint();
}

void CartesianPlane::addYAxisLabel (double value, const String& text, const Color& color, float fontSize)
{
    yAxisLabels.emplace_back (value, text, color, fontSize);
    layoutAxisLabels();
    repaint();
}

void CartesianPlane::setYAxisLabels (const std::vector<double>& values, const Color& color, float fontSize)
{
    yAxisLabels.clear();
    yAxisLabelTexts.clear();
    if (! values.empty())
    {
        int precision = determineAxisPrecision (values, getYScaleType());
        for (auto value : values)
        {
            String text = formatAxisValueWithPrecision (value, getYScaleType(), precision);
            yAxisLabels.emplace_back (value, text, color, fontSize);
        }
    }
    layoutAxisLabels();
    repaint();
}

//==============================================================================
// Signals

void CartesianPlane::clearSignals()
{
    signals.clear();
    signalPaths.clear();
    repaint();
}

int CartesianPlane::addSignal (const String& name, const Color& color, float strokeWidth)
{
    signals.emplace_back (name, color, strokeWidth);
    repaint();
    return static_cast<int> (signals.size() - 1);
}

void CartesianPlane::updateSignalData (int signalIndex, const std::vector<Point<double>>& data)
{
    if (isPositiveAndBelow (signalIndex, signals.size()))
    {
        signals[static_cast<size_t> (signalIndex)].data = data;

        if (isPositiveAndBelow (signalIndex, signalPaths.size()))
            signalPaths[static_cast<size_t> (signalIndex)].reset();

        repaint();
    }
}

void CartesianPlane::setSignalVisible (int signalIndex, bool visible)
{
    if (isPositiveAndBelow (signalIndex, signals.size()))
    {
        signals[static_cast<size_t> (signalIndex)].visible = visible;
        repaint();
    }
}

void CartesianPlane::setSignalColor (int signalIndex, const Color& color)
{
    if (isPositiveAndBelow (signalIndex, signals.size()))
    {
        signals[static_cast<size_t> (signalIndex)].color = color;
        repaint();
    }
}

void CartesianPlane::setSignalStrokeWidth (int signalIndex, float strokeWidth)
{
    if (isPositiveAndBelow (signalIndex, signals.size()))
    {
        signals[static_cast<size_t> (signalIndex)].strokeWidth = strokeWidth;
        repaint();
    }
}

const CartesianPlane::PlotSignal* CartesianPlane::getSignal (int index) const
{
    if (isPositiveAndBelow (index, signals.size()))
        return &signals[static_cast<size_t> (index)];
    return nullptr;
}

//==============================================================================
// Legend

void CartesianPlane::setLegendVisible (bool visible)
{
    showLegend = visible;
    repaint();
}

void CartesianPlane::setLegendPosition (Point<float> position)
{
    legendPosition = position;
    repaint();
}

void CartesianPlane::setLegendBackgroundColor (const Color& color)
{
    legendBackgroundColor = color;
    repaint();
}

void CartesianPlane::setLegendTextColor (const Color& color)
{
    legendTextColor = color;
    repaint();
}

//==============================================================================
// Coordinate transformations

CartesianPlane::AxisMapping CartesianPlane::AxisMapping::create (AxisScaleType scaleType, double minValue, double maxValue, float origin, float extent) noexcept
{
    if (scaleType != AxisScaleType::logarithmic)
        return { false, minValue, maxValue - minValue, origin, extent };

    const auto logMin = std::log10 (minValue);

    return { true, logMin, std::log10 (maxValue) - logMin, origin, extent };
}

float CartesianPlane::AxisMapping::toPosition (double value) const noexcept
{
    if (isLogarithmic)
    {
        if (value <= 0.0)
            return origin;

        value = std::log10 (value);
    }

    return origin + static_cast<float> ((value - start) / length * extent);
}

CartesianPlane::AxisMapping CartesianPlane::getXMapping (const Rectangle<float>& bounds) const
{
    return AxisMapping::create (getXScaleType(), xMin, xMax, bounds.getX(), bounds.getWidth());
}

CartesianPlane::AxisMapping CartesianPlane::getYMapping (const Rectangle<float>& bounds) const
{
    return AxisMapping::create (getYScaleType(), yMin, yMax, bounds.getBottom(), -bounds.getHeight());
}

float CartesianPlane::valueToX (double value) const
{
    return getXMapping (getPlotBounds()).toPosition (value);
}

float CartesianPlane::valueToY (double value) const
{
    return getYMapping (getPlotBounds()).toPosition (value);
}

double CartesianPlane::xToValue (float x) const
{
    auto bounds = getPlotBounds();
    if (bounds.getWidth() <= 0.0f)
        return xMin;

    double normalised = (x - bounds.getX()) / bounds.getWidth();

    if (getXScaleType() == AxisScaleType::logarithmic)
    {
        double logMin = std::log10 (xMin);
        double logMax = std::log10 (xMax);
        double logValue = logMin + normalised * (logMax - logMin);
        return std::pow (10.0, logValue);
    }
    else
    {
        return xMin + normalised * (xMax - xMin);
    }
}

double CartesianPlane::yToValue (float y) const
{
    auto bounds = getPlotBounds();
    if (bounds.getHeight() <= 0.0f)
        return yMin;

    double normalised = (bounds.getBottom() - y) / bounds.getHeight();

    if (getYScaleType() == AxisScaleType::logarithmic)
    {
        double logMin = std::log10 (yMin);
        double logMax = std::log10 (yMax);
        double logValue = logMin + normalised * (logMax - logMin);
        return std::pow (10.0, logValue);
    }
    else
    {
        return yMin + normalised * (yMax - yMin);
    }
}

Rectangle<float> CartesianPlane::getPlotBounds() const
{
    auto bounds = getLocalBounds();
    return Rectangle<float> (
        static_cast<float> (margins.getLeft()),
        static_cast<float> (margins.getTop()),
        jmax (0.0f, static_cast<float> (bounds.getWidth() - margins.getHorizontal())),
        jmax (0.0f, static_cast<float> (bounds.getHeight() - margins.getVertical())));
}

//==============================================================================
// Component overrides

void CartesianPlane::paint (Graphics& g)
{
    drawBackground (g);

    auto plotBounds = getPlotBounds();
    if (plotBounds.getWidth() <= 0.0f || plotBounds.getHeight() <= 0.0f)
        return;

    drawGrid (g, plotBounds);
    drawSignals (g, plotBounds);
    drawAxisLabels (g, plotBounds);
    drawTitle (g);

    if (showLegend && ! signals.empty())
        drawLegend (g, plotBounds);
}

//==============================================================================
// Private methods

void CartesianPlane::drawBackground (Graphics& g)
{
    g.setFillColor (backgroundColor);
    g.fillAll();
}

void CartesianPlane::drawGrid (Graphics& g, const Rectangle<float>& bounds)
{
    // Draw vertical grid lines
    for (const auto& gridLine : verticalGridLines)
    {
        float x = valueToX (gridLine.value);
        if (x >= bounds.getX() && x <= bounds.getRight())
        {
            g.setStrokeColor (gridLine.color);
            g.setStrokeWidth (gridLine.strokeWidth);
            if (gridLine.emphasize)
                g.setStrokeWidth (gridLine.strokeWidth * 2.0f);

            g.strokeLine ({ x, bounds.getY() }, { x, bounds.getBottom() });
        }
    }

    // Draw horizontal grid lines
    for (const auto& gridLine : horizontalGridLines)
    {
        float y = valueToY (gridLine.value);
        if (y >= bounds.getY() && y <= bounds.getBottom())
        {
            g.setStrokeColor (gridLine.color);
            g.setStrokeWidth (gridLine.strokeWidth);
            if (gridLine.emphasize)
                g.setStrokeWidth (gridLine.strokeWidth * 2.0f);

            g.strokeLine ({ bounds.getX(), y }, { bounds.getRight(), y });
        }
    }
}

void CartesianPlane::drawSignals (Graphics& g, const Rectangle<float>& bounds)
{
    const auto graphicsTransform = g.getTransform();
    const SignalMapping mapping { getXMapping (bounds),
                                  getYMapping (bounds),
                                  bounds,
                                  g.getContextScale() * std::hypot (graphicsTransform.getScaleX(), graphicsTransform.getShearY()) };

    // A path is made for the axes, the plot and the pixels it is painted across: none outlives a change of these
    if (! (mapping == signalMapping))
    {
        signalPaths.clear();
        signalMapping = mapping;
    }

    signalPaths.resize (signals.size());

    for (size_t i = 0; i < signals.size(); ++i)
    {
        const auto& signal = signals[i];

        if (! signal.visible || signal.data.empty())
            continue;

        g.setStrokeColor (signal.color);
        g.setStrokeWidth (signal.strokeWidth);

        auto& path = signalPaths[i];

        if (! path.has_value())
            path = createSignalPath (signal, mapping);

        if (! path->isEmpty())
            g.strokePath (*path);
    }
}

Path CartesianPlane::createSignalPath (const PlotSignal& signal, const SignalMapping& mapping)
{
    const auto& bounds = mapping.bounds;

    Path path;
    signalRun.clear();

    // The points of a line across the plot are collected up to where it leaves it, and joined once they are reduced
    // to the pixels they are drawn across
    const auto endRun = [this, &path, &mapping]
    {
        if (signalRun.empty())
            return;

        const auto numPoints = reducePolylineToPixelColumns (signalRun, mapping.pixelsPerUnit);

        path.startNewSubPath (signalRun.front());

        for (size_t i = 1; i < numPoints; ++i)
            path.lineTo (signalRun[i]);

        signalRun.clear();
    };

    const auto startRun = [this, &endRun] (const Point<float>& point)
    {
        endRun();
        signalRun.push_back (point);
    };

    bool firstPoint = true;
    Point<float> previousPoint;
    bool previousPointValid = false;

    for (const auto& point : signal.data)
    {
        const Point<float> currentPoint (mapping.x.toPosition (point.getX()), mapping.y.toPosition (point.getY()));
        bool currentPointInBounds = bounds.contains (currentPoint);

        // Handle visibility and path continuity
        if (currentPointInBounds)
        {
            if (firstPoint)
            {
                startRun (currentPoint);
                firstPoint = false;
            }
            else if (previousPointValid && ! bounds.contains (previousPoint))
            {
                // Previous point was outside, current is inside - find intersection and start new subpath
                auto intersection = findBoundsIntersection (previousPoint, currentPoint, bounds);
                if (intersection.has_value())
                {
                    startRun (*intersection);
                    signalRun.push_back (currentPoint);
                }
                else
                {
                    startRun (currentPoint);
                }
            }
            else
            {
                signalRun.push_back (currentPoint);
            }
        }
        else if (previousPointValid && bounds.contains (previousPoint))
        {
            // Previous point was inside, current is outside - draw to intersection
            auto intersection = findBoundsIntersection (previousPoint, currentPoint, bounds);
            if (intersection.has_value())
            {
                signalRun.push_back (*intersection);
            }
        }

        previousPoint = currentPoint;
        previousPointValid = true;
    }

    endRun();
    return path;
}

void CartesianPlane::drawAxisLabels (Graphics& g, const Rectangle<float>& bounds)
{
    // The font of the theme can change without the plane being told
    layoutAxisLabels();

    // Draw X axis labels
    for (size_t i = 0; i < xAxisLabels.size(); ++i)
    {
        const auto& label = xAxisLabels[i];
        float x = valueToX (label.value);
        if (x >= bounds.getX() && x <= bounds.getRight())
        {
            g.setFillColor (label.color);

            Rectangle<int> labelBounds (
                static_cast<int> (x - 30),
                static_cast<int> (bounds.getBottom() + 2),
                60,
                margins.getBottom() - 2);

            g.fillFittedText (*xAxisLabelTexts[i], labelBounds);
        }
    }

    // Draw Y axis labels
    for (size_t i = 0; i < yAxisLabels.size(); ++i)
    {
        const auto& label = yAxisLabels[i];
        float y = valueToY (label.value);
        if (y >= bounds.getY() && y <= bounds.getBottom())
        {
            g.setFillColor (label.color);

            Rectangle<int> labelBounds (
                2,
                static_cast<int> (y - 8),
                margins.getLeft() - 4,
                16);

            g.fillFittedText (*yAxisLabelTexts[i], labelBounds);
        }
    }
}

void CartesianPlane::layoutAxisLabels()
{
    const auto font = ApplicationTheme::getGlobalTheme()->getDefaultFont();

    if (axisLabelFont != font)
    {
        xAxisLabelTexts.clear();
        yAxisLabelTexts.clear();
        axisLabelFont = font;
    }

    const auto layout = [&font] (const std::vector<AxisLabel>& labels, std::vector<std::unique_ptr<StyledText>>& texts, const Size<float>& size, StyledText::HorizontalAlign align)
    {
        // The texts are made again for another margin, then for the labels that have none
        if (! texts.empty() && texts.front()->getMaxSize() != size)
            texts.clear();

        while (texts.size() < labels.size())
        {
            const auto& label = labels[texts.size()];

            auto modifier = texts.emplace_back (std::make_unique<StyledText>())->startUpdate();
            modifier.setMaxSize (size);
            modifier.setHorizontalAlign (align);
            modifier.setVerticalAlign (StyledText::middle);

            if (label.text.isNotEmpty())
                modifier.appendText (label.text, font.withHeight (label.fontSize));
        }
    };

    // In the areas drawAxisLabels() writes them in
    layout (xAxisLabels, xAxisLabelTexts, Size<float> (60.0f, static_cast<float> (margins.getBottom() - 2)), StyledText::center);
    layout (yAxisLabels, yAxisLabelTexts, Size<float> (static_cast<float> (margins.getLeft() - 4), 16.0f), StyledText::right);
}

void CartesianPlane::drawTitle (Graphics& g)
{
    const auto title = getTitle();
    if (title.isEmpty())
        return;

    g.setFillColor (titleColor);

    Rectangle<int> titleBounds (
        margins.getLeft(),
        2,
        getWidth() - margins.getHorizontal(),
        margins.getTop() - 4);

    g.fillFittedText (title, titleFont, titleBounds, titleJustification);
}

void CartesianPlane::drawLegend (Graphics& g, const Rectangle<float>& bounds)
{
    // Count visible signals
    int visibleSignalCount = 0;
    for (const auto& signal : signals)
    {
        if (signal.visible && ! signal.name.isEmpty())
            visibleSignalCount++;
    }

    if (visibleSignalCount == 0)
        return;

    const int itemHeight = 16;
    const int itemSpacing = 2;
    const int padding = 8;
    const int legendWidth = 120;
    const int legendHeight = visibleSignalCount * (itemHeight + itemSpacing) - itemSpacing + 2 * padding;

    // Calculate legend position
    float legendX = bounds.getX() + bounds.proportionOfWidth (legendPosition.getX()) - legendWidth;
    float legendY = bounds.getY() + bounds.proportionOfHeight (legendPosition.getY());

    // Keep legend within bounds, at their start when it is larger than they are
    legendX = jlimit (bounds.getX(), jmax (bounds.getX(), bounds.getRight() - legendWidth), legendX);
    legendY = jlimit (bounds.getY(), jmax (bounds.getY(), bounds.getBottom() - legendHeight), legendY);

    Rectangle<float> legendBounds (legendX, legendY, static_cast<float> (legendWidth), static_cast<float> (legendHeight));

    // Draw legend background
    g.setFillColor (legendBackgroundColor);
    g.fillRoundedRect (legendBounds, 4.0f);

    // Draw legend border
    g.setStrokeColor (legendTextColor.withAlpha (0.25f));
    g.setStrokeWidth (1.0f);
    g.strokeRoundedRect (legendBounds, 4.0f);

    // Draw legend items
    auto font = ApplicationTheme::getGlobalTheme()->getDefaultFont().withHeight (11.0f);
    float itemY = legendY + padding;

    for (const auto& signal : signals)
    {
        if (! signal.visible || signal.name.isEmpty())
            continue;

        // Draw color indicator
        Rectangle<float> colorRect (legendX + padding, itemY + 2, 12, itemHeight - 4);
        g.setFillColor (signal.color);
        g.fillRect (colorRect);

        // Draw signal name
        Rectangle<int> textBounds (
            static_cast<int> (legendX + padding + 18),
            static_cast<int> (itemY),
            legendWidth - padding - 18 - padding,
            itemHeight);

        g.setFillColor (legendTextColor);
        g.fillFittedText (signal.name, font, textBounds, Justification::centerLeft);

        itemY += itemHeight + itemSpacing;
    }
}

int CartesianPlane::determineAxisPrecision (const std::vector<double>& values, AxisScaleType scaleType) const
{
    if (values.empty())
        return 0;

    // Find the range and characteristics of values
    double minVal = *std::min_element (values.begin(), values.end());
    double maxVal = *std::max_element (values.begin(), values.end());
    double range = maxVal - minVal;

    if (scaleType == AxisScaleType::logarithmic)
    {
        // For log scales (frequency), use consistent precision based on range
        if (maxVal >= 10000.0)
            return 0; // 10k, 20k (no decimals)
        else if (maxVal >= 1000.0)
            return 1; // 1.0k, 2.5k (one decimal)
        else if (maxVal >= 100.0)
            return 0; // 100, 500 (integers)
        else if (maxVal >= 10.0)
            return 1; // 10.0, 50.5 (one decimal)
        else
            return 2; // 1.25, 5.50 (two decimals)
    }
    else
    {
        // For linear scales (dB, etc.), determine precision based on typical values
        double maxAbs = std::max (std::abs (minVal), std::abs (maxVal));

        if (range < 0.1)
            return 3; // Very small range needs high precision
        else if (range < 1.0)
            return 2; // Small range
        else if (range < 10.0 || maxAbs < 10.0)
            return 1; // Medium range or small absolute values
        else
            return 0; // Large range or values, use integers
    }
}

String CartesianPlane::formatAxisValueWithPrecision (double value, AxisScaleType scaleType, int precision) const
{
    // Handle zero specially
    if (std::abs (value) < 1e-10)
        return "0";

    if (scaleType == AxisScaleType::logarithmic)
    {
        // Logarithmic scale formatting (typically frequency)
        if (value >= 1000.0)
        {
            double kValue = value / 1000.0;
            if (precision == 0)
                return String (static_cast<int> (std::round (kValue))) + "k";
            else
                return String (kValue, precision) + "k";
        }
        else
        {
            if (precision == 0)
                return String (static_cast<int> (std::round (value)));
            else
                return String (value, precision);
        }
    }
    else
    {
        // Linear scale formatting (typically dB, gain, etc.)
        if (std::abs (value) >= 1000.0)
        {
            double kValue = value / 1000.0;
            if (precision == 0)
                return String (static_cast<int> (std::round (kValue))) + "k";
            else
                return String (kValue, precision) + "k";
        }
        else
        {
            if (precision == 0)
                return String (static_cast<int> (std::round (value)));
            else
                return String (value, precision);
        }
    }
}

String CartesianPlane::formatAxisValue (double value, AxisScaleType scaleType) const
{
    // Legacy method - determine precision for single value
    std::vector<double> singleValue = { value };
    int precision = determineAxisPrecision (singleValue, scaleType);
    return formatAxisValueWithPrecision (value, scaleType, precision);
}

std::optional<Point<float>> CartesianPlane::findBoundsIntersection (const Point<float>& p1, const Point<float>& p2, const Rectangle<float>& bounds) const
{
    // Find intersection of line segment p1-p2 with rectangle bounds

    float dx = p2.getX() - p1.getX();
    float dy = p2.getY() - p1.getY();

    if (std::abs (dx) < 1e-6f && std::abs (dy) < 1e-6f)
        return std::nullopt; // Points are the same

    float t_min = 0.0f;
    float t_max = 1.0f;

    // Check intersection with vertical bounds (left and right edges)
    if (std::abs (dx) > 1e-6f)
    {
        float t_left = (bounds.getX() - p1.getX()) / dx;
        float t_right = (bounds.getRight() - p1.getX()) / dx;

        float t_min_x = jmin (t_left, t_right);
        float t_max_x = jmax (t_left, t_right);

        t_min = jmax (t_min, t_min_x);
        t_max = jmin (t_max, t_max_x);
    }
    else
    {
        // Line is vertical
        if (p1.getX() < bounds.getX() || p1.getX() > bounds.getRight())
            return std::nullopt;
    }

    // Check intersection with horizontal bounds (top and bottom edges)
    if (std::abs (dy) > 1e-6f)
    {
        float t_top = (bounds.getY() - p1.getY()) / dy;
        float t_bottom = (bounds.getBottom() - p1.getY()) / dy;

        float t_min_y = jmin (t_top, t_bottom);
        float t_max_y = jmax (t_top, t_bottom);

        t_min = jmax (t_min, t_min_y);
        t_max = jmin (t_max, t_max_y);
    }
    else
    {
        // Line is horizontal
        if (p1.getY() < bounds.getY() || p1.getY() > bounds.getBottom())
            return std::nullopt;
    }

    if (t_min <= t_max && t_min >= 0.0f && t_min <= 1.0f)
        return Point<float> (p1.getX() + t_min * dx, p1.getY() + t_min * dy);

    return std::nullopt;
}

} // namespace yup
