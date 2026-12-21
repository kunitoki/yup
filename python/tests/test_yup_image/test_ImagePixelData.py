import pytest

import yup

#==================================================================================================

@pytest.mark.parametrize("format, raw", [
    (yup.PixelFormat.Grayscale, b"\xff"),
    (yup.PixelFormat.RGB, b"\xff\xff\xff"),
    (yup.PixelFormat.RGBA, b"\xff\xff\xff\x80"),
])
def test_pixel_bytes(format, raw):
    pixels = yup.ImagePixelData(1, 1, format)
    pixels.setPixel(0, 0, 0x80FFFFFF)
    assert pixels.getRawData() == raw
    if format == yup.PixelFormat.RGBA:
        assert pixels.getPixel(0, 0) == 0x80FFFFFF
        assert pixels.toRGBA(False) == raw
        assert pixels.toRGBA() == b"\x80\x80\x80\x80"
    else:
        assert pixels.getPixel(0, 0) == 0xFFFFFFFF
        assert pixels.toRGBA() == b"\xff\xff\xff\xff"

def test_pixel_bounds_and_snapshot():
    with pytest.raises(ValueError):
        yup.ImagePixelData(0, 1)

    pixels = yup.ImagePixelData(2, 1)
    with pytest.raises(IndexError):
        pixels.setPixel(2, 0, 0)
    with pytest.raises(IndexError):
        pixels.getPixel(0, -1)

    pixels.fill(0xFF123456)
    snapshot = pixels.duplicate()
    pixels.clear()
    assert pixels.getPixel(1, 0) == 0
    assert snapshot.getPixel(1, 0) == 0xFF123456
