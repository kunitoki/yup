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

ChildProcess::ChildProcess() {}

ChildProcess::~ChildProcess() {}

bool ChildProcess::start (const String& command, int streamFlags)
{
    return start (command, Options { .streamFlags = streamFlags });
}

bool ChildProcess::start (const StringArray& args, int streamFlags)
{
    return start (args, Options { .streamFlags = streamFlags });
}

bool ChildProcess::start (const String& command, const StringPairArray& environment, int streamFlags)
{
    return start (command, Options { .streamFlags = streamFlags, .environment = environment });
}

bool ChildProcess::start (const StringArray& args, const StringPairArray& environment, int streamFlags)
{
    return start (args, Options { .streamFlags = streamFlags, .environment = environment });
}

bool ChildProcess::isRunning() const
{
    return activeProcess != nullptr && activeProcess->isRunning();
}

int ChildProcess::readProcessOutput (void* dest, int numBytes)
{
    return activeProcess != nullptr ? activeProcess->read (dest, numBytes) : 0;
}

int ChildProcess::readAvailableOutput (void* dest, int numBytes)
{
    if (numBytes < 0 || (dest == nullptr && numBytes != 0))
        return -1;

    return activeProcess != nullptr && numBytes > 0 ? activeProcess->read (dest, numBytes, false) : 0;
}

bool ChildProcess::kill()
{
    return activeProcess == nullptr || activeProcess->killProcess();
}

uint32 ChildProcess::getExitCode() const
{
    return activeProcess != nullptr ? activeProcess->getExitCode() : 0;
}

bool ChildProcess::waitForProcessToFinish (const int timeoutMs) const
{
    const auto start = Time::getMillisecondCounter();

    do
    {
        if (! isRunning())
            return true;

        Thread::sleep (2);
    } while (timeoutMs < 0 || Time::getMillisecondCounter() - start < (uint32) timeoutMs);

    return false;
}

String ChildProcess::readAllProcessOutput()
{
    MemoryOutputStream result;

    for (;;)
    {
        char buffer[512];
        auto num = readProcessOutput (buffer, sizeof (buffer));

        if (num <= 0)
            break;

        result.write (buffer, (size_t) num);
    }

    return result.toString();
}

} // namespace yup
