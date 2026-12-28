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

//==============================================================================

String YdspLoopBound::toString() const
{
    switch (kind)
    {
        case YdspLoopBoundKind::constant:
            return String (constant);
        case YdspLoopBoundKind::blockSize:
            return "blockSize";
        case YdspLoopBoundKind::blockSizeMinusConst:
            return "blockSize - " + String (constant);
        case YdspLoopBoundKind::blockSizePlusConst:
            return "blockSize + " + String (constant);
    }

    return "?";
}

//==============================================================================

const YdspAnalyzedProcessor* YdspAnalyzedProgram::findProcessor (const YdspProcessorDecl* decl) const
{
    for (const auto& processor : processors)
        if (processor.decl == decl)
            return &processor;

    return nullptr;
}

//==============================================================================

namespace
{

StringRef typeName (YdspValueType type)
{
    switch (type)
    {
        case YdspValueType::float32Type:
            return "float32";
        case YdspValueType::float64Type:
            return "float64";
        case YdspValueType::int32Type:
            return "int32";
        case YdspValueType::int64Type:
            return "int64";
        case YdspValueType::boolType:
            return "bool";
    }

    return "?";
}

struct IntrinsicInfo
{
    int minArgs;
    int maxArgs;
};

constexpr std::array<std::pair<const char*, IntrinsicInfo>, 47> intrinsicTable = { {
    { "readSample", { 2, 3 } },
    { "sampleFrames", { 1, 1 } },
    { "sampleChannels", { 1, 1 } },
    { "sampleSourceRate", { 1, 1 } },
    { "abs", { 1, 1 } },
    { "sqrt", { 1, 1 } },
    { "floor", { 1, 1 } },
    { "ceil", { 1, 1 } },
    { "rint", { 1, 1 } },
    { "sin", { 1, 1 } },
    { "cos", { 1, 1 } },
    { "tan", { 1, 1 } },
    { "asin", { 1, 1 } },
    { "acos", { 1, 1 } },
    { "atan", { 1, 1 } },
    { "sinh", { 1, 1 } },
    { "cosh", { 1, 1 } },
    { "tanh", { 1, 1 } },
    { "exp", { 1, 1 } },
    { "log", { 1, 1 } },
    { "log10", { 1, 1 } },
    { "sign", { 1, 1 } },
    { "pow", { 2, 2 } },
    { "min", { 2, 2 } },
    { "max", { 2, 2 } },
    { "fmod", { 2, 2 } },
    { "atan2", { 2, 2 } },
    { "dot", { 2, 2 } },
    { "clamp", { 3, 3 } },
    { "wrapIndex", { 2, 2 } },
    { "clampIndex", { 2, 2 } },
    { "lerp", { 3, 3 } },
    { "fma", { 3, 3 } },
    { "select", { 3, 3 } },
    { "asinh", { 1, 1 } },
    { "acosh", { 1, 1 } },
    { "atanh", { 1, 1 } },
    { "round", { 1, 1 } },
    { "copysign", { 2, 2 } },
    { "int", { 1, 1 } },
    { "int32", { 1, 1 } },
    { "int64", { 1, 1 } },
    { "float", { 1, 1 } },
    { "float32", { 1, 1 } },
    { "float64", { 1, 1 } },
    { "mem", { 1, 1 } },
    { "smooth", { 2, 2 } },
} };

struct ContextBuiltin
{
    const char* name;
    YdspValueType type;
    int offset;
};

constexpr ContextBuiltin contextBuiltins[] = {
    { "voiceIndex", YdspValueType::int32Type, YdspContextField::voiceIndex },
    { "sampleCount", YdspValueType::int32Type, YdspContextField::sampleCount },
    { "hostTempo", YdspValueType::float32Type, offsetof (YdspKernelTransport, hostTempo) },
    { "hostPlaying", YdspValueType::boolType, offsetof (YdspKernelTransport, hostPlaying) },
    { "hostRecording", YdspValueType::boolType, offsetof (YdspKernelTransport, hostRecording) },
    { "hostLooping", YdspValueType::boolType, offsetof (YdspKernelTransport, hostLooping) },
    { "hostLoopStart", YdspValueType::float64Type, offsetof (YdspKernelTransport, hostLoopStart) },
    { "hostLoopEnd", YdspValueType::float64Type, offsetof (YdspKernelTransport, hostLoopEnd) },
    { "hostPpq", YdspValueType::float64Type, offsetof (YdspKernelTransport, hostPpq) },
    { "hostBarStart", YdspValueType::float64Type, offsetof (YdspKernelTransport, hostBarStart) },
    { "hostBarCount", YdspValueType::int64Type, offsetof (YdspKernelTransport, hostBarCount) },
    { "hostTimeInSamples", YdspValueType::int64Type, offsetof (YdspKernelTransport, hostTimeInSamples) },
    { "hostNumerator", YdspValueType::int32Type, offsetof (YdspKernelTransport, hostNumerator) },
    { "hostDenominator", YdspValueType::int32Type, offsetof (YdspKernelTransport, hostDenominator) },
    { "hostHasPosition", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasPosition) },
    { "hostHasLoopPoints", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasLoopPoints) },
    { "hostHasTempo", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasTempo) },
    { "hostHasPpq", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasPpq) },
    { "hostHasBarStart", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasBarStart) },
    { "hostHasBarCount", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasBarCount) },
    { "hostHasTimeSignature", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasTimeSignature) },
    { "hostHasTimeInSamples", YdspValueType::boolType, offsetof (YdspKernelTransport, hostHasTimeInSamples) }
};

constexpr auto builtinConstants = []
{
    std::array<std::pair<const char*, YdspValueType>, 10 + std::size (contextBuiltins)> result = { {
        { "sampleFrames", YdspValueType::int32Type },
        { "sampleChannels", YdspValueType::int32Type },
        { "sampleSourceRate", YdspValueType::float32Type },
        { "sampleRate", YdspValueType::float32Type },
        { "samplePeriod", YdspValueType::float32Type },
        { "pi", YdspValueType::float32Type },
        { "e", YdspValueType::float32Type },
        { "blockSize", YdspValueType::int32Type },
        { "true", YdspValueType::boolType },
        { "false", YdspValueType::boolType },
    } };
    size_t i = 10;
    for (const auto& field : contextBuiltins)
        result[i++] = { field.name, field.type };
    return result;
}();

const IntrinsicInfo* findIntrinsic (StringRef name) noexcept
{
    for (const auto& [intrinsicName, info] : intrinsicTable)
        if (name == StringRef (intrinsicName))
            return &info;

    return nullptr;
}

YdspValueType toValueType (YdspPrimitiveType type)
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
            return YdspValueType::boolType;
        case YdspPrimitiveType::functionType:
        case YdspPrimitiveType::processorType:
            jassertfalse;
            break;
    }

    return YdspValueType::float32Type;
}
} // namespace

bool isIntrinsicName (StringRef name) noexcept
{
    return findIntrinsic (name) != nullptr;
}

//==============================================================================

YdspSemanticAnalyzer::YdspSemanticAnalyzer (YdspDiagnostics& diagnostics)
    : diagnostics (diagnostics)
{
}

void YdspSemanticAnalyzer::error (const YdspLocation& location, StringRef message)
{
    // A function that replaces an intrinsic is renamed with a trailing '$'.
    diagnostics.addError (location, String (message).replace ("$'", "'"));
}

bool YdspSemanticAnalyzer::canCoerce (YdspValueType from, YdspValueType to) const
{
    return from == to;
}

bool YdspSemanticAnalyzer::isImplicitlyConvertibleTo (YdspValueType from, YdspValueType to) const
{
    if (from == to)
        return true;

    if (from == YdspValueType::float32Type && to == YdspValueType::float64Type)
        return true;

    if (from == YdspValueType::int32Type && to == YdspValueType::int64Type)
        return true;

    if (isIntValueType (from) && isFloatValueType (to))
        return true;

    return false;
}

bool YdspSemanticAnalyzer::isAdaptableLiteral (const YdspExpr& expr) const
{
    if (expr.kind == YdspExprKind::intLiteral || expr.kind == YdspExprKind::floatLiteral)
        return true;

    if (expr.kind == YdspExprKind::unary && expr.op == YdspOperator::neg && ! expr.children.empty())
        return isAdaptableLiteral (*expr.children[0]);

    return false;
}

bool YdspSemanticAnalyzer::isAdaptableTo (const YdspExpr& expr, YdspValueType target) const
{
    if (! isAdaptableLiteral (expr))
        return false;

    const auto kind = (expr.kind == YdspExprKind::unary && ! expr.children.empty()) ? expr.children[0]->kind : expr.kind;

    if (kind == YdspExprKind::intLiteral)
        return isIntValueType (target) || isFloatValueType (target); // int literals adapt to int *and* float widths

    if (kind == YdspExprKind::floatLiteral)
        return isFloatValueType (target); // float literals never adapt to int

    return false;
}

std::optional<YdspValueType> YdspSemanticAnalyzer::unifyTypes (const YdspExpr& a, YdspValueType aType, const YdspExpr& b, YdspValueType bType) const
{
    if (aType == bType)
        return aType;

    if (isAdaptableTo (a, bType))
        return bType;

    if (isAdaptableTo (b, aType))
        return aType;

    return std::nullopt;
}

YdspConstValue YdspSemanticAnalyzer::constEvalDefault (const YdspExpr* expr, YdspPrimitiveType type) const
{
    int64_t literal = 0;
    if (isIntValueType (toValueType (type)) && expr != nullptr && tryIntegerLiteral (*expr, literal))
    {
        YdspConstValue out;
        out.type = toValueType (type);
        out.asInt = literal;
        return out;
    }

    const double raw = expr != nullptr ? constantValue (*expr) : 0.0;

    YdspConstValue out;
    out.type = toValueType (type);

    switch (out.type)
    {
        case YdspValueType::float32Type:
            out.asDouble = static_cast<double> (static_cast<float> (raw));
            break;
        case YdspValueType::float64Type:
            out.asDouble = raw;
            break;
        case YdspValueType::int32Type:
            out.asInt = static_cast<int64_t> (raw);
            break;
        case YdspValueType::int64Type:
            out.asInt = static_cast<int64_t> (raw);
            break;
        case YdspValueType::boolType:
            out.asBool = raw != 0.0;
            break;
    }

    return out;
}

bool YdspSemanticAnalyzer::addSymbol (const String& name, YdspSymbolInfo info, const YdspLocation& location)
{
    if (symbols.find (name) != symbols.end())
    {
        error (location, "Duplicate symbol '" + name + "'");
        return false;
    }

    symbols[name] = info;

    if (! localScopes.empty())
        localScopes.back().push_back (name);

    return true;
}

void YdspSemanticAnalyzer::pushLocalScope()
{
    localScopes.emplace_back();
}

void YdspSemanticAnalyzer::popLocalScope()
{
    for (const auto& name : localScopes.back())
        symbols.erase (name);

    localScopes.pop_back();
}

bool YdspSemanticAnalyzer::findSymbol (const String& name, YdspSymbolInfo& out) const
{
    const auto it = symbols.find (name);

    if (it == symbols.end())
        return false;

    out = it->second;
    return true;
}

bool YdspSemanticAnalyzer::tryIntegerLiteral (const YdspExpr& expr, int64_t& out) const
{
    if (expr.kind == YdspExprKind::intLiteral)
    {
        out = expr.integer;
        return true;
    }
    if (expr.kind == YdspExprKind::unary && expr.op == YdspOperator::neg
        && tryIntegerLiteral (*expr.children[0], out))
    {
        out = out == std::numeric_limits<int64_t>::min() ? std::numeric_limits<int64_t>::max() : -out;
        return true;
    }
    return false;
}

double YdspSemanticAnalyzer::constantValue (const YdspExpr& expr) const
{
    double value = 0.0;
    return tryConstantFold (expr, value) ? value : 0.0;
}

void YdspSemanticAnalyzer::validateConstantIndex (const YdspExpr& expr, int length)
{
    double value = 0.0;
    if (tryConstantFold (expr, value)
        && (! std::isfinite (value) || value < 0.0 || (length >= 0 && value >= length)))
        error (expr.location, "Constant array index is out of bounds");
}

bool YdspSemanticAnalyzer::tryConstantFold (const YdspExpr& expr, double& out) const
{
    int64_t integer = 0;
    if (tryIntegerLiteral (expr, integer))
    {
        out = static_cast<double> (integer);
        return true;
    }

    switch (expr.kind)
    {
        case YdspExprKind::intLiteral:
            out = static_cast<double> (expr.integer);
            return true;

        case YdspExprKind::floatLiteral:
            out = expr.number;
            return true;

        case YdspExprKind::boolLiteral:
            out = expr.flag ? 1.0 : 0.0;
            return true;

        case YdspExprKind::identifier:
        {
            if (expr.text == "pi")
                out = 3.14159265358979323846;
            else if (expr.text == "e")
                out = 2.71828182845904523536;
            else if (expr.text == "true")
                out = 1.0;
            else if (expr.text == "false")
                out = 0.0;
            else
            {
                const auto* constant = findConstant (expr.text, expr.location);

                if (constant == nullptr)
                    return false;

                if (isFloatValueType (constant->type))
                    out = constant->asDouble;
                else if (isIntValueType (constant->type))
                    out = static_cast<double> (constant->asInt);
                else
                    out = constant->asBool ? 1.0 : 0.0;
            }

            return true;
        }

        case YdspExprKind::unary:
        {
            if (expr.children.empty())
                return false;

            double operand = 0.0;

            if (! tryConstantFold (*expr.children[0], operand))
                return false;

            switch (expr.op)
            {
                case YdspOperator::neg:
                    out = -operand;
                    return true;
                case YdspOperator::notI:
                    out = static_cast<double> (~static_cast<int64_t> (operand));
                    return true;
                case YdspOperator::notL:
                    out = operand != 0.0 ? 0.0 : 1.0;
                    return true;
                default:
                    return false;
            }
        }

        case YdspExprKind::binary:
        {
            if (expr.children.size() != 2)
                return false;

            double lhs = 0.0, rhs = 0.0;

            if (! tryConstantFold (*expr.children[0], lhs) || ! tryConstantFold (*expr.children[1], rhs))
                return false;

            // Substituted int64 constants can differ below the precision of double.
            const auto compare = [&] (auto predicate)
            {
                decltype (integer) left = 0, right = 0;
                if (tryIntegerLiteral (*expr.children[0], left) && tryIntegerLiteral (*expr.children[1], right))
                    return predicate (left, right);
                return predicate (lhs, rhs);
            };

            switch (expr.op)
            {
                case YdspOperator::add:
                    out = lhs + rhs;
                    return true;
                case YdspOperator::sub:
                    out = lhs - rhs;
                    return true;
                case YdspOperator::mul:
                    out = lhs * rhs;
                    return true;
                case YdspOperator::div:
                    if (rhs == 0.0)
                        return false;
                    out = lhs / rhs;
                    return true;
                case YdspOperator::mod:
                    if (rhs == 0.0)
                        return false;
                    out = std::fmod (lhs, rhs);
                    return true;
                case YdspOperator::lt:
                    out = compare (std::less<> {});
                    return true;
                case YdspOperator::le:
                    out = compare (std::less_equal<> {});
                    return true;
                case YdspOperator::gt:
                    out = compare (std::greater<> {});
                    return true;
                case YdspOperator::ge:
                    out = compare (std::greater_equal<> {});
                    return true;
                case YdspOperator::eq:
                    out = compare (std::equal_to<> {});
                    return true;
                case YdspOperator::ne:
                    out = compare (std::not_equal_to<> {});
                    return true;
                case YdspOperator::andL:
                    out = lhs != 0.0 && rhs != 0.0;
                    return true;
                case YdspOperator::orL:
                    out = lhs != 0.0 || rhs != 0.0;
                    return true;
                case YdspOperator::bitAnd:
                    out = static_cast<double> (static_cast<int64_t> (lhs) & static_cast<int64_t> (rhs));
                    return true;
                case YdspOperator::bitOr:
                    out = static_cast<double> (static_cast<int64_t> (lhs) | static_cast<int64_t> (rhs));
                    return true;
                case YdspOperator::bitXor:
                    out = static_cast<double> (static_cast<int64_t> (lhs) ^ static_cast<int64_t> (rhs));
                    return true;
                case YdspOperator::shl:
                {
                    const auto shiftAmount = static_cast<int64_t> (rhs);
                    if (shiftAmount < 0 || shiftAmount >= 64)
                        return false;
                    out = static_cast<double> (static_cast<int64_t> (lhs) << shiftAmount);
                    return true;
                }
                case YdspOperator::shr:
                {
                    const auto shiftAmount = static_cast<int64_t> (rhs);
                    if (shiftAmount < 0 || shiftAmount >= 64)
                        return false;
                    out = static_cast<double> (static_cast<int64_t> (lhs) >> shiftAmount);
                    return true;
                }
                default:
                    return false;
            }
        }

        default:
            break;
    }

    return false;
}

bool YdspSemanticAnalyzer::resolveLoopBound (const YdspExpr& expr, YdspLoopBound& out) const
{
    if (expr.kind == YdspExprKind::intLiteral)
    {
        const auto value = expr.integer;

        if (value < 0 || value > std::numeric_limits<int32_t>::max())
            return false;

        out = { YdspLoopBoundKind::constant, static_cast<int> (value) };
        return true;
    }

    if (expr.kind == YdspExprKind::identifier && expr.text == "blockSize")
    {
        out = { YdspLoopBoundKind::blockSize, 0 };
        return true;
    }

    if (expr.kind == YdspExprKind::binary && expr.children.size() == 2)
    {
        const bool lhsIsBlockSize = expr.children[0]->kind == YdspExprKind::identifier && expr.children[0]->text == "blockSize";
        const bool rhsIsBlockSize = expr.children[1]->kind == YdspExprKind::identifier && expr.children[1]->text == "blockSize";

        if (expr.op == YdspOperator::sub && lhsIsBlockSize && expr.children[1]->kind == YdspExprKind::intLiteral)
        {
            const auto value = expr.children[1]->integer;

            if (value < 0 || value > std::numeric_limits<int32_t>::max())
                return false;

            out = { YdspLoopBoundKind::blockSizeMinusConst, static_cast<int> (value) };
            return true;
        }

        if (expr.op == YdspOperator::add && (lhsIsBlockSize || rhsIsBlockSize))
        {
            const auto& constSide = lhsIsBlockSize ? *expr.children[1] : *expr.children[0];

            if (constSide.kind == YdspExprKind::intLiteral)
            {
                const auto value = constSide.integer;

                if (value < 0 || value > std::numeric_limits<int32_t>::max())
                    return false;

                out = { YdspLoopBoundKind::blockSizePlusConst, static_cast<int> (value) };
                return true;
            }
        }
    }

    return false;
}

//==============================================================================

std::unique_ptr<YdspAnalyzedProgram> YdspSemanticAnalyzer::analyze (std::unique_ptr<YdspProgram> program, bool requireGraph, bool fuseGraph)
{
    jassert (program != nullptr);

    currentProcessorFunctions = nullptr;

    auto analyzed = std::make_unique<YdspAnalyzedProgram>();
    analyzed->ast = std::move (program);

    if (requireGraph && analyzed->ast->graphs.empty())
    {
        diagnostics.addError ({}, "The program must define at least one graph");
        return nullptr;
    }

    static constexpr std::array<const char*, 5> allowedDeclareKeys = {
        "name", "author", "version", "license", "description"
    };

    for (const auto& declare : analyzed->ast->declares)
    {
        const auto isAllowed = std::any_of (allowedDeclareKeys.begin(), allowedDeclareKeys.end(), [&] (const char* key)
        {
            return declare.key == key;
        });

        if (! isAllowed)
            diagnostics.addWarning (declare.location, "Unknown metadata key '" + declare.key + "'");
    }

    preprocessProgram (*analyzed->ast);
    analyzeEventShapes (*analyzed);

    if (diagnostics.hasErrors())
        return nullptr;

    analyzeProgramFunctions (*analyzed->ast, analyzed->functions);

    if (diagnostics.hasErrors())
        return nullptr;

    for (const auto& processorDecl : analyzed->ast->processors)
    {
        auto proc = analyzeProcessor (processorDecl, analyzed->customEventShapes);
        analyzed->processors.push_back (std::move (*proc));
    }

    if (diagnostics.hasErrors())
        return nullptr;

    if (! requireGraph && std::none_of (analyzed->ast->graphs.begin(), analyzed->ast->graphs.end(),
                                        [] (const auto& graph) { return ! graph.isImported; }))
        return analyzed;

    const int mainIndex = selectMainGraph (*analyzed->ast);

    if (mainIndex < 0)
        return nullptr;

    std::vector<int> graphOrder;

    if (! orderGraphsByDependency (*analyzed->ast, mainIndex, graphOrder) || diagnostics.hasErrors())
        return nullptr;

    std::vector<YdspAnalyzedGraph> analyzedGraphs (analyzed->ast->graphs.size());

    for (const int g : graphOrder)
    {
        auto& graphDecl = analyzed->ast->graphs[static_cast<size_t> (g)];

        auto gr = analyzeGraph (graphDecl, *analyzed);

        if (diagnostics.hasErrors())
            return nullptr;

        inlineSubgraphs (*gr, graphDecl, analyzedGraphs);

        // Only the flat graph exposes the actual channel dependencies and authored delays.
        if (! diagnostics.hasErrors())
            rebuildTopoOrder (*gr, graphDecl.location);

        if (diagnostics.hasErrors())
            return nullptr;

        analyzedGraphs[static_cast<size_t> (g)] = std::move (*gr);
    }

    analyzed->graph = std::move (analyzedGraphs[static_cast<size_t> (mainIndex)]);

    if (fuseGraph || ! analyzed->graph.feedbackGroup.empty())
    {
        fuseNodeChains (*analyzed, fuseGraph);

        if (diagnostics.hasErrors())
            return nullptr;
    }

    computeLatencyAndCompensate (analyzed->graph, analyzed->ast->graphs[static_cast<size_t> (mainIndex)].location);

    if (diagnostics.hasErrors())
        return nullptr;

    return analyzed;
}

} // namespace yup
