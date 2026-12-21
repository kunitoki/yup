import pytest

import yup

#==================================================================================================

def test_pixel_format_values():
    assert yup.PixelFormat.Grayscale.name == "Grayscale"
    assert yup.PixelFormat.RGB.name == "RGB"
    assert yup.PixelFormat.RGBA.name == "RGBA"

#==================================================================================================

def test_options_defaults():
    options = yup.ImageFormat.Options()
    assert options.parseMetadata is False
    assert options.parseRawChunks is False

def test_options_with_metadata_and_raw_chunks():
    options = yup.ImageFormat.Options()
    options.withMetadata(True)
    options.withRawChunks(True)
    assert options.parseMetadata is True
    assert options.parseRawChunks is True

def test_options_chaining():
    options = yup.ImageFormat.Options().withMetadata(True).withRawChunks(False)
    assert options.parseMetadata is True
    assert options.parseRawChunks is False

#==================================================================================================

def test_mode_enum():
    assert yup.ImageFormat.Mode.forReading.name == "forReading"
    assert yup.ImageFormat.Mode.forWriting.name == "forWriting"

#==================================================================================================

def test_png_format_basics():
    if not hasattr(yup, "PngImageFormat"):
        pytest.skip("PNG support not compiled in")

    fmt = yup.PngImageFormat()
    assert fmt.isCompressed()
    assert len(fmt.getFormatName()) > 0
    assert len(fmt.getQualityOptions()) >= 0

def test_jpeg_format_is_compressed():
    if not hasattr(yup, "JpegImageFormat"):
        pytest.skip("JPEG support not compiled in")

    fmt = yup.JpegImageFormat()
    assert fmt.isCompressed()
    assert len(fmt.getFormatName()) > 0

def test_bmp_format_is_not_compressed():
    if not hasattr(yup, "BmpImageFormat"):
        pytest.skip("BMP support not compiled in")

    fmt = yup.BmpImageFormat()
    assert not fmt.isCompressed()

#==================================================================================================

def test_manager_register_default_formats():
    manager = yup.ImageFormatManager()
    manager.registerDefaultFormats()
    manager.registerDefaultFormats(yup.ImageFormatType.all)

def test_image_format_type_flags():
    assert yup.ImageFormatType.all.name == "all"
    assert yup.ImageFormatType.png.name == "png"

#==================================================================================================

def test_options_repr():
    options = yup.ImageFormat.Options()
    options.parseMetadata = True
    options.parseRawChunks = False
    assert repr(options).endswith("(metadata, no-raw-chunks)")

    options.parseMetadata = False
    options.parseRawChunks = True
    assert repr(options).endswith("(no-metadata, raw-chunks)")

def test_possible_pixel_formats():
    # A format without Python overrides reports no pixel formats.
    assert yup.ImageFormat().getPossiblePixelFormats() == []

    if hasattr(yup, "PngImageFormat"):
        assert len(yup.PngImageFormat().getPossiblePixelFormats()) > 0

@pytest.fixture
def png_manager():
    if not hasattr(yup, "PngImageFormat"):
        pytest.skip("PNG support not compiled in")

    manager = yup.ImageFormatManager()
    manager.registerDefaultFormats()
    return manager

@pytest.mark.parametrize("with_metadata", [False, True])
def test_png_round_trip(png_manager, tmp_path, with_metadata):
    output = yup.File(str(tmp_path / "written.png"))
    pixels = yup.ImagePixelData(4, 4)
    pixels.fill(0xFF123456)
    writer = png_manager.createWriterFor(output, yup.PixelFormat.RGBA, yup.StringPairArray(), 0)
    assert writer is not None
    if with_metadata:
        metadata = yup.ImageMetadata.create()
        metadata.dpiX = metadata.dpiY = 150.0
        assert writer.writeImage(pixels, metadata)
    else:
        assert writer.writeImage(pixels)
    del writer

    reader = png_manager.createReaderFor(output, yup.ImageFormat.Options().withMetadata(True))
    decoded = reader.readImage()
    del reader
    assert decoded.isValid()
    assert decoded.pixels.getRawData() == pixels.getRawData()
    extracted = decoded.metadata
    if with_metadata:
        assert extracted.dpiX == pytest.approx(150.0, abs=0.02)
    else:
        assert extracted is None or extracted.dpiX == 0.0

    reader = png_manager.createReaderFor(output)
    assert reader.readImage().metadata is None

def test_animation_frame_reuse_replacement_and_snapshots(png_manager, tmp_path):
    output = yup.File(str(tmp_path / "frames.png"))
    writer = png_manager.createWriterFor(output)
    assert writer.beginAnimation()
    pixels = yup.ImagePixelData(2, 2)
    for color in (0xFFFF0000, 0xFF00FF00):
        pixels.fill(color)
        assert writer.writeFrame(pixels, 50)
    assert writer.endAnimation()
    del writer

    reader = png_manager.createReaderFor(output)
    dest = reader.readFrame(0, None)
    snapshot = dest.pixels.duplicate()
    next_frame = reader.readFrame(1, dest)
    assert next_frame.pixels is dest.pixels
    assert dest.pixels.getPixel(0, 0) == 0xFF00FF00
    assert snapshot.getPixel(0, 0) == 0xFFFF0000
    incompatible = yup.ImageFormatReader.ReadResult(yup.ImagePixelData(1, 1))
    old_pixels = incompatible.pixels
    replacement = reader.readFrame(0, incompatible)
    assert replacement.pixels is not old_pixels
    assert replacement.pixels.getRawData() == snapshot.getRawData()
    assert dest.pixels.getPixel(0, 0) == 0xFF00FF00
    assert reader.readFrame(2, dest) is None
