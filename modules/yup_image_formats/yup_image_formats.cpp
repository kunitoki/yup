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

#ifdef YUP_IMAGE_FORMATS_H_INCLUDED
/* When you add this cpp file to your project, you mustn't include it in a file where you've
   already included any other headers - just put it inside a file on its own, possibly with your config
   flags preceding it, but don't include anything else. That also includes avoiding any automatic prefix
   header files that the compiler may be using.
*/
#error "Incorrect use of YUP cpp file"
#endif

#include "yup_image_formats.h"

#include <algorithm>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>

#include "imaging/yup_ImagePixelData.cpp"
#include "imaging/yup_ImageMetadata.cpp"
#include "imaging/yup_ImageFormat.cpp"
#include "imaging/yup_ImageFormatReader.cpp"
#include "imaging/yup_ImageFormatWriter.cpp"
#include "imaging/yup_ImageFormatManager.cpp"

//==============================================================================
#if YUP_IMAGE_FORMAT_BMP
#include "formats/yup_BmpImageFormat.cpp"
#endif

#if YUP_IMAGE_FORMAT_PPM
#include "formats/yup_PpmImageFormat.cpp"
#endif

#if YUP_IMAGE_FORMAT_TGA
#include "formats/yup_TgaImageFormat.cpp"
#endif

#if YUP_IMAGE_FORMAT_PNG
#include <libpng/libpng.h>
#include <zlib/zlib.h>
#include "formats/yup_PngImageFormat.cpp"
#endif

#if YUP_IMAGE_FORMAT_JPEG
#include <libjpeg/libjpeg.h>
#include "formats/yup_JpegImageFormat.cpp"
#endif

#if YUP_IMAGE_FORMAT_WEBP
#include <libwebp/libwebp.h>
#include "formats/yup_WebPImageFormat.cpp"
#endif

#if YUP_IMAGE_FORMAT_GIF
#include "formats/yup_GifImageFormat.cpp"
#endif

#if YUP_IMAGE_FORMAT_TIFF
#include <libtiff/libtiff.h>
#include "formats/yup_TiffImageFormat.cpp"
#endif
