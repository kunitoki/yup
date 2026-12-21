# Imaging

Use `yup_image_formats` to read, edit and write pixels without a renderer.
Add `yup_graphics` to draw those same pixels as an `Image` or work with GPU
textures. It includes `yup_image_formats` automatically.

<p align="center">
  <img class="rounded" src="../_static/images/yup_image_mesh.jpg" alt="An image warped on a mesh, in the graphics example" width="640">
</p>

## In this area

- [Images & pixels](pixels.md) - the `Image` and `ImagePixelData` types,
  `PixelFormat`, creating images, and reading/writing individual pixels.
- [Loading images](loading.md) - decode from memory, files, and streams;
  `ImageFormatManager`, readers, metadata, and animated frames.
- [Saving images](saving.md) - encode to files and streams; writers, pixel
  formats, metadata, quality options, and animated GIF output.
- [Drawing images](drawing.md) - `drawImage`, `drawImageAt`, `drawTexture`, and
  the CPU↔GPU texture bridge.

## Convert an image without graphics

Link only `yup::yup_image_formats` for built-in formats such as BMP and TGA.
For PNG input and output, also link `libpng` (see [available formats](loading.md#available-formats)).

```cpp
#include <yup_image_formats/yup_image_formats.h>

bool convert (const yup::File& source, const yup::File& destination)
{
    yup::ImageFormatManager formats;
    formats.registerDefaultFormats();

    auto options = yup::ImageFormat::Options().withMetadata (true).withRawChunks (true);
    auto reader = formats.createReaderFor (source, options);
    if (! reader)
        return false;

    auto decoded = reader->readImage();
    if (! decoded.isValid())
        return false;

    auto writer = formats.createWriterFor (destination, decoded.pixels->getPixelFormat());
    return writer && writer->writeImage (*decoded.pixels, decoded.metadata);
}
```

Each read returns pixels and optional metadata together. Pass the metadata explicitly to preserve
fields the destination codec supports. To display the result without copying
the pixels, see [Wrapping decoded pixels](drawing.md#wrapping-decoded-pixels).

Python builds can include `yup_python` and `yup_image_formats` without
`yup_graphics`. The types remain under `yup`, including `yup.ImagePixelData`
and `yup.ImageFormatManager`. `yup.Image` and `yup.Color` require graphics.

```python
decoded = reader.readImage()
if decoded is not None:
    saved = writer.writeImage(decoded.pixels, decoded.metadata)
```

## See also

- [The Graphics class](../graphics/graphics-class.md) - the drawing context.
- [Drawables & SVG](../graphics/svg.md) - SVG `<image>` hrefs resolve to `Image`.
- [RHI: Offscreen targets & canvases](../graphics/rhi/targets.md) - producing GPU
  textures that can back an `Image`.

```{toctree}
:hidden:
:maxdepth: 1

pixels
loading
saving
drawing
```
