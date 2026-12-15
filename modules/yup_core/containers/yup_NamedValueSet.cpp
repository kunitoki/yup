/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

   This file is part of the JUCE library.
   Copyright (c) 2022 - Raw Material Software Limited

   JUCE is an open source library subject to commercial or open-source
   licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   To use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

namespace yup
{

NamedValueSet::NamedValue::NamedValue() noexcept {}

NamedValueSet::NamedValue::~NamedValue() noexcept {}

NamedValueSet::NamedValue::NamedValue (const Identifier& n, const var& v)
    : name (n)
    , value (v)
{
}

NamedValueSet::NamedValue::NamedValue (const NamedValue& other)
    : NamedValue (other.name, other.value)
{
}

NamedValueSet::NamedValue::NamedValue (NamedValue&& other) noexcept
    : NamedValue (std::move (other.name),
                  std::move (other.value))
{
}

NamedValueSet::NamedValue::NamedValue (const Identifier& n, var&& v) noexcept
    : name (n)
    , value (std::move (v))
{
}

NamedValueSet::NamedValue::NamedValue (Identifier&& n, var&& v) noexcept
    : name (std::move (n))
    , value (std::move (v))
{
}

NamedValueSet::NamedValue& NamedValueSet::NamedValue::operator= (NamedValue&& other) noexcept
{
    name = std::move (other.name);
    value = std::move (other.value);
    return *this;
}

bool NamedValueSet::NamedValue::operator== (const NamedValue& other) const noexcept { return name == other.name && value == other.value; }

bool NamedValueSet::NamedValue::operator!= (const NamedValue& other) const noexcept { return ! operator== (other); }

//==============================================================================
/** The hash index that follows the values of a set in its heap block.

    A slot holds the position of a value, or all ones when it is free. Everything is derived
    from the number of allocated values: sets up to linearThreshold have no index at all.
*/
struct NamedValueSet::Index
{
    static constexpr int linearThreshold = 8;
    static constexpr int initialCapacity = 4;

    static bool isUsedFor (int numAllocated) noexcept
    {
        return numAllocated > linearThreshold;
    }

    static size_t getNumSlots (int numAllocated) noexcept
    {
        // Byte slots are cheap enough to stay at most half full, wider ones fill up to three quarters
        return (size_t) nextPowerOfTwo (numAllocated <= 0xff ? numAllocated * 2 : numAllocated + numAllocated / 3 + 1);
    }

    static size_t getSlotSize (int numAllocated) noexcept
    {
        return numAllocated <= 0xff ? sizeof (uint8) : (numAllocated <= 0xffff ? sizeof (uint16) : sizeof (uint32));
    }

    static size_t getBlockSize (int numAllocated) noexcept
    {
        const auto indexSize = isUsedFor (numAllocated) ? getNumSlots (numAllocated) * getSlotSize (numAllocated) : 0;
        return (size_t) numAllocated * sizeof (NamedValue) + indexSize;
    }

    static int getGrownCapacity (int numAllocated) noexcept
    {
        // A set that is still scanned goes straight to the most it can hold without an index
        return numAllocated < linearThreshold ? jmax (initialCapacity, jmin (linearThreshold, numAllocated * 2))
                                              : numAllocated + numAllocated / 2;
    }

    static size_t hash (const Identifier& name) noexcept
    {
        // Pooled names are aligned and often evenly spaced: one multiplication leaves them clustered
        constexpr uint64 multiplier = 0x9e3779b97f4a7c15ull;

        auto bits = (uint64) (pointer_sized_uint) name.getCharPointer().getAddress() * multiplier;
        bits = (bits ^ (bits >> 32)) * multiplier;
        return (size_t) (bits >> 32);
    }

    template <class SlotType>
    struct Slots
    {
        static constexpr SlotType freeSlot = std::numeric_limits<SlotType>::max();

        NamedValue* find (const Identifier& name) const noexcept
        {
            for (auto slot = hash (name) & mask;; slot = (slot + 1) & mask)
            {
                if (slots[slot] == freeSlot)
                    return nullptr;

                if (auto* value = values + slots[slot]; value->name == name)
                    return value;
            }
        }

        void add (int position) const noexcept
        {
            auto slot = hash (values[position].name) & mask;

            while (slots[slot] != freeSlot)
                slot = (slot + 1) & mask;

            slots[slot] = (SlotType) position;
        }

        void rebuild (int numValues) const noexcept
        {
            std::fill_n (slots, mask + 1, freeSlot);

            for (int i = 0; i < numValues; ++i)
                add (i);
        }

        /** Forgets a value that is about to be removed, and renumbers the ones that will move down. */
        void remove (int position, int numValues) const noexcept
        {
            const auto removed = (SlotType) position;
            auto slot = hash (values[position].name) & mask;

            while (slots[slot] != removed)
                slot = (slot + 1) & mask;

            // Closes the gap, so the probe sequences that went through this slot still reach their values
            for (auto next = (slot + 1) & mask; slots[next] != freeSlot; next = (next + 1) & mask)
            {
                const auto home = hash (values[slots[next]].name) & mask;

                if (((next - home) & mask) >= ((next - slot) & mask))
                {
                    slots[slot] = slots[next];
                    slot = next;
                }
            }

            slots[slot] = freeSlot;

            if (position == numValues - 1)
                return;

            for (size_t i = 0; i <= mask; ++i)
                slots[i] -= (SlotType) (slots[i] > removed && slots[i] != freeSlot ? 1 : 0);
        }

        NamedValue* values;
        SlotType* slots;
        size_t mask;
    };

    /** Calls a function with the slots of a set that has an index, in the width its capacity needs. */
    template <class Function>
    static auto with (NamedValue* values, int numAllocated, Function&& function) noexcept
    {
        jassert (isUsedFor (numAllocated));

        void* const slots = values + numAllocated;
        const auto mask = getNumSlots (numAllocated) - 1;

        if (numAllocated <= 0xff)
            return function (Slots<uint8> { values, static_cast<uint8*> (slots), mask });

        if (numAllocated <= 0xffff)
            return function (Slots<uint16> { values, static_cast<uint16*> (slots), mask });

        return function (Slots<uint32> { values, static_cast<uint32*> (slots), mask });
    }

    static NamedValue* find (NamedValue* values, int numAllocated, const Identifier& name) noexcept
    {
        return with (values, numAllocated, [&] (auto slots)
        {
            return slots.find (name);
        });
    }
};

//==============================================================================
forcedinline NamedValueSet::NamedValue* NamedValueSet::findValue (const Identifier& name) const noexcept
{
    if (Index::isUsedFor (numAllocated))
        return Index::find (data, numAllocated, name);

    auto* const end = data.get() + numUsed;

    for (auto* value = data.get(); value != end; ++value)
        if (value->name == name)
            return value;

    return nullptr;
}

//==============================================================================
NamedValueSet::NamedValueSet() noexcept {}

NamedValueSet::~NamedValueSet() noexcept
{
    std::destroy_n (data.get(), numUsed);
}

NamedValueSet::NamedValueSet (const NamedValueSet& other)
{
    copyValuesFrom (other.begin(), other.numUsed);
}

NamedValueSet::NamedValueSet (NamedValueSet&& other) noexcept
    : data (std::move (other.data))
    , numUsed (std::exchange (other.numUsed, 0))
    , numAllocated (std::exchange (other.numAllocated, 0))
{
}

NamedValueSet::NamedValueSet (std::initializer_list<NamedValue> list)
{
    copyValuesFrom (list.begin(), (int) list.size());
}

NamedValueSet& NamedValueSet::operator= (const NamedValueSet& other)
{
    if (this != &other)
        *this = NamedValueSet (other);

    return *this;
}

NamedValueSet& NamedValueSet::operator= (NamedValueSet&& other) noexcept
{
    data.swapWith (other.data);
    std::swap (numUsed, other.numUsed);
    std::swap (numAllocated, other.numAllocated);
    return *this;
}

void NamedValueSet::clear()
{
    std::destroy_n (data.get(), numUsed);
    data.free();
    numUsed = 0;
    numAllocated = 0;
}

bool NamedValueSet::operator== (const NamedValueSet& other) const noexcept
{
    if (numUsed != other.numUsed)
        return false;

    for (int i = 0; i < numUsed; ++i)
    {
        // optimise for the case where the keys are in the same order
        if (data[i].name == other.data[i].name)
        {
            if (data[i].value != other.data[i].value)
                return false;
        }
        else
        {
            // if we encounter keys that are in a different order, look the remaining items up by name..
            for (int j = i; j < numUsed; ++j)
            {
                if (auto* otherVal = other.getVarPointer (data[j].name))
                    if (data[j].value == *otherVal)
                        continue;

                return false;
            }

            return true;
        }
    }

    return true;
}

bool NamedValueSet::operator!= (const NamedValueSet& other) const noexcept { return ! operator== (other); }

int NamedValueSet::size() const noexcept { return numUsed; }

bool NamedValueSet::isEmpty() const noexcept { return numUsed == 0; }

static const var& getNullVarRef() noexcept
{
    static var nullVar;
    return nullVar;
}

const var& NamedValueSet::operator[] (const Identifier& name) const noexcept
{
    if (auto* v = getVarPointer (name))
        return *v;

    return getNullVarRef();
}

var NamedValueSet::getWithDefault (const Identifier& name, const var& defaultReturnValue) const
{
    if (auto* v = getVarPointer (name))
        return *v;

    return defaultReturnValue;
}

var* NamedValueSet::getVarPointer (const Identifier& name) noexcept
{
    auto* value = findValue (name);
    return value != nullptr ? &(value->value) : nullptr;
}

const var* NamedValueSet::getVarPointer (const Identifier& name) const noexcept
{
    auto* value = findValue (name);
    return value != nullptr ? &(value->value) : nullptr;
}

bool NamedValueSet::set (const Identifier& name, var&& newValue)
{
    if (auto* v = getVarPointer (name))
    {
        if (v->equalsWithSameType (newValue))
            return false;

        *v = std::move (newValue);
        return true;
    }

    append ({ name, std::move (newValue) });
    return true;
}

bool NamedValueSet::set (const Identifier& name, const var& newValue)
{
    if (auto* v = getVarPointer (name))
    {
        if (v->equalsWithSameType (newValue))
            return false;

        *v = newValue;
        return true;
    }

    append ({ name, newValue });
    return true;
}

bool NamedValueSet::contains (const Identifier& name) const noexcept
{
    return findValue (name) != nullptr;
}

int NamedValueSet::indexOf (const Identifier& name) const noexcept
{
    auto* value = findValue (name);
    return value != nullptr ? (int) (value - data.get()) : -1;
}

bool NamedValueSet::remove (const Identifier& name)
{
    const auto index = indexOf (name);

    if (index < 0)
        return false;

    const auto shrinks = numAllocated > jmax (Index::initialCapacity, (numUsed - 1) * 2);

    if (! shrinks && Index::isUsedFor (numAllocated))
    {
        Index::with (data, numAllocated, [&] (auto slots)
        {
            slots.remove (index, numUsed);
        });
    }

    std::move (data + (index + 1), data + numUsed, data + index);
    std::destroy_at (data + --numUsed);

    if (shrinks)
        reallocate (jmax (Index::initialCapacity, numUsed));

    return true;
}

Identifier NamedValueSet::getName (const int index) const noexcept
{
    if (isPositiveAndBelow (index, numUsed))
        return data[index].name;

    jassertfalse;
    return {};
}

const var& NamedValueSet::getValueAt (const int index) const noexcept
{
    if (isPositiveAndBelow (index, numUsed))
        return data[index].value;

    jassertfalse;
    return getNullVarRef();
}

var* NamedValueSet::getVarPointerAt (int index) noexcept
{
    if (isPositiveAndBelow (index, numUsed))
        return &(data[index].value);

    return {};
}

const var* NamedValueSet::getVarPointerAt (int index) const noexcept
{
    if (isPositiveAndBelow (index, numUsed))
        return &(data[index].value);

    return {};
}

void NamedValueSet::setFromXmlAttributes (const XmlElement& xml)
{
    clear();
    reallocate (xml.getNumAttributes());

    for (auto* att = xml.attributes.get(); att != nullptr; att = att->nextListItem)
    {
        if (att->name.toString().startsWith ("base64:"))
        {
            MemoryBlock mb;

            if (mb.fromBase64Encoding (att->value))
            {
                append ({ att->name.toString().substring (7), var (mb) });
                continue;
            }
        }

        append ({ att->name, var (att->value) });
    }
}

void NamedValueSet::copyToXmlAttributes (XmlElement& xml) const
{
    for (auto& i : *this)
    {
        if (auto* mb = i.value.getBinaryData())
        {
            xml.setAttribute ("base64:" + i.name.toString(), mb->toBase64Encoding());
        }
        else
        {
            // These types can't be stored as XML!
            jassert (! i.value.isObject());
            jassert (! i.value.isMethod());
            jassert (! i.value.isArray());

            xml.setAttribute (i.name.toString(),
                              i.value.toString());
        }
    }
}

//==============================================================================
void NamedValueSet::append (NamedValue&& newValue)
{
    if (numUsed == numAllocated)
        reallocate (Index::getGrownCapacity (numAllocated));

    new (data + numUsed) NamedValue (std::move (newValue));
    ++numUsed;

    if (Index::isUsedFor (numAllocated))
    {
        Index::with (data, numAllocated, [this] (auto slots)
        {
            slots.add (numUsed - 1);
        });
    }
}

void NamedValueSet::copyValuesFrom (const NamedValue* source, int numValues)
{
    jassert (numUsed == 0);

    reallocate (numValues);
    std::uninitialized_copy_n (source, numValues, data.get());
    numUsed = numValues;
    rebuildIndex();
}

void NamedValueSet::reallocate (int newNumAllocated)
{
    jassert (newNumAllocated >= numUsed);

    HeapBlock<NamedValue> newData;

    if (newNumAllocated > 0)
        newData.malloc (Index::getBlockSize (newNumAllocated), 1);

    for (int i = 0; i < numUsed; ++i)
    {
        new (newData + i) NamedValue (std::move (data[i]));
        std::destroy_at (data + i);
    }

    data.swapWith (newData);
    numAllocated = newNumAllocated;
    rebuildIndex();
}

void NamedValueSet::rebuildIndex() noexcept
{
    if (! Index::isUsedFor (numAllocated))
        return;

    Index::with (data, numAllocated, [this] (auto slots)
    {
        slots.rebuild (numUsed);
    });
}

} // namespace yup
