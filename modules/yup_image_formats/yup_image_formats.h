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

/*
  ==============================================================================

  BEGIN_YUP_MODULE_DECLARATION

    ID:                 yup_image_formats
    vendor:             yup
    version:            3.0.0
    name:               YUP Image Formats
    description:        CPU pixel buffers, image metadata and still and animated image codecs.
    website:            https://github.com/kunitoki/yup
    license:            ISC

    dependencies:       yup_core yup_simd
    optionalDeps:       libpng libjpeg libwebp libgif libtiff
    searchpaths:        native

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_IMAGE_FORMATS_H_INCLUDED

#include <yup_core/yup_core.h>
#include <yup_simd/yup_simd.h>

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#include <vector>

//==============================================================================
/** Config: YUP_IMAGE_FORMAT_BMP

    Enable BMP image format support.
*/
#ifndef YUP_IMAGE_FORMAT_BMP
#define YUP_IMAGE_FORMAT_BMP 1
#endif

/** Config: YUP_IMAGE_FORMAT_PPM

    Enable PPM/PGM/PBM image format support.
*/
#ifndef YUP_IMAGE_FORMAT_PPM
#define YUP_IMAGE_FORMAT_PPM 1
#endif

/**
    Config: YUP_IMAGE_FORMAT_TGA

    Enable TGA (Truevision TARGA) image format support (read and write).
    This format has no external dependency.
*/
#ifndef YUP_IMAGE_FORMAT_TGA
#define YUP_IMAGE_FORMAT_TGA 1
#endif

/** Config: YUP_IMAGE_FORMAT_PNG

    Enable PNG image format support.
*/
#ifndef YUP_IMAGE_FORMAT_PNG
#if YUP_MODULE_AVAILABLE_libpng
#define YUP_IMAGE_FORMAT_PNG 1
#endif
#endif

/** Config: YUP_IMAGE_FORMAT_JPEG

    Enable JPEG image format support.
*/
#ifndef YUP_IMAGE_FORMAT_JPEG
#if YUP_MODULE_AVAILABLE_libjpeg
#define YUP_IMAGE_FORMAT_JPEG 1
#endif
#endif

/** Config: YUP_IMAGE_FORMAT_WEBP

    Enable WebP image format support.
*/
#ifndef YUP_IMAGE_FORMAT_WEBP
#if YUP_MODULE_AVAILABLE_libwebp
#define YUP_IMAGE_FORMAT_WEBP 1
#endif
#endif

/** Config: YUP_IMAGE_FORMAT_GIF

    Enable GIF image format support (read and write, including animation).
    Requires libgif (YUP_MODULE_AVAILABLE_libgif).
*/
#ifndef YUP_IMAGE_FORMAT_GIF
#if YUP_MODULE_AVAILABLE_libgif
#define YUP_IMAGE_FORMAT_GIF 1
#endif
#endif

/** Config: YUP_IMAGE_FORMAT_TIFF

    Enable TIFF image format support (read and write, including multi-page TIFF).
    Requires libtiff (YUP_MODULE_AVAILABLE_libtiff).
*/
#ifndef YUP_IMAGE_FORMAT_TIFF
#if YUP_MODULE_AVAILABLE_libtiff
#define YUP_IMAGE_FORMAT_TIFF 1
#endif
#endif

//==============================================================================

#if YUP_IMAGE_FORMAT_PNG && ! YUP_MODULE_AVAILABLE_libpng
#undef YUP_IMAGE_FORMAT_PNG
#define YUP_IMAGE_FORMAT_PNG 0
#endif

#if YUP_IMAGE_FORMAT_JPEG && ! YUP_MODULE_AVAILABLE_libjpeg
#undef YUP_IMAGE_FORMAT_JPEG
#define YUP_IMAGE_FORMAT_JPEG 0
#endif

#if YUP_IMAGE_FORMAT_WEBP && ! YUP_MODULE_AVAILABLE_libwebp
#undef YUP_IMAGE_FORMAT_WEBP
#define YUP_IMAGE_FORMAT_WEBP 0
#endif

#if YUP_IMAGE_FORMAT_GIF && ! YUP_MODULE_AVAILABLE_libgif
#undef YUP_IMAGE_FORMAT_GIF
#define YUP_IMAGE_FORMAT_GIF 0
#endif

#if YUP_IMAGE_FORMAT_TIFF && ! YUP_MODULE_AVAILABLE_libtiff
#undef YUP_IMAGE_FORMAT_TIFF
#define YUP_IMAGE_FORMAT_TIFF 0
#endif

#include "imaging/yup_ImagePixelData.h"
#include "imaging/yup_ImageMetadata.h"
#include "imaging/yup_ImageFormat.h"
#include "imaging/yup_ImageFormatReader.h"
#include "imaging/yup_ImageFormatWriter.h"
#include "imaging/yup_ImageFormatManager.h"

//==============================================================================
#if YUP_IMAGE_FORMAT_BMP
#include "formats/yup_BmpImageFormat.h"
#endif

#if YUP_IMAGE_FORMAT_PPM
#include "formats/yup_PpmImageFormat.h"
#endif

#if YUP_IMAGE_FORMAT_TGA
#include "formats/yup_TgaImageFormat.h"
#endif

#if YUP_IMAGE_FORMAT_PNG
#include "formats/yup_PngImageFormat.h"
#endif

#if YUP_IMAGE_FORMAT_JPEG
#include "formats/yup_JpegImageFormat.h"
#endif

#if YUP_IMAGE_FORMAT_WEBP
#include "formats/yup_WebPImageFormat.h"
#endif

#if YUP_IMAGE_FORMAT_GIF
#include <libgif/libgif.h>
#include "formats/yup_GifImageFormat.h"
#endif

#if YUP_IMAGE_FORMAT_TIFF
#include "formats/yup_TiffImageFormat.h"
#endif
