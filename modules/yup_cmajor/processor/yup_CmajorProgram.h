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

//==============================================================================
/**
    A Cmajor program compiled to C++, ready to be run by a CmajorProcessor.

    Build one from the class `cmaj generate --target=cpp` writes for a patch, which the
    `yup_add_cmajor_patch` CMake function generates when building:

    @code
    #include "MySynth.h" // generated, defines the class MySynth

    auto program = CmajorProgram::fromGenerated<MySynth>();
    @endcode

    A generated class is self-contained and yours to ship: nothing of the Cmajor engine is
    compiled or linked.

    @see CmajorProcessor
*/
class YUP_API CmajorProgram
{
public:
    //==============================================================================
    /** An event read from an output endpoint of a Performer. */
    struct OutputEvent
    {
        uint32 frame = 0; /**< The frame it was written at, counted from the start of the last advance. */
        uint32 type = 0;  /**< The index of its type, for endpoints carrying several. */
        uint32 size = 0;  /**< The size of its data, in bytes. */
    };

    //==============================================================================
    /**
        A running instance of a program.

        It mirrors the calls of a generated class: endpoints are addressed by handle, audio
        frames are interleaved, values and events are packed scalars where a bool takes 4
        bytes. Handles come from getEndpointHandle(), and only valid ones may be passed.

        Nothing here locks or allocates. All calls but getEndpointHandle() and
        getMaxSampleRate() belong to the thread rendering the instance.
    */
    class Performer
    {
    public:
        /** Destructor. */
        virtual ~Performer() = default;

        /** Returns the handle of an endpoint, or 0 when the program has none with that ID. */
        virtual uint32 getEndpointHandle (const String& endpointID) const = 0;

        /** Returns the highest sample rate the program runs at. */
        virtual double getMaxSampleRate() const = 0;

        /** Starts the instance at a sample rate, which must not exceed getMaxSampleRate(). */
        virtual void initialise (int32 sessionID, double sampleRate) = 0;

        /** Returns the instance to its initial state. Call after initialise() only. */
        virtual void reset() = 0;

        /** Provides the frames of an input stream for the next advance. */
        virtual void setInputFrames (uint32 endpoint, const void* frames, uint32 numFrames) = 0;

        /** Sets an input value, reached over a number of frames. */
        virtual void setValue (uint32 endpoint, const void* value, int32 rampFrames) = 0;

        /** Sends an event to an input endpoint of a single type. */
        virtual void addEvent (uint32 endpoint, const void* event) = 0;

        /** Renders a number of frames, up to CmajorProgram::maxFramesPerBlock. */
        virtual void advance (uint32 numFrames) = 0;

        /** Copies the frames an output stream rendered in the last advance. */
        virtual void copyOutputFrames (uint32 endpoint, void* frames, uint32 numFrames) = 0;

        /** Copies the current value of an output value endpoint. */
        virtual void copyOutputValue (uint32 endpoint, void* value) = 0;

        /** Returns the number of events written to an output endpoint since they were reset.

            It can exceed CmajorProgram::eventBufferSize, the number of events that were kept.
        */
        virtual uint32 getNumOutputEvents (uint32 endpoint) = 0;

        /** Copies the data of an output event, of at most CmajorProgram::maxOutputEventSize bytes. */
        virtual OutputEvent readOutputEvent (uint32 endpoint, uint32 index, void* data) = 0;

        /** Forgets the events of an output endpoint. */
        virtual void resetOutputEvents (uint32 endpoint) = 0;
    };

    //==============================================================================
    /** Returns the program of a class written by `cmaj generate --target=cpp`. */
    template <typename GeneratedClass>
    static CmajorProgram fromGenerated();

    //==============================================================================
    /** The endpoints of the program, as the JSON Cmajor describes them with. */
    String details;

    /** The largest number of frames a Performer advances at once. */
    uint32 maxFramesPerBlock = 0;

    /** The number of events an output endpoint keeps between two resets. */
    uint32 eventBufferSize = 0;

    /** The size of the largest output event, in bytes. */
    uint32 maxOutputEventSize = 0;

    /** The latency of the program, in frames. */
    double latency = 0.0;

    /** Creates a running instance of the program. */
    std::function<std::unique_ptr<Performer>()> createPerformer;

private:
    template <typename GeneratedClass>
    class GeneratedPerformer;
};

//==============================================================================
template <typename GeneratedClass>
class CmajorProgram::GeneratedPerformer final : public Performer
{
public:
    uint32 getEndpointHandle (const String& endpointID) const override
    {
        return GeneratedClass::getEndpointHandleForName (endpointID.toRawUTF8());
    }

    double getMaxSampleRate() const override
    {
        return generated.getMaxFrequency();
    }

    void initialise (int32 sessionID, double sampleRate) override
    {
        generated.initialise (sessionID, sampleRate);
    }

    void reset() override
    {
        generated.reset();
    }

    void setInputFrames (uint32 endpoint, const void* frames, uint32 numFrames) override
    {
        generated.setInputFrames (endpoint, frames, numFrames, 0);
    }

    void setValue (uint32 endpoint, const void* value, int32 rampFrames) override
    {
        generated.setValue (endpoint, value, rampFrames);
    }

    void addEvent (uint32 endpoint, const void* event) override
    {
        generated.addEvent (endpoint, 0, static_cast<const unsigned char*> (event));
    }

    void advance (uint32 numFrames) override
    {
        generated.advance (static_cast<int32> (numFrames));
    }

    void copyOutputFrames (uint32 endpoint, void* frames, uint32 numFrames) override
    {
        generated.copyOutputFrames (endpoint, frames, numFrames);
    }

    void copyOutputValue (uint32 endpoint, void* value) override
    {
        generated.copyOutputValue (endpoint, value);
    }

    uint32 getNumOutputEvents (uint32 endpoint) override
    {
        return generated.getNumOutputEvents (endpoint);
    }

    OutputEvent readOutputEvent (uint32 endpoint, uint32 index, void* data) override
    {
        const auto type = generated.getOutputEventType (endpoint, index);
        const auto frame = generated.readOutputEvent (endpoint, index, static_cast<unsigned char*> (data));

        return { frame, type, GeneratedClass::getOutputEventDataSize (endpoint, type) };
    }

    void resetOutputEvents (uint32 endpoint) override
    {
        generated.resetOutputEventCount (endpoint);
    }

private:
    GeneratedClass generated;
};

//==============================================================================
template <typename GeneratedClass>
CmajorProgram CmajorProgram::fromGenerated()
{
    CmajorProgram program;
    program.details = String::fromUTF8 (GeneratedClass::programDetailsJSON);
    program.maxFramesPerBlock = GeneratedClass::maxFramesPerBlock;
    program.eventBufferSize = GeneratedClass::eventBufferSize;
    program.maxOutputEventSize = GeneratedClass::maxOutputEventSize;
    program.latency = GeneratedClass::latency;
    program.createPerformer = []() -> std::unique_ptr<Performer>
    {
        return std::make_unique<GeneratedPerformer<GeneratedClass>>();
    };

    return program;
}

} // namespace yup
