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

class SHA256Processor
{
public:
    SHA256Processor() noexcept = default;

    void update (const void* data, size_t numBytes) noexcept
    {
        auto* bytes = static_cast<const uint8*> (data);
        totalBytes += numBytes;

        while (numBytes > 0)
        {
            const auto numToCopy = jmin (numBytes, sizeof (block) - blockSize);
            std::memcpy (block + blockSize, bytes, numToCopy);

            blockSize += numToCopy;
            bytes += numToCopy;
            numBytes -= numToCopy;

            if (blockSize == sizeof (block))
            {
                processBlock();
                blockSize = 0;
            }
        }
    }

    void update (InputStream& input, int64 numBytesToRead)
    {
        if (numBytesToRead < 0)
            numBytesToRead = std::numeric_limits<int64>::max();

        uint8 buffer[4096];

        while (numBytesToRead > 0)
        {
            const auto bytesRead = input.read (buffer, (int) jmin (numBytesToRead, (int64) sizeof (buffer)));
            if (bytesRead <= 0)
                break;

            update (buffer, (size_t) bytesRead);
            numBytesToRead -= bytesRead;
        }
    }

    void finish (uint8* result) noexcept
    {
        const auto numBits = totalBytes * 8;

        block[blockSize++] = 0x80;

        // The length takes the last 8 bytes of a block: without room for it, it goes in one more
        if (blockSize > lengthOffset)
        {
            zeromem (block + blockSize, sizeof (block) - blockSize);
            processBlock();
            blockSize = 0;
        }

        zeromem (block + blockSize, lengthOffset - blockSize);

        for (int i = 0; i < 8; ++i)
            block[lengthOffset + i] = (uint8) (numBits >> (56 - i * 8));

        processBlock();

        for (int i = 0; i < 8; ++i)
        {
            const auto word = ByteOrder::swapIfLittleEndian (state[i]);
            std::memcpy (result + i * 4, &word, 4);
        }
    }

private:
    void processBlock() noexcept
    {
        static constexpr uint32 constants[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        };

        uint32 words[64];

        for (int i = 0; i < 16; ++i)
            words[i] = ByteOrder::bigEndianInt (block + i * 4);

        for (int i = 16; i < 64; ++i)
        {
            const auto sigma0 = std::rotr (words[i - 15], 7) ^ std::rotr (words[i - 15], 18) ^ (words[i - 15] >> 3);
            const auto sigma1 = std::rotr (words[i - 2], 17) ^ std::rotr (words[i - 2], 19) ^ (words[i - 2] >> 10);

            words[i] = words[i - 16] + sigma0 + words[i - 7] + sigma1;
        }

        uint32 s[8];
        std::memcpy (s, state, sizeof (s));

        for (int i = 0; i < 64; ++i)
        {
            const auto sum1 = std::rotr (s[4], 6) ^ std::rotr (s[4], 11) ^ std::rotr (s[4], 25);
            const auto choice = (s[4] & s[5]) ^ (~s[4] & s[6]);
            const auto temp1 = s[7] + sum1 + choice + constants[i] + words[i];

            const auto sum0 = std::rotr (s[0], 2) ^ std::rotr (s[0], 13) ^ std::rotr (s[0], 22);
            const auto majority = (s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]);
            const auto temp2 = sum0 + majority;

            s[7] = s[6];
            s[6] = s[5];
            s[5] = s[4];
            s[4] = s[3] + temp1;
            s[3] = s[2];
            s[2] = s[1];
            s[1] = s[0];
            s[0] = temp1 + temp2;
        }

        for (int i = 0; i < 8; ++i)
            state[i] += s[i];
    }

    static constexpr size_t lengthOffset = 56;

    uint32 state[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    uint8 block[64];
    size_t blockSize = 0;
    uint64 totalBytes = 0;

    YUP_DECLARE_NON_COPYABLE (SHA256Processor)
};

//==============================================================================
SHA256::SHA256 (const MemoryBlock& data)
    : SHA256 (data.getData(), data.getSize())
{
}

SHA256::SHA256 (const void* data, size_t numBytes)
{
    SHA256Processor processor;
    processor.update (data, numBytes);
    processor.finish (result);
}

SHA256::SHA256 (InputStream& input, int64 maxBytesToRead)
{
    SHA256Processor processor;
    processor.update (input, maxBytesToRead);
    processor.finish (result);
}

SHA256::SHA256 (const File& file)
{
    FileInputStream input (file);

    if (input.getStatus().failed())
        return;

    SHA256Processor processor;
    processor.update (input, -1);
    processor.finish (result);
}

SHA256::SHA256 (CharPointer_UTF8 utf8Text) noexcept
    : SHA256 (utf8Text.getAddress(), utf8Text.sizeInBytes() - 1)
{
    jassert (utf8Text.getAddress() != nullptr);
}

String SHA256::toHexString() const
{
    return String::toHexString (result, sizeof (result), 0);
}

bool SHA256::operator== (const SHA256& other) const noexcept { return std::memcmp (result, other.result, sizeof (result)) == 0; }

bool SHA256::operator!= (const SHA256& other) const noexcept { return ! operator== (other); }

} // namespace yup
