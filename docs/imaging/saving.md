# Saving Images

Encoding uses the same `ImageFormatManager` registry as [loading](loading.md).
Create a writer for the destination - the file extension selects the codec -
then hand it an `ImagePixelData` buffer.

## To a file

```cpp
ImageFormatManager formats;
formats.registerDefaultFormats();

ImagePixelData pixels { 256, 256, PixelFormat::RGBA };
pixels.fill (0xff0080ff);
if (auto writer = formats.createWriterFor (File ("/path/out.bmp")))
    writer->writeImage (pixels);  // returns true on success
```

`createWriterFor` returns `nullptr` if no registered format handles the
extension, so always null-check it.

## Pixel format, metadata & quality

`writeImage (pixels)` omits metadata. PNG, JPEG and TIFF writers accept an
optional `ImageMetadata::Ptr` for supported fields such as DPI, text and raw
chunks. The factory's `StringPairArray` is not a substitute for that object.
For example, to save a decoded image with its metadata:

```cpp
if (auto decoded = reader->readImage(); decoded.isValid())
    writer->writeImage (*decoded.pixels, decoded.metadata);
```

With `yup_graphics`, check for CPU pixels before saving an `Image`. A valid
GPU-only image must first be read back:

```cpp
if (auto pixels = image.getPixelDataPtr())
    writer->writeImage (*pixels, image.getMetadata());
```

The factory still lets you choose the pixel layout and compression quality:

```cpp
std::unique_ptr<ImageFormatWriter> createWriterFor (
    const File&            file,
    PixelFormat            pixelFormat        = PixelFormat::RGBA,
    const StringPairArray& metadataValues     = {},
    int                    qualityOptionIndex = 0);
```

```cpp
if (auto writer = formats.createWriterFor (File ("/path/out.jpg"),
                                           PixelFormat::RGB,
                                           {},
                                           /* qualityOptionIndex */ 2))
{
    writer->writeImage (pixels);
    writer->flush();   // usually optional; forces buffered data out
}
```

### Quality options

Compressed formats expose named quality levels. Query them from the
`ImageFormat` and pass the chosen index to `createWriterFor`:

```cpp
getQualityOptions() // returns labels like {"Low", "Medium", "High"}
isCompressed()      // is false for BMP/PPM and true for PNG/WebP/JPEG
```

`qualityOptionIndex` is ignored by lossless/uncompressed formats.

### Supported pixel formats per codec

Before writing, a format advertises which pixel layouts it accepts via
`getPossiblePixelFormats()`. If you request a format the codec does not natively
support, the writer performs an internal conversion. Which codecs are available
depends on the linked modules - see the [available formats
table](loading.md#available-formats).

## To a stream

Formats can encode to any `OutputStream` - construct the writer at the
`ImageFormat` level when you need stream output rather than a file:

```cpp
// via a concrete/registered ImageFormat instance
if (auto writer = pngFormat.createWriterFor (outStream.release(),
                                             PixelFormat::RGBA,
                                             {}, 0))
{
    writer->writeImage (pixels);
}
```

The writer takes ownership of the destination stream.

## Animated output

GIF, WebP, and PNG (APNG) writers support animation (`supportsAnimation()`
returns true). Bracket the frames between `beginAnimation()` and
`endAnimation()`:

```cpp
if (auto writer = formats.createWriterFor (File ("/path/anim.webp")))
{
    if (writer->supportsAnimation())
    {
        writer->beginAnimation (/* loopCount */ 0);   // 0 = loop forever

        for (const auto& [frame, delayMs] : frames)
            writer->writeFrame (*frame, delayMs);  // frame is an RGBA ImagePixelData::Ptr

        writer->endAnimation();
    }
}
```

Each `writeFrame` encodes the frame with the given display duration in
milliseconds. `loopCount` follows the reader convention: `0` = infinite,
`1` = play once, `N` = play N times. Calling the animation methods on a
non-animation writer asserts and returns `false`.

## See also

- [Loading images](loading.md) - the decode side.
- [Images & pixels](pixels.md) - preparing pixel data to save.
