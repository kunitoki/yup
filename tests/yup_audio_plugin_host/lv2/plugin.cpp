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

#include <lv2/atom/atom.h>
#include <lv2/core/lv2.h>
#include <lv2/state/state.h>
#include <lv2/urid/urid.h>
#include <cstring>

struct TestLV2
{
    float* ports[3] {};
    int32_t blocks = 0;
    LV2_URID key = 0, type = 0;

    static LV2_Handle create (const LV2_Descriptor*, double, const char*, const LV2_Feature* const* features)
    {
        for (; features && *features; ++features)
        {
            if (std::strcmp ((*features)->URI, LV2_URID__map) != 0)
                continue;
            auto* map = static_cast<LV2_URID_Map*> ((*features)->data);
            auto* self = new TestLV2;
            self->key = map->map (map->handle, "urn:yup:blocks");
            self->type = map->map (map->handle, LV2_ATOM__Int);
            return self;
        }
        return nullptr;
    }

    static LV2_State_Status save (LV2_Handle h, LV2_State_Store_Function store, LV2_State_Handle data, uint32_t, const LV2_Feature* const*)
    {
        auto& self = *static_cast<TestLV2*> (h);
        return store (data, self.key, &self.blocks, sizeof (self.blocks), self.type, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE);
    }

    static LV2_State_Status restore (LV2_Handle h, LV2_State_Retrieve_Function get, LV2_State_Handle data, uint32_t, const LV2_Feature* const*)
    {
        auto& self = *static_cast<TestLV2*> (h);
        size_t size = 0;
        uint32_t type = 0, flags = 0;
        const auto* value = get (data, self.key, &size, &type, &flags);
        if (! value || size != sizeof (self.blocks) || type != self.type)
            return LV2_STATE_ERR_BAD_TYPE;
        std::memcpy (&self.blocks, value, size);
        return LV2_STATE_SUCCESS;
    }
};

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor (uint32_t index)
{
    static const LV2_State_Interface state { TestLV2::save, TestLV2::restore };
    static const LV2_Descriptor descriptor {
        "urn:yup:test", TestLV2::create,
        [] (LV2_Handle h, uint32_t i, void* p) { static_cast<TestLV2*> (h)->ports[i] = static_cast<float*> (p); },
        nullptr,
        [] (LV2_Handle h, uint32_t n)
        {
            auto& self = *static_cast<TestLV2*> (h);
            for (uint32_t i = 0; i < n; ++i)
                self.ports[1][i] = self.ports[2][i] * *self.ports[0] + static_cast<float> (self.blocks);
            ++self.blocks;
        },
        nullptr,
        [] (LV2_Handle h) { delete static_cast<TestLV2*> (h); },
        [] (const char* uri) -> const void* { return std::strcmp (uri, LV2_STATE__interface) == 0 ? &state : nullptr; }
    };
    return index == 0 ? &descriptor : nullptr;
}
