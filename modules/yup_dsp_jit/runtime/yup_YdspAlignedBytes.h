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

namespace detail
{

//==============================================================================
/** Zeroed byte storage whose first byte sits on a
    ydspStateAlignmentBytes boundary, which the state layout and
    the widened stream loops assume of the memory the graph hands a kernel. */
class YdspAlignedBytes
{
public:
    YdspAlignedBytes() = default;

    YdspAlignedBytes (YdspAlignedBytes&& other) noexcept
        : storage (std::move (other.storage))
        , alignedData (other.alignedData)
        , numAlignedBytes (other.numAlignedBytes)
    {
        other.alignedData = nullptr;
        other.numAlignedBytes = 0;
    }

    YdspAlignedBytes& operator= (YdspAlignedBytes&& other) noexcept
    {
        if (this != &other)
        {
            storage = std::move (other.storage);
            alignedData = other.alignedData;
            numAlignedBytes = other.numAlignedBytes;
            other.alignedData = nullptr;
            other.numAlignedBytes = 0;
        }

        return *this;
    }

    void resize (size_t numBytes)
    {
        storage.assign (numBytes + static_cast<size_t> (ydspStateAlignmentBytes - 1), 0);
        alignedData = snapPointerToAlignment (storage.data(), static_cast<size_t> (ydspStateAlignmentBytes));
        numAlignedBytes = numBytes;
    }

    void fillWithZeros() noexcept { std::fill (storage.begin(), storage.end(), uint8_t (0)); }

    uint8_t* data() noexcept { return alignedData; }
    const uint8_t* data() const noexcept { return alignedData; }
    size_t size() const noexcept { return numAlignedBytes; }

private:
    std::vector<uint8_t> storage;
    uint8_t* alignedData = nullptr;
    size_t numAlignedBytes = 0;

    YUP_DECLARE_NON_COPYABLE (YdspAlignedBytes)
};

} // namespace detail

} // namespace yup
