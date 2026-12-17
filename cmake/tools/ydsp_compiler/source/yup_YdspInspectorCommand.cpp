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

#include <iostream>

using namespace yup;

static void printBundleRevisions()
{
    std::cout << "language: " << YdspBundle::languageVersion << "\n"
              << "runtime ABI: " << YdspBundle::runtimeAbiVersion << "\n"
              << "native ABI: " << YdspBundle::nativeAbiVersion << "\n"
              << "codegen revision: " << YdspBundle::codegenRevision << "\n";
}

static int inspectBundle (const File& file, bool listSources)
{
    auto loaded = YdspBundle::loadFromFile (file);
    if (loaded.failed())
    {
        std::cerr << loaded.getErrorMessage().toStdString() << "\n";
        return 2;
    }

    const auto& bundle = loaded.getReference();
    std::cout << "sources: " << bundle.getSources().size() << "\n"
              << "diagnostics: " << bundle.getDiagnostics().getCount() << "\n"
              << "native targets: " << bundle.getNativeTargets().joinIntoString (", ").toStdString() << "\n"
              << "wasm kernels: " << bundle.getWasmModules().size() << "\n";
    std::cout << "bundle format: " << bundle.getFormatVersion() << "\n";
    printBundleRevisions();

    for (size_t i = 0; i < bundle.getNativeArtifacts().size(); ++i)
    {
        const auto& artifact = bundle.getNativeArtifacts()[i];
        size_t bytes = 0;
        for (const auto& kernel : artifact.kernels)
            bytes += kernel.code.size();
        std::cout << bundle.getNativeTargets()[static_cast<int> (i)].toStdString()
                  << ": " << artifact.kernels.size() << " kernels, " << bytes << " bytes\n";
    }

    if (listSources)
    {
        for (const auto& source : bundle.getSources())
            std::cout << source.id.toStdString() << (source.isRoot ? " (root)" : "") << "\n";
        for (size_t i = 0; i < bundle.getSamples().size(); ++i)
        {
            const auto& sample = bundle.getSamples()[i];
            std::cout << "sample " << i << ": " << sample.path << ", " << sample.bytes.size() << " bytes\n";
        }
    }

    return 0;
}

int runYdspInspectorCommand (int argc, char** argv)
{
    if (String (argv[1]) == "--version")
    {
        if (argc != 2)
        {
            std::cerr << "Usage: yup_dsp_compiler --version\n";
            return 2;
        }

        std::cout << "YUP: " << YUP_VERSION_STRING << "\n"
                  << "bundle formats: " << YdspBundle::patchFormatVersion << ", " << YdspBundle::projectFormatVersion << ", " << YdspBundle::sampleFormatVersion << "\n";
        printBundleRevisions();
        std::cout << "C11 kernel ABI: " << YDSP_KERNEL_ABI_REVISION << "\n";
        return 0;
    }

    if (argc < 3 || argc > 4 || (argc == 4 && String (argv[3]) != "--list"))
    {
        std::cerr << "Usage: yup_dsp_compiler --inspect <bundle.ydsb> [--list]\n";
        return 2;
    }
    return inspectBundle (File::getCurrentWorkingDirectory().getChildFile (argv[2]), argc == 4);
}

static var describePort (const YdspEndpointDecl& endpoint)
{
    static constexpr const char* kinds[] = { "inputStream", "outputStream", "inputParameter", "outputParameter", "inputEvent", "outputEvent" };
    const auto* kind = kinds[static_cast<size_t> (endpoint.kind)];
    if (endpoint.kind == YdspEndpointKind::inputEvent || endpoint.kind == YdspEndpointKind::outputEvent)
        return var::object ({ { "name", endpoint.name }, { "kind", kind } });

    return var::object ({ { "name", endpoint.name }, { "kind", kind }, { "type", toString (endpoint.type) }, { "channelCount", endpoint.channelCount } });
}

static var describeTopology (const YdspAnalyzedGraph& graph)
{
    Array<var> ports, nodes, edges, order;
    for (const auto* group : { &graph.inputStreams, &graph.outputStreams, &graph.inputValues, &graph.outputValues, &graph.inputEvents, &graph.outputEvents })
        for (const auto* endpoint : *group)
            ports.add (describePort (*endpoint));

    for (const auto& node : graph.nodes)
    {
        Array<var> nodePorts;
        for (const auto& endpoint : node.endpoints())
            nodePorts.add (describePort (endpoint));

        nodes.add (var::object ({ { "name", node.instanceName },
                                  { "processor", node.targetName() },
                                  { "ports", nodePorts },
                                  { "voiceCount", node.voiceCount },
                                  { "rateMultiplier", node.rateMultiplier },
                                  { "rateDivider", node.rateDivider },
                                  { "latencySamples", node.latencySamples } }));
    }

    const auto addEdge = [&] (const char* kind, int srcNode, int srcPort, int dstNode, int dstPort, int delay = 0, int compensation = 0)
    {
        edges.add (var::object ({ { "kind", kind },
                                  { "srcNode", srcNode },
                                  { "srcPort", srcPort },
                                  { "dstNode", dstNode },
                                  { "dstPort", dstPort },
                                  { "delaySamples", delay },
                                  { "compensationSamples", compensation } }));
    };

    for (const auto& edge : graph.edges)
        addEdge ("stream", edge.srcNode, edge.srcStream, edge.dstNode, edge.dstStream, edge.delaySamples, edge.compensationSamples);
    for (const auto& edge : graph.valueEdges)
        addEdge ("parameter", -1, edge.srcParam, edge.dstNode, edge.dstParam);
    for (const auto& edge : graph.meterEdges)
        addEdge ("meter", edge.srcNode, edge.srcMeter, -1, edge.dstMeter);
    for (const auto& edge : graph.eventEdges)
        addEdge ("event", edge.srcNode, edge.srcEndpoint, edge.dstNode, edge.dstEndpoint, 0, edge.compensationSamples);
    for (const int index : graph.topoOrder)
        order.add (index);

    return var::object ({ { "ports", ports }, { "nodes", nodes }, { "edges", edges }, { "topologicalOrder", order }, { "latencySamples", graph.latencySamples } });
}

var describeYdspExecution (const YdspExecutionReport& report)
{
    const auto describeKernel = [] (const YdspKernelReport& kernel)
    {
        Array<var> loops;
        for (const auto& loop : kernel.loopVectorization.loops)
            loops.add (var::object ({ { "loopId", loop.loopId }, { "widened", loop.widened() }, { "laneCount", loop.laneCount }, { "description", loop.describe() } }));

        Array<var> transforms;
        for (const auto& site : kernel.transforms)
            transforms.add (var::object ({ { "operation", site.inverse ? "ifft" : "fft" },
                                           { "size", site.size },
                                           { "bounded", site.bounded },
                                           { "iterationExpression", site.iterationExpression } }));

        return var::object ({ { "name", kernel.name },
                              { "isInit", kernel.isInit },
                              { "eventInput", kernel.eventInput },
                              { "transforms", transforms },
                              { "instructionCount", kernel.instructionCount },
                              { "boundedIterationCount", kernel.boundedIterationCount },
                              { "iterationExpression", kernel.iterationExpression },
                              { "provenRealtimeSafe", kernel.provenRealtimeSafe },
                              { "loopBounds", kernel.loopBounds },
                              { "vectorized", kernel.vectorized },
                              { "vectorWidth", kernel.vectorWidth },
                              { "loopVectorization", loops },
                              { "unrolled", kernel.unrolled },
                              { "reductionSplit", kernel.reductionSplit } });
    };

    Array<var> kernels, handlers, nodes;
    for (const auto& kernel : report.getKernels())
        kernels.add (describeKernel (kernel));
    for (const auto& handler : report.getEventHandlers())
        handlers.add (describeKernel (handler));
    for (const auto& node : report.getNodes())
        nodes.add (var::object ({ { "name", node.name },
                                  { "processor", node.processor },
                                  { "voiceCount", node.voiceCount },
                                  { "rateMultiplier", node.rateMultiplier },
                                  { "rateDivider", node.rateDivider },
                                  { "feedbackRegion", node.feedbackRegion },
                                  { "eventDriven", node.eventDriven },
                                  { "stateBytesPerVoice", node.stateBytesPerVoice },
                                  { "voiceScratchChannels", node.voiceScratchChannels } }));

    var prepared;
    if (const auto& p = report.getPrepared())
        prepared = var::object ({ { "sampleRate", p->sampleRate },
                                  { "maxBlockSize", p->maxBlockSize },
                                  { "maxEventsPerVoicePerBlock", p->maxEventsPerVoicePerBlock },
                                  { "maxAutomationPerNodePerBlock", p->maxAutomationPerNodePerBlock },
                                  { "maxOutputEventsPerBlock", p->maxOutputEventsPerBlock },
                                  { "maxScheduledEvents", p->maxScheduledEvents },
                                  { "scheduledSlots", p->scheduledSlots },
                                  { "handlerSlots", p->handlerSlots },
                                  { "automationSlots", p->automationSlots },
                                  { "outputEventSlots", p->outputEventSlots },
                                  { "carrySlots", p->carrySlots },
                                  { "midiOutputBytes", p->midiOutputBytes },
                                  { "stateBytes", p->stateBytes },
                                  { "streamScratchBytes", p->streamScratchBytes },
                                  { "isolationBytes", p->isolationBytes },
                                  { "voiceScratchBytes", p->voiceScratchBytes },
                                  { "batchScratchBytes", p->batchScratchBytes },
                                  { "delayBytes", p->delayBytes },
                                  { "rateBufferBytes", p->rateBufferBytes },
                                  { "maxVoiceFrames", p->maxVoiceFrames ? var (*p->maxVoiceFrames) : var() },
                                  { "feedbackVoiceFrames", p->feedbackVoiceFrames ? var (*p->feedbackVoiceFrames) : var() } });

    return var::object ({ { "totalBoundedIterations", report.getTotalBoundedIterations() },
                          { "provenRealtimeSafe", report.isProvenRealtimeSafe() },
                          { "nodes", nodes },
                          { "eventHandlers", handlers },
                          { "unknownCosts", report.getUnknownCosts() },
                          { "prepared", prepared },
                          { "kernels", kernels } });
}

int runYdspGraphCommand (int argc, char** argv)
{
    const auto usage = []
    {
        std::cerr << "Usage: yup_dsp_compiler graph <input.ydsp|input.ydsp-project> [--main NAME] [--json]\n";
        return 2;
    };

    if (argc < 3 || argv[2][0] == '-')
        return usage();

    const auto file = File::getCurrentWorkingDirectory().getChildFile (argv[2]);
    const bool project = file.hasFileExtension ("ydsp-project");
    if (! project && ! file.hasFileExtension ("ydsp"))
        return usage();

    String mainOverride;
    bool compact = false;
    for (int i = 3; i < argc; ++i)
    {
        const String option (argv[i]);
        if (option == "--json" && ! compact)
            compact = true;
        else if (option == "--main" && mainOverride.isEmpty() && i + 1 < argc && argv[i + 1][0] != '-' && argv[i + 1][0] != '\0')
            mainOverride = argv[++i];
        else
            return usage();
    }

    if (! project && mainOverride.isNotEmpty())
    {
        std::cerr << "--main requires a project\n";
        return 2;
    }
    if (! file.existsAsFile())
    {
        std::cerr << "Input not found: " << file.getFullPathName() << "\n";
        return 1;
    }

    var output;
    YdspCompileOptions options;
    options.onGraphAnalyzed = [&] (const YdspAnalyzedGraph& graph) { output = describeTopology (graph); };
    YdspCompiler compiler;
    auto result = project ? compiler.compileProject (file, options, mainOverride)
                          : compiler.compile (file.loadFileAsString(), options, file.getFullPathName());
    if (result.failed())
    {
        const auto& diagnostics = compiler.getDiagnostics();
        std::cerr << (diagnostics.hasErrors() ? diagnostics.toString() : result.getErrorMessage()) << "\n";
        return 1;
    }

    if (output.isVoid())
    {
        std::cerr << "No graph topology available for " << file.getFullPathName() << "\n";
        return 1;
    }

    Array<var> samples;
    for (const auto& sample : compiler.getProjectSamples())
        samples.add (var::object ({ { "slot", sample.slot }, { "path", sample.path } }));
    output.getDynamicObject()->setProperty ("samples", samples);
    output.getDynamicObject()->setProperty ("executionReport", describeYdspExecution (result.getReference()->getExecutionReport()));
    std::cout << JSON::toString (output, compact).toStdString() << "\n";
    return 0;
}
