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

#include "yup_YuiToolModels.h"
#include <yup_yaml/yup_yaml.h>

using namespace yup;

namespace
{

var writeModelTree (const DataTree& tree)
{
    auto* values = new DynamicObject();

    for (int index = 0; index < tree.getNumProperties(); ++index)
    {
        const auto name = tree.getPropertyName (index);
        values->setProperty (name, tree.getProperty (name));
    }

    for (const auto& list : tree)
    {
        Array<var> records;

        for (const auto& record : list)
            records.add (writeModelTree (record));

        values->setProperty (list.getType(), var (records));
    }

    return var (values);
}

} // namespace

//==============================================================================

YuiToolModels::~YuiToolModels()
{
    for (auto tree : root)
        tree.removeListener (this);
}

Result YuiToolModels::load (const String& path)
{
    const auto file = File::getCurrentWorkingDirectory().getChildFile (path);

    if (! file.existsAsFile())
        return Result::fail ("can't read '" + path + "'");

    if (const auto result = loadFile (file); result.failed())
        return Result::fail (file.getFullPathName() + ": error: " + result.getErrorMessage());

    return Result::ok();
}

Result YuiToolModels::loadFile (const File& file)
{
    const auto isYaml = file.hasFileExtension ("yaml");
    if (! isYaml && ! file.hasFileExtension ("json"))
        return Result::fail ("expected a .json or .yaml models file");

    const auto text = file.loadFileAsString();
    var parsed;

    if (const auto result = isYaml ? YAML::parse (text, parsed) : JSON::parse (text, parsed); result.failed())
        return result;

    const auto models = YuiDocument::parseModels (parsed);
    if (models.failed())
        return Result::fail (models.getErrorMessage());

    if (const auto result = loadTree (models.getValue()); result.failed())
        return result;

    yaml = isYaml;
    return Result::ok();
}

Result YuiToolModels::loadBeside (const File& document)
{
    File file;
    if (const auto result = findYuiToolModelsFile (document, file); result.failed())
        return result;

    return file.existsAsFile() ? load (file.getFullPathName()) : Result::ok();
}

Result YuiToolModels::loadTree (const DataTree& models)
{
    if (root.isValid())
        return Result::fail ("models already loaded");

    root = models;

    for (auto tree : root)
    {
        tree.addListener (this);
        providers.push_back (std::make_unique<DataTreeBindingProvider> (tree));
    }

    return Result::ok();
}

String YuiToolModels::toFileText() const
{
    if (! root.isValid())
        return {};

    const auto data = root.createJson();
    return (yaml ? YAML::toString (data) : JSON::toString (data)) + "\n";
}

void YuiToolModels::attachTo (YuiDocument& document) const
{
    for (int index = 0; index < root.getNumChildren(); ++index)
        document.setModel (root.getChild (index).getType().toString(), *providers[static_cast<std::size_t> (index)]);
}

bool YuiToolModels::setValue (const String& model, const String& property, const var& value)
{
    auto tree = root.getChildWithName (model);

    if (! tree.isValid() || property.isEmpty() || ! tree.hasProperty (property))
        return false;

    const ScopedValueSetter<bool> setting (isSettingValue, true);
    tree.beginTransaction().setProperty (property, value);

    return true;
}

var YuiToolModels::toJson() const
{
    auto* models = new DynamicObject();

    for (const auto& tree : root)
        models->setProperty (tree.getType(), writeModelTree (tree));

    return var (models);
}

void YuiToolModels::propertyChanged (DataTree& tree, const Identifier& property)
{
    if (isSettingValue || onValueChanged == nullptr)
        return;

    if (tree.getParent() == root)
        onValueChanged (tree.getType().toString(), property.toString(), tree.getProperty (property));
}

//==============================================================================

Result findYuiToolModelsFile (const File& document, File& file)
{
    file = document.withFileExtension (".models.json");
    const auto yaml = document.withFileExtension (".models.yaml");
    if (yaml.existsAsFile())
    {
        if (file.existsAsFile())
            return Result::fail ("ambiguous models: '" + file.getFullPathName() + "' and '" + yaml.getFullPathName() + "'");

        file = yaml;
    }

    return Result::ok();
}
