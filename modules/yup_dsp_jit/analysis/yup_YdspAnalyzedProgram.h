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
/** The kind of a resolved symbol inside a process body. */
enum class YdspSymbolKind
{
    local,
    inputStream,      // audio input
    outputStream,     // audio output
    inputParameter,   // parameter (host-written, kernel-read)
    outputParameter,  // meter (kernel-written, host-read)
    stateScalar,      // a single-value state variable
    stateArray,       // an array-valued state variable
    arrayView,        // read-only function parameter bound to a state array
    builtinConstant,  // a built-in constant value
    eventParam        // the handler-bound event value (e.pitch / e.velocity)
};

/** Resolved information about a symbol. */
struct YdspSymbolInfo
{
    YdspSymbolKind kind = YdspSymbolKind::local;
    YdspValueType type = YdspValueType::float32Type;
    int index = -1;       // index into the owning endpoint/state list
    bool isArray = false; // state arrays, views and block-mode stream arrays
    bool isLet = false;   // locals only
    const YdspStructDecl* structType = nullptr;
    int vectorWidth = 0;
};

//==============================================================================
/** The provenance of a statically-provable loop bound. */
enum class YdspLoopBoundKind
{
    constant,            // a non-negative integer literal
    blockSize,           // the block size itself
    blockSizeMinusConst, // blockSize - k
    blockSizePlusConst   // blockSize + k
};

/** A statically-provable loop bound. */
struct YdspLoopBound
{
    YdspLoopBoundKind kind = YdspLoopBoundKind::constant;
    int constant = 0;

    /** Returns a human-readable rendering of the bound. */
    String toString() const;
};

//==============================================================================
/** The result of semantically analyzing a user-defined function. */
struct YdspAnalyzedFunc
{
    const YdspFuncDecl* decl = nullptr;
    YdspPrimitiveType returnType = YdspPrimitiveType::float32Type;
    bool hasReturnType = false;

    // Each one includes the functions it calls.
    bool accessesStreams = false;
    bool usesHiddenState = false; // mem, ', @ or smooth
    bool loopsOverBlock = false;  // a loop bounded by blockSize
    bool hasSideEffects = false;  // assigns a non-local, emits or cancels events
};

/** Returns true when `name` is a built-in YDSP intrinsic (abs, sin, ...).

    Single source of truth for the intrinsic name set: semantic analysis
    resolves calls against the same table this queries, and the compiler's
    import rename pass must agree on what a top-level function may never
    shadow, so the two share one list instead of mirroring each other.
*/
bool isIntrinsicName (StringRef name) noexcept;

//==============================================================================
/** One payload field of an event shape: the name a handler reads after `e.`,
    its byte offset inside YdspEventContext, and its value type. */
struct YdspEventFieldDesc
{
    const char* name = nullptr;
    int byteOffset = 0;
    YdspValueType type = YdspValueType::float32Type;
};

/** The declaration name and legal payload fields of one processor-scope event
    shape. Trailing unused field entries have a null `name`. */
struct YdspEventShapeDesc
{
    YdspEventShape shape = YdspEventShape::noteOn;
    const char* name = nullptr;
    std::array<YdspEventFieldDesc, 6> fields {};
};

/** Every built-in processor-scope event shape with its legal payload fields.

    This is the single source of truth shared by the parser-facing whitelist,
    the semantic analyzer (which resolves `e.<field>`), the IR builder (which
    lowers it to an offset-carrying load) and the runtime (which fills the
    matching YdspEventContext slot). Adding a shape is a table edit.

    All floats are normalized to [0, 1] except `.pitch` (MIDI note scale) and
    `.bendSemitones` (signed semitones). `.isLegato` reads bit 0 of the flags
    word, so it is declared as a bool over the `flags` offset. Note shapes
    use the controller/program index slot for their note identity.
*/
inline constexpr std::array<YdspEventShapeDesc, numBuiltinEventShapes> ydspEventShapes { {
    { YdspEventShape::noteOn,
      "noteOn",
      { { { "pitch", static_cast<int> (offsetof (YdspEventContext, pitch)), YdspValueType::float32Type },
          { "velocity", static_cast<int> (offsetof (YdspEventContext, velocity)), YdspValueType::float32Type },
          { "bendSemitones", static_cast<int> (offsetof (YdspEventContext, bend)), YdspValueType::float32Type },
          { "isLegato", static_cast<int> (offsetof (YdspEventContext, flags)), YdspValueType::boolType },
          { "noteId", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "channel", static_cast<int> (offsetof (YdspEventContext, channel)), YdspValueType::int32Type } } } },

    { YdspEventShape::noteOff,
      "noteOff",
      { { { "pitch", static_cast<int> (offsetof (YdspEventContext, pitch)), YdspValueType::float32Type },
          { "velocity", static_cast<int> (offsetof (YdspEventContext, velocity)), YdspValueType::float32Type },
          { "noteId", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "channel", static_cast<int> (offsetof (YdspEventContext, channel)), YdspValueType::int32Type } } } },

    { YdspEventShape::pitchBend,
      "pitchBend",
      { { { "bendSemitones", static_cast<int> (offsetof (YdspEventContext, bend)), YdspValueType::float32Type },
          { "noteId", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "channel", static_cast<int> (offsetof (YdspEventContext, channel)), YdspValueType::int32Type } } } },

    { YdspEventShape::pressure,
      "pressure",
      { { { "pressure", static_cast<int> (offsetof (YdspEventContext, pressure)), YdspValueType::float32Type },
          { "noteId", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "channel", static_cast<int> (offsetof (YdspEventContext, channel)), YdspValueType::int32Type } } } },

    { YdspEventShape::slide,
      "slide",
      { { { "slide", static_cast<int> (offsetof (YdspEventContext, slide)), YdspValueType::float32Type },
          { "noteId", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "channel", static_cast<int> (offsetof (YdspEventContext, channel)), YdspValueType::int32Type } } } },

    { YdspEventShape::controlChange,
      "controlChange",
      { { { "control", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "value", static_cast<int> (offsetof (YdspEventContext, value)), YdspValueType::float32Type },
          { "channel", static_cast<int> (offsetof (YdspEventContext, channel)), YdspValueType::int32Type } } } },

    { YdspEventShape::programChange,
      "programChange",
      { { { "program", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "channel", static_cast<int> (offsetof (YdspEventContext, channel)), YdspValueType::int32Type } } } },

    { YdspEventShape::sysEx,
      "sysEx",
      { { { "size", static_cast<int> (offsetof (YdspEventContext, index)), YdspValueType::int32Type },
          { "word0", static_cast<int> (offsetof (YdspEventContext, pitch)), YdspValueType::int32Type },
          { "word1", static_cast<int> (offsetof (YdspEventContext, velocity)), YdspValueType::int32Type },
          { "word2", static_cast<int> (offsetof (YdspEventContext, pressure)), YdspValueType::int32Type },
          { "word3", static_cast<int> (offsetof (YdspEventContext, slide)), YdspValueType::int32Type } } } },

    { YdspEventShape::ump,
      "ump",
      { { { "word0", static_cast<int> (offsetof (YdspEventContext, pitch)), YdspValueType::int32Type },
          { "word1", static_cast<int> (offsetof (YdspEventContext, velocity)), YdspValueType::int32Type },
          { "word2", static_cast<int> (offsetof (YdspEventContext, pressure)), YdspValueType::int32Type },
          { "word3", static_cast<int> (offsetof (YdspEventContext, slide)), YdspValueType::int32Type } } } },
} };

/** Returns the descriptor of the named processor-scope shape, or nullptr. */
inline const YdspEventShapeDesc* findEventShape (StringRef name, Span<const YdspEventShapeDesc> custom = {}) noexcept
{
    for (const auto& shape : ydspEventShapes)
        if (name == StringRef (shape.name))
            return &shape;

    for (const auto& shape : custom)
        if (name == StringRef (shape.name))
            return &shape;

    return nullptr;
}

/** Returns a payload descriptor, or nullptr for `midi` or an unknown tag. */
inline const YdspEventShapeDesc* findEventShape (YdspEventShape shape, Span<const YdspEventShapeDesc> custom = {}) noexcept
{
    const auto index = eventShapeIndex (shape);

    if (index < numBuiltinEventShapes)
        return index < 0 ? nullptr : &ydspEventShapes[static_cast<size_t> (index)];

    const auto slot = static_cast<size_t> (index - numBuiltinEventShapes);
    return slot < custom.size() ? &custom[slot] : nullptr;
}

/** Returns the named payload field of a shape, or nullptr when it has none. */
inline const YdspEventFieldDesc* findEventField (const YdspEventShapeDesc& shape, StringRef name) noexcept
{
    for (const auto& field : shape.fields)
        if (field.name != nullptr && name == StringRef (field.name))
            return &field;

    return nullptr;
}

/** Returns a shape's legal fields for diagnostics. */
inline String eventShapeFieldList (const YdspEventShapeDesc& shape)
{
    StringArray names;

    for (const auto& field : shape.fields)
        if (field.name != nullptr)
            names.add (String (field.name).quoted ('\''));

    return names.joinIntoString (", ");
}

/** Returns "'noteOn', 'noteOff', ..." - every processor-scope shape, for diagnostics. */
inline String eventShapeNameList (Span<const YdspEventShapeDesc> custom = {})
{
    StringArray names;

    for (const auto& shape : ydspEventShapes)
        names.add (String (shape.name).quoted ('\''));

    for (const auto& shape : custom)
        names.add (String (shape.name).quoted ('\''));

    return names.joinIntoString (", ");
}

/** The result of semantically analyzing an event handler. */
struct YdspAnalyzedEventHandler
{
    const YdspEventHandlerDecl* decl = nullptr;
    YdspEventShape shape = YdspEventShape::noteOn;
};

//==============================================================================
/** The result of semantically analyzing a processor (kernel). */
struct YdspAnalyzedProcessor
{
    const YdspProcessorDecl* decl = nullptr;
    YdspProcessMode mode = YdspProcessMode::sample;

    std::vector<const YdspEndpointDecl*> inputStreams;  // audio input streams
    std::vector<const YdspEndpointDecl*> outputStreams; // audio output streams
    std::vector<const YdspEndpointDecl*> inputValues;   // parameters
    std::vector<const YdspEndpointDecl*> outputValues;  // meters
    std::vector<const YdspEndpointDecl*> inputEvents;   // event endpoints (noteOn/noteOff)
    std::vector<const YdspEndpointDecl*> outputEvents;  // event endpoints (noteOn/noteOff)
    std::vector<const YdspStateDecl*> states;           // state variables

    /** Dotted scalar paths in declaration order, only for nested value structs. */
    std::unordered_map<String, std::vector<YdspStructField>> nestedFields;

    /** Returns the slots used for by-value copies, parameters and results. */
    const std::vector<YdspStructField>& scalarFields (const YdspStructDecl& structure) const
    {
        const auto it = nestedFields.find (structure.name);
        return it == nestedFields.end() ? structure.fields : it->second;
    }

    // The `state int x [[ role: voiceActivity ]]` declaration, when the
    // processor has one. The runtime reads this scalar out of each voice's
    // state slice and skips a released voice whose flag reads 0.
    const YdspStateDecl* activityState = nullptr;

    // Analyzed event handlers (one per `event` declaration, in order).
    std::vector<YdspAnalyzedEventHandler> eventHandlers;
    Span<const YdspEventShapeDesc> customEventShapes;

    // The processor's `[[ latency: N ]]` declaration, in its own sample domain
    // (0 when it declares none). A node instance divides this by its rate
    // multiplier to get the figure in graph-rate samples.
    int declaredLatencySamples = 0;

    // Analyzed user-defined functions in this processor.
    std::vector<YdspAnalyzedFunc> functions;

    /** Maximum permitted delay length in samples. */
    static constexpr int maxDelay = 65536;
};

//==============================================================================
/** Maps a YDSP primitive type to its IR storage type (bool is stored as i32). */
inline YdspValueType toStorageType (YdspPrimitiveType type) noexcept
{
    switch (type)
    {
        case YdspPrimitiveType::float32Type:
            return YdspValueType::float32Type;
        case YdspPrimitiveType::float64Type:
            return YdspValueType::float64Type;
        case YdspPrimitiveType::int32Type:
            return YdspValueType::int32Type;
        case YdspPrimitiveType::int64Type:
            return YdspValueType::int64Type;
        case YdspPrimitiveType::boolType:
            return YdspValueType::int32Type;
        case YdspPrimitiveType::functionType:
        case YdspPrimitiveType::processorType:
            jassertfalse;
            break;
    }

    return YdspValueType::float32Type;
}

//==============================================================================
/** A node instance resolved against its processor definition. */
struct YdspAnalyzedNode
{
    String instanceName;

    // Exactly one of these is set: a node either instantiates a processor or a
    // subgraph. A subgraph node is a placeholder that the graph inliner splices
    // away, so nothing past semantic analysis ever sees one.
    const YdspProcessorDecl* processor = nullptr;
    const YdspGraphDecl* subgraph = nullptr;
    int subgraphIndex = -1;

    // Number of voices this node represents. 1 = a plain node, >1 = a voice bank (runtime replication).
    int voiceCount = 1;

    // Which voice group this node belongs to, or -1 for a plain node. Only the
    // subgraph inliner stamps it: splicing a banked subgraph (`Voice[8]`) into
    // its parent marks every spliced member with the bank's index, so the
    // runtime can replicate the whole chain as one unit. Every node that
    // survived plain analysis stays -1.
    int voiceGroupIndex = -1;

    bool isEventDriven = false; // true when the processor declares event handlers
    bool isMidiOnly = false;

    // Voice behavior, from the node's annotations. The defaults reproduce the
    // behavior of an unannotated node.
    YdspVoiceMode voiceMode = YdspVoiceMode::poly;
    YdspVoiceStealing stealing = YdspVoiceStealing::oldest;
    YdspMonoPriority monoPriority = YdspMonoPriority::last;

    // Oversampling factor of this node, from its `[[ oversample: ... ]]`
    // annotation. 1 = no oversampling, 2 = 2x, 4 = 4x, 8 = 8x. The runtime instantiates a yup
    // Oversampler with the same factor, and the compiler inserts a resampler
    // at every input and output to convert between the graph's sample rate and
    // the node's own. The oversampler's group delay is added to the processor's declared
    // `[[ latency ]]` to get the node's total latency contribution.
    int rateMultiplier = 1;
    int rateDivider = 1;

    // Samples of *artifact* latency this node contributes, at the graph's rate:
    // the oversampler's group delay plus the processor's declared `[[ latency ]]`
    // converted out of its own sample domain. The sole source of truth once
    // analyzeGraph() has run - a fused node synthesizes a new processor
    // declaration that would report 0, so it is set from its members' sum.
    int latencySamples = 0;

    // Initial values for the target's inputParameter endpoints, in order.
    std::vector<YdspConstValue> paramDefaults;

    // Host-visible name of each inputParameter endpoint, when it differs from the
    // usual `instanceName.endpointName`. Only a fused node fills this in: it
    // stands for several original nodes, so its parameters keep the names the
    // patch gave them (`filter.cutoff`) rather than acquiring the fused node's.
    // Empty for every ordinary node, which is the signal to derive the name.
    std::vector<String> paramPublicNames;

    // The same, for the outputParameter endpoints: a fused node's meters stay
    // addressable as `filter.level` rather than acquiring the fused node's
    // instance name. Empty for every ordinary node.
    std::vector<String> meterPublicNames;

    /** Returns the target's endpoint list, whether it is a processor or a
        subgraph. Both declaration kinds carry the same endpoint vector, so
        every graph-scope query can go through here. */
    const std::vector<YdspEndpointDecl>& endpoints() const noexcept
    {
        if (processor != nullptr)
            return processor->endpoints;

        if (subgraph != nullptr)
            return subgraph->endpoints;

        static const std::vector<YdspEndpointDecl> empty;
        return empty;
    }

    /** Returns the name of the processor or graph this node instantiates. */
    String targetName() const
    {
        if (processor != nullptr)
            return processor->name;

        if (subgraph != nullptr)
            return subgraph->name;

        return {};
    }
};

/** A resolved audio edge (stream-to-stream). */
struct YdspAnalyzedEdge
{
    int srcNode = -1;            // node input, -1 = the graph's own `input stream` boundary endpoint
    int srcStream = 0;           // node input index
    int dstNode = -1;            // node output, -1 = the graph's own `output stream` boundary endpoint
    int dstStream = 0;           // node output index
    int delaySamples = 0;        // inline delay on this edge
    int compensationSamples = 0; // added by the latency-compensation pass
    bool fromVoiceMix = false;   // re-entering a bank through its own public output
};

/** A resolved parameter edge (graph inputParameter -> node inputParameter). */
struct YdspAnalyzedValueEdge
{
    int srcParam = -1; // node inputParameter index
    int dstNode = -1;  // node output, -1 = the graph's own `outputParameter` boundary endpoint
    int dstParam = 0;  // node outputParameter index
};

/** A resolved meter edge (node outputParameter -> graph outputParameter). */
struct YdspAnalyzedMeterEdge
{
    int srcNode = -1;  // node input, -1 = the graph's own `input event` boundary endpoint
    int srcMeter = 0;  // node inputParameter index
    int dstMeter = -1; // node outputParameter index
};

/** A resolved event edge: node outputEvent -> node inputEvent, node outputEvent
    -> graph outputEvent, or graph inputEvent -> node inputEvent.

    An event endpoint's declared name is a channel identifier, not a shape: a
    single `output event <name>;` can carry any number of shapes across its
    lifetime (one `emit <shape> ... -> <name>;` per shape), so an edge does not
    itself have one fixed shape - the shape travels with each event payload and
    is dispatched at the destination by its own per-shape handler, exactly as a
    host-originated event already is.

    A graph's own `input event <name>;` reaches a node only through an
    explicit connection like any other endpoint kind - there is no implicit
    broadcast-by-matching-name.
*/
struct YdspAnalyzedEventEdge
{
    int srcNode = -1;            // -1 = the graph's own `input event` boundary endpoint
    int srcEndpoint = 0;         // index among that node's `output event` endpoints, or the graph's `inputEvents`
    int dstNode = -1;            // -1 = the graph's own `output event` boundary endpoint
    int dstEndpoint = 0;         // index among that node's `input event` endpoints, or the graph's `outputEvents`
    int compensationSamples = 0; // assigned by a later step (latency task), 0 until then
};

/** The result of semantically analyzing the main graph. */
struct YdspAnalyzedGraph
{
    std::vector<const YdspEndpointDecl*> inputStreams;
    std::vector<const YdspEndpointDecl*> outputStreams;
    std::vector<const YdspEndpointDecl*> inputValues;
    std::vector<const YdspEndpointDecl*> outputValues;

    // The graph's named event inputs, in declaration order. Each node whose
    // processor declares the same input name subscribes to it; events on a
    // graph event input reach only those nodes.
    std::vector<const YdspEndpointDecl*> inputEvents;

    // The graph's named event outputs, in declaration order.
    std::vector<const YdspEndpointDecl*> outputEvents;

    // Initial values of the graph parameters (const-evaluated defaults).
    std::vector<YdspConstValue> inputValueDefaults;

    std::vector<YdspAnalyzedNode> nodes;
    std::vector<YdspAnalyzedEdge> edges;
    std::vector<YdspAnalyzedValueEdge> valueEdges;
    std::vector<YdspAnalyzedMeterEdge> meterEdges;
    std::vector<YdspAnalyzedEventEdge> eventEdges;

    // Node indices in topological execution order, for the graph's process body.
    std::vector<int> topoOrder;

    // SCC representative per node (-1 outside cycles), recomputed after fusion.
    std::vector<int> feedbackGroup;
    std::vector<int> feedbackRegion; // sample schedule including the rest of each participating bank

    bool readsHistory (const YdspAnalyzedEdge& edge) const noexcept
    {
        if (edge.delaySamples <= 0 || feedbackGroup.empty() || edge.srcNode < 0 || edge.dstNode < 0)
            return false;

        const auto group = feedbackGroup[static_cast<size_t> (edge.srcNode)];
        return group >= 0 && group == feedbackGroup[static_cast<size_t> (edge.dstNode)];
    }

    // Artifact latency of the whole graph, in samples: the figure a plugin
    // wrapper reports to its host. One scalar, because that is all any plugin
    // format can represent - which is why the pass equalizes across separate
    // graph outputs rather than leaving each with its own.
    int latencySamples = 0;
};

/** The full result of semantic analysis of a YDSP program. */
struct YdspAnalyzedProgram
{
    /** Program-local payload layouts in tag order. Names refer to the owned AST. */
    std::vector<YdspEventShapeDesc> customEventShapes;

    /** The analyzed processors in the program, in declaration order. */
    std::vector<YdspAnalyzedProcessor> processors;

    /** The analyzed functions in the program, in declaration order. */
    std::vector<YdspAnalyzedFunc> functions;

    /** The analyzed graphs in the program, in declaration order. */
    YdspAnalyzedGraph graph;

    /** Owning reference to the parsed AST - keeps all analysis pointers valid. */
    std::unique_ptr<YdspProgram> ast;

    /** Returns the analyzed processor for the given declaration, or nullptr. */
    const YdspAnalyzedProcessor* findProcessor (const YdspProcessorDecl* decl) const;
};

} // namespace yup
