/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

#include <yup_image_formats/yup_image_formats.h>

#if defined (YUP_TEST_PYTHON_EXECUTABLE)
#include <yup_python/yup_python.h>
#endif

#if YUP_MODULE_AVAILABLE_yup_graphics || YUP_MODULE_AVAILABLE_yup_rhi || YUP_MODULE_AVAILABLE_rive || YUP_MODULE_AVAILABLE_rive_decoders || defined (YUP_GRAPHICS_H_INCLUDED) || defined (YUP_RHI_H_INCLUDED)
#error Image format consumers must not depend on graphics, RHI or Rive
#endif

int main()
{
#if defined (YUP_TEST_PYTHON_EXECUTABLE)
    PyConfig config;
    PyConfig_InitIsolatedConfig (&config);
    if (PyStatus_Exception (PyConfig_SetBytesString (&config, &config.program_name, YUP_TEST_PYTHON_EXECUTABLE)))
    {
        PyConfig_Clear (&config);
        return 1;
    }

    pybind11::scoped_interpreter interpreter (&config);
    return PyRun_SimpleString (R"py(
import yup

assert yup.__embedded_interpreter__
assert not any(hasattr(yup, name) for name in ("Image", "Color", "GpuDevice", "GpuTexture"))
manager = yup.ImageFormatManager()
manager.registerDefaultFormats()
assert {".png", ".jpg", ".webp", ".gif", ".tiff"} <= set(map(str, manager.getFormatFileExtensions()))
pixels = yup.ImagePixelData(2, 1, yup.PixelFormat.RGBA)
pixels.setPixel(0, 0, 0xff123456)
pixels.setPixel(1, 0, 0x80765432)
output = yup.TemporaryFile(".png")
writer = manager.createWriterFor(output.getFile(), yup.PixelFormat.RGBA, yup.StringPairArray(), 0)
assert writer.writeImage(pixels)
del writer
decoded = manager.createReaderFor(output.getFile()).readImage()
assert decoded.metadata is None
assert decoded.pixels.getPixel(0, 0) == 0xff123456
assert decoded.pixels.getPixel(1, 0) == 0x80765432
del output
)py");
#else
    yup::ImageFormatManager manager;
    manager.registerDefaultFormats();
    const auto extensions = manager.getFormatFileExtensions();
    for (const auto* extension : { ".png", ".jpg", ".webp", ".gif", ".tiff" })
        if (extensions.contains (extension))
            return 1;

    yup::ImagePixelData pixels (2, 1, yup::PixelFormat::RGB);
    pixels.setPixel (0, 0, 0xff123456);
    pixels.setPixel (1, 0, 0xff765432);
    yup::MemoryBlock data;
    {
        yup::PpmImageFormatWriter writer (new yup::MemoryOutputStream (data, false), yup::PixelFormat::RGB);
        if (! writer.writeImage (pixels))
            return 1;
    }

    auto reader = manager.createReaderFor (new yup::MemoryInputStream (data, false));
    if (reader == nullptr)
        return 1;

    const auto decoded = reader->readImage();
    return decoded.isValid() && decoded.metadata == nullptr
                && decoded.pixels->getPixel (0, 0) == 0xff123456
                && decoded.pixels->getPixel (1, 0) == 0xff765432
             ? 0
             : 1;
#endif
}
