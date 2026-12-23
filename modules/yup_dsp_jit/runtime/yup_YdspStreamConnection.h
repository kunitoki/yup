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
/** One source feeding one destination stream slot, through an optional delay. */
struct YdspStreamConnection
{
    /** Allocates the delay line for blocks of up to maxBlockSize: one line for each
        voice when the connection is inside a bank of several voices. */
    void prepareDelay (int maxBlockSize, int voiceCount);

    /** Empties the delay line. */
    void clearDelay() noexcept;

    /** Returns a block of the source delayed by delaySamples, or the source itself
        without a delay. A voice of -1 is the one line of a connection outside a bank.
        The line is emptied at each of the silence offsets, given in increasing order. */
    const void* applyDelay (const void* source, int blockSize, int voice = -1, Span<const int> silenceOffsets = {}) noexcept
    {
        if (delaySamples <= 0 || delayData.empty())
            return source;

        return runDelay (source, blockSize, voice, silenceOffsets);
    }

    int srcNode = -1;               // node index, or -1 for a graph input
    int srcIndex = 0;               // graph input index, or the source node's output stream
    int delaySamples = 0;           // inline delay on this edge
    std::vector<float> delayData;   // the ring (empty when delaySamples == 0)
    std::vector<float> delayOutput; // one block of delayed samples

    // Write position in the ring. One entry for an ordinary edge; one per
    // voice for an intra-group edge of a polyphonic voice bank, where each
    // voice's chain advances its own ring slice.
    std::vector<int> delayWritePos;

    // True when both endpoints are members of one polyphonic voice group:
    // the destination reads the source member's per-voice scratch inside
    // the group's voice loop instead of its summed runtime outputs.
    bool readsVoiceScratch = false;

    // Once-per-block resolved whole-block source, cached while a polyphonic
    // group member's inputs are being prepared. Only consulted for the
    // non-intra connections of a slot that also carries an intra-group
    // connection, where the shared ring must advance exactly once per
    // block even though the slot is re-resolved for every voice.
    const void* blockSource = nullptr;

private:
    const void* runDelay (const void* source, int blockSize, int voice, Span<const int> silenceOffsets) noexcept;
};

//==============================================================================
/** Adds a float32 or float64 stream to another one of its type. */
void accumulateStream (void* __restrict destination, const void* __restrict source, YdspValueType type, int blockSize) noexcept;

/** Writes the sum of two float32 or float64 streams of one type. */
void combineStreams (void* __restrict destination, const void* sourceA, const void* sourceB, YdspValueType type, int blockSize) noexcept;

/** Writes the sum of the sources of two or more connections, added in their order:
    resolve returns the block of samples of a connection. */
template <typename Resolve>
void mixStreams (void* destination, YdspStreamConnection* connections, int numConnections, YdspValueType type, int blockSize, Resolve&& resolve)
{
    jassert (numConnections >= 2);

    const auto* first = resolve (connections[0]);
    const auto* second = resolve (connections[1]);
    combineStreams (destination, first, second, type, blockSize);

    for (int index = 2; index < numConnections; ++index)
        accumulateStream (destination, resolve (connections[index]), type, blockSize);
}

} // namespace detail

} // namespace yup
