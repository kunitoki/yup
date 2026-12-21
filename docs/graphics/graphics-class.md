# The Graphics Class

`Graphics` is the high-level, immediate-mode 2D drawing interface. It renders
fills, strokes, paths, text, images, and GPU textures into a rendering surface
through the active [`GraphicsContext`](#the-graphicscontext). You rarely
construct one yourself - the most common way to obtain a `Graphics` is inside
[`Component::paint`](../ui/index.md).

```cpp
void MyComponent::paint (Graphics& g) override
{
    g.setFillColor (Colors::cornflowerblue);
    g.fillAll();
}
```

## The state model

`Graphics` is a stateful drawing context. Drawing calls use the *current* state:
fill color / gradient, stroke color / gradient, stroke type, blend mode,
opacity, transform, drawing area, and clip path. You set state, then draw.

```cpp
g.setFillColor (Colors::white);   // set state
g.fillRect (bounds);              // draw with current state
g.setStrokeColor (Colors::black); // change state
g.setStrokeWidth (2.0f);
g.strokeRect (bounds);            // draw with new state
```

### Saving and restoring state

Use `saveState()` to snapshot the full state and restore it automatically. It
returns a `SavedState` RAII guard: when it leaves scope (or you call
`restore()`), the previous state is reinstated. This is the safe way to apply a
temporary transform, clip, or color. Constructing `Graphics::SavedState saved (g);`
does the same thing. Restore nested guards in reverse order. Move assignment
restores the destination first, then transfers the pending restore.

```cpp
{
    auto saved = g.saveState();

    g.setTransform (AffineTransform::rotation (angle, cx, cy));
    g.setClipPath (clipBounds);
    g.setFillColor (Colors::red);
    g.fillPath (needle);
} // state restored here
```

## Colors, gradients, and strokes

Fills and strokes each have an independent color, gradient *or* image. Setting
one switches that channel to it.

```cpp
g.setFillColor (Colors::orange);              // solid fill
g.setFillColorGradient (myGradient);          // gradient fill

g.setStrokeColor (Colors::black);             // solid stroke
g.setStrokeWidth (3.0f);                      // convenience for stroke width
g.setStrokeType ({ 3.0f, StrokeJoin::Round, StrokeCap::Round });
g.setStrokeJoin (StrokeJoin::Bevel);
g.setStrokeCap (StrokeCap::Square);
g.setStrokeMiterLimit (4.0f);
g.setStrokePosition (StrokePosition::Inside); // inside, centered on, or outside the edge
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/graphics-class_stroke-position_light.jpg#gh-light-mode-only" alt="A stroke inside, centered on and outside the edge of a rectangle" width="560">
  <img class="dark-only rounded" src="../_static/images/graphics/graphics-class_stroke-position_dark.jpg#gh-dark-mode-only" alt="A stroke inside, centered on and outside the edge of a rectangle" width="560">
</p>

An image paint fills or strokes any shape or text with an image. The transform
maps image pixels to drawing coordinates, and `ImageSampling` chooses how the
image repeats (`Clamp`, `Repeat`, `Mirror` on each axis) and how it is filtered
(`Linear` or `Nearest` for pixel art):

```cpp
g.setFillImage (pattern,
                AffineTransform::scaling (0.5f),
                { ImageWrap::Repeat, ImageWrap::Repeat, ImageFilter::Linear });
g.fillRoundedRect (area, 8.0f);
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/graphics-class_image-paint_light.jpg#gh-light-mode-only" alt="An image used as a fill, clamped, repeated and mirrored" width="560">
  <img class="dark-only rounded" src="../_static/images/graphics/graphics-class_image-paint_dark.jpg#gh-dark-mode-only" alt="An image used as a fill, clamped, repeated and mirrored" width="560">
</p>

The image's GPU texture is made when the paint is set and kept by the image, so
reuse the same `Image` from frame to frame instead of a fresh copy.

### Animated and texture paints

`setFillTexture` / `setStrokeTexture` paint with a `GpuTexture` directly (for
example `GpuCanvas::asTexture()`), with no CPU-side copy. The transform maps
texture pixels like an image's.

For animated content, subclass `PaintSource`: it draws its content into an
offscreen canvas that is then sampled like an image. The content box spans
`(0, 0)` to `getContentSize()`, and the paint transform maps it like image
pixels.

```cpp
struct Waves : PaintSource
{
    Size<float> getContentSize() const override { return { 128.0f, 128.0f }; }

    void paintContent (Graphics& g) override
    {
        g.setFillColor (Colors::navy);
        g.fillAll();
        // ... draw the waves at phase
    }

    float phase = 0.0f;
};

// Called every frame, through a FrameAttachment
void advance (double elapsedSeconds)
{
    waves.phase += (float) elapsedSeconds;
    waves.markDirty();
    repaint();
}

void paint (Graphics& g) override
{
    g.setFillSource (waves, AffineTransform::scaling (0.5f), { ImageWrap::Repeat, ImageWrap::Repeat });
    g.fillRoundedRect (getLocalBounds().to<float>(), 12.0f);
}
```

- **Timing is up to you.** The content is drawn again only after `markDirty()`,
  and at most once per frame however many shapes use it. Call `markDirty()`
  between frames (in a `FrameAttachment` function, a timer or an event), not inside `paint`.
- **Resolution is automatic.** It follows the on-screen size when the paint is
  set: it grows at once and shrinks only after the source has been drawn smaller
  for a while. Changing the transform after setting the paint only affects
  sharpness.
- Inside `paintContent`, compose with `addTransform` rather than `setTransform`,
  which would drop the content scaling.
- A source used as a paint inside its own `paintContent` draws nothing.
- Call `releaseResources()` to free the offscreen canvas, and always before the
  `GraphicsContext` goes away. Without a GPU, or with an empty content size,
  the paint draws nothing.

### Filtered content

A `PaintSource` can also be drawn as a picture of its own, through a filter.
`setFilter` gives it a `FilterGraph`: a list of primitives like the ones of an
SVG `<filter>`, run on the GPU over the raster of the content. `drawSource`
draws the result in a rectangle, with the current opacity, blend mode and clip:

```cpp
FilterGraph glow;
glow.primitives.push_back ({ .type = FilterGraph::Type::blur, .result = "soft", .deviation = { 4.0f, 4.0f } });
glow.primitives.push_back ({ .type = FilterGraph::Type::composite, .in = FilterGraph::sourceGraphic, .in2 = "soft" });

badge.setFilter (glow);                                       // a PaintSource with a content box of 64 x 64

if (! g.drawSource (badge, { 10.0f, 10.0f, 64.0f, 64.0f }))
    paintBadge (g);                                           // no GPU: draw it without the filter
```

| Primitive      | What it makes                                                              |
|----------------|----------------------------------------------------------------------------|
| `blur`         | Its input blurred by `deviation`.                                          |
| `offset`       | Its input moved by `offset`.                                               |
| `flood`        | A fill of `color`.                                                         |
| `colorMatrix`  | Its input with the colors multiplied by `matrix` (see `saturationMatrix`, `hueRotationMatrix`, `luminanceToAlphaMatrix`). |
| `composite`    | `in` combined with `in2`: `over`, `in`, `out`, `atop`, `exclusiveOr`, `lighter` or `arithmetic`. |
| `blend`        | `in` blended over `in2` with a `BlendMode`.                                |
| `morphology`   | Its input thinned by `radius`, or fattened with `dilate`.                  |
| `merge`        | Its `inputs` stacked, the last one on top.                                 |
| `lighting`     | The alpha of its input lit as a height map, by a distant or a point light. |
| `displacement` | `in` with its pixels moved by the colors of `in2`.                         |
| `dropShadow`   | Its input over its blurred, moved and colored shadow.                      |

- A primitive reads the result of the one before it, unless `in` (and `in2`)
  name `FilterGraph::sourceGraphic`, `FilterGraph::sourceAlpha` or the `result`
  of an earlier primitive. The result of the last one is what is drawn.
- Lengths are in content units, and what a primitive moves out of the content
  box is lost: leave room around the content for blurs and shadows.
- The content is only drawn again after `markDirty()`, and the filter only runs
  again when the content or the filter changes.
- A source keeps two rasters: its content, and what the filter made of it. One
  whose content and filter are not meant to change can let go of the first with
  `setKeepsContent (false)`. It still paints the same, and draws its content in
  a new canvas if it is ever marked dirty. Keep the default for a filter that
  animates, which runs again on the content it kept.
- `Graphics::copyPaint` gives the Graphics of `paintContent` the fill and the
  stroke of the one being drawn in, for content that carries on with them.

`Drawable` paints the elements of an SVG having a `filter` this way.

See [Primitives](primitives.md#stroke-types) for the stroke types and
[gradients](primitives.md#colorgradient).

## Opacity, blending, and feather

```cpp
g.setOpacity (0.5f);                  // 0..1, applies to subsequent drawing
g.setTint (Colors::orange);           // multiplied into everything drawn after
g.setBlendMode (BlendMode::Multiply); // compositing mode
g.setFeather (2.0f);                  // soft edge falloff
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/graphics-class_modulation_light.jpg#gh-light-mode-only" alt="A shape and an image as drawn, with opacity, with a tint and with a feather" width="640">
  <img class="dark-only rounded" src="../_static/images/graphics/graphics-class_modulation_dark.jpg#gh-dark-mode-only" alt="A shape and an image as drawn, with opacity, with a tint and with a feather" width="640">
</p>

`BlendMode::Additive` adds the source to what is already drawn, for glows and
light effects. `setAdditiveAmount` scales it from 0 (like `SrcOver`) to 1 (fully
additive, the default). Opacity, tint, blend mode and additive amount apply to
fills, strokes, text and images alike, and are all scoped by `saveState()`.

Fills follow the path's fill rule (non-zero or even-odd), feathered ones included.
A feathered fill is drawn from the outline of its filled area
(`Path::createFillPolygon`), so its curves are flattened to line segments; the
feather hides this. The outline is rebuilt on every draw, unless the path filled
is itself an unmodified result of `createFillPolygon`: cache that for feathered
paths drawn every frame.

```cpp
// Once, or when the shape changes
shadowOutline = shape.createFillPolygon();

// In paint
g.setFeather (8.0f);
g.fillPath (shadowOutline);
```

## Transform, drawing area, and clip

- **Transform** - an `AffineTransform` applied to all subsequent geometry.
  `setTransform` replaces it; `addTransform` composes on top of the current one.
- **Drawing area** - the rectangle drawing is offset into and clipped against
  (`setDrawingArea` / `getDrawingArea`). `fillAll()` fills this area.
- **Clip path** - a rectangle or `Path` that constrains drawing
  (`setClipPath` / `getClipPath`). It is given in the current local coordinates,
  like any draw call, and is fixed when set: changing the transform or drawing
  area afterwards does not move it. Each clip intersects with the ones already in
  effect until the state is restored. `getClipPath()` returns the last clip in
  current local coordinates, or an empty path if the transform is singular.

```cpp
g.addTransform (AffineTransform::translation (10.0f, 10.0f));
g.setClipPath (contentBounds);
```

`setClipStroke` clips to the outline of a stroked path instead, for example to
reveal content along a line. The stroke's width scales with the transform, and
its position chooses the band: an inside stroke keeps only the part within the
path. Without a `StrokeType`, the current stroke settings are used, and
`getClipPath` returns the band that is kept.

```cpp
g.setClipStroke (outline, StrokeType (12.0f, StrokeJoin::Round).withPosition (StrokePosition::Inside));
g.drawImage (photo, bounds);
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/graphics-class_clip-stroke_light.jpg#gh-light-mode-only" alt="An image revealed along the stroke of a wave" width="400">
  <img class="dark-only rounded" src="../_static/images/graphics/graphics-class_clip-stroke_dark.jpg#gh-dark-mode-only" alt="An image revealed along the stroke of a wave" width="400">
</p>

## Drawing operations

### Fills and strokes

Every shape has a `fill*` (solid interior) and `stroke*` (outline) form. Stroke
width and style come from the current stroke state.

| Shape          | Fill                                        | Stroke                                        |
| -------------- | ------------------------------------------- | --------------------------------------------- |
| Whole area     | `fillAll()`                                 | -                                             |
| Line           | -                                           | `strokeLine (x1, y1, x2, y2)`                 |
| Rectangle      | `fillRect (r)`                              | `strokeRect (r)`                              |
| Rounded rect   | `fillRoundedRect (r, radius)`               | `strokeRoundedRect (r, radius)`               |
| Ellipse        | `fillEllipse (r)`                           | `strokeEllipse (r)`                           |
| Path           | `fillPath (path)`                           | `strokePath (path)`                           |

Rounded rectangles accept either a uniform radius or four per-corner radii
(top-left, top-right, bottom-left, bottom-right).

```cpp
g.setFillColor (Colors::darkslategray);
g.fillRoundedRect (bounds, 8.0f);

g.setStrokeColor (Colors::white);
g.setStrokeWidth (1.5f);
g.strokeRoundedRect (bounds, 8.0f);
```

### Text

Text is drawn *fitted* into a rectangle with a `Font` and `Justification`. Fonts
come from the `ApplicationTheme`, not constructed inline.

```cpp
auto font = ApplicationTheme::getGlobalTheme()->getDefaultFont();

g.setFillColor (Colors::white);
g.fillFittedText ("Hello YUP", font, textBounds, Justification::center);
```

`StyledText` overloads (`fillFittedText (const StyledText&, ...)`) draw
pre-laid-out attributed text. There are `strokeFittedText` variants for outlined
text.

### Images and GPU textures

```cpp
g.drawImageAt (image, { x, y });          // draw at a point, natural size
g.drawImage (image, targetRect);          // scale into a rectangle
g.drawFittedImage (image, area, Fitting::scaleToFit); // fit, crop or tile in an area
g.drawTexture (gpuTexture, targetRect);   // draw a GPU texture directly
```

`drawFittedImage` leaves the state unchanged for an empty image or area. For
valid inputs, use `saveState()` to scope the clip used for cropping or the fill
and feather used for tiling.

`drawTexture` composites a [`GpuTexture`](rhi/buffers-and-textures.md#gputexture)
straight from the RHI (e.g. `GpuCanvas::asTexture()`) without allocating a
CPU-side image - the fast path for GPU-generated content.

### Image meshes

An `ImageMesh` maps an image onto triangles: each vertex has a position and a
texture coordinate, from `(0, 0)` at the image's top-left to `(1, 1)` at its
bottom-right. `ImageMesh::createGrid` builds the common case, a grid covering an
area; move its vertices to warp the image.

```cpp
// Once
mesh = ImageMesh::createGrid (area, 8, 8);

// Whenever the warp changes: only the positions are uploaded again
mesh.setVertex (index, newPosition);

// In paint
g.drawImageMesh (photo, mesh);
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/graphics-class_image-mesh_light.jpg#gh-light-mode-only" alt="An image warped by moving the vertices of its mesh" width="400">
  <img class="dark-only rounded" src="../_static/images/graphics/graphics-class_image-mesh_dark.jpg#gh-dark-mode-only" alt="An image warped by moving the vertices of its mesh" width="400">
</p>

`drawImageMeshInstanced` draws the same mesh many times in one call, each copy
with its own transform, opacity, additive amount and texture coordinate offset
and scale, for example to pick a cell of a sprite sheet:

```cpp
std::vector<ImageMeshInstance> sprites (count);
for (auto& sprite : sprites)
{
    sprite.transform = AffineTransform::rotation (angle).translated (position);
    sprite.textureScale = { 0.25f, 0.25f };   // a 4 x 4 sprite sheet
    sprite.textureOffset = { column * 0.25f, row * 0.25f };
}

g.drawImageMeshInstanced (sheet, quad, sprites);
```

Meshes follow the current transform, opacity and tint. `drawImageMesh` also uses
the blend mode; instanced copies are always drawn over what is below, or added to
it through their additive amount.

The GPU reads a mesh's positions when the frame is rendered, so a mesh shows one
set of positions per frame: use a separate `ImageMesh` for each differently warped
copy drawn in the same frame. A grid has at most 255 cells per side.

On GPUs without raster ordering (common with Vulkan and WebGPU), instanced copies
are drawn one by one, and copies that overlap each other cost extra GPU work. Copies
that don't overlap stay cheap, so spread sprites apart where you can.

## Transparency layers

For correct *group* opacity - where a set of overlapping shapes must fade as a
single unit - use a transparency layer. It renders offscreen, then composites
the finished result back with the layer opacity.

```cpp
auto layer = g.beginTransparencyLayer (targetArea, 0.5f);
if (layer.isValid())
{
    auto& lg = layer.getGraphics();   // draws in layer-local coordinates
    lg.setFillColor (Colors::red);
    lg.fillEllipse (circleA);
    lg.fillEllipse (circleB);         // overlap won't double up when faded
    layer.commit();
}
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/drawing_layer_light.jpg#gh-light-mode-only" alt="Two overlapping circles faded one by one, showing their overlap, and faded together in a layer" width="480">
  <img class="dark-only rounded" src="../_static/images/graphics/drawing_layer_dark.jpg#gh-dark-mode-only" alt="Two overlapping circles faded one by one, showing their overlap, and faded together in a layer" width="480">
</p>

Inside the layer, coordinates are layer-local: the target area's top-left is
`(0, 0)`. The layer has the pixels its area takes on the screen where it is
begun, with the scale of the display and the transform of the Graphics, so
what is drawn through a layer is as sharp as what is drawn without one. One
larger than 4096 x 4096 pixels has fewer.

A layer can also be masked. Pass `enableMasking` when beginning it, then draw the
mask into the Graphics `addMask()` returns, which has the layer's size and
coordinates; on commit, the mask's alpha or luminance (optionally inverted) decides
how much of the layer shows. Add several masks and they multiply: the layer shows
only where all of them let it through.

```cpp
auto layer = g.beginTransparencyLayer (targetArea, 1.0f, /*enableMasking*/ true);
if (layer.isValid())
{
    layer.getGraphics().drawImage (photo, { 0.0f, 0.0f, targetArea.getWidth(), targetArea.getHeight() });

    if (auto* mask = layer.addMask (LayerMaskMode::Luminance))
    {
        mask->setFillColorGradient (fadeOut); // white shows, black hides
        mask->fillAll();
    }

    layer.commit();
}
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/graphics/graphics-class_layer-mask_light.jpg#gh-light-mode-only" alt="An image fading out through a gradient mask" width="400">
  <img class="dark-only rounded" src="../_static/images/graphics/graphics-class_layer-mask_dark.jpg#gh-dark-mode-only" alt="An image fading out through a gradient mask" width="400">
</p>

`enableMasking` renders the layer in a GPU mode that can apply masks, which every
backend supports but which is not the default elsewhere. Without it, or where the
GPU cannot apply masks at all, the layer is composited unmasked.

## Offscreen rendering into an Image

`Graphics` can be constructed to render into an `Image` on the GPU and read the
result back on the CPU - useful for thumbnails, export, and tests.

```cpp
Image target { 512, 512, PixelFormat::RGBA };
{
    Graphics g { context, target };
    g.setFillColor (Colors::cornflowerblue);
    g.fillAll();
    g.readPixelsToImage(); // fills target's CPU pixel buffer
}
// target now holds the rendered pixels
```

Related methods: `isOffscreen()`, `commitOffscreenTarget()`, `commitToImage()`
(sets the rendered GPU texture on the Image for later `drawImage` without a CPU
round-trip), and `readPixelsToImage()`. `commitToImage()` returns `false` if
the frame finishes but the backend cannot provide a texture.

```{tip}
For richer GPU work - custom pipelines, render passes, and post-processing -
step down to the [RHI](rhi/index.md). `GpuCanvas` in particular bridges 2D
`Graphics` drawing and low-level render passes on one surface.
```

## The GraphicsContext

`GraphicsContext` abstracts the active rendering backend behind one interface.
It is created via a static factory with an `Api` and `Options`:

```cpp
GraphicsContext::Options options;
auto context = GraphicsContext::createContext (GraphicsContext::Metal, options);
```

Supported `Api` values: `Headless`, `OpenGL`, `OpenGLES`, `Direct3D`, `Metal`,
`WebGPU`. Key `Options` include `retinaDisplay`, `allowHeadlessRendering`,
`enableReadPixels`.

The context owns backend resources and exposes capability probes such as
`getApi()`, `dpiScale(handle)`, and `isGpuAvailable()`. In a typical
application the windowing layer creates and drives the context for you, handing
a ready-to-use `Graphics` to each `Component::paint`.

## See also

- [Primitives](primitives.md) - the value types drawing calls consume.
- [How to draw](drawing.md) - a practical, task-oriented drawing guide.
- [RHI](rhi/index.md) - the low-level GPU layer beneath `Graphics`.
