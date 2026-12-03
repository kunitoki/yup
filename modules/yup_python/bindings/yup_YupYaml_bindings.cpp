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

#include "yup_YupYaml_bindings.h"

#include "../utilities/yup_PythonInterop.h"

//==============================================================================

namespace yup::Bindings
{

namespace py = pybind11;
using namespace py::literals;

void registerYupYamlBindings (py::module_& m)
{
    // clang-format off

    // ============================================================================================ yup::YAML

    py::class_<YAML> classYAML (m, "YAML");
    py::class_<YAML::FormatOptions> classYAMLFormatOptions (classYAML, "FormatOptions");

    Helpers::makeArithmeticEnum<YAML::Spacing> (classYAML, "Spacing")
        .value ("none", YAML::Spacing::none)
        .value ("singleLine", YAML::Spacing::singleLine)
        .value ("multiLine", YAML::Spacing::multiLine)
        .export_values();

    classYAMLFormatOptions
        .def (py::init<>())
        .def ("withSpacing", &YAML::FormatOptions::withSpacing, "spacing"_a)
        .def ("withMaxDecimalPlaces", &YAML::FormatOptions::withMaxDecimalPlaces, "maxDecimalPlaces"_a)
        .def ("withIndentLevel", &YAML::FormatOptions::withIndentLevel, "indentLevel"_a)
        .def ("getSpacing", &YAML::FormatOptions::getSpacing)
        .def ("getMaxDecimalPlaces", &YAML::FormatOptions::getMaxDecimalPlaces)
        .def ("getIndentLevel", &YAML::FormatOptions::getIndentLevel);

    classYAML
        .def_static ("parse", py::overload_cast<const String&> (&YAML::parse), "text"_a)
        .def_static ("parse", py::overload_cast<const File&> (&YAML::parse), "file"_a)
        .def_static ("parseWithResult", [] (const String& text)
        {
            var parsedResult;
            auto result = YAML::parse (text, parsedResult);

            return py::make_tuple (result, parsedResult);
        }, "text"_a)
        .def_static ("fromString", &YAML::fromString, "text"_a)
        .def_static ("toString", py::overload_cast<const var&, bool, int> (&YAML::toString), "objectToFormat"_a, "allOnOneLine"_a = false, "maximumDecimalPlaces"_a = 15)
        .def_static ("toString", py::overload_cast<const var&, const YAML::FormatOptions&> (&YAML::toString), "objectToFormat"_a, "formatOptions"_a)
        .def_static ("escapeString", &YAML::escapeString, "text"_a);

    // clang-format on
}

} // namespace yup::Bindings
