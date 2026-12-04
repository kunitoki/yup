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
/** Registers the type info of the yup_gui_dialogs component into the registry: `DialogWindow`.

    A type registered before under that name is left in place (see
    ComponentTypeRegistry::registerDefaultTypes).

    The yup_gui_markup module calls it in the applications linking both, so a `.yui` document needs
    no call. Call it to create the dialog by its type name without that module, through the
    ComponentTypeRegistry.

    @see ComponentTypeRegistry, registerBuiltInComponentTypes
*/
YUP_API void registerGuiDialogsComponentTypes();

} // namespace yup
