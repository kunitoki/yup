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

StringPairArray::StringPairArray (bool shouldIgnoreCase)
    : ignoreCase (shouldIgnoreCase)
{
}

StringPairArray::StringPairArray (const std::initializer_list<KeyValuePair>& stringPairs)
{
    for (const auto& item : stringPairs)
    {
        keys.add (item.key);
        values.add (item.value);
    }
}

StringPairArray::StringPairArray (bool shouldIgnoreCase, const std::initializer_list<KeyValuePair>& stringPairs)
    : ignoreCase (shouldIgnoreCase)
{
    for (const auto& item : stringPairs)
    {
        keys.add (item.key);
        values.add (item.value);
    }
}

StringPairArray::StringPairArray (const StringPairArray& other)
    : keys (other.keys)
    , values (other.values)
    , ignoreCase (other.ignoreCase)
{
}

StringPairArray::StringPairArray (StringPairArray&& other)
    : keys (std::move (other.keys))
    , values (std::move (other.values))
    , ignoreCase (other.ignoreCase)
{
}

StringPairArray& StringPairArray::operator= (const StringPairArray& other)
{
    keys = other.keys;
    values = other.values;
    ignoreCase = other.ignoreCase;
    return *this;
}

StringPairArray& StringPairArray::operator= (StringPairArray&& other)
{
    keys = std::move (other.keys);
    values = std::move (other.values);
    ignoreCase = other.ignoreCase;
    return *this;
}

bool StringPairArray::operator== (const StringPairArray& other) const
{
    const auto num = size();

    if (num != other.size())
        return false;

    int first = 0;
    while (first < num && keys[first] == other.keys[first] && values[first] == other.values[first])
        ++first;

    if (first == num)
        return true;

    std::map<std::pair<String, String>, int> counts;
    for (int i = first; i < num; ++i)
        ++counts[{ keys[i], values[i] }];

    for (int i = first; i < num; ++i)
        if (--counts[{ other.keys[i], other.values[i] }] < 0)
            return false;

    return true;
}

bool StringPairArray::operator!= (const StringPairArray& other) const
{
    return ! operator== (other);
}

const String& StringPairArray::operator[] (StringRef key) const
{
    return values[keys.indexOf (key, ignoreCase)];
}

String StringPairArray::getValue (StringRef key, const String& defaultReturnValue) const
{
    auto i = keys.indexOf (key, ignoreCase);

    if (i >= 0)
        return values[i];

    return defaultReturnValue;
}

bool StringPairArray::containsKey (StringRef key) const noexcept
{
    return keys.contains (key, ignoreCase);
}

void StringPairArray::set (const String& key, const String& value)
{
    auto i = keys.indexOf (key, ignoreCase);

    if (i >= 0)
    {
        values.set (i, value);
    }
    else
    {
        auto valueCopy = value; // The value may refer to a key invalidated by growth.
        keys.add (key);
        values.add (std::move (valueCopy));
    }
}

void StringPairArray::addArray (const StringPairArray& other)
{
    for (int i = 0; i < other.size(); ++i)
        set (other.keys[i], other.values[i]);
}

void StringPairArray::clear()
{
    keys.clear();
    values.clear();
}

void StringPairArray::remove (StringRef key)
{
    remove (keys.indexOf (key, ignoreCase));
}

void StringPairArray::remove (int index)
{
    keys.remove (index);
    values.remove (index);
}

void StringPairArray::setIgnoresCase (bool shouldIgnoreCase)
{
    ignoreCase = shouldIgnoreCase;
}

bool StringPairArray::getIgnoresCase() const noexcept
{
    return ignoreCase;
}

String StringPairArray::getDescription() const
{
    String s;

    for (int i = 0; i < keys.size(); ++i)
    {
        s << keys[i] << " = " << values[i];

        if (i + 1 < keys.size())
            s << ", ";
    }

    return s;
}

void StringPairArray::minimiseStorageOverheads()
{
    keys.minimiseStorageOverheads();
    values.minimiseStorageOverheads();
}

template <typename Map>
void StringPairArray::addMapImpl (const Map& toAdd)
{
    // If we just called `set` for each item in `toAdd`, that would
    // perform badly when adding to large StringPairArrays, as `set`
    // has to loop through the whole container looking for matching keys.
    // Instead, we use a temporary map to give us better lookup performance.
    const auto less = [this] (const String& a, const String& b)
    {
        return ignoreCase ? a.compareIgnoreCase (b) < 0 : a < b;
    };
    std::map<String, int, decltype (less)> contents (less);

    for (auto i = 0; i != size(); ++i)
        contents.emplace (keys[i], i);

    for (const auto& pair : toAdd)
    {
        const auto [it, inserted] = contents.try_emplace (pair.first, size());

        if (inserted)
        {
            keys.add (pair.first);
            values.add (pair.second);
        }
        else
        {
            values.getReference (it->second) = pair.second;
        }
    }
}

void StringPairArray::addUnorderedMap (const std::unordered_map<String, String>& toAdd) { addMapImpl (toAdd); }

void StringPairArray::addMap (const std::map<String, String>& toAdd) { addMapImpl (toAdd); }

} // namespace yup
