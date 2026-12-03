# Fonts & Text Layout

Text drawing in YUP uses `Font` for the font resource, `StyledText` for rich
pre-laid-out text, and a `Graphics` call for rendering. Fonts are obtained via
`ApplicationTheme`, not constructed inline.

## Font

`Font` wraps a Rive font resource behind a fluent, immutable API. Load it from
a file or memory block, query metrics, and derive variants with different sizes
or variable-axis settings.

### Loading a font

```cpp
// Load a font from a file:
auto result = Font::loadFontFromFile (File ("/path/to/Font.otf"));
if (result.wasOk())
    Font font = result.getValue();

// Or from a memory buffer:
auto fromData = Font::loadFontFromData (fontBytes);
```

### Loading system and first-available fonts

The loaders above (plus the ones below) are statics returning a
`ResultValue<Font>` — check `wasOk()` / `failed()` and read the value with
`getValue()`:

```cpp
// Load a font from a file.
auto font = Font::loadFontFromFile (File ("/path/to/Font.otf"));

// Load the first file that exists from a list of candidates.
auto fallback = Font::loadFontFromFirstAvailableFile ({
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
});

// Load the platform's default serif / monospace system text font
// (CoreText system UI fonts on Apple platforms, well-known font files elsewhere).
auto serif    = Font::loadSerifSystemTextFont();
auto monospace = Font::loadMonospaceSystemTextFont();

if (auto result = Font::loadFontFromFile (file); result.wasOk())
    auto font = result.getValue();   // use the loaded font
else
    Logger::outputDebugString (result.getErrorMessage());
```

### Browsing system fonts

`findSystemFontFamilies()` lists the installed font families, sorted, and
`findSystemFontStyles()` the styles of one of them. `loadSystemFont()` loads a
family by name, in the given style or, without one, its regular style:

```cpp
for (const auto& family : Font::findSystemFontFamilies())
{
    for (const auto& style : Font::findSystemFontStyles (family))
        DBG (family << " " << style);
}

if (auto result = Font::loadSystemFont ("Helvetica Neue", "Bold"); result.wasOk())
    auto font = result.getValue().withHeight (16.0f);
```

On macOS and iOS the fonts come from CoreText. On Windows, Linux and Android the
system font folders are scanned on first use, and the list is kept for the
lifetime of the app. WebAssembly has no system fonts: the list is empty and
`loadSystemFont()` fails, so ship the fonts your app needs.

### Font names, features and characters

```cpp
String family = font.getFamilyName();      // "Helvetica Neue"
String style  = font.getStyleName();       // "Bold"
StringArray features = font.getFeatureTags(); // "kern", "liga", "tnum", ...
std::vector<yup_wchar> characters = font.getCodepoints();
```

`getFeatureTags()` lists the OpenType features you can set with `withFeature()`,
and `getCodepoints()` the characters the font has glyphs for.

### Font metrics

```cpp
float ascent  = font.getAscent();
float descent = font.getDescent();
float height  = font.getHeight();
int   weight  = font.getWeight();
bool  italic  = font.isItalic();
```

### Height and fluent variants

The `height` property is the rendered size. Use `withHeight()` to derive a new
font at a different size without mutating the original:

```cpp
auto big   = font.withHeight (24.0f);
auto small = font.withHeight (10.0f);
```

### Variable font axes

For variable fonts (OpenType variation axes), query available axes and set
values to obtain derived instances:

```cpp
for (int i = 0; i < font.getNumAxis(); ++i)
{
    auto axis = font.getAxisDescription (i);
    // axis->tagName, axis->minimumValue, axis->maximumValue, axis->defaultValue
}

// Adjust an axis on a copy
auto wideWeight = font.withAxisValue ("wght", 700.0f);
auto condensed = font.withAxisValue ("wdth", 75.0f);

// Bulk set with initializer list
auto custom = font.withAxisValues ({
    { "wght", 650.0f },
    { "slnt", -10.0f }
});
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/fonts_variable-axes_light.jpg#gh-light-mode-only" alt="The weight and width axes of a variable font" width="560">
  <img class="dark-only rounded" src="../_static/images/graphics/fonts_variable-axes_dark.jpg#gh-dark-mode-only" alt="The weight and width axes of a variable font" width="560">
</p>

Each axis has a 4-character OpenType tag (e.g. `"wght"`, `"wdth"`, `"slnt"`,
`"ital"`). `resetAxisValue(tag)` / `resetAllAxisValues()` restore the default
values.

Axes the font does not have are ignored: `withAxisValue` and `withAxisValues`
return the font unchanged, so text styled for a variable font still draws with a
font lacking the axis (a system font without `"slnt"`, for example). Use
`getAxisDescription (tag)` to check whether an axis exists.

### OpenType features

```cpp
auto withLigatures = font.withFeature ({ "liga", 1 });
auto withFeatures  = font.withFeatures ({
    { "liga", 1 },   // standard ligatures on
    { "kern", 1 }    // kerning on
});
```

Features are keyed by 4-character tag; a value of `1` enables the feature,
`0` disables it. A feature the font lacks is not applied to its text.

## Themed font access

YUP components do not instantiate `Font` directly. Get the default font from the
global `ApplicationTheme`, and combine it with `withHeight` for a specific size:

```cpp
auto font     = ApplicationTheme::getGlobalTheme()->getDefaultFont();
auto bodyFont = font.withHeight (14.0f);
auto titleFont = font.withHeight (24.0f);
```

The theme also carries separate serif and monospace text fonts. The default
theme (`yup_gui_theme`) embeds Mona Sans as the serif font and JetBrains Mono Variable as the
monospace font (when `YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT` /
`YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT` are enabled, forced on
Emscripten), falling back to the platform system fonts otherwise:

```cpp
auto theme = ApplicationTheme::getGlobalTheme();
theme->setDefaultMonospaceFont (Font::loadMonospaceSystemTextFont().valueOr (theme->getDefaultFont()));

auto mono = theme->getDefaultMonospaceFont();   // e.g. the CodeEditor default
```

## StyledText

`StyledText` is a pre-laid-out, optionally rich text block - a batch built from
one or more font/style runs. Use it when you need mixed styling in a single
paragraph or want to measure text before drawing.

```cpp
StyledText text;
{
    auto mod = text.startUpdate();
    mod.appendText ("Hello ", font.withHeight (18.0f));
    mod.appendText ("bold", boldFont.withHeight (18.0f));   // different font/size
    mod.setHorizontalAlign (StyledText::center);
    mod.setMaxSize ({ 200.0f, 0.0f });                      // width cap; 0 = auto height
}
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/fonts_styled-text_light.jpg#gh-light-mode-only" alt="Styled text with bold and colored runs, wrapped and centered" width="400">
  <img class="dark-only rounded" src="../_static/images/graphics/fonts_styled-text_dark.jpg#gh-dark-mode-only" alt="Styled text with bold and colored runs, wrapped and centered" width="400">
</p>

Key layout controls set via the `TextModifier`:

| Property              | Values                | Description                                          |
| --------------------- | --------------------- | ---------------------------------------------------- |
| `HorizontalAlign`     | `left` / `center` / `right` / `justified` | Paragraph alignment.    |
| `VerticalAlign`       | `top` / `middle` / `bottom`               | Block vertical alignment. |
| `Overflow`            | `visible` / `ellipsis`                    | How overflowing text is handled. |
| `Wrap`                | `wrap` / `noWrap`                         | Word wrapping.                      |
| `ParagraphSpacing`    | `float`                                   | Extra space between paragraphs.    |
| `MaxSize`             | `Size<float>`                             | Bounding size (0 = unconstrained). |
| `LetterSpacing`       | `float`                                   | Extra space between glyphs.        |
| `LineHeight`          | `float` (-1 = automatic)                  | Line height multiplier.            |

## Drawing text

Simple single-font text uses `fillFittedText` / `strokeFittedText` directly on
`Graphics`:

```cpp
auto font = ApplicationTheme::getGlobalTheme()->getDefaultFont().withHeight (16.0f);

g.setFillColor (Colors::white);
g.fillFittedText ("Hello YUP", font, textBounds, Justification::center);

g.setStrokeColor (Colors::black);
g.setStrokeWidth (1.0f);
g.strokeFittedText ("Hello YUP", font, textBounds, Justification::center);
```

For styled text built as a `StyledText` block:

```cpp
g.fillFittedText (styledText, textBounds);
g.strokeFittedText (styledText, textBounds);
```

### Text anchored on its baseline

`AnchoredText` lays out a single line from a point on its baseline, the way SVG
text is placed, instead of fitting it in a rectangle. The text starts, is
centered or ends at the point, and keeps the size of its font:

```cpp
const AnchoredText title ("Volume", font, { 120.0f, 40.0f }, AnchoredText::Anchor::middle);

g.fillFittedText (title.getStyledText(), title.getBounds());
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/fonts_anchored-text_light.jpg#gh-light-mode-only" alt="Lines of text starting at, centered on and ending at a point of their baseline" width="560">
  <img class="dark-only rounded" src="../_static/images/graphics/fonts_anchored-text_dark.jpg#gh-dark-mode-only" alt="Lines of text starting at, centered on and ending at a point of their baseline" width="560">
</p>

An optional last argument adds letter spacing.

### The outlines of the glyphs

`getOutline` gives the glyphs of a laid out text as a `Path`, where the text is
drawn: to clip to a text, to fill it as a path, or to tell what its ink covers.
A `StyledText` is given the area it is drawn in, an `AnchoredText` knows its own:

```cpp
g.setClipPath (title.getOutline());                // an AnchoredText
g.fillPath (text.getOutline (area));               // what g.fillFittedText (text, area) fills
```

Glyphs drawn from pictures, as color emoji, have no outline.

## Color emoji

Characters missing from a text's font are shaped with a process-wide fallback font, so emoji
show up in any text - `StyledText`, labels, text editors and Rive artboard text - with no
extra code. Color glyphs (COLR layers, SBIX and CBDT bitmaps) keep their own colors when the
text is filled; stroking text leaves them out.

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/fonts_color-emoji_light.jpg#gh-light-mode-only" alt="Color emoji drawn inside a line of text" width="560">
  <img class="dark-only rounded" src="../_static/images/graphics/fonts_color-emoji_dark.jpg#gh-dark-mode-only" alt="Color emoji drawn inside a line of text" width="560">
</p>

By default the fallback is the system color emoji font, loaded on first use: Apple Color
Emoji on macOS and iOS, Segoe UI Emoji on Windows, Noto Color Emoji on Linux and Android.
WebAssembly has no system fonts, so ship an emoji font with the app and set it at startup:

```cpp
if (auto emoji = Font::loadFontFromFile (File ("data/Twemoji.Mozilla.ttf")); emoji.wasOk())
    Font::setColorEmojiFallbackFont (emoji.getValue());

Font::setColorEmojiFallbackFont (Font()); // turn the fallback off
```

The setting affects text shaped afterwards, so update already shaped `StyledText` to pick
up a new font. Emoji follow the `Graphics` opacity, tint, transform and blend mode, like the
text around them. A layered emoji drawn with a blend mode other than normal is composed in an
offscreen layer first, so its layers cover each other before it is blended as a whole: that
costs one offscreen pass per such emoji, so gather many of them in one transparency layer
and blend the layer instead.

Glyph outlines are cached for the whole process for the 32 most recently used fonts, which
stay loaded while cached, and decoded color glyphs for every color font used. Each
`StyledText` uploads its own emoji textures and prepares its own emoji paths: for animated
text, keep the `StyledText` around instead of calling `fillFittedText` with a `String` every
frame.

Known limitation: when the text font has a glyph for the zero width joiner (U+200D), joined
sequences such as 👩‍💻 split into their parts.

## See also

- [The Graphics class](graphics-class.md) - `fillFittedText`, `strokeFittedText`.
- [How to draw](drawing.md) - drawing text examples.
- [SVG](svg.md) - SVG text elements use the `ParseOptions::fontResolver` to
  supply custom fonts.
