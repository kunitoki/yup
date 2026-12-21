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
*/

namespace yup
{

//==============================================================================

AudioProcessorBase::AudioProcessorBase (StringRef name)
    : processorName (name)
{
}

//==============================================================================

AudioProcessorBase::~AudioProcessorBase()
{
#if YUP_MODULE_AVAILABLE_yup_gui
    jassert (parameterEditors.isEmpty());
#endif

    for (auto& parameter : parameters)
        parameter->removeChangeQueue (parameterChangeQueue);
}

//==============================================================================

void AudioProcessorBase::addParameter (AudioParameter::Ptr parameter)
{
    jassert (parameter != nullptr);
    if (parameter == nullptr)
        return;

    if (parameterMap.find (parameter->getID()) != parameterMap.end())
        return;

    const auto hostParameterID = parameter->hasExplicitHostParameterID()
                                   ? parameter->getHostParameterID()
                                   : static_cast<uint32> (parameters.size());
    jassert (hostParameterID != AudioParameter::invalidHostParameterID);
    jassert (hostParameterID <= AudioParameter::maximumHostParameterID);

    if (parameterHostIDMap.find (hostParameterID) != parameterHostIDMap.end())
    {
        jassertfalse;
        return;
    }

    parameterChangeQueue.ensureSize (static_cast<int> (parameters.size()) + 1);
    parameter->addChangeQueue (parameterChangeQueue, static_cast<int> (parameters.size()));

    parameterMap.emplace (parameter->getID(), parameter);
    parameterHostIDMap.emplace (hostParameterID, static_cast<int> (parameters.size()));
    parameters.emplace_back (std::move (parameter));
}

bool AudioProcessorBase::replaceParameters (int offset, int count, Span<const AudioParameter::Ptr> replacements)
{
    auto updated = parameters;
    updated.erase (updated.begin() + offset, updated.begin() + offset + count);
    if (! replacements.empty())
        updated.insert (updated.begin() + offset, replacements.begin(), replacements.end());

    decltype (parameterMap) byID;
    decltype (parameterHostIDMap) byHostID;
    for (size_t i = 0; i < updated.size(); ++i)
    {
        const auto& parameter = updated[i];
        const auto hostID = parameter->hasExplicitHostParameterID() ? parameter->getHostParameterID() : static_cast<uint32> (i);
        if (! byID.emplace (parameter->getID(), parameter).second || ! byHostID.emplace (hostID, static_cast<int> (i)).second)
            return false;
    }

    std::vector<AudioParameter::Ptr> pending;
    parameterChangeQueue.readChanges ([&] (int index) { pending.push_back (parameters[static_cast<size_t> (index)]); });
    for (int i = offset; i < offset + count; ++i)
        parameters[static_cast<size_t> (i)]->removeChangeQueue (parameterChangeQueue);

    parameters.swap (updated);
    parameterMap.swap (byID);
    parameterHostIDMap.swap (byHostID);
    parameterChangeQueue.resize (static_cast<int> (parameters.size()));
    for (size_t i = static_cast<size_t> (offset); i < parameters.size(); ++i)
        parameters[i]->addChangeQueue (parameterChangeQueue, static_cast<int> (i));

    for (const auto& parameter : pending)
        parameterChangeQueue.markChanged (getParameterIndex (*parameter));

    return true;
}

AudioParameter::Ptr AudioProcessorBase::getParameterByID (StringRef parameterID) const
{
    const auto iterator = parameterMap.find (String (parameterID));
    return iterator != parameterMap.end() ? iterator->second : nullptr;
}

AudioParameter::Ptr AudioProcessorBase::getParameterByHostID (uint32 hostParameterID) const
{
    const auto index = getParameterIndexByHostID (hostParameterID);
    return index >= 0 ? parameters[static_cast<size_t> (index)] : nullptr;
}

int AudioProcessorBase::getParameterIndexByHostID (uint32 hostParameterID) const
{
    const auto iterator = parameterHostIDMap.find (hostParameterID);
    return iterator != parameterHostIDMap.end() ? iterator->second : -1;
}

int AudioProcessorBase::getParameterIndex (const AudioParameter& parameter) const noexcept
{
    for (const auto& registration : parameter.changeQueues)
        if (registration.queue == &parameterChangeQueue)
            return registration.index;

    return -1;
}

uint32 AudioProcessorBase::getHostParameterID (const AudioParameter& parameter) const noexcept
{
    const auto index = getParameterIndex (parameter);
    if (index < 0)
        return AudioParameter::invalidHostParameterID;

    return parameter.hasExplicitHostParameterID() ? parameter.getHostParameterID() : static_cast<uint32> (index);
}

AudioParameter::Ptr AudioProcessorBase::getBypassParameter() const
{
    for (const auto& parameter : parameters)
    {
        if (parameter->isBypass())
            return parameter;
    }

    return nullptr;
}

void AudioProcessorBase::setHostInfo (const HostInfo& newInfo)
{
    if (hostInfo == newInfo)
        return;

    hostInfo = newInfo;
    hostInfoChanged (hostInfo);
}

void AudioProcessorBase::addListener (Listener* listener)
{
    listeners.add (listener);
}

void AudioProcessorBase::removeListener (Listener* listener)
{
    listeners.remove (listener);
}

void AudioProcessorBase::updateHostDisplay (ChangeDetails details)
{
    listeners.call (&Listener::audioProcessorChanged, this, details);
}

//==============================================================================

Result AudioProcessorBase::loadStateFromDataTree (const DataTree& state)
{
    ignoreUnused (state);
    return Result::fail ("Processor does not support DataTree state");
}

Result AudioProcessorBase::saveStateIntoDataTree (DataTree& state)
{
    ignoreUnused (state);
    return Result::fail ("Processor does not support DataTree state");
}

Result AudioProcessorBase::loadStateFromMemory (const MemoryBlock& memoryBlock)
{
    if (! supportsDataTreeState())
        return Result::fail ("Processor does not support binary state");

    MemoryInputStream stream (memoryBlock, false);
    auto xml = parseXML (stream.readEntireStreamAsString());

    if (xml == nullptr)
        return Result::fail ("Processor state is not valid XML");

    auto state = DataTree::fromXml (*xml);
    if (! state.isValid())
        return Result::fail ("Processor state is not a valid DataTree");

    return loadStateFromDataTree (state);
}

Result AudioProcessorBase::saveStateIntoMemory (MemoryBlock& memoryBlock)
{
    if (! supportsDataTreeState())
        return Result::fail ("Processor does not support binary state");

    DataTree state;
    if (const auto result = saveStateIntoDataTree (state); result.failed())
        return result;

    auto xml = state.createXml();
    if (xml == nullptr)
        return Result::fail ("Processor DataTree state is invalid");

    MemoryOutputStream stream (memoryBlock, false);
    xml->writeTo (stream);
    stream.flush();

    return Result::ok();
}

//==============================================================================

void AudioProcessorBase::suspendProcessing (bool shouldSuspend)
{
    auto lock = CriticalSection::ScopedLockType (processLock);

    processIsSuspended.fetch_add (shouldSuspend ? 1 : -1);
}

bool AudioProcessorBase::isSuspended() const
{
    return processIsSuspended.load() > 0;
}

//==============================================================================

void AudioProcessorBase::setLatencySamples (int newLatencySamples)
{
    const auto clampedLatencySamples = jmax (0, newLatencySamples);
    const auto oldLatencySamples = latencySamples.exchange (clampedLatencySamples);

    if (oldLatencySamples != clampedLatencySamples)
        updateHostDisplay (ChangeDetails().withLatencyChanged (true));
}

//==============================================================================

void AudioProcessorBase::setPlaybackConfiguration (float sampleRate, int samplesPerBlock)
{
    this->sampleRate = sampleRate;
    this->samplesPerBlock = samplesPerBlock;
}

} // namespace yup
