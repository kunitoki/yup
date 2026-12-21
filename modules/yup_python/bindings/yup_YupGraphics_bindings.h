/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

#if ! YUP_MODULE_AVAILABLE_yup_graphics
#error This binding file requires adding the yup_graphics module in the project
#else
#include <yup_graphics/yup_graphics.h>
#endif

#include "yup_YupCore_bindings.h"

#include "../utilities/yup_PyBind11Includes.h"
#include "../pybind11/trampoline_self_life_support.h"

namespace yup::Bindings
{

// =================================================================================================

void registerYupGraphicsBindings (pybind11::module_& m);

// =================================================================================================

/*
    Trampoline that lets Python subclasses implement yup::PaintSource.

    Graphics only borrows a PaintSource while setting a paint, so the Python object
    keeps owning it and no ownership crosses into C++.
*/
struct PyPaintSource : yup::PaintSource, pybind11::trampoline_self_life_support
{
    PyPaintSource() = default;

    yup::Size<float> getContentSize() const override
    {
        PYBIND11_OVERRIDE_PURE (yup::Size<float>, yup::PaintSource, getContentSize);
    }

    void paintContent (yup::Graphics& g) override
    {
        pybind11::gil_scoped_acquire gil;

        if (pybind11::function override_ = pybind11::get_override (static_cast<const yup::PaintSource*> (this), "paintContent"); override_)
            override_ (std::addressof (g));
    }
};

// =================================================================================================

} // namespace yup::Bindings
