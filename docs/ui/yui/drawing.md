# Data-driven drawing

A *drawing* describes how a component paints itself as a tree of independent
shapes. Every property value is a `yup_expression` expression over the
component's reflected properties (`value`, `normalized`, `trackColor`, ...),
`bounds`, the component's local bounds, `defaultFont`, the theme's default
font, and the roles of the component's palette (`palette.accent`, ...). Because
the drawing reads the live component, it follows the component's state without
any paint code.

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_fluted-knob_light.jpg#gh-light-mode-only" alt="Three glossy black knobs at different values, each one a slider painted by the FlutedKnob drawing" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_fluted-knob_dark.jpg#gh-dark-mode-only" alt="Three glossy black knobs at different values, each one a slider painted by the FlutedKnob drawing" width="640">
</p>

These knobs are sliders painted by one drawing of the `YuiDrawing` graphics
example, [`flutedknob.yui`](https://github.com/kunitoki/yup/blob/main/examples/graphics/data/yui/filter/flutedknob.yui):
gradients, feathered shadows, clipped notches and a repeated scale that follow
the value, with no image and no paint code.

```cpp
#include <yup_gui_markup/yup_gui_markup.h>
```

Drawings are written in `.yui` files as `drawing` blocks. The `.yui` parser
turns each block into a `DataTree` with a `drawing` root, the same document the
editor tools and hot reload work on. `DrawingStyle` compiles that tree and
installs it on a component as a regular `ComponentStyle`.

## A first drawing

```yui
drawing Knob {
    let r: bounds.width / 2 - 4;
    let a0: 135deg;
    let a1: 405deg;
    let av: lerp (a0, a1, normalized);

    circle { id: well; center: bounds.center; radius: r; fill: backgroundColor; }

    layer {
        opacity: enabled ? 1 : 0.4;

        arc { id: track; center: bounds.center; radius: r - 2; from: a0; to: a1;
              stroke: trackColor; strokeWidth: 3; cap: StrokeCap.round; }
        arc { id: value; center: bounds.center; radius: r - 2; from: a0; to: av;
              stroke: thumbColor; strokeWidth: 3; cap: StrokeCap.round; }

        repeat i in 0 .. 11 {
            line { from: polar (bounds.center, r * 0.6, lerp (a0, a1, i / 10.0));
                   to: polar (bounds.center, r * 0.7, lerp (a0, a1, i / 10.0));
                   stroke: trackColor; strokeWidth: 1; }
        }
        group {
            transform: transform.rotation (av, bounds.center.x, bounds.center.y);
            line { id: needle; from: polar (bounds.center, r * 0.5, 0); to: polar (bounds.center, r - 2, 0);
                   stroke: thumbColor; strokeWidth: 3; cap: StrokeCap.round; }
        }
    }

    text { bounds: bounds.reduced (r * 0.5); text: format ("%.2f", value); fill: thumbColor; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_knob_light.jpg#gh-light-mode-only" alt="Sliders painted by the Knob drawing at different values, the last one disabled" width="560">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_knob_dark.jpg#gh-dark-mode-only" alt="Sliders painted by the Knob drawing at different values, the last one disabled" width="560">
</p>

Elements are painted in document order, so later shapes draw on top. Each shape
has its own style: the well is filled, the arcs are stroked in different colors
and the ticks are repeated eleven times. The needle is drawn along the x axis and
turned by its group; it has the width and the round cap of the value arc and ends
on its radius, so the two join into one shape.

Angles are in radians, measured clockwise from the positive x axis (`deg`
converts degrees), the same convention for `arc` and `polar`.

## The drawing tree

Every block becomes an element of the drawing tree, and every `property: value;`
becomes a property of that element holding the expression text:

| `.yui`                          | Tree element                                          |
|---------------------------------|-------------------------------------------------------|
| `drawing Knob { ... }`          | `drawing`, with `name` = `Knob`                       |
| `circle { radius: r; ... }`     | `circle`, with `radius` = `r`                         |
| `let r: bounds.width / 2;`      | `let`, with `name` = `r` and `value` = `bounds.width / 2` |
| `repeat i in 0 .. 11 { ... }`   | `repeat`, with `name` = `i`, `from` = `0`, `to` = `11` |
| `pattern Dots { ... }`          | `pattern`, with `name` = `Dots` (`marker` and a nested `drawing` alike) |
| `use Leaf { ... }`              | `use`, with `drawing` = `Leaf`, the name of a drawing or of a shader |

The references below use the element and property names, which are the same in
the text and in the tree.

## Shapes

| Element   | Geometry                                                     | Draws                              |
|-----------|--------------------------------------------------------------|------------------------------------|
| `rect`    | `bounds`                                                     | A rectangle, optionally rounded.   |
| `ellipse` | `bounds`                                                     | An ellipse inscribed in `bounds`.  |
| `circle`  | `center`, `radius`                                           | A circle.                          |
| `arc`     | `center`, `radius`, `from`, `to`                             | An open arc between two angles.    |
| `line`    | `from`, `to`                                                 | A line between two points.         |
| `path`    | `data`                                                       | A path from SVG path data or a `path()` value. |
| `polygon` | `center`, `sides`, `radius`, `angle` (default `0`)           | A regular polygon.                 |
| `star`    | `center`, `points`, `innerRadius`, `outerRadius`, `angle`    | A star, `angle` defaults to `0`.   |
| `vertex`  | `at`                                                         | One point of a line, only inside a `repeat`: see [Data series](#data-series). |
| `text`    | `bounds` or `anchor`, `text`                                 | A text label fitted in `bounds`, or starting from the `anchor` point on its baseline. |
| `image`   | `source`, `bounds` (default `bounds`)                        | A raster image from a file path or `data:image/...;base64,...` URI. |
| `svg`     | `source` or `data`, `bounds` (default `bounds`)              | An SVG from a file path (`source`) or inline SVG XML (`data` or `source`). |

Geometry properties are required unless a default is listed. Shapes can't have
children. `image` and `svg` also accept `fitting` (`ContentFit.scaleToFit` by default, or
`ContentFit.none`, `ContentFit.fitWidth`, `ContentFit.fitHeight`, `ContentFit.scaleToFill`,
`ContentFit.fill`, `ContentFit.centerCrop`, `ContentFit.centerInside`, `ContentFit.stretchWidth`,
`ContentFit.stretchHeight`, `ContentFit.tile`) and `justification` (`Justification.center` by default).

What is made of numbers can be written as the array of them, which is what
it is given to: `center: [214, 32]` is a point, `bounds: [8, 4, 68, 56]` a
rectangle, `cornerSize: [12, 4]` a size and `dash: [6, 3, 1, 3, 2, 3]` a dash
of any length. So are the arguments of a function, as in
`rect ([8, 4], [68, 56])`. Written this way it costs nothing more than
`rect (8, 4, 68, 56)`, and a wrong count, such as three numbers for a point,
is an error. A `number[]` property or model value is given the same way, with
zeros for the numbers it lacks.

It is the same array either way, read at an index and counted with `len`, as
in `radius: [4, 6, 8][level]`, a `let` holding one included. An array has none
of the members of what it makes: to read a member or call a method, name what
it makes first, as in `rect ([8, 4, 68, 56]).reduced (4)` or
`point (corner).x`.

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_shapes_light.jpg#gh-light-mode-only" alt="The shapes of a drawing: rect, ellipse, circle, arc, line, path, polygon and star" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_shapes_dark.jpg#gh-dark-mode-only" alt="The shapes of a drawing: rect, ellipse, circle, arc, line, path, polygon and star" width="640">
</p>

## Paint properties

Every shape accepts these optional properties:

| Property                            | Type          | Effect                                              |
|-------------------------------------|---------------|-----------------------------------------------------|
| `fill`, `fillGradient`, `fillPattern` | color, gradient, pattern name | Fills the shape.                    |
| `stroke`, `strokeGradient`, `strokePattern` | color, gradient, pattern name | Strokes the shape.            |
| `fillOpacity`, `strokeOpacity`      | float         | Fades the fill or the stroke only.                  |
| `strokeWidth`, `strokeMiterLimit`   | float         | Stroke geometry.                                    |
| `strokePosition`                    | enum          | `StrokePosition.center`, `StrokePosition.inside` or `StrokePosition.outside`. |
| `dash`, `dashOffset`                | dash, float   | Dashes the stroke (`dash (6, 3)`, `[6, 3]`, `"6, 3"`, `4` or a `number[]` property) and shifts the pattern start. |
| `cap`, `join`                       | enum          | `StrokeCap.butt`, `StrokeCap.round` or `StrokeCap.square`; `StrokeJoin.miter`, `StrokeJoin.round` or `StrokeJoin.bevel`. |
| `feather`, `opacity`, `tint`        | float, float, color | Softens, fades or tints the shape.            |
| `blend`                             | enum          | Blend mode.                                         |
| `transform`                         | transform     | Transforms the shape.                               |
| `clip`, `clipPath`                  | rect, path    | Clips the shape.                                    |
| `color`                             | color         | The color `currentColor` stands for in the other properties. |
| `markerStart`, `markerMid`, `markerEnd` | marker name | Draws a [marker](#patterns-and-markers) at the vertices of a `path` or a `line`. |
| `visible`                           | bool          | Skips the shape when false.                         |

A shape with neither a fill nor a stroke is filled with the current fill color.
`fill: none` and `stroke: none` remove a paint instead, including one
[set by a group](#paint-set-by-groups). Always qualify enum values, including
inside expressions: `cap: StrokeCap.round; join: StrokeJoin.round;`.

A gradient is written in the coordinates of the drawing, or for the unit
square and placed in a rectangle with `mappedTo`: `objectBounds` is the box of
the shape being painted, so one gradient follows every shape it paints (see
the [graphics values](../../graphics/expressions.md)).

```yui
let fade: linearGradient (palette.accent, point (0, 0), palette.accent.withAlpha (0.1), point (0, 1));

rect   { bounds: rect (8, 4, 68, 56); cornerRadius: 8; fill: palette.accent; }
rect   { bounds: rect (94, 4, 68, 56); cornerRadius: 8; fillGradient: fade.mappedTo (objectBounds); }
circle { center: point (214, 32); radius: 28;
         fillGradient: radialGradient (palette.accent.brighter (0.9), point (204, 22), palette.accent.darker (0.4), 40); }
rect   { bounds: rect (268, 6, 64, 52); cornerRadius: 8; fill: none; stroke: palette.text; strokeWidth: 3; dash: dash (8, 6); cap: StrokeCap.round; }
rect   { bounds: rect (356, 6, 64, 52); fill: palette.accent.withAlpha (0.35); stroke: palette.text; strokeWidth: 8; strokePosition: StrokePosition.inside; }
circle { center: point (472, 32); radius: 22; fill: palette.accent; feather: 10; }
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_paint_light.jpg#gh-light-mode-only" alt="Shapes painted with a fill, a linear and a radial gradient, a dashed stroke, a stroke inside the shape and a feather" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_paint_dark.jpg#gh-dark-mode-only" alt="Shapes painted with a fill, a linear and a radial gradient, a dashed stroke, a stroke inside the shape and a feather" width="640">
</p>

`rect` adds `cornerRadius`, the per-corner `topLeftRadius`, `topRightRadius`,
`bottomLeftRadius` and `bottomRightRadius`, and `cornerSize` for elliptical
corners with a horizontal and a vertical radius (`cornerSize: size (8, 4)`).

`text` adds `font`, `letterSpacing` and a `stroke` that outlines the glyphs;
without `font` it uses the theme's default font. It is placed in one of two ways:

- fitted in `bounds` at the font height, aligned by `justification` (default
  `Justification.center`), so size it from the geometry with
  `font: defaultFont.withHeight (bounds.height * 0.3)`;
- starting from `anchor`, a point on its baseline, the way SVG places text.
  `textAnchor` (`TextAnchor.start` by default, `TextAnchor.middle` or `TextAnchor.end`) tells which part of the
  text is on the point.

```yui
let big: defaultFont.withHeight (20);

text { bounds: rect (4, 4, 150, 56); text: "fitted"; font: big; fill: palette.text; }
text { bounds: rect (180, 4, 150, 56).reduced (8); text: "justified"; justification: Justification.bottomRight; font: big; fill: palette.text; }
text { anchor: point (432, 40); textAnchor: TextAnchor.middle; letterSpacing: 3; text: "anchored"; font: big; fill: palette.text; }
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_text_light.jpg#gh-light-mode-only" alt="A text centered in its bounds, one justified to their bottom right, and one centered on an anchor point of its baseline" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_text_dark.jpg#gh-dark-mode-only" alt="A text centered in its bounds, one justified to their bottom right, and one centered on an anchor point of its baseline" width="640">
</p>

For either placement, `maxLength` limits the number of Unicode code points and
`maxWidth` limits the width of the widest line in drawing units, measured with
the label's font and `letterSpacing` before wrapping. Set `maxWidth` explicitly
to shorten a label instead of relying on its `bounds` to wrap it.

```yui
text { bounds: bounds; text: "Recording session"; maxLength: 10; ellipsis: TextEllipsis.end; }
text { anchor: point (12, 40); text: "Recording session.wav"; maxWidth: 120; ellipsis: TextEllipsis.middle; }
```

`ellipsis` marks what was removed: `TextEllipsis.start` keeps the ending, `TextEllipsis.middle` keeps
both ends, and `TextEllipsis.end` keeps the beginning. The default, `TextEllipsis.none`, keeps the
beginning without a marker. Text that fits stays unchanged. Both limits include
the `…` and round down. A nonpositive limit or a marker that cannot fit leaves
the label empty. A code-point limit can split a combined character or emoji.

A font also tells where a text placed from an anchor lands, and gives its
glyphs as a path. `font.textBounds (text, anchor)` is the box of the text, to
size something to it, and `font.textOutline (text, anchor)` its glyphs, to
fill as any `path` is, with a gradient or a pattern. Both take the `textAnchor`
and the `letterSpacing` after the anchor. A `text` inside a `clipPath` clips to
its glyphs:

```yui
let sunset: linearGradient (#ff8800, point (0, 0), palette.accent, point (1, 0));
path { data: big.textOutline ("gradient", point (79, 42), TextAnchor.middle); fillGradient: sunset.mappedTo (objectBounds); }

let tag: small.textBounds ("sized to its text", point (255, 38), TextAnchor.middle);
rect { bounds: tag.enlarged (10, 4); cornerRadius: 12; fill: palette.accent.withAlpha (0.2); stroke: palette.accent; }
text { anchor: point (255, 38); textAnchor: TextAnchor.middle; text: "sized to its text"; font: small; fill: palette.text; }

clip {
    clipPath { text { anchor: point (432, 42); textAnchor: TextAnchor.middle; text: "clipped"; font: big; } }
    rect { bounds: rect (356, 4, 152, 56); fillPattern: Stripes; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_text-outlines_light.jpg#gh-light-mode-only" alt="A text filled with a gradient, a rounded box sized to the text it holds, and stripes cut to the letters of a text" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_text-outlines_dark.jpg#gh-dark-mode-only" alt="A text filled with a gradient, a rounded box sized to the text it holds, and stripes cut to the letters of a text" width="640">
</p>

Both are computed again only when the font, the text or what places it changes.

## Named colors

`colors.<name>` is one of the `Colors` constants, spelled as in C++
(`colors.transparentBlack`, `colors.aliceblue`). It is a constant folded when
the drawing compiles, methods included:

```yui
rect { bounds: bounds; fill: colors.transparentBlack; stroke: colors.tomato.withAlpha (0.6); }
```

## Palette colors

`palette.<role>` reads a role of the palette the component is drawn with: the
closest one set with `Component::setPalette()` on the component or a parent,
or else the theme palette (see [Palettes](../component-styling.md#palettes)).
The roles are `background`, `surface`, `surfaceRaised`, `outline`, `text`,
`textMuted`, `accent` and `onAccent`, and `palette.dark` is true for a dark
palette.

```yui
let muted: palette.textMuted;
circle { center: bounds.center; radius: 4; fill: enabled ? palette.accent : muted; }
rect { bounds: bounds; stroke: palette.outline.withAlpha (palette.dark ? 0.6 : 0.3); }
```

`palette.<name>` reads a custom color the palette declares (see
[Palettes](styles.md#palettes)), transparent when it doesn't:

```yui
rect { bounds: bounds; fillGradient: linearGradient (palette.wood, point (0, 0), palette.wood.darker (0.04), point (0, bounds.height)); }
```

Palette colors follow palette switches and component palettes on the next
paint. Prefer the component's own color properties (`thumbColor`, ...) where
one exists: they come from the same palette through the theme, but can still be
overridden per component.

## Scopes

| Element  | Properties                         | Children | Effect                                                   |
|----------|------------------------------------|----------|----------------------------------------------------------|
| `let`    | `name`, `value`                    | no       | Names a value for the elements that follow it.           |
| `layer`  | `opacity`, `blend`, `clip`, `clipPath`, `mask`, `maskMode`, `visible` (optional) | yes (+ `mask`, `filter`) | Composites its children into a transparency layer with optional blend mode, clip and masks, or draws them through a [filter](#filters). |
| `mask`   | `mode` (`LayerMaskMode.alpha`, `LayerMaskMode.invertedAlpha`, `LayerMaskMode.luminance`, `LayerMaskMode.invertedLuminance`), `visible` (optional) | yes | Draws a mask applied to the enclosing `layer`. |
| `clip`   | `bounds`/`rect`, `path`/`clipPath`, `visible` (optional) | yes | Clips its children to a rectangle and/or path. |
| `group`  | `transform`, `opacity`, `blend`, `color`, `visible` and [paint](#paint-set-by-groups) (optional) | yes | Applies a transform, an opacity, a blend mode and a paint to all its children. |
| `viewport` | `bounds`, `viewBox`, `fitting`, `justification`, `visible` (optional) | yes | Draws its children in a [view box](#view-boxes-and-viewports) mapped into `bounds`, clipped to them. |
| `drawing`, `use` | see [Reusing drawings](#reusing-drawings) | yes, no | Defines a drawing inside another, and paints a drawing, or a [shader](#painting-a-shader), by name. |
| `pattern`, `marker` | see [Patterns and markers](#patterns-and-markers) | yes | Define a tile to paint shapes with, and a shape drawn at the vertices of others. |
| `clipPath` | none                             | shapes   | Inside a `clip` or a `layer`: the shapes to [clip to](#clipping-to-shapes). |
| `repeat` | `name`, `from`, `to`               | yes      | Draws what it holds once per integer in `from .. to - 1`. |

- A `let` is visible to the elements after it in the same scope and in nested
  scopes, never before it or outside its scope. It can shadow a component
  property or a `let` of an outer scope, but not another `let` of its own scope.
  Names start with a letter and contain letters, digits and `_`; names starting
  with `_` are reserved.
- `layer` composites its children as one image so overlapping children don't
  show through each other, supports `blend` modes (`BlendMode.multiply`, `BlendMode.screen`, ...),
  and accepts a `mask` path/rect property and/or child `mask { ... }` blocks.
  Children without their own paint inherit the solid fill and stroke of the
  caller, gradients are not inherited.
- `group` fades and blends its children one by one: overlapping children show
  through each other at an `opacity` below 1. Use a `layer` to fade them as one image.
- `repeat` exposes the current index as an integer `let` named by `name`. Integer
  division truncates, so write `i / 10.0` for a fraction. Its iteration count is
  capped at `4096`: a constant range above `4096` fails to compile, and one
  that is only known when painting runs its first `4096` turns, without a
  diagnostic.
- A `repeat` holding only shapes and `let`s runs each shape for every index
  before the next shape, as the rows of one program, which keeps long repeats
  cheap. One holding anything else (a `group`, a `layer`, a `clip`, a
  `viewport`, a `use`, another `repeat`, or the definition of a `drawing`, a
  `pattern` or a `marker`), or a shape drawn with markers, is drawn turn after
  turn instead: everything it holds for the first index, then for the second. The turns of repeats inside
  one another count together towards the `4096`. Only a `use` painting a shader
  can't be inside a `repeat`, however deep:

  ```yui
  repeat i in 0 .. 12 {
      group {
          transform: transform.rotation (rad (i * 30), bounds.center.x, bounds.center.y);
          use Led { bounds: rect (bounds.center.x - 7, 8, 14, 14); on: i < lit; }
      }
  }
  ```
- What is defined inside a `repeat` is defined for each turn, and reads its
  index: a `pattern` whose tile follows `i`, a `marker`, a `drawing`. It is
  only visible to what the turn holds after it.
- A `layer` with a [filter](#filters) and the tile of a `pattern` are kept as
  pictures. Inside a `repeat` there is one picture for each turn drawing
  something else, and one for all the turns drawing the same, as lamps that
  only a `transform` around them moves. Many turns that differ take the
  memory of as many layers: a glow that many is cheaper as the `feather` of
  a shape.
- In `.yui` documents, drawings can also read registered `BindingProvider` models
  directly (such as `params.cutoff`) in addition to component properties and
  `palette.<role>`.
- Every element accepts an optional `id`, used in error messages.

A `group` and a `layer` both fade what they hold, but not alike. A `mask` fades
a layer by what it draws, and a `clip` cuts what it holds:

```yui
drawing Pair {
    viewBox: rect (0, 0, 100, 60);
    circle { center: point (34, 30); radius: 26; fill: palette.accent; }
    circle { center: point (66, 30); radius: 26; fill: palette.text; }
}

group { opacity: 0.5; use Pair { bounds: rect (14, 2, 100, 60); } }      // each circle fades: the overlap shows
layer { opacity: 0.5; use Pair { bounds: rect (142, 2, 100, 60); } }     // faded as one picture

layer {
    mask { rect { bounds: rect (270, 2, 100, 60); fillGradient: linearGradient (#ffffff, point (270, 0), #ffffff00, point (370, 0)); } }
    use Pair { bounds: rect (270, 2, 100, 60); }
}

clip { bounds: rect (420, 16, 56, 32); use Pair { bounds: rect (398, 2, 100, 60); } }
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_scopes_light.jpg#gh-light-mode-only" alt="Two overlapping circles faded by a group, faded by a layer, masked by a gradient and clipped to a rectangle" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_scopes_dark.jpg#gh-dark-mode-only" alt="Two overlapping circles faded by a group, faded by a layer, masked by a gradient and clipped to a rectangle" width="640">
</p>

The kinds of `repeat` side by side: the ticks of a scale are the rows of one
`line`, the lamps of the ring above are a `group` drawn turn after turn, and
the bars of a meter are each a `layer` glowing through its own filter:

```yui
repeat i in 0 .. 41 {
    line { from: point (4 + i * 5, bounds.height); to: point (4 + i * 5, bounds.height - (i % 5 == 0 ? 28 : 14));
           stroke: i < 26 ? palette.accent : palette.outline; strokeWidth: 2; cap: StrokeCap.round; }
}

repeat i in 0 .. 8 {
    let bar: rect (10 + i * 16, 14, 10, bounds.height - 28);

    rect { bounds: bar; cornerRadius: 3; fill: palette.outline; }

    layer {
        visible: i < lit;
        filter { bounds: bar.enlarged (9); blur { deviation: 3; result: halo; } composite { in: source; in2: halo; } }
        rect { bounds: bar; cornerRadius: 3; fill: hsl (0.38 - i * 0.05, 0.8, 0.55); }
    }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_repeat_light.jpg#gh-light-mode-only" alt="A scale of ticks drawn by a repeat of lines, a ring of lamps drawn by a repeat of groups, and a meter of bars each glowing through the filter of its layer" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_repeat_dark.jpg#gh-dark-mode-only" alt="A scale of ticks drawn by a repeat of lines, a ring of lamps drawn by a repeat of groups, and a meter of bars each glowing through the filter of its layer" width="640">
</p>

## View boxes and viewports

A drawing normally works in the pixels of its component. With a `viewBox` it
works in coordinates of its own instead, mapped into the bounds of the
component, like the `viewBox` and `preserveAspectRatio` of an SVG:

```yui
drawing Icon {
    viewBox: rect (0, 0, 24, 24);           // inside the drawing, `bounds` is this rectangle
    fitting: ContentFit.scaleToFit;                    // the default, see the fittings of `image`
    justification: Justification.center;                  // the default

    circle { center: bounds.center; radius: 10; fill: palette.accent; }

    viewport {
        bounds: rect (14, 14, 8, 8);
        viewBox: rect (0, 0, 100, 100);
        fitting: ContentFit.scaleToFill;
        rect { bounds: bounds; fill: palette.text; }
    }
}
```

The same drawing painting components of four sizes, the last one wider than
tall:

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_viewbox_light.jpg#gh-light-mode-only" alt="An icon drawn in a view box of 24, fitted and centered in components of four sizes" width="560">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_viewbox_dark.jpg#gh-dark-mode-only" alt="An icon drawn in a view box of 24, fitted and centered in components of four sizes" width="560">
</p>

- The drawing is not clipped to its `viewBox`: with `scaleToFill`, what falls
  outside the component is clipped by the component as usual.
- A `viewport` does the same for its children inside any rectangle, and clips
  them to it. Without a `viewBox`, their `bounds` is the rectangle moved to the
  origin. `bounds` defaults to the bounds around the viewport.
- A `let` declared outside keeps reading the bounds it was declared in.

## Paint set by groups

A `group` can set the paint of the shapes inside it, so they only say what they
do differently. The paint is inherited by the shapes written inside the group,
and by nested groups:

```yui
group {
    fill: palette.surface; stroke: palette.outline; strokeWidth: 2; color: palette.accent;

    rect { bounds: rect (2, 2, 20, 20); }                    // filled and stroked by the group
    circle { center: point (12, 12); radius: 5; fill: currentColor; stroke: none; }
    path { data: "M 2 12 L 22 12"; fill: none; }             // only stroked

    group { strokeWidth: 1; line { from: point (2, 2); to: point (22, 22); } }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_groups_light.jpg#gh-light-mode-only" alt="A square, a circle and two lines painted by the fill and the stroke of the group they are in" width="400">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_groups_dark.jpg#gh-dark-mode-only" alt="A square, a circle and two lines painted by the fill and the stroke of the group they are in" width="400">
</p>

- A group sets `fill`, `fillGradient`, `fillPattern`, `fillOpacity`, `stroke`,
  `strokeGradient`, `strokePattern`, `strokeOpacity`, `strokeWidth`,
  `strokeMiterLimit`, `dash`, `dashOffset`, `cap`, `join`, `feather`, `font`,
  `textAnchor`, `letterSpacing` and the three markers.
- A fill of any kind replaces the inherited fill of any kind, and the same goes
  for strokes. `fill: none`, `stroke: none` and `markerStart: none` remove them.
- A shape with an inherited fill and a stroke of its own is filled and stroked.
- `color` names a color for the group, read as `currentColor` by the paint of
  the group and of everything inside it. A shape can set its own.
- A paint can read `objectBounds`, the bounding box of the shape it paints, even
  when a group sets it: `fillGradient: sky.mappedTo (objectBounds)` stretches one
  gradient over every shape. It is not available to a `text` placed from an `anchor`.
- Text is only stroked by a `stroke` color, and markers are only inherited by
  `path` and `line` shapes that are not the rows of a `repeat`.

Nothing is inherited unless a group sets it, so drawings without paint on their
groups work as before.

## Reusing drawings

A `drawing` written inside another is a definition: it paints nothing until a
`use` paints it, as often as needed. It is the `<symbol>` and `<use>` of SVG:

```yui
drawing Toolbar {
    drawing Leaf {
        property tone: color = palette.accent;
        viewBox: rect (0, 0, 10, 10);
        path { data: "M 5 0 L 10 10 L 0 10 Z"; fill: tone; }
        circle { center: point (5, 7); radius: 1; }           // painted with the paint of the use
    }

    use Leaf { bounds: rect (2, 2, 8, 8); fill: palette.text; }
    use Leaf { bounds: rect (14, 2, 8, 8); tone: palette.outline; fill: none; stroke: palette.text; opacity: 0.5; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_use_light.jpg#gh-light-mode-only" alt="One drawing painted twice, with another color, paint and opacity the second time" width="400">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_use_dark.jpg#gh-dark-mode-only" alt="One drawing painted twice, with another color, paint and opacity the second time" width="400">
</p>

- `use` takes `bounds` (the bounds around it by default), `transform`,
  `opacity`, `blend`, `visible`, `color`, the [paint a group sets](#paint-set-by-groups)
  and the properties the drawing declares.
- Inside the drawing, `bounds` is the `bounds` of the `use`, or its `viewBox`
  mapped into them. The drawing is not clipped.
- The drawing sees the `let`s and the definitions visible where it is written,
  and the paint and the `currentColor` of where it is used.
- A property the `use` doesn't set has its default: it is not looked up on the
  component, and array properties can't be set.
- A definition is visible to the elements after it, in its scope and in nested
  ones. `use` also finds the other drawings of the document, or of the
  stylesheet, by name; from C++, `DrawingStyle::create` takes a function finding
  them. A drawing that ends up using itself fails to compile.

## Painting a shader

A `use` naming no drawing paints the [`shader`](shaders.md) of that name: a
picture a fragment shader makes, among the shapes of the drawing.

```yui
shader Rings {
    fragment: "fx/rings.frag";
    property count: number = 4;
    property tint: color = palette.accent;
}

drawing Sonar {
    property level: number = 0.5;

    rect { bounds: bounds; cornerRadius: 10; fill: palette.surface; }
    use Rings { bounds: bounds.reduced (8); count: 2 + level * 6; }
    circle { center: bounds.center; radius: 5; fill: palette.text; }
}
```

- The `use` takes `bounds` (the bounds around it by default), `transform`,
  `visible`, `opacity`, `blend`, `clip` and `clipPath`, as an `image` does, and
  the properties the shader declares, as expressions. It has no paint.
- The shader makes its picture alone: one that reads a picture runs in a
  [filter](#filters), or as the `effect:` of a component.
- The picture is drawn again only when one of its values or its size changes,
  unless the shader is given the time, which repaints the component at every
  frame.
- It can't be painted inside a `repeat`.

[Painted by a drawing](shaders.md#painted-by-a-drawing) has the fragment of
this example, what it looks like, and what a shader is given.

## Patterns and markers

A `pattern` is a tile, repeated to fill or stroke the shapes naming it with
`fillPattern` or `strokePattern`. A `marker` is drawn at the vertices of the
`path` and `line` shapes naming it with `markerStart`, `markerMid` or
`markerEnd`:

```yui
drawing Chart {
    pattern Dots {
        tile: rect (0, 0, 4, 4);                              // where a tile is, in the coordinates of the shape
        circle { center: bounds.center; radius: 1; fill: palette.accent; }
    }

    marker Arrow {
        size: size (6, 6); ref: point (3, 3); viewBox: rect (0, 0, 6, 6);
        path { data: "M 0 0 L 6 3 L 0 6 Z"; fill: palette.text; }
    }

    rect { bounds: bounds.reduced (4); fillPattern: Dots; }
    path { data: "M 4 20 L 12 8 L 20 14"; fill: none; stroke: palette.text; strokeWidth: 0.75; markerMid: Arrow; markerEnd: Arrow; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_patterns_light.jpg#gh-light-mode-only" alt="A rectangle filled with a pattern of dots, under a path with an arrow at its middle and end vertices" width="400">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_patterns_dark.jpg#gh-dark-mode-only" alt="A rectangle filled with a pattern of dots, under a path with an arrow at its middle and end vertices" width="400">
</p>

| `pattern`       | Meaning                                                              |
|-----------------|----------------------------------------------------------------------|
| `tile`          | Required: the rectangle of one tile. Inside the pattern, `bounds` is the tile moved to the origin. |
| `viewBox`, `fitting`, `justification` | Optional: the coordinates the tile is drawn in, mapped into it. |
| `transform`     | Optional: transforms the tiles in the shape.                         |

| `marker`        | Meaning                                                              |
|-----------------|----------------------------------------------------------------------|
| `size`          | The size of the marker, `size (3, 3)` by default.                    |
| `ref`           | The point of the marker placed on the vertex, `point (0, 0)` by default. |
| `viewBox`       | Optional: the coordinates the marker is drawn in, mapped into `size`. |
| `orient`        | `MarkerOrientation.auto` (the default) follows the direction of the path, `MarkerOrientation.autoStartReverse` also turns the marker at the start around, an angle in radians is fixed. |
| `units`         | `MarkerUnits.strokeWidth` (the default) scales the marker by the stroke width of the shape, `MarkerUnits.userSpace` doesn't. |

- Both are definitions, like nested drawings: visible to the elements after
  them, and painted with the paint of where they are written.
- A tile is drawn once into an image and repeated. It is drawn again when
  something its elements read changes: a property, a palette color or a state of
  the component, its bounds, the font. It is drawn again on every paint when it
  holds a `part` or a shader given the time, when its elements read an array,
  and when they read the component next to an `image`, an `svg` read from a
  file or a shape with markers. Its content is clipped to the tile.
- `markerStart` is drawn at the first vertex of every sub-path, `markerEnd` at
  the last one unless the sub-path is closed, `markerMid` at the others. The
  shapes of a `repeat` are drawn with theirs, each turn its own.

## Clipping to shapes

A `clip`, or a `layer`, clips to the shapes of the `clipPath` blocks inside it,
which are not painted. It is the `<clipPath>` of SVG:

```yui
clip {
    clipPath {
        circle { center: point (12, 12); radius: 7; }
        ellipse { bounds: rect (1, 9, 22, 6); transform: transform.rotation (-30deg, 12, 12); }
    }

    rect { bounds: bounds; fill: palette.accent; }            // clipped to the circle and the ellipse together
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_clip_light.jpg#gh-light-mode-only" alt="A rectangle clipped to a circle and a turned ellipse together" width="400">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_clip_dark.jpg#gh-dark-mode-only" alt="A rectangle clipped to a circle and a turned ellipse together" width="400">
</p>

The outlines of the shapes of a `clipPath` are added up, and several `clipPath`
blocks intersect. A `clipPath` holds shapes, `let`s and `repeat`s. A `text` is a
shape there: what the clip holds shows through its glyphs.

## Filters

A `layer` holding a `filter` block is drawn through it: its elements are painted
into a picture covering the `bounds` of the filter, the primitives of the filter
run on that picture one after the other, and the result of the last one is
painted with the `opacity`, the `blend` and the clips of the layer. It is the
`<filter>` of SVG:

```yui
layer {
    filter {
        bounds: rect (0, 0, 24, 24);                           // what is filtered: the bounds around it when omitted

        blur { in: sourceAlpha; deviation: 2 * amount; result: shadow; }
        offset { in: shadow; offset: point (1, 2); result: shadow; }
        composite { in: source; in2: shadow; }                 // the layer over its blurred, moved alpha
    }

    circle { center: point (12, 12); radius: 6; fill: palette.accent; }
}
```

| Primitive      | Properties                                           | What it makes                                             |
|----------------|------------------------------------------------------|-----------------------------------------------------------|
| `blur`         | `deviation`                                          | Its input blurred, by a standard deviation.               |
| `offset`       | `offset` (point)                                     | Its input moved.                                          |
| `flood`        | `color`                                              | A fill of a color.                                        |
| `colorMatrix`  | `saturate`, `hueRotate`, `luminanceToAlpha`, `matrix` | Its input with other colors: less or more saturated (1 leaves them), hues turned by an angle, black with the luminance as alpha, or a text of the 20 numbers of a matrix. |
| `composite`    | `in2`, `operator`, `k1` ... `k4`                     | `in` combined with `in2`: `CompositeOperator.over` (default), `CompositeOperator.in`, `CompositeOperator.out`, `CompositeOperator.atop`, `CompositeOperator.xor`, `CompositeOperator.lighter`, or `CompositeOperator.arithmetic` (`k1 * in * in2 + k2 * in + k3 * in2 + k4`). |
| `blend`        | `in2`, `mode`                                        | `in` blended over `in2` (`BlendMode.multiply`, `BlendMode.screen`, ...). |
| `morphology`   | `radius`, `dilate`                                   | Its input thinned by a radius, or fattened with `dilate: true`. |
| `lighting`     | `scale`, `constant`, `specular`, `exponent`, `color`, `azimuth`, `elevation`, `position`, `height` | The alpha of its input lit as a surface `scale` high: matte, or its highlights with `specular: true`. The light is far away along `azimuth` and `elevation`, or at a `position` and a `height`. |
| `displacement` | `in2`, `scale`, `xChannel`, `yChannel`               | Its input with every pixel moved by up to `scale`, following a channel of `in2`. Both axes accept `ColorChannel.red`, `ColorChannel.green`, `ColorChannel.blue` or `ColorChannel.alpha`. |
| `dropShadow`   | `offset` (point), `deviation`, `color`               | Its input over its shadow.                                |
| `use Name`     | `in2` for a shader reading two pictures, and the properties the shader declares | What a [`shader`](shaders.md#in-a-filter) makes of its input, of two inputs, or alone. |

- Every primitive accepts `in` and `result`. A primitive reads the result of
  the one before it, the first one reading the layer, unless `in` (and `in2`)
  name `source` (the layer), `sourceAlpha` (the layer as black with its alpha)
  or the `result` of an earlier primitive.
- `deviation`, `radius`, `offset`, `scale`, `position`, `height`, the angles in
  radians, the colors and the `mode` are expressions, so a filter follows the
  properties of the component. `in`, `in2`, `result`, `operator`, `dilate`,
  `specular`, `luminanceToAlpha`, `matrix`, `xChannel` and `yChannel` are fixed.
- Lengths are in the coordinates of the layer. What a primitive puts outside
  the `bounds` of the filter is lost, so leave room for blurs and shadows.
- `linearColors: true` on the `filter` runs it on linear colors, as SVG does by
  default, instead of the sRGB colors drawings are made of.
- The picture is kept from one paint to the next, and drawn again when
  something the elements of the layer read changes: a property, a palette color
  or a state of the component, its `bounds`, the font. It is drawn again on
  every paint when the layer holds a `part` or a shader given the time, when its
  elements read an array, whose numbers can change where they are, and when they
  read the component next to an `image`, an `svg` read from a file or a shape
  with markers. The filter only runs again when the picture or one of its values
  changes. It needs a GPU: without one the layer is drawn as it is.
- A layer whose picture never changes, with a filter made of plain values, only
  keeps what the filter made of it. Any other keeps its picture too, so that a
  filter that animates does not have it drawn again.
- A layer with a `filter` can't have a `mask`: put it inside the masked layer.
- A `use` in a filter names a shader, never a drawing. Its properties are
  expressions, its `resolution` and `scale` are in pixels of the screen, and it
  is given no `time`. With `linearColors: true` it reads and writes linear
  pictures, and converts its `color` properties itself.

Some of them on the same star, the last one lighting a blurred copy of its
alpha to raise its edges:

```yui
layer { filter { blur { deviation: 3; } } use Mark { bounds: rect (107, 4, 56, 56); } }
layer { filter { dropShadow { offset: point (3, 4); deviation: 2; color: #000000a0; } } use Mark { bounds: rect (192, 4, 56, 56); } }
layer { filter { colorMatrix { hueRotate: 120deg; } } use Mark { bounds: rect (277, 4, 56, 56); } }
layer { filter { morphology { radius: 2; dilate: true; } } use Mark { bounds: rect (362, 4, 56, 56); } }

layer {
    filter {
        blur { in: sourceAlpha; deviation: 2; }
        lighting { scale: 6; specular: true; exponent: 30; azimuth: 225deg; elevation: 50deg; result: light; }
        composite { in: light; in2: source; operator: CompositeOperator.atop; }
    }

    use Mark { bounds: rect (447, 4, 56, 56); }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_filters_light.jpg#gh-light-mode-only" alt="A star drawn as it is, then through a blur, a drop shadow, a color matrix, a morphology and a lighting filter" width="640">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_filters_dark.jpg#gh-dark-mode-only" alt="A star drawn as it is, then through a blur, a drop shadow, a color matrix, a morphology and a lighting filter" width="640">
</p>

## Importing an SVG

`YuiSvgImporter` writes an SVG as a drawing made of the elements above, so its
shapes can then be bound to the component, animated or edited:

```cpp
const auto imported = YuiSvgImporter::importSvg (File ("logo.svg"));

if (imported.wasOk())
{
    file.replaceWithText (imported.toText());                    // drawing Imported { ... }
    auto style = DrawingStyle::create (component, imported.drawing);
}
```

```yui
drawing Imported {
    viewBox: rect (0, 0, 24, 24);

    let skyGradient: linearGradient (#4488ff, point (0, 0), #ffffff, point (0, 1));

    group {
        fill: #000000;                                           // SVG shapes are black unless they say otherwise

        rect { bounds: rect (2, 2, 20, 20); cornerSize: size (4, 2); fillGradient: skyGradient.mappedTo (objectBounds); }
        path { data: "M 2 12 L 22 12"; fill: none; stroke: #ff0000; strokeWidth: 1; }
    }
}
```

To extract a group, parse once with `SVGParser::parse`, list the groups
with `YuiSvgImporter::getGroups (*document, "Panel")` and pass the selected
key to `YuiSvgImporter::importGroup (*document, key, options)`. This keeps
ancestor transforms and paints, and includes the resources used by the group.
The [VS Code extension and command line tool](tooling.md#importing-an-svg)
can also wrap each extracted drawing in a reusable component.

Embedded raster images become shared string values used by `image` elements,
including images referenced through SVG patterns. To extract files instead,
set `Options::imageSource` to a function that saves the data URI and returns
its document-relative path. Return an empty string to leave an image embedded.

The drawing paints what a `Drawable` paints for the same SVG, see the
[supported SVG features](../../graphics/svg.md#supported-svg-features). The
`warnings` of the result list what it paints differently, mainly:

- a pattern is clipped to its tile and covers its shape, while `Drawable` lets
  the content of a tile overflow and, with a `patternTransform`, may leave part
  of the shape empty;
- text is written with `defaultFont` unless `Options::fontExpression` returns
  the font to use for a family, a size, a weight and a style;
- a filter blurs and thins evenly: the largest of the two lengths SVG can give
  along x and y is used;
- an image that isn't a file or a `data:` source, such as one on the network,
  has to be given to the drawing with an
  [image resolver](#using-a-drawing-from-c).

An element with a `filter` becomes a `layer` drawn through a [filter](#filters)
whose `bounds` are the region SVG gives it around that element. A filter ending
by blending with `BackgroundImage` sets the `blend` of the group instead.

The values are written as they are in the SVG. With `Options::colorProperties`
every color becomes a [property](#properties) instead, named `color1`, `color2`
and so on, that the component sets with `setProperty` or a stylesheet assigns:

```yui
drawing Imported {
    viewBox: rect (0, 0, 24, 24);

    property color1: color = #000000;
    property color2: color = #ff0000;

    group {
        fill: color1;

        path { data: "M 2 12 L 22 12"; fill: none; stroke: color2; strokeWidth: 1; }
    }
}
```

Anything else is parameterized by hand: declare a property and read it where a
value was written, for example `strokeWidth: 1 + 3 * amount`. The `Svg`
graphics example does both live: drop an SVG on it, edit the drawing, and every
property it declares gets a control.

To show an SVG as it is, without editing it, the `svg` element is simpler.

## Properties

A drawing can declare properties: inputs its users set to tune it without
editing it. They go at the top of the drawing and are visible to every element,
like a `let` of the root scope:

```yui
drawing Knob {
    property bezelSize: number = 0.8;
    property ring: color = palette.accent;
    property ticks: integer = 11;
    property showTicks: boolean = true;

    let r: min (bounds.width, bounds.height) * 0.5;

    circle { center: bounds.center; radius: r; fill: ring; }
    circle { center: bounds.center; radius: r * bezelSize; fill: palette.surfaceRaised; }

    repeat i in 0 .. ticks {
        circle { center: polar (bounds.center, r * bezelSize * 0.82, lerp (135deg, 405deg, i / (ticks - 1.0)));
                 radius: 1.5; fill: palette.textMuted; visible: showTicks; }
    }

    line { from: bounds.center; to: polar (bounds.center, r * bezelSize * 0.62, lerp (135deg, 405deg, normalized));
           stroke: palette.text; strokeWidth: 4; cap: StrokeCap.round; }
}
```

- The type is `number`, `integer`, `boolean`, `string`, `color`, `point`,
  `rectangle`, `transform`, `font` or an array of scalar types (`number[]`, ...).
- The default is optional and is an expression, so it can read the component,
  the palette, `bounds` and the properties declared before it. It must have the
  property's type; a `number` accepts any number. Without a default a property
  is `0`, `false`, empty or transparent. An array property can't have a default,
  it is empty until the component provides one.
- Every paint reads the property by name from the component the drawing is
  installed on, like `Component::findProperty`: a value set on the component, a
  value a stylesheet computed for it, or one of these on a parent. The default
  is used when none is found.

An array property is read with `lanes[i]` and `len (lanes)`, so a drawing can
paint a list whose length the component decides:

```yui
drawing Lanes {
    property lanes: number[];

    repeat i in 0 .. len (lanes) {
        line { from: point (0, lanes[i] * bounds.height); to: point (bounds.width, lanes[i] * bounds.height); }
    }
}
```

So a stylesheet sets them like any other property, typed by the drawing, and
can vary them per class, id or state:

```yui
style {
    .knob         { drawing: Knob; }
    .knob:pressed { bezelSize: 0.84; }
    .plain        { bezelSize: 0.92; showTicks: false; }
    #drive        { ring: palette.text; ticks: 5; }
}

Row {
    Slider { class: knob; value: 0.2; }
    Slider { class: "knob plain"; value: 0.5; }
    Slider { id: drive; class: knob; value: 0.8; }
}
```

<p align="center">
  <img class="light-only rounded" src="../../_static/images/ui/yui/drawing_properties_light.jpg#gh-light-mode-only" alt="Three sliders painted by one drawing, whose bezel, ring color and ticks are set by style rules" width="560">
  <img class="dark-only rounded" src="../../_static/images/ui/yui/drawing_properties_dark.jpg#gh-dark-mode-only" alt="Three sliders painted by one drawing, whose bezel, ring color and ticks are set by style rules" width="560">
</p>

From C++, set them on the component with `setProperty ("bezelSize", 0.7)`, and
list them with `DrawingStyle::getProperties()`.

## Data series

A level meter, a spectrum or a curve is many numbers, drawn as one line. A
`vertex` is one point of that line: a `repeat` gives the others, and its turns
are joined in order.

```yui
drawing Spectrum {
    rect { bounds: bounds; cornerRadius: 6; fill: palette.surface; }

    repeat i in 0 .. bounds.width {
        let x: bounds.x + i;

        vertex { at: point (x, bounds.bottom - sample (levels, i / bounds.width) * bounds.height);
                 base: point (x, bounds.bottom); smooth: 0.5;
                 fill: palette.accent.withAlpha (0.25); stroke: palette.accent; strokeWidth: 1.5; }
    }
}

style {
    SpectrumAnalyzer { drawing: Spectrum; }
}
```

| Property | Meaning |
| --- | --- |
| `at` | The point of this turn. |
| `series` | Which line it belongs to, `0` by default: vertices of several series in one `repeat` make as many lines. |
| `base` | Where the line comes back to under this point. With it the fill takes the area between the points and their bases, and the stroke only the line through the points. |
| `smooth` | `0` joins the points with straight lines, the default. Up to `1` it curves the line through them. |
| paint | As any shape. The first turn of a series gives the whole line its paint and its smoothing. |

- A `base` on one level closes the area under a curve. The points of another
  curve as bases make the band between both, such as a range from a minimum
  to a maximum.
- Without a paint the line is stroked with the current color. It is filled
  only when it is given a `fill`.
- A `vertex` is a shape: it takes the paint of the groups around it, and a
  `clipPath` clips to the area of a series. It has no `objectBounds`, as it is
  one point of what has them.
- Each `vertex` element draws lines of its own. Two elements in one `repeat`
  are never joined, whatever their `series`, so a line has a `base` under
  every one of its points or under none.

**Where the numbers come from.** A component that keeps numbers to show
declares them as a *series*, an array property a drawing reads where the
component keeps it: nothing is copied or converted, however many numbers there
are and however often the drawing is painted. `levels` above is one, the 512
levels a `SpectrumAnalyzer` shows. [Widgets in drawings](widgets.md) lists the
series of every widget, and `yup_yui_tool schema` marks them with
`"series": true`. Any other array works the same way and is converted once
for each paint: a `number[]` property of the drawing, or a value of a model.

**As many points as there is room for.** A line has no use for more points
than the pixels it is drawn across. One made of straight lines, whose points
never go back along x, is drawn with what each column of pixels shows of it:
the first, the lowest, the highest and the last of the points sharing the
column, which looks the same and is faster to draw. Its points are still all
evaluated though, a line with a `smooth` above 0, a `dash` or a `transform`
of its own keeps every one of them, and a `repeat` runs 4096 turns at most.
So the turns follow the width, as above, and each reads the series where it
stands:

| Function | Reads |
| --- | --- |
| `sample (levels, t)` | The value at `t`, from 0 at the first number to 1 at the last, interpolated between the two around it. |
| `max (levels, from, to)`, `min (levels, from, to)` | The extreme of the numbers from the index `from` up to `to`, which is left out. A range narrower than one number still reads the one it starts at. |
| `levels[i]`, `len (levels)` | One number, and how many there are. |

`sample` suits what is already smooth. `max` over the numbers each pixel
stands for keeps the peaks a long series would lose:

```yui
repeat i in 0 .. bounds.width {
    let from: int (i * len (levels) / bounds.width);
    let to: int ((i + 1) * len (levels) / bounds.width);

    vertex { at: point (bounds.x + i, bounds.bottom - max (levels, from, to) * bounds.height); stroke: palette.accent; }
}
```

A series can also be the input of a [shader](shaders.md#series), which reads
it for every pixel instead of every point.

## Parts of a widget

Some of what a widget shows can't be told as shapes: the text it laid out, its
caret and its selection, the icon it was given. A widget declares each as a
*part*, the theme paints it, and a drawing places it among its shapes with a
`part` element named after it:

```yui
drawing Field {
    rect { bounds: bounds.reduced (1); cornerRadius: 6; fill: palette.surface;
           stroke: focused ? palette.accent : palette.outline; strokeWidth: focused ? 2 : 1; }

    part selection { fill: palette.accent.withAlpha (0.35); }
    part text { fill: palette.text; }
    part caret { fill: palette.accent; }
}

style {
    TextEditor { drawing: Field; }
}
```

The drawing decides what is painted around the parts, in which order, and
with which paint. The widget still lays the text out, edits it and answers the
pointer, so the editor above works as any other.

| Property | Meaning |
| --- | --- |
| name | The part, written after `part`. One the type of the component doesn't declare is an error telling the ones it has. |
| `fill`, `stroke`, `strokeWidth` | The paint the part uses: a text is filled with `fill`, a text outline is stroked with `stroke`. A part with colors of its own, as an image, ignores them. |
| `bounds` | Where the part goes, for one that fits any area: an icon, an image. Without it the part is where the widget puts it. |
| `opacity`, `blend`, `tint`, `transform`, `clip`, `clipPath`, `visible` | As for an `image`. |

- A part the widget lays out itself, as a text, its caret and its selection,
  can't be given `bounds`: what the pointer hits has to be where it is
  painted. A `transform` moves it when only its look matters. The widget tells
  where such a part is as a property, as `textBounds`, for the shapes drawn
  around it.
- A `repeat` holding a `part` paints it turn after turn.
- A part takes its paint from its own `fill` and `stroke`: the paint a `group`
  sets is for the shapes of the group.
- [Widgets in drawings](widgets.md) lists the parts of every widget, and
  `yup_yui_tool schema` lists them under `parts`.

A component of your own declares its parts and its series with its type, and
tells the theme how to paint the parts, see
[Component styling](../component-styling.md#series-and-parts).

## Errors

`DrawingStyle::create` fails with a message that starts with the path of the
offending element and property:

```text
Knob/layer[0]/arc#value.to: Unknown symbol 'avv'
drawing/circle[0]: missing the required property 'radius'
Screen/repeat[0]/use[0]: the shader 'Rings' can't be painted inside a repeat
Screen/use[0]: the shader 'Crt' reads a picture, run it in the 'filter' of a layer or as an 'effect:'
drawing/vertex[0]: a 'vertex' is one point of a line, it can only be among the shapes of a 'repeat' giving the others
Field/part[1]: the component has no part 'icon', it has selection, text, caret
```

Elements are numbered by type within their parent, or named by their `id`. The
root is named by its `name` property, or `drawing`. Passing an optional
`DataTreeDiagnostic*` to `DrawingStyle::create` also populates the offending child
`DataTree` element and property `Identifier`, so `YuiDocument`, `YuiBuilder` and
`StyleContext` resolve errors to the exact child line and column through the
parser's `DataTreeSourceMap`.

## Using a drawing from C++

`YuiParser::parse` turns `.yui` text into the drawing document, and
`DrawingStyle::create` takes the `drawing` tree inside it:

```cpp
const auto result = YuiParser::parse (text);
if (! result.wasOk())
    DBG (result.diagnostics.front().toString());

auto drawing = result.document.getChildWithName ("drawing");

auto style = DrawingStyle::create (slider, drawing);
if (style.wasOk())
    slider.setStyle (style.getReference());
else
    DBG (style.getErrorMessage());
```

Because `DrawingStyle` is a `ComponentStyle`, you can also invoke `paint`
directly when painting by hand:

```cpp
if (style.wasOk())
    style.getReference()->paint (g, theme, slider);
```

An `image` loads the file its `source` names, or a `data:` source. To take
images from anywhere else, give the drawing a resolver: it is asked first, once
for each source, and returning nothing leaves the source to be loaded as usual.

```cpp
style.getReference()->setImageResolver ([this] (const String& source) -> std::optional<Image>
{
    if (const auto found = downloadedImages.find (source); found != downloadedImages.end())
        return found->second;

    return std::nullopt;
});
```

A drawing that paints or runs shaders is given them by a resolver, the last
argument of `DrawingStyle::create`. It returns the `shader` block of a name
and the shader compiled from its file, and is asked while the style is
created, never while it paints:

```cpp
auto shader = GpuImageShader::createFromData (data, size);    // a .ysl bundle, or GLSL with the transpiler

auto style = DrawingStyle::create (component, drawing, nullptr, nullptr, nullptr,
                                   [&] (const String& name) -> DrawingStyle::Shader
{
    if (name != "Rings" || shader.failed())
        return {};

    return { ringsBlock, shader.getValue() };    // the DataTree of `shader Rings { ... }`
});
```

A stylesheet does this by itself for the shaders of its document, which is the
usual way: see [Shaders](shaders.md).

A drawing is bound to the component it was created for, so install it on that
component only. Creating it for many components is cheap: components that give
the names the drawing reads the same types (several sliders drawn as knobs, for
example) share one compilation, and only keep their own evaluation state.

## Drawings in a stylesheet

A `.yui` document usually holds its drawings next to `palette` and `style`
blocks, and a stylesheet rule picks a drawing with `drawing: Name;`. The rule
also sets the properties the drawing reads, so the same drawing follows any
palette, state or class:

```yui
import "knob.yui";      // drawing VolumeKnob { ... }, reading trackColor and thumbColor

style {
    .knob { drawing: VolumeKnob; trackColor: palette.accent; thumbColor: palette.text; }
    .knob:hover { trackColor: palette.accent.darker (0.08); }
}

Component {
    Slider { id: volume; class: knob; sliderType: SliderType.rotaryVerticalDrag; width: parent.width; height: parent.height; }
}
```

See [Stylesheets](styles.md) for selectors, palettes, transitions and
shadows, and [Complete UIs in `.yui`](documents.md) for loading such a
document with `YuiDocument`.

## Caching a drawing

A drawing is evaluated and painted every time the area of its component is
repainted, also when it is something else that changed there: a meter running
over a panel repaints the panel under it on every frame. `cached: true` keeps
what the component paints in a texture, and paints the drawing again only when
the component itself is repainted:

```yui
style {
    .panel { drawing: Faceplate; cached: true; }
}
```

`cached` is a property of every component, the `setCachedToTexture` of
[component caching](../component-caching.md), so an element can set it too
(`Component { class: panel; cached: true; }`). The texture holds what the
component paints, not its children.

- It pays for a drawing that seldom changes where other things change often: a
  panel behind meters and scopes, the knobs sitting still in an interface that
  is painted continuously. The more the drawing costs (gradients, feathers,
  clips, long `repeat`s), the more it saves.
- It costs for a drawing that changes often: every change paints the drawing
  into the texture, in a pass of its own, before the texture is drawn. A meter,
  or knobs that all move together, are slower cached. It also takes the memory
  of a texture the size of the component.
- The drawing is painted again when its component is repainted: when one of
  its properties or one of the states the drawing reads changes, when it is
  resized, when it or a parent is enabled or
  disabled or given a palette, and when a property the drawing reads from
  another component changes. It is also painted again when the application
  theme changes. A property the drawing only inherits from a parent does not
  repaint it: leave such a drawing uncached when that property changes while it
  is shown.
- What the drawing paints outside the bounds of the component is cut, and the
  texture is stretched when a `transform` scales the component up.

## Limitations

- A `repeat` can't hold a `use` painting a shader: the shader draws the
  repetition itself.
- A filtered `layer` and a `pattern` inside a `repeat` keep a picture for each
  turn drawing something else, so their memory grows with the turns.
- A drawing has no time of its own: what moves is a property of the component,
  as the `phase` of a `ProgressBar`, or a property a stylesheet animates with
  a transition. A shader painted by a `use` is given the time.
- A `part` is painted by the theme: a drawing chooses its paint and its
  place, not what it is made of.

## See also

- [The `.yui` language](language.md) - the syntax of every block.
- [Stylesheets](styles.md) - selecting drawings and setting their
  properties from rules.
- [Shaders](shaders.md) - the shaders a drawing paints and runs in its
  filters.
- [How YUI fits together](architecture.md) - how drawings share their
  compilation and where their values come from.
- [Reactive bindings](reactivity.md) - the same expressions keeping
  properties up to date.
