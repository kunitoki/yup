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

void YdspIrBuilder::lowerStatements (const std::vector<std::unique_ptr<YdspStmt>>& statements)
{
    for (const auto& statement : statements)
    {
        lowerStatement (*statement);

        if (fn.blocks[static_cast<size_t> (currentBlock)].term != YdspIrTerm::fallthrough)
            return;
    }
}

void YdspIrBuilder::lowerStatement (const YdspStmt& stmt)
{
    const ScopedSourceLine sourceLine (*this, stmt.location);

    switch (stmt.kind)
    {
        case YdspStmtKind::block:
        {
            const auto savedLocals = locals;
            const ScopedValueSetter capture (captureLocals, true);
            lowerStatements (stmt.children);
            locals = savedLocals;
            break;
        }

        case YdspStmtKind::fftStmt:
        case YdspStmtKind::ifftStmt:
        {
            const auto* input = findState (stmt.value->text);
            const auto* output = findState (stmt.target->text);
            const bool inverse = stmt.kind == YdspStmtKind::ifftStmt;
            const auto index = static_cast<int> (fn.transforms.size());
            fn.transforms.push_back ({ inverse ? output->arraySize : input->arraySize,
                                       fn.stateArrayByteOffset (YdspValueType::float32Type, stateArrayBase (input)),
                                       fn.stateArrayByteOffset (YdspValueType::float32Type, stateArrayBase (output)),
                                       inverse });
            emitInst ({ inverse ? YdspIrOp::ifft : YdspIrOp::fft, -1, -1, -1, -1, index });
            break;
        }

        case YdspStmtKind::traceStmt:
        {
            if (traceSites == nullptr)
            {
                for (const auto& value : stmt.traceValues)
                {
                    if (value->kind != YdspExprKind::identifier || locals.find (value->text) != locals.end())
                        continue;
                    const auto* state = findState (value->text);
                    const auto* endpoint = findEndpoint (value->text);
                    if (state != nullptr && (state->arraySize > 0 || ! state->structName.isEmpty()))
                        diagnostics.addError (value->location, "trace placeholders require scalar variables");
                    else if (state == nullptr && endpoint == nullptr
                             && std::none_of (builtinConstants.begin(), builtinConstants.end(), [&] (const auto& item) { return value->text == item.first; }))
                        diagnostics.addError (value->location, "Unknown symbol '" + value->text + "'");
                }
                break;
            }
            YdspTraceSite site;
            site.parts = stmt.traceParts;
            for (size_t i = 0; i < stmt.traceValues.size(); ++i)
            {
                const auto value = lowerExpr (*stmt.traceValues[i]);
                const auto type = valueTypes[static_cast<size_t> (value)];
                const bool floating = isFloatValueType (type);
                site.types.push_back (floating ? 1 : 0);
                const auto widened = type == YdspValueType::boolType ? value : coerceTo (value, floating ? YdspValueType::float64Type : YdspValueType::int64Type);
                emitInst ({ floating ? YdspIrOp::traceFloat : YdspIrOp::traceInt, -1, widened, -1, -1, static_cast<int> (i) });
            }
            emitInst ({ YdspIrOp::traceCommit, -1, -1, -1, -1, static_cast<int> (traceSites->size()) });
            traceSites->push_back (std::move (site));
            break;
        }

        case YdspStmtKind::localDecl:
        {
            const auto width = stmt.value != nullptr ? stmt.value->vectorWidth : stmt.vectorWidth;
            if (width != 0)
            {
                bindVector (locals, stmt.name, width, stmt.value.get());
                break;
            }
            const auto& structure = stmt.structName.isEmpty() && stmt.value != nullptr ? stmt.value->structName : stmt.structName;
            if (structure.isNotEmpty())
            {
                bindStruct (locals, stmt.name, *findStructDecl (structure), stmt.value.get());
                break;
            }
            if (! stmt.tupleNames.empty())
            {
                std::vector<int> results;
                lowerFunctionCall (*stmt.value, &results);
                if (results.size() != stmt.tupleNames.size())
                {
                    diagnostics.addError (stmt.location, "Failed to bind all function results");
                    break;
                }
                for (size_t i = 0; i < results.size(); ++i)
                    locals[stmt.tupleNames[i]] = results[i];
                break;
            }
            if (stmt.value != nullptr)
            {
                const auto value = lowerExpr (*stmt.value);
                const auto type = stmt.hasDeclType ? toStorageType (stmt.declType) : valueTypes[static_cast<size_t> (value)];
                if (stmt.isMatchSelector && ! isIntValueType (type) && type != YdspValueType::boolType)
                    diagnostics.addError (stmt.location, "The match selector must be an integer or bool expression");
                const auto initialValue = stmt.hasDeclType ? coerceTo (value, type) : value;
                const auto local = newValue (type);
                emitInst ({ moveOpcodeFor (type), local, initialValue });
                locals[stmt.name] = local;
            }
            else
            {
                const auto type = toStorageType (stmt.declType);

                const auto zero = type == YdspValueType::int32Type   ? emitConstI (0)
                                : type == YdspValueType::int64Type   ? emitConstI64 (0)
                                : type == YdspValueType::float64Type ? emitConstF64 (0.0)
                                : type == YdspValueType::boolType    ? emitConstB (false)
                                                                     : emitConstF (0.0);
                const auto local = newValue (type);
                emitInst ({ moveOpcodeFor (type), local, zero });
                locals[stmt.name] = local;
            }

            break;
        }

        case YdspStmtKind::assign:
            lowerAssignment (stmt);
            break;

        case YdspStmtKind::returnStmt:
            // Snapshot each result before the next expression can change its source.
            for (size_t i = 0; i < stmt.tupleValues.size(); ++i)
            {
                const auto slot = (*resultSlots)[i];
                const auto type = valueTypes[static_cast<size_t> (slot)];
                const auto value = coerceTo (lowerExpr (*stmt.tupleValues[i]), type);
                emitInst ({ moveOpcodeFor (type), slot, value });
            }
            if (stmt.returnExpr != nullptr && stmt.returnExpr->structName.isNotEmpty())
            {
                const auto fields = lowerStruct (*findStructDecl (stmt.returnExpr->structName), stmt.returnExpr.get());
                for (size_t i = 0; i < fields.size(); ++i)
                    assignLocal ((*resultSlots)[i], fields[i]);
            }
            else if (stmt.returnExpr != nullptr && stmt.returnExpr->vectorWidth != 0)
            {
                const auto lanes = lowerVector (*stmt.returnExpr);
                for (size_t i = 0; i < resultSlots->size(); ++i)
                    emitInst ({ YdspIrOp::movF, (*resultSlots)[i], lanes[i] });
            }
            if (lowerFunctionReturns)
            {
                if (stmt.returnExpr != nullptr && resultSlots == nullptr)
                {
                    const auto value = lowerExpr (*stmt.returnExpr);

                    if (returnSlot >= 0)
                    {
                        const auto slotType = valueTypes[static_cast<size_t> (returnSlot)];
                        const auto coerced = coerceTo (value, slotType);
                        emitInst ({ moveOpcodeFor (slotType), returnSlot, coerced });
                    }
                }

                auto& block = fn.blocks[static_cast<size_t> (currentBlock)];
                if (block.term == YdspIrTerm::fallthrough)
                {
                    block.term = YdspIrTerm::branch;
                    block.termTarget = -1; // patched to the function join below
                    returnBlocks.push_back (currentBlock);
                }
            }
            else if (stmt.returnExpr != nullptr && resultSlots == nullptr)
            {
                returnValue = lowerExpr (*stmt.returnExpr);
            }
            break;

        case YdspStmtKind::ifStmt:
        {
            const auto cond = lowerExpr (*stmt.cond);

            const bool hasElse = (stmt.elseStmt != nullptr);
            const int condBlock = currentBlock;
            const int thenBlock = newBlock();
            auto otherOutputs = lastOutputValue;

            currentBlock = thenBlock;
            lowerStatement (*stmt.thenStmt);

            const int thenTail = currentBlock;

            int elseBlock = -1;
            int elseTail = -1;

            if (hasElse)
            {
                elseBlock = newBlock();

                currentBlock = elseBlock;
                std::swap (lastOutputValue, otherOutputs);
                lowerStatement (*stmt.elseStmt);

                elseTail = currentBlock;
            }

            const int join = newBlock();

            fn.blocks[static_cast<size_t> (condBlock)].term = YdspIrTerm::branchIf;
            fn.blocks[static_cast<size_t> (condBlock)].termCond = cond;
            fn.blocks[static_cast<size_t> (condBlock)].termTarget = thenBlock;
            fn.blocks[static_cast<size_t> (condBlock)].termTarget2 = hasElse ? elseBlock : join;

            auto& thenTailBlock = fn.blocks[static_cast<size_t> (thenTail)];
            if (thenTailBlock.term == YdspIrTerm::fallthrough)
            {
                thenTailBlock.term = YdspIrTerm::branch;
                thenTailBlock.termTarget = join;
            }

            if (elseTail >= 0)
            {
                auto& elseTailBlock = fn.blocks[static_cast<size_t> (elseTail)];
                if (elseTailBlock.term == YdspIrTerm::fallthrough)
                {
                    elseTailBlock.term = YdspIrTerm::branch;
                    elseTailBlock.termTarget = join;
                }
            }

            currentBlock = join;

            // Only the outputs that hold the same value on both paths are still known.
            std::erase_if (lastOutputValue, [&] (const auto& entry)
            {
                const auto other = otherOutputs.find (entry.first);
                return other == otherOutputs.end() || other->second != entry.second;
            });

            break;
        }

        case YdspStmtKind::forStmt:
        {
            const auto startValue = lowerExpr (*stmt.startExpr);
            const auto induction = newValue (YdspValueType::int32Type);
            emitInst ({ YdspIrOp::movI, induction, startValue });

            const int header = newBlock();
            const int body = newBlock();

            currentBlock = header;

            YdspLoopBound resolvedBound;
            const auto boundValue = emitLoopBound (stmt, resolvedBound);

            const auto cond = emitInst ({ YdspIrOp::ltI, newValue (YdspValueType::boolType), induction, boundValue });
            setTerminator (YdspIrTerm::branchIf, cond, body, -1);

            currentBlock = body;

            const auto shadowed = locals.find (stmt.name);
            const auto hadShadowed = shadowed != locals.end();
            const auto shadowedValue = hadShadowed ? shadowed->second : -1;

            locals[stmt.name] = induction;

            const auto start = intConstPayloads.find (startValue);
            if (start != intConstPayloads.end() && start->second >= 0 && start->second <= std::numeric_limits<int32_t>::max())
                indexUpperBounds[induction] = resolvedBound.kind == YdspLoopBoundKind::blockSizeMinusConst && resolvedBound.constant >= 0
                                                  ? blockSizeValue
                                                  : boundValue;

            forgetOutputsWrittenBy (*stmt.body);
            lowerStatement (*stmt.body);
            forgetOutputsWrittenBy (*stmt.body);
            indexUpperBounds.erase (induction);

            const auto one = emitConstI (1);
            const auto next = emitInst ({ YdspIrOp::addI, newValue (YdspValueType::int32Type), induction, one });
            emitInst ({ YdspIrOp::movI, induction, next });
            setTerminator (YdspIrTerm::branch, -1, header);

            const int exit = newBlock();
            fn.blocks[static_cast<size_t> (header)].termTarget2 = exit;

            YdspIrLoop loop;
            loop.id = static_cast<int> (fn.loops.size());
            loop.headerBlock = header;
            loop.exitBlock = exit;
            loop.induction = induction;
            loop.bound = resolvedBound;
            fn.loops.push_back (loop);

            if (hadShadowed)
                locals[stmt.name] = shadowedValue;
            else
                locals.erase (stmt.name);

            currentBlock = exit;
            break;
        }

        case YdspStmtKind::cancelStmt:
        case YdspStmtKind::emitStmt:
        {
            if (! isEventHandler && sampleIndex < 0)
            {
                diagnostics.addError (stmt.location, "emit is not allowed in init or block-mode process (only in the per-sample process body or an event handler)");
                break;
            }

            const auto endpoint = std::find_if (processor.outputEvents.begin(), processor.outputEvents.end(), [&] (const auto* output) { return output->name == stmt.endpointName; });
            if (endpoint == processor.outputEvents.end())
            {
                diagnostics.addError (stmt.location, "Unknown emit target '" + stmt.endpointName + "'");
                break;
            }

            const auto endpointIndex = static_cast<int> (endpoint - processor.outputEvents.begin());
            const auto offsetField = static_cast<int> (offsetof (YdspEventContext, sampleOffset));
            const auto sampleOffset = isEventHandler
                                         ? emitInst ({ YdspIrOp::loadEventFieldI, newValue (YdspValueType::int32Type), -1, -1, -1, offsetField })
                                         : sampleIndex;

            if (stmt.kind == YdspStmtKind::cancelStmt)
            {
                emitInst ({ YdspIrOp::emitEvent, -1, sampleOffset, -1, -1, endpointIndex, 0.0, 0 });
                break;
            }

            const auto* shape = findEventShape (stmt.shapeName, processor.customEventShapes);
            if (shape == nullptr)
            {
                diagnostics.addError (stmt.location, "Unknown event shape '" + stmt.shapeName + "'");
                break;
            }

            auto delay = stmt.value != nullptr ? lowerExpr (*stmt.value) : -1;

            // A field can call a function that emits too, so none is staged until all of them are known.
            std::vector<std::pair<const YdspEventFieldDesc*, int>> values;
            for (const auto& [fieldName, valueExpr] : stmt.emitFields)
            {
                const auto* field = findEventField (*shape, fieldName);

                if (field == nullptr)
                {
                    diagnostics.addError (valueExpr->location, "Unknown event field '" + fieldName + "'");
                    continue;
                }

                delay = holdAcross (delay, *valueExpr);
                for (auto& earlier : values)
                    earlier.second = holdAcross (earlier.second, *valueExpr);

                values.emplace_back (field, coerceTo (lowerExpr (*valueExpr), field->type));
            }

            for (const auto& [field, value] : values)
                emitInst ({ isFloatValueType (field->type) ? YdspIrOp::storeEventFieldF : YdspIrOp::storeEventFieldI,
                            -1,
                            value,
                            -1,
                            -1,
                            field->byteOffset });

            for (const auto& field : shape->fields)
            {
                if (field.name == nullptr)
                    continue;

                bool provided = false;

                for (const auto& emitField : stmt.emitFields)
                {
                    if (emitField.first == StringRef (field.name))
                    {
                        provided = true;
                        break;
                    }
                }

                if (provided)
                    continue;

                const auto zero = field.type == YdspValueType::boolType ? emitConstB (false)
                                 : isFloatValueType (field.type)         ? emitConstF (0.0)
                                                                         : emitConstI (0);

                emitInst ({ isFloatValueType (field.type) ? YdspIrOp::storeEventFieldF : YdspIrOp::storeEventFieldI,
                            -1,
                            zero,
                            -1,
                            -1,
                            field.byteOffset });
            }

            if (delay >= 0)
                emitInst ({ YdspIrOp::storeEventFieldI, -1, delay, -1, -1, offsetField });

            emitInst ({ YdspIrOp::emitEvent, -1, sampleOffset, -1, -1, endpointIndex, 0.0, static_cast<int64_t> (shape->shape) });

            break;
        }

        default:
            break;
    }
}

//==============================================================================

int YdspIrBuilder::emitLoopBound (const YdspStmt& stmt, YdspLoopBound& outBound)
{
    YdspLoopBound bound;

    if (! resolveLoopBoundForStmt (stmt, bound))
        return emitConstI (0);

    outBound = bound;

    switch (bound.kind)
    {
        case YdspLoopBoundKind::constant:
            return emitConstI (bound.constant);

        case YdspLoopBoundKind::blockSize:
            return blockSizeValue;

        case YdspLoopBoundKind::blockSizeMinusConst:
        {
            const auto k = emitConstI (bound.constant);
            return emitInst ({ YdspIrOp::subI, newValue (YdspValueType::int32Type), blockSizeValue, k });
        }

        case YdspLoopBoundKind::blockSizePlusConst:
        {
            const auto k = emitConstI (bound.constant);
            return emitInst ({ YdspIrOp::addI, newValue (YdspValueType::int32Type), blockSizeValue, k });
        }
    }

    return emitConstI (0);
}

//==============================================================================

bool YdspIrBuilder::resolveLoopBoundForStmt (const YdspStmt& stmt, YdspLoopBound& out) const
{
    if (stmt.endExpr == nullptr)
        return false;

    if (stmt.endExpr->viewSize)
    {
        out = { YdspLoopBoundKind::constant, resolveArrayView (*stmt.endExpr->children[0]).length };
        return true;
    }

    if (stmt.endExpr->kind == YdspExprKind::intLiteral)
    {
        const auto value = static_cast<long long> (stmt.endExpr->integer);
        if (value < 0 || value > std::numeric_limits<int32_t>::max())
            return false;

        out = { YdspLoopBoundKind::constant, static_cast<int> (value) };
        return true;
    }

    if (stmt.endExpr->kind == YdspExprKind::identifier && stmt.endExpr->text == "blockSize")
    {
        out = { YdspLoopBoundKind::blockSize, 0 };
        return true;
    }

    if (stmt.endExpr->kind == YdspExprKind::binary && stmt.endExpr->children.size() == 2)
    {
        const auto& lhs = *stmt.endExpr->children[0];
        const auto& rhs = *stmt.endExpr->children[1];

        const bool lhsIsBlockSize = lhs.kind == YdspExprKind::identifier && lhs.text == "blockSize";
        const bool rhsIsBlockSize = rhs.kind == YdspExprKind::identifier && rhs.text == "blockSize";

        if (stmt.endExpr->op == YdspOperator::sub && lhsIsBlockSize && rhs.kind == YdspExprKind::intLiteral)
        {
            const auto value = static_cast<long long> (rhs.integer);
            if (value < 0 || value > std::numeric_limits<int32_t>::max())
                return false;

            out = { YdspLoopBoundKind::blockSizeMinusConst, static_cast<int> (value) };
            return true;
        }

        if (stmt.endExpr->op == YdspOperator::add && (lhsIsBlockSize || rhsIsBlockSize))
        {
            const auto& constSide = lhsIsBlockSize ? rhs : lhs;

            if (constSide.kind == YdspExprKind::intLiteral)
            {
                const auto value = static_cast<long long> (constSide.integer);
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

int YdspIrBuilder::lowerVectorLane (const YdspExpr& base, int lane, int value)
{
    if (base.kind != YdspExprKind::identifier)
        return lowerVector (base)[static_cast<size_t> (lane)];

    if (const auto it = locals.find (base.text + "." + String (lane)); it != locals.end())
    {
        if (value >= 0)
            assignLocal (it->second, value);
        return it->second;
    }

    constexpr auto type = YdspValueType::float32Type;
    if (const auto* state = findState (base.text))
    {
        const auto slot = stateScalarSlot (state) + lane;
        if (value >= 0)
            return emitInst ({ YdspIrOp::storeStateF, -1, coerceTo (value, type), -1, -1, slot });
        return emitInst ({ YdspIrOp::loadStateF, newValue (type), slot });
    }

    diagnostics.addError (base.location, "Unknown vector '" + base.text + "'");
    return emitConstF (0.0);
}

void YdspIrBuilder::bindVector (std::unordered_map<String, int>& destination, const String& name, int width, const YdspExpr* value)
{
    VectorLanes lanes {};
    if (value != nullptr)
        lanes = lowerVector (*value);
    else
        lanes.fill (emitConstF (0.0));
    for (int i = 0; i < width; ++i)
        destination[name + "." + String (i)] = emitInst ({ YdspIrOp::movF, newValue (YdspValueType::float32Type), lanes[static_cast<size_t> (i)] });
}

YdspIrBuilder::VectorLanes YdspIrBuilder::lowerVector (const YdspExpr& expr)
{
    constexpr auto type = YdspValueType::float32Type;
    const auto width = static_cast<size_t> (expr.vectorWidth);
    VectorLanes lanes {};
    if (expr.kind == YdspExprKind::identifier)
    {
        for (size_t i = 0; i < width; ++i)
            lanes[i] = lowerVectorLane (expr, static_cast<int> (i));
    }
    else if (expr.kind == YdspExprKind::call && expr.functionIndex >= 0)
    {
        std::vector<int> results;
        lowerFunctionCall (expr, &results);
        std::copy (results.begin(), results.end(), lanes.begin());
    }
    else if (expr.kind == YdspExprKind::call)
    {
        // Snapshot arguments before later calls or a whole-vector assignment can change them.
        for (size_t i = 0; i < expr.children.size(); ++i)
        {
            const auto value = coerceTo (lowerExpr (*expr.children[i]), type);
            lanes[i] = emitInst ({ YdspIrOp::movF, newValue (type), value });
        }
        if (expr.children.size() == 1)
            lanes.fill (lanes[0]);
    }
    else if (expr.kind == YdspExprKind::unary)
    {
        lanes = lowerVector (*expr.children[0]);
        for (size_t i = 0; i < width; ++i)
            lanes[i] = emitInst ({ YdspIrOp::negF, newValue (type), lanes[i] });
    }
    else
    {
        lanes = lowerVector (*expr.children[0]);
        const auto rhs = lowerVector (*expr.children[1]);
        const auto op = expr.op == YdspOperator::add ? YdspIrOp::addF
                      : expr.op == YdspOperator::sub ? YdspIrOp::subF
                      : expr.op == YdspOperator::mul ? YdspIrOp::mulF : YdspIrOp::divF;
        for (size_t i = 0; i < width; ++i)
            lanes[i] = emitBinary (op, type, lanes[i], rhs[i]);
    }
    return lanes;
}

void YdspIrBuilder::bindStruct (std::unordered_map<String, int>& destination, const String& name, const YdspStructDecl& structure, const YdspExpr* value)
{
    const auto fields = lowerStruct (structure, value);
    const auto& leaves = processor.scalarFields (structure);
    for (size_t i = 0; i < fields.size(); ++i)
        destination[name + "." + leaves[i].name] = fields[i];
}

std::vector<int> YdspIrBuilder::lowerStruct (const YdspStructDecl& structure, const YdspExpr* value)
{
    std::vector<int> fields;
    const auto& leaves = processor.scalarFields (structure);
    fields.reserve (leaves.size());
    if (value != nullptr && value->kind == YdspExprKind::call && value->functionIndex >= 0)
    {
        lowerFunctionCall (*value, &fields);
        return fields;
    }

    const bool indexed = value != nullptr && value->kind == YdspExprKind::index;
    const auto index = indexed ? lowerExpr (*value->children[1]) : -1;
    const auto* source = indexed ? value->children[0].get() : value;
    const auto path = source != nullptr ? dottedPathOf (*source) : String();
    if (source != nullptr && source->kind == YdspExprKind::member && path.isEmpty())
    {
        const auto& parent = *source->children[0];
        const auto slots = lowerStruct (*findStructDecl (parent.structName), &parent);
        const auto offset = static_cast<size_t> (source->integer);
        if (offset + leaves.size() > slots.size())
            return {};
        return { slots.begin() + offset, slots.begin() + offset + leaves.size() };
    }

    const bool constructing = source != nullptr && source->kind == YdspExprKind::call;
    const auto& inputs = constructing ? structure.fields : leaves;
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        const auto& field = inputs[i];
        if (field.structName.isNotEmpty())
        {
            const auto child = lowerStruct (*findStructDecl (field.structName), source->children[i].get());
            if (child.empty())
                return {};
            fields.insert (fields.end(), child.begin(), child.end());
            continue;
        }
        const auto type = toStorageType (field.type);
        int initial;
        if (source == nullptr)
            initial = isFloatValueType (type) ? emitConstFFor (0.0, type) : emitConstIFor (0, type);
        else if (constructing)
            initial = coerceTo (lowerExpr (*source->children[i]), type);
        else if (const auto it = locals.find (path + "." + field.name); it != locals.end())
            initial = it->second;
        else
        {
            const auto* state = findState (source->text);
            const auto entry = layout.structFieldBases.find ({ state, static_cast<int> (i) });
            if (entry == layout.structFieldBases.end())
            {
                diagnostics.addError (source->location, "Cannot resolve struct field '" + field.name + "'");
                return {};
            }
            const auto base = entry->second;
            initial = indexed ? emitCheckedMemory (isFloatValueType (type) ? YdspIrOp::loadStateArrayF : YdspIrOp::loadStateArrayI,
                                                   type, base, index, emitConstI (state->arraySize))
                              : emitInst ({ isFloatValueType (type) ? YdspIrOp::loadStateF : YdspIrOp::loadStateI, newValue (type), base });
        }
        fields.push_back (emitInst ({ moveOpcodeFor (type), newValue (type), initial }));
    }
    return fields;
}

void YdspIrBuilder::assignLocal (int slot, int value)
{
    const auto type = valueTypes[static_cast<size_t> (slot)];
    emitInst ({ moveOpcodeFor (type), slot, coerceTo (value, type) });
    intConstPayloads.erase (slot);
    floatConstPayloads.erase (slot);
    indexUpperBounds.erase (slot);
    forgetOutputsHeldIn (slot);
}

void YdspIrBuilder::forgetOutputsHeldIn (int reg)
{
    std::erase_if (lastOutputValue, [reg] (const auto& entry) { return entry.second == reg; });
}

void YdspIrBuilder::forgetOutputsWrittenBy (const YdspStmt& stmt)
{
    const auto writes = [&] (const String& name)
    {
        std::unordered_set<int> visited;
        return detail::stmtWritesArrayThroughCalls (stmt, name, processor.decl->functions, visited);
    };

    std::erase_if (lastOutputValue, [&] (const auto& output)
    {
        if (writes (processor.outputStreams[output.first]->name))
            return true;

        for (const auto& [name, reg] : locals)
            if (reg == output.second && writes (name.upToFirstOccurrenceOf (".", false, false)))
                return true;

        for (const auto& [state, reg] : stateRegs)
            if (reg == output.second && writes (state->name))
                return true;

        return false;
    });
}

void YdspIrBuilder::lowerAssignment (const YdspStmt& stmt)
{
    const auto& target = *stmt.target;
    if (stmt.value->vectorWidth != 0)
    {
        const auto lanes = lowerVector (*stmt.value);
        for (int i = 0; i < stmt.value->vectorWidth; ++i)
            lowerVectorLane (target, i, lanes[static_cast<size_t> (i)]);
        return;
    }
    if (stmt.value->structName.isNotEmpty())
    {
        // Snapshot all fields before updating any of them, e.g. p = Pair (p.y, p.x).
        const auto& structure = *findStructDecl (stmt.value->structName);
        const auto fields = lowerStruct (structure, stmt.value.get());
        const auto& leaves = processor.scalarFields (structure);
        const auto path = dottedPathOf (target);
        for (size_t i = 0; i < fields.size(); ++i)
            assignLocal (lowerIdentifier (path + "." + leaves[i].name, target.location), fields[i]);
        return;
    }
    const auto value = holdAcross (lowerExpr (*stmt.value), target);

    if (target.kind == YdspExprKind::index && target.children[0]->vectorWidth != 0)
    {
        lowerVectorLane (*target.children[0], static_cast<int> (target.integer), value);
        return;
    }

    if (const auto it = locals.find (dottedPathOf (target)); it != locals.end())
    {
        assignLocal (it->second, value);
        return;
    }

    if (target.kind == YdspExprKind::identifier)
    {
        if (const auto* endpoint = findEndpoint (target.text))
        {
            const auto endpointType = toStorageType (endpoint->type);

            switch (endpoint->kind)
            {
                case YdspEndpointKind::outputStream:
                {
                    const auto valueCoerced = coerceTo (value, endpointType);
                    emitInst ({ YdspIrOp::storeOutput, -1, sampleIndex, valueCoerced, -1, endpointStreamIndex (endpoint) });
                    lastOutputValue[static_cast<size_t> (endpointStreamIndex (endpoint))] = valueCoerced;
                    return;
                }

                case YdspEndpointKind::inputParameter:
                    emitInst ({ YdspIrOp::storeParam, -1, coerceTo (value, endpointType), -1, -1, endpointValueIndex (endpoint) });
                    return;

                case YdspEndpointKind::outputParameter:
                    emitInst ({ YdspIrOp::storeParamOut, -1, coerceTo (value, endpointType), -1, -1, endpointValueIndex (endpoint) });
                    return;

                default:
                    diagnostics.addError (target.location, "Invalid assignment target '" + target.text + "'");
                    return;
            }
        }

        if (const auto* state = findState (target.text))
        {
            if (state->arraySize > 0)
            {
                diagnostics.addError (target.location, "State array '" + target.text + "' must be indexed");
                return;
            }

            lowerStateStore (state, value);
            return;
        }

        diagnostics.addError (target.location, "Unknown assignment target '" + target.text + "'");
        return;
    }

    if (target.kind == YdspExprKind::index)
    {
        const auto& base = *target.children[0];
        const auto index = holdAcross (lowerExpr (*target.children[1]), base);

        if (base.kind == YdspExprKind::member)
        {
            int structBase = 0, stride = 0, instanceIndex = -1, fieldLength = 0, instanceCount = 0;
            YdspValueType structType = YdspValueType::float32Type;

            if (resolveStructFieldLayout (base, structBase, stride, instanceIndex, structType, fieldLength, instanceCount))
            {
                emitCheckedMemory (isFloatValueType (structType) ? YdspIrOp::storeStateArrayF : YdspIrOp::storeStateArrayI,
                                   structType, structBase, index, emitConstI (fieldLength), coerceTo (value, structType), instanceIndex, emitConstI (instanceCount), emitConstI (stride));
                return;
            }

            diagnostics.addError (target.location, "Invalid struct field index assignment target");
            return;
        }

        if (base.kind != YdspExprKind::identifier)
        {
            diagnostics.addError (target.location, "Invalid array assignment target");
            return;
        }

        if (const auto* state = findState (base.text))
        {
            if (state->arraySize <= 0)
            {
                diagnostics.addError (base.location, "Cannot index scalar state '" + base.text + "'");
                return;
            }

            const auto stateType = toStorageType (state->type);

            emitCheckedMemory (stateIsInt (state) ? YdspIrOp::storeStateArrayI : YdspIrOp::storeStateArrayF,
                               stateType, stateArrayBase (state), index, emitConstI (state->arraySize), coerceTo (value, stateType), -1, 0, 0,
                               provenArrayAccesses != nullptr && provenArrayAccesses->count (&target) != 0);
            return;
        }

        if (const auto* endpoint = findEndpoint (base.text);
            endpoint != nullptr && endpoint->kind == YdspEndpointKind::outputStream)
        {
            emitCheckedMemory (YdspIrOp::storeOutput, toStorageType (endpoint->type), endpointStreamIndex (endpoint), index, blockSizeValue, coerceTo (value, toStorageType (endpoint->type)));
            return;
        }

        diagnostics.addError (base.location, "Invalid array assignment target '" + base.text + "'");
        return;
    }

    if (target.kind == YdspExprKind::member)
    {
        int structBase = 0, stride = 0, instanceIndex = -1, fieldLength = 0, instanceCount = 0;
        YdspValueType structType = YdspValueType::float32Type;

        if (! resolveStructFieldLayout (target, structBase, stride, instanceIndex, structType, fieldLength, instanceCount))
        {
            diagnostics.addError (target.location, "Invalid struct member assignment target");
            return;
        }

        if (stride == 0)
        {
            emitInst ({ isFloatValueType (structType) ? YdspIrOp::storeStateF : YdspIrOp::storeStateI,
                        -1,
                        coerceTo (value, structType),
                        -1,
                        -1,
                        structBase });
        }
        else
        {
            emitCheckedMemory (isFloatValueType (structType) ? YdspIrOp::storeStateArrayF : YdspIrOp::storeStateArrayI,
                               structType, structBase, instanceIndex, emitConstI (instanceCount), coerceTo (value, structType));
        }

        return;
    }

    diagnostics.addError (target.location, "Invalid assignment target");
}

} // namespace yup
