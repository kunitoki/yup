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

namespace
{

bool exceedsSourceLimit (const String& text) noexcept
{
    return text.getNumBytesAsUTF8() > static_cast<size_t> (YdspInputLimits::maxSourceBytes);
}

struct LibraryNames
{
    String sourceId;
    std::unordered_set<String> functions;
    std::unordered_set<String> processors;
    std::unordered_set<String> enums;
    std::unordered_set<String> constants;

    /** Whether a name used at a location is one of those declared. What the library imports is already
        qualified here, and does not see the unqualified names of the library. */
    bool contains (const std::unordered_set<String>& declared, const String& name, const YdspLocation& location) const
    {
        return declared.contains (name) && (location.sourceId == sourceId || name.containsChar ('.'));
    }

    void qualifyGraphInteger (String& name, const YdspLocation& location, const String& nsPrefix) const
    {
        if (name.isNotEmpty() && (contains (constants, name, location) || contains (enums, name.upToLastOccurrenceOf (".", false, false), location)))
            name = nsPrefix + "." + name;
    }

    void qualifyRouting (YdspExpr& expr, const String& nsPrefix) const
    {
        auto name = dottedPathOf (expr);
        if (name.isNotEmpty())
        {
            qualifyGraphInteger (name, expr.location, nsPrefix);
            expr.kind = YdspExprKind::identifier;
            expr.text = std::move (name);
            expr.children.clear();
            return;
        }

        for (auto& child : expr.children)
            qualifyRouting (*child, nsPrefix);
    }

    void qualifyRouting (YdspRoutingExpr& expr, const String& nsPrefix) const
    {
        if (expr == nullptr)
            return;

        auto copy = YdspExprFactory::clone (*expr);
        qualifyRouting (*copy, nsPrefix);
        expr = std::move (copy);
    }
};

void qualifyLibraryNames (YdspExpr& expr, const LibraryNames& names, const String& nsPrefix)
{
    // A function named like an intrinsic replaces it in its own source only.
    if ((expr.kind == YdspExprKind::call && names.functions.contains (expr.text)
         && (! isIntrinsicName (expr.text) || expr.location.sourceId == names.sourceId))
        || (expr.kind == YdspExprKind::identifier && names.contains (names.constants, expr.text, expr.location)))
        expr.text = nsPrefix + "." + expr.text;

    if (expr.kind == YdspExprKind::graphLeaf)
    {
        if (! expr.children.empty())
            return names.qualifyRouting (*expr.children.front(), nsPrefix);
        if (names.processors.contains (expr.text))
            expr.text = nsPrefix + "." + expr.text;
    }

    if (expr.kind == YdspExprKind::member)
    {
        auto& base = expr.children.front();
        const auto path = dottedPathOf (*base);

        // The library spells what it imports 'alias.name'. In another source that is a struct field,
        // unless it is already qualified as one identifier.
        const bool isOwnSource = expr.location.sourceId == names.sourceId;
        if (names.enums.contains (path) && (isOwnSource || base->text.containsChar ('.')))
        {
            base = YdspExprFactory::makeIdentifier (base->location, nsPrefix + "." + path);
            return;
        }

        if (isOwnSource && names.constants.contains (path + "." + expr.text))
        {
            expr.kind = YdspExprKind::identifier;
            expr.text = nsPrefix + "." + path + "." + expr.text;
            expr.children.clear();
            return;
        }
    }

    ydspForEachSubExpr (expr, [&] (YdspExpr& child)
                        {
        qualifyLibraryNames (child, names, nsPrefix);
    });
}

void qualifyLibraryNames (YdspStmt& stmt, const LibraryNames& names, const String& nsPrefix)
{
    ydspForEachSubExpr (stmt, [&] (YdspExpr& expr)
                        {
        qualifyLibraryNames (expr, names, nsPrefix);
    });

    ydspForEachSubStmt (stmt, [&] (YdspStmt& child)
                        {
        qualifyLibraryNames (child, names, nsPrefix);
    });
}

void qualifyLibraryNames (const std::vector<std::unique_ptr<YdspStmt>>& body, const LibraryNames& names, const String& nsPrefix)
{
    for (const auto& stmt : body)
        if (stmt != nullptr)
            qualifyLibraryNames (*stmt, names, nsPrefix);
}

/** Maps a dotted import path and the importing file's resolved path to the
    imported file's resolved path: `import X.Y.Z` inside `lib/outer.ydsp`
    resolves to `lib/X/Y/Z.ydsp`.

    The result uses the platform's path separator. Source always spells imports
    with '.', but a resolved import is compared against - and looked up through -
    File paths: project source lists, source overrides and diagnostic source ids
    are all native paths, so a resolved import has to be native too or valid
    files are reported as missing on Windows. */
String resolveImportPath (StringRef dottedPath, const String& parentPath)
{
    String relativePath = String (dottedPath).replaceCharacter ('.', '/');
    relativePath += ".ydsp";

    if (parentPath.isEmpty())
        return relativePath;

    const auto lastSlash = jmax (parentPath.lastIndexOfChar ('/'), parentPath.lastIndexOfChar ('\\'));

    if (lastSlash < 0)
        return relativePath;

    return (parentPath.substring (0, lastSlash + 1) + relativePath).replaceCharacter ('/', File::getSeparatorChar());
}

//==============================================================================
// Deep clone of the parsed AST

void cloneBody (const std::vector<YdspStmtPtr>& source, std::vector<YdspStmtPtr>& target)
{
    for (const auto& stmt : source)
        target.push_back (stmt != nullptr ? ydspCloneStmt (*stmt) : nullptr);
}

YdspEndpointDecl cloneEndpoint (const YdspEndpointDecl& endpoint)
{
    YdspEndpointDecl copy;
    copy.kind = endpoint.kind;
    copy.type = endpoint.type;
    copy.name = endpoint.name;
    copy.channelCount = endpoint.channelCount;
    copy.channelCountExpr = endpoint.channelCountExpr;
    copy.location = endpoint.location;
    copy.defaultValue = endpoint.defaultValue != nullptr ? YdspExprFactory::clone (*endpoint.defaultValue) : nullptr;
    copy.annotations = endpoint.annotations;
    return copy;
}

YdspStateDecl cloneState (const YdspStateDecl& state)
{
    YdspStateDecl copy;
    copy.type = state.type;
    copy.name = state.name;
    copy.vectorWidth = state.vectorWidth;
    copy.arraySize = state.arraySize;
    copy.arraySizeName = state.arraySizeName;
    copy.structName = state.structName;
    copy.location = state.location;

    for (const auto& initializer : state.initializers)
        copy.initializers.push_back (initializer != nullptr ? YdspExprFactory::clone (*initializer) : nullptr);

    copy.annotations = state.annotations;
    return copy;
}

YdspStructDecl cloneStruct (const YdspStructDecl& decl)
{
    YdspStructDecl copy;
    copy.name = decl.name;
    copy.location = decl.location;
    copy.fields = decl.fields;
    return copy;
}

YdspProcessDecl cloneProcess (const YdspProcessDecl& process)
{
    YdspProcessDecl copy;
    copy.mode = process.mode;
    copy.location = process.location;
    cloneBody (process.body, copy.body);
    return copy;
}

YdspEventHandlerDecl cloneEventHandler (const YdspEventHandlerDecl& handler)
{
    YdspEventHandlerDecl copy;
    copy.endpointName = handler.endpointName;
    copy.shapeName = handler.shapeName;
    copy.paramName = handler.paramName;
    copy.location = handler.location;
    cloneBody (handler.body, copy.body);
    return copy;
}

} // namespace

std::unique_ptr<YdspProcessorDecl> YdspProcessorDecl::clone() const
{
    auto copy = std::make_unique<YdspProcessorDecl>();
    copy->name = name;
    copy->location = location;
    copy->constants = constants;
    copy->typeParameter = typeParameter;
    copy->typeArgument = typeArgument;

    for (const auto& endpoint : endpoints)
        copy->endpoints.push_back (cloneEndpoint (endpoint));

    for (const auto& decl : structs)
        copy->structs.push_back (cloneStruct (decl));

    for (const auto& state : states)
        copy->states.push_back (cloneState (state));

    for (const auto& func : functions)
        copy->functions.push_back (ydspCloneFunction (func));

    for (const auto& handler : eventHandlers)
        copy->eventHandlers.push_back (cloneEventHandler (handler));

    copy->process = process != nullptr ? std::make_unique<YdspProcessDecl> (cloneProcess (*process)) : nullptr;
    copy->init = init != nullptr ? std::make_unique<YdspProcessDecl> (cloneProcess (*init)) : nullptr;
    copy->annotations = annotations;

    return copy;
}

namespace
{

YdspNodeDecl cloneNode (const YdspNodeDecl& node)
{
    YdspNodeDecl copy;
    copy.instanceName = node.instanceName;
    copy.processorName = node.processorName;
    copy.location = node.location;
    copy.arraySize = node.arraySize;
    copy.arraySizeExpr = node.arraySizeExpr;
    copy.voiceCount = node.voiceCount;
    copy.rateMultiplier = node.rateMultiplier;
    copy.rateDivider = node.rateDivider;

    for (const auto& [paramName, valueExpr] : node.overrides)
        copy.overrides.emplace_back (paramName, valueExpr != nullptr ? YdspExprFactory::clone (*valueExpr) : nullptr);

    copy.annotations = node.annotations;
    return copy;
}

} // namespace

YdspGraphDecl YdspGraphDecl::clone() const
{
    YdspGraphDecl copy;
    copy.name = name;
    copy.location = location;
    copy.constants = constants;
    copy.typeParameter = typeParameter;
    copy.typeArgument = typeArgument;
    copy.streamWidths = streamWidths;

    for (const auto& endpoint : endpoints)
        copy.endpoints.push_back (cloneEndpoint (endpoint));

    for (const auto& node : nodes)
        copy.nodes.push_back (cloneNode (node));

    copy.annotations = annotations;
    copy.isImported = isImported;
    copy.bodyKind = bodyKind;
    copy.connections = connections;
    copy.algebraRoot = algebraRoot != nullptr ? YdspExprFactory::clone (*algebraRoot) : nullptr;

    return copy;
}

namespace
{

YdspLetDecl cloneLet (const YdspLetDecl& decl)
{
    YdspLetDecl copy;
    copy.name = decl.name;
    copy.value = decl.value != nullptr ? YdspExprFactory::clone (*decl.value) : nullptr;
    copy.location = decl.location;
    return copy;
}

std::unique_ptr<YdspProgram> cloneProgram (const YdspProgram& program)
{
    auto copy = std::make_unique<YdspProgram>();
    copy->declares = program.declares;
    copy->imports = program.imports;
    copy->eventShapes = program.eventShapes;
    copy->enums = program.enums;

    for (const auto& constant : program.constants)
        copy->constants.push_back (cloneLet (constant));

    for (const auto& func : program.functions)
        copy->functions.push_back (ydspCloneFunction (func));

    for (const auto& processor : program.processors)
        copy->processors.push_back (std::move (*processor.clone()));

    for (const auto& graph : program.graphs)
        copy->graphs.push_back (graph.clone());

    for (const auto& processor : program.synthesizedProcessors)
        copy->synthesizedProcessors.push_back (processor->clone());

    return copy;
}

/** Merges an imported program's constants, functions, processors and graphs
    into `prog` under the namespace prefix. Calls inside library
    function bodies follow the rename, so `wrap` calling `scale (x)` becomes
    `nsPrefix.scale (x)` once the declarations are prefixed. `sourceId` is the
    source of the imported program, without those it imports. */
void mergeImportedDecls (YdspProgram& prog, YdspProgram& importedProg, const String& nsPrefix, const String& sourceId)
{
    // Shapes are shared by producers and consumers across the entire program:
    // the one of a file that several imports lead to is the same shape.
    for (auto& shape : importedProg.eventShapes)
    {
        const auto isSameShape = [&] (const YdspStructDecl& other)
        {
            return other.location.sourceId == shape.location.sourceId
                && other.location.startLine == shape.location.startLine
                && other.location.startColumn == shape.location.startColumn;
        };
        if (std::none_of (prog.eventShapes.begin(), prog.eventShapes.end(), isSameShape))
            prog.eventShapes.push_back (std::move (shape));
    }

    LibraryNames names;
    names.sourceId = sourceId;
    for (auto& decl : importedProg.enums)
    {
        names.enums.insert (decl.name);
        decl.name = nsPrefix + "." + decl.name;
        prog.enums.push_back (std::move (decl));
    }

    for (auto& importedConstant : importedProg.constants)
    {
        names.constants.insert (importedConstant.name);
        importedConstant.name = nsPrefix + "." + importedConstant.name;
        if (importedConstant.value != nullptr)
            qualifyLibraryNames (*importedConstant.value, names, nsPrefix);
    }

    // Constants are evaluated in order, and the importing file's own (the only
    // unqualified ones) may refer to the imported ones: `let half = fx.maxDelay / 2;`.
    const auto firstOwn = std::find_if (prog.constants.begin(), prog.constants.end(),
                                        [] (const YdspLetDecl& decl) { return ! decl.name.containsChar ('.'); });
    prog.constants.insert (firstOwn, std::make_move_iterator (importedProg.constants.begin()), std::make_move_iterator (importedProg.constants.end()));

    // Include functions from nested imports: their qualified calls gain the
    // same outer prefix as their declarations.
    for (const auto& importedFunction : importedProg.functions)
        names.functions.insert (importedFunction.name);

    for (auto& importedFunction : importedProg.functions)
    {
        qualifyLibraryNames (importedFunction.body, names, nsPrefix);
        importedFunction.name = nsPrefix + "." + importedFunction.name;
        prog.functions.push_back (std::move (importedFunction));
    }

    // The same library calls inside imported processor bodies follow the
    // rename, unless a processor-local function of that name shadows them
    // (those keep resolving locally and must stay plain).
    for (auto& importedProcessor : importedProg.processors)
    {
        auto localNames = names;
        localNames.functions.erase (importedProcessor.typeParameter);

        for (const auto& localFunc : importedProcessor.functions)
            localNames.functions.erase (localFunc.name);

        for (auto& localFunc : importedProcessor.functions)
            qualifyLibraryNames (localFunc.body, localNames, nsPrefix);

        for (auto& endpoint : importedProcessor.endpoints)
            if (endpoint.defaultValue != nullptr)
                qualifyLibraryNames (*endpoint.defaultValue, localNames, nsPrefix);

        for (auto& state : importedProcessor.states)
        {
            names.qualifyGraphInteger (state.arraySizeName, state.location, nsPrefix);
            for (auto& initializer : state.initializers)
                if (initializer != nullptr)
                    qualifyLibraryNames (*initializer, localNames, nsPrefix);
        }

        if (importedProcessor.process != nullptr)
            qualifyLibraryNames (importedProcessor.process->body, localNames, nsPrefix);

        if (importedProcessor.init != nullptr)
            qualifyLibraryNames (importedProcessor.init->body, localNames, nsPrefix);

        for (auto& handler : importedProcessor.eventHandlers)
            qualifyLibraryNames (handler.body, localNames, nsPrefix);
    }

    // Imported processors.
    for (auto& importedProcessor : importedProg.processors)
    {
        names.processors.insert (importedProcessor.name);
        importedProcessor.name = nsPrefix + "." + importedProcessor.name;
        prog.processors.push_back (std::move (importedProcessor));
    }

    // Imported graphs. Their nodes name targets that were just prefixed, so
    // those references move with them. The recursion that ran before this has
    // already prefixed anything the imported file itself imported, which is
    // what makes a two-level import resolve to "outer.inner.Name".
    for (auto& importedGraph : importedProg.graphs)
    {
        importedGraph.name = nsPrefix + "." + importedGraph.name;

        for (auto& endpoint : importedGraph.endpoints)
        {
            names.qualifyRouting (endpoint.channelCountExpr, nsPrefix);
            if (endpoint.defaultValue != nullptr)
                qualifyLibraryNames (*endpoint.defaultValue, names, nsPrefix);
        }
        for (auto& edge : importedGraph.connections)
            for (auto* indices : { &edge.sourceIndices, &edge.destIndices })
            {
                names.qualifyRouting (indices->node, nsPrefix);
                names.qualifyRouting (indices->channel, nsPrefix);
            }
        if (importedGraph.algebraRoot != nullptr)
        {
            auto localNames = names;
            for (const auto& node : importedGraph.nodes)
                localNames.processors.erase (node.instanceName);
            for (const auto& endpoint : importedGraph.endpoints)
                localNames.processors.erase (endpoint.name);
            qualifyLibraryNames (*importedGraph.algebraRoot, localNames, nsPrefix);
        }

        for (auto& node : importedGraph.nodes)
        {
            node.processorName = nsPrefix + "." + node.processorName;
            names.qualifyRouting (node.arraySizeExpr, nsPrefix);

            for (auto& [paramName, valueExpr] : node.overrides)
                if (valueExpr != nullptr)
                    qualifyLibraryNames (*valueExpr, names, nsPrefix);
        }

        // An imported graph is a library component: it may well be its own
        // file's entry point, but never this program's.
        importedGraph.isImported = true;

        prog.graphs.push_back (std::move (importedGraph));
    }
}

} // namespace

//==============================================================================

// YdspCompiler

namespace detail
{
/* Deliberately not in the anonymous namespace: it is a field of the externally linked
   YdspCompiler::Pimpl, and an internal-linkage type in one of those is an ODR hazard.
*/
struct YdspHostTargetInfo
{
    YdspNativeTarget preferredTarget = YdspNativeTarget::scalar;
    bool supportsFusedMultiplyAdd = false;
    bool supportsSse2 = false;
    bool supportsAvx2 = false;
    bool supportsAvx512 = false;
    String microarchitecture;
};
} // namespace detail

using YdspHostTargetInfo = detail::YdspHostTargetInfo;

namespace
{

struct YdspTargetSelection
{
    YdspNativeTarget target = YdspNativeTarget::scalar;
    int vectorWidth = 1;
    bool supportsFusedMultiplyAdd = false;
    bool hasVectorMath = false;
    bool hasLoopTransforms = true;
    StringArray rejectedTransforms;
};

class YdspCompileTimer
{
public:
    YdspCompileTimer (YdspOptimizationReport& reportToUpdate, bool shouldRecord) noexcept
        : report (reportToUpdate)
        , enabled (shouldRecord)
        , start (std::chrono::steady_clock::now())
    {
    }

    ~YdspCompileTimer()
    {
        if (enabled)
            report.compileTimeMilliseconds = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
    }

private:
    YdspOptimizationReport& report;
    bool enabled = false;
    std::chrono::steady_clock::time_point start;
};

YdspHostTargetInfo detectHostTarget()
{
    YdspHostTargetInfo result;

#if YUP_WASM
    result.microarchitecture = "WebAssembly";
#elif ASMJIT_ARCH_X86
    const auto& cpu = asmjit::CpuInfo::host();
    const auto& features = cpu.features().x86();

    result.supportsFusedMultiplyAdd = features.has_fma();
    result.supportsSse2 = features.has_sse2();
    result.supportsAvx2 = features.has_avx2();
    result.supportsAvx512 = features.has_avx512_f() && features.has_avx512_dq() && features.has_avx512_vl();
    result.preferredTarget = result.supportsAvx2 ? YdspNativeTarget::avx2
                                                 : (result.supportsSse2 ? YdspNativeTarget::sse2 : YdspNativeTarget::scalar);
    result.microarchitecture = String (cpu.brand());

    if (result.microarchitecture.isEmpty())
        result.microarchitecture = "x86-64";
#elif ASMJIT_ARCH_ARM
    result.preferredTarget = YdspNativeTarget::asimd;
    result.supportsFusedMultiplyAdd = true;
    result.microarchitecture = "AArch64";
#else
    result.microarchitecture = "Unknown";
#endif

    return result;
}

bool targetIsAvailable (YdspNativeTarget target, const YdspHostTargetInfo& host) noexcept
{
    switch (target)
    {
        case YdspNativeTarget::scalar:
            return true;

        case YdspNativeTarget::sse2:
#if ! YUP_WASM && ASMJIT_ARCH_X86
            return host.supportsSse2;
#else
            return false;
#endif

        case YdspNativeTarget::avx2:
#if ! YUP_WASM && ASMJIT_ARCH_X86
            return host.supportsAvx2;
#else
            return false;
#endif

        case YdspNativeTarget::avx512:
#if ! YUP_WASM && ASMJIT_ARCH_X86
            return host.supportsAvx512;
#else
            return false;
#endif

        case YdspNativeTarget::asimd:
#if ! YUP_WASM && ASMJIT_ARCH_ARM
            return true;
#else
            return false;
#endif
    }

    return false;
}

String targetName (YdspNativeTarget target)
{
    switch (target)
    {
        case YdspNativeTarget::scalar:
            return "scalar";
        case YdspNativeTarget::sse2:
            return "SSE2";
        case YdspNativeTarget::avx2:
            return "AVX2";
        case YdspNativeTarget::avx512:
            return "AVX-512";
        case YdspNativeTarget::asimd:
            return "ASIMD";
    }

    return "unknown";
}

YdspTargetSelection selectTarget (const YdspCompileOptions& options, const YdspHostTargetInfo& host)
{
    YdspTargetSelection result;
    auto requested = options.targetPolicy == YdspTargetPolicy::host ? host.preferredTarget : options.baselineTarget;

    if (options.targetPolicy == YdspTargetPolicy::host && host.supportsAvx512)
        result.rejectedTransforms.add ("AVX-512 was rejected because no empirical microarchitecture cost model is available");

    // AVX-512 can lower clock frequency on several CPU families. Until the
    // compiler has target-class benchmark feedback, selecting it would turn a
    // capability check into an unjustified profitability claim. Keep AVX2 as
    // the wide x86 path and record the decision for callers that asked for it.
    if (requested == YdspNativeTarget::avx512)
    {
        if (options.targetPolicy != YdspTargetPolicy::host)
            result.rejectedTransforms.add ("AVX-512 was rejected because no empirical microarchitecture cost model is available");

        requested = host.supportsAvx2 ? YdspNativeTarget::avx2 : YdspNativeTarget::sse2;
    }

    if (! targetIsAvailable (requested, host))
    {
        result.rejectedTransforms.add ("Requested " + targetName (requested) + " target is unavailable on this host; using scalar code");
        requested = YdspNativeTarget::scalar;
    }

    result.target = requested;

    switch (requested)
    {
        case YdspNativeTarget::sse2:
        case YdspNativeTarget::asimd:
            result.vectorWidth = 4;
            break;

        case YdspNativeTarget::avx2:
            result.vectorWidth = 8;
            result.supportsFusedMultiplyAdd = host.supportsFusedMultiplyAdd;
            break;

        case YdspNativeTarget::scalar:
            break;

        case YdspNativeTarget::avx512:
            jassertfalse;
            break;
    }

    if (requested == YdspNativeTarget::asimd)
        result.supportsFusedMultiplyAdd = true;

#if ! YUP_WASM
    result.hasVectorMath = true;
#elif defined(__wasm_simd128__)
    // wasm has no native-target tiers; -msimd128 enables the portable f32x4
    // lowering, a four-lane width. The scalar baseline tier stays scalar so
    // its report keeps vectorWidth 1.
    if (options.optimizationTier != YdspOptimizationTier::baseline)
        result.vectorWidth = 4;
#else
    result.hasLoopTransforms = false;
#endif

    return result;
}

bool isCrossVoiceBatchableOp (YdspIrOp op, bool allowFma, bool allowVectorMath) noexcept
{
    switch (op)
    {
        case YdspIrOp::movF:
        case YdspIrOp::movI:
        case YdspIrOp::movB:
        case YdspIrOp::addF:
        case YdspIrOp::subF:
        case YdspIrOp::mulF:
        case YdspIrOp::divF:
        case YdspIrOp::minF:
        case YdspIrOp::maxF:
        case YdspIrOp::negF:
        case YdspIrOp::absF:
        case YdspIrOp::sqrtF:
        case YdspIrOp::floorF:
        case YdspIrOp::ceilF:
        case YdspIrOp::rintF:
        case YdspIrOp::clampF:
        case YdspIrOp::lerpF:
        case YdspIrOp::addI:
        case YdspIrOp::subI:
        case YdspIrOp::mulI:
        case YdspIrOp::minI:
        case YdspIrOp::maxI:
        case YdspIrOp::absI:
        case YdspIrOp::negI:
        case YdspIrOp::clampI:
        case YdspIrOp::andI:
        case YdspIrOp::orI:
        case YdspIrOp::xorI:
        case YdspIrOp::shlI:
        case YdspIrOp::shrI:
        case YdspIrOp::eqF:
        case YdspIrOp::neF:
        case YdspIrOp::ltF:
        case YdspIrOp::leF:
        case YdspIrOp::gtF:
        case YdspIrOp::geF:
        case YdspIrOp::eqI:
        case YdspIrOp::neI:
        case YdspIrOp::ltI:
        case YdspIrOp::leI:
        case YdspIrOp::gtI:
        case YdspIrOp::geI:
        case YdspIrOp::andB:
        case YdspIrOp::orB:
        case YdspIrOp::notB:
        case YdspIrOp::selectB:
        case YdspIrOp::itof:
        case YdspIrOp::ftoi:
            return true;

        case YdspIrOp::fmaF:
        case YdspIrOp::fmsubF:
            return allowFma;

        case YdspIrOp::sinF:
        case YdspIrOp::cosF:
        case YdspIrOp::tanF:
        case YdspIrOp::asinF:
        case YdspIrOp::acosF:
        case YdspIrOp::atanF:
        case YdspIrOp::sinhF:
        case YdspIrOp::coshF:
        case YdspIrOp::tanhF:
        case YdspIrOp::asinhF:
        case YdspIrOp::acoshF:
        case YdspIrOp::atanhF:
        case YdspIrOp::expF:
        case YdspIrOp::logF:
        case YdspIrOp::log10F:
        case YdspIrOp::powF:
        case YdspIrOp::atan2F:
        case YdspIrOp::fmodF:
            return allowVectorMath;

        default:
            return false;
    }
}

bool isScalarOnlyProducer (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::constF:
        case YdspIrOp::constI:
        case YdspIrOp::constB:
        case YdspIrOp::loadParam:
        case YdspIrOp::loadSampleRate:
        case YdspIrOp::loadContext:
        case YdspIrOp::loadBlockSize:
        case YdspIrOp::loadInput:
            return true;

        default:
            return false;
    }
}

bool is32BitBatchType (YdspValueType type) noexcept
{
    return type == YdspValueType::float32Type
        || type == YdspValueType::int32Type
        || type == YdspValueType::boolType;
}

std::unique_ptr<YdspIrFunction> buildCrossVoiceBatchIr (const YdspAnalyzedProcessor& processor,
                                                        const std::vector<YdspAnalyzedFunc>& programFunctions,
                                                        const YdspIrFunction& scalarKernel,
                                                        const YdspTargetSelection& target,
                                                        bool fastMath,
                                                        bool enableUnrolling,
                                                        YdspLoopSchedule schedule)
{
    const int batchVectorWidth = std::min (target.vectorWidth, 8);

    if (batchVectorWidth < 4)
        return nullptr;

    if (processor.mode != YdspProcessMode::sample || processor.decl == nullptr || processor.decl->process == nullptr)
        return nullptr;

    if (processor.outputStreams.empty())
        return nullptr;

    if (hasBitValueSet (schedule, YdspLoopSchedule::samples))
        for (const auto& result : scalarKernel.vectorizationResults)
            if (result.widened() && isPositiveAndBelow (result.loopId, static_cast<int> (scalarKernel.loops.size()))
                && scalarKernel.loops[result.loopId].bound.kind == YdspLoopBoundKind::blockSize)
                return nullptr;

    // Batch IR is rebuilt without tracing and cannot preserve voice-major trace order.
    for (const auto& block : scalarKernel.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::traceCommit)
                return nullptr;

    for (const auto* endpoint : processor.outputStreams)
        if (toStorageType (endpoint->type) != YdspValueType::float32Type)
            return nullptr;

    for (const auto* endpoint : processor.inputStreams)
        if (! is32BitBatchType (toStorageType (endpoint->type)))
            return nullptr;

    YdspDiagnostics localDiagnostics;
    const auto layout = detail::computeStateLayout (processor, localDiagnostics);

    if (localDiagnostics.hasErrors())
        return nullptr;

    auto fn = YdspIrBuilder::buildProcessKernel (processor, layout, &programFunctions, nullptr, localDiagnostics);

    if (localDiagnostics.hasErrors())
        return nullptr;

    fn->name = processor.decl->name + ".batch";

    YdspOptimizer batchOpt (localDiagnostics);
    batchOpt.setFastMath (fastMath);
    batchOpt.setTracingEnabled (false);
    batchOpt.setTargetHasFusedMultiplyAdd (target.supportsFusedMultiplyAdd);
    batchOpt.setTargetHasPackedFusedMultiplyAdd (target.supportsFusedMultiplyAdd);
    batchOpt.setTargetHasVectorMath (target.hasVectorMath);
    batchOpt.setTargetHasVectorRamp (false);
    batchOpt.setVectorizationEnabled (false);
    batchOpt.setLoopSchedule (schedule);
    batchOpt.setUnrollingEnabled (enableUnrolling);
    batchOpt.setReductionSplittingEnabled (false);
    batchOpt.setContractionEnabled (false);

    batchOpt.runScalarPasses (*fn);

    if (enableUnrolling)
    {
        batchOpt.fullyUnrollBoundedLoops (*fn);
        batchOpt.deadCodeElimination (*fn);

        if (batchOpt.storeToLoadForwarding (*fn))
            batchOpt.deadCodeElimination (*fn);
    }

    batchOpt.removeUnreachableBlocks (*fn);

    if (localDiagnostics.hasErrors())
        return nullptr;

    if (! fn->isSampleMode || fn->isInit || fn->isEventHandler || fn->numOutputs <= 0 || ! fn->transforms.empty())
        return nullptr;

    if (fn->float64Scalars != 0 || fn->int64Scalars != 0
        || fn->float32Scalars != scalarKernel.float32Scalars
        || fn->int32Scalars != scalarKernel.int32Scalars
        || scalarKernel.float64Scalars != 0 || scalarKernel.int64Scalars != 0)
        return nullptr;

    if (fn->loops.size() != 1)
        return nullptr;

    const auto& loop = fn->loops.front();

    if (loop.unrolled || loop.bound.kind != YdspLoopBoundKind::blockSize)
        return nullptr;

    if (loop.headerBlock < 1 || loop.exitBlock != loop.headerBlock + 2
        || static_cast<size_t> (loop.exitBlock) >= fn->blocks.size())
        return nullptr;

    const int headerBlock = loop.headerBlock;
    const int bodyBlock = headerBlock + 1;
    const int exitBlock = loop.exitBlock;

    for (size_t b = 0; b < fn->blocks.size(); ++b)
    {
        const auto& block = fn->blocks[b];
        const int idx = static_cast<int> (b);

        if (idx == headerBlock)
        {
            if (block.term != YdspIrTerm::branchIf || block.termCond < 0
                || block.termTarget != bodyBlock || block.termTarget2 != exitBlock)
                return nullptr;
        }
        else if (idx == bodyBlock)
        {
            if (block.term != YdspIrTerm::branch || block.termTarget != headerBlock)
                return nullptr;
        }
        else
        {
            if (block.term != YdspIrTerm::fallthrough
                && ! (block.term == YdspIrTerm::branch && block.termTarget == idx + 1))
                return nullptr;
        }
    }

    fn->valueTypes = resolveValueTypes (*fn);
    const int numValues = static_cast<int> (fn->valueTypes.size());

    if (numValues <= 0 || loop.induction < 0 || loop.induction >= numValues)
        return nullptr;

    std::vector<bool> outputWritten (static_cast<size_t> (fn->numOutputs), false);

    for (size_t b = 0; b < fn->blocks.size(); ++b)
    {
        const int idx = static_cast<int> (b);

        for (const auto& inst : fn->blocks[b].insts)
        {
            switch (inst.op)
            {
                case YdspIrOp::emitEvent:
                case YdspIrOp::storeEventFieldF:
                case YdspIrOp::storeEventFieldI:
                case YdspIrOp::loadEventFieldF:
                case YdspIrOp::loadEventFieldI:
                case YdspIrOp::traceInt:
                case YdspIrOp::traceFloat:
                case YdspIrOp::traceCommit:
                case YdspIrOp::storeParam:
                case YdspIrOp::loadParamOut:
                case YdspIrOp::storeParamOut:
                case YdspIrOp::loadStateArrayF:
                case YdspIrOp::storeStateArrayF:
                case YdspIrOp::loadStateArrayI:
                case YdspIrOp::storeStateArrayI:
                case YdspIrOp::loadInputAddress:
                case YdspIrOp::loadOutputAddress:
                case YdspIrOp::loadOutput:
                case YdspIrOp::phi:
                case YdspIrOp::vsplat:
                case YdspIrOp::vrampF:
                case YdspIrOp::vreduceAddF:
                case YdspIrOp::vinsertF:
                case YdspIrOp::vextractF:
                case YdspIrOp::vslideF:
                case YdspIrOp::vdeinterleaveF:
                case YdspIrOp::vinterleaveF:
                case YdspIrOp::bitcastFtoI:
                case YdspIrOp::bitcastItoF:
                    return nullptr;

                case YdspIrOp::storeOutput:
                    if (idx != bodyBlock || inst.a != loop.induction
                        || inst.memIndex < 0 || inst.memIndex >= fn->numOutputs
                        || inst.b < 0 || inst.b >= numValues
                        || fn->valueTypes[static_cast<size_t> (inst.b)] != YdspValueType::float32Type)
                        return nullptr;

                    outputWritten[static_cast<size_t> (inst.memIndex)] = true;
                    break;

                case YdspIrOp::loadStateF:
                    if (inst.result < 0 || inst.a < 0 || inst.a >= fn->float32Scalars
                        || fn->valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::float32Type)
                        return nullptr;
                    break;

                case YdspIrOp::storeStateF:
                    if (inst.memIndex < 0 || inst.memIndex >= fn->float32Scalars
                        || inst.a < 0 || inst.a >= numValues
                        || fn->valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::float32Type)
                        return nullptr;
                    break;

                case YdspIrOp::loadStateI:
                    if (inst.result < 0 || inst.a < 0 || inst.a >= fn->int32Scalars
                        || fn->valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::int32Type)
                        return nullptr;
                    break;

                case YdspIrOp::storeStateI:
                    if (inst.memIndex < 0 || inst.memIndex >= fn->int32Scalars
                        || inst.a < 0 || inst.a >= numValues
                        || fn->valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::int32Type)
                        return nullptr;
                    break;

                default:
                    break;
            }
        }
    }

    if (! std::all_of (outputWritten.begin(), outputWritten.end(), [] (bool w) { return w; }))
        return nullptr;

    std::vector<bool> varying (static_cast<size_t> (numValues), false);
    std::vector<int> defCount (static_cast<size_t> (numValues), 0);
    std::vector<int> defBlock (static_cast<size_t> (numValues), -1);

    for (size_t b = 0; b < fn->blocks.size(); ++b)
    {
        for (auto& inst : fn->blocks[b].insts)
        {
            // The last packed integer row holds the actual slot of each active
            // lane. Unlike host transport, it cannot be broadcast across voices.
            if (inst.op == YdspIrOp::loadContext && inst.memIndex == YdspContextField::voiceIndex)
                inst = { YdspIrOp::loadStateI, inst.result, fn->int32Scalars };

            if (inst.result >= 0)
            {
                ++defCount[static_cast<size_t> (inst.result)];
                defBlock[static_cast<size_t> (inst.result)] = static_cast<int> (b);
            }

            if (inst.op == YdspIrOp::loadStateF || inst.op == YdspIrOp::loadStateI)
                varying[static_cast<size_t> (inst.result)] = true;
        }
    }

    bool changed = true;

    while (changed)
    {
        changed = false;

        for (const auto& block : fn->blocks)
        {
            for (const auto& inst : block.insts)
            {
                if (inst.result < 0 || varying[static_cast<size_t> (inst.result)] || ydspFirstOperandIsSlot (inst.op))
                    continue;

                const bool opAVarying = inst.a >= 0 && varying[static_cast<size_t> (inst.a)];
                const bool opBVarying = inst.b >= 0 && varying[static_cast<size_t> (inst.b)];
                const bool opCVarying = inst.c >= 0 && varying[static_cast<size_t> (inst.c)];

                if (opAVarying || opBVarying || opCVarying)
                {
                    varying[static_cast<size_t> (inst.result)] = true;
                    changed = true;
                }
            }
        }
    }

    if (varying[static_cast<size_t> (loop.induction)]
        || varying[static_cast<size_t> (fn->blocks[static_cast<size_t> (headerBlock)].termCond)])
        return nullptr;

    for (int v = 0; v < numValues; ++v)
        if (varying[static_cast<size_t> (v)] && ! is32BitBatchType (fn->valueTypes[static_cast<size_t> (v)]))
            return nullptr;

    for (const auto& block : fn->blocks)
    {
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::loadInput && inst.a >= 0 && varying[static_cast<size_t> (inst.a)])
                return nullptr;

            if (inst.result < 0 || ! varying[static_cast<size_t> (inst.result)])
                continue;

            if (inst.op == YdspIrOp::loadStateF || inst.op == YdspIrOp::loadStateI || isScalarOnlyProducer (inst.op))
                continue;

            if (! isCrossVoiceBatchableOp (inst.op, target.supportsFusedMultiplyAdd, target.hasVectorMath))
                return nullptr;

            for (const int operand : { inst.a, inst.b, inst.c })
                if (operand >= 0 && ! ydspFirstOperandIsSlot (inst.op) && ! is32BitBatchType (fn->valueTypes[static_cast<size_t> (operand)]))
                    return nullptr;

            if (inst.op == YdspIrOp::itof && fn->valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::int32Type)
                return nullptr;

            if (inst.op == YdspIrOp::ftoi && fn->valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::float32Type)
                return nullptr;
        }
    }

    auto batchFn = std::make_unique<YdspIrFunction>();
    batchFn->name = fn->name;
    batchFn->isSampleMode = true;
    batchFn->numParams = fn->numParams;
    batchFn->numParamsOut = fn->numParamsOut;
    batchFn->numInputs = fn->numInputs;
    batchFn->numOutputs = fn->numOutputs;
    batchFn->inputTypes = fn->inputTypes;
    batchFn->outputTypes = fn->outputTypes;
    batchFn->paramTypes = fn->paramTypes;
    batchFn->paramOutTypes = fn->paramOutTypes;
    batchFn->fastMath = fn->fastMath;
    batchFn->vectorMathEnabled = target.hasVectorMath;
    batchFn->packedFmaAvailable = target.supportsFusedMultiplyAdd;
    batchFn->vectorRampAvailable = false;
    batchFn->vectorized = true;
    batchFn->vectorWidth = batchVectorWidth;

    batchFn->float32Scalars = 0;
    batchFn->int32Scalars = 0;
    batchFn->float64Scalars = 0;
    batchFn->int64Scalars = 0;
    batchFn->float32ArrayElements = (fn->float32Scalars + 1) * batchVectorWidth;
    batchFn->int32ArrayElements = (fn->int32Scalars + 1) * batchVectorWidth;
    batchFn->float64ArrayElements = 0;
    batchFn->int64ArrayElements = 0;

    batchFn->valueTypes = fn->valueTypes;
    batchFn->valueLanes.assign (static_cast<size_t> (numValues), 1);

    for (int v = 0; v < numValues; ++v)
        if (varying[static_cast<size_t> (v)])
            batchFn->valueLanes[static_cast<size_t> (v)] = batchVectorWidth;

    batchFn->blocks.resize (fn->blocks.size());
    batchFn->loops = fn->loops;

    const auto newValue = [&] (YdspValueType type, int lanes)
    {
        const int id = static_cast<int> (batchFn->valueTypes.size());
        batchFn->valueTypes.push_back (type);
        batchFn->valueLanes.push_back (lanes);
        return id;
    };

    const auto emitConstI = [&] (std::vector<YdspIrInst>& out, int64_t val)
    {
        const int id = newValue (YdspValueType::int32Type, 1);
        out.push_back ({ YdspIrOp::constI, id, -1, -1, -1, -1, 0.0, val });
        return id;
    };

    const auto emitSplatToTarget = [&] (std::vector<YdspIrInst>& out, int scalarVal, int dstVec)
    {
        if (batchFn->valueTypes[static_cast<size_t> (scalarVal)] == YdspValueType::boolType)
        {
            const int c0 = emitConstI (out, 0);
            const int v0 = newValue (YdspValueType::int32Type, batchVectorWidth);
            out.push_back ({ YdspIrOp::vsplat, v0, c0 });
            const int vb = newValue (YdspValueType::int32Type, batchVectorWidth);
            out.push_back ({ YdspIrOp::vsplat, vb, scalarVal });
            out.push_back ({ YdspIrOp::neI, dstVec, vb, v0 });
        }
        else
        {
            out.push_back ({ YdspIrOp::vsplat, dstVec, scalarVal });
        }
    };

    std::vector<int> cachedPrologueVec (static_cast<size_t> (numValues), -1);

    const auto promoteToVec = [&] (std::vector<YdspIrInst>& out, int blockIdx, int scalarVal)
    {
        if (scalarVal < 0)
            return scalarVal;

        if (static_cast<size_t> (scalarVal) < varying.size() && varying[static_cast<size_t> (scalarVal)])
            return scalarVal;

        const bool invariant = static_cast<size_t> (scalarVal) < defCount.size()
                            && defCount[static_cast<size_t> (scalarVal)] == 1
                            && defBlock[static_cast<size_t> (scalarVal)] >= 0
                            && defBlock[static_cast<size_t> (scalarVal)] < headerBlock;

        if (invariant && cachedPrologueVec[static_cast<size_t> (scalarVal)] >= 0)
            return cachedPrologueVec[static_cast<size_t> (scalarVal)];

        const auto type = batchFn->valueTypes[static_cast<size_t> (scalarVal)];
        const int dstVec = newValue (type, batchVectorWidth);

        if (invariant)
        {
            auto& targetInsts = blockIdx < headerBlock ? out : batchFn->blocks[static_cast<size_t> (headerBlock - 1)].insts;
            emitSplatToTarget (targetInsts, scalarVal, dstVec);
            cachedPrologueVec[static_cast<size_t> (scalarVal)] = dstVec;
            return dstVec;
        }

        emitSplatToTarget (out, scalarVal, dstVec);
        return dstVec;
    };

    const int activeMaskIdx = emitConstI (batchFn->blocks[0].insts, static_cast<int64_t> (fn->float32Scalars) * batchVectorWidth);
    const int activeMaskVal = newValue (YdspValueType::float32Type, batchVectorWidth);
    batchFn->blocks[0].insts.push_back ({ YdspIrOp::loadStateArrayF, activeMaskVal, activeMaskIdx, -1, -1, 0 });

    for (size_t b = 0; b < fn->blocks.size(); ++b)
    {
        const int blockIdx = static_cast<int> (b);
        const auto& srcBlock = fn->blocks[b];
        auto& dstBlock = batchFn->blocks[b];
        auto& out = dstBlock.insts;

        dstBlock.term = srcBlock.term;
        dstBlock.termCond = srcBlock.termCond;
        dstBlock.termTarget = srcBlock.termTarget;
        dstBlock.termTarget2 = srcBlock.termTarget2;
        dstBlock.preservesConditionalEvaluation = srcBlock.preservesConditionalEvaluation;

        for (const auto& inst : srcBlock.insts)
        {
            if (inst.op == YdspIrOp::loadStateF)
            {
                const int slotIdx = emitConstI (out, static_cast<int64_t> (inst.a) * batchVectorWidth);
                out.push_back ({ YdspIrOp::loadStateArrayF, inst.result, slotIdx, -1, -1, 0 });
                continue;
            }

            if (inst.op == YdspIrOp::loadStateI)
            {
                const int slotIdx = emitConstI (out, static_cast<int64_t> (inst.a) * batchVectorWidth);
                out.push_back ({ YdspIrOp::loadStateArrayI, inst.result, slotIdx, -1, -1, 0 });
                continue;
            }

            if (inst.op == YdspIrOp::storeStateF)
            {
                const int vecVal = promoteToVec (out, blockIdx, inst.a);
                const int slotIdx = emitConstI (out, static_cast<int64_t> (inst.memIndex) * batchVectorWidth);
                out.push_back ({ YdspIrOp::storeStateArrayF, -1, slotIdx, vecVal, -1, 0 });
                continue;
            }

            if (inst.op == YdspIrOp::storeStateI)
            {
                int vecVal = promoteToVec (out, blockIdx, inst.a);

                if (batchFn->valueTypes[static_cast<size_t> (vecVal)] == YdspValueType::boolType)
                {
                    const int c1 = emitConstI (out, 1);
                    const int v1 = newValue (YdspValueType::int32Type, batchVectorWidth);
                    out.push_back ({ YdspIrOp::vsplat, v1, c1 });
                    const int masked = newValue (YdspValueType::int32Type, batchVectorWidth);
                    out.push_back ({ YdspIrOp::andI, masked, vecVal, v1 });
                    vecVal = masked;
                }

                const int slotIdx = emitConstI (out, static_cast<int64_t> (inst.memIndex) * batchVectorWidth);
                out.push_back ({ YdspIrOp::storeStateArrayI, -1, slotIdx, vecVal, -1, 0 });
                continue;
            }

            if (inst.op == YdspIrOp::storeOutput)
            {
                const int vecVal = promoteToVec (out, blockIdx, inst.b);
                const int masked = newValue (YdspValueType::float32Type, batchVectorWidth);
                out.push_back ({ YdspIrOp::mulF, masked, vecVal, activeMaskVal });
                const int reduced = newValue (YdspValueType::float32Type, 1);
                out.push_back ({ YdspIrOp::vreduceAddF, reduced, masked });
                out.push_back ({ YdspIrOp::storeOutput, -1, inst.a, reduced, -1, inst.memIndex });
                continue;
            }

            if (inst.result >= 0 && varying[static_cast<size_t> (inst.result)])
            {
                if (isScalarOnlyProducer (inst.op))
                {
                    const int tmp = newValue (batchFn->valueTypes[static_cast<size_t> (inst.result)], 1);
                    auto scalarInst = inst;
                    scalarInst.result = tmp;
                    out.push_back (scalarInst);
                    emitSplatToTarget (out, tmp, inst.result);
                    continue;
                }

                auto vecInst = inst;
                vecInst.a = promoteToVec (out, blockIdx, vecInst.a);

                if (! ((vecInst.op == YdspIrOp::shlI || vecInst.op == YdspIrOp::shrI)
                       && vecInst.b >= 0
                       && (static_cast<size_t> (vecInst.b) >= varying.size() || ! varying[static_cast<size_t> (vecInst.b)])))
                {
                    vecInst.b = promoteToVec (out, blockIdx, vecInst.b);
                }

                vecInst.c = promoteToVec (out, blockIdx, vecInst.c);
                out.push_back (vecInst);
                continue;
            }

            out.push_back (inst);
        }
    }

    if (fastMath && target.supportsFusedMultiplyAdd)
    {
        batchOpt.setContractionEnabled (true);
        batchOpt.contractMultiplyAdd (*batchFn);
        batchOpt.deadCodeElimination (*batchFn);
        batchOpt.rebalanceMultiplyAddChains (*batchFn);
    }

    if (! target.supportsFusedMultiplyAdd)
        batchOpt.lowerFusedMultiplyAdd (*batchFn);

    batchOpt.foldStateWriteBacks (*batchFn);
    batchOpt.deadCodeElimination (*batchFn);
    batchOpt.scheduleInstructions (*batchFn);
    batchOpt.removeUnreachableBlocks (*batchFn);

    if (localDiagnostics.hasErrors() || batchFn->valueLanes.size() != batchFn->valueTypes.size())
        return nullptr;

    return batchFn;
}

//==============================================================================
#if YUP_WASM
struct YdspCompiledKernelOwner final : detail::YdspKernelOwner
{
    ~YdspCompiledKernelOwner() override
    {
        releaseInCurrentRealm();
    }

    void releaseInCurrentRealm() const noexcept override
    {
        for (const auto handle : wasmHandles)
            YdspWasmRuntime::freeKernel (handle);
    }

    Result prewarm() const override
    {
        return YdspWasmRuntime::prewarmInCurrentRealm (wasmHandles, wasmModules);
    }

    bool beginBlock() const noexcept override
    {
        return YdspWasmRuntime::beginBlock (wasmHandles);
    }

    std::vector<std::vector<uint8_t>> wasmModules;
    std::vector<YdspWasmKernelHandle> wasmHandles;
};
#else
struct YdspCompiledKernelOwner final : detail::YdspKernelOwner
{
    asmjit::JitRuntime runtime;
};
#endif

//==============================================================================
YdspGraphDescription::Kernel describeKernel (const YdspIrFunction& kernel)
{
    YdspGraphDescription::Kernel info;
    info.processorName = kernel.name;
    info.isInit = kernel.isInit;
    info.readsOverwrittenInputs = kernel.readsOverwrittenInputs;
    info.numInputs = kernel.numInputs;
    info.numOutputs = kernel.numOutputs;
    info.numParams = kernel.numParams;
    info.numParamOuts = kernel.numParamsOut;
    info.stateSize = kernel.stateSize();
    info.stateScalarSize = kernel.stateScalarSize();
    info.transforms = kernel.transforms;
    info.activityByteOffset = kernel.activityByteOffset;
    info.persistentState = kernel.persistentState;

    if (kernel.isSampleMode && kernel.loops.size() == 1
        && kernel.loops.front().bound.kind == YdspLoopBoundKind::blockSize)
    {
        const auto& loop = kernel.loops.front();
        bool linear = true;
        std::vector<bool> written (static_cast<size_t> (kernel.numOutputs), false);

        for (size_t b = 0; b < kernel.blocks.size(); ++b)
        {
            const auto& block = kernel.blocks[b];
            if (block.term == YdspIrTerm::branchIf && static_cast<int> (b) != loop.headerBlock)
                linear = false;
            if (block.term == YdspIrTerm::branch && block.termTarget != loop.headerBlock
                && block.termTarget != static_cast<int> (b) + 1)
                linear = false;

            for (const auto& inst : block.insts)
            {
                if (inst.op == YdspIrOp::loadOutput)
                    linear = false;
                if (inst.op == YdspIrOp::storeOutput
                    && inst.a == loop.induction && kernel.laneCountOf (inst.b) == 1
                    && static_cast<int> (b) > loop.headerBlock && static_cast<int> (b) < loop.exitBlock)
                    written[static_cast<size_t> (inst.memIndex)] = true;
            }
        }

        info.overwritesOutputs = linear && std::all_of (written.begin(), written.end(), [] (bool writes) { return writes; });
    }

    return info;
}

//==============================================================================
YdspGraphDescription describeGraph (const YdspAnalyzedGraph& graph)
{
    YdspGraphDescription description;

    const auto describeEndpoint = [] (const YdspEndpointDecl& endpoint)
    {
        YdspGraphDescription::Endpoint described;
        described.kind = endpoint.kind;
        described.type = endpoint.kind == YdspEndpointKind::inputParameter && endpoint.type == YdspPrimitiveType::boolType
                           ? YdspValueType::boolType
                           : toStorageType (endpoint.type);
        described.name = endpoint.name;
        described.annotations = endpoint.annotations;
        return described;
    };

    std::unordered_map<const YdspProcessorDecl*, int> processorIndices;

    for (const auto& node : graph.nodes)
    {
        YdspGraphDescription::Node described;
        described.instanceName = node.instanceName;
        described.voiceCount = node.voiceCount;
        described.voiceGroupIndex = node.voiceGroupIndex;
        if (! graph.feedbackRegion.empty())
            described.feedbackRegion = graph.feedbackRegion[description.nodes.size()];
        described.isEventDriven = node.isEventDriven;
        described.isMidiOnly = node.isMidiOnly;
        described.voiceMode = node.voiceMode;
        described.stealing = node.stealing;
        described.monoPriority = node.monoPriority;
        described.rateMultiplier = node.rateMultiplier;
        described.rateDivider = node.rateDivider;
        described.paramDefaults = node.paramDefaults;
        described.paramPublicNames = node.paramPublicNames;
        described.meterPublicNames = node.meterPublicNames;

        if (node.processor != nullptr)
        {
            const auto [found, isNew] = processorIndices.try_emplace (node.processor, static_cast<int> (description.processors.size()));

            if (isNew)
            {
                YdspGraphDescription::Processor processor;
                processor.name = node.processor->name;

                for (const auto& endpoint : node.processor->endpoints)
                    processor.endpoints.push_back (describeEndpoint (endpoint));

                description.processors.push_back (std::move (processor));
            }

            described.processor = found->second;
        }

        description.nodes.push_back (std::move (described));
    }

    for (const auto* endpoint : graph.inputStreams)
        description.inputStreamTypes.push_back (toStorageType (endpoint->type));

    for (const auto* endpoint : graph.outputStreams)
        description.outputStreamTypes.push_back (toStorageType (endpoint->type));

    for (const auto* endpoint : graph.inputEvents)
        description.eventInputNames.push_back (endpoint->name);

    for (const auto* endpoint : graph.inputValues)
        description.inputValues.push_back (describeEndpoint (*endpoint));

    description.inputValueDefaults = graph.inputValueDefaults;

    for (const auto* endpoint : graph.outputValues)
        description.outputValueNames.push_back (endpoint->name);

    // The one place the two delays are summed: `delaySamples` is what the
    // author wrote and `compensationSamples` is what the latency pass added
    // to align this edge with its siblings. They stay separate in the
    // analyzed graph so the fusion predicate keeps its meaning and the pass
    // stays idempotent; the ring does not care which is which.
    for (const auto& edge : graph.edges)
        description.edges.push_back ({ edge.srcNode, edge.srcStream, edge.dstNode, edge.dstStream, edge.delaySamples + edge.compensationSamples, edge.fromVoiceMix });

    for (const auto& edge : graph.valueEdges)
        description.valueEdges.push_back ({ edge.srcParam, edge.dstNode, edge.dstParam });

    for (const auto& edge : graph.meterEdges)
        description.meterEdges.push_back ({ edge.srcNode, edge.srcMeter, edge.dstMeter });

    for (const auto& edge : graph.eventEdges)
        description.eventEdges.push_back ({ edge.srcNode, edge.srcEndpoint, edge.dstNode, edge.dstEndpoint, edge.compensationSamples });

    description.topoOrder = graph.topoOrder;
    description.latencySamples = graph.latencySamples;

    return description;
}

//==============================================================================
// Writes a YdspGraphDescription as the C++ that fills one. It names no type but
// through the description it fills, so the class it is written in needs no
// header of YUP: enumerations are the numbers YdspGraphDescription pins.

class YdspDescriptionWriter
{
public:
    static String quoted (const String& text)
    {
        String literal ("\"");

        for (const auto* utf8 = text.toRawUTF8(); *utf8 != 0; ++utf8)
        {
            const auto byte = static_cast<unsigned char> (*utf8);

            if (byte == '"' || byte == '\\')
                literal << "\\" << String::charToString (static_cast<yup_wchar> (byte));
            else if (byte < 32 || byte > 126 || byte == '?')
                literal << String::formatted ("\\%03o", static_cast<unsigned int> (byte));
            else
                literal << String::charToString (static_cast<yup_wchar> (byte));
        }

        return literal + "\"";
    }

    String write (const YdspGraphDescription& description)
    {
        put ("using Description = typename Program::Description;");
        put ("auto& description = program.description;");

        for (const auto& processor : description.processors)
        {
            open ("typename Description::Processor processor;");
            put ("processor.name = " + text (processor.name) + ";");

            for (const auto& endpoint : processor.endpoints)
                putEndpoint (endpoint, "processor.endpoints");

            close ("description.processors.push_back (processor);");
        }

        for (const auto& kernel : description.kernels)
        {
            open ("typename Description::Kernel kernel;");
            put ("kernel.processorName = " + text (kernel.processorName) + ";");
            put ("kernel.function = " + String (kernel.function) + ";");
            put ("kernel.batchFunction = " + String (kernel.batchFunction) + ";");
            put ("kernel.batchVoiceWidth = " + String (kernel.batchVoiceWidth) + ";");
            if (kernel.batchAutomation)
                put ("kernel.batchAutomation = true;");
            put ("kernel.batchFloat32Scalars = " + String (kernel.batchFloat32Scalars) + ";");
            put ("kernel.batchInt32Scalars = " + String (kernel.batchInt32Scalars) + ";");
            put ("kernel.isInit = " + boolean (kernel.isInit) + ";");
            put ("kernel.overwritesOutputs = " + boolean (kernel.overwritesOutputs) + ";");
            if (kernel.readsOverwrittenInputs)
                put ("kernel.readsOverwrittenInputs = true;");
            put ("kernel.numInputs = " + String (kernel.numInputs) + ";");
            put ("kernel.numOutputs = " + String (kernel.numOutputs) + ";");
            put ("kernel.numParams = " + String (kernel.numParams) + ";");
            put ("kernel.numParamOuts = " + String (kernel.numParamOuts) + ";");
            put ("kernel.stateSize = " + String (static_cast<int64> (kernel.stateSize)) + ";");
            put ("kernel.stateScalarSize = " + String (static_cast<int64> (kernel.stateScalarSize)) + ";");
            put ("kernel.activityByteOffset = " + String (kernel.activityByteOffset) + ";");

            for (const auto& plan : kernel.transforms)
                put ("kernel.transforms.push_back ({ " + String (plan.size) + ", " + String (plan.inputOffset)
                     + ", " + String (plan.outputOffset) + ", " + boolean (plan.inverse) + " });");

            for (const auto& slot : kernel.persistentState)
                put ("kernel.persistentState.push_back ({ " + text (slot.name) + ", " + enumeration ("ValueType", static_cast<int> (slot.type))
                     + ", " + String (slot.arraySize) + ", " + String (static_cast<int64> (slot.byteOffset)) + " });");

            for (const auto& table : kernel.eventHandlerTables)
            {
                open ("typename Description::EventHandlerTable table;");
                put ("table.inputName = " + text (table.inputName) + ";");

                for (size_t shape = 0; shape < table.handlers.size(); ++shape)
                    if (table.handlers[shape] >= 0)
                        put ("table.handlers[" + String (static_cast<int> (shape)) + "] = " + String (table.handlers[shape]) + ";");

                close ("kernel.eventHandlerTables.push_back (table);");
            }

            close ("description.kernels.push_back (kernel);");
        }

        for (const auto& node : description.nodes)
        {
            open ("typename Description::Node node;");
            put ("node.instanceName = " + text (node.instanceName) + ";");
            put ("node.processor = " + String (node.processor) + ";");
            put ("node.voiceCount = " + String (node.voiceCount) + ";");
            put ("node.voiceGroupIndex = " + String (node.voiceGroupIndex) + ";");
            if (node.feedbackRegion >= 0)
                put ("node.feedbackRegion = " + String (node.feedbackRegion) + ";");
            put ("node.isEventDriven = " + boolean (node.isEventDriven) + ";");
            put ("node.isMidiOnly = " + boolean (node.isMidiOnly) + ";");
            put ("node.voiceMode = " + enumeration ("VoiceMode", static_cast<int> (node.voiceMode)) + ";");
            put ("node.stealing = " + enumeration ("VoiceStealing", static_cast<int> (node.stealing)) + ";");
            put ("node.monoPriority = " + enumeration ("MonoPriority", static_cast<int> (node.monoPriority)) + ";");
            put ("node.rateMultiplier = " + String (node.rateMultiplier) + ";");
            put ("node.rateDivider = " + String (node.rateDivider) + ";");

            for (const auto& value : node.paramDefaults)
                putConstant (value, "node.paramDefaults");

            for (const auto& name : node.paramPublicNames)
                put ("node.paramPublicNames.push_back (" + text (name) + ");");

            for (const auto& name : node.meterPublicNames)
                put ("node.meterPublicNames.push_back (" + text (name) + ");");

            close ("description.nodes.push_back (node);");
        }

        for (const auto type : description.inputStreamTypes)
            put ("description.inputStreamTypes.push_back (" + enumeration ("ValueType", static_cast<int> (type)) + ");");

        for (const auto type : description.outputStreamTypes)
            put ("description.outputStreamTypes.push_back (" + enumeration ("ValueType", static_cast<int> (type)) + ");");

        for (const auto& name : description.eventInputNames)
            put ("description.eventInputNames.push_back (" + text (name) + ");");

        for (const auto& endpoint : description.inputValues)
            putEndpoint (endpoint, "description.inputValues");

        for (const auto& value : description.inputValueDefaults)
            putConstant (value, "description.inputValueDefaults");

        for (const auto& name : description.outputValueNames)
            put ("description.outputValueNames.push_back (" + text (name) + ");");

        for (const auto& edge : description.edges)
            put ("description.edges.push_back ({ " + list ({ edge.srcNode, edge.srcStream, edge.dstNode, edge.dstStream, edge.delaySamples }) + ", " + boolean (edge.fromVoiceMix) + " });");

        for (const auto& edge : description.valueEdges)
            put ("description.valueEdges.push_back ({ " + list ({ edge.srcParam, edge.dstNode, edge.dstParam }) + " });");

        for (const auto& edge : description.meterEdges)
            put ("description.meterEdges.push_back ({ " + list ({ edge.srcNode, edge.srcMeter, edge.dstMeter }) + " });");

        for (const auto& edge : description.eventEdges)
            put ("description.eventEdges.push_back ({ " + list ({ edge.srcNode, edge.srcEndpoint, edge.dstNode, edge.dstEndpoint, edge.compensationSamples }) + " });");

        for (const int node : description.topoOrder)
            put ("description.topoOrder.push_back (" + String (node) + ");");

        put ("description.latencySamples = " + String (description.latencySamples) + ";");

        for (const auto& site : description.traceSites)
        {
            open ("typename Description::TraceSite site;");

            for (const auto& part : site.parts)
                put ("site.parts.push_back (" + text (part) + ");");

            for (const int type : site.types)
                put ("site.types.push_back (" + String (type) + ");");

            close ("description.traceSites.push_back (site);");
        }

        return source;
    }

private:
    void put (const String& code)
    {
        source << String::repeatedString ("    ", depth) << code << "\n";
    }

    void open (const String& declaration)
    {
        put ("{");
        ++depth;
        put (declaration);
    }

    void close (const String& statement)
    {
        put (statement);
        --depth;
        put ("}");
    }

    void putEndpoint (const YdspGraphDescription::Endpoint& endpoint, const String& destination)
    {
        open ("typename Description::Endpoint endpoint;");
        put ("endpoint.kind = " + enumeration ("EndpointKind", static_cast<int> (endpoint.kind)) + ";");
        put ("endpoint.type = " + enumeration ("ValueType", static_cast<int> (endpoint.type)) + ";");
        put ("endpoint.name = " + text (endpoint.name) + ";");

        for (const auto& [key, value] : endpoint.annotations)
            put ("endpoint.annotations.push_back ({ " + text (key) + ", " + text (value) + " });");

        close (destination + ".push_back (endpoint);");
    }

    void putConstant (const YdspConstValue& value, const String& destination)
    {
        // The language has no constant that is not finite
        const auto number = std::isfinite (value.asDouble) ? String::formatted ("%.17g", value.asDouble).replaceCharacter (',', '.') : String ("0");

        const auto integer = value.asInt == std::numeric_limits<int64_t>::min()
                               ? String ("(-9223372036854775807LL - 1)")
                               : String (value.asInt) + "LL";

        open ("typename Description::Constant value;");
        put ("value.type = " + enumeration ("ValueType", static_cast<int> (value.type)) + ";");
        put ("value.asDouble = " + number + ";");
        put ("value.asInt = " + integer + ";");
        put ("value.asBool = " + boolean (value.asBool) + ";");
        close (destination + ".push_back (value);");
    }

    static String text (const String& value) { return "Description::text (" + quoted (value) + ")"; }
    static String boolean (bool value) { return value ? "true" : "false"; }

    static String enumeration (const String& type, int value)
    {
        return "static_cast<typename Description::" + type + "> (" + String (value) + ")";
    }

    static String list (std::initializer_list<int> values)
    {
        StringArray items;

        for (const int value : values)
            items.add (String (value));

        return items.joinIntoString (", ");
    }

    String source;
    int depth = 2;
};

void registerEventHandler (YdspGraphDescription& description, const YdspIrFunction& handler, int shapeIndex, int function)
{
    for (auto& kernel : description.kernels)
    {
        if (kernel.processorName != handler.ownerProcessorName)
            continue;

        auto& tables = kernel.eventHandlerTables;
        const auto table = std::find_if (tables.begin(), tables.end(), [&] (const auto& candidate)
        {
            return candidate.inputName == handler.eventInputName;
        });

        auto& input = table != tables.end() ? *table : tables.emplace_back (YdspGraphDescription::EventHandlerTable { handler.eventInputName });
        input.handlers[static_cast<size_t> (shapeIndex)] = function;
        return;
    }
}

//==============================================================================
// Writes the kernels of a program as C, and the class describing it as C++.

Result generateProgramSource (const YdspAnalyzedProgram& analyzed,
                              const YdspIrProgram& ir,
                              YdspGraphDescription& description,
                              const std::unordered_set<String>& polyphonicProcessors,
                              const YdspGenerateOptions& options,
                              const YdspTargetSelection& target,
                              bool fastMath,
                              bool enableUnrolling,
                              YdspDiagnostics& diagnostics,
                              YdspGeneratedSource& output)
{
    const auto& className = options.className;

    if (className.isEmpty()
        || ! className.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")
        || CharacterFunctions::isDigit (className[0]))
        return Result::fail ("The class name of a generated program must be a C identifier: '" + className + "'");

    struct Function
    {
        String name;
        bool isHandler = false;
    };

    std::vector<Function> functions;

    // The kernels come after what they are written with, so the source is compiled as it is
    String source;
    source << "/* Generated by yup_dsp_compiler from a YDSP patch: do not edit. */\n\n";

    if (options.target == YdspGenerateTarget::avx2)
        source << "#if !defined(__AVX2__) || (!defined(__x86_64__) && !defined(_M_X64))\n"
               << "#error \"This YDSP patch requires AVX2 on x86-64 (-mavx2 or /arch:AVX2)\"\n"
               << "#endif\n\n";

    source << YdspCCodegen::getSupportSource()
           << "\n"
           << "/* The kernels of the patch. */\n"
           << "\n";

    int line = 1 + source.retainCharacters ("\n").length();

    YdspCCodegen::Options codegenOptions;
    codegenOptions.lineDirectives = options.lineDirectives;
    codegenOptions.generatedFileName = options.kernelSourcePath.isNotEmpty() ? options.kernelSourcePath : className + ".c";

    const auto emitFunction = [&] (const YdspIrFunction& function, bool isHandler, YdspDiagnostics& functionDiagnostics)
    {
        codegenOptions.functionName = className + "_kernel" + String (static_cast<int> (functions.size()));
        codegenOptions.firstLine = line;

        const auto code = YdspCCodegen::compile (function, codegenOptions, functionDiagnostics);

        if (code.isEmpty())
            return -1;

        source << code << "\n";
        line += code.retainCharacters ("\n").length() + 1;

        functions.push_back ({ codegenOptions.functionName, isHandler });
        return static_cast<int> (functions.size()) - 1;
    };

    for (const auto& kernel : ir.kernels)
    {
        auto info = describeKernel (*kernel);
        info.function = emitFunction (*kernel, false, diagnostics);

        if (info.function < 0)
            return Result::fail ("Failed to generate the kernel of '" + kernel->name + "'");

        if (! kernel->isInit && polyphonicProcessors.count (kernel->name) != 0)
        {
            const auto processor = std::find_if (analyzed.processors.begin(), analyzed.processors.end(), [&] (const YdspAnalyzedProcessor& candidate)
            {
                return candidate.decl != nullptr && candidate.decl->name == kernel->name;
            });

            if (processor != analyzed.processors.end())
            {
                // A processor that can't run its voices together runs them one by one.
                if (const auto batchIr = buildCrossVoiceBatchIr (*processor, analyzed.functions, *kernel, target, fastMath, enableUnrolling, options.loopSchedule))
                {
                    YdspDiagnostics batchDiagnostics;
                    info.batchFunction = emitFunction (*batchIr, false, batchDiagnostics);

                    if (info.batchFunction >= 0)
                    {
                        info.batchVoiceWidth = batchIr->vectorWidth;
                        info.batchAutomation = fastMath;
                        info.batchFloat32Scalars = kernel->float32Scalars;
                        info.batchInt32Scalars = kernel->int32Scalars;
                    }
                }
            }
        }

        description.kernels.push_back (std::move (info));
    }

    for (const auto& handler : ir.eventHandlers)
    {
        const auto shapeIndex = eventShapeIndex (handler->eventShape);

        if (shapeIndex < 0)
            continue; // `midi` is graph-scope only and has no handler

        const auto function = emitFunction (*handler, true, diagnostics);

        if (function < 0)
            return Result::fail ("Failed to generate an event handler of '" + handler->ownerProcessorName + "'");

        registerEventHandler (description, *handler, shapeIndex, function);
    }

    if (const auto validated = description.validate(); validated.failed())
        return validated;

    // The class names nothing but its own kernels, so it is included without a header of YUP
    String header;
    header << "// Generated by yup_dsp_compiler from a YDSP patch: do not edit.\n"
           << "//\n"
           << "// The patch as a class, run with yup::YdspPatch::fromGenerated<" << className << ">(). Its kernels\n"
           << "// are the C functions of " << className << ".c, compiled with it.\n"
           << "\n"
           << "#pragma once\n"
           << "\n"
           << "extern \"C\"\n"
           << "{\n";

    for (const auto& function : functions)
        header << "void " << function.name << " (void* context);\n";

    header << "}\n"
           << "\n"
           << "class " << className << "\n"
           << "{\n"
           << "public:\n"
           << "    static constexpr int kernelAbiVersion = " << String (YDSP_KERNEL_ABI_REVISION) << ";\n"
           << "\n"
           << "    template <typename Program>\n"
           << "    static void describe (Program& program)\n"
           << "    {\n"
           << YdspDescriptionWriter().write (description)
           << "\n";

    for (const auto& function : functions)
        header << "        program.kernels.push_back ({ &" << function.name << ", " << (function.isHandler ? "true" : "false") << " });\n";

    header << "    }\n"
           << "};\n";

    output.kernelSource = std::move (source);
    output.programHeader = std::move (header);

    return Result::ok();
}

} // namespace

struct YdspCompiler::Pimpl
{
    Pimpl()
        : hostTarget (detectHostTarget())
    {
    }

    void reset()
    {
        diagnostics = YdspDiagnostics();
        optimizationReport = YdspOptimizationReport {};
        projectSamples.clear();
    }

    YdspDiagnostics diagnostics;
    YdspOptimizationReport optimizationReport;
    std::vector<YdspProject::SampleResource> projectSamples;
    YdspHostTargetInfo hostTarget;
};

//==============================================================================

StringArray YdspCompiler::getStandardLibraryModules()
{
    StringArray names;
    for (const auto& file : bundled::yup_dsp_jit::files)
    {
        const String path (file.path);
        if (path.startsWith ("stdlib/") && path.endsWith (".ydsp"))
            names.add ("std." + path.substring (7, path.length() - 5).replaceCharacter ('/', '.'));
    }
    return names;
}

String YdspCompiler::getStandardLibrarySource (StringRef name)
{
    const String module (name);
    if (! module.startsWith ("std.") || module.containsAnyOf ("/\\"))
        return {};

    const auto path = "stdlib/" + module.substring (4).replaceCharacter ('.', '/') + ".ydsp";
    for (const auto& file : bundled::yup_dsp_jit::files)
        if (path == file.path)
            return String::createStringFromData (file.data, static_cast<int> (file.size)).replace ("\r\n", "\n");

    return {};
}

YdspCompiler::YdspCompiler()
    : pimpl (std::make_unique<Pimpl>())
{
}

YdspCompiler::~YdspCompiler() = default;

//==============================================================================

const YdspDiagnostics& YdspCompiler::getDiagnostics() const noexcept
{
    return pimpl->diagnostics;
}

const std::vector<YdspProject::SampleResource>& YdspCompiler::getProjectSamples() const noexcept
{
    return pimpl->projectSamples;
}

//==============================================================================

const YdspOptimizationReport& YdspCompiler::getOptimizationReport() const noexcept
{
    return pimpl->optimizationReport;
}

//==============================================================================

ResultValue<std::unique_ptr<YdspAudioGraph>> YdspCompiler::compile (StringRef source, StringRef importBasePath, ThreadPool* threadPool)
{
    return compile (source, YdspCompileOptions {}, importBasePath, threadPool);
}

ResultValue<YdspBundle> YdspCompiler::compileBundle (StringRef source, const YdspBundleCompileOptions& options, StringRef importBasePath, ThreadPool* threadPool)
{
    YdspBundle bundle;
    YdspCompileOptions compileOptions;
    compileOptions.fastMath = options.fastMath;
    compileOptions.enableTracing = options.enableTracing;
    compileOptions.emitAssemblyListing = options.emitAssemblyListing;
    compileOptions.optimizationTier = YdspOptimizationTier::baseline;
    compileOptions.targetPolicy = YdspTargetPolicy::baseline;

    auto result = compileInternal (source, compileOptions, importBasePath, threadPool, &bundle, nullptr, &options);
    if (! result)
        return makeResultValueFail (result.getErrorMessage());

    bundle.fastMath = options.fastMath;
    bundle.enableTracing = options.enableTracing;
    bundle.hasWasm = ! bundle.wasmModules.empty();
    return makeResultValueOk (std::move (bundle));
}

//==============================================================================

ResultValue<YdspGeneratedSource> YdspCompiler::generateSource (StringRef source, const YdspGenerateOptions& options, StringRef importBasePath, ThreadPool* threadPool)
{
    YdspCompileOptions compileOptions;
    compileOptions.optimizationTier = options.optimizationTier;
    compileOptions.loopSchedule = options.loopSchedule;
    compileOptions.fastMath = options.fastMath;
    compileOptions.enableTracing = options.enableTracing;
    compileOptions.emitOptimizationReport = options.emitOptimizationReport;

    YdspGeneratedSource generated;
    const auto result = compileInternal (source, compileOptions, importBasePath, threadPool, nullptr, nullptr, nullptr, nullptr, {}, false, &generated, &options);

    if (! result)
        return makeResultValueFail (pimpl->diagnostics.hasErrors() ? pimpl->diagnostics.toString() : result.getErrorMessage());

    return makeResultValueOk (std::move (generated));
}

ResultValue<YdspGeneratedSource> YdspCompiler::generateProjectSource (const File& projectFile, const YdspGenerateOptions& options, StringRef mainOverride, ThreadPool* threadPool)
{
    pimpl->reset();
    auto project = YdspProject::load (projectFile, pimpl->diagnostics);
    if (! project.wasOk())
        return makeResultValueFail (project.getErrorMessage());

    YdspCompileOptions compileOptions;
    compileOptions.optimizationTier = options.optimizationTier;
    compileOptions.loopSchedule = options.loopSchedule;
    compileOptions.fastMath = options.fastMath;
    compileOptions.enableTracing = options.enableTracing;
    compileOptions.emitOptimizationReport = options.emitOptimizationReport;

    YdspGeneratedSource generated;
    const auto result = compileInternal ({}, compileOptions, projectFile.getFullPathName(), threadPool, nullptr, nullptr, nullptr,
                                         &project.getReference(), mainOverride, false, &generated, &options);

    if (! result.wasOk())
        return makeResultValueFail (pimpl->diagnostics.hasErrors() ? pimpl->diagnostics.toString() : result.getErrorMessage());

    return makeResultValueOk (std::move (generated));
}

//==============================================================================

ResultValue<std::unique_ptr<YdspAudioGraph>> YdspCompiler::compile (StringRef source, const YdspCompileOptions& options, StringRef importBasePath, ThreadPool* threadPool)
{
    return compileInternal (source, options, importBasePath, threadPool, nullptr, nullptr, nullptr);
}

Result YdspCompiler::validate (StringRef source, const YdspCompileOptions& options, StringRef importBasePath, ThreadPool* threadPool)
{
    const auto result = compileInternal (source, options, importBasePath, threadPool, nullptr, nullptr, nullptr, nullptr, {}, true);
    return result.wasOk() ? Result::ok() : Result::fail (pimpl->diagnostics.hasErrors() ? pimpl->diagnostics.toString() : result.getErrorMessage());
}

ResultValue<YdspBundle> YdspCompiler::compileProjectBundle (const File& projectFile, const YdspBundleCompileOptions& options, StringRef mainOverride, ThreadPool* threadPool)
{
    pimpl->reset();
    auto project = YdspProject::load (projectFile, pimpl->diagnostics);
    if (! project.wasOk())
        return makeResultValueFail (project.getErrorMessage());

    YdspBundle bundle;
    bundle.projectMain = String (mainOverride).isNotEmpty() ? String (mainOverride) : project.getReference().getMain();
    bundle.projectMetadata = project.getReference().getMetadata();
    if (const auto packaged = bundle.packageSamples (project.getReference()); packaged.failed())
        return makeResultValueFail (packaged.getErrorMessage());
    YdspCompileOptions compileOptions;
    compileOptions.fastMath = options.fastMath;
    compileOptions.enableTracing = options.enableTracing;
    compileOptions.emitAssemblyListing = options.emitAssemblyListing;
    compileOptions.optimizationTier = YdspOptimizationTier::baseline;
    compileOptions.targetPolicy = YdspTargetPolicy::baseline;
    auto result = compileInternal ({}, compileOptions, projectFile.getFullPathName(), threadPool,
                                   &bundle, nullptr, &options, &project.getReference(), mainOverride);
    if (! result.wasOk())
        return makeResultValueFail (pimpl->diagnostics.hasErrors() ? pimpl->diagnostics.toString() : result.getErrorMessage());
    bundle.fastMath = options.fastMath;
    bundle.enableTracing = options.enableTracing;
    bundle.hasWasm = ! bundle.wasmModules.empty();
    return makeResultValueOk (std::move (bundle));
}

ResultValue<std::unique_ptr<YdspAudioGraph>> YdspCompiler::compileProject (const File& projectFile, const YdspCompileOptions& options, StringRef mainOverride, ThreadPool* threadPool)
{
    return compileProjectInternal (projectFile, options, mainOverride, threadPool, false);
}

Result YdspCompiler::validateProject (const File& projectFile, const YdspCompileOptions& options)
{
    const auto result = compileProjectInternal (projectFile, options, {}, nullptr, true);
    return result.wasOk() ? Result::ok() : Result::fail (result.getErrorMessage());
}

ResultValue<std::unique_ptr<YdspAudioGraph>> YdspCompiler::compileProjectInternal (const File& projectFile, const YdspCompileOptions& options, StringRef mainOverride, ThreadPool* threadPool, bool validationOnly)
{
    pimpl->reset();
    const auto overlay = options.sourceOverrides.find (projectFile.getFullPathName());
    auto project = overlay != options.sourceOverrides.end()
                     ? YdspProject::parse (overlay->second, projectFile, pimpl->diagnostics)
                     : YdspProject::load (projectFile, pimpl->diagnostics);
    if (! project.wasOk())
        return makeResultValueFail (project.getErrorMessage());
    auto result = compileInternal ({}, options, projectFile.getFullPathName(), threadPool, nullptr, nullptr, nullptr,
                                   &project.getReference(), mainOverride, validationOnly);
    if (! result.wasOk() && pimpl->diagnostics.hasErrors())
        return makeResultValueFail (pimpl->diagnostics.toString());
    return result;
}

/** Reads the files a program imports, each of them once, and merges what they declare into it.

    The files are read and parsed on the thread pool when there is one. Merging them is single
    threaded and follows the order of the imports, so the result does not depend on the pool.
*/
class YdspCompiler::ImportResolver
{
public:
    /** sourceIdsToUse names the sources of a bundle by their path: the imports are added to it. */
    ImportResolver (YdspDiagnostics& diagnosticsToUse,
                    const YdspCompileOptions& optionsToUse,
                    ThreadPool* threadPoolToUse,
                    YdspBundle* bundleOutputToUse,
                    const YdspBundle* bundleInputToUse,
                    const YdspProject* projectToUse,
                    std::unordered_map<String, String>& sourceIdsToUse)
        : diagnostics (diagnosticsToUse)
        , options (optionsToUse)
        , threadPool (threadPoolToUse)
        , bundleOutput (bundleOutputToUse)
        , bundleInput (bundleInputToUse)
        , project (projectToUse)
        , sourceIds (sourceIdsToUse)
    {
    }

    /** Resolves the imports of a program, and of what it imports. Errors are reported to the diagnostics. */
    void resolve (YdspProgram& program, StringRef importBasePath)
    {
        basePath = importBasePath;
        if (bundleInput == nullptr && basePath.isNotEmpty())
        {
            const auto isDirectory = File::getCurrentWorkingDirectory().getChildFile (basePath).isDirectory();

            if (! isDirectory)
            {
                const auto lastSlash = jmax (basePath.lastIndexOfChar ('/'), basePath.lastIndexOfChar ('\\'));

                if (lastSlash >= 0)
                    basePath = basePath.substring (0, lastSlash + 1);
                else
                    basePath.clear();
            }
            else if (basePath.getLastCharacter() != '/' && basePath.getLastCharacter() != '\\')
            {
                basePath += '/';
            }
        }

        parseReachableFiles (program);

        // Phase B: merge the parsed programs into the importing ones, in the
        // same single-threaded traversal order as the sequential resolver.
        sourceIds.emplace (basePath, "source-0");

        std::unordered_set<String> topLevelSeenCombos;
        resolveImports (program, basePath, topLevelSeenCombos);
    }

private:
    //==============================================================================
    struct ParsedImport
    {
        std::unique_ptr<YdspProgram> program;
        String source;
        bool found = false;
        std::vector<YdspDiagnostic> errors;
    };

    /** Reads, lexes and parses every imported file that can be reached, each exactly once. Disk IO,
        lexing and parsing are isolated per file, so they run in parallel on the thread pool when
        there is one and inline otherwise. */
    void parseReachableFiles (const YdspProgram& program)
    {
        // Seed the queue with the top-level program's imports. The queue is
        // deduplicated by resolved path, so one job runs per unique file.
        std::vector<String> initialPaths;

        {
            std::lock_guard lock (parseMutex);

            for (const auto& importDecl : program.imports)
            {
                const auto resolvedPath = resolvePath (importDecl.path, importParent (importDecl, basePath));

                if (queuedParses.insert (resolvedPath).second)
                {
                    initialPaths.push_back (resolvedPath);
                    parseLatch.addCount (1);
                }
            }
        }

        for (const auto& resolvedPath : initialPaths)
        {
            if (threadPool != nullptr)
            {
                threadPool->addJob ([&, resolvedPath]
                                    {
                    parseOneFile (resolvedPath);
                });
            }
            else
            {
                pendingParses.push_back (resolvedPath);
            }
        }

        while (! pendingParses.empty())
        {
            const auto resolvedPath = std::move (pendingParses.back());
            pendingParses.pop_back();
            parseOneFile (resolvedPath);
        }

        parseLatch.wait();

        for (const auto& [path, parsed] : parsedImports)
            if (parsed.found)
                diagnostics.registerSource (path, parsed.source);
    }

    /** Parses a file, then queues the ones it imports. */
    void parseOneFile (const String& resolvedPath)
    {
        ParsedImport parsed;
        bool tooLarge = false;
        if (bundleInput != nullptr)
        {
            for (const auto& file : bundleInput->sources)
                if (file.id == resolvedPath)
                {
                    parsed.found = true;
                    parsed.source = file.source;
                    break;
                }
        }
        else if (resolvedPath.startsWith ("std."))
        {
            parsed.source = getStandardLibrarySource (resolvedPath);
            parsed.found = parsed.source.isNotEmpty();
        }
        else if (const auto overlay = options.sourceOverrides.find (resolvedPath); overlay != options.sourceOverrides.end())
        {
            parsed.found = true;
            parsed.source = overlay->second;
        }
        else
        {
            const auto file = File::getCurrentWorkingDirectory().getChildFile (resolvedPath);
            parsed.found = file.existsAsFile();
            tooLarge = parsed.found && file.getSize() > YdspInputLimits::maxSourceBytes;
            if (parsed.found && ! tooLarge)
                parsed.source = file.loadFileAsString();
        }

        if (tooLarge || exceedsSourceLimit (parsed.source))
        {
            parsed.errors.push_back ({ YdspSeverity::error, resolvedPath, {}, {}, "Imported file is too large: '" + resolvedPath + "'" });
        }
        else if (parsed.found)
        {
            const auto& importedSource = parsed.source;

            // Lex and parse the imported source. Each job owns its lexer,
            // parser and diagnostics, so no shared state is touched here.
            YdspDiagnostics importDiagnostics;
            importDiagnostics.setSource (importedSource, resolvedPath);
            YdspLexer importLexer (importedSource, importDiagnostics);
            auto importTokens = importLexer.tokenize();

            if (! importDiagnostics.hasErrors())
            {
                YdspParser importParser (std::move (importTokens), importDiagnostics);
                parsed.program = importParser.parseProgram();
            }

            for (int i = 0; i < importDiagnostics.getCount(); ++i)
            {
                const auto& item = importDiagnostics.getItem (i);
                parsed.errors.push_back (item);
            }
        }
        else
        {
            parsed.errors.push_back ({ YdspSeverity::error, resolvedPath, {}, {}, "Imported file not found: '" + resolvedPath + "'" });
        }

        // Discover the file's own imports so the graph stays fully parsed.
        std::vector<String> nestedPaths;

        if (parsed.program != nullptr)
            for (const auto& importDecl : parsed.program->imports)
                nestedPaths.push_back (resolvePath (importDecl.path, importParent (importDecl, resolvedPath)));

        std::vector<String> toEnqueue;

        {
            std::lock_guard lock (parseMutex);

            parsedImports[resolvedPath] = std::move (parsed);

            for (const auto& nestedPath : nestedPaths)
                if (queuedParses.insert (nestedPath).second)
                {
                    toEnqueue.push_back (nestedPath);
                    parseLatch.addCount (1);
                }
        }

        if (threadPool != nullptr)
        {
            for (const auto& nestedPath : toEnqueue)
                threadPool->addJob ([&, nestedPath]
                                    {
                    parseOneFile (nestedPath);
                });
        }
        else
        {
            pendingParses.insert (pendingParses.end(), toEnqueue.begin(), toEnqueue.end());
        }

        parseLatch.countDown();
    }

    /** Records an import among the sources of the bundle being made. */
    void captureImport (const String& parent, const String& spelling, const String& path, const ParsedImport& parsed)
    {
        if (bundleOutput == nullptr)
            return;
        auto [it, inserted] = sourceIds.try_emplace (path, "source-" + String (bundleOutput->sources.size()));
        if (inserted)
            bundleOutput->sources.push_back ({ it->second, parsed.source, false });
        const auto& parentId = sourceIds.at (parent);
        const auto duplicate = std::any_of (bundleOutput->importEdges.begin(), bundleOutput->importEdges.end(), [&] (const YdspBundle::ImportEdge& edge)
                                            {
            return edge.importingSourceId == parentId && edge.spelling == spelling;
        });
        if (! duplicate)
            bundleOutput->importEdges.push_back ({ parentId, spelling, it->second });
    }

    /** Merges what a program imports into it, the imports of its imports first. */
    void resolveImports (YdspProgram& prog, const String& parentPath, std::unordered_set<String>& seenCombos)
    {
        for (const auto& importDecl : prog.imports)
        {
            const auto resolvedPath = resolvePath (importDecl.path, importParent (importDecl, parentPath));
            const bool standardModule = resolvedPath.startsWith ("std.");
            if (project != nullptr && ! standardModule)
            {
                const auto listed = std::any_of (project->getSources().begin(), project->getSources().end(),
                                                 [&] (const auto& path)
                                                 {
                    return project->getFile().getParentDirectory().getChildFile (path).getFullPathName() == resolvedPath;
                });
                if (! listed)
                {
                    diagnostics.addError (importDecl.location, "Imported file is not listed in project 'sources': '" + resolvedPath + "'");
                    continue;
                }
            }

            // Detect circular imports: the file is already being merged up
            // the current import stack.
            if (resolvingPaths.find (resolvedPath) != resolvingPaths.end())
            {
                diagnostics.addError (importDecl.location, "Circular import detected for '" + importDecl.path + "'");
                continue;
            }

            // Namespace prefix: the alias if provided, otherwise the last
            // module path segment (`import X.Y.Z` forces access as `Z.*`).
            String nsPrefix = importDecl.alias;
            if (nsPrefix.isEmpty())
            {
                const auto lastDot = importDecl.path.lastIndexOfChar ('.');
                nsPrefix = lastDot >= 0 ? importDecl.path.substring (lastDot + 1) : importDecl.path;
            }

            // Two different files resolving to the same namespace make
            // `Ns.symbol` ambiguous; fail at the offending import.
            const auto existing = namespaceToFile.find (nsPrefix);
            if (existing != namespaceToFile.end() && existing->second != resolvedPath)
            {
                diagnostics.addError (importDecl.location,
                                      "Import '" + importDecl.path + "' would share the namespace '" + nsPrefix
                                          + "' with '" + existing->second + "'; use 'as' to disambiguate");
                continue;
            }

            const String comboKey = resolvedPath + "\n" + nsPrefix;

            const auto parsedIt = parsedImports.find (resolvedPath);

            const bool importFailed = parsedIt == parsedImports.end()
                                   || parsedIt->second.program == nullptr
                                   || ! parsedIt->second.errors.empty();

            if (importFailed)
            {
                // The file failed to read or parse in phase A; report it
                // here so diagnostics keep the traversal order.
                if (parsedIt != parsedImports.end())
                {
                    if (! parsedIt->second.found && standardModule)
                        diagnostics.addError (importDecl.location, "Unknown standard library module '" + importDecl.path + "'");
                    else if (! parsedIt->second.found)
                        diagnostics.addError (importDecl.location, "Imported file not found: '" + resolvedPath + "'");
                    else
                        for (const auto& diagnostic : parsedIt->second.errors)
                            diagnostics.add (diagnostic);
                }
                else
                {
                    // Phase A parses every path phase B can reach, so this
                    // is a compiler bug rather than a user error; fail
                    // loudly instead of silently dropping the file.
                    diagnostics.addError (importDecl.location, "Internal error: import '" + importDecl.path + "' was not parsed");
                }

                continue;
            }

            captureImport (importParent (importDecl, parentPath), importDecl.path, resolvedPath, parsedIt->second);

            if (! seenCombos.insert (comboKey).second)
                continue;

            if (resolvingPaths.size() >= static_cast<size_t> (YdspRecursionGuard::maxDepth))
            {
                diagnostics.addError (importDecl.location, "Import '" + importDecl.path + "' is nested too deeply");
                continue;
            }

            auto workingProg = cloneProgram (*parsedIt->second.program);

            // Recursively merge the imported program's own imports first.
            resolvingPaths.insert (resolvedPath);
            std::unordered_set<String> nestedSeenCombos;
            resolveImports (*workingProg, resolvedPath, nestedSeenCombos);
            resolvingPaths.erase (resolvedPath);

            mergeImportedDecls (prog, *workingProg, nsPrefix, resolvedPath);

            // The file is fully merged; record its namespace so a later
            // import resolving to the same namespace is flagged above.
            namespaceToFile[nsPrefix] = resolvedPath;
        }
    }


    /** Returns the source an import names: a file, or the one a bundle recorded for it. */
    String resolvePath (const String& spelling, const String& parent) const
    {
        if (bundleInput != nullptr)
        {
            for (const auto& edge : bundleInput->importEdges)
                if (edge.importingSourceId == parent && edge.spelling == spelling)
                    return edge.importedSourceId;
            return String();
        }
        return spelling.startsWith ("std.") ? spelling : resolveImportPath (spelling, parent);
    }

    /** Returns what the path of an import is relative to. */
    String importParent (const YdspImportDecl& declaration, const String& parent) const
    {
        return project != nullptr ? declaration.location.sourceId : parent;
    }

    YdspDiagnostics& diagnostics;
    const YdspCompileOptions& options;
    ThreadPool* threadPool;
    YdspBundle* bundleOutput;
    const YdspBundle* bundleInput;
    const YdspProject* project;
    std::unordered_map<String, String>& sourceIds;

    String basePath;

    std::mutex parseMutex; // guards parsedImports and queuedParses
    CountDownLatch parseLatch;
    std::unordered_map<String, ParsedImport> parsedImports;
    std::unordered_set<String> queuedParses;

    std::vector<String> pendingParses; // without a thread pool: a chain of imports is no recursion

    std::unordered_set<String> resolvingPaths;          // files on the current merge stack (cycles)
    std::unordered_map<String, String> namespaceToFile; // namespace -> resolved file path
};

//==============================================================================

/** One compilation: the stages a source goes through to become a graph, a bundle or generated C,
    and what each of them leaves for the next.
*/
class YdspCompiler::Compilation
{
public:
    Compilation (Pimpl& state,
                 StringRef sourceToCompile,
                 const YdspCompileOptions& optionsToUse,
                 StringRef importBasePathToUse,
                 ThreadPool* threadPoolToUse,
                 YdspBundle* bundleOutputToUse,
                 const YdspBundle* bundleInputToUse,
                 const YdspBundleCompileOptions* bundleOptionsToUse,
                 const YdspProject* projectToUse,
                 StringRef mainOverrideToUse,
                 bool validationOnlyToUse,
                 YdspGeneratedSource* generatedOutputToUse,
                 const YdspGenerateOptions* generateOptionsToUse)
        : diagnostics (state.diagnostics)
        , optimizationReport (state.optimizationReport)
        , hostTarget (state.hostTarget)
        , source (sourceToCompile)
        , options (optionsToUse)
        , importBasePath (importBasePathToUse)
        , threadPool (threadPoolToUse)
        , bundleOutput (bundleOutputToUse)
        , bundleInput (bundleInputToUse)
        , bundleOptions (bundleOptionsToUse)
        , project (projectToUse)
        , mainOverride (mainOverrideToUse)
        , validationOnly (validationOnlyToUse)
        , generatedOutput (generatedOutputToUse)
        , generateOptions (generateOptionsToUse)
    {
    }

    /** Runs the stages. Only a compilation for the JIT gives a graph: the others give none, or their error. */
    ResultValue<std::unique_ptr<YdspAudioGraph>> run()
    {
        YdspCompileTimer compileTimer (optimizationReport, options.emitOptimizationReport);

        chooseTarget();

        if (const auto loaded = runStages ({ &Compilation::parseProgram, &Compilation::resolveImports, &Compilation::selectProjectMain, &Compilation::analyze }); loaded.failed())
            return makeResultValueFail (loaded.getErrorMessage());

        // A library has no graph to lower. A project has one, and some errors are only found there.
        if (validationOnly && project == nullptr)
            return makeResultValueOk (std::unique_ptr<YdspAudioGraph>());

        if (const auto optimized = optimize(); optimized.failed())
            return makeResultValueFail (optimized.getErrorMessage());

        if (validationOnly)
            return makeResultValueOk (std::unique_ptr<YdspAudioGraph>());

        if (bundleOutput != nullptr)
            return withoutGraph (emitBundle());

        if (const auto described = runStages ({ &Compilation::findBundledKernels, &Compilation::describeProgram }); described.failed())
            return makeResultValueFail (described.getErrorMessage());

        if (generatedOutput != nullptr)
            return withoutGraph (generateSource());

        if (const auto compiled = runStages ({ &Compilation::compileKernels, &Compilation::compileEventHandlers }); compiled.failed())
            return makeResultValueFail (compiled.getErrorMessage());

        return createGraph();
    }

private:
    //==============================================================================
    using Stage = Result (Compilation::*)();

    /** Runs stages in order, and returns the failure of the first that fails. */
    Result runStages (std::initializer_list<Stage> stages)
    {
        for (const auto stage : stages)
            if (const auto result = (this->*stage)(); result.failed())
                return result;

        return Result::ok();
    }

    static ResultValue<std::unique_ptr<YdspAudioGraph>> withoutGraph (const Result& result)
    {
        if (result.failed())
            return makeResultValueFail (result.getErrorMessage());

        return makeResultValueOk (std::unique_ptr<YdspAudioGraph>());
    }

    //==============================================================================
    void chooseTarget()
    {
        if (generatedOutput != nullptr)
        {
            const bool avx2 = generateOptions->target == YdspGenerateTarget::avx2;
            target.target = avx2 ? YdspNativeTarget::avx2 : YdspNativeTarget::scalar;
            target.vectorWidth = avx2 ? 8 : 4;
            // C11 helpers implement fused operations even without hardware FMA.
            target.supportsFusedMultiplyAdd = true;
            target.hasVectorMath = generateOptions->vectorMath;
        }
        else
            target = selectTarget (options, hostTarget);

        fastMath = options.fastMath;

        if (options.emitOptimizationReport)
        {
            optimizationReport.optimizationTier = options.optimizationTier;
            optimizationReport.fastMath = fastMath;
            optimizationReport.selectedIsa = target.target;
            optimizationReport.selectedMicroarchitecture = generatedOutput == nullptr
                                                             ? hostTarget.microarchitecture
                                                             : String (target.target == YdspNativeTarget::avx2 ? "AVX2 C11" : "Portable C11");
            optimizationReport.vectorWidth = target.vectorWidth;
            optimizationReport.rejectedTransforms = target.rejectedTransforms;
            optimizationReport.cacheDecision = "No persistent native-code cache is configured";
            optimizationReport.benchmarkDecision = "No benchmark feedback was supplied";
        }
    }

    /** 1 and 2. Lexes and parses the source, or the sources of a project up to the one with its main. */
    Result parseProgram()
    {
        const auto sourcePath = String (importBasePath);
        sourceId = bundleInput != nullptr ? sourcePath
                 : sourcePath.isNotEmpty() && ! File::getCurrentWorkingDirectory().getChildFile (sourcePath).isDirectory()
                     ? File::getCurrentWorkingDirectory().getChildFile (sourcePath).getFullPathName()
                     : String ("<memory>");
        diagnostics.setSource (source, sourceId);

        if (bundleOutput != nullptr)
            bundleOutput->sources.push_back ({ "source-0", String (source), true });

        const auto parseSource = [&] (const String& text, const String& path)
        {
            if (exceedsSourceLimit (text))
            {
                diagnostics.setSource ({}, path);
                diagnostics.addError ({}, "Source is too large");
                return std::unique_ptr<YdspProgram>();
            }

            diagnostics.setSource (text, path);
            YdspLexer lexer (text, diagnostics);
            auto tokens = lexer.tokenize();
            if (diagnostics.hasErrors())
                return std::unique_ptr<YdspProgram>();
            YdspParser parser (std::move (tokens), diagnostics);
            return parser.parseProgram();
        };

        rootPath = sourceId;
        if (project == nullptr)
        {
            program = parseSource (String (source), sourceId);
        }
        else
        {
            const auto main = String (mainOverride).isNotEmpty() ? String (mainOverride) : project->getMain();
            for (const auto& path : project->getSources())
            {
                const auto file = project->getFile().getParentDirectory().getChildFile (path);
                const auto overlay = options.sourceOverrides.find (file.getFullPathName());
                FileInputStream stream (file);
                if (overlay == options.sourceOverrides.end() && stream.failedToOpen())
                {
                    diagnostics.setSource ({}, file.getFullPathName());
                    diagnostics.addError ({}, "Cannot read project source");
                    return Result::fail (diagnostics.toString());
                }
                if (overlay == options.sourceOverrides.end() && stream.getTotalLength() > YdspInputLimits::maxSourceBytes)
                {
                    diagnostics.setSource ({}, file.getFullPathName());
                    diagnostics.addError ({}, "Source is too large");
                    return Result::fail (diagnostics.toString());
                }
                const auto text = overlay != options.sourceOverrides.end() ? overlay->second : stream.readEntireStreamAsString();
                auto part = parseSource (text, file.getFullPathName());
                if (part == nullptr || diagnostics.hasErrors())
                    return Result::fail (diagnostics.toString());
                int matches = 0;
                for (const auto& processor : part->processors)
                    matches += processor.name == main ? 1 : 0;
                for (const auto& graph : part->graphs)
                    matches += graph.name == main ? 1 : 0;
                if (matches > 1 || (matches == 1 && program != nullptr))
                {
                    diagnostics.addError ({ 1, 1, 1, 1 }, "Ambiguous project main '" + main + "'; use a unique processor or graph name");
                    return Result::fail (diagnostics.toString());
                }
                if (matches == 1)
                {
                    rootPath = file.getFullPathName();
                    if (bundleOutput != nullptr)
                        bundleOutput->sources.front().source = text;
                    program = std::move (part);
                }
            }
            if (program == nullptr)
            {
                diagnostics.setSource (options.sourceOverrides.contains (project->getFile().getFullPathName())
                                           ? options.sourceOverrides.at (project->getFile().getFullPathName())
                                           : project->getFile().loadFileAsString(),
                                       project->getFile().getFullPathName());
                diagnostics.addError ({ 1, 1, 1, 1 }, "Unknown project main processor or graph '" + main + "'");
                return Result::fail (diagnostics.toString());
            }
        }

        if (program == nullptr || diagnostics.hasErrors())
            return Result::fail (project != nullptr ? diagnostics.toString() : diagnostics.getItem (0).message);

        sourceIds.emplace (rootPath, "source-0");

        return Result::ok();
    }

    Result resolveImports()
    {
        // 2b. Resolve imports
        if (! program->imports.empty())
            ImportResolver (diagnostics, options, threadPool, bundleOutput, bundleInput, project, sourceIds).resolve (*program, importBasePath);

        return Result::ok();
    }

    /** Makes the main of a project, or of the bundle of one, the main graph of the program. */
    Result selectProjectMain()
    {
        if (project != nullptr || (bundleInput != nullptr && bundleInput->projectMain.isNotEmpty()))
        {
            std::unordered_set<String> names;
            const auto checkNames = [&] (const auto& declarations)
            {
                for (const auto& declaration : declarations)
                    if (! names.insert (declaration.name).second)
                        diagnostics.addError (declaration.location, "Duplicate processor or graph '" + declaration.name + "'");
            };
            checkNames (program->processors);
            checkNames (program->graphs);
            if (diagnostics.hasErrors())
                return Result::fail (diagnostics.toString());

            const auto main = project != nullptr
                                ? (String (mainOverride).isNotEmpty() ? String (mainOverride) : project->getMain())
                                : bundleInput->projectMain;
            const auto& metadata = project != nullptr ? project->getMetadata() : bundleInput->projectMetadata;
            YdspGraphDecl* selected = nullptr;
            for (auto& graph : program->graphs)
            {
                std::erase_if (graph.annotations, [] (const auto& item) { return item.first == "main"; });
                if (graph.name == main)
                    selected = &graph;
            }
            if (selected == nullptr)
            {
                const auto processor = std::find_if (program->processors.begin(), program->processors.end(),
                                                      [&] (const auto& item) { return item.name == main; });
                if (processor != program->processors.end())
                {
                    YdspGraphDecl graph;
                    graph.name = "$projectMain";
                    graph.location = processor->location;
                    graph.bodyKind = YdspGraphBodyKind::connections;
                    YdspNodeDecl node;
                    node.instanceName = "main";
                    node.processorName = main;
                    node.location = processor->location;
                    graph.nodes.push_back (std::move (node));
                    for (const auto& endpoint : processor->endpoints)
                        graph.expose (endpoint.isInput(), "main." + endpoint.name, endpoint.name, endpoint.location);
                    program->graphs.push_back (std::move (graph));
                    selected = &program->graphs.back();
                }
            }
            if (selected == nullptr)
            {
                if (project != nullptr)
                    diagnostics.setSource (options.sourceOverrides.contains (project->getFile().getFullPathName())
                                           ? options.sourceOverrides.at (project->getFile().getFullPathName())
                                           : project->getFile().loadFileAsString(),
                                       project->getFile().getFullPathName());
                diagnostics.addError ({ 1, 1, 1, 1 }, "Unknown project main processor or graph '" + main + "'");
                return Result::fail (diagnostics.toString());
            }
            selected->isImported = false;
            selected->annotations.emplace_back ("main", "");

            for (const auto* key : { "name", "author", "version", "license", "description" })
            {
                const auto& value = metadata[key];
                if (value.isVoid())
                    continue;
                std::erase_if (program->declares, [&] (const auto& item) { return item.key == key; });
                program->declares.push_back ({ key, value.toString(), { 1, 1, 1, 1, sourceId } });
            }
        }

        return Result::ok();
    }

    Result analyze()
    {
        // 3. Analyze
        YdspSemanticAnalyzer analyzer (diagnostics);
        analyzed = analyzer.analyze (std::move (program), ! validationOnly);
        if (analyzed == nullptr || diagnostics.hasErrors())
            return Result::fail (diagnostics.getItem (0).message);

        if (options.onGraphAnalyzed)
            options.onGraphAnalyzed (analyzed->graph);

        return Result::ok();
    }

    Result optimize()
    {
        // 4. Build + optimize IR
        YdspOptimizer optimizer (diagnostics);

        useNativeTier = options.optimizationTier != YdspOptimizationTier::baseline;

        const bool enableVectorization = useNativeTier && target.hasLoopTransforms && target.vectorWidth > 1;
        const auto schedule = enableVectorization ? options.loopSchedule : YdspLoopSchedule::automatic;
        enableUnrolling = useNativeTier && target.hasLoopTransforms && ! hasBitValueSet (schedule, YdspLoopSchedule::rolled);
        const bool enableReductionSplitting = fastMath && useNativeTier && target.hasLoopTransforms;

        // Only fast-math compilation may change an expression's evaluation order.
        // An explicit YDSP fma() remains a one-rounding operation in every tier.
        // Emulated, a contraction would cost more than the multiply and add it replaces.
        const bool enableContraction = fastMath && target.supportsFusedMultiplyAdd;
        optimizer.setContractionEnabled (enableContraction);
        optimizer.setFastMath (fastMath);
        optimizer.setTracingEnabled (options.enableTracing);
        optimizer.setTargetHasFusedMultiplyAdd (target.supportsFusedMultiplyAdd);
        optimizer.setTargetHasPackedFusedMultiplyAdd (target.supportsFusedMultiplyAdd && target.vectorWidth > 1);

        optimizer.setTargetHasVectorMath (target.hasVectorMath);
        optimizer.setTargetHasVectorRamp (target.hasVectorMath);

        optimizer.setVectorizationEnabled (enableVectorization);
        optimizer.setVectorWidth (target.vectorWidth);
        optimizer.setLoopSchedule (schedule);
        optimizer.setUnrollingEnabled (enableUnrolling);
        optimizer.setTapMirroringEnabled (generatedOutput != nullptr);
        optimizer.setLargeStateLocalityEnabled ((generatedOutput != nullptr && enableVectorization)
                                                || target.target == YdspNativeTarget::asimd
                                                || target.target == YdspNativeTarget::sse2
                                                || target.target == YdspNativeTarget::avx2);
        optimizer.setStateSectionSchedulingEnabled (options.optimizationTier == YdspOptimizationTier::aggressive);
        optimizer.setRoundedControlSpecializationEnabled (options.optimizationTier == YdspOptimizationTier::aggressive);
        optimizer.setReductionSplittingEnabled (enableReductionSplitting);

        if (options.emitOptimizationReport)
        {
            optimizationReport.loopSchedule = schedule;
            if (schedule != YdspLoopSchedule::automatic)
                optimizationReport.benchmarkDecision = "Loop schedule pinned by the caller";
            optimizationReport.vectorizationEnabled = enableVectorization;
            optimizationReport.unrollingEnabled = enableUnrolling;
            optimizationReport.reductionSplittingEnabled = enableReductionSplitting;
            optimizationReport.contractionEnabled = enableContraction;

            if (useNativeTier && ! target.hasLoopTransforms)
                optimizationReport.rejectedTransforms.add ("WASM SIMD lowering requires compiling with -msimd128");

            if (options.optimizationTier == YdspOptimizationTier::aggressive)
                optimizationReport.rejectedTransforms.add ("General loop versioning beyond settled controls and block-stable output selects, masked tails and e-graph rewrites require benchmark validation and are not enabled");
        }

        // Rebuild from the analyzed program: changing lane metadata in place
        // would leave the loop stride, peeled iterations and shuffles unchanged.
        for (int width = enableVectorization ? target.vectorWidth : 1;;)
        {
            ir = optimizer.build (*analyzed);
            if (ir == nullptr || diagnostics.hasErrors())
                return Result::fail (diagnostics.getItem (0).message);

            auto legal = Result::ok();
            for (const auto* functions : { &ir->kernels, &ir->eventHandlers })
                for (const auto& function : *functions)
                    if (legal.wasOk())
                        legal = optimizer.checkTarget (*function);

            if (legal.wasOk())
                break;
            if (width == 1)
            {
                diagnostics.addError ({}, legal.getErrorMessage());
                return legal;
            }

            width = width > 4 ? width / 2 : 1;
            optimizer.setVectorWidth (width);
            optimizer.setVectorizationEnabled (width > 1);
            optimizer.setTargetHasPackedFusedMultiplyAdd (width > 1 && target.supportsFusedMultiplyAdd);
            if (options.emitOptimizationReport)
            {
                optimizationReport.rejectedTransforms.add (legal.getErrorMessage() + "; retrying at width " + String (width));
                optimizationReport.vectorizationEnabled = width > 1;
            }
        }

        if (options.emitOptimizationReport)
        {
            const auto reportConditionals = [&] (const auto& functions)
            {
                for (const auto& function : functions)
                    if (function->hasGuardedControlFlow)
                        optimizationReport.rejectedTransforms.add ("Kernel '" + function->name + "': preserve short-circuit and memory-guard branches; restrict loop-invariant code motion to unconditional blocks");
            };
            reportConditionals (ir->kernels);
            reportConditionals (ir->eventHandlers);

            // Report the width the kernels were actually widened to, not the ISA's
            // capability: a kernel holding a SLEEF transcendental is capped at the
            // 4-lane vector-math width (see YdspOptimizer::runPasses), so the
            // selected-ISA width would overstate what a modal/oscillator kernel uses.
            int widestKernelWidth = 0;
            for (const auto& function : ir->kernels)
                if (function->vectorWidth > widestKernelWidth)
                    widestKernelWidth = function->vectorWidth;
            for (const auto& function : ir->eventHandlers)
                if (function->vectorWidth > widestKernelWidth)
                    widestKernelWidth = function->vectorWidth;

            if (widestKernelWidth > 0)
                optimizationReport.vectorWidth = widestKernelWidth;
        }

        // Missed-vectorization remarks: "why is this loop scalar?", as info
        // diagnostics, only when the optimization report was asked for - the same
        // opt-in that LLVM's -Rpass=loop-vectorize uses. The structured per-loop
        // outcome is always available through YdspKernelReport::loopVectorization.
        if (options.emitOptimizationReport && enableVectorization)
            for (const auto& kernel : ir->kernels)
                for (const auto& result : kernel->vectorizationResults)
                    if (! result.widened())
                        diagnostics.addInfo ({}, "kernel '" + kernel->name + "': " + result.describe());

        return Result::ok();
    }

    /** Emits the kernels for each target of a bundle, and keeps the diagnostics in it. */
    Result emitBundle()
    {
        const auto emitFunctions = [&] (auto&& emit)
        {
            for (const auto& kernel : ir->kernels)
                if (! emit (*kernel))
                    return false;
            for (const auto& handler : ir->eventHandlers)
                if (! emit (*handler))
                    return false;
            return true;
        };

        for (const auto& requested : bundleOptions->nativeTargets)
        {
            if (std::any_of (bundleOutput->nativeArtifacts.begin(), bundleOutput->nativeArtifacts.end(), [&] (const auto& item)
                             {
                return item.target == requested;
                }))
                continue;
            YdspBundle::NativeTarget artifact;
            artifact.target = requested;
            if (! emitFunctions ([&] (const YdspIrFunction& function)
                                 {
                auto result = YdspAsmJitCodegen::emit (requested, function, diagnostics, options.emitAssemblyListing);
                if (! result)
                    return false;
                artifact.kernels.push_back (std::move (result.getReference()));
                return true;
                }))
                return Result::fail ("Failed to emit native bundle target");

            const String os = requested.operatingSystem == YdspTargetOperatingSystem::macosTarget   ? "macos-"
                            : requested.operatingSystem == YdspTargetOperatingSystem::windowsTarget ? "windows-"
                                                                                                    : "linux-";
            bundleOutput->nativeTargets.add (os + (requested.architecture == YdspTargetArchitecture::arm64 ? "arm64" : "x64"));
            bundleOutput->nativeArtifacts.push_back (std::move (artifact));
        }

        if (bundleOptions->includeWasm && ! emitFunctions ([&] (const YdspIrFunction& function)
                                                           {
            auto bytes = YdspWasmCodegen::compile (function, diagnostics, options.emitAssemblyListing);
            if (bytes.empty() || diagnostics.hasErrors())
                return false;
            bundleOutput->wasmModules.push_back (std::move (bytes));
            return true;
            }))
            return Result::fail ("Failed to emit WebAssembly bundle target");

        if (bundleOutput->nativeArtifacts.empty() && bundleOutput->wasmModules.empty())
            return Result::fail ("A bundle must contain at least one target");

        for (const auto& file : bundleOutput->sources)
            bundleOutput->diagnostics.registerSource (file.id, file.source);
        for (int i = 0; i < diagnostics.getCount(); ++i)
        {
            auto item = diagnostics.getItem (i);
            if (const auto id = sourceIds.find (item.sourceId); id != sourceIds.end())
                item.sourceId = id->second;
            item.range.sourceId = item.sourceId;
            bundleOutput->diagnostics.add (std::move (item));
        }
        return Result::ok();
    }

    /** Finds the kernels a bundle has for this process, when the program comes from one. */
    Result findBundledKernels()
    {
        artifactIndex = 0;
#if ! YUP_WASM
        bundledTarget = nullptr;
        if (bundleInput != nullptr)
        {
            for (const auto& candidate : bundleInput->nativeArtifacts)
                if (candidate.target == YdspAsmJitCodegen::getNativeHostTarget())
                    bundledTarget = &candidate;
            if (bundledTarget == nullptr)
                return Result::fail ("Bundle has no native artifact for the current OS and architecture");
            if (bundledTarget->kernels.size() != ir->kernels.size() + ir->eventHandlers.size())
                return Result::fail ("Bundle kernel count does not match its source");
        }
#else
        if (bundleInput != nullptr && bundleInput->wasmModules.size() != ir->kernels.size() + ir->eventHandlers.size())
            return Result::fail ("Bundle has no compatible WebAssembly kernels");
#endif

        return Result::ok();
    }

    Result describeProgram()
    {
        // 5. Codegen: the kernels, and the description the graph is built from
        kernelOwner = std::make_unique<YdspCompiledKernelOwner>();

        description = describeGraph (analyzed->graph);
        description.traceSites = std::move (ir->traceSites);

        // ---- Compile one kernel per analyzed processor (node) ----
        if (useNativeTier && target.hasLoopTransforms && target.vectorWidth > 1 && bundleInput == nullptr)
        {
            for (const auto& node : analyzed->graph.nodes)
                if (node.voiceCount >= 4 && node.rateMultiplier == 1 && node.rateDivider == 1 && node.processor != nullptr)
                    polyphonicProcessors.insert (node.processor->name);
        }

        return Result::ok();
    }

    Result generateSource()
    {
        const auto generated = generateProgramSource (*analyzed, *ir, description, polyphonicProcessors, *generateOptions,
                                                      target, fastMath, enableUnrolling, diagnostics, *generatedOutput);

        if (generated.failed())
            return Result::fail (diagnostics.hasErrors() ? diagnostics.getItem (0).message : generated.getErrorMessage());

        if (options.emitOptimizationReport)
        {
            optimizationReport.generatedCodeSize = generatedOutput->kernelSource.getNumBytesAsUTF8();
            for (const auto& kernel : description.kernels)
                optimizationReport.vectorWidth = std::max (optimizationReport.vectorWidth, kernel.batchVoiceWidth);

            YdspOptimizer::buildReport (*ir, optimizationReport.executionReport);
            optimizationReport.executionReport.describeGraph (description);
        }

        return Result::ok();
    }

#if YUP_WASM
    // Compiles an IR function to a wasm module and registers it in the
    // current (main) JS realm; the graph keeps the bytes for re-registration
    // in other realms and owns the handle.
    YdspCompiledKernel compileWasmKernel (const YdspIrFunction& irFn, YdspDiagnostics& diag)
    {
        auto bytes = bundleInput != nullptr ? bundleInput->wasmModules[artifactIndex++] : YdspWasmCodegen::compile (irFn, diag, options.emitAssemblyListing);

        if (bytes.empty() || diag.hasErrors())
            return {};

        if (options.emitOptimizationReport)
            optimizationReport.generatedCodeSize += bytes.size();

        String errorMessage;
        const auto handle = YdspWasmRuntime::registerKernel (bytes.data(), bytes.size(), errorMessage);

        if (handle < 0)
        {
            diag.addError ({}, errorMessage);
            return {};
        }

        kernelOwner->wasmModules.push_back (std::move (bytes));
        kernelOwner->wasmHandles.push_back (handle);

        return YdspCompiledKernel (handle);
    }
#endif

    /** Compiles one kernel per analyzed processor, and the one that runs its voices together. */
    Result compileKernels()
    {
        for (const auto& kernel : ir->kernels)
        {
            auto info = describeKernel (*kernel);

#if YUP_WASM
            const auto compiledKernel = compileWasmKernel (*kernel, diagnostics);
#else
            size_t generatedCodeSize = 0;
            const auto compiledKernel = YdspCompiledKernel (bundledTarget != nullptr
                                                                ? YdspAsmJitCodegen::load (kernelOwner->runtime, bundledTarget->target, bundledTarget->kernels[artifactIndex++], diagnostics)
                                                                : YdspAsmJitCodegen::compile (kernelOwner->runtime, *kernel, diagnostics, &generatedCodeSize, options.emitAssemblyListing));

            if (options.emitOptimizationReport)
                optimizationReport.generatedCodeSize += generatedCodeSize;
#endif

            if (! compiledKernel.isValid())
                return Result::fail (diagnostics.getItem (0).message);

            info.function = static_cast<int> (kernelTable.size());
            kernelTable.push_back (compiledKernel);

            if (! kernel->isInit && polyphonicProcessors.count (kernel->name) != 0)
            {
                const auto procIt = std::find_if (analyzed->processors.begin(),
                                                  analyzed->processors.end(),
                                                  [&] (const YdspAnalyzedProcessor& p)
                {
                    return p.decl != nullptr && p.decl->name == kernel->name;
                });

                if (procIt != analyzed->processors.end())
                {
                    if (auto batchIr = buildCrossVoiceBatchIr (*procIt, analyzed->functions, *kernel, target, fastMath, enableUnrolling, options.loopSchedule))
                    {
                        YdspDiagnostics batchDiagnostics;
#if YUP_WASM
                        const auto batchKernel = compileWasmKernel (*batchIr, batchDiagnostics);
#else
                        size_t batchCodeSize = 0;
                        const auto batchKernel = YdspCompiledKernel (YdspAsmJitCodegen::compile (kernelOwner->runtime, *batchIr, batchDiagnostics, &batchCodeSize));

                        if (batchKernel.isValid() && options.emitOptimizationReport)
                            optimizationReport.generatedCodeSize += batchCodeSize;
#endif

                        if (batchKernel.isValid())
                        {
                            info.batchFunction = static_cast<int> (kernelTable.size());
                            kernelTable.push_back (batchKernel);
                            info.batchVoiceWidth = batchIr->vectorWidth;
                            info.batchAutomation = fastMath;
                            info.batchFloat32Scalars = kernel->float32Scalars;
                            info.batchInt32Scalars = kernel->int32Scalars;
                        }
                    }
                }
            }

            description.kernels.push_back (std::move (info));
        }

        return Result::ok();
    }

    /** Compiles one function per analyzed event handler. */
    Result compileEventHandlers()
    {
        for (const auto& handler : ir->eventHandlers)
        {
#if YUP_WASM
            auto handlerFn = compileWasmKernel (*handler, diagnostics);
#else
            size_t generatedCodeSize = 0;
            auto handlerFn = bundledTarget != nullptr
                               ? YdspCompiledKernel (ydspFnPtrCast<YdspEventHandlerFn> (YdspAsmJitCodegen::load (kernelOwner->runtime, bundledTarget->target, bundledTarget->kernels[artifactIndex++], diagnostics)))
                               : YdspCompiledKernel (YdspAsmJitCodegen::compileEventHandler (kernelOwner->runtime, *handler, diagnostics, &generatedCodeSize, options.emitAssemblyListing));

            if (options.emitOptimizationReport)
                optimizationReport.generatedCodeSize += generatedCodeSize;
#endif

            if (! handlerFn.isValid())
                return Result::fail (diagnostics.getItem (0).message);

            const auto shapeIndex = eventShapeIndex (handler->eventShape);

            if (shapeIndex < 0)
                continue; // `midi` is graph-scope only and has no handler

            const auto handlerIndex = static_cast<int> (kernelTable.size());
            kernelTable.push_back (handlerFn);

            registerEventHandler (description, *handler, shapeIndex, handlerIndex);
        }

        return Result::ok();
    }

    ResultValue<std::unique_ptr<YdspAudioGraph>> createGraph()
    {
        auto created = YdspAudioGraph::create (description, kernelTable, std::move (kernelOwner));

        if (created.failed())
            return makeResultValueFail (created.getErrorMessage());

        auto graph = std::move (created).getValue();
        YdspOptimizer::buildReport (*ir, graph->report);
        graph->diagnostics = diagnostics;

        return makeResultValueOk (std::move (graph));
    }

    //==============================================================================
    YdspDiagnostics& diagnostics;
    YdspOptimizationReport& optimizationReport;
    const YdspHostTargetInfo& hostTarget;

    const StringRef source;
    const YdspCompileOptions& options;
    const StringRef importBasePath;
    ThreadPool* const threadPool;
    YdspBundle* const bundleOutput;
    const YdspBundle* const bundleInput;
    const YdspBundleCompileOptions* const bundleOptions;
    const YdspProject* const project;
    const StringRef mainOverride;
    const bool validationOnly;
    YdspGeneratedSource* const generatedOutput;
    const YdspGenerateOptions* const generateOptions;

    // What the stages leave for the next ones
    YdspTargetSelection target;
    bool fastMath = false;

    String sourceId;
    String rootPath;
    std::unique_ptr<YdspProgram> program;
    std::unordered_map<String, String> sourceIds;
    std::unique_ptr<YdspAnalyzedProgram> analyzed;

    bool useNativeTier = false;
    bool enableUnrolling = false;
    std::unique_ptr<YdspIrProgram> ir;

    size_t artifactIndex = 0;
#if ! YUP_WASM
    const YdspBundle::NativeTarget* bundledTarget = nullptr;
#endif
    std::unique_ptr<YdspCompiledKernelOwner> kernelOwner;
    std::vector<YdspCompiledKernel> kernelTable;
    YdspGraphDescription description;
    std::unordered_set<String> polyphonicProcessors;
};

//==============================================================================

ResultValue<std::unique_ptr<YdspAudioGraph>> YdspCompiler::compileInternal (StringRef source, const YdspCompileOptions& options, StringRef importBasePath, ThreadPool* threadPool, YdspBundle* bundleOutput, const YdspBundle* bundleInput, const YdspBundleCompileOptions* bundleOptions, const YdspProject* project, StringRef mainOverride, bool validationOnly, YdspGeneratedSource* generatedOutput, const YdspGenerateOptions* generateOptions)
{
    pimpl->reset();
    if (project != nullptr)
        pimpl->projectSamples = project->getSamples();

    return Compilation (*pimpl, source, options, importBasePath, threadPool, bundleOutput, bundleInput, bundleOptions,
                        project, mainOverride, validationOnly, generatedOutput, generateOptions)
        .run();
}

} // namespace yup
