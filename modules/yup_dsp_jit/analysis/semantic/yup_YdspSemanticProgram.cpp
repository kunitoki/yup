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

bool constantExprMentionsFloat (const YdspExpr& expr)
{
    if (expr.kind == YdspExprKind::floatLiteral)
        return true;

    if (expr.kind == YdspExprKind::identifier && (expr.text == "pi" || expr.text == "e" || expr.text == "inf"))
        return true;

    for (const auto& child : expr.children)
        if (child != nullptr && constantExprMentionsFloat (*child))
            return true;

    return false;
}

/** The key of a constant in programConstants: an unqualified name belongs to the source that declares it. */
String constantKey (const String& name, const YdspLocation& location)
{
    return name.containsChar ('.') ? name : location.sourceId + ":" + name;
}

template <typename Decl>
const String* findAnnotation (const Decl& decl, StringRef key)
{
    for (const auto& [k, v] : decl.annotations)
        if (k == key)
            return &v;

    return nullptr;
}

void renameIdentifier (YdspExpr& expr, const String& from, const String& to)
{
    if (expr.kind == YdspExprKind::identifier && expr.text == from)
        expr.text = to;

    for (auto& child : expr.children)
        if (child != nullptr)
            renameIdentifier (*child, from, to);
}

void renameIdentifier (YdspStmt& stmt, const String& from, const String& to)
{
    ydspForEachSubExpr (stmt, [&] (YdspExpr& expr) { renameIdentifier (expr, from, to); });

    for (auto* child : { stmt.thenStmt.get(), stmt.elseStmt.get(), stmt.body.get() })
        if (child != nullptr)
            renameIdentifier (*child, from, to);

    for (auto& child : stmt.children)
        if (child != nullptr)
            renameIdentifier (*child, from, to);
}

void renameCalls (YdspExpr& expr, const std::unordered_set<String>& names)
{
    if (expr.kind == YdspExprKind::call && names.contains (expr.text))
        expr.text += "$";

    ydspForEachSubExpr (expr, [&] (YdspExpr& child) { renameCalls (child, names); });
}

void renameCalls (YdspStmt& stmt, const std::unordered_set<String>& names)
{
    ydspForEachSubExpr (stmt, [&] (YdspExpr& expr) { renameCalls (expr, names); });
    ydspForEachSubStmt (stmt, [&] (YdspStmt& child) { renameCalls (child, names); });
}

void renameCalls (const std::vector<YdspStmtPtr>& body, const std::unordered_set<String>& names)
{
    for (const auto& stmt : body)
        if (stmt != nullptr)
            renameCalls (*stmt, names);
}

/** Renames the functions named like an intrinsic with their calls: they replace the intrinsic where they
    are visible, and every later stage takes the name of an intrinsic for the intrinsic. */
void renameIntrinsicOverrides (YdspProgram& program)
{
    const auto renameDeclarations = [] (std::vector<YdspFuncDecl>& functions, std::unordered_set<String>& names)
    {
        for (auto& function : functions)
            if (isIntrinsicName (function.name))
            {
                names.insert (function.name);
                function.name += "$";
            }
    };

    // The declarations of imported files are qualified, those of the main one are not.
    std::unordered_set<String> mainNames;
    renameDeclarations (program.functions, mainNames);
    for (auto& function : program.functions)
        if (! function.name.containsChar ('.'))
            renameCalls (function.body, mainNames);

    for (auto& processor : program.processors)
    {
        auto names = processor.name.containsChar ('.') ? std::unordered_set<String>() : mainNames;
        renameDeclarations (processor.functions, names);
        if (names.empty())
            continue;

        for (auto& function : processor.functions)
            renameCalls (function.body, names);
        for (auto& state : processor.states)
            for (auto& initializer : state.initializers)
                renameCalls (*initializer, names);
        if (processor.process != nullptr)
            renameCalls (processor.process->body, names);
        if (processor.init != nullptr)
            renameCalls (processor.init->body, names);
        for (auto& handler : processor.eventHandlers)
            renameCalls (handler.body, names);
    }
}

void validateDiscreteValuesAnnotation (const YdspEndpointDecl& endpoint, YdspDiagnostics& diagnostics)
{
    const auto* annotation = findAnnotation (endpoint, "values");

    if (annotation == nullptr)
        return;

    if (endpoint.kind != YdspEndpointKind::inputParameter)
    {
        diagnostics.addError (endpoint.location, "[[ values ]] is only valid on an 'input parameter' parameter");
        return;
    }

    int meaningful = 0;

    for (const auto& token : StringArray::fromTokens (*annotation, ",", ""))
        if (token.trim().isNotEmpty())
            ++meaningful;

    if (meaningful < 2)
        diagnostics.addError (endpoint.location, "[[ values ]] requires a list of at least two labels, but is '{ " + *annotation + " }'");
}

void validateStreamChannelCount (const YdspEndpointDecl& endpoint, YdspDiagnostics& diagnostics)
{
    if (endpoint.channelCountExpr != nullptr)
        return diagnostics.addError (endpoint.location, "Channel count expressions are only available on graph streams; processor streams are mono-only");

    if ((endpoint.kind != YdspEndpointKind::inputStream && endpoint.kind != YdspEndpointKind::outputStream)
        || endpoint.channelCount == 1)
        return;

    diagnostics.addError (endpoint.location,
                          "Stream '" + endpoint.name + "' declares " + String (endpoint.channelCount)
                              + " channels, but processor streams are mono-only");
}

void expandStreamBuses (YdspGraphDecl& graph, YdspDiagnostics& diagnostics)
{
    size_t extra = 0;
    for (const auto& ep : graph.endpoints)
    {
        if (ep.channelCount == 1 || (ep.kind != YdspEndpointKind::inputStream && ep.kind != YdspEndpointKind::outputStream))
            continue;

        if (ep.channelCount < 2 || ep.channelCount > YdspInputLimits::maxGraphWidth)
            return diagnostics.addError (ep.location, "Stream channel count must be between 1 and 256");

        extra += static_cast<size_t> (ep.channelCount - 1);
        if (extra + graph.endpoints.size() > YdspInputLimits::maxGraphConnections)
            return diagnostics.addError (ep.location, "Graph exceeds the expanded endpoint limit");

        if (! graph.streamWidths.emplace (ep.name, ep.channelCount).second)
            return diagnostics.addError (ep.location, "Duplicate stream bus '" + ep.name + "'");
    }

    if (extra == 0)
        return;

    for (const auto& ep : graph.endpoints)
        if (graph.streamWidths.count (ep.name) != 0
            && (ep.channelCount == 1 || (ep.kind != YdspEndpointKind::inputStream && ep.kind != YdspEndpointKind::outputStream)))
            return diagnostics.addError (ep.location, "Duplicate stream bus '" + ep.name + "'");

    std::vector<YdspEndpointDecl> expanded;
    expanded.reserve (graph.endpoints.size() + extra);
    for (auto& ep : graph.endpoints)
    {
        if (graph.streamWidths.count (ep.name) == 0)
        {
            expanded.push_back (std::move (ep));
            continue;
        }

        for (int i = 0; i < ep.channelCount; ++i)
        {
            auto& channel = expanded.emplace_back();
            channel.kind = ep.kind;
            channel.type = ep.type;
            channel.location = ep.location;
            channel.name = ep.name + "[" + String (i) + "]";
            channel.annotations = ep.annotations;
        }
    }
    graph.endpoints = std::move (expanded);
}

void validateEndpointAnnotationKeys (const YdspEndpointDecl& endpoint, YdspDiagnostics& diagnostics, bool graphEndpoint)
{
    static constexpr std::array<const char*, 11> allowedEndpointKeys = {
        "name", "min", "max", "values", "init", "smoothing", "unit", "step", "style", "mid", "bipolar"
    };

    bool hasAggregate = false;
    for (const auto& [key, value] : endpoint.annotations)
    {
        if (key == "aggregate")
        {
            if (graphEndpoint || endpoint.kind != YdspEndpointKind::outputParameter
                || (endpoint.type != YdspPrimitiveType::float32Type && endpoint.type != YdspPrimitiveType::float64Type))
                diagnostics.addError (endpoint.location, "[[ aggregate ]] requires a processor output parameter of type float or float64");
            else if (hasAggregate)
                diagnostics.addError (endpoint.location, "Duplicate 'aggregate' annotation on '" + endpoint.name + "'");
            else if (value != "last" && value != "peak" && value != "sum")
                diagnostics.addError (endpoint.location, "Unknown aggregate policy '" + value + "' (expected 'last', 'peak' or 'sum')");

            hasAggregate = true;
            continue;
        }

        const auto isAllowed = std::any_of (allowedEndpointKeys.begin(), allowedEndpointKeys.end(), [&] (const char* allowedKey)
        {
            return key == allowedKey;
        });

        if (! isAllowed)
            diagnostics.addWarning (endpoint.location,
                                    "Unknown endpoint annotation '" + key + "' on '" + endpoint.name
                                        + "' (expected 'name', 'min', 'max', 'values', 'init', 'smoothing', 'unit', 'step', 'style', 'mid', 'bipolar' or 'aggregate')");
    }
}

} // namespace

//==============================================================================

void YdspSemanticAnalyzer::preprocessProgram (YdspProgram& program)
{
    if (! program.imports.empty())
        mainSourceId = program.imports.front().location.sourceId;

    resolveProgramConstants (program);

    if (diagnostics.hasErrors())
        return;

    // Bind type names before substituting value identifiers in graph expressions.
    specializeDeclarations (program);
    if (diagnostics.hasErrors())
        return;

    if (! programConstants.empty())
        for (auto& function : program.functions)
            substituteConstants (function.body);

    for (auto& processor : program.processors)
    {
        for (const auto& [name, value] : processor.constants)
        {
            const auto [it, inserted] = programConstants.try_emplace (constantKey (name, processor.location));
            if (! inserted)
            {
                error (processor.location, "Processor parameter '" + name + "' redeclares the program constant '" + name + "'");
                return;
            }
            auto& constant = it->second;
            constant.type = YdspValueType::int32Type;
            constant.asInt = value;
        }

        typeScope = processor.typeParameter.isNotEmpty() ? &processor : nullptr;
        if (! programConstants.empty() || typeScope != nullptr)
        {
            const auto resolve = [&] (YdspPrimitiveType& type)
            {
                if (type == YdspPrimitiveType::processorType)
                    type = processor.typeArgument;
            };
            for (auto& endpoint : processor.endpoints)
            {
                resolve (endpoint.type);
                if (endpoint.defaultValue != nullptr)
                    substituteConstants (*endpoint.defaultValue);
            }

            for (auto& structure : processor.structs)
                for (auto& field : structure.fields)
                    resolve (field.type);

            for (auto& state : processor.states)
            {
                resolve (state.type);
                for (auto& initializer : state.initializers)
                    substituteConstants (*initializer);
            }

            for (auto& function : processor.functions)
            {
                for (auto& param : function.params)
                    resolve (param.second);
                resolve (function.returnType);
                for (auto& type : function.tupleTypes)
                    resolve (type);
                substituteConstants (function.body);
            }

            if (processor.process != nullptr)
                substituteConstants (processor.process->body);

            if (processor.init != nullptr)
                substituteConstants (processor.init->body);

            for (auto& handler : processor.eventHandlers)
                substituteConstants (handler.body);
        }
        typeScope = nullptr;

        resolveStateArraySizes (processor);
        for (const auto& constant : processor.constants)
            programConstants.erase (constantKey (constant.first, processor.location));
        substituteArraySizeCalls (processor);
    }

    resolveStaticStatementsAndCheckShadowing (program);
    if (diagnostics.hasErrors())
        return;

    renameIntrinsicOverrides (program);

    for (auto& processor : program.processors)
    {
        applyInitAnnotationDefaults (processor.endpoints);
        applySmoothingAnnotations (processor);

        for (const auto& endpoint : processor.endpoints)
        {
            validateDiscreteValuesAnnotation (endpoint, diagnostics);
            validateStreamChannelCount (endpoint, diagnostics);
            validateEndpointAnnotationKeys (endpoint, diagnostics, false);
        }
    }

    for (auto& graph : program.graphs)
    {
        applyInitAnnotationDefaults (graph.endpoints);

        for (const auto& endpoint : graph.endpoints)
        {
            if (findAnnotation (endpoint, "smoothing") != nullptr)
                error (endpoint.location, "[[ smoothing ]] is not available on a graph endpoint (annotate the processor's parameter instead)");

            validateDiscreteValuesAnnotation (endpoint, diagnostics);
            validateEndpointAnnotationKeys (endpoint, diagnostics, true);
        }

        if (std::none_of (graph.connections.begin(), graph.connections.end(), [] (const auto& edge) { return edge.exposedEndpoint >= 0; }))
            expandStreamBuses (graph, diagnostics);
    }

    if (diagnostics.hasErrors())
        return;

    for (auto& processor : program.processors)
        lowerStateInitializers (processor);
}

//==============================================================================

std::optional<int64_t> YdspSemanticAnalyzer::evaluateRoutingExpression (const YdspExpr& expr, const char* what)
{
    if (expr.kind == YdspExprKind::intLiteral)
        return expr.integer;

    if (const auto name = dottedPathOf (expr); name.isNotEmpty())
    {
        const auto* constant = findConstant (name, expr.location);
        if (constant == nullptr)
            error (expr.location, "Unknown program constant or graph parameter '" + name + "' used for " + String (what).toLowerCase());
        else if (! isIntValueType (constant->type))
            error (expr.location, String (what) + " '" + name + "' requires an integer program constant or graph parameter");
        else
            return constant->asInt;
        return {};
    }

    // Check each operand as int32 and widen the operation, including INT32_MIN / -1.
    const auto operand = [&] (size_t i) -> std::optional<int64_t>
    {
        const auto& child = *expr.children[i];
        const auto result = evaluateRoutingExpression (child, what);
        if (result && (*result < std::numeric_limits<int32>::min() || *result > std::numeric_limits<int32>::max()))
        {
            error (child.location, String (what) + " expression has an int32 overflow");
            return {};
        }
        return result;
    };

    if (expr.kind == YdspExprKind::unary && expr.op == YdspOperator::neg)
    {
        if (expr.children.front()->kind == YdspExprKind::intLiteral)
        {
            int64_t literal = 0;
            if (tryIntegerLiteral (expr, literal))
                return literal;
        }
        if (const auto arg = operand (0))
            return -*arg;
        return {};
    }

    if (expr.kind == YdspExprKind::binary)
    {
        const auto a = operand (0);
        const auto b = operand (1);
        if (! a || ! b)
            return {};
        if ((expr.op == YdspOperator::div || expr.op == YdspOperator::mod) && *b == 0)
        {
            error (expr.location, String (what) + " expression contains division by zero");
            return {};
        }
        switch (expr.op)
        {
            case YdspOperator::add: return *a + *b;
            case YdspOperator::sub: return *a - *b;
            case YdspOperator::mul: return *a * *b;
            case YdspOperator::div: return *a / *b;
            case YdspOperator::mod: return *a % *b;
            default: break;
        }
    }

    error (expr.location, String (what) + " requires a compile-time integer expression using +, -, *, / or %");
    return {};
}

void YdspSemanticAnalyzer::specializeDeclarations (YdspProgram& program)
{
    using Arguments = std::pair<YdspPrimitiveType, std::vector<std::pair<String, int>>>;
    using Variants = std::map<size_t, std::map<Arguments, String>>;
    std::unordered_map<String, size_t> templates;
    for (size_t i = 0; i < program.processors.size(); ++i)
        if (program.processors[i].isParameterized())
            templates.emplace (program.processors[i].name, i);
    std::unordered_map<String, size_t> graphTemplates;
    for (size_t i = 0; i < program.graphs.size(); ++i)
        if (program.graphs[i].isParameterized() && findGraphIndex (program, program.graphs[i].name) == static_cast<int> (i))
            graphTemplates.emplace (program.graphs[i].name, i);

    Variants variants, graphVariants;
    size_t extra = 0, extraGraphs = 0;
    const auto bind = [&] (const YdspGraphDecl& parent, String& target, auto& overrides, const YdspLocation& location, bool allowGraph)
    {
        const auto found = templates.find (target);
        const auto graph = allowGraph ? graphTemplates.find (target) : graphTemplates.end();
        if (found == templates.end() && graph == graphTemplates.end())
            return;
        const bool isGraph = graph != graphTemplates.end();
        const auto index = isGraph ? graph->second : found->second;
        const auto* processor = isGraph ? nullptr : &program.processors[index];
        const auto& defaults = isGraph ? program.graphs[index].constants : processor->constants;
        const auto defaultType = isGraph ? program.graphs[index].typeArgument : processor->typeArgument;
        const auto& typeParameter = isGraph ? program.graphs[index].typeParameter : processor->typeParameter;
        Arguments args { defaultType, defaults };
        auto& [type, constants] = args;
        std::unordered_set<String> assigned;
        std::erase_if (overrides, [&] (const auto& item)
        {
            const auto& [name, expr] = item;
            const auto param = std::find_if (constants.begin(), constants.end(), [&] (const auto& arg) { return arg.first == name; });
            const bool isType = name == typeParameter;
            if (param == constants.end() && ! isType)
                return false;
            if (! assigned.insert (name).second)
                error (location, String (isGraph ? "Duplicate override for graph parameter '" : "Duplicate override for processor parameter '") + name + "'");
            else if (isType)
            {
                std::optional<YdspPrimitiveType> chosen;
                if (expr != nullptr && expr->kind == YdspExprKind::identifier)
                    chosen = expr->text == parent.typeParameter ? parent.typeArgument : primitiveTypeNamed (expr->text);
                if (chosen.has_value())
                    type = *chosen;
                else
                    error (location, String (isGraph ? "Graph" : "Processor") + " type parameter '" + name + "' requires a primitive type");
            }
            else
            {
                if (expr != nullptr && ! programConstants.empty())
                    substituteConstants (*expr);
                if (expr == nullptr || expr->kind != YdspExprKind::intLiteral || expr->integer < 0 || expr->integer > std::numeric_limits<int32>::max())
                    error (location, String (isGraph ? "Graph" : "Processor") + " constant '" + name + "' requires a non-negative int32 literal, integer program constant or graph parameter");
                else
                    param->second = static_cast<int> (expr->integer);
            }
            return true;
        });

        auto& instances = (isGraph ? graphVariants : variants)[index];
        if (const auto existing = instances.find (args); existing != instances.end())
        {
            target = existing->second;
            return;
        }
        auto& count = isGraph ? extraGraphs : extra;
        if (! instances.empty() && count >= 64)
        {
            error (location, String ("Program exceeds the limit of 64 additional ") + (isGraph ? "graph" : "processor") + " specializations");
            return;
        }
        if (! instances.empty())
            ++count;
        if (type != defaultType || constants != defaults)
            target += "$" + String (static_cast<int> (instances.size()));
        instances.emplace (std::move (args), target);
    };

    const auto resolveGraphInteger = [&] (const auto& expression, int& value, const char* what = "Graph index", int minimum = 0)
    {
        if (expression == nullptr)
            return;

        const auto result = evaluateRoutingExpression (*expression, what);
        if (! result)
            return;
        const int maximum = YdspInputLimits::maxGraphWidth - 1 + minimum;
        if (*result < minimum || *result > maximum)
        {
            const bool overflow = *result < std::numeric_limits<int32>::min() || *result > std::numeric_limits<int32>::max();
            error (expression->location, String (what) + (overflow ? " (int32 overflow)" : "") + " must be between " + String (minimum) + " and " + String (maximum));
        }
        else
            value = static_cast<int> (*result);
    };

    const auto bindChildren = [&] (YdspGraphDecl& graph)
    {
        for (const auto& [name, value] : graph.constants)
        {
            const auto [it, inserted] = programConstants.try_emplace (constantKey (name, graph.location));
            if (! inserted)
            {
                error (graph.location, "Duplicate or conflicting graph parameter '" + name + "'");
                return;
            }
            it->second.type = YdspValueType::int32Type;
            it->second.asInt = value;
        }

        for (auto& endpoint : graph.endpoints)
        {
            if (endpoint.type == YdspPrimitiveType::processorType)
                endpoint.type = graph.typeArgument;
            resolveGraphInteger (endpoint.channelCountExpr, endpoint.channelCount, "Stream channel count", 1);
        }
        for (auto& node : graph.nodes)
            resolveGraphInteger (node.arraySizeExpr, node.arraySize, "The node array size", 1);
        for (auto& edge : graph.connections)
        {
            resolveGraphInteger (edge.sourceIndices.node, edge.sourceIndex);
            resolveGraphInteger (edge.sourceIndices.channel, edge.sourceChannel);
            resolveGraphInteger (edge.destIndices.node, edge.destIndex);
            resolveGraphInteger (edge.destIndices.channel, edge.destChannel);
        }

        if (graph.algebraRoot == nullptr && templates.empty() && graphTemplates.empty() && programConstants.empty())
            return;

        std::unordered_set<String> nodes;
        for (auto& node : graph.nodes)
        {
            nodes.insert (node.instanceName);
            bind (graph, node.processorName, node.overrides, node.location, true);
        }
        const auto visit = [&] (auto&& self, YdspExpr& expr) -> void
        {
            if (expr.kind == YdspExprKind::graphLeaf && ! expr.children.empty())
            {
                int index = -1;
                resolveGraphInteger (expr.children.front(), index);
                expr.text += "[" + String (index) + "]";
                expr.children.clear();
                return;
            }
            if (expr.kind == YdspExprKind::graphLeaf && ! nodes.contains (expr.text))
                bind (graph, expr.text, expr.overrides, expr.location, false);
            for (auto& child : expr.children)
                if (child != nullptr)
                    self (self, *child);
        };
        if (graph.algebraRoot != nullptr)
            visit (visit, *graph.algebraRoot);

        if (! programConstants.empty())
        {
            for (auto& endpoint : graph.endpoints)
                if (endpoint.defaultValue != nullptr)
                    substituteConstants (*endpoint.defaultValue);

            for (auto& node : graph.nodes)
                for (auto& [name, valueExpr] : node.overrides)
                    if (valueExpr != nullptr)
                        substituteConstants (*valueExpr);

            if (graph.algebraRoot != nullptr)
                substituteConstants (*graph.algebraRoot);
        }
        for (const auto& constant : graph.constants)
            programConstants.erase (constantKey (constant.first, graph.location));
    };

    if (graphTemplates.empty() || std::none_of (program.graphs.begin(), program.graphs.end(), [] (const auto& graph) { return ! graph.isImported; }))
    {
        for (auto& graph : program.graphs)
            bindChildren (graph);
    }
    else
    {
        // Check cycles on the original names. Visit all parents before cloning a child,
        // so only argument sets actually requested by the entry graph are expanded.
        std::vector<int> order;
        const int main = selectMainGraph (program);
        if (main < 0 || ! orderGraphsByDependency (program, main, order))
            return;
        for (auto it = order.rbegin(); it != order.rend(); ++it)
        {
            if (diagnostics.hasErrors())
                return;
            const auto index = static_cast<size_t> (*it);
            const auto& instances = graphVariants[index];
            if (! instances.empty())
            {
                for (auto variant = std::next (instances.begin()); variant != instances.end(); ++variant)
                {
                    auto copy = program.graphs[index].clone();
                    copy.name = variant->second;
                    std::tie (copy.typeArgument, copy.constants) = variant->first;
                    bindChildren (copy);
                    program.graphs.push_back (std::move (copy));
                }
                program.graphs[index].name = instances.begin()->second;
                std::tie (program.graphs[index].typeArgument, program.graphs[index].constants) = instances.begin()->first;
            }
            bindChildren (program.graphs[index]);
        }
    }
    if (diagnostics.hasErrors())
        return;

    // Reuse the original declaration for one variant; never emit an unused default.
    program.processors.reserve (program.processors.size() + extra);
    for (const auto& [index, instances] : variants)
    {
        auto& original = program.processors[index];
        for (auto it = std::next (instances.begin()); it != instances.end(); ++it)
        {
            auto copy = original.clone();
            copy->name = it->second;
            std::tie (copy->typeArgument, copy->constants) = it->first;
            program.processors.push_back (std::move (*copy));
        }
        original.name = instances.begin()->second;
        std::tie (original.typeArgument, original.constants) = instances.begin()->first;
    }
}

void YdspSemanticAnalyzer::resolveProgramConstants (YdspProgram& program)
{
    std::unordered_set<String> enumNames, memberNames;
    for (const auto& decl : program.enums)
    {
        if (! enumNames.insert (decl.name).second)
            error (decl.location, "Duplicate enum '" + decl.name + "'");

        std::unordered_set<int32> values;
        for (const auto& member : decl.members)
        {
            const auto name = decl.name + "." + member.name;
            memberNames.insert (name);
            YdspConstValue value;
            value.type = YdspValueType::int32Type;
            value.asInt = member.value;
            if (! programConstants.emplace (constantKey (decl.name, decl.location) + "." + member.name, value).second)
                error (member.location, "Duplicate enum member '" + name + "'");
            if (! values.insert (member.value).second)
                error (member.location, "Duplicate value in enum '" + decl.name + "'");
        }
    }

    for (auto& constant : program.constants)
    {
        const auto key = constantKey (constant.name, constant.location);
        if (enumNames.contains (constant.name) || memberNames.contains (constant.name) || programConstants.find (key) != programConstants.end())
        {
            error (constant.location, "Duplicate program constant '" + constant.name + "'");
            continue;
        }

        if (constant.value == nullptr)
            continue;

        substituteConstants (*constant.value);

        int64_t integer = 0;
        if (tryIntegerLiteral (*constant.value, integer))
        {
            YdspConstValue value;
            value.type = integer >= std::numeric_limits<int32_t>::min() && integer <= std::numeric_limits<int32_t>::max()
                             ? YdspValueType::int32Type : YdspValueType::int64Type;
            value.asInt = integer;
            programConstants[key] = value;
            continue;
        }

        double folded = 0.0;

        if (! tryConstantFold (*constant.value, folded))
        {
            error (constant.location,
                   "The value of program constant '" + constant.name + "' is not a compile-time constant");
            continue;
        }

        YdspConstValue value;

        const bool isInteger = ! constantExprMentionsFloat (*constant.value)
                            && folded == std::floor (folded)
                            && std::abs (folded) < 9.0e15;
        if (isInteger)
        {
            value.type = YdspValueType::int32Type;
            value.asInt = static_cast<int64_t> (folded);
        }
        else
        {
            value.type = YdspValueType::float32Type;
            value.asDouble = folded;
        }

        programConstants[key] = value;
    }
}

//==============================================================================

void YdspSemanticAnalyzer::resolveStaticStatementsAndCheckShadowing (YdspProgram& program)
{
    constexpr int maxStaticIterations = 256;
    constexpr int maxStaticNodes = 16384;
    size_t remainingNodes = maxStaticNodes;

    // Charge the entire cloned subtree, even branches later discarded by static if.
    const auto nodeCount = [] (auto&& self, const auto& node) -> size_t
    {
        size_t count = 1;
        const auto add = [&] (const auto& child) { count += self (self, child); };
        ydspForEachSubExpr (node, add);
        if constexpr (std::is_same_v<std::decay_t<decltype (node)>, YdspStmt>)
            ydspForEachSubStmt (node, add);
        return count;
    };

    std::unordered_set<String> enumNames;
    for (const auto& decl : program.enums)
        enumNames.insert (constantKey (decl.name, decl.location));

    std::unordered_set<String> localConstants;
    String parameterKind = "processor";
    const auto check = [&] (const String& name, const YdspLocation& location, StringRef what)
    {
        const auto key = constantKey (name, location);
        if (programConstants.find (key) != programConstants.end())
            error (location, String (what) + " '" + name + "' redeclares the program constant '" + name + "'");
        if (enumNames.contains (key))
            error (location, String (what) + " '" + name + "' redeclares an enum");
        if (localConstants.contains (name))
            error (location, String (what) + " '" + name + "' redeclares a " + parameterKind + " constant");
    };

    std::function<void (YdspStmt&)> checkStatement;
    checkStatement = [&] (YdspStmt& stmt)
    {
        while (stmt.isStaticIf)
        {
            double condition = 0.0;
            if (stmt.cond == nullptr || ! tryConstantFold (*stmt.cond, condition))
            {
                error (stmt.location, "The static if condition must be a compile-time constant");
                return;
            }

            auto selected = std::move (condition != 0.0 ? stmt.thenStmt : stmt.elseStmt);
            // Keep the branch scope even for an unbraced local declaration.
            if (selected != nullptr && selected->kind != YdspStmtKind::localDecl)
                stmt = std::move (*selected);
            else
            {
                YdspStmt block;
                block.location = stmt.location;
                if (selected != nullptr)
                    block.children.push_back (std::move (selected));
                stmt = std::move (block);
            }
        }

        if (stmt.kind == YdspStmtKind::localDecl)
        {
            if (stmt.tupleNames.empty())
                check (stmt.name, stmt.location, "Local");
            for (const auto& name : stmt.tupleNames)
                check (name, stmt.location, "Local");
        }
        else if (stmt.kind == YdspStmtKind::forStmt)
            check (stmt.name, stmt.location, "Loop variable");

        if (! stmt.isStaticFor)
        {
            ydspForEachSubStmt (stmt, checkStatement);
            return;
        }

        if (diagnostics.hasErrors())
            return;

        double start = 0.0, end = 0.0;
        if (! tryConstantFold (*stmt.startExpr, start) || start != 0.0 || constantExprMentionsFloat (*stmt.startExpr)
            || ! tryConstantFold (*stmt.endExpr, end) || ! std::isfinite (end) || end < 0.0 || end != std::floor (end)
            || constantExprMentionsFloat (*stmt.endExpr))
        {
            error (stmt.location, "Expected static for bounds 0..N with a non-negative compile-time integer N");
            return;
        }
        if (end > maxStaticIterations)
        {
            error (stmt.location, "A static for loop may have at most " + String (maxStaticIterations) + " iterations");
            return;
        }

        if (stmt.body->kind != YdspStmtKind::block)
        {
            auto scope = std::make_unique<YdspStmt>();
            scope->location = stmt.body->location;
            scope->children.push_back (std::move (stmt.body));
            stmt.body = std::move (scope);
        }

        const auto iterations = static_cast<size_t> (end);
        const auto cost = nodeCount (nodeCount, *stmt.body);
        if (iterations > remainingNodes / cost)
        {
            error (stmt.location, "Total static for expansion exceeds " + String (maxStaticNodes) + " syntax nodes");
            return;
        }
        remainingNodes -= cost * iterations;

        YdspStmt block;
        block.location = stmt.location;
        const auto key = constantKey (stmt.name, stmt.location);
        auto& index = programConstants[key];
        index.type = YdspValueType::int32Type;
        for (size_t i = 0; i < iterations; ++i)
        {
            index.asInt = static_cast<int64> (i);
            auto copy = ydspCloneStmt (*stmt.body);
            substituteConstants (*copy);
            checkStatement (*copy);
            if (diagnostics.hasErrors())
                break;
            block.children.push_back (std::move (copy));
        }
        programConstants.erase (key);
        stmt = std::move (block);
    };

    const auto checkBody = [&] (const std::vector<YdspStmtPtr>& body)
    {
        for (const auto& stmt : body)
            if (stmt != nullptr)
                checkStatement (*stmt);
    };

    for (const auto& function : program.functions)
    {
        check (function.name, function.location, "Function");
        for (const auto& param : function.params)
            check (param.first, function.location, "Function parameter");
        checkBody (function.body);
    }

    const auto checkSymbol = [&] (const String& name, const YdspLocation& location, StringRef what)
    {
        check (name, location, what);
        if (std::any_of (builtinConstants.begin(), builtinConstants.end(), [&] (const auto& item) { return name == item.first; }))
            error (location, String (what) + " '" + name + "' conflicts with a built-in constant");
    };

    const auto registerParameter = [&] (const String& name, const YdspLocation& location)
    {
        checkSymbol (name, location, parameterKind == "processor" ? "Processor parameter" : "Graph parameter");
        localConstants.insert (name);
    };

    for (const auto& processor : program.processors)
    {
        if (processor.typeParameter.isNotEmpty())
        {
            registerParameter (processor.typeParameter, processor.location);
            for (const auto& structure : processor.structs)
                if (structure.name == processor.typeParameter)
                    error (structure.location, "Struct '" + structure.name + "' redeclares a type parameter");
        }
        for (const auto& [name, value] : processor.constants)
            registerParameter (name, processor.location);

        for (const auto& endpoint : processor.endpoints)
        {
            // Event names are looked up apart, no built-in constant hides them.
            if (endpoint.kind == YdspEndpointKind::inputEvent || endpoint.kind == YdspEndpointKind::outputEvent)
                check (endpoint.name, endpoint.location, "Endpoint");
            else
                checkSymbol (endpoint.name, endpoint.location, "Endpoint");
        }

        for (const auto& state : processor.states)
            checkSymbol (state.name, state.location, "State");

        for (const auto& function : processor.functions)
        {
            check (function.name, function.location, "Function");

            for (const auto& [paramName, paramType] : function.params)
                check (paramName, function.location, "Function parameter");

            checkBody (function.body);
        }

        if (processor.process != nullptr)
            checkBody (processor.process->body);

        if (processor.init != nullptr)
            checkBody (processor.init->body);

        for (const auto& handler : processor.eventHandlers)
        {
            check (handler.paramName, handler.location, "Event parameter");
            checkBody (handler.body);
        }
        localConstants.clear();
    }

    parameterKind = "graph";
    for (const auto& graph : program.graphs)
    {
        if (graph.typeParameter.isNotEmpty())
            registerParameter (graph.typeParameter, graph.location);
        for (const auto& [name, value] : graph.constants)
            registerParameter (name, graph.location);

        for (const auto& endpoint : graph.endpoints)
            check (endpoint.name, endpoint.location, "Endpoint");

        for (const auto& node : graph.nodes)
            check (node.instanceName, node.location, "Node");
        localConstants.clear();
    }
}

//==============================================================================

const YdspConstValue* YdspSemanticAnalyzer::findConstant (const String& name, const YdspLocation& location) const
{
    auto it = programConstants.find (location.sourceId + ":" + name);
    if (it == programConstants.end())
        it = programConstants.find (name);

    return it != programConstants.end() ? &it->second : nullptr;
}

void YdspSemanticAnalyzer::substituteConstants (YdspExpr& expr) const
{
    if (typeScope != nullptr && expr.kind == YdspExprKind::call && expr.text == typeScope->typeParameter)
        expr.text = toString (typeScope->typeArgument);

    // An imported source has its constants and enums qualified as one identifier: its other members are fields.
    const bool isImportedField = expr.kind == YdspExprKind::member && mainSourceId.isNotEmpty()
                              && expr.location.sourceId != mainSourceId && ! expr.children.front()->text.containsChar ('.');

    if ((expr.kind == YdspExprKind::identifier || expr.kind == YdspExprKind::member) && ! isImportedField)
    {
        const auto name = dottedPathOf (expr);

        if (name.isNotEmpty())
        {
            if (const auto* value = findConstant (name, expr.location))
            {
                expr.kind = isIntValueType (value->type) ? YdspExprKind::intLiteral : YdspExprKind::floatLiteral;
                expr.integer = value->asInt;
                expr.number = value->asDouble;
                expr.text.clear();
                expr.op = YdspOperator::none;
                expr.children.clear();
                expr.overrides.clear();
                return;
            }
        }
    }

    ydspForEachSubExpr (expr, [this] (YdspExpr& child)
    {
        substituteConstants (child);
    });
}

void YdspSemanticAnalyzer::substituteConstants (YdspStmt& stmt) const
{
    if (typeScope != nullptr && stmt.declType == YdspPrimitiveType::processorType)
        stmt.declType = typeScope->typeArgument;

    ydspForEachSubExpr (stmt, [this] (YdspExpr& expr)
    {
        substituteConstants (expr);
    });

    ydspForEachSubStmt (stmt, [this] (YdspStmt& child)
    {
        substituteConstants (child);
    });
}

void YdspSemanticAnalyzer::substituteConstants (const std::vector<YdspStmtPtr>& body) const
{
    for (const auto& stmt : body)
        if (stmt != nullptr)
            substituteConstants (*stmt);
}

//==============================================================================

void YdspSemanticAnalyzer::resolveStateArraySizes (YdspProcessorDecl& processor)
{
    for (auto& state : processor.states)
    {
        if (state.arraySizeName.isNotEmpty())
        {
            const auto* found = findConstant (state.arraySizeName, state.location);

            if (found == nullptr)
            {
                error (state.location, "Unknown program constant '" + state.arraySizeName + "' used as the size of state '" + state.name + "'");
                continue;
            }

            const auto& constant = *found;
            if (! isIntValueType (constant.type)
                && (! std::isfinite (constant.asDouble) || constant.asDouble < 1.0
                    || constant.asDouble > 1'000'000.0 || constant.asDouble != std::floor (constant.asDouble)))
            {
                error (state.location, "The size of state '" + state.name + "' must be an integer between 1 and 1000000");
                continue;
            }
            const auto size = isIntValueType (constant.type) ? constant.asInt : static_cast<int64_t> (constant.asDouble);

            if (size <= 0 || size > 1'000'000)
            {
                error (state.location, "The size of state '" + state.name + "' must be a positive integer (got " + String (static_cast<int> (size)) + ")");
                continue;
            }

            state.arraySize = static_cast<int> (size);
        }
        else if (state.arraySize < 0)
        {
            if (! state.structName.isEmpty())
                error (state.location, "An array of struct instances must state its size explicitly, so state '" + state.name + "' cannot use '[]'");
            else
                error (state.location, "State '" + state.name + "' declares an array without a size; declare one (e.g. '" + state.name + "[4]') or initialize it with a non-empty '{ ... }' list");

            continue;
        }
        else if (state.arraySize > 1'000'000)
        {
            error (state.location,
                   "The size of state '" + state.name + "' must not exceed 1000000 elements (got " + String (state.arraySize) + ")");
            state.arraySize = 1'000'000;
        }

        if (state.initializers.empty())
            continue;

        if (! state.structName.isEmpty())
        {
            error (state.location, "Struct-typed state '" + state.name + "' cannot have an initializer");
            state.initializers.clear();
            continue;
        }

        const auto expected = state.arraySize > 0 ? static_cast<size_t> (state.arraySize) : size_t (1);

        if (state.initializers.size() > expected)
        {
            error (state.location,
                   "State '" + state.name + "' has " + String (static_cast<int> (state.initializers.size()))
                       + " initializers but holds only " + String (static_cast<int> (expected)));
            state.initializers.resize (expected);
        }
    }
}

//==============================================================================

void YdspSemanticAnalyzer::substituteArraySizeCalls (YdspProcessorDecl& processor)
{
    const bool isBlockProcess = processor.process != nullptr && processor.process->mode == YdspProcessMode::block;

    const YdspFuncDecl* enclosingFunction = nullptr;
    const auto elementCountOf = [&processor, isBlockProcess, &enclosingFunction] (const YdspExpr& arg) -> int
    {
        if (arg.kind == YdspExprKind::identifier)
        {
            if (enclosingFunction != nullptr)
                for (const auto& param : enclosingFunction->params)
                    if (param.first == arg.text)
                        return 0;

            for (const auto& state : processor.states)
                if (state.name == arg.text)
                    return state.arraySize > 0 ? state.arraySize : 0; // scalar-element array, or array of struct instances

            if (isBlockProcess)
                for (const auto& endpoint : processor.endpoints)
                    if ((endpoint.kind == YdspEndpointKind::inputStream || endpoint.kind == YdspEndpointKind::outputStream)
                        && endpoint.name == arg.text)
                        return -1;

            return 0;
        }

        if (arg.kind == YdspExprKind::member && ! arg.children.empty() && arg.children[0] != nullptr)
        {
            const auto& base = *arg.children[0];
            String stateName;

            if (base.kind == YdspExprKind::identifier)
                stateName = base.text;
            else if (base.kind == YdspExprKind::index && ! base.children.empty() && base.children[0] != nullptr
                     && base.children[0]->kind == YdspExprKind::identifier)
                stateName = base.children[0]->text;
            else
                return 0;

            const YdspStateDecl* state = nullptr;

            for (const auto& candidate : processor.states)
                if (candidate.name == stateName)
                {
                    state = &candidate;
                    break;
                }

            if (state == nullptr || state->structName.isEmpty())
                return 0;

            for (const auto& structDecl : processor.structs)
                if (structDecl.name == state->structName)
                    for (const auto& field : structDecl.fields)
                        if (field.name == arg.text)
                            return field.arraySize;

            return 0;
        }

        return 0;
    };

    const auto substituteExpr = [&elementCountOf] (auto&& self, YdspExpr& expr) -> void
    {
        if (expr.kind == YdspExprKind::call && expr.text == "size" && expr.children.size() == 1
            && expr.children[0] != nullptr)
        {
            const auto elementCount = elementCountOf (*expr.children[0]);

            if (elementCount > 0)
            {
                expr.kind = YdspExprKind::intLiteral;
                expr.integer = elementCount;
                expr.text.clear();
                expr.op = YdspOperator::none;
                expr.children.clear();
                expr.overrides.clear();
                return;
            }

            if (elementCount < 0)
            {
                expr.kind = YdspExprKind::identifier;
                expr.text = "blockSize";
                expr.integer = 0;
                expr.op = YdspOperator::none;
                expr.children.clear();
                expr.overrides.clear();
                return;
            }
        }

        ydspForEachSubExpr (expr, [&] (YdspExpr& child)
        {
            self (self, child);
        });
    };

    const auto substituteStmt = [&substituteExpr] (auto&& self, YdspStmt& stmt) -> void
    {
        ydspForEachSubExpr (stmt, [&] (YdspExpr& expr)
        {
            substituteExpr (substituteExpr, expr);
        });

        ydspForEachSubStmt (stmt, [&] (YdspStmt& child)
        {
            self (self, child);
        });
    };

    const auto substituteBody = [&substituteStmt] (const std::vector<YdspStmtPtr>& body)
    {
        for (const auto& stmt : body)
            if (stmt != nullptr)
                substituteStmt (substituteStmt, *stmt);
    };

    for (auto& state : processor.states)
        for (auto& initializer : state.initializers)
            if (initializer != nullptr)
                substituteExpr (substituteExpr, *initializer);

    for (auto& function : processor.functions)
    {
        enclosingFunction = &function;
        substituteBody (function.body);
    }
    enclosingFunction = nullptr;

    if (processor.process != nullptr)
        substituteBody (processor.process->body);

    if (processor.init != nullptr)
        substituteBody (processor.init->body);

    for (auto& handler : processor.eventHandlers)
        substituteBody (handler.body);
}

//==============================================================================

void YdspSemanticAnalyzer::lowerStateInitializers (YdspProcessorDecl& processor)
{
    std::vector<YdspStmtPtr> assignments;

    for (auto& state : processor.states)
    {
        if (! state.initializers.empty())
        {
            const auto* role = findAnnotation (state, "role");

            if (role != nullptr && *role == "voiceActivity")
                error (state.location, "A 'voiceActivity' state must not have an initializer (it starts at 0, i.e. asleep)");
        }

        for (size_t i = 0; i < state.initializers.size(); ++i)
        {
            if (state.initializers[i] == nullptr)
                continue;

            auto target = YdspExprFactory::makeIdentifier (state.location, state.name);

            if (state.arraySize > 0)
            {
                auto element = std::make_unique<YdspExpr>();
                element->kind = YdspExprKind::index;
                element->location = state.location;
                element->children.push_back (std::move (target));
                element->children.push_back (YdspExprFactory::makeInt (state.location, static_cast<long long> (i)));
                target = std::move (element);
            }

            auto assign = std::make_unique<YdspStmt>();
            assign->kind = YdspStmtKind::assign;
            assign->location = state.location;
            assign->target = std::move (target);
            assign->value = std::move (state.initializers[i]);

            assignments.push_back (std::move (assign));
        }

        state.initializers.clear();
    }

    if (assignments.empty())
        return;

    if (processor.init == nullptr)
    {
        processor.init = std::make_unique<YdspProcessDecl>();
        processor.init->location = processor.location;
    }

    auto& body = processor.init->body;

    for (auto& stmt : body)
        assignments.push_back (std::move (stmt));

    body = std::move (assignments);
}

//==============================================================================

void YdspSemanticAnalyzer::applyInitAnnotationDefaults (std::vector<YdspEndpointDecl>& endpoints)
{
    for (auto& endpoint : endpoints)
    {
        if (endpoint.kind != YdspEndpointKind::inputParameter || endpoint.defaultValue != nullptr)
            continue;

        for (const auto& [key, value] : endpoint.annotations)
        {
            if (key != "init")
                continue;

            const auto isIntegral = endpoint.type == YdspPrimitiveType::int32Type
                                 || endpoint.type == YdspPrimitiveType::int64Type
                                 || endpoint.type == YdspPrimitiveType::boolType;

            endpoint.defaultValue = isIntegral
                                      ? YdspExprFactory::makeInt (endpoint.location, value.getLargeIntValue())
                                      : YdspExprFactory::makeFloat (endpoint.location, value.getDoubleValue());
            break;
        }
    }
}

//==============================================================================

void YdspSemanticAnalyzer::applySmoothingAnnotations (YdspProcessorDecl& processor)
{
    std::vector<YdspStmtPtr> smoothers;

    for (const auto& endpoint : processor.endpoints)
    {
        const auto* annotation = findAnnotation (endpoint, "smoothing");

        if (annotation == nullptr)
            continue;

        if (endpoint.kind != YdspEndpointKind::inputParameter)
        {
            error (endpoint.location, "[[ smoothing ]] is only valid on an 'input parameter' parameter");
            continue;
        }

        if (endpoint.type != YdspPrimitiveType::float32Type)
        {
            error (endpoint.location, "[[ smoothing ]] requires a float32 parameter");
            continue;
        }

        const auto seconds = annotation->getDoubleValue();

        if (! (seconds > 0.0))
        {
            error (endpoint.location, "[[ smoothing ]] requires a positive time constant in seconds");
            continue;
        }

        if (processor.process == nullptr || processor.process->mode != YdspProcessMode::sample)
        {
            error (endpoint.location, "[[ smoothing ]] requires a per-sample 'process { }' body");
            continue;
        }

        const auto smoothedName = endpoint.name + "__s";

        // Only the per-sample body is rewritten: event handlers and function
        // bodies deliberately keep reading the raw target.
        for (auto& statement : processor.process->body)
            if (statement != nullptr)
                renameIdentifier (*statement, endpoint.name, smoothedName);

        std::vector<YdspExprPtr> arguments;
        arguments.push_back (YdspExprFactory::makeIdentifier (endpoint.location, endpoint.name));
        arguments.push_back (YdspExprFactory::makeFloat (endpoint.location, seconds));

        auto declaration = std::make_unique<YdspStmt>();
        declaration->kind = YdspStmtKind::localDecl;
        declaration->location = endpoint.location;
        declaration->hasDeclType = true;
        declaration->declType = YdspPrimitiveType::float32Type;
        declaration->name = smoothedName;
        declaration->value = YdspExprFactory::makeCall (endpoint.location, "smooth", std::move (arguments));

        smoothers.push_back (std::move (declaration));
    }

    if (smoothers.empty())
        return;

    auto& body = processor.process->body;

    for (auto& statement : body)
        smoothers.push_back (std::move (statement));

    body = std::move (smoothers);
}

} // namespace yup
