# Loading Images

YUP decodes images through a small, pluggable codec layer. There are two entry
points: a one-shot decode of an in-memory buffer, and the `ImageFormatManager`
registry for files and streams (with metadata and multi-frame support).

## From a memory buffer

With `yup_graphics`, `Image::loadFromData` decodes encoded bytes directly and
attaches any requested metadata to the image. It returns a
`ResultValue<Image>` so you can inspect the error on failure:

```cpp
auto result = Image::loadFromData (encodedBytes);   // Span<const uint8>
if (result.wasOk())
{
    Image image = result.getValue();
    // use image...
}
else
{
    YUP_DBG (result.getErrorMessage());
}
```

Pass `ImageFormat::Options` as a second argument to extract metadata:

```cpp
auto opts = ImageFormat::Options()
               .withMetadata (true)
               .withRawChunks (true);
auto result = Image::loadFromData (encodedBytes, opts);
```

## The ImageFormatManager

`ImageFormatManager` is the registry that maps files and streams to the right
codec. Register the built-in formats once, then create readers:

```cpp
ImageFormatManager formats;
formats.registerDefaultFormats();   // all built-ins
```

Register a subset with the `ImageFormatType` bitmask when you want to limit
which of the linked codecs the manager uses:

```cpp
formats.registerDefaultFormats (ImageFormatType::png | ImageFormatType::jpeg);
```

You can also register your own [`ImageFormat`](#custom-formats) implementation
with `registerFormat (std::move (myFormat))`.

### Available formats

Support for each compressed format is enabled simply by **linking its
third-party module** into your target (see [Modules](../modules.md) and the
[CMake API](../build-system/cmake-api.md)). There is no build flag to set - YUP
detects the linked library and turns the format on automatically. BMP,
PPM/PGM/PBM and TGA need no external library and are enabled by default.

| Format      | `ImageFormatType` | Module to link |
| ----------- | ----------------- | -------------- |
| BMP         | `bmp`             | *(built in)*   |
| PPM/PGM/PBM | `ppm`             | *(built in)*   |
| TGA         | `tga`             | *(built in)*   |
| PNG/APNG    | `png`             | `libpng`       |
| JPEG        | `jpeg`            | `libjpeg`      |
| WebP        | `webp`            | `libwebp`      |
| GIF         | `gif`             | `libgif`       |
| TIFF        | `tiff`            | `libtiff`      |

```cmake
yup_standalone_app(
    # ...
    MODULES
        yup::yup_image_formats
        libpng      # enables PNG
        libjpeg     # enables JPEG
        libwebp)    # enables WebP
```

```{note}
The corresponding `YUP_IMAGE_FORMAT_PNG` / `_JPEG` / `_WEBP` / `_GIF` / `_TIFF` config
macros default to on and follow the linked libraries automatically. You only
need to touch them in the rare case where a library is linked (for some other
reason) but you want to *exclude* its image format - set the macro to `0`.
```


## From a file

`createReaderFor(File)` picks the codec by file extension. `readImage()`
returns an `ImageFormatReader::ReadResult` containing `ImagePixelData::Ptr pixels`
and `ImageMetadata::Ptr metadata`. Check `isValid()` before accessing the pixels:

```cpp
if (auto reader = formats.createReaderFor (File ("/path/photo.png")))
{
    if (auto decoded = reader->readImage(); decoded.isValid())
        processPixels (*decoded.pixels);
}
```

## From a stream (format auto-detection)

When you have a stream but no filename, `createReaderFor(InputStream*)` sniffs
the magic bytes of each registered format. The stream must be seekable.
Ownership of the stream is **always** consumed by the call - on success the
reader owns it; on failure it is deleted:

```cpp
std::unique_ptr<InputStream> stream = someFile.createInputStream();
if (auto reader = formats.createReaderFor (stream.release()))
{
    auto decoded = reader->readImage();
}
```

## Reader properties & metadata

After a reader is created, its header-derived properties are populated. These
are plain public fields on `ImageFormatReader`:

```cpp
int    w   = reader->width;
int    h   = reader->height;
auto   fmt = reader->pixelFormat;
```

By default metadata extraction is **disabled** - the result's `metadata` is
`nullptr`. To opt in, pass `ImageFormat::Options` when creating the reader:

```cpp
auto options = ImageFormat::Options().withMetadata (true).withRawChunks (true);
auto reader = formats.createReaderFor (stream.release(), options);

if (! reader)
    return;

auto decoded = reader->readImage();
if (decoded.isValid() && decoded.metadata)
{
    auto metadata = decoded.metadata;
    double dx = metadata->dpiX;   // 0.0 if not present
    double dy = metadata->dpiY;

    // Arbitrary key/value pairs from the file
    // Standard keys: "Title", "Software", "Comment", "dpiX", "dpiY"
    String title = metadata->textEntries.getValue ("Title", {});

    // Raw binary chunks (EXIF, ICC profile, XMP packet)
    if (auto* exif = metadata->getRawChunk ("jpeg/exif"))
        processExif (exif->getData(), exif->getSize());
}
```

For `Image::loadFromData()`, pass options as the second argument:

```cpp
auto result = Image::loadFromData (bytes,
                                   ImageFormat::Options().withRawChunks (true));
```

`getFormatName()` returns the human-readable format label (e.g. `"PNG Image"`).

## Animated images

GIF, WebP and PNG (APNG) expose multiple
frames through the same reader API. Non-animated readers report a single frame,
so the same code works for both:

```cpp
if (auto reader = formats.createReaderFor (File ("/path/anim.gif")))
{
    if (reader->isAnimated())
    {
        int frames = reader->getFrameCount();
        int loops  = reader->getLoopCount();   // 0 = infinite, 1 = once, N = N times

        for (int i = 0; i < frames; ++i)
        {
            if (auto frame = reader->readFrame (i); frame.isValid())
                present (*frame.pixels, reader->getFrameDelayMs (i));
        }
    }
    else
    {
        auto decoded = reader->readImage();
    }
}
```

### Reusing a frame buffer

The animated readers reuse `frame.pixels` if it has matching dimensions and
RGBA layout. They replace null or incompatible storage. Use the updated result
on success:

```cpp
ImageFormatReader::ReadResult frame;
for (int i = 0; i < reader->getFrameCount(); ++i)
{
    if (reader->readFrame (i, frame))
        present (*frame.pixels, reader->getFrameDelayMs (i));
}
```

To retain pixels across reads, use `frame.pixels->duplicate()` or the single-argument
`readFrame (i)`. Copying the result alone shares the buffer that the next read
may overwrite.

In Python, pass the previous `ReadResult` or `None` to `readFrame(index, dest)`.
It returns the updated result or `None` on failure:

```python
frame = None
for index in range(reader.getFrameCount()):
    frame = reader.readFrame(index, frame)
    if frame is None:
        break
    present(frame.pixels, reader.getFrameDelayMs(index))
```

## Custom formats

To support a format the built-ins don't cover, subclass `ImageFormat` and
register it. Implement the format identity, detection, and reader/writer
factories:

- `getFormatName()`, `getFileExtensions(Mode)`
- `canHandleFile(file, mode)` and/or `canHandleStream(stream, mode)` (magic-byte
  detection - read the header, seek back to 0, return the match)
- `createReaderFor(InputStream*)` / `createWriterFor(...)`
- `getPossiblePixelFormats()`, `isCompressed()`, `getQualityOptions()`

```cpp
formats.registerFormat (std::make_unique<MyImageFormat>());
```

### Migrating custom codecs

**Breaking change:** readers return `ReadResult` and writers take
`ImagePixelData` instead of `Image`.
Keep your factories and stream ownership unchanged. Update C++ overrides on
`ImageFormatReader` and `ImageFormatWriter` as applicable:

```cpp
// Reader
ReadResult readImage() override;
ReadResult readFrame (int frameIndex) override;
bool readFrame (int frameIndex, ReadResult& dest) override;

// Writer
bool writeImage (const ImagePixelData& pixels, ImageMetadata::Ptr metadata = {}) override;
bool writeFrame (const ImagePixelData& frame, int delayMs) override;
```

Return `{ pixels, metadata }` on success, `{}` for failed reads and `false`
for failed writes or destination reads. Still readers only need `readImage()` -
frame zero delegates to it. Metadata is part of the result, not a reader field.
[Forward it explicitly](saving.md) when writing.

In Python, wrap `yup.ImagePixelData(width, height)` (RGBA by default) in
`yup.ImageFormatReader.ReadResult(pixels, metadata=None)`. Return that result
or `None` from `readImage(self)` and `readFrame(self, frameIndex)`. The base
class handles the C++ destination overload. Implement `writeImage(self, pixels,
metadata=None)` and `writeFrame(self, frame, delayMs)` with `yup.ImagePixelData`
arguments and return a boolean. Use packed ARGB instead of `yup.Color` on pixels.

## See also

- [Saving images](saving.md) - the encode side of the same codec layer.
- [Images & pixels](pixels.md) - working with decoded pixels.
- [Drawing images](drawing.md) - display a loaded image.
