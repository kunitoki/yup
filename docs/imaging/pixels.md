# Images & Pixels

`ImagePixelData` in `yup_image_formats` stores pixels on the CPU. Use it
directly for processing or encoding without graphics:

```cpp
ImagePixelData pixels { 256, 256, PixelFormat::RGBA };
pixels.fill (0xff000000);
pixels.setPixel (10, 20, 0xffff0000);
auto argb = pixels.getPixel (10, 20);
auto snapshot = pixels.duplicate();  // independent ImagePixelData::Ptr
```

`pixels.toRGBA()` returns RGBA bytes with premultiplied alpha. Pass `false`
for straight alpha.

## Pixel formats

`PixelFormat` selects the raw byte layout of the pixel buffer:

| Format             | Bytes/pixel | Layout                          |
| ------------------ | ----------- | ------------------------------- |
| `PixelFormat::Grayscale` | 1     | 8-bit luminance                 |
| `PixelFormat::RGB`       | 3     | red, green, blue byte order     |
| `PixelFormat::RGBA`      | 4     | red, green, blue, alpha (default) |

```{important}
Storage layout and color values are separate concerns. Whatever the storage
`PixelFormat`, the color values passed to and returned from `setPixel` /
`getPixel` are always packed as **ARGB** (`0xAARRGGBB`). The `Color` helpers
`setPixelColor`, `getPixelColor` and `fillColor` are available only on `Image`.
```

## Creating an image

`Image` in `yup_graphics` can [share existing pixels](drawing.md#wrapping-decoded-pixels)
or allocate its own buffer:

```cpp
Image image { 256, 256, PixelFormat::RGBA };  // width, height, format
image.fillColor (Colors::cornflowerblue);      // fill with a Color
```

`PixelFormat` defaults to `RGBA`, so `Image { w, h }` gives you a 32-bit image.
A default-constructed `Image {}` is empty; check `isValid()` before use.

Dimensions must be positive - constructing `ImagePixelData` with a non-positive
width or height throws `std::invalid_argument`.

## Geometry & format queries

```cpp
int  w      = image.getWidth();
int  h      = image.getHeight();
auto fmt    = image.getPixelFormat();
int  stride = image.getPixelStride();   // bytes per pixel (1 / 3 / 4)
bool ok     = image.isValid();
```

## Reading & writing pixels

```cpp
// Write
image.setPixelColor (10, 20, Colors::red);   // by Color
image.setPixel (10, 20, 0xffff0000);          // by ARGB uint32

// Read
Color  c    = image.getPixelColor (10, 20);
uint32 argb = image.getPixel (10, 20);

// Whole-image operations
image.fillColor (Colors::black);              // by Color
image.fill (0xff000000);                       // by ARGB uint32
image.clear();                                 // all bytes to zero
```

Drawn larger than it is, an image blends its pixels with the default
`ImageFilter::Linear` and keeps them sharp with `ImageFilter::Nearest`, see
[image paints](../graphics/graphics-class.md#colors-gradients-and-strokes):

<p align="center">
  <img class="light-only rounded" src="../_static/images/imaging/pixels_pixels_light.jpg#gh-light-mode-only" alt="An image written pixel by pixel, magnified with nearest and with linear filtering" width="560">
  <img class="dark-only rounded" src="../_static/images/imaging/pixels_pixels_dark.jpg#gh-dark-mode-only" alt="An image written pixel by pixel, magnified with nearest and with linear filtering" width="560">
</p>

```{note}
Pixel coordinates are bounds-checked and throw `std::out_of_range` if outside
the image. GPU-only images (see [drawing](drawing.md#wrap-an-existing-gpu-texture))
have no CPU pixels and will assert on pixel access.
```

## Raw buffer access

For bulk processing, get a `Span` over the raw bytes. Rows are laid out top to
bottom with `getPixelStride()` bytes per pixel:

```cpp
Span<uint8> writable = pixels.getRawData();
size_t rowBytes = static_cast<size_t> (pixels.getWidth()) * pixels.getPixelStride();
```

For a CPU-backed `Image`, C++ `getPixelData()` borrows a reference, while
`getPixelDataPtr()` returns an owning handle that can outlive the image.
The handle is null for an empty or GPU-only image. Python `image.getPixelData()`
returns an owning handle. To copy rather than share an image's pixels:

```cpp
Image copy = image.duplicate();  // deep CPU copy (does NOT copy any GPU texture)
```

## Next steps

- [Loading images](loading.md) - get pixels from files, memory, and streams.
- [Saving images](saving.md) - encode pixels to disk.
- [Drawing images](drawing.md) - paint an image and use it on the GPU.
