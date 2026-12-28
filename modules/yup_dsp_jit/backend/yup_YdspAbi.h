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

// Trace metadata is immutable while processing or draining. One audio producer
// writes records; one control consumer formats them after an acquire load.
struct YdspTraceSite
{
    std::vector<String> parts;
    std::vector<int> types; // 0: integer (including bool), 1: floating point
};

struct YdspTraceQueue
{
    /** The most values one trace message carries. */
    static constexpr size_t maxValues = 8;

    struct Entry
    {
        int site = 0;
        std::array<uint64_t, maxValues> values {};
    };

    std::vector<YdspTraceSite> sites;
    std::vector<Entry> entries;
    Entry staging;
    std::atomic<unsigned> read { 0 }, write { 0 };
    std::atomic<uint64_t> dropped { 0 };
    std::atomic<bool> enabled { true };
};

extern "C" void ydspTraceInt (YdspTraceQueue*, int32_t slot, int64_t value);
extern "C" void ydspTraceFloat (YdspTraceQueue*, int32_t slot, double value);
extern "C" void ydspTraceCommit (YdspTraceQueue*, int32_t site);

using YdspKernelFn = void (*) (YdspKernelContext*);

//==============================================================================
/** YdspEventContext::flags bit 0: this noteOn continues a mono-mode legato
    phrase rather than starting a new note. */
inline constexpr int32_t ydspEventFlagLegato = 1;

using YdspEventHandlerFn = void (*) (YdspEventContext*);

//==============================================================================
// What `outputEvents` points to: `staging` must stay the first member, since
// the IR's `memIndex` byte offsets for storeEventFieldF/I are measured from
// YdspEventContext's own base and so apply here with no adjustment.
struct YdspOutputEventQueue
{
    YdspEventContext staging {}; // sampleOffset holds the host-frame delay until commit

    struct Entry // a committed event: staging's snapshot plus emitEvent's operands
    {
        int32_t sampleOffset = 0;
        int32_t endpointIndex = 0;
        int64_t shapeTag = 0; // zero cancels delayed emits on endpointIndex
        YdspEventContext fields {};
    };

    std::vector<Entry> entries; // reserved once in prepare(), never reallocated mid-block
    std::atomic<uint64_t> droppedCount { 0 };

    YdspOutputEventQueue() = default;

    YdspOutputEventQueue (YdspOutputEventQueue&& other) noexcept
        : staging (other.staging)
        , entries (std::move (other.entries))
        , droppedCount (other.droppedCount.load (std::memory_order_relaxed))
    {
    }

    YdspOutputEventQueue& operator= (YdspOutputEventQueue&& other) noexcept
    {
        staging = other.staging;
        entries = std::move (other.entries);
        droppedCount.store (other.droppedCount.load (std::memory_order_relaxed), std::memory_order_relaxed);
        return *this;
    }
};

static_assert (offsetof (YdspOutputEventQueue, staging) == 0);

// Commits staging at sampleOffset, consuming and clearing its relative delay.
// Negative delays and queue overflow increment droppedCount.
extern "C" void ydspCommitOutputEvent (YdspOutputEventQueue* queue, int64_t shapeTag, int32_t sampleOffset, int32_t endpointIndex);

//==============================================================================
/** Converts between ABI-compatible function-pointer types.

    Every native kernel/event-handler entry point shares the `void (*) (void*)`
    shape at the machine level, so backends and YdspCompiledKernel need to
    convert between YdspKernelFn, YdspEventHandlerFn and that generic shape.
    This is the one place such a conversion should happen - don't
    reinterpret_cast between function-pointer types elsewhere. */
template <typename To, typename From>
inline To ydspFnPtrCast (From fn) noexcept
{
    static_assert (std::is_pointer_v<To> && std::is_pointer_v<From>, "ydspFnPtrCast converts between function pointer types");
    return reinterpret_cast<To> (fn);
}

/** Converts a native kernel-call target's function pointer into the 64-bit
    immediate value the codegen embeds as a call address.

    Requires a 64-bit target, which always holds here: this conversion is
    only used by the native (asmjit) backends, which are x86-64 or AArch64. */
template <typename Fn>
inline int64_t ydspFnPtrToInt64 (Fn fn) noexcept
{
    static_assert (std::is_pointer_v<Fn>, "ydspFnPtrToInt64 converts a function pointer");
    static_assert (sizeof (Fn) == sizeof (int64_t), "ydspFnPtrToInt64 requires a 64-bit target");
    return std::bit_cast<int64_t> (fn);
}

} // namespace yup
