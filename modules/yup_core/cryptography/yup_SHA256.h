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

namespace yup
{

//==============================================================================
/**
    SHA-256 hash generator.

    Create one of these objects from a block of source data, a stream or a file,
    and it calculates the SHA-256 hash of that data.

    You can retrieve the hash as a raw 32-byte block, or as a 64-digit hex string.

    @see SHA1

    @tags{Core}
*/
class YUP_API SHA256
{
public:
    //==============================================================================
    /** Creates a hash filled with zeros, which is not the hash of an empty block of data. */
    SHA256() noexcept = default;

    //==============================================================================
    /** Creates a hash from a block of raw data. */
    explicit SHA256 (const MemoryBlock& data);

    /** Creates a hash from a block of raw data. */
    SHA256 (const void* data, size_t numBytes);

    /** Creates a hash from the contents of a stream.

        This reads from the stream until it is exhausted, or until maxBytesToRead bytes
        have been read. If maxBytesToRead is negative, the entire stream is read.
    */
    SHA256 (InputStream& input, int64 maxBytesToRead = -1);

    /** Reads a file and creates the hash of its contents.

        If the file can't be opened, the hash is left full of zeros.
    */
    explicit SHA256 (const File& file);

    /** Creates a hash from a UTF-8 buffer, without its null terminator.

        @code SHA256 hash (myString.toUTF8());
        @endcode
    */
    explicit SHA256 (CharPointer_UTF8 utf8Text) noexcept;

    //==============================================================================
    /** Returns the hash as a 32-byte block of data. */
    Span<const uint8> getRawData() const { return result; }

    /** Returns the hash as a 64-digit hex string. */
    String toHexString() const;

    //==============================================================================
    bool operator== (const SHA256&) const noexcept;
    bool operator!= (const SHA256&) const noexcept;

private:
    //==============================================================================
    uint8 result[32] = {};

    YUP_LEAK_DETECTOR (SHA256)
};

} // namespace yup
