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

#pragma once

namespace yup::detail
{

/* Decodes the image a source is: a `data:image/...;base64,...` URI, or else the file it names, read through the document
   of a component. */
inline ResultValue<Image> loadSourceImage (const Component* component, const String& source)
{
    if (! source.startsWithIgnoreCase ("data:image/"))
    {
        const auto bytes = ComponentDocument::readAssetFor (component, source);
        if (! bytes.has_value())
            return makeResultValueFail ("the file '" + source + "' can't be read");

        return Image::loadFromData (bytes->asBytes());
    }

    MemoryOutputStream decoded;
    const auto marker = source.indexOfIgnoreCase ("base64,");

    if (marker < 0 || ! Base64::convertFromBase64 (decoded, source.substring (marker + 7).trim()))
        return makeResultValueFail ("the data URI is not base64");

    return Image::loadFromData ({ static_cast<const uint8*> (decoded.getData()), decoded.getDataSize() });
}

/* Parses the SVG a source is: its text, or else the file it names, read through the document of a component. The images
   such a file names are looked for in its folder, when it has one. */
inline ResultValue<std::shared_ptr<Drawable>> loadSourceSvg (const Component* component, const String& source, bool isText)
{
    auto text = source;
    Drawable::ParseOptions options;

    if (! isText)
    {
        const auto bytes = ComponentDocument::readAssetFor (component, source);
        if (! bytes.has_value())
            return makeResultValueFail ("the file '" + source + "' can't be read");

        text = String::createStringFromData (bytes->getData(), static_cast<int> (bytes->getSize()));
        options.baseDirectory = ComponentDocument::getAssetFileFor (component, source).getParentDirectory();
    }

    auto drawable = std::make_shared<Drawable>();
    if (! drawable->parseSVG (text, options))
        return makeResultValueFail ("the SVG can't be parsed");

    return makeResultValueOk (std::move (drawable));
}

} // namespace yup::detail
