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

namespace
{

bool canReuseExclusiveRenderPath (const rive::rcp<rive::RenderPath>& path) noexcept
{
    if (path == nullptr || path->debugging_refcnt() != 1)
        return false;

    std::atomic_thread_fence (std::memory_order_acquire);
    return true;
}

rive::TextAlign toTextAlign (StyledText::HorizontalAlign align) noexcept
{
    if (align == StyledText::left || align == StyledText::justified)
        return rive::TextAlign::left;

    if (align == StyledText::center)
        return rive::TextAlign::center;

    if (align == StyledText::right)
        return rive::TextAlign::right;

    return rive::TextAlign::left;
}

rive::TextWrap toTextWrap (StyledText::TextWrap wrap) noexcept
{
    if (wrap == StyledText::wrap)
        return rive::TextWrap::wrap;

    if (wrap == StyledText::noWrap)
        return rive::TextWrap::noWrap;

    return rive::TextWrap::noWrap;
}

class GlyphOutlineCache
{
public:
    using OutlineMap = std::unordered_map<rive::GlyphID, rive::rcp<rive::RiveRenderPath>>;

    class Session
    {
    public:
        explicit Session (GlyphOutlineCache& owner) noexcept
            : cache (owner)
            , sl (owner.lock)
        {
        }

        void appendOutline (const rive::rcp<rive::Font>& font,
                            rive::GlyphID glyphId,
                            const rive::Mat2D& transform,
                            rive::RenderPath& destination)
        {
            if (lastFont != font.get())
            {
                lastFont = font.get();
                lastOutlines = &cache.findOutlines (font);
            }

            auto outline = lastOutlines->find (glyphId);
            if (outline == lastOutlines->end())
            {
                auto rawPath = font->getPath (glyphId);
                outline = lastOutlines->emplace (glyphId, rive::make_rcp<rive::RiveRenderPath> (rive::FillRule::nonZero, rawPath)).first;
            }

            if (! outline->second->getRawPath().empty())
                destination.addRenderPath (outline->second.get(), transform);
        }

    private:
        GlyphOutlineCache& cache;
        const ScopedLock sl;
        const rive::Font* lastFont = nullptr;
        OutlineMap* lastOutlines = nullptr;
    };

    static GlyphOutlineCache& getInstance()
    {
        static GlyphOutlineCache cache;
        return cache;
    }

private:
    struct FontOutlines
    {
        rive::rcp<rive::Font> font;
        OutlineMap outlines;
        uint64 lastUse = 0;
    };

    OutlineMap& findOutlines (const rive::rcp<rive::Font>& font)
    {
        auto entry = std::find_if (fonts.begin(), fonts.end(), [&font] (const FontOutlines& candidate)
        {
            return candidate.font.get() == font.get();
        });

        if (entry == fonts.end())
        {
            if (fonts.size() >= maxFonts)
            {
                fonts.erase (std::min_element (fonts.begin(), fonts.end(), [] (const FontOutlines& a, const FontOutlines& b)
                {
                    return a.lastUse < b.lastUse;
                }));
            }

            fonts.push_back ({ font, {}, 0 });
            entry = std::prev (fonts.end());
        }

        entry->lastUse = ++useCount;
        return entry->outlines;
    }

    static constexpr std::size_t maxFonts = 32;

    CriticalSection lock;
    std::vector<FontOutlines> fonts;
    uint64 useCount = 0;
};

} // namespace

//==============================================================================

StyledText::TextModifier::TextModifier (StyledText& styledText)
    : styledText (styledText)
{
}

StyledText::TextModifier::~TextModifier()
{
    styledText.update();
}

void StyledText::TextModifier::clear()
{
    styledText.clear();
}

void StyledText::TextModifier::appendText (StringRef text,
                                           const Font& font,
                                           float lineHeight,
                                           float letterSpacing)
{
    styledText.appendText (text, nullptr, font, lineHeight, letterSpacing);
}

void StyledText::TextModifier::appendText (StringRef text,
                                           Color color,
                                           const Font& font,
                                           float lineHeight,
                                           float letterSpacing)
{
    styledText.appendText (text, color, font, lineHeight, letterSpacing);
}

void StyledText::TextModifier::appendText (StringRef text,
                                           rive::rcp<rive::RenderPaint> paint,
                                           const Font& font,
                                           float lineHeight,
                                           float letterSpacing)
{
    styledText.appendText (text, paint, font, lineHeight, letterSpacing);
}

void StyledText::TextModifier::setOverflow (StyledText::TextOverflow value)
{
    styledText.setOverflow (value);
}

void StyledText::TextModifier::setHorizontalAlign (StyledText::HorizontalAlign value)
{
    styledText.setHorizontalAlign (value);
}

void StyledText::TextModifier::setVerticalAlign (StyledText::VerticalAlign value)
{
    styledText.setVerticalAlign (value);
}

void StyledText::TextModifier::setMaxSize (const Size<float>& value)
{
    styledText.setMaxSize (value);
}

void StyledText::TextModifier::setParagraphSpacing (float value)
{
    styledText.setParagraphSpacing (value);
}

void StyledText::TextModifier::setWrap (StyledText::TextWrap value)
{
    styledText.setWrap (value);
}

//==============================================================================

StyledText::StyledText()
{
}

//==============================================================================

bool StyledText::isEmpty() const
{
    return styledTexts.empty();
}

bool StyledText::needsUpdate() const
{
    return isDirty;
}

//==============================================================================

StyledText::TextModifier StyledText::startUpdate()
{
    return { *this };
}

//==============================================================================

void StyledText::clear()
{
    if (spareDefaultPath == nullptr)
    {
        for (auto& style : styles)
        {
            if (style.paint == nullptr && canReuseExclusiveRenderPath (style.path))
            {
                style.path->rewind();
                spareDefaultPath = std::move (style.path);
                break;
            }
        }
    }

    styledTexts.clear();
    shape = rive::SimpleArray<rive::Paragraph>();
    lines = rive::SimpleArray<rive::SimpleArray<rive::GlyphLine>>();
    orderedLines.clear();
    ellipsisRun = {};
    styles.clear();
    renderStyles.clear();
    colorGlyphs.clear();
    glyphLookup.clear();
    glyphLookupDirty = false;
    colorPaints.clear();
    bounds = {};
    paragraphYOffsets.clear();
    for (auto& xs : lineGlyphX)
        xs.clear();
    lineEndX.clear();
    defaultLineHeight = 0.0f;
    isDirty = false;
}

//==============================================================================

StyledText::TextOverflow StyledText::getOverflow() const
{
    return overflow;
}

void StyledText::setOverflow (TextOverflow value)
{
    if (overflow != value)
    {
        overflow = value;
        isDirty = true;
    }
}

//==============================================================================

StyledText::HorizontalAlign StyledText::getHorizontalAlign() const
{
    return horizontalAlign;
}

void StyledText::setHorizontalAlign (HorizontalAlign value)
{
    if (horizontalAlign != value)
    {
        horizontalAlign = value;
        isDirty = true;
    }
}

//==============================================================================

StyledText::VerticalAlign StyledText::getVerticalAlign() const
{
    return verticalAlign;
}

void StyledText::setVerticalAlign (VerticalAlign value)
{
    if (verticalAlign != value)
    {
        verticalAlign = value;
        isDirty = true;
    }
}

//==============================================================================

Size<float> StyledText::getMaxSize() const
{
    return maxSize;
}

void StyledText::setMaxSize (const Size<float>& value)
{
    if (maxSize != value)
    {
        maxSize = value;
        isDirty = true;
    }
}

//==============================================================================

float StyledText::getParagraphSpacing() const
{
    return paragraphSpacing;
}

void StyledText::setParagraphSpacing (float value)
{
    if (paragraphSpacing != value)
    {
        paragraphSpacing = value;
        isDirty = true;
    }
}

//==============================================================================

StyledText::TextWrap StyledText::getWrap() const
{
    return textWrap;
}

void StyledText::setWrap (TextWrap value)
{
    if (textWrap != value)
    {
        textWrap = value;
        isDirty = true;
    }
}

//==============================================================================

void StyledText::appendText (StringRef text,
                             rive::rcp<rive::RenderPaint> paint,
                             const Font& font,
                             float lineHeight,
                             float letterSpacing)
{
    int styleIndex = 0;

    for (RenderStyle& style : styles)
    {
        if (style.paint == paint)
            break;

        styleIndex++;
    }

    if (styleIndex == styles.size())
    {
        auto path = (paint == nullptr && spareDefaultPath != nullptr)
                      ? std::move (spareDefaultPath)
                      : rive::rcp<rive::RenderPath> (rive::make_rcp<rive::RiveRenderPath>());
        styles.emplace_back (paint, std::move (path), true);
    }

    float fontSize = font.getHeight();
    styledTexts.append (font.getFont(), fontSize, lineHeight, letterSpacing, (const char*) text, styleIndex);

    isDirty = true;
}

void StyledText::appendText (StringRef text,
                             Color color,
                             const Font& font,
                             float lineHeight,
                             float letterSpacing)
{
    const auto argb = color.getARGB();

    auto paint = colorPaints.find (argb);
    if (paint == colorPaints.end())
    {
        auto newPaint = rive::make_rcp<rive::RiveRenderPaint>();
        newPaint->style (rive::RenderPaintStyle::fill);
        newPaint->color (static_cast<rive::ColorInt> (argb));

        paint = colorPaints.emplace (argb, std::move (newPaint)).first;
    }

    appendText (text, paint->second, font, lineHeight, letterSpacing);
}

//==============================================================================

void StyledText::update()
{
    if (! isDirty)
        return;

    auto clearDirtyFlag = ErasedScopeGuard ([this]
    {
        isDirty = false;
    });

    for (RenderStyle& style : styles)
    {
        if (canReuseExclusiveRenderPath (style.path))
            style.path->rewind();
        else
            style.path = rive::make_rcp<rive::RiveRenderPath>();

        style.isEmpty = true;
    }

    renderStyles.clear();
    colorGlyphs.clear();
    if (styledTexts.empty())
        return;

    orderedLines.clear();
    paragraphYOffsets.clear();
    defaultLineHeight = 0.0f;
    ellipsisRun = {};

    const auto& runs = styledTexts.runs();
    if (runs[0].font == nullptr)
        return;

    shape = runs[0].font->shapeText (styledTexts.unichars(), runs);
    lines = rive::Text::BreakLines (shape,
                                    maxSize.getWidth(), // -1.0f
                                    toTextAlign (horizontalAlign),
                                    toTextWrap (textWrap));

    if (shape.empty())
    {
        glyphLookup.clear();
        glyphLookupDirty = false;
        bounds = { 0.0f, 0.0f, 0.0f, 0.0f };
        return;
    }

    glyphLookupDirty = true;

    int paragraphIndex = 0;
    float y = 0.0f;
    float minY = 0.0f;
    float measuredWidth = 0.0f;
    if (origin == TextOrigin::baseline && ! lines.empty() && ! lines[0].empty())
    {
        y -= lines[0][0].baseline;
        minY = y;
    }

    int ellipsisLine = -1;
    bool isEllipsisLineLast = false;
    bool wantEllipsis = (overflow == TextOverflow::ellipsis);

    for (const auto& pgLines : lines)
    {
        if (! pgLines.empty())
        {
            defaultLineHeight = pgLines.back().bottom;
            break;
        }
    }

    float initialDefaultLineHeight = defaultLineHeight;

    int lastLineIndex = -1;
    for (const rive::SimpleArray<rive::GlyphLine>& paragraphLines : lines)
    {
        const rive::Paragraph& paragraph = shape[paragraphIndex++];
        for (const rive::GlyphLine& line : paragraphLines)
        {
            const rive::GlyphRun& endRun = paragraph.runs[line.endRunIndex];
            const rive::GlyphRun& startRun = paragraph.runs[line.startRunIndex];

            float width = endRun.xpos[line.endGlyphIndex] - startRun.xpos[line.startGlyphIndex];
            if (width > measuredWidth)
                measuredWidth = width;

            lastLineIndex++;
            if (wantEllipsis && y + line.bottom <= maxSize.getHeight())
                ellipsisLine++;
        }

        if (! paragraphLines.empty())
        {
            defaultLineHeight = paragraphLines.back().bottom;
            y += paragraphLines.back().bottom;
        }
        else
        {
            y += defaultLineHeight;
        }

        y += paragraphSpacing;
    }

    if (wantEllipsis && ellipsisLine == -1)
        ellipsisLine = 0;

    isEllipsisLineLast = lastLineIndex == ellipsisLine;

    int lineIndex = 0;
    paragraphIndex = 0;
    bounds = { 0.0f, minY, measuredWidth, jmax (minY, y - paragraphSpacing) - minY };

    paragraphYOffsets.clear();
    paragraphYOffsets.reserve (lines.size());
    defaultLineHeight = initialDefaultLineHeight;

    y = 0;
    if (origin == TextOrigin::baseline && ! lines.empty() && ! lines[0].empty())
        y -= lines[0][0].baseline;

    paragraphIndex = 0;

    const auto numLines = static_cast<size_t> (lastLineIndex) + 1;
    lineGlyphX.resize (numLines);
    for (auto& xs : lineGlyphX)
        xs.clear();
    lineEndX.assign (numLines, 0.0f);

    GlyphOutlineCache::Session outlineSession (GlyphOutlineCache::getInstance());

    for (const rive::SimpleArray<rive::GlyphLine>& paragraphLines : lines)
    {
        paragraphYOffsets.push_back (y);
        const rive::Paragraph& paragraph = shape[paragraphIndex++];
        for (const rive::GlyphLine& line : paragraphLines)
        {
            if (lineIndex >= orderedLines.size())
            {
                orderedLines.emplace_back (
                    rive::OrderedLine (paragraph,
                                       line,
                                       maxSize.getWidth(),
                                       toTextAlign (horizontalAlign),
                                       ellipsisLine == lineIndex,
                                       isEllipsisLineLast,
                                       &ellipsisRun,
                                       y));
            }

            float x = line.startX;
            float renderY = y + line.baseline;
            float adjustX = 0.0f;

            if (horizontalAlign == HorizontalAlign::justified && lineIndex != lastLineIndex)
            {
                float renderX = x;
                int numGlyphs = 0;

                for (const auto& [run, glyphIndex] : orderedLines[lineIndex])
                {
                    const rive::Vec2D& offset = run->offsets[glyphIndex];
                    renderX += run->advances[glyphIndex] + offset.x;

                    ++numGlyphs;
                }

                if (renderX < measuredWidth)
                    adjustX = (measuredWidth - renderX) / numGlyphs;
            }

            for (const auto& [run, glyphIndex] : orderedLines[lineIndex])
            {
                const rive::Vec2D& offset = run->offsets[glyphIndex];

                rive::GlyphID glyphId = run->glyphs[glyphIndex];
                float advance = run->advances[glyphIndex];

                const rive::Mat2D glyphTransform (run->size,
                                                  0.0f,
                                                  0.0f,
                                                  run->size,
                                                  x + offset.x,
                                                  renderY + offset.y);

                lineGlyphX[static_cast<size_t> (lineIndex)].push_back (x);

                x += advance + adjustX;

                jassert (run->styleId < styles.size());
                RenderStyle* style = &styles[run->styleId];
                jassert (style != nullptr);

                if (auto layers = findColorGlyphLayers (run->font, glyphId))
                {
                    colorGlyphs.push_back ({ std::move (layers), glyphTransform, run->styleId });
                    continue;
                }

                outlineSession.appendOutline (run->font, glyphId, glyphTransform, *style->path);

                if (style->isEmpty)
                {
                    style->isEmpty = false;

                    renderStyles.push_back (style);
                }
            }

            lineEndX[static_cast<size_t> (lineIndex)] = x;

            if (lineIndex == ellipsisLine)
                return;

            lineIndex++;
        }

        if (! paragraphLines.empty())
        {
            defaultLineHeight = paragraphLines.back().bottom;
            y += paragraphLines.back().bottom;
        }
        else
        {
            y += defaultLineHeight;
        }

        y += paragraphSpacing;
    }
}

//==============================================================================

int StyledText::getGlyphIndexAtPosition (const Point<float>& position) const
{
    jassert (! isDirty);
    if (isDirty || orderedLines.empty())
        return 0;

    float clickX = position.getX();
    float clickY = position.getY();

    for (int paraIdx = 0; paraIdx < static_cast<int> (lines.size()); ++paraIdx)
    {
        if (! lines[paraIdx].empty() || paraIdx >= static_cast<int> (paragraphYOffsets.size()))
            continue;

        const float paraTop = paragraphYOffsets[paraIdx];
        const float paraBottom = paraTop + defaultLineHeight;

        if (clickY >= paraTop && clickY < paraBottom)
            return findParagraphNewlinePositionByIndex (paraIdx);
    }

    int targetLineIndex = 0;
    float closestLineDistance = std::numeric_limits<float>::max();

    for (int lineIdx = 0; lineIdx < static_cast<int> (orderedLines.size()); ++lineIdx)
    {
        const auto& line = orderedLines[static_cast<size_t> (lineIdx)];
        const auto& glyphLine = line.glyphLine();
        const float lineCenter = line.y() + (glyphLine.top + glyphLine.bottom) * 0.5f;
        const float lineDistance = std::abs (clickY - lineCenter);

        if (lineDistance < closestLineDistance)
        {
            closestLineDistance = lineDistance;
            targetLineIndex = lineIdx;
        }
    }

    const rive::OrderedLine& targetLine = orderedLines[static_cast<size_t> (targetLineIndex)];
    const rive::GlyphLine& glyphLine = targetLine.glyphLine();

    if (clickX <= glyphLine.startX)
    {
        for (const auto& [glyphRun, glyphIndex] : targetLine)
        {
            if (glyphIndex < glyphRun->textIndices.size())
                return static_cast<int> (glyphRun->textIndices[glyphIndex]);
        }

        return findParagraphNewlinePosition (targetLineIndex);
    }

    int bestCharIndex = 0;
    float minDistance = std::numeric_limits<float>::max();
    bool foundAnyGlyph = false;

    const auto& glyphXs = lineGlyphX[targetLineIndex];
    const float lineEndX = this->lineEndX[targetLineIndex];

    int glyphIdx = 0;
    for (const auto& [glyphRun, glyphIndex] : targetLine)
    {
        if (glyphIndex >= glyphRun->textIndices.size() || glyphIdx >= static_cast<int> (glyphXs.size()))
        {
            ++glyphIdx;
            continue;
        }

        uint32_t textIndex = glyphRun->textIndices[glyphIndex];
        int charIndex = static_cast<int> (textIndex);

        float glyphX = glyphXs[static_cast<size_t> (glyphIdx)];
        float nextGlyphX = (glyphIdx + 1 < static_cast<int> (glyphXs.size()))
                             ? glyphXs[static_cast<size_t> (glyphIdx) + 1]
                             : lineEndX;

        if (clickX >= glyphX && clickX <= nextGlyphX)
        {
            float midPoint = (glyphX + nextGlyphX) * 0.5f;
            return (clickX <= midPoint) ? charIndex : charIndex + 1;
        }

        float distanceToStart = std::abs (clickX - glyphX);
        float distanceToEnd = std::abs (clickX - nextGlyphX);

        if (distanceToStart < minDistance)
        {
            minDistance = distanceToStart;
            bestCharIndex = charIndex;
            foundAnyGlyph = true;
        }

        if (distanceToEnd < minDistance)
        {
            minDistance = distanceToEnd;
            bestCharIndex = charIndex + 1;
            foundAnyGlyph = true;
        }

        ++glyphIdx;
    }

    if (! foundAnyGlyph)
        return findParagraphNewlinePosition (targetLineIndex);

    return jlimit (0, static_cast<int> (styledTexts.unichars().size()), bestCharIndex);
}

//==============================================================================

Rectangle<float> StyledText::getCaretBounds (int characterIndex) const
{
    jassert (! isDirty);
    if (isDirty || orderedLines.empty())
        return {};

    if (characterIndex < 0)
        characterIndex = 0;

    const auto& unichars = styledTexts.unichars();

    if (characterIndex == static_cast<int> (unichars.size()) && ! unichars.empty() && unichars.back() == '\n' && ! paragraphYOffsets.empty())
    {
        if (! lines.empty() && lines.back().empty())
            return { 0.0f, paragraphYOffsets.back(), 1.0f, defaultLineHeight };

        if (! orderedLines.empty())
        {
            const auto& lastLine = orderedLines.back();
            const auto& glyphLine = lastLine.glyphLine();
            return { 0.0f, lastLine.y() + glyphLine.bottom + paragraphSpacing, 1.0f, defaultLineHeight };
        }

        return { 0.0f, paragraphYOffsets.back(), 1.0f, defaultLineHeight };
    }

    if (characterIndex < static_cast<int> (unichars.size()) && unichars[characterIndex] == '\n')
    {
        int targetParagraphIdx = 0;
        for (int i = 0; i < characterIndex; ++i)
            if (unichars[i] == '\n')
                ++targetParagraphIdx;

        int lineOffset = 0;
        for (int paraIdx = 0; paraIdx < static_cast<int> (lines.size()); ++paraIdx)
        {
            int numLinesInPara = static_cast<int> (lines[paraIdx].size());

            if (paraIdx == targetParagraphIdx)
            {
                if (numLinesInPara == 0)
                {
                    float paraY = (paraIdx < static_cast<int> (paragraphYOffsets.size()))
                                    ? paragraphYOffsets[paraIdx]
                                    : 0.0f;
                    return { 0.0f, paraY, 1.0f, defaultLineHeight };
                }

                int lastLineIdx = lineOffset + numLinesInPara - 1;
                if (lastLineIdx >= static_cast<int> (orderedLines.size()))
                    break;

                const rive::OrderedLine& targetOLine = orderedLines[lastLineIdx];
                const rive::GlyphLine& gl = targetOLine.glyphLine();

                const float endX = lastLineIdx < static_cast<int> (this->lineEndX.size())
                                     ? this->lineEndX[static_cast<size_t> (lastLineIdx)]
                                     : gl.startX;

                return { endX, targetOLine.y() + gl.top, 1.0f, gl.bottom - gl.top };
            }

            lineOffset += numLinesInPara;
        }
    }

    for (size_t lineIdx = 0; lineIdx < orderedLines.size(); ++lineIdx)
    {
        const rive::OrderedLine& line = orderedLines[lineIdx];
        const rive::GlyphLine& glyphLine = line.glyphLine();

        float lineY = line.y();
        float lineHeight = glyphLine.bottom - glyphLine.top;

        const auto& glyphXs = lineGlyphX[lineIdx];
        const float lineEndX = this->lineEndX[lineIdx];

        int glyphIdx = 0;
        for (const auto& [glyphRun, glyphIndex] : line)
        {
            if (glyphIndex < glyphRun->textIndices.size())
            {
                uint32_t textIndex = glyphRun->textIndices[glyphIndex];
                int charIndex = static_cast<int> (textIndex);

                if (charIndex >= characterIndex)
                {
                    const float caretX = glyphIdx < static_cast<int> (glyphXs.size())
                                           ? glyphXs[static_cast<size_t> (glyphIdx)]
                                           : glyphLine.startX;
                    const float caretWidth = 1.0f;

                    return Rectangle<float> (
                        caretX,
                        lineY + glyphLine.top,
                        caretWidth,
                        lineHeight);
                }
            }

            ++glyphIdx;
        }

        ensureGlyphLookup();

        if (characterIndex < static_cast<int> (line.lastCodePointIndex (glyphLookup)))
        {
            const float caretWidth = 1.0f;
            return Rectangle<float> (
                lineEndX,
                lineY + glyphLine.top,
                caretWidth,
                lineHeight);
        }
    }

    if (! orderedLines.empty())
    {
        const rive::OrderedLine& lastLine = orderedLines.back();
        const rive::GlyphLine& glyphLine = lastLine.glyphLine();

        float lineY = lastLine.y();
        float lineHeight = glyphLine.bottom - glyphLine.top;

        const auto lastLineIndex = orderedLines.size() - 1;
        const float endX = lastLineIndex < lineEndX.size() ? lineEndX[lastLineIndex] : glyphLine.startX;

        const float caretWidth = 1.0f;
        return Rectangle<float> (
            endX,
            lineY + glyphLine.top,
            caretWidth,
            lineHeight);
    }

    return {};
}

//==============================================================================

int StyledText::getGlyphIndexOnAdjacentLine (int characterIndex, bool moveDown) const
{
    jassert (! isDirty);
    if (isDirty || orderedLines.empty())
        return 0;

    characterIndex = jlimit (0, static_cast<int> (styledTexts.unichars().size()), characterIndex);

    auto caretBounds = getCaretBounds (characterIndex);
    if (caretBounds.isEmpty())
        return moveDown ? static_cast<int> (styledTexts.unichars().size()) : 0;

    struct VisualLine
    {
        float center = 0.0f;
        int orderedLineIndex = -1;
        int emptyParagraphIndex = -1;
    };

    std::vector<VisualLine> visualLines;
    visualLines.reserve (orderedLines.size() + lines.size());

    int orderedLineOffset = 0;
    for (int paraIdx = 0; paraIdx < static_cast<int> (lines.size()); ++paraIdx)
    {
        const int numLinesInPara = static_cast<int> (lines[paraIdx].size());

        if (numLinesInPara == 0)
        {
            if (paraIdx < static_cast<int> (paragraphYOffsets.size()))
                visualLines.push_back ({ paragraphYOffsets[paraIdx] + defaultLineHeight * 0.5f, -1, paraIdx });
        }
        else
        {
            for (int lineIdx = 0; lineIdx < numLinesInPara; ++lineIdx)
            {
                const int orderedLineIndex = orderedLineOffset + lineIdx;
                if (orderedLineIndex >= static_cast<int> (orderedLines.size()))
                    continue;

                const auto& line = orderedLines[static_cast<size_t> (orderedLineIndex)];
                const auto& glyphLine = line.glyphLine();
                visualLines.push_back ({ line.y() + (glyphLine.top + glyphLine.bottom) * 0.5f, orderedLineIndex, -1 });
            }
        }

        orderedLineOffset += numLinesInPara;
    }

    if (visualLines.empty())
        return moveDown ? static_cast<int> (styledTexts.unichars().size()) : 0;

    int currentLineIndex = 0;
    float closestLineDistance = std::numeric_limits<float>::max();
    const float caretCenterY = caretBounds.getCenterY();

    for (int lineIndex = 0; lineIndex < static_cast<int> (visualLines.size()); ++lineIndex)
    {
        const float lineDistance = std::abs (caretCenterY - visualLines[static_cast<size_t> (lineIndex)].center);

        if (lineDistance < closestLineDistance)
        {
            closestLineDistance = lineDistance;
            currentLineIndex = lineIndex;
        }
    }

    const int targetLineIndex = currentLineIndex + (moveDown ? 1 : -1);
    if (targetLineIndex < 0)
        return 0;

    if (targetLineIndex >= static_cast<int> (visualLines.size()))
        return static_cast<int> (styledTexts.unichars().size());

    const auto& targetVisualLine = visualLines[static_cast<size_t> (targetLineIndex)];
    if (targetVisualLine.emptyParagraphIndex >= 0)
        return findParagraphNewlinePositionByIndex (targetVisualLine.emptyParagraphIndex);

    const auto& currentVisualLine = visualLines[static_cast<size_t> (currentLineIndex)];

    struct LineInfo
    {
        int end = 0;
        bool hasGlyph = false;
        bool hasNonWhitespace = false;
    };

    auto getLineInfo = [this] (const auto& line)
    {
        LineInfo info;
        const auto& unichars = styledTexts.unichars();

        for (const auto& [glyphRun, glyphIndex] : line)
        {
            if (glyphIndex >= glyphRun->textIndices.size())
                continue;

            const int charIndex = static_cast<int> (glyphRun->textIndices[glyphIndex]);
            info.end = jmax (info.end, charIndex + 1);
            info.hasGlyph = true;

            if (charIndex < static_cast<int> (unichars.size()) && ! CharacterFunctions::isWhitespace (static_cast<yup_wchar> (unichars[charIndex])))
            {
                info.hasNonWhitespace = true;
            }
        }

        return info;
    };

    const auto currentLineInfo = currentVisualLine.orderedLineIndex >= 0
                                   ? getLineInfo (orderedLines[static_cast<size_t> (currentVisualLine.orderedLineIndex)])
                                   : LineInfo {};

    const auto& targetLine = orderedLines[static_cast<size_t> (targetVisualLine.orderedLineIndex)];
    const auto& targetGlyphLine = targetLine.glyphLine();
    const float targetY = targetLine.y() + (targetGlyphLine.top + targetGlyphLine.bottom) * 0.5f;

    if (moveDown && currentLineInfo.hasGlyph && ! currentLineInfo.hasNonWhitespace && characterIndex >= currentLineInfo.end)
        return getGlyphIndexAtPosition ({ targetGlyphLine.startX, targetY });

    return getGlyphIndexAtPosition ({ caretBounds.getX(), targetY });
}

//==============================================================================

std::vector<Rectangle<float>> StyledText::getSelectionRectangles (int startIndex, int endIndex) const
{
    std::vector<Rectangle<float>> rectangles;

    jassert (! isDirty);
    if (isDirty || orderedLines.empty() || startIndex < 0 || endIndex < 0 || startIndex >= endIndex)
        return rectangles;

    rectangles.reserve (orderedLines.size());

    for (size_t lineIdx = 0; lineIdx < orderedLines.size(); ++lineIdx)
    {
        const rive::OrderedLine& line = orderedLines[lineIdx];
        const rive::GlyphLine& glyphLine = line.glyphLine();

        float selectionStartX = -1.0f;
        float selectionEndX = -1.0f;
        float lineY = line.y();
        float lineHeight = glyphLine.bottom - glyphLine.top;

        bool hasSelectionInLine = false;

        const auto& glyphXs = lineGlyphX[lineIdx];
        const float lineEndX = this->lineEndX[lineIdx];

        int glyphIdx = 0;
        for (auto [glyphRun, glyphIndex] : line)
        {
            if (glyphIndex >= glyphRun->textIndices.size() || glyphIdx >= static_cast<int> (glyphXs.size()))
            {
                ++glyphIdx;
                continue;
            }

            uint32_t textIndex = glyphRun->textIndices[glyphIndex];
            int charIndex = static_cast<int> (textIndex);

            if (charIndex >= startIndex && charIndex < endIndex)
            {
                float glyphX = glyphXs[static_cast<size_t> (glyphIdx)];
                float nextGlyphX = (glyphIdx + 1 < static_cast<int> (glyphXs.size()))
                                     ? glyphXs[static_cast<size_t> (glyphIdx) + 1]
                                     : lineEndX;

                if (! hasSelectionInLine)
                {
                    selectionStartX = glyphX;
                    selectionEndX = nextGlyphX;
                    hasSelectionInLine = true;
                }
                else
                {
                    selectionStartX = std::min (selectionStartX, glyphX);
                    selectionEndX = std::max (selectionEndX, nextGlyphX);
                }
            }

            ++glyphIdx;
        }

        if (hasSelectionInLine && selectionStartX >= 0.0f && selectionEndX > selectionStartX)
        {
            rectangles.push_back (Rectangle<float> (
                selectionStartX,
                lineY + glyphLine.top,
                selectionEndX - selectionStartX,
                lineHeight));
        }
    }

    return rectangles;
}

//==============================================================================

Rectangle<float> StyledText::getComputedTextBounds() const
{
    jassert (! isDirty);
    return bounds;
}

//==============================================================================

Path StyledText::getOutline (const Rectangle<float>& area) const
{
    jassert (! isDirty);
    if (isDirty)
        return {};

    // The horizontal alignment is already in the glyph paths
    const auto origin = AffineTransform::translation (area.getX(), area.getY() + getOffset (area).getY());

    Path outline;
    outline.setUsingNonZeroWinding (true);

    for (const auto* style : renderStyles)
        outline.appendPath (rive::ref_rcp (static_cast<rive::RiveRenderPath*> (style->path.get())), origin);

    return outline;
}

Point<float> StyledText::getOffset (const Rectangle<float>& area) const
{
    jassert (! isDirty);
    if (isDirty)
        return {};

    auto result = Point<float> { 0.0f, 0.0f };

    if (getHorizontalAlign() == StyledText::center)
        result.setX ((area.getWidth() - bounds.getWidth()) * 0.5f);
    else if (getHorizontalAlign() == StyledText::right)
        result.setX (area.getWidth() - bounds.getWidth());

    if (getVerticalAlign() == StyledText::middle)
        result.setY ((area.getHeight() - bounds.getHeight()) * 0.5f);
    else if (getVerticalAlign() == StyledText::bottom)
        result.setY (area.getHeight() - bounds.getHeight());

    return result;
}

//==============================================================================

Span<const rive::OrderedLine> StyledText::getOrderedLines() const
{
    jassert (! isDirty);
    return orderedLines;
}

Span<const StyledText::RenderStyle* const> StyledText::getRenderStyles() const
{
    jassert (! isDirty);
    return renderStyles;
}

int StyledText::getNumColorGlyphs() const
{
    jassert (! isDirty);
    return static_cast<int> (colorGlyphs.size());
}

std::shared_ptr<const std::vector<StyledText::ColorGlyphLayer>> StyledText::findColorGlyphLayers (const rive::rcp<rive::Font>& font, rive::GlyphID glyphId)
{
    if (! font->isColorGlyph (glyphId))
        return nullptr;

    auto& fontCache = colorGlyphLayerCache[font.get()];
    if (auto cached = fontCache.find (glyphId); cached != fontCache.end())
        return cached->second;

    std::shared_ptr<const std::vector<ColorGlyphLayer>> layers;
    if (auto decodedLayers = decodeColorGlyphLayers (font, glyphId))
        layers = std::make_shared<const std::vector<ColorGlyphLayer>> (*decodedLayers);

    fontCache.emplace (glyphId, layers);
    return layers;
}

std::shared_ptr<const std::vector<StyledText::ColorGlyphLayer>> StyledText::decodeColorGlyphLayers (const rive::rcp<rive::Font>& font, rive::GlyphID glyphId)
{
    struct DecodedLayers
    {
        rive::rcp<rive::Font> font;
        std::shared_ptr<const std::vector<ColorGlyphLayer>> layers;
    };

    static CriticalSection lock;
    static std::map<std::pair<const rive::Font*, rive::GlyphID>, DecodedLayers> cache;

    const ScopedLock sl (lock);

    const auto key = std::make_pair (font.get(), glyphId);
    if (auto cached = cache.find (key); cached != cache.end())
        return cached->second.layers;

    std::vector<rive::Font::ColorGlyphLayer> fontLayers;
    font->getColorLayers (glyphId, fontLayers);

    std::shared_ptr<std::vector<ColorGlyphLayer>> layers;
    if (! fontLayers.empty())
    {
        layers = std::make_shared<std::vector<ColorGlyphLayer>>();

        for (auto& fontLayer : fontLayers)
        {
            Image image;
            if (fontLayer.paintType == rive::Font::ColorGlyphPaintType::image)
                image = Image::loadFromData (Span<const uint8> (fontLayer.imageBytes.data(), fontLayer.imageBytes.size())).valueOr (Image());

            fontLayer.imageBytes = {};
            layers->push_back ({ std::move (fontLayer), std::move (image) });
        }
    }

    cache.emplace (key, DecodedLayers { font, layers });
    return layers;
}

//==============================================================================

void StyledText::ensureGlyphLookup() const
{
    if (! glyphLookupDirty)
        return;

    glyphLookupDirty = false;
    glyphLookup.compute (styledTexts.unichars(), shape);
}

bool StyledText::isValidCharacterIndex (int characterIndex) const
{
    jassert (! isDirty);
    if (isDirty || characterIndex < 0)
        return false;

    if (shape.empty())
        return characterIndex == 0;

    return characterIndex <= (int) styledTexts.unichars().size();
}

//==============================================================================

int StyledText::findParagraphNewlinePositionByIndex (int paragraphIndex) const
{
    const auto& unichars = styledTexts.unichars();
    int nlCount = 0;
    for (int i = 0; i < static_cast<int> (unichars.size()); ++i)
    {
        if (unichars[i] == '\n')
        {
            if (nlCount == paragraphIndex)
                return i;
            ++nlCount;
        }
    }
    return static_cast<int> (unichars.size());
}

int StyledText::findParagraphNewlinePosition (int orderedLineIndex) const
{
    const auto& unichars = styledTexts.unichars();
    int lineOffset = 0;

    for (int paraIdx = 0; paraIdx < static_cast<int> (lines.size()); ++paraIdx)
    {
        int numLinesInPara = static_cast<int> (lines[paraIdx].size());

        if (orderedLineIndex >= lineOffset && orderedLineIndex < lineOffset + numLinesInPara)
        {
            int nlCount = 0;
            for (int i = 0; i < static_cast<int> (unichars.size()); ++i)
            {
                if (unichars[i] == '\n')
                {
                    if (nlCount == paraIdx)
                        return i;
                    ++nlCount;
                }
            }

            return static_cast<int> (unichars.size());
        }

        lineOffset += numLinesInPara;
    }

    return 0;
}

} // namespace yup
