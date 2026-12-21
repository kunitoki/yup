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

#include "yup_YuiCommands.h"

#include <yup_gui_markup/yup_gui_markup.h>

#include <algorithm>
#include <iostream>
#include <map>

using namespace yup;

int runYuiImportSvgCommand (int argc, char** argv)
{
    const auto workingDirectory = File::getCurrentWorkingDirectory();
    File input;
    File output;
    YuiSvgImporter::Options options;
    StringArray selected;
    bool listGroups = false;
    bool inspect = false;
    String imageFolder;

    for (int i = 2; i < argc; ++i)
    {
        const String argument (argv[i]);

        if (const auto* path = readYuiToolOption (argc, argv, i, "--output"))
        {
            output = workingDirectory.getChildFile (path);
        }
        else if (const auto* name = readYuiToolOption (argc, argv, i, "--name"))
        {
            options.name = name;
        }
        else if (argument == "--list-groups")
        {
            listGroups = true;
        }
        else if (argument == "--inspect-svg")
        {
            inspect = true;
        }
        else if (const auto* folder = readYuiToolOption (argc, argv, i, "--image-folder"))
        {
            imageFolder = folder;
            if (imageFolder.isEmpty() || imageFolder.startsWithChar ('/') || imageFolder.endsWithChar ('/')
                || imageFolder.contains ("//") || ! imageFolder.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-/"))
            {
                std::cerr << "--image-folder requires a relative folder of letters, digits, '_' and '-'\n";
                return 2;
            }
        }
        else if (const auto* key = readYuiToolOption (argc, argv, i, "--component-group"))
        {
            selected.addIfNotAlreadyThere (key);
        }
        else if (argument == "--color-properties")
        {
            options.colorProperties = true;
        }
        else if (input == File() && ! argument.startsWithChar ('-'))
        {
            input = workingDirectory.getChildFile (argument);
        }
        else
        {
            std::cerr << "invalid argument: " << argv[i] << "\n";
            return 2;
        }
    }

    if (input == File())
    {
        std::cerr << "Importing requires an input file: import-svg <input.svg>\n";
        return 2;
    }

    if (! input.existsAsFile())
    {
        std::cerr << "can't read '" << input.getFullPathName() << "'\n";
        return 2;
    }

    if ((listGroups || inspect) && (output != File() || ! selected.isEmpty() || imageFolder.isNotEmpty() || (listGroups && inspect)))
    {
        std::cerr << "Use either --list-groups or --inspect-svg without conversion options\n";
        return 2;
    }

    const auto document = SVGParser::parse (input);
    if (document == nullptr)
    {
        std::cerr << input.getFullPathName() << ": error: not an SVG\n";
        return 1;
    }

    Array<var> images;
    std::map<String, String> imageNames;
    if (inspect || imageFolder.isNotEmpty())
    {
        options.imageSource = [&] (const String& uri) -> String
        {
            const auto comma = uri.indexOfChar (',');
            if (comma < 0 || ! uri.substring (0, comma).endsWithIgnoreCase (";base64"))
                return {};

            auto extension = uri.upToFirstOccurrenceOf (";", false, false).fromFirstOccurrenceOf ("/", false, false).toLowerCase();
            if (extension == "jpeg")
                extension = "jpg";

            static const StringArray formats { "png", "jpg", "gif", "webp", "bmp" };
            if (! formats.contains (extension))
                return {};

            const auto payload = uri.substring (comma + 1).trim();
            const auto [entry, added] = imageNames.try_emplace (payload);
            if (added)
            {
                entry->second = "image" + String (static_cast<int> (imageNames.size())) + "." + extension;
                if (inspect)
                    images.add (var::object ({ { "name", entry->second }, { "data", payload } }));
            }

            return inspect ? entry->second : imageFolder + "/" + entry->second;
        };
    }

    std::vector<YuiSvgImporter::Group> groups;
    if (listGroups || inspect || ! selected.isEmpty())
        groups = YuiSvgImporter::getGroups (*document, options.name);

    if (listGroups || inspect)
    {
        Array<var> records;
        for (const auto& group : groups)
            records.add (var::object ({ { "key", group.key }, { "label", group.label }, { "name", group.name } }));

        // Visit only the images the drawing uses, in the same order as conversion.
        if (inspect)
            YuiSvgImporter::importSvg (*document, options);

        const auto result = inspect ? var::object ({ { "groups", var (records) }, { "images", var (images) } }) : var (records);
        std::cout << JSON::toString (result).toStdString() << "\n";
        return 0;
    }

    const auto drawingText = [&] (const YuiSvgImporter::ImportResult& result)
    {
        for (const auto& warning : result.warnings)
            std::cerr << input.getFullPathName() << ": warning: " << options.name << ": " << warning << "\n";

        return result.toText();
    };

    auto text = drawingText (YuiSvgImporter::importSvg (*document, options));
    for (const auto& key : selected)
    {
        const auto group = std::find_if (groups.begin(), groups.end(), [&] (const auto& item) { return item.key == key; });
        if (group == groups.end())
        {
            std::cerr << input.getFullPathName() << ": error: unknown SVG group " << key << "\n";
            return 1;
        }

        options.name = group->name + "Face";
        const auto face = YuiSvgImporter::importGroup (*document, key, options);
        if (! face.wasOk())
        {
            std::cerr << input.getFullPathName() << ": error: no artwork in " << group->label << "\n";
            return 1;
        }

        const DataTree body ("Component", { { "drawing", options.name } });
        const DataTree component ("component", { { "name", group->name }, { "base", "Component" } }, { body });
        text << "\n" << drawingText (face) << "\n" << YuiWriter::write (component);
    }

    if (! selected.isEmpty())
    {
        const auto parsed = YuiParser::parse (text);
        if (! parsed.wasOk())
        {
            std::cerr << DataTreeDiagnostic::join (parsed.diagnostics) << "\n";
            return 1;
        }
    }

    if (output == File())
    {
        std::cout << text.toStdString();
        return 0;
    }

    if (! output.replaceWithText (text, false, false, "\n"))
    {
        std::cerr << "can't write '" << output.getFullPathName() << "'\n";
        return 2;
    }

    return 0;
}
