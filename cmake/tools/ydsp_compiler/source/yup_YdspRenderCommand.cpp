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

#include "yup_YdspCommands.h"
#include <yup_dsp_jit/yup_dsp_jit.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace
{
using namespace yup;

bool integerIn (const var& value, int low, int high)
{
    return value.isInt() && static_cast<int> (value) >= low && static_cast<int> (value) <= high;
}

bool floatInRange (const var& value)
{
    return (value.isInt() || value.isInt64() || value.isDouble())
        && std::abs (static_cast<double> (value)) <= std::numeric_limits<float>::max();
}

using Channels = std::vector<std::vector<float>>;

bool readChannels (const var& data, int count, int frames, Channels& channels)
{
    if (! data.isArray() || data.size() != count)
        return false;

    for (const auto& row : *data.getArray())
    {
        if (! row.isArray() || row.size() != frames)
            return false;

        auto& channel = channels.emplace_back();
        channel.reserve (frames);
        for (const auto& sample : *row.getArray())
        {
            if (! floatInRange (sample))
                return false;
            channel.push_back (static_cast<float> (sample));
        }
    }
    return true;
}

Result bindSamples (YdspAudioGraph& graph, const var& samples, size_t required)
{
    if (! samples.isArray() || samples.size() > 256 || (required != 0 && static_cast<size_t> (samples.size()) != required))
        return Result::fail ("Expected sample PCM data in slot order for every declared sample (at most 256)");

    int slot = 0;
    for (const auto& sample : *samples.getArray())
    {
        const auto& rows = sample["channels"];
        if (! sample.isObject() || sample.getDynamicObject()->getProperties().size() != 2
            || ! integerIn (sample["sampleRate"], 1, 384000) || ! rows.isArray() || rows.size() < 1 || rows.size() > 16)
            return Result::fail ("Expected sampleRate and 1..16 channels for sample " + String (slot));

        Channels pcm;
        const int frames = rows[0].size();
        if (frames < 1 || frames > 65536 || ! readChannels (rows, rows.size(), frames, pcm))
            return Result::fail ("Expected equal sample channels of 1..65536 finite frames for sample " + String (slot));

        std::vector<const float*> pointers;
        for (const auto& channel : pcm)
            pointers.push_back (channel.data());
        if (auto bound = graph.bindSample (slot, pointers, frames, static_cast<double> (sample["sampleRate"])); bound.failed())
            return bound;
        ++slot;
    }
    return Result::ok();
}

struct BlockSizes
{
    int frames = 0, maxBlock = 0;
};

BlockSizes readBlocks (const var& blocks)
{
    BlockSizes sizes;
    if (! blocks.isArray())
        return {};
    for (const auto& block : *blocks.getArray())
    {
        if (! integerIn (block, 1, std::min (4096, 65536 - sizes.frames)))
            return {};
        sizes.frames += static_cast<int> (block);
        sizes.maxBlock = std::max (sizes.maxBlock, static_cast<int> (block));
    }
    return sizes;
}

Result render (YdspAudioGraph& graph, const var& request, BlockSizes sizes, size_t requiredSamples, var& response)
{
    const auto& blocks = request["blocks"];
    const auto [frames, maxBlock] = sizes;

    const int numInputs = graph.getInputStreamCount();
    const int numOutputs = graph.getOutputStreamCount();
    if (numInputs > 16 || numOutputs > 16 || graph.getEventInputCount() > 16)
        return Result::fail ("Render supports at most 16 input streams, output streams and event inputs each");
    for (int i = 0; i < numInputs; ++i)
        if (graph.getInputStreamType (i) != YdspElementType::float32)
            return Result::fail ("Render requires float32 inputs");
    for (int i = 0; i < numOutputs; ++i)
        if (graph.getOutputStreamType (i) != YdspElementType::float32)
            return Result::fail ("Render requires float32 outputs");

    Channels inputs, reference;
    if (! readChannels (request["inputs"], numInputs, frames, inputs))
        return Result::fail ("Expected one full array of finite float32 samples per input stream");

    const bool compare = request.hasProperty ("reference");
    const auto& absolute = request["absTolerance"];
    const auto& relative = request["relTolerance"];
    if (compare)
    {
        if (! readChannels (request["reference"], numOutputs, frames, reference))
            return Result::fail ("Expected one full array of finite float32 reference samples per output stream");
        if (! floatInRange (absolute) || ! floatInRange (relative) || static_cast<double> (absolute) < 0 || static_cast<double> (relative) < 0)
            return Result::fail ("Reference requires nonnegative absTolerance and relTolerance");
    }

    const auto& events = request["events"];
    if (request.hasProperty ("events") && (! events.isArray() || events.size() > 4096))
        return Result::fail ("Expected an array of at most 4096 events");
    const bool hasTransport = request.hasProperty ("transport");
    const bool hasQuantization = request.hasProperty ("allowQuantizedAutomation");
    if (hasQuantization && ! request["allowQuantizedAutomation"].isBool())
        return Result::fail ("Expected boolean allowQuantizedAutomation");
    const bool quantize = hasQuantization && static_cast<bool> (request["allowQuantizedAutomation"]);
    if (request.getDynamicObject()->getProperties().size() != 3 + request.hasProperty ("events") + request.hasProperty ("samples") + hasTransport + hasQuantization + (compare ? 3 : 0))
        return Result::fail ("Unexpected render field or tolerances without reference");

    AudioPlayHead::PositionInfo position;
    if (hasTransport)
    {
        const auto& transport = request["transport"];
        const auto& time = transport["timeInSamples"];
        if (! transport.isObject() || transport.getDynamicObject()->getProperties().size() != 4
            || ! transport["playing"].isBool() || ! (time.isInt() || time.isInt64())
            || ! floatInRange (transport["ppq"]) || ! floatInRange (transport["bpm"])
            || static_cast<float> (transport["bpm"]) <= 0.0f)
            return Result::fail ("Expected transport with boolean playing, integer timeInSamples, finite ppq and positive bpm");

        position.setIsPlaying (static_cast<bool> (transport["playing"]));
        position.setTimeInSamples (static_cast<int64> (time));
        position.setPpqPosition (static_cast<double> (transport["ppq"]));
        position.setBpm (static_cast<double> (transport["bpm"]));
    }

    if (requiredSamples != 0 || request.hasProperty ("samples"))
        if (auto bound = bindSamples (graph, request["samples"], requiredSamples); bound.failed())
            return bound;

    if (auto prepared = graph.prepare (static_cast<double> (request["sampleRate"]), maxBlock); prepared.failed())
        return prepared;

    Channels outputs (numOutputs, std::vector<float> (frames));
    std::vector<YdspInputBuffer> sources (numInputs);
    std::vector<YdspOutputBuffer> destinations (numOutputs);
    std::vector<MidiBuffer> midi (graph.getEventInputCount());
    std::vector<const MidiBuffer*> ports;
    for (const auto& buffer : midi)
        ports.push_back (&buffer);
    std::vector<YdspAutomationEvent> automation;
    MidiBuffer midiOut;
    midiOut.ensureSize (graph.getMidiOutputBufferSizeBytes());
    Array<var> emitted;

    int start = 0, nextEvent = 0, previous = 0;
    for (const auto& block : *blocks.getArray())
    {
        const int size = block;
        for (int i = 0; i < numInputs; ++i)
            sources[i] = Span<const float> (inputs[i].data() + start, static_cast<size_t> (size));
        for (int i = 0; i < numOutputs; ++i)
            destinations[i] = Span<float> (outputs[i].data() + start, static_cast<size_t> (size));

        for (auto& buffer : midi)
            buffer.clear();
        automation.clear();
        while (nextEvent < events.size())
        {
            const auto& event = events[nextEvent];
            if (! event.isObject() || ! integerIn (event["sample"], previous, frames - 1))
                return Result::fail ("Expected events in sample order within the render");
            const int sample = event["sample"];
            if (sample >= start + size)
                break;
            if (event.getDynamicObject()->getProperties().size() != 3)
                return Result::fail ("Expected sample with input and midi, or parameter and value");

            const int offset = sample - start;
            if (event.hasProperty ("midi"))
            {
                const auto& bytes = event["midi"];
                if (! integerIn (event["input"], 0, graph.getEventInputCount() - 1)
                    || ! bytes.isArray() || bytes.size() != 3
                    || ! (integerIn (bytes[0], 128, 191) || integerIn (bytes[0], 224, 239))
                    || ! integerIn (bytes[1], 0, 127) || ! integerIn (bytes[2], 0, 127))
                    return Result::fail ("Expected an event input index and a three-byte MIDI channel message");
                if (! midi[static_cast<int> (event["input"])].addEvent (MidiMessage (static_cast<int> (bytes[0]), static_cast<int> (bytes[1]), static_cast<int> (bytes[2])), offset))
                    return Result::fail ("Could not queue MIDI event");
            }
            else
            {
                const auto& parameter = event["parameter"];
                if (! parameter.isString() || ! floatInRange (event["value"]))
                    return Result::fail ("Expected parameter name and finite float32 value");
                const auto name = parameter.toString();
                const int slot = graph.getParameterSlot (name);
                if (slot < 0 || graph.getParameterType (name) != YdspElementType::float32)
                    return Result::fail ("Unknown or non-float32 parameter: " + name);
                automation.push_back ({ slot, offset, static_cast<float> (event["value"]) });
            }
            previous = sample;
            ++nextEvent;
        }

        midiOut.clear();
        const auto result = graph.process ({ sources, destinations, size, ports, automation, &midiOut,
                                            hasTransport ? &position : nullptr, hasTransport ? start : 0, quantize });
        if (result == YdspProcessResult::unsupportedAutomation)
            return Result::fail ("Undersampled automation requires allowQuantizedAutomation: true");
        if (result != YdspProcessResult::ok || graph.getDroppedEventCount() || graph.getDroppedOutputEventCount())
            return Result::fail ("Processing failed or events were dropped at block starting at sample " + String (start));
        for (const auto event : midiOut)
        {
            if (emitted.size() == 4096)
                return Result::fail ("Render exceeds 4096 MIDI output events");
            Array<var> bytes;
            for (int i = 0; i < event.numBytes; ++i)
                bytes.add (static_cast<int> (event.data[i]));
            emitted.add (var::object ({ { "sample", start + event.samplePosition }, { "midi", std::move (bytes) } }));
        }
        start += size;
    }

    Array<var> rows;
    double maxError = 0;
    var mismatch;
    for (int i = 0; i < numOutputs; ++i)
    {
        Array<var> row;
        row.ensureStorageAllocated (frames);
        for (int j = 0; j < frames; ++j)
        {
            const double actual = outputs[i][j];
            if (! std::isfinite (actual))
                return Result::fail ("Non-finite output at sample " + String (j));
            row.add (actual);
            if (! compare)
                continue;
            const double expected = reference[i][j];
            const double error = std::abs (actual - expected);
            maxError = std::max (maxError, error);
            const double allowed = static_cast<double> (absolute) + static_cast<double> (relative) * std::abs (expected);
            if (mismatch.isVoid() && error > allowed)
                mismatch = var::object ({ { "channel", i }, { "sample", j }, { "expected", expected }, { "actual", actual },
                                          { "absoluteError", error }, { "allowedError", allowed } });
        }
        rows.add (std::move (row));
    }
    response = var::object ({ { "sampleRate", request["sampleRate"] }, { "blocks", blocks }, { "outputs", std::move (rows) }, { "midiOut", std::move (emitted) } });
    if (compare)
        response.getDynamicObject()->setProperty ("comparison", var::object ({ { "passed", mismatch.isVoid() }, { "maxAbsoluteError", maxError }, { "firstMismatch", mismatch } }));
    if (! mismatch.isVoid())
        return Result::fail ("Render differs from reference at channel " + mismatch["channel"].toString() + ", sample " + mismatch["sample"].toString());
    return Result::ok();
}
} // namespace

int runYdspRenderCommand (int argc, char** argv)
{
    using namespace yup;
    const auto usage = []
    {
        std::cerr << "Usage: yup_dsp_compiler render <input.ydsp|input.ydsp-project> --request FILE [--main NAME] [--reference FILE]\n"
                  << "  --reference reads a previous render JSON; specify absTolerance and relTolerance in the request\n";
        return 2;
    };
    if ((argc != 5 && argc != 7 && argc != 9) || argv[2][0] == '-')
        return usage();

    const auto cwd = File::getCurrentWorkingDirectory();
    const auto file = cwd.getChildFile (argv[2]);
    const bool project = file.hasFileExtension ("ydsp-project");
    if (! project && ! file.hasFileExtension ("ydsp"))
        return usage();
    String path, mainOverride, referencePath;
    for (int i = 3; i < argc; i += 2)
    {
        const String option (argv[i]);
        if (argv[i + 1][0] == '-' || argv[i + 1][0] == '\0')
            return usage();
        if (option == "--request" && path.isEmpty())
            path = argv[i + 1];
        else if (option == "--main" && project && mainOverride.isEmpty())
            mainOverride = argv[i + 1];
        else if (option == "--reference" && referencePath.isEmpty())
            referencePath = argv[i + 1];
        else
            return usage();
    }
    if (path.isEmpty())
        return usage();

    const auto probe = cwd.getChildFile (path);
    if (! file.existsAsFile() || ! probe.existsAsFile() || probe.getSize() > 4 * 1024 * 1024)
    {
        std::cerr << "Expected an existing patch and a JSON request file up to 4 MiB\n";
        return 1;
    }
    auto request = JSON::parse (probe);
    if (! request.isObject())
    {
        std::cerr << "Expected a JSON request object\n";
        return 1;
    }
    const auto sizes = readBlocks (request["blocks"]);
    if (! integerIn (request["sampleRate"], 1, 384000) || sizes.frames == 0)
    {
        std::cerr << "Expected sampleRate (1..384000) and nonempty blocks of 1..4096 samples, at most 65536 samples total\n";
        return 1;
    }
    if (referencePath.isNotEmpty())
    {
        if (request.hasProperty ("reference"))
        {
            std::cerr << "Cannot combine --reference with an inline reference\n";
            return 1;
        }
        const auto baseline = cwd.getChildFile (referencePath);
        if (! baseline.existsAsFile() || baseline.getSize() > 32 * 1024 * 1024)
        {
            std::cerr << "Expected an existing reference JSON file up to 32 MiB: " << referencePath << "\n";
            return 1;
        }
        const auto previous = JSON::parse (baseline);
        if (! previous.isObject() || ! previous["outputs"].isArray())
        {
            std::cerr << "Expected a reference JSON object with an outputs array: " << referencePath << "\n";
            return 1;
        }
        if (! integerIn (previous["sampleRate"], 1, 384000) || previous["sampleRate"] != request["sampleRate"])
        {
            std::cerr << "Reference sampleRate must match the request: " << referencePath << "\n";
            return 1;
        }
        if (readBlocks (previous["blocks"]).frames != sizes.frames)
        {
            std::cerr << "Reference blocks must be valid and match the request's total frame count: " << referencePath << "\n";
            return 1;
        }
        request.getDynamicObject()->setProperty ("reference", previous["outputs"]);
    }

    YdspCompileOptions options;
    options.fastMath = false;
    YdspCompiler compiler;
    auto graph = project ? compiler.compileProject (file, options, mainOverride)
                         : compiler.compile (file.loadFileAsString(), options, file.getFullPathName());
    if (graph.failed())
    {
        const auto& diagnostics = compiler.getDiagnostics();
        std::cerr << (diagnostics.hasErrors() ? diagnostics.toString() : graph.getErrorMessage()) << "\n";
        return 1;
    }
    var response;
    const auto result = render (*graph.getReference(), request, sizes, compiler.getProjectSamples().size(), response);
    if (! response.isVoid())
        std::cout << JSON::toString (response, true, 17).toStdString() << "\n";
    if (result.failed())
        std::cerr << result.getErrorMessage() << "\n";
    return result.failed() ? 1 : 0;
}
