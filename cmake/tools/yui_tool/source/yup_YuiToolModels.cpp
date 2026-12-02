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

using namespace yup;

namespace
{

// A list of records is written as an array of objects, each with the values of a record
bool isListOfRecords (const var& value)
{
    const auto* elements = value.getArray();

    return elements != nullptr && ! elements->isEmpty() && std::all_of (elements->begin(), elements->end(), [] (const var& element)
    {
        return element.getDynamicObject() != nullptr;
    });
}

// Makes the tree a provider exposes of an object of a models file: its values as properties, and each of its
// lists as a child holding a child for each record
DataTree makeModelTree (const Identifier& type, const DynamicObject& values)
{
    DataTree tree (type);
    auto transaction = tree.beginTransaction();

    for (const auto& property : values.getProperties())
    {
        if (! isListOfRecords (property.value))
        {
            transaction.setProperty (property.name, property.value);

            // An array with nothing in it is as well a list with no record
            if (const auto* elements = property.value.getArray(); elements != nullptr && elements->isEmpty())
                transaction.addChild (DataTree (property.name));

            continue;
        }

        DataTree list (property.name);

        {
            auto records = list.beginTransaction();

            for (const auto& record : *property.value.getArray())
                records.addChild (makeModelTree ("record", *record.getDynamicObject()));
        }

        transaction.addChild (list);
    }

    return tree;
}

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
        // An array with nothing in it was written as one already
        if (list.getNumChildren() == 0 && tree.hasProperty (list.getType()))
            continue;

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
    for (auto& tree : trees)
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
    var parsed;

    if (const auto result = JSON::parse (file.loadFileAsString(), parsed); result.failed())
        return result;

    return loadValues (parsed);
}

Result YuiToolModels::loadValues (const var& parsed)
{
    const auto* declared = parsed.getDynamicObject();

    if (declared == nullptr)
        return Result::fail ("expected an object with a member for each model");

    for (const auto& model : declared->getProperties())
    {
        // Members starting with $ are for the editors, as the ranges of the models panel of VS Code
        if (model.name.toString().startsWith ("$"))
            continue;

        const auto* properties = model.value.getDynamicObject();

        if (properties == nullptr)
            return Result::fail ("model '" + model.name.toString() + "' must be an object of properties and sample values");

        auto tree = makeModelTree ("model", *properties);
        tree.addListener (this);

        names.add (model.name.toString());
        trees.push_back (tree);
        providers.push_back (std::make_unique<DataTreeBindingProvider> (tree));
    }

    return Result::ok();
}

void YuiToolModels::attachTo (YuiDocument& document) const
{
    for (int index = 0; index < names.size(); ++index)
        document.setModel (names[index], *providers[static_cast<std::size_t> (index)]);
}

bool YuiToolModels::setValue (const String& model, const String& property, const var& value)
{
    const auto index = names.indexOf (model);

    if (index < 0 || property.isEmpty())
        return false;

    const ScopedValueSetter<bool> setting (isSettingValue, true);
    trees[static_cast<std::size_t> (index)].beginTransaction().setProperty (property, value);

    return true;
}

var YuiToolModels::toJson() const
{
    auto* models = new DynamicObject();

    for (int index = 0; index < names.size(); ++index)
    {
        models->setProperty (names[index], writeModelTree (trees[static_cast<std::size_t> (index)]));
    }

    return var (models);
}

void YuiToolModels::propertyChanged (DataTree& tree, const Identifier& property)
{
    if (isSettingValue || onValueChanged == nullptr)
        return;

    for (std::size_t index = 0; index < trees.size(); ++index)
    {
        if (trees[index] == tree)
        {
            onValueChanged (names[static_cast<int> (index)], property.toString(), tree.getProperty (property));
            return;
        }
    }
}

//==============================================================================

File findYuiToolModelsFile (const File& document)
{
    return document.getSiblingFile (document.getFileNameWithoutExtension() + ".models.json");
}
