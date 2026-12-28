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
/** The parameters and the meters of a graph.

    Each is a slot in a block of bytes the kernels address directly. The control thread
    queues the value of a parameter, which the audio thread applies at the start of a
    block, and reads any slot from the snapshot the audio thread publishes at its end:
    neither thread touches the bytes the other one is using.

    Slots are added while the graph is built, before finishBuilding().
*/
class YdspParameterBank
{
public:
    YdspParameterBank() = default;

    //==============================================================================
    /** Adds a parameter at the end of the block, zeroed, and returns its slot. */
    int addParameter (YdspValueType type);

    /** Makes a name resolve to a parameter. A parameter may have several names. */
    void setParameterName (const String& name, int slot);

    /** Writes the value a parameter starts with. */
    void setParameterDefault (int slot, const YdspConstValue& value) noexcept;

    /** Adds the bytes of a node parameter that a graph parameter drives, with the value it
        starts with. It has no slot: a host reaches it through the graph parameter. */
    void addDrivenParameter (YdspValueType type, const YdspConstValue& value);

    /** Adds the description of a parameter as a host sees it. */
    void addParameterInfo (YdspParameterInfo info);

    /** Adds a meter at the end of the block, with the name a host sees, and returns its slot. */
    int addMeter (YdspValueType type, const String& name);

    /** Makes a name resolve to a meter, which a host then sees under that name. */
    void setMeterName (const String& name, int slot);

    /** Adds a meter that reads the bytes of another one, for a host to see under a second name. */
    void addMeterAlias (const String& name, int slot);

    /** Creates the snapshots, once every parameter and meter is added. */
    void finishBuilding();

    //==============================================================================
    /** Returns the size in bytes of the block of the parameters added so far. */
    int getParameterBlockSize() const noexcept { return static_cast<int> (parameters.bytes.size()); }

    /** Returns the size in bytes of the block of the meters added so far. */
    int getMeterBlockSize() const noexcept { return static_cast<int> (meters.bytes.size()); }

    /** Returns the block of the parameters, which a kernel reads. */
    uint8* getParameterData() noexcept { return parameters.bytes.data(); }

    /** Returns the block of the meters, which a kernel writes. */
    uint8* getMeterData() noexcept { return meters.bytes.data(); }

    /** Returns the bytes of a parameter, which must exist. */
    uint8* getParameterData (int slot) noexcept { return parameters.bytes.data() + parameters.offsets[static_cast<size_t> (slot)]; }

    /** Returns the size in bytes of a parameter, which must exist. */
    size_t getParameterSize (int slot) const noexcept { return static_cast<size_t> (elementSizeBytes (parameters.types[static_cast<size_t> (slot)])); }

    //==============================================================================
    /** Returns the slot of a parameter, or -1. */
    int findParameter (StringRef name) const noexcept { return parameters.find (name); }

    /** Returns true for the slot of a parameter. */
    bool isParameter (int slot) const noexcept { return parameters.contains (slot); }

    /** Returns true for the slot of a parameter of the given type. */
    bool isParameter (int slot, YdspValueType type) const noexcept { return parameters.contains (slot, type); }

    /** Returns the type of a parameter, which must exist. */
    YdspValueType getParameterType (int slot) const noexcept { return parameters.types[static_cast<size_t> (slot)]; }

    /** Returns the descriptions of the parameters a host sees. */
    const std::vector<YdspParameterInfo>& getParameterInfos() const noexcept { return parameterInfos; }

    //==============================================================================
    /** Returns the slot of a meter, or -1. */
    int findMeter (StringRef name) const noexcept { return meters.find (name); }

    /** Returns the names of the meters as a host sees them, one for each slot. */
    const std::vector<String>& getMeterNames() const noexcept { return meterNames; }

    //==============================================================================
    /** Returns the last published value of a parameter, or zero when the slot is not
        a parameter of the given type. Callable while the audio thread is processing. */
    template <typename Value>
    Value readParameter (int slot, YdspValueType type) const noexcept
    {
        return parameters.readSnapshot<Value> (slot, type);
    }

    /** Returns the last published value of a meter, or zero when the slot is not a
        meter of the given type. Callable while the audio thread is processing. */
    template <typename Value>
    Value readMeter (int slot, YdspValueType type) const noexcept
    {
        return meters.readSnapshot<Value> (slot, type);
    }

    /** Queues the value of a parameter for the next block, from one control thread.
        Does nothing when the slot is not a parameter of the given type.

        @return False when the queue is full, and the value is dropped.
    */
    template <typename Value>
    bool writeParameter (int slot, YdspValueType type, Value value) noexcept
    {
        if (! parameters.contains (slot, type))
            return true;

        uint64 bits = 0;
        std::memcpy (&bits, &value, sizeof (value));
        return pushUpdate (slot, bits);
    }

    //==============================================================================
    /** Applies the queued values, on the audio thread before any kernel runs. */
    void applyUpdates() noexcept;

    /** Publishes the value of every slot, on the audio thread after the kernels ran. */
    void publish() noexcept;

private:
    //==============================================================================
    struct Table
    {
        int add (YdspValueType type);
        int find (StringRef name) const noexcept;
        bool contains (int slot) const noexcept;
        bool contains (int slot, YdspValueType type) const noexcept;
        void createSnapshots();
        void publish() noexcept;

        template <typename Value>
        Value readSnapshot (int slot, YdspValueType type) const noexcept
        {
            Value value {};

            if (contains (slot, type))
            {
                const auto bits = snapshots[static_cast<size_t> (slot)].load (std::memory_order_relaxed);
                std::memcpy (&value, &bits, sizeof (value));
            }

            return value;
        }

        std::vector<uint8> bytes;
        std::vector<int> offsets;
        std::vector<YdspValueType> types;
        std::unordered_map<String, int> slotsByName;
        std::unique_ptr<std::atomic<uint64>[]> snapshots;
        bool hasAliases = false;
    };

    struct Update
    {
        int slot = -1;
        uint64 bits = 0;
    };

    bool pushUpdate (int slot, uint64 bits) noexcept;

    static constexpr size_t queueCapacity = 128;

    Table parameters, meters;
    std::vector<YdspParameterInfo> parameterInfos;
    std::vector<String> meterNames;

    // One control thread writes the head, the audio thread the tail
    Update queue[queueCapacity] {};
    std::atomic<uint32> queueHead { 0 };
    std::atomic<uint32> queueTail { 0 };

    YUP_DECLARE_NON_COPYABLE (YdspParameterBank)
};

} // namespace detail

} // namespace yup
