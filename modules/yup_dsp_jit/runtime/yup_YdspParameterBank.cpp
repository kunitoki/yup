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

namespace detail
{

//==============================================================================

int YdspParameterBank::Table::add (YdspValueType type)
{
    offsets.push_back (static_cast<int> (bytes.size()));
    types.push_back (type);
    bytes.resize (bytes.size() + static_cast<size_t> (elementSizeBytes (type)), 0);

    return static_cast<int> (types.size()) - 1;
}

int YdspParameterBank::Table::find (StringRef name) const noexcept
{
    const auto found = slotsByName.find (String (name));
    return found == slotsByName.end() ? -1 : found->second;
}

bool YdspParameterBank::Table::contains (int slot) const noexcept
{
    return slot >= 0 && static_cast<size_t> (slot) < types.size();
}

bool YdspParameterBank::Table::contains (int slot, YdspValueType type) const noexcept
{
    return contains (slot) && types[static_cast<size_t> (slot)] == type;
}

void YdspParameterBank::Table::createSnapshots()
{
    snapshots = std::make_unique<std::atomic<uint64>[]> (types.size());
    publish();
}

void YdspParameterBank::Table::publish() noexcept
{
    static_assert (std::atomic<uint64>::is_always_lock_free, "Value snapshots require lock-free 64-bit atomics");

    if (! hasAliases && bytes.size() == types.size() * sizeof (uint32))
    {
        for (size_t slot = 0; slot < types.size(); ++slot)
        {
            uint64 bits = 0;
            std::memcpy (&bits, bytes.data() + slot * sizeof (uint32), sizeof (uint32));
            snapshots[slot].store (bits, std::memory_order_relaxed);
        }
        return;
    }

    for (size_t slot = 0; slot < types.size(); ++slot)
    {
        uint64 bits = 0;
        std::memcpy (&bits, bytes.data() + offsets[slot], static_cast<size_t> (elementSizeBytes (types[slot])));
        snapshots[slot].store (bits, std::memory_order_relaxed);
    }
}

//==============================================================================

int YdspParameterBank::addParameter (YdspValueType type)
{
    return parameters.add (type);
}

void YdspParameterBank::setParameterName (const String& name, int slot)
{
    parameters.slotsByName[name] = slot;
}

static void writeConstant (uint8* destination, const YdspConstValue& value) noexcept
{
    switch (value.type)
    {
        case YdspValueType::float32Type:
        {
            const auto v = static_cast<float> (value.asDouble);
            std::memcpy (destination, &v, sizeof (v));
            break;
        }

        case YdspValueType::float64Type:
            std::memcpy (destination, &value.asDouble, sizeof (value.asDouble));
            break;

        case YdspValueType::int32Type:
        {
            const auto v = static_cast<int32> (value.asInt);
            std::memcpy (destination, &v, sizeof (v));
            break;
        }

        case YdspValueType::int64Type:
            std::memcpy (destination, &value.asInt, sizeof (value.asInt));
            break;

        case YdspValueType::boolType:
        {
            const int32 v = value.asBool ? 1 : 0;
            std::memcpy (destination, &v, sizeof (v));
            break;
        }
    }
}

void YdspParameterBank::setParameterDefault (int slot, const YdspConstValue& value) noexcept
{
    writeConstant (getParameterData (slot), value);
}

void YdspParameterBank::addDrivenParameter (YdspValueType type, const YdspConstValue& value)
{
    const auto offset = parameters.bytes.size();

    parameters.bytes.resize (offset + static_cast<size_t> (elementSizeBytes (type)), 0);
    writeConstant (parameters.bytes.data() + offset, value);
}

void YdspParameterBank::addParameterInfo (YdspParameterInfo info)
{
    parameterInfos.push_back (std::move (info));
}

int YdspParameterBank::addMeter (YdspValueType type, const String& name)
{
    const auto slot = meters.add (type);
    meters.slotsByName[name] = slot;
    meterNames.push_back (name);

    return slot;
}

void YdspParameterBank::setMeterName (const String& name, int slot)
{
    meters.slotsByName[name] = slot;
    meterNames[static_cast<size_t> (slot)] = name;
}

void YdspParameterBank::addMeterAlias (const String& name, int slot)
{
    meters.slotsByName[name] = static_cast<int> (meters.types.size());
    meters.offsets.push_back (meters.offsets[static_cast<size_t> (slot)]);
    meters.types.push_back (meters.types[static_cast<size_t> (slot)]);
    meters.hasAliases = true;
    meterNames.push_back (name);
}

void YdspParameterBank::finishBuilding()
{
    parameters.createSnapshots();
    meters.createSnapshots();
}

//==============================================================================

bool YdspParameterBank::pushUpdate (int slot, uint64 bits) noexcept
{
    const auto head = queueHead.load (std::memory_order_relaxed);
    const auto tail = queueTail.load (std::memory_order_acquire);

    if (head - tail >= queueCapacity)
        return false;

    queue[static_cast<size_t> (head % queueCapacity)] = { slot, bits };
    queueHead.store (head + 1, std::memory_order_release);
    return true;
}

void YdspParameterBank::applyUpdates() noexcept
{
    auto tail = queueTail.load (std::memory_order_relaxed);
    const auto head = queueHead.load (std::memory_order_acquire);
    if (tail == head)
        return;

    do
    {
        const auto& update = queue[static_cast<size_t> (tail % queueCapacity)];

        if (parameters.contains (update.slot))
            std::memcpy (getParameterData (update.slot), &update.bits, getParameterSize (update.slot));

        ++tail;
    } while (tail != head);

    queueTail.store (tail, std::memory_order_release);
}

void YdspParameterBank::publish() noexcept
{
    parameters.publish();
    meters.publish();
}

} // namespace detail

} // namespace yup
