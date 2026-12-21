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

#include "yup_YupImage_bindings.h"

namespace yup::Bindings
{

namespace py = pybind11;
using namespace py::literals;

// clang-format off
void registerYupImageBindings (py::module_& m)
{
    // ============================================================================================ yup::PixelFormat

    py::enum_<PixelFormat> (m, "PixelFormat")
        .value ("Grayscale", PixelFormat::Grayscale)
        .value ("RGB", PixelFormat::RGB)
        .value ("RGBA", PixelFormat::RGBA)
        .export_values();

    // ============================================================================================ yup::ImageMetadata

    py::class_<ImageMetadata, ReferenceCountedObjectPtr<ImageMetadata>> (m, "ImageMetadata")
        .def_static ("create", &ImageMetadata::create)
        .def_readwrite ("dpiX", &ImageMetadata::dpiX)
        .def_readwrite ("dpiY", &ImageMetadata::dpiY)
        .def_readwrite ("textEntries", &ImageMetadata::textEntries)
        .def ("hasRawChunk", &ImageMetadata::hasRawChunk, "key"_a)
        .def ("getRawChunk", &ImageMetadata::getRawChunk, "key"_a, py::return_value_policy::reference_internal)
        .def ("setRawChunk", &ImageMetadata::setRawChunk, "key"_a, "data"_a)
        .def ("getOrientation", &ImageMetadata::getOrientation)
        .def ("getCreationDate", &ImageMetadata::getCreationDate)
        .def ("getCameraMake", &ImageMetadata::getCameraMake)
        .def ("getCameraModel", &ImageMetadata::getCameraModel)
        .def ("getGpsCoordinates", [] (const ImageMetadata& self)
        {
            const auto coordinates = self.getGpsCoordinates();
            return py::make_tuple (coordinates.first, coordinates.second);
        })
        .def ("getImageDescription", &ImageMetadata::getImageDescription)
        .def ("getCopyright", &ImageMetadata::getCopyright)
        .def ("getSoftware", &ImageMetadata::getSoftware)
        .def ("__repr__", [] (const ImageMetadata& self)
        {
            String result;
            result
                << Helpers::pythonizeModuleClassName (PythonModuleName, typeid (self).name())
                << "(" << (int) self.textEntries.size() << " text entries, "
                << (int) self.rawChunks.size() << " raw chunks)";
            return result;
        })
    ;

    // ============================================================================================ yup::ImagePixelData

    py::class_<ImagePixelData, ReferenceCountedObjectPtr<ImagePixelData>> (m, "ImagePixelData")
        .def (py::init<int, int, PixelFormat>(), "width"_a, "height"_a, "format"_a = PixelFormat::RGBA)
        .def ("isValid", &ImagePixelData::isValid)
        .def ("duplicate", &ImagePixelData::duplicate)
        .def ("getWidth", &ImagePixelData::getWidth)
        .def ("getHeight", &ImagePixelData::getHeight)
        .def ("getPixelFormat", &ImagePixelData::getPixelFormat)
        .def ("getPixelStride", &ImagePixelData::getPixelStride)
        .def ("getPixel", &ImagePixelData::getPixel, "x"_a, "y"_a)
        .def ("setPixel", &ImagePixelData::setPixel, "x"_a, "y"_a, "color"_a)
        .def ("fill", &ImagePixelData::fill, "color"_a)
        .def ("clear", &ImagePixelData::clear)
        .def ("getRawData", [] (const ImagePixelData& self)
        {
            const auto data = self.getRawData();
            return py::bytes (reinterpret_cast<const char*> (data.data()), data.size());
        })
        .def ("toRGBA", [] (const ImagePixelData& self, bool premultiplyAlpha)
        {
            const auto data = self.toRGBA (premultiplyAlpha);
            return py::bytes (reinterpret_cast<const char*> (data.data()), data.size());
        }, "premultiplyAlpha"_a = true)
    ;

    // ============================================================================================ yup::ImageFormat

    py::class_<ImageFormat, PyImageFormat, py::smart_holder> classImageFormat (m, "ImageFormat");

    py::enum_<ImageFormat::Mode> (classImageFormat, "Mode")
        .value ("forReading", ImageFormat::Mode::forReading)
        .value ("forWriting", ImageFormat::Mode::forWriting)
        .export_values();

    py::class_<ImageFormat::Options> (classImageFormat, "Options")
        .def (py::init<>())
        .def ("withMetadata", &ImageFormat::Options::withMetadata, "parseMetadata"_a)
        .def ("withRawChunks", &ImageFormat::Options::withRawChunks, "parseRawChunks"_a)
        .def_readwrite ("parseMetadata", &ImageFormat::Options::parseMetadata)
        .def_readwrite ("parseRawChunks", &ImageFormat::Options::parseRawChunks)
        .def ("__repr__", [] (const ImageFormat::Options& self)
        {
            String result;
            result << Helpers::pythonizeModuleClassName (PythonModuleName, typeid (self).name())
                   << "(" << (self.parseMetadata ? "metadata" : "no-metadata")
                   << ", " << (self.parseRawChunks ? "raw-chunks" : "no-raw-chunks") << ")";
            return result;
        });

    classImageFormat
        // Constructing a Python-visible ImageFormat creates the PyImageFormat
        // trampoline, so Python subclasses can be instantiated and registered.
        .def (py::init ([] ()
        {
            return std::unique_ptr<ImageFormat> (new PyImageFormat());
        }))
        .def ("getFormatName", &ImageFormat::getFormatName)
        .def ("getFileExtensions", &ImageFormat::getFileExtensions, "mode"_a)
        .def ("canHandleFile", &ImageFormat::canHandleFile, "file"_a, "mode"_a)
        .def ("canHandleStream", &ImageFormat::canHandleStream, "stream"_a, "mode"_a)
        .def ("getPossiblePixelFormats", [] (const ImageFormat& self)
        {
            py::list result;
            for (const auto format : self.getPossiblePixelFormats())
                result.append (py::cast (format));
            return result;
        })
        .def ("isCompressed", &ImageFormat::isCompressed)
        .def ("getQualityOptions", &ImageFormat::getQualityOptions)
    ;

    // ============================================================================================ yup::ImageFormatReader

    py::class_<ImageFormatReader, PyImageFormatReader, py::smart_holder> classImageFormatReader (m, "ImageFormatReader");

    using ReadResult = ImageFormatReader::ReadResult;

    py::class_<ReadResult> (classImageFormatReader, "ReadResult")
        .def (py::init<ImagePixelData::Ptr, ImageMetadata::Ptr>(), "pixels"_a, "metadata"_a = py::none())
        .def_readwrite ("pixels", &ReadResult::pixels)
        .def_readwrite ("metadata", &ReadResult::metadata)
        .def ("isValid", &ReadResult::isValid)
    ;

    const auto resultOrNone = [] (ReadResult result) -> py::object
    {
        return result.isValid() ? py::cast (std::move (result)) : py::none();
    };

    classImageFormatReader
        // Two ways to build a reader, and the difference is who ends up owning the
        // stream. Taking the caller's stream keeps ownership moving in one direction
        // only - the reader adopts it and deletes it, so ImageFormatManager can hand
        // the stream over instead of leaking it. The bytes overload is for readers
        // built from a payload the Python side already has, and owns a private copy.
        //
        // Both always adopt: whether a reader absorbs its stream is a C++ ownership
        // detail that Python has no way to influence, so it is not part of the Python
        // signature.
        .def (py::init ([] (InputStream* sourceStream, const String& formatName)
        {
            return std::unique_ptr<ImageFormatReader> (new PyImageFormatReader (sourceStream, formatName));
        }), "sourceStream"_a, "formatName"_a,
             "Builds a reader around the given stream, taking ownership of it.")
        .def (py::init ([] (py::buffer data, const String& formatName)
        {
            auto info = Helpers::requestContiguousBuffer (data);
            auto* stream = new MemoryInputStream (info.ptr, info.size, true);
            return std::unique_ptr<ImageFormatReader> (new PyImageFormatReader (stream, formatName));
        }), "data"_a, "formatName"_a,
             "Builds a reader over a private copy of the given bytes.")
        .def_static ("readAllBytes", [] (InputStream& stream) -> py::bytes
        {
            MemoryBlock block;
            stream.readIntoMemoryBlock (block);
            return py::bytes (static_cast<const char*> (block.getData()), block.getSize());
        }, "stream"_a)
        .def ("getSourceBytes", [] (PyImageFormatReader& self) -> py::bytes
        {
            const auto bytes = self.readSourceBytes();
            return py::bytes (bytes.data(), bytes.size());
        })
        .def ("getFormatName", &ImageFormatReader::getFormatName)
        .def ("getOptions", &ImageFormatReader::getOptions, py::return_value_policy::reference_internal)
        .def ("readImage", [resultOrNone] (ImageFormatReader& self)
        {
            return resultOrNone (self.readImage());
        })
        .def ("readFrame", [resultOrNone] (ImageFormatReader& self, int frameIndex)
        {
            return resultOrNone (self.readFrame (frameIndex));
        }, "frameIndex"_a)
        .def ("readFrame", [resultOrNone] (ImageFormatReader& self, int frameIndex, const ReadResult* dest) -> py::object
        {
            auto result = dest != nullptr ? *dest : ReadResult {};
            if (! self.readFrame (frameIndex, result))
                return py::none();

            return resultOrNone (std::move (result));
        }, "frameIndex"_a, "dest"_a, "Returns a ReadResult reusing compatible destination pixels, or None on failure.")
        .def ("isAnimated", &ImageFormatReader::isAnimated)
        .def ("getFrameCount", &ImageFormatReader::getFrameCount)
        .def ("getLoopCount", &ImageFormatReader::getLoopCount)
        .def ("getFrameDelayMs", &ImageFormatReader::getFrameDelayMs, "frameIndex"_a)
    ;

    // ============================================================================================ yup::ImageFormatWriter

    py::class_<ImageFormatWriter, PyImageFormatWriter, py::smart_holder> classImageFormatWriter (m, "ImageFormatWriter");

    classImageFormatWriter
        // Python-implemented writers take ownership of the destination stream.
        // The stream is usually the one handed to createWriterFor(); writers
        // constructed with the (formatName, pixelFormat) overload own an
        // internal buffer retrievable through getOutputBytes().
        .def (py::init ([] (OutputStream& stream, const String& formatName, PixelFormat pixelFormat)
        {
            return std::unique_ptr<ImageFormatWriter> (new PyImageFormatWriter (std::addressof (stream), formatName, pixelFormat));
        }), "stream"_a, "formatName"_a, "pixelFormat"_a)
        .def (py::init ([] (const String& formatName, PixelFormat pixelFormat)
        {
            return std::unique_ptr<ImageFormatWriter> (new PyImageFormatWriter (new MemoryOutputStream (256), formatName, pixelFormat));
        }), "formatName"_a, "pixelFormat"_a = PixelFormat::RGBA)
        .def ("writeRawData", [] (PyImageFormatWriter& self, py::buffer data) -> bool
        {
            auto info = Helpers::requestContiguousBuffer (data);
            return self.writeRawData (std::string (static_cast<const char*> (info.ptr), info.size));
        }, "data"_a)
        .def ("flushStream", [] (PyImageFormatWriter& self) { return self.flushStream(); })
        .def ("getOutputBytes", [] (PyImageFormatWriter& self) -> py::bytes
        {
            auto* stream = self.getMemoryOutputStream();
            if (stream == nullptr)
                throw py::value_error ("getOutputBytes() requires an in-memory writer (constructed without a stream)");

            return py::bytes (static_cast<const char*> (stream->getData()), stream->getDataSize());
        })
        .def ("getFormatName", &ImageFormatWriter::getFormatName)
        .def ("getPixelFormat", &ImageFormatWriter::getPixelFormat)
        .def ("writeImage", &ImageFormatWriter::writeImage, "pixels"_a, "metadata"_a = py::none())
        .def ("flush", &ImageFormatWriter::flush)
        .def ("supportsAnimation", &ImageFormatWriter::supportsAnimation)
        .def ("beginAnimation", &ImageFormatWriter::beginAnimation, "loopCount"_a = 0)
        .def ("writeFrame", &ImageFormatWriter::writeFrame, "frame"_a, "delayMs"_a)
        .def ("endAnimation", &ImageFormatWriter::endAnimation)
    ;

#if YUP_IMAGE_FORMAT_BMP
    // ============================================================================================ yup::BmpImageFormat

    py::class_<BmpImageFormat, ImageFormat, py::smart_holder> (m, "BmpImageFormat")
        .def (py::init<>());
#endif

#if YUP_IMAGE_FORMAT_PPM
    // ============================================================================================ yup::PpmImageFormat

    py::class_<PpmImageFormat, ImageFormat, py::smart_holder> (m, "PpmImageFormat")
        .def (py::init<>());
#endif

#if YUP_IMAGE_FORMAT_TGA
    // ============================================================================================ yup::TgaImageFormat

    py::class_<TgaImageFormat, ImageFormat, py::smart_holder> (m, "TgaImageFormat")
        .def (py::init<>());
#endif

#if YUP_IMAGE_FORMAT_PNG
    // ============================================================================================ yup::PngImageFormat

    py::class_<PngImageFormat, ImageFormat, py::smart_holder> (m, "PngImageFormat")
        .def (py::init<>());
#endif

#if YUP_IMAGE_FORMAT_JPEG
    // ============================================================================================ yup::JpegImageFormat

    py::class_<JpegImageFormat, ImageFormat, py::smart_holder> (m, "JpegImageFormat")
        .def (py::init<>());
#endif

#if YUP_IMAGE_FORMAT_WEBP
    // ============================================================================================ yup::WebPImageFormat

    py::class_<WebPImageFormat, ImageFormat, py::smart_holder> (m, "WebPImageFormat")
        .def (py::init<>());
#endif

#if YUP_IMAGE_FORMAT_GIF
    // ============================================================================================ yup::GifImageFormat

    py::class_<GifImageFormat, ImageFormat, py::smart_holder> (m, "GifImageFormat")
        .def (py::init<>());
#endif

#if YUP_IMAGE_FORMAT_TIFF
    // ============================================================================================ yup::TiffImageFormat

    py::class_<TiffImageFormat, ImageFormat, py::smart_holder> (m, "TiffImageFormat")
        .def (py::init<>());
#endif

    // ============================================================================================ yup::ImageFormatManager

    py::enum_<ImageFormatType> (m, "ImageFormatType")
        .value ("bmp", ImageFormatType::bmp)
        .value ("ppm", ImageFormatType::ppm)
        .value ("png", ImageFormatType::png)
        .value ("jpeg", ImageFormatType::jpeg)
        .value ("webp", ImageFormatType::webp)
        .value ("gif", ImageFormatType::gif)
        .value ("tga", ImageFormatType::tga)
        .value ("tiff", ImageFormatType::tiff)
        .value ("all", ImageFormatType::all)
        .export_values();

    py::class_<ImageFormatManager> (m, "ImageFormatManager")
        .def (py::init<>())
        .def ("registerDefaultFormats", &ImageFormatManager::registerDefaultFormats, "types"_a = ImageFormatType::all)
        .def ("registerFormat", [] (ImageFormatManager& self, std::unique_ptr<ImageFormat> format)
        {
            // smart_holder moves ownership out of the Python wrapper; the
            // trampoline self-life-support keeps the wrapper alive so virtual
            // dispatch keeps reaching the Python overrides.
            self.registerFormat (std::move (format));
        }, "format"_a)
        .def ("getFormatFileExtensions", &ImageFormatManager::getFormatFileExtensions)
        .def ("createReaderFor", [] (ImageFormatManager& self, const File& file)
        {
            return self.createReaderFor (file);
        }, "file"_a)
        .def ("createReaderFor", [] (ImageFormatManager& self, const File& file, const ImageFormat::Options& options)
        {
            return self.createReaderFor (file, options);
        }, "file"_a, "options"_a)
        .def ("createWriterFor", [] (ImageFormatManager& self, const File& file)
        {
            return self.createWriterFor (file);
        }, "file"_a)
        .def ("createWriterFor", [] (ImageFormatManager& self, const File& file, PixelFormat pixelFormat, const StringPairArray& metadataValues, int qualityOptionIndex)
        {
            return self.createWriterFor (file, pixelFormat, metadataValues, qualityOptionIndex);
        }, "file"_a, "pixelFormat"_a, "metadataValues"_a, "qualityOptionIndex"_a)
    ;
}
// clang-format on

} // namespace yup::Bindings
