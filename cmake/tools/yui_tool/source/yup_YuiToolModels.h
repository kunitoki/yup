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

#include <yup_gui_markup/yup_gui_markup.h>

#include <functional>
#include <memory>
#include <vector>

//==============================================================================
/** The models the documents bind to.

    The children of a native JSON or YAML DataTree are the models the application
    sets with YuiDocument::setModel. Root properties belong to the editor.

    The values stay live: the preview changes them with setValue, reads them back with toJson,
    and hears about the ones the interface writes through onValueChanged.
*/
class YuiToolModels : private yup::DataTreeListener
{
public:
    YuiToolModels() = default;
    ~YuiToolModels() override;

    /** Reads the models of a file given on the command line, failing with what to print when it can't. */
    yup::Result load (const yup::String& path);

    /** Reads the models of a file, failing with the reason when it can't. */
    yup::Result loadFile (const yup::File& file);

    /** Loads the sole sibling models file, if present. */
    yup::Result loadBeside (const yup::File& document);

    /** Binds an already constructed models tree, including inferred samples. */
    yup::Result loadTree (const yup::DataTree& models);

    /** Returns the live models and editor metadata. */
    const yup::DataTree& getRoot() const noexcept { return root; }

    /** Serializes the live tree in the original file format, or returns empty if not loaded. */
    yup::String toFileText() const;

    /** Sets the models on a document, which they must outlive. */
    void attachTo (yup::YuiDocument& document) const;

    /** Changes the value of a property of a model, returning false when neither exists. */
    bool setValue (const yup::String& model, const yup::String& property, const yup::var& value);

    /** Returns compact live values for the editor and agent, not for persistence. */
    yup::var toJson() const;

    /** Called with the model, the property and the value when the interface changes a value. */
    std::function<void (const yup::String&, const yup::String&, const yup::var&)> onValueChanged;

private:
    void propertyChanged (yup::DataTree& tree, const yup::Identifier& property) override;

    yup::DataTree root;
    std::vector<std::unique_ptr<yup::DataTreeBindingProvider>> providers;
    bool yaml = false;
    bool isSettingValue = false;
};

/** Finds the sibling JSON or YAML file, returning the default JSON path when neither exists. */
yup::Result findYuiToolModelsFile (const yup::File& document, yup::File& file);
