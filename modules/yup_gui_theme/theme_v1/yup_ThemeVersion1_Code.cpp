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

Color getCodeDiagnosticColor (const CodeEditorScheme& scheme, CodeEditor::Diagnostic::Severity severity)
{
    switch (severity)
    {
        case CodeEditor::Diagnostic::Severity::error:
            return scheme.getColor (CodeEditorScheme::ColorId::diagnosticError).value_or (Color (0xfff14c4c));
        case CodeEditor::Diagnostic::Severity::warning:
            return scheme.getColor (CodeEditorScheme::ColorId::diagnosticWarning).value_or (Color (0xffcca700));
        case CodeEditor::Diagnostic::Severity::information:
            return scheme.getColor (CodeEditorScheme::ColorId::diagnosticInformation).value_or (Color (0xff3794ff));
        case CodeEditor::Diagnostic::Severity::hint:
            break;
    }

    return scheme.getColor (CodeEditorScheme::ColorId::diagnosticHint).value_or (Color (0x80d4d4d4));
}

void paintCodeEditor (Graphics& g, const ApplicationTheme& theme, const CodeEditor& editor)
{
    ignoreUnused (theme);

    const auto bounds = editor.getLocalBounds();
    const auto textArea = editor.getTextBounds();
    const auto& scheme = editor.getScheme();
    const auto scrollOffset = editor.getScrollOffset();

    // Background
    g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::background).value_or (Color (0xff1e1e1e)));
    g.fillRect (bounds);

    // Current line
    if (editor.hasKeyboardFocus() && editor.getDocument() != nullptr)
    {
        const auto currentLineColor = scheme.getColor (CodeEditorScheme::ColorId::currentLine).value_or (Color (0x11222222));
        const int currentLine = editor.getDocument()->indexToPosition (editor.getCaretPosition()).getLineNumber();
        const float lineY = textArea.getY() + currentLine * editor.getLineHeight() - scrollOffset.getY();

        g.setFillColor (currentLineColor);
        g.fillRect (Rectangle<float> (textArea.getX(), lineY, textArea.getWidth(), editor.getLineHeight()));
    }

    // Error lines
    if (const auto errorLines = editor.getErrorLines(); ! errorLines.empty())
    {
        g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::errorLine).value_or (Color (0x40e51400)));

        for (const int line : errorLines)
        {
            const float lineY = textArea.getY() + line * editor.getLineHeight() - scrollOffset.getY();
            g.fillRect (Rectangle<float> (textArea.getX(), lineY, textArea.getWidth(), editor.getLineHeight()));
        }
    }

    // Gutter
    if (editor.isLineNumbersVisible() && editor.getDocument() != nullptr)
    {
        g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::gutterBackground).value_or (Color (0xff252526)));
        g.fillRect (Rectangle<float> (bounds.getX(), bounds.getY(), textArea.getX() - bounds.getX(), bounds.getHeight()));

        const float lineHeight = editor.getLineHeight();
        const int firstVisibleLine = jmax (0, static_cast<int> (scrollOffset.getY() / lineHeight));
        const int lastVisibleLine = jmin (editor.getDocument()->getNumLines() - 1,
                                          static_cast<int> ((scrollOffset.getY() + textArea.getHeight()) / lineHeight) + 1);

        g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::gutterText).value_or (Color (0xff858585)));

        const float numberWidth = textArea.getX() - bounds.getX() - 8.0f;

        for (int line = firstVisibleLine; line <= lastVisibleLine; ++line)
        {
            const float y = textArea.getY() + line * lineHeight - scrollOffset.getY();

            g.fillFittedText (String (line + 1),
                              editor.getFont().withHeight (editor.getFont().getHeight() * 0.9f),
                              Rectangle<float> (bounds.getX() + 4.0f, y, numberWidth, lineHeight),
                              Justification::right);
        }

        // Breakpoint markers
        if (! editor.getBreakpointLines().empty())
        {
            g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::breakpoint).value_or (Color (0xffe51400)));

            for (const int line : editor.getBreakpointLines())
            {
                if (line < firstVisibleLine || line > lastVisibleLine)
                    continue;

                const float y = textArea.getY() + line * lineHeight - scrollOffset.getY();
                g.fillEllipse (Rectangle<float> (bounds.getX() + 5.0f, y + lineHeight * 0.5f - 4.0f, 8.0f, 8.0f));
            }
        }

        // Diagnostic markers
        for (const auto& marker : editor.getDiagnosticGutterMarkers())
        {
            g.setFillColor (getCodeDiagnosticColor (scheme, marker.severity));
            g.fillRect (marker.area);
        }
    }

    auto clipState = g.saveState();
    g.setClipPath (textArea);

    // Selection
    if (editor.hasSelection())
    {
        g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::selection).value_or (Color (0x33264692)));

        for (const auto& rectangle : editor.getSelectedTextAreas())
            g.fillRect (rectangle);
    }

    // Search match highlights
    g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::searchHighlight).value_or (Color (0x3348c0ff)));

    for (const auto& rectangle : editor.getSearchMatchAreas())
        g.fillRect (rectangle);

    // Indent guides
    g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::indentGuide).value_or (Color (0x26d4d4d4)));

    for (const auto& rectangle : editor.getIndentGuideAreas())
        g.fillRect (rectangle);

    // Word occurrences
    g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::wordOccurrence).value_or (Color (0x1fd4d4d4)));

    for (const auto& rectangle : editor.getWordOccurrenceAreas())
        g.fillRect (rectangle);

    // Bracket match
    g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::bracketMatch).value_or (Color (0x40d4d4d4)));

    for (const auto& rectangle : editor.getBracketMatchAreas())
        g.fillRect (rectangle);

    // Whitespace
    g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::whitespace).value_or (Color (0x4dd4d4d4)));

    for (const auto& marker : editor.getWhitespaceMarkers())
    {
        const auto center = marker.area.getCenter();

        if (marker.isTab)
            g.fillRect (Rectangle<float> (marker.area.getX() + 2.0f, center.getY() - 0.5f, jmax (1.0f, marker.area.getWidth() - 4.0f), 1.0f));
        else
            g.fillEllipse (Rectangle<float> (center.getX() - 1.0f, center.getY() - 1.0f, 2.0f, 2.0f));
    }

    // Text
    const float windowY = editor.getWindowFirstLine() * editor.getLineHeight();
    const auto scrolledTextBounds = textArea.translated (-scrollOffset.getX(), windowY - scrollOffset.getY());
    g.fillFittedText (editor.getStyledText(), scrolledTextBounds);

    // Caret
    if (editor.hasKeyboardFocus() && editor.isCaretVisible())
    {
        g.setFillColor (scheme.getColor (CodeEditorScheme::ColorId::caret).value_or (Colors::white));
        g.fillRect (editor.getCaretBounds());
    }

    // Diagnostic squiggles
    g.setStrokeWidth (1.0f);

    for (const auto& marker : editor.getDiagnosticUnderlineAreas())
    {
        constexpr float step = 2.0f;
        const float bottom = marker.area.getBottom() - 1.0f;

        Path squiggle;
        squiggle.moveTo (marker.area.getX(), bottom);

        bool up = true;
        for (float x = marker.area.getX() + step; x <= marker.area.getRight() + step * 0.5f; x += step)
        {
            squiggle.lineTo (x, up ? bottom - step : bottom);
            up = ! up;
        }

        g.setStrokeColor (getCodeDiagnosticColor (scheme, marker.severity));
        g.strokePath (squiggle);
    }

    clipState.restore();
}

void paintCodeEditorContent (Graphics& g, const ApplicationTheme& theme, const CodeEditor& editor, const Rectangle<float>&)
{
    // What an editor shows is told by its scheme, so it is one part: a drawing frames it
    paintCodeEditor (g, theme, editor);
}

//==============================================================================

void installCodeThemeVersion1 (ApplicationTheme& theme)
{
    theme.setComponentStyle<CodeEditor> (ComponentStyle::createStyle<CodeEditor> (paintCodeEditor));
    theme.setComponentPart<CodeEditor> (CodeEditor::Style::contentPartId, paintCodeEditorContent);
}

} // namespace
} // namespace yup
