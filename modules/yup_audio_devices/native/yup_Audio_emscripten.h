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

/** Schedules setup in the device's AudioWorklet realm, outside render callbacks.

    Call on the browser main thread with an open device. Tasks posted while the
    worklet starts are queued. Closing the device can cancel pending tasks, but
    already dispatched tasks can outlive the device. Capture owned data only.
    This is not a realtime API. Returns false if the task cannot be scheduled.
*/
bool postToAudioWorklet (AudioIODevice& device, std::function<void()> task);

} // namespace yup
