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

namespace yup
{

//==============================================================================
/** Registers the type infos of the yup_gui_widgets components into the registry: the buttons, `Label`,
    `Slider`, `ComboBox`, `TextEditor`, `ProgressBar`, `ImageComponent`, `ScrollBar`, `Viewport`, the
    list, tree and tab components, `ResizableDivider` and `JoystickComponent`.

    A type registered before under the name of one of them is left in place (see
    ComponentTypeRegistry::registerDefaultTypes).

    The yup_gui_markup module calls it, so a `.yui` document needs no call. Call it to create the
    widgets by their type name without that module, through the ComponentTypeRegistry.

    @see ComponentTypeRegistry, registerBuiltInComponentTypes
*/
YUP_API void registerGuiWidgetsComponentTypes();

} // namespace yup
