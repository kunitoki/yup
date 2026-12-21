import pytest

import yup

#==================================================================================================
# A tiny, fully Python-implemented image format ("YUPR": raw RGBA with a 12-byte header).
#==================================================================================================

_MAGIC = b"YUPR"


def _encode_payload(image: yup.ImagePixelData) -> bytes:
    width = image.getWidth()
    height = image.getHeight()
    assert image.getPixelFormat() == yup.PixelFormat.RGBA

    return _MAGIC + width.to_bytes(4, "big") + height.to_bytes(4, "big") + image.getRawData()


class YupRawReader(yup.ImageFormatReader):
    def readImage(self):
        data = self.getSourceBytes()
        if data[:4] != _MAGIC:
            return None
        width = int.from_bytes(data[4:8], "big")
        height = int.from_bytes(data[8:12], "big")

        image = yup.ImagePixelData(width, height, yup.PixelFormat.RGBA)
        offset = 12
        for y in range(height):
            for x in range(width):
                i = offset + (y * width + x) * 4
                r, g, b, a = data[i], data[i + 1], data[i + 2], data[i + 3]
                image.setPixel(x, y, (a << 24) | (r << 16) | (g << 8) | b)

        return yup.ImageFormatReader.ReadResult(image)


class YupRawWriter(yup.ImageFormatWriter):
    def writeImage(self, pixels: yup.ImagePixelData, metadata=None) -> bool:
        self.metadata = metadata
        return self.writeRawData(_encode_payload(pixels))


class YupRawFormat(yup.ImageFormat):
    def getFormatName(self) -> str:
        return "YUP Raw Image"

    def getFileExtensions(self, mode) -> list:
        return [".yupr"]

    def getPossiblePixelFormats(self) -> list:
        return [yup.PixelFormat.RGBA]

    def canHandleFile(self, file, mode) -> bool:
        # Real detection happens in canHandleStream(); accepting every file here
        # is fine for the tests below, which only use .yupr files.
        return True

    def canHandleStream(self, stream, mode) -> bool:
        if mode != yup.ImageFormat.Mode.forReading:
            return False

        stream.setPosition(0)
        data = yup.ImageFormatReader.readAllBytes(stream)
        stream.setPosition(0)

        return data.startswith(_MAGIC)

    def createReaderFor(self, stream, options=None):
        stream.setPosition(0)
        data = yup.ImageFormatReader.readAllBytes(stream)
        stream.setPosition(0)

        if not data.startswith(_MAGIC):
            return None

        # Hand the caller's own stream to the reader rather than a copy of the bytes:
        # the reader adopts the stream and deletes it, so ImageFormatManager can give
        # up ownership on success instead of leaking it. That is why this is the same
        # stream the manager passed in, not a fresh one.
        return YupRawReader(stream, self.getFormatName())

    def createWriterFor(self, stream, pixelFormat, metadataValues=None, qualityOptionIndex=0):
        return YupRawWriter(stream, self.getFormatName(), pixelFormat)


#==================================================================================================
# Helpers

def _make_test_image(width=3, height=2) -> yup.ImagePixelData:
    image = yup.ImagePixelData(width, height, yup.PixelFormat.RGBA)
    for y in range(height):
        for x in range(width):
            value = (x * 3 + y * 5) & 0xFF
            image.setPixel(x, y, 0xFF285000 | value)
    return image


def _assert_same_pixels(expected: yup.ImagePixelData, actual: yup.ImagePixelData):
    assert actual.getWidth() == expected.getWidth()
    assert actual.getHeight() == expected.getHeight()
    assert actual.getRawData() == expected.getRawData()


#==================================================================================================

def test_format_subclass_overrides():
    fmt = YupRawFormat()
    assert fmt.getFormatName() == "YUP Raw Image"
    assert fmt.getFileExtensions(yup.ImageFormat.Mode.forReading) == [".yupr"]
    assert fmt.getPossiblePixelFormats() == [yup.PixelFormat.RGBA]
    assert not fmt.isCompressed()

#==================================================================================================

def test_reader_direct_decode():
    source = _make_test_image()
    reader = YupRawReader(_encode_payload(source), "YUP Raw Image")

    dest = yup.ImageFormatReader.ReadResult(yup.ImagePixelData(1, 1))
    decoded = reader.readFrame(0, dest)
    _assert_same_pixels(source, decoded.pixels)
    assert decoded.metadata is None
    assert reader.readFrame(1) is None
    assert reader.readFrame(1, decoded) is None

def test_null_read_through_cpp():
    reader = YupRawReader(b"bad header", "YUP Raw Image")
    assert yup.ImageFormatReader.readImage(reader) is None
    assert reader.readFrame(0, None) is None

def test_custom_frame_result_through_cpp():
    pixels = _make_test_image()
    metadata = yup.ImageMetadata.create()

    class FrameReader(yup.ImageFormatReader):
        def readFrame(self, index):
            if index == 0:
                return yup.ImageFormatReader.ReadResult(pixels, metadata)
            if index == 1:
                return yup.ImageFormatReader.ReadResult(None, metadata)
            return None

    reader = FrameReader(b"frames", "Custom frames")
    result = yup.ImageFormatReader.readFrame(reader, 0, None)
    assert result.pixels is pixels
    assert result.metadata is metadata
    assert yup.ImageFormatReader.readFrame(reader, 1) is None
    assert yup.ImageFormatReader.readFrame(reader, 2) is None

#==================================================================================================

def test_in_memory_writer_encode():
    source = _make_test_image()

    # (formatName, pixelFormat) constructs the Python subclass writer around an
    # internal buffer; writeImage() runs the Python override.
    writer = YupRawWriter("YUP Raw Image", yup.PixelFormat.RGBA)
    metadata = yup.ImageMetadata.create()
    assert yup.ImageFormatWriter.writeImage(writer, source, metadata)
    assert writer.metadata is metadata
    data = writer.getOutputBytes()

    assert data[:4] == _MAGIC
    assert len(data) == 12 + source.getWidth() * source.getHeight() * 4

#==================================================================================================

def test_manager_registration_and_detection():
    manager = yup.ImageFormatManager()
    manager.registerDefaultFormats()
    manager.registerFormat(YupRawFormat())

    extensions = [str(e) for e in manager.getFormatFileExtensions()]
    assert ".yupr" in extensions

#==================================================================================================

def test_register_format_rejects_non_format():
    manager = yup.ImageFormatManager()
    with pytest.raises(TypeError):
        manager.registerFormat(yup.ImagePixelData(2, 2))

#==================================================================================================

def test_format_dispatch_through_manager(tmp_path):
    manager = yup.ImageFormatManager()
    manager.registerFormat(YupRawFormat())

    source = _make_test_image()
    outputFile = yup.File(str(tmp_path / "output.yupr"))

    # Encode: the manager hands a file stream to the Python format, whose
    # createWriterFor() returns the Python subclass writer.
    writer = manager.createWriterFor(outputFile)
    assert writer is not None
    assert writer.writeImage(source)
    writer.flush()
    del writer

    assert outputFile.existsAsFile()
    assert outputFile.getSize() == 12 + source.getWidth() * source.getHeight() * 4

    # Decode: the manager builds a reader through the Python overrides, and
    # readImage() dispatches back to the Python subclass after the round trip.
    reader = manager.createReaderFor(outputFile)
    assert reader is not None
    assert reader.getFormatName() == "YUP Raw Image"

    decoded = reader.readImage()
    _assert_same_pixels(source, decoded.pixels)

#==================================================================================================

def test_manager_gives_the_reader_the_stream_it_opened(tmp_path):
    manager = yup.ImageFormatManager()
    manager.registerFormat(YupRawFormat())

    source = _make_test_image()
    outputFile = yup.File(str(tmp_path / "owned.yupr"))

    writer = manager.createWriterFor(outputFile)
    assert writer.writeImage(source)
    writer.flush()
    del writer

    reader = manager.createReaderFor(outputFile)
    assert reader is not None

    # createReaderFor() takes ownership of the file stream it opens and hands it to the
    # reader, which adopts it. If that hand-off ever regressed - the manager releasing
    # the stream without anyone taking it over - the reader would be reading through a
    # freed stream and the FileInputStream would be reported as leaked at shutdown.
    # Reading the source twice proves the stream is still ours and still rewindable.
    first = reader.getSourceBytes()
    second = reader.getSourceBytes()

    assert first == second
    assert first[:4] == _MAGIC

#==================================================================================================

def test_output_bytes_need_an_in_memory_writer(tmp_path):
    manager = yup.ImageFormatManager()
    manager.registerFormat(YupRawFormat())

    # The manager hands the format a file stream, so this writer is not in-memory.
    writer = manager.createWriterFor(yup.File(str(tmp_path / "file_backed.yupr")))
    assert writer is not None

    with pytest.raises(ValueError):
        writer.getOutputBytes()

    del writer
