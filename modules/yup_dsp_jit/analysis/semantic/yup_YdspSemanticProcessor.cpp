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

void YdspSemanticAnalyzer::analyzeEventShapes (YdspAnalyzedProgram& program)
{
    // Reuse the existing ABI's float and integer slots by field position.
    constexpr int floatOffsets[] { offsetof (YdspEventContext, pitch), offsetof (YdspEventContext, velocity), offsetof (YdspEventContext, pressure) };
    constexpr int intOffsets[] { offsetof (YdspEventContext, index), offsetof (YdspEventContext, flags), offsetof (YdspEventContext, channel) };
    auto& shapes = program.customEventShapes;

    for (const auto& decl : program.ast->eventShapes)
    {
        if (shapes.size() >= maxCustomEventShapes)
        {
            error (decl.location, "A program may declare at most " + String (maxCustomEventShapes) + " custom event shapes");
            return;
        }

        if (decl.name == "midi" || findEventShape (decl.name, shapes) != nullptr)
        {
            error (decl.location, "Duplicate or reserved event shape '" + decl.name + "'");
            continue;
        }

        if (decl.fields.empty() || decl.fields.size() > std::size (floatOffsets))
        {
            error (decl.location, "An event shape must have one to three fields");
            continue;
        }

        YdspEventShapeDesc shape;
        shape.name = decl.name.toRawUTF8();
        shape.shape = static_cast<YdspEventShape> (numBuiltinEventShapes + 1 + shapes.size());

        for (size_t i = 0; i < decl.fields.size(); ++i)
        {
            const auto& field = decl.fields[i];
            const auto type = toValueType (field.type);

            if (field.structName.isNotEmpty() || field.arraySize != 0 || (type != YdspValueType::float32Type && type != YdspValueType::int32Type && type != YdspValueType::boolType))
                error (field.location, "Event fields must be scalar float, int or bool");

            if (findEventField (shape, field.name) != nullptr)
                error (field.location, "Duplicate event field '" + field.name + "'");

            shape.fields[i] = { field.name.toRawUTF8(), isFloatValueType (type) ? floatOffsets[i] : intOffsets[i], type };
        }

        shapes.push_back (shape);
    }
}

std::unique_ptr<YdspAnalyzedProcessor> YdspSemanticAnalyzer::analyzeProcessor (const YdspProcessorDecl& decl, Span<const YdspEventShapeDesc> shapes)
{
    auto processor = std::make_unique<YdspAnalyzedProcessor>();
    processor->decl = &decl;
    processor->customEventShapes = shapes;

    for (const auto& [key, value] : decl.annotations)
    {
        if (key != "latency")
        {
            error (decl.location, "Unknown processor annotation '" + key + "' on processor '" + decl.name + "' (expected 'latency')");
            continue;
        }

        if (! value.containsOnly ("0123456789") || value.isEmpty())
        {
            error (decl.location, "The '[[ latency ]]' annotation on processor '" + decl.name + "' must be a non-negative integer number of samples, but is '" + value + "'");
            continue;
        }

        processor->declaredLatencySamples = value.getIntValue();
    }

    symbols.clear();
    localScopes.clear();
    structDecls.clear();
    procStates.clear();
    loopDepth = 0;
    isInitMode = false;
    isBlockMode = false;

    for (const auto& structDecl : decl.structs)
    {
        if (! structDecls.emplace (structDecl.name, &structDecl).second)
            error (structDecl.location, "Duplicate struct '" + structDecl.name + "'");

        std::unordered_set<String> names;
        for (const auto& field : structDecl.fields)
            if (! names.insert (field.name).second)
                error (field.location, "Duplicate field '" + field.name + "' in struct '" + structDecl.name + "'");
    }

    for (const auto& structure : decl.structs)
    {
        if (std::none_of (structure.fields.begin(), structure.fields.end(), [] (const auto& field) { return field.structName.isNotEmpty(); }))
            continue;

        auto& leaves = processor->nestedFields[structure.name];
        std::vector<const YdspStructDecl*> path;
        const auto expand = [&] (auto&& self, const YdspStructDecl& current, const String& prefix) -> bool
        {
            if (std::find (path.begin(), path.end(), &current) != path.end())
            {
                error (current.location, "Recursive struct '" + current.name + "' cannot be stored by value");
                return false;
            }
            if (path.size() >= 16)
            {
                error (current.location, "Value struct nesting exceeds 16 levels");
                return false;
            }
            path.push_back (&current);
            for (const auto& field : current.fields)
            {
                if (field.arraySize != 0)
                {
                    error (field.location, "Nested value structs require scalar fields only");
                    return false;
                }
                if (field.structName.isNotEmpty())
                {
                    const auto* child = findStruct (field.structName);
                    if (child == nullptr || child->fields.empty())
                    {
                        valueStruct (field.structName, field.location);
                        return false;
                    }
                    if (! self (self, *child, prefix + field.name + "."))
                        return false;
                    continue;
                }
                if (leaves.size() >= 256)
                {
                    error (structure.location, "Value struct '" + structure.name + "' exceeds 256 scalar fields");
                    return false;
                }
                leaves.push_back (field);
                leaves.back().name = prefix + field.name;
            }
            path.pop_back();
            return true;
        };
        if (! expand (expand, structure, {}))
            return processor;
    }

    for (const auto& endpoint : decl.endpoints)
    {
        if (endpoint.kind == YdspEndpointKind::inputEvent)
        {
            bool duplicate = false;

            for (const auto* existing : processor->inputEvents)
                if (existing->name == endpoint.name)
                {
                    duplicate = true;
                    break;
                }

            if (duplicate)
                error (endpoint.location, "Duplicate event input '" + endpoint.name + "'");
            else
                processor->inputEvents.push_back (&endpoint);

            continue;
        }

        if (endpoint.kind == YdspEndpointKind::outputEvent)
        {
            bool duplicate = false;

            for (const auto* existing : processor->outputEvents)
                if (existing->name == endpoint.name)
                {
                    duplicate = true;
                    break;
                }

            if (duplicate)
                error (endpoint.location, "Duplicate event output '" + endpoint.name + "'");
            else
                processor->outputEvents.push_back (&endpoint);

            continue;
        }

        YdspSymbolInfo info;

        switch (endpoint.kind)
        {
            case YdspEndpointKind::inputStream:
                info.kind = YdspSymbolKind::inputStream;
                info.index = static_cast<int> (processor->inputStreams.size());
                break;

            case YdspEndpointKind::outputStream:
                info.kind = YdspSymbolKind::outputStream;
                info.index = static_cast<int> (processor->outputStreams.size());
                break;

            case YdspEndpointKind::inputParameter:
                info.kind = YdspSymbolKind::inputParameter;
                info.index = static_cast<int> (processor->inputValues.size());
                break;

            case YdspEndpointKind::outputParameter:
                info.kind = YdspSymbolKind::outputParameter;
                info.index = static_cast<int> (processor->outputValues.size());
                break;

            case YdspEndpointKind::inputEvent:
                break; // handled above

            case YdspEndpointKind::outputEvent:
                break; // handled above
        }

        info.type = toValueType (endpoint.type);

        if (! addSymbol (endpoint.name, info, endpoint.location))
            continue;

        switch (endpoint.kind)
        {
            case YdspEndpointKind::inputStream:
                processor->inputStreams.push_back (&endpoint);
                break;
            case YdspEndpointKind::outputStream:
                processor->outputStreams.push_back (&endpoint);
                break;
            case YdspEndpointKind::inputParameter:
                processor->inputValues.push_back (&endpoint);
                break;
            case YdspEndpointKind::outputParameter:
                processor->outputValues.push_back (&endpoint);
                break;
            case YdspEndpointKind::inputEvent:
                break; // handled above

            case YdspEndpointKind::outputEvent:
                break; // handled above
        }
    }

    for (const auto& state : decl.states)
    {
        if (! state.structName.isEmpty())
        {
            if (findStruct (state.structName) == nullptr)
            {
                error (state.location, "Unknown struct type '" + state.structName + "'");
                continue;
            }
            if (processor->nestedFields.contains (state.structName))
            {
                error (state.location, "Nested struct '" + state.structName + "' is by-value only and cannot be state");
                continue;
            }
        }

        YdspSymbolInfo info;
        info.kind = state.arraySize > 0 ? YdspSymbolKind::stateArray : YdspSymbolKind::stateScalar;
        info.type = toValueType (state.type);
        info.vectorWidth = state.vectorWidth;
        info.index = static_cast<int> (processor->states.size());
        info.isArray = state.arraySize > 0;
        info.structType = findStruct (state.structName);

        if (! addSymbol (state.name, info, state.location))
            continue;

        processor->states.push_back (&state);
        procStates.push_back (&state);
    }

    resolveActivityState (decl, *processor);

    for (const auto& [name, type] : builtinConstants)
    {
        YdspSymbolInfo info;
        info.kind = YdspSymbolKind::builtinConstant;
        info.type = type;
        symbols[name] = info;
    }

    if (decl.process == nullptr)
    {
        error (decl.location, "Processor '" + decl.name + "' has no process body");
        return processor;
    }

    processor->mode = decl.process->mode;
    isBlockMode = (decl.process->mode == YdspProcessMode::block);

    for (auto& [name, info] : symbols)
    {
        if ((info.kind == YdspSymbolKind::inputStream || info.kind == YdspSymbolKind::outputStream) && isBlockMode)
        {
            info.isArray = true;
        }
    }

    analyzeFunctionBodies (*processor);

    if (diagnostics.hasErrors())
        return processor;

    // Each top-level body is its own scope: a local declared in `process`
    // must not be visible to (or collide with a same-named local in) `init`
    // or the event handlers.
    pushLocalScope();

    for (const auto& statement : decl.process->body)
        analyzeStatement (*statement, *processor);

    popLocalScope();

    if (decl.init != nullptr)
    {
        isInitMode = true;

        pushLocalScope();

        for (const auto& statement : decl.init->body)
            analyzeStatement (*statement, *processor);

        popLocalScope();

        isInitMode = false;
    }

    for (const auto& handlerDecl : decl.eventHandlers)
        analyzeEventHandler (handlerDecl, *processor);

    return processor;
}

//==============================================================================

void YdspSemanticAnalyzer::resolveActivityState (const YdspProcessorDecl& decl, YdspAnalyzedProcessor& proc)
{
    for (const auto& state : decl.states)
    {
        for (const auto& [key, value] : state.annotations)
        {
            if (key != "role")
            {
                error (state.location, "Unknown state annotation '" + key + "' (the only recognized state annotation is 'role')");
                continue;
            }

            if (value == "persistent")
            {
                if (! state.isPersistent() || state.structName.isNotEmpty() || state.vectorWidth != 0)
                    error (state.location, "A 'persistent' state must be a primitive scalar or array with no other role");
                continue;
            }

            if (value != "voiceActivity")
            {
                error (state.location, "Unknown state role '" + value + "' (expected 'voiceActivity' or 'persistent')");
                continue;
            }

            // No event-handler requirement: a pure effect processor (filter,
            // delay, ...) may declare a flag too, so a banked voice chain can
            // sleep a voice only once EVERY member - including its effects -
            // reports silence. The usual contract applies: flag 0 must assert
            // "no audible tail remains and nothing revives me on its own";
            // upstream events keep `held` and always run the voice regardless.
            if (state.arraySize != 0 || state.arraySizeName.isNotEmpty() || state.structName.isNotEmpty()
                || state.type != YdspPrimitiveType::int32Type)
            {
                error (state.location, "A 'voiceActivity' state must be a scalar 'int'");
                continue;
            }

            if (proc.activityState != nullptr)
            {
                error (state.location, "Processor '" + decl.name + "' declares more than one 'voiceActivity' state");
                continue;
            }

            proc.activityState = &state;
        }
    }
}

//==============================================================================

void YdspSemanticAnalyzer::analyzeEventHandler (const YdspEventHandlerDecl& decl, YdspAnalyzedProcessor& proc)
{
    const YdspEndpointDecl* endpoint = nullptr;

    for (const auto* candidate : proc.inputEvents)
        if (candidate->name == decl.endpointName)
        {
            endpoint = candidate;
            break;
        }

    if (endpoint == nullptr)
    {
        error (decl.location, "Event handler references unknown event endpoint '" + decl.endpointName + "'");
        return;
    }

    const auto* shapeDesc = findEventShape (decl.shapeName, proc.customEventShapes);

    if (shapeDesc == nullptr)
    {
        error (decl.location, "Unknown event shape '" + decl.shapeName + "' (expected one of " + eventShapeNameList (proc.customEventShapes) + ")");
        return;
    }

    for (const auto& existing : proc.eventHandlers)
        if (existing.decl->endpointName == decl.endpointName && existing.shape == shapeDesc->shape)
        {
            error (decl.location, "Duplicate event handler for shape '" + decl.shapeName + "' on input '" + decl.endpointName + "'");
            return;
        }

    YdspAnalyzedEventHandler analyzed;
    analyzed.decl = &decl;
    analyzed.shape = shapeDesc->shape;

    symbols.clear();
    localScopes.clear();
    procStates.clear();

    for (const auto* state : proc.states)
    {
        YdspSymbolInfo info;
        info.kind = state->arraySize > 0 ? YdspSymbolKind::stateArray : YdspSymbolKind::stateScalar;
        info.type = toValueType (state->type);
        info.vectorWidth = state->vectorWidth;
        info.index = static_cast<int> (procStates.size());
        info.isArray = state->arraySize > 0;
        info.structType = findStruct (state->structName);

        symbols[state->name] = info;
        procStates.push_back (state);
    }

    for (const auto* inputParameter : proc.inputValues)
    {
        YdspSymbolInfo info;
        info.kind = YdspSymbolKind::inputParameter;
        info.type = toValueType (inputParameter->type);
        info.index = -1;

        symbols[inputParameter->name] = info;
    }

    for (const auto& [name, type] : builtinConstants)
    {
        if (StringRef (name) == StringRef ("blockSize"))
            continue; // a handler has no sample loop to measure

        YdspSymbolInfo info;
        info.kind = YdspSymbolKind::builtinConstant;
        info.type = type;
        symbols[name] = info;
    }

    const auto shadowIt = symbols.find (decl.paramName);

    if (shadowIt != symbols.end() && shadowIt->second.kind != YdspSymbolKind::builtinConstant)
    {
        error (decl.location, "Event parameter '" + decl.paramName + "' shadows an existing symbol in the event handler");
        return;
    }

    YdspSymbolInfo eventInfo;
    eventInfo.kind = YdspSymbolKind::eventParam;
    eventInfo.type = YdspValueType::float32Type;
    eventInfo.index = -1;
    symbols[decl.paramName] = eventInfo;

    const auto savedLoopDepth = loopDepth;
    const auto savedIsBlockMode = isBlockMode;
    loopDepth = 0;
    isBlockMode = false;

    isEventHandlerMode = true;
    currentEventShape = shapeDesc;

    for (const auto& statement : decl.body)
        analyzeStatement (*statement, proc);

    currentEventShape = nullptr;
    isEventHandlerMode = false;

    loopDepth = savedLoopDepth;
    isBlockMode = savedIsBlockMode;

    proc.eventHandlers.push_back (std::move (analyzed));
}

//==============================================================================

const YdspStructDecl* YdspSemanticAnalyzer::findStruct (const String& name) const
{
    const auto it = structDecls.find (name);
    return it == structDecls.end() ? nullptr : it->second;
}

const YdspStructDecl* YdspSemanticAnalyzer::valueStruct (const String& name, const YdspLocation& location)
{
    const auto* structure = findStruct (name);
    if (structure == nullptr)
        error (location, "Unknown struct type '" + name + "'");
    else if (structure->fields.empty() || std::any_of (structure->fields.begin(), structure->fields.end(), [] (const auto& field) { return field.arraySize != 0; }))
        error (location, "Value struct '" + name + "' requires nonempty scalar fields only");
    return structure;
}

const YdspStructDecl* YdspSemanticAnalyzer::analyzeStructValue (YdspExpr& expr, YdspAnalyzedProcessor& proc)
{
    if (expr.kind == YdspExprKind::call && findStruct (expr.text) != nullptr)
    {
        const auto* structure = valueStruct (expr.text, expr.location);
        expr.structName = structure->name;
        if (expr.children.size() != structure->fields.size())
        {
            error (expr.location, "Struct '" + expr.text + "' requires one argument per field");
            return structure;
        }
        for (size_t i = 0; i < structure->fields.size(); ++i)
        {
            auto& value = *expr.children[i];
            const auto& field = structure->fields[i];
            if (field.structName.isNotEmpty())
            {
                analyzeValue (value, proc, nullptr, true);
                if (value.structName != field.structName)
                    error (value.location, "Cannot initialize field '" + field.name + "': expected '" + field.structName + "'");
                continue;
            }
            const auto actual = analyzeExpr (value, proc);
            const auto expected = toValueType (field.type);
            if (! canCoerce (actual, expected) && ! isAdaptableTo (value, expected) && ! isImplicitlyConvertibleTo (actual, expected))
                error (value.location, "Cannot initialize field '" + field.name + "' of type '" + typeName (expected) + "'");
        }
        return structure;
    }

    const bool indexed = expr.kind == YdspExprKind::index;
    const auto& base = indexed ? *expr.children[0] : expr;
    YdspSymbolInfo info;
    if (base.kind != YdspExprKind::identifier || ! findSymbol (base.text, info) || info.structType == nullptr || info.isArray != indexed)
        return nullptr;

    if (indexed)
    {
        analyzeArrayIndex (*expr.children[1], proc);
        validateConstantIndex (*expr.children[1], procStates[static_cast<size_t> (info.index)]->arraySize);
    }
    expr.structName = info.structType->name;
    return valueStruct (expr.structName, expr.location);
}

bool YdspSemanticAnalyzer::resolveStructField (const YdspExpr& base, const String& fieldName, const YdspStateDecl*& outState, const YdspStructField*& outField)
{
    outState = nullptr;
    outField = nullptr;

    const YdspExpr* nameExpr = &base;

    if (nameExpr->kind == YdspExprKind::index)
    {
        if (nameExpr->children.empty() || nameExpr->children[0]->kind != YdspExprKind::identifier)
            return false;

        nameExpr = nameExpr->children[0].get();
    }

    if (nameExpr->kind != YdspExprKind::identifier)
        return false;

    YdspSymbolInfo info;

    if (! findSymbol (nameExpr->text, info))
        return false;

    const auto* structDecl = info.structType;
    if (structDecl == nullptr)
    {
        error (base.location, "'" + nameExpr->text + "' is not a struct-typed state or local");
        return false;
    }

    if (info.kind != YdspSymbolKind::local)
        outState = procStates[static_cast<size_t> (info.index)];

    if (base.kind == YdspExprKind::index)
    {
        if (! info.isArray)
        {
            error (base.location, "Cannot index a scalar struct");
            return false;
        }
        validateConstantIndex (*base.children[1], outState->arraySize);
    }
    else if (info.isArray)
    {
        error (base.location, "Struct array state must be indexed before accessing a field");
        return false;
    }

    for (const auto& field : structDecl->fields)
    {
        if (field.name == fieldName)
        {
            outField = &field;
            return true;
        }
    }

    error (base.location, "Struct '" + structDecl->name + "' has no field '" + fieldName + "'");
    return false;
}

} // namespace yup
