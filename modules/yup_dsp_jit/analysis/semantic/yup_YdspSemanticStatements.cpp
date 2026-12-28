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

void YdspSemanticAnalyzer::analyzeStatement (const YdspStmt& stmt, YdspAnalyzedProcessor& proc)
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        error (stmt.location, "Statement nested too deeply");
        return;
    }

    switch (stmt.kind)
    {
        case YdspStmtKind::returnStmt:
        {
            if (currentFunction != nullptr && currentFunction->returnStruct.isNotEmpty())
            {
                if (stmt.returnExpr != nullptr)
                    analyzeValue (*stmt.returnExpr, proc, nullptr, true);
                if (stmt.returnExpr == nullptr || stmt.returnExpr->structName != currentFunction->returnStruct)
                    error (stmt.location, "Expected a return value of struct type '" + currentFunction->returnStruct + "'");
                break;
            }
            if (currentFunction != nullptr && currentFunction->returnWidth != 0)
            {
                if (stmt.returnExpr != nullptr)
                    analyzeValue (*stmt.returnExpr, proc);
                if (stmt.returnExpr == nullptr || stmt.returnExpr->vectorWidth != currentFunction->returnWidth)
                    error (stmt.location, "Expected a return value of type float<" + String (currentFunction->returnWidth) + ">");
                break;
            }
            if (currentFunction != nullptr && ! currentFunction->tupleTypes.empty())
            {
                const auto& types = currentFunction->tupleTypes;
                if (types.size() != stmt.tupleValues.size())
                {
                    error (stmt.location, "Expected " + String (static_cast<int> (types.size())) + " parenthesized return values");
                    break;
                }
                for (size_t i = 0; i < types.size(); ++i)
                {
                    auto& value = *stmt.tupleValues[i];
                    const auto actual = analyzeExpr (value, proc);
                    const auto expected = toValueType (types[i]);
                    if (! canCoerce (actual, expected) && ! isAdaptableTo (value, expected) && ! isImplicitlyConvertibleTo (actual, expected))
                        error (value.location, "Result " + String (static_cast<int> (i + 1)) + " must have type '" + typeName (expected) + "'");
                }
                break;
            }
            if (currentFunction == nullptr)
            {
                error (stmt.location, "return is only allowed inside a function");
                break;
            }
            const auto expected = toValueType (currentFunction->returnType);
            if (stmt.returnExpr == nullptr)
            {
                if (currentFunction->hasReturnType)
                    error (stmt.location, "Expected a return value of type '" + typeName (expected) + "'");
                break;
            }
            const auto actual = analyzeExpr (*stmt.returnExpr, proc);
            if (currentFunction->hasReturnType && ! canCoerce (actual, expected) && ! isAdaptableTo (*stmt.returnExpr, expected) && ! isImplicitlyConvertibleTo (actual, expected))
                error (stmt.returnExpr->location, "Cannot return a '" + typeName (actual) + "' value from a function of type '" + typeName (expected) + "' (use an explicit cast)");
            break;
        }

        case YdspStmtKind::block:
        {
            // Match arms are an if-chain. Check their keys after constant substitution.
            if (stmt.children.size() == 2 && stmt.children.front()->isMatchSelector)
            {
                std::unordered_set<int64> patterns;
                for (auto* arm = stmt.children.back().get(); arm != nullptr && arm->kind == YdspStmtKind::ifStmt; arm = arm->elseStmt.get())
                {
                    const auto& condition = *arm->cond;
                    int64 key = condition.kind == YdspExprKind::identifier ? 1 : 0;
                    if (condition.kind == YdspExprKind::binary)
                    {
                        const auto& pattern = *condition.children[1];
                        if (pattern.kind != YdspExprKind::intLiteral)
                        {
                            error (pattern.location, "Expected an integer or boolean literal or an integer constant in a match arm");
                            continue;
                        }
                        key = pattern.integer;
                    }
                    if (! patterns.insert (key).second)
                        error (arm->location, "Duplicate match pattern");
                }
            }

            pushLocalScope();

            for (const auto& child : stmt.children)
                analyzeStatement (*child, proc);

            popLocalScope();

            break;
        }

        case YdspStmtKind::fftStmt:
        case YdspStmtKind::ifftStmt:
        {
            if (isInitMode || isEventHandlerMode || currentFunction != nullptr)
            {
                error (stmt.location, "fft and ifft are only allowed in process");
                break;
            }

            const auto bufferLength = [&] (const YdspExpr& expr)
            {
                YdspSymbolInfo info;
                if (expr.kind != YdspExprKind::identifier || ! findSymbol (expr.text, info)
                    || info.kind != YdspSymbolKind::stateArray || info.type != YdspValueType::float32Type || info.structType != nullptr)
                {
                    error (expr.location, "fft and ifft require whole float32 state arrays");
                    return 0;
                }
                return procStates[static_cast<size_t> (info.index)]->arraySize;
            };

            const auto inverse = stmt.kind == YdspStmtKind::ifftStmt;
            const auto size = bufferLength (inverse ? *stmt.target : *stmt.value);
            const auto spectrum = bufferLength (inverse ? *stmt.value : *stmt.target);
            if (size == 0 || spectrum == 0)
                break;
            if (! YdspTransform::supportsSize (size))
                error (stmt.location, "FFT size must be a power of two from 64 to 65536");
            else if (spectrum != 2 * size)
                error (stmt.location, "FFT spectrum must have twice the length of the sample array");
            break;
        }

        case YdspStmtKind::traceStmt:
        {
            for (const auto& value : stmt.traceValues)
            {
                const auto type = analyzeExpr (*value, proc);
                if (type != YdspValueType::float32Type && type != YdspValueType::float64Type
                    && type != YdspValueType::int32Type && type != YdspValueType::int64Type && type != YdspValueType::boolType)
                    error (value->location, "trace placeholders require scalar numeric or bool variables");
            }
            break;
        }

        case YdspStmtKind::localDecl:
        {
            if (! stmt.tupleNames.empty())
            {
                const YdspFuncDecl* tuple = nullptr;
                if (stmt.value != nullptr && stmt.value->kind == YdspExprKind::call)
                    analyzeExpr (*stmt.value, proc, &tuple);
                if (tuple == nullptr || tuple->tupleTypes.size() != stmt.tupleNames.size())
                {
                    error (stmt.location, "Destructuring requires a function call with one result per name");
                    break;
                }
                for (size_t i = 0; i < stmt.tupleNames.size(); ++i)
                {
                    YdspSymbolInfo info;
                    info.kind = YdspSymbolKind::local;
                    info.type = toValueType (tuple->tupleTypes[i]);
                    info.isLet = true;
                    addSymbol (stmt.tupleNames[i], info, stmt.location);
                }
                break;
            }
            const bool allowStruct = stmt.structName.isNotEmpty() || (stmt.isLet && ! stmt.isMatchSelector);
            const auto valueType = stmt.value != nullptr ? analyzeValue (*stmt.value, proc, nullptr, allowStruct) : YdspValueType::float32Type;
            if (stmt.structName.isNotEmpty() || (allowStruct && stmt.value != nullptr && stmt.value->structName.isNotEmpty()))
            {
                YdspSymbolInfo info;
                info.structType = stmt.structName.isNotEmpty() ? valueStruct (stmt.structName, stmt.location) : findStruct (stmt.value->structName);
                info.isLet = stmt.isLet;
                if (! stmt.isLet && stmt.value != nullptr && stmt.value->structName != stmt.structName)
                    error (stmt.location, "Expected an initializer of struct type '" + stmt.structName + "'");
                addSymbol (stmt.name, info, stmt.location);
                break;
            }
            YdspValueType type = YdspValueType::float32Type;

            if (stmt.value != nullptr)
            {
                if (stmt.hasDeclType && stmt.vectorWidth != stmt.value->vectorWidth)
                    error (stmt.location, "Initializer does not match the declared vector width");
                else if (stmt.hasDeclType)
                {
                    type = toValueType (stmt.declType);

                    if (! canCoerce (valueType, type) && ! isAdaptableTo (*stmt.value, type) && ! isImplicitlyConvertibleTo (valueType, type))
                        error (stmt.value->location, "Cannot initialize a '" + yup::toString (stmt.declType) + "' local with a '" + typeName (valueType) + "' value (use an explicit cast)");
                }
                else
                {
                    type = valueType; // 'let' infers its type
                }
            }
            else if (stmt.hasDeclType)
            {
                type = toValueType (stmt.declType);
            }
            else
            {
                error (stmt.location, "A local declaration needs a type or an initializer");
            }

            if (stmt.isMatchSelector && ! isIntValueType (type) && type != YdspValueType::boolType)
                error (stmt.location, "The match selector must be an integer or bool expression");

            YdspSymbolInfo info;
            info.kind = YdspSymbolKind::local;
            info.type = type;
            info.isLet = stmt.isLet;
            info.vectorWidth = stmt.value != nullptr ? stmt.value->vectorWidth : stmt.vectorWidth;

            addSymbol (stmt.name, info, stmt.location);

            break;
        }

        case YdspStmtKind::assign:
        {
            YdspSymbolInfo info;
            const auto* root = stmt.target.get();
            while (! root->children.empty())
                root = root->children.front().get();
            functionHasSideEffects |= findSymbol (root->text, info) && info.kind != YdspSymbolKind::local;

            if (stmt.target->kind == YdspExprKind::identifier && findSymbol (stmt.target->text, info) && info.vectorWidth != 0)
            {
                if (info.isLet)
                    error (stmt.location, "Cannot assign to the immutable local '" + stmt.target->text + "'");
                analyzeValue (*stmt.value, proc);
                if (stmt.value->vectorWidth != info.vectorWidth)
                    error (stmt.location, "Assignment does not match the target vector width");
                break;
            }
            const auto targetType = analyzeLvalue (*stmt.target, proc);

            if (stmt.target->structName.isNotEmpty())
            {
                if (stmt.value != nullptr)
                    analyzeValue (*stmt.value, proc, nullptr, true);
                if (stmt.value == nullptr || stmt.value->structName != stmt.target->structName)
                    error (stmt.location, "Expected a value of struct type '" + stmt.target->structName + "'");
                break;
            }

            if (stmt.value != nullptr)
            {
                const auto valueType = analyzeExpr (*stmt.value, proc);

                if (targetType.has_value() && ! canCoerce (valueType, *targetType) && ! isAdaptableTo (*stmt.value, *targetType) && ! isImplicitlyConvertibleTo (valueType, *targetType))
                    error (stmt.value->location, "Cannot assign a '" + typeName (valueType) + "' value to a '" + typeName (*targetType) + "' target (use an explicit cast)");
            }

            break;
        }

        case YdspStmtKind::ifStmt:
        {
            if (stmt.cond != nullptr)
            {
                const auto condType = analyzeExpr (*stmt.cond, proc);

                if (! canCoerce (condType, YdspValueType::boolType))
                    error (stmt.cond->location, "The if condition must be a boolean expression");
            }

            if (stmt.thenStmt != nullptr)
            {
                pushLocalScope();
                analyzeStatement (*stmt.thenStmt, proc);
                popLocalScope();
            }

            if (stmt.elseStmt != nullptr)
            {
                pushLocalScope();
                analyzeStatement (*stmt.elseStmt, proc);
                popLocalScope();
            }

            break;
        }

        case YdspStmtKind::forStmt:
        {
            const auto shadowed = symbols.find (stmt.name);
            const auto hadShadowed = shadowed != symbols.end();
            const auto shadowedInfo = hadShadowed ? shadowed->second : YdspSymbolInfo {};

            if (hadShadowed && shadowedInfo.kind != YdspSymbolKind::local && shadowedInfo.kind != YdspSymbolKind::builtinConstant)
                error (stmt.location, "Loop variable '" + stmt.name + "' shadows an existing symbol");

            YdspSymbolInfo loopVar;
            loopVar.kind = YdspSymbolKind::local;
            loopVar.type = YdspValueType::int32Type;
            loopVar.isLet = true;

            symbols[stmt.name] = loopVar;

            if (stmt.startExpr != nullptr)
            {
                const auto startType = analyzeExpr (*stmt.startExpr, proc);

                if (! canCoerce (startType, YdspValueType::int32Type) && ! isAdaptableTo (*stmt.startExpr, YdspValueType::int32Type))
                    error (stmt.startExpr->location, "The loop start bound must be an int32 (use int32(...) to convert)");
            }

            if (stmt.endExpr != nullptr)
            {
                const auto endType = analyzeExpr (*stmt.endExpr, proc);

                if (! canCoerce (endType, YdspValueType::int32Type) && ! isAdaptableTo (*stmt.endExpr, YdspValueType::int32Type))
                    error (stmt.endExpr->location, "The loop end bound must be an int32 (use int32(...) to convert)");

                YdspLoopBound bound;

                if (! stmt.endExpr->viewSize && ! resolveLoopBound (*stmt.endExpr, bound))
                {
                    error (stmt.endExpr->location,
                           "Loop bound must be statically provable: an integer literal, blockSize, or blockSize +/- an integer literal");
                }
                else if (bound.kind != YdspLoopBoundKind::constant)
                {
                    functionLoopsOverBlock = true;
                    if (isEventHandlerMode)
                        error (stmt.endExpr->location, "Loop bounds in an event handler must be compile-time constants");
                }
            }

            ++loopDepth;

            if (stmt.body != nullptr)
                analyzeStatement (*stmt.body, proc);

            --loopDepth;

            if (hadShadowed)
                symbols[stmt.name] = shadowedInfo;
            else
                symbols.erase (stmt.name);

            break;
        }

        case YdspStmtKind::cancelStmt:
        case YdspStmtKind::emitStmt:
        {
            functionHasSideEffects = true;
            if (isInitMode || isBlockMode)
            {
                error (stmt.location, "emit is not allowed in init or block-mode process (only in the per-sample process body or an event handler)");
                break;
            }

            if (std::none_of (proc.outputEvents.begin(), proc.outputEvents.end(), [&] (const auto* endpoint) { return endpoint->name == stmt.endpointName; }))
                error (stmt.location, "Unknown emit target '" + stmt.endpointName + "'");

            if (stmt.kind == YdspStmtKind::cancelStmt)
                break;

            if (stmt.value != nullptr && analyzeExpr (*stmt.value, proc) != YdspValueType::int32Type)
                error (stmt.value->location, "Emit delay must be int32 (host samples)");

            const auto* shapeDesc = findEventShape (stmt.shapeName, proc.customEventShapes);

            if (shapeDesc == nullptr)
            {
                error (stmt.location, "Unknown event shape '" + stmt.shapeName + "' (expected one of " + eventShapeNameList (proc.customEventShapes) + ")");
                break;
            }

            if (static_cast<int> (shapeDesc->shape) > numBuiltinEventShapes)
            {
                for (const auto& field : shapeDesc->fields)
                {
                    if (field.name == nullptr)
                        break;

                    const auto count = std::count_if (stmt.emitFields.begin(), stmt.emitFields.end(), [&] (const auto& entry)
                    {
                        return entry.first == StringRef (field.name);
                    });

                    if (count != 1)
                        error (stmt.location, "Emit '" + stmt.shapeName + "' requires field '" + String (field.name) + "' exactly once");
                }
            }

            for (const auto& [fieldName, valueExpr] : stmt.emitFields)
            {
                const auto* field = findEventField (*shapeDesc, fieldName);

                if (field == nullptr)
                {
                    error (valueExpr->location, "Event '" + stmt.shapeName + "' has no field '" + fieldName + "' (expected " + eventShapeFieldList (*shapeDesc) + ")");
                    continue;
                }

                const auto valueType = analyzeExpr (*valueExpr, proc);

                if (! canCoerce (valueType, field->type) && ! isAdaptableTo (*valueExpr, field->type))
                    error (valueExpr->location, "Cannot pass a '" + typeName (valueType) + "' value for emit field '" + fieldName + "' of type '" + typeName (field->type) + "' (use an explicit cast)");
            }

            break;
        }

        default:
            break;
    }
}

//==============================================================================

void YdspSemanticAnalyzer::analyzeArrayIndex (YdspExpr& expr, YdspAnalyzedProcessor& proc)
{
    const auto type = analyzeExpr (expr, proc);
    if (! canCoerce (type, YdspValueType::int32Type) && ! isAdaptableTo (expr, YdspValueType::int32Type))
        error (expr.location, "Array indices must be int32 (use int32(...) to convert)");
}

void YdspSemanticAnalyzer::analyzeVectorLane (YdspExpr& expr)
{
    const auto& index = *expr.children[1];
    if (! tryIntegerLiteral (index, expr.integer))
        error (index.location, "A vector lane requires an integer literal");
    else if (expr.integer < 0 || expr.integer >= expr.children[0]->vectorWidth)
        error (index.location, "Vector lane is out of bounds");
}

YdspValueType YdspSemanticAnalyzer::analyzeExpr (YdspExpr& expr, YdspAnalyzedProcessor& proc, const YdspFuncDecl** tuple)
{
    const auto type = analyzeValue (expr, proc, tuple);
    if (expr.vectorWidth != 0)
        error (expr.location, "A vector must be indexed in a scalar expression");
    return type;
}

YdspValueType YdspSemanticAnalyzer::analyzeValue (YdspExpr& expr, YdspAnalyzedProcessor& proc, const YdspFuncDecl** tuple, bool allowStruct)
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        error (expr.location, "Expression nested too deeply");
        return YdspValueType::float32Type;
    }

    if (allowStruct && analyzeStructValue (expr, proc) != nullptr)
        return YdspValueType::float32Type; // ranked by name

    switch (expr.kind)
    {
        case YdspExprKind::intLiteral:
            return expr.integer >= std::numeric_limits<int32_t>::min() && expr.integer <= std::numeric_limits<int32_t>::max()
                       ? YdspValueType::int32Type : YdspValueType::int64Type;

        case YdspExprKind::floatLiteral:
            return YdspValueType::float32Type;

        case YdspExprKind::boolLiteral:
            return YdspValueType::boolType;

        case YdspExprKind::identifier:
        {
            YdspSymbolInfo info;

            if (! findSymbol (expr.text, info))
            {
                error (expr.location, "Unknown symbol '" + expr.text + "'");
                return YdspValueType::float32Type;
            }

            if (info.kind == YdspSymbolKind::inputStream || info.kind == YdspSymbolKind::outputStream)
            {
                functionAccessesStreams = true;
                if (isInitMode)
                    error (expr.location, "Streams are not accessible during init");
            }

            if (info.structType != nullptr && ! info.isArray)
            {
                error (expr.location, "Struct '" + expr.text + "' must be accessed via a member ('.') in a scalar expression");
                return YdspValueType::float32Type;
            }

            if (info.isArray)
                error (expr.location, "Array '" + expr.text + "' must be indexed");

            expr.vectorWidth = info.vectorWidth;

            if (info.kind == YdspSymbolKind::eventParam && currentEventShape != nullptr)
            {
                error (expr.location, "Event value '" + expr.text + "' must be accessed via a member (" + eventShapeFieldList (*currentEventShape) + ")");
                return YdspValueType::float32Type;
            }

            return info.type;
        }

        case YdspExprKind::member:
        {
            const auto memberType = [&] (const YdspStructField& field)
            {
                expr.structName = field.structName;
                if (! allowStruct && expr.structName.isNotEmpty())
                    error (expr.location, "Struct field '" + expr.text + "' cannot be used in a scalar expression");
                return toValueType (field.type);
            };

            if (! expr.children.empty() && (expr.children[0]->kind == YdspExprKind::call || expr.children[0]->kind == YdspExprKind::member))
            {
                auto& base = *expr.children[0];
                analyzeValue (base, proc, nullptr, true);
                if (const auto* structure = findStruct (base.structName))
                {
                    size_t offset = 0;
                    for (const auto& field : structure->fields)
                    {
                        if (field.name == expr.text)
                        {
                            expr.integer = static_cast<int64> (offset);
                            return memberType (field);
                        }
                        const auto* child = findStruct (field.structName);
                        offset += child == nullptr ? 1 : proc.scalarFields (*child).size();
                    }
                    error (expr.location, "Struct '" + structure->name + "' has no field '" + expr.text + "'");
                }
                else
                    error (expr.location, "Member access requires a struct result");
                return YdspValueType::float32Type;
            }
            if (! expr.children.empty() && expr.children[0]->kind == YdspExprKind::index
                && ! expr.children[0]->children.empty())
                analyzeArrayIndex (*expr.children[0]->children[1], proc);

            if (isEventHandlerMode && currentEventShape != nullptr
                && ! expr.children.empty() && expr.children[0]->kind == YdspExprKind::identifier)
            {
                YdspSymbolInfo info;

                if (findSymbol (expr.children[0]->text, info) && info.kind == YdspSymbolKind::eventParam)
                {
                    if (const auto* field = findEventField (*currentEventShape, expr.text))
                        return field->type;

                    error (expr.location, "Event '" + String (currentEventShape->name) + "' has no field '" + expr.text + "' (expected " + eventShapeFieldList (*currentEventShape) + ")");
                    return YdspValueType::float32Type;
                }
            }

            if (expr.children.empty())
                return YdspValueType::float32Type;

            const YdspStateDecl* state = nullptr;
            const YdspStructField* field = nullptr;

            if (! resolveStructField (*expr.children[0], expr.text, state, field))
                return YdspValueType::float32Type;

            if (field->arraySize > 0)
            {
                error (expr.location, "Array field '" + expr.text + "' must be indexed");
                return YdspValueType::float32Type;
            }

            return memberType (*field);
        }

        case YdspExprKind::unary:
        {
            const auto operandType = analyzeValue (*expr.children[0], proc);
            if (expr.op == YdspOperator::neg)
                expr.vectorWidth = expr.children[0]->vectorWidth;

            if (expr.op == YdspOperator::notL)
            {
                if (! canCoerce (operandType, YdspValueType::boolType))
                    error (expr.location, "'!' requires a boolean operand");

                return YdspValueType::boolType;
            }

            if (expr.op == YdspOperator::notI)
            {
                if (! isIntValueType (operandType))
                    error (expr.location, "'~' requires an integer operand");

                return operandType;
            }

            return operandType; // unary minus preserves the operand type
        }

        case YdspExprKind::binary:
        {
            const auto lhsType = analyzeValue (*expr.children[0], proc);
            const auto rhsType = analyzeValue (*expr.children[1], proc);
            const auto lhsWidth = expr.children[0]->vectorWidth;
            const auto rhsWidth = expr.children[1]->vectorWidth;
            if (lhsWidth != 0 || rhsWidth != 0)
            {
                if (lhsWidth != rhsWidth)
                    error (expr.location, "Vector operands must have equal widths");
                if (expr.op != YdspOperator::add && expr.op != YdspOperator::sub && expr.op != YdspOperator::mul && expr.op != YdspOperator::div)
                    error (expr.location, "Vector arithmetic supports only +, -, * and /");
                expr.vectorWidth = lhsWidth;
                return YdspValueType::float32Type;
            }

            switch (expr.op)
            {
                case YdspOperator::add:
                case YdspOperator::sub:
                case YdspOperator::mul:
                case YdspOperator::div:
                case YdspOperator::mod:
                {
                    const auto result = unifyTypes (*expr.children[0], lhsType, *expr.children[1], rhsType);

                    if (! result.has_value())
                        error (expr.location, "Cannot mix '" + typeName (lhsType) + "' and '" + typeName (rhsType) + "' operands (use an explicit cast)");

                    return result.value_or (lhsType);
                }

                case YdspOperator::lt:
                case YdspOperator::le:
                case YdspOperator::gt:
                case YdspOperator::ge:
                case YdspOperator::eq:
                case YdspOperator::ne:
                {
                    if (! unifyTypes (*expr.children[0], lhsType, *expr.children[1], rhsType).has_value())
                        error (expr.location, "Cannot compare '" + typeName (lhsType) + "' with '" + typeName (rhsType) + "' (use an explicit cast)");

                    return YdspValueType::boolType;
                }

                case YdspOperator::bitAnd:
                case YdspOperator::bitOr:
                case YdspOperator::bitXor:
                case YdspOperator::shl:
                case YdspOperator::shr:
                {
                    const auto result = unifyTypes (*expr.children[0], lhsType, *expr.children[1], rhsType);

                    if (! result.has_value())
                        error (expr.location, "Cannot mix '" + typeName (lhsType) + "' and '" + typeName (rhsType) + "' operands (use an explicit cast)");

                    const auto unifiedType = result.value_or (lhsType);

                    if (! isIntValueType (unifiedType))
                        error (expr.location, "Bitwise operators require integer operands");

                    return unifiedType;
                }

                case YdspOperator::andL:
                case YdspOperator::orL:
                {
                    if (! canCoerce (lhsType, YdspValueType::boolType) || ! canCoerce (rhsType, YdspValueType::boolType))
                        error (expr.location, "'&&' and '||' require boolean operands");

                    return YdspValueType::boolType;
                }

                default:
                    return YdspValueType::float32Type;
            }
        }

        case YdspExprKind::ternary:
        {
            const auto condType = analyzeExpr (*expr.children[0], proc);

            if (! canCoerce (condType, YdspValueType::boolType))
                error (expr.location, "The ternary condition must be a boolean expression");

            const auto thenType = analyzeExpr (*expr.children[1], proc);
            const auto elseType = analyzeExpr (*expr.children[2], proc);

            const auto result = unifyTypes (*expr.children[1], thenType, *expr.children[2], elseType);

            if (! result.has_value())
                error (expr.location, "The ternary branches must have compatible types (use an explicit cast)");

            return result.value_or (thenType);
        }

        case YdspExprKind::call:
        {
            if (expr.vectorWidth != 0 && expr.functionIndex < 0)
            {
                if (expr.children.size() != 1 && expr.children.size() != static_cast<size_t> (expr.vectorWidth))
                    error (expr.location, "Vector construction requires a single value or one argument per lane");
                for (const auto& lane : expr.children)
                    if (! isImplicitlyConvertibleTo (analyzeExpr (*lane, proc), YdspValueType::float32Type))
                        error (lane->location, "Expected a float32 lane value (use an explicit cast)");
                return YdspValueType::float32Type;
            }

            if (expr.text == "size" && expr.children.size() == 1)
            {
                if (const auto* array = arrayViewArgument (*expr.children[0]))
                {
                    validateSlice (*expr.children[0], *array, proc);
                    expr.viewSize = true;
                    return YdspValueType::int32Type;
                }
            }

            const auto* intrinsic = findIntrinsic (expr.text);

            if (intrinsic == nullptr)
            {
                // Analyze every argument (its symbols, its types, and any
                // nested calls) and check them against the parameter types.
                std::vector<YdspValueType> argTypes;
                argTypes.reserve (expr.children.size());

                for (const auto& arg : expr.children)
                {
                    if (const auto* array = arrayViewArgument (*arg))
                    {
                        validateSlice (*arg, *array, proc);
                        argTypes.push_back (array->type);
                    }
                    else
                        argTypes.push_back (analyzeValue (*arg, proc, nullptr, true));
                }

                YdspValueType returnType;
                if (resolveFunctionCall (expr, argTypes, returnType, tuple))
                {
                    if (! allowStruct && expr.structName.isNotEmpty())
                        error (expr.location, "Struct result of '" + expr.text + "' cannot be used in a scalar expression");
                    return returnType;
                }

                error (expr.location, "Unknown function '" + expr.text + "'");
                return YdspValueType::float32Type;
            }

            const auto numArgs = static_cast<int> (expr.children.size());

            if (numArgs < intrinsic->minArgs || numArgs > intrinsic->maxArgs)
            {
                const auto expected = String (intrinsic->minArgs)
                                    + (intrinsic->maxArgs > intrinsic->minArgs ? " to " + String (intrinsic->maxArgs) : String());
                const auto noun = intrinsic->minArgs == 1 && intrinsic->maxArgs == 1 ? " argument" : " arguments";
                error (expr.location, "Function '" + expr.text + "' expects " + expected + noun + ", got " + String (numArgs));
                return YdspValueType::float32Type;
            }

            if (expr.text == "readSample" || expr.text == "sampleFrames" || expr.text == "sampleChannels" || expr.text == "sampleSourceRate")
            {
                for (const auto& arg : expr.children)
                    if (analyzeExpr (*arg, proc) != YdspValueType::int32Type)
                        error (arg->location, expr.text + "() requires int32 indices");
                return expr.text == "readSample" || expr.text == "sampleSourceRate" ? YdspValueType::float32Type : YdspValueType::int32Type;
            }

            if (expr.text == "dot")
            {
                auto& a = *expr.children[0];
                auto& b = *expr.children[1];
                analyzeValue (a, proc);
                analyzeValue (b, proc);
                if (a.vectorWidth == 0 || a.vectorWidth != b.vectorWidth)
                    error (expr.location, "dot() requires two float vectors of equal widths");
                return YdspValueType::float32Type;
            }

            if (expr.text == "wrapIndex" || expr.text == "clampIndex")
            {
                auto& index = *expr.children[0];
                auto& length = *expr.children[1];
                if (! isIntValueType (analyzeExpr (index, proc)))
                    error (index.location, expr.text + "() requires an int32 or int64 index");

                const auto lengthType = analyzeExpr (length, proc);
                if (length.viewSize)
                    return YdspValueType::int32Type;

                double value = 0;
                if (! isIntValueType (lengthType) || ! tryConstantFold (length, value)
                    || value != std::floor (value) || value < 1 || value > std::numeric_limits<int32_t>::max())
                    error (length.location, expr.text + "() requires a positive constant int32 length");
                else
                {
                    length.kind = YdspExprKind::intLiteral;
                    length.integer = static_cast<int64_t> (value);
                    length.op = YdspOperator::none;
                    length.children.clear();
                    length.text.clear();
                }
                return YdspValueType::int32Type;
            }

            if (expr.text == "mem")
            {
                functionUsesHiddenState = true;
                if (isBlockMode || isInitMode || isEventHandlerMode || loopDepth > 0)
                {
                    if (isEventHandlerMode)
                        error (expr.location, "Delay primitives are not available inside event handlers");
                    else
                        error (expr.location, "Delay primitives (mem, ', @) are only allowed in the per-sample body, outside loops");
                    return YdspValueType::float32Type;
                }

                const auto operandType = analyzeExpr (*expr.children[0], proc);

                if (! canCoerce (operandType, YdspValueType::float32Type) && ! isAdaptableTo (*expr.children[0], YdspValueType::float32Type))
                    error (expr.location, "Delay primitives (mem, ', @) require float32 operands (use float32(...) to convert)");

                return YdspValueType::float32Type;
            }

            if (expr.text == "smooth")
            {
                functionUsesHiddenState = true;
                if (isBlockMode || isInitMode || isEventHandlerMode || loopDepth > 0)
                {
                    if (isEventHandlerMode)
                        error (expr.location, "smooth() is not available inside event handlers");
                    else
                        error (expr.location, "smooth() is only allowed in the per-sample body, outside loops");

                    return YdspValueType::float32Type;
                }

                for (const auto& argument : expr.children)
                {
                    const auto argumentType = analyzeExpr (*argument, proc);

                    if (! canCoerce (argumentType, YdspValueType::float32Type) && ! isAdaptableTo (*argument, YdspValueType::float32Type))
                        error (expr.location, "smooth() requires float32 operands (use float32(...) to convert)");
                }

                return YdspValueType::float32Type;
            }

            if (expr.text == "fma")
            {
                for (const auto& argument : expr.children)
                {
                    const auto argumentType = analyzeExpr (*argument, proc);

                    if (argumentType == YdspValueType::float64Type)
                    {
                        error (argument->location, "fma() is float32 only, because no backend-independent float64 form exists (compute it as a * b + c instead)");
                        break;
                    }

                    if (! canCoerce (argumentType, YdspValueType::float32Type) && ! isAdaptableTo (*argument, YdspValueType::float32Type))
                        error (argument->location, "fma() requires float32 operands (use float32(...) to convert)");
                }

                return YdspValueType::float32Type;
            }

            if (expr.text == "select")
            {
                const auto condType = analyzeExpr (*expr.children[0], proc);

                if (! canCoerce (condType, YdspValueType::boolType))
                    error (expr.location, "select() requires a boolean first argument");

                const auto aType = analyzeExpr (*expr.children[1], proc);
                const auto bType = analyzeExpr (*expr.children[2], proc);

                const auto result = unifyTypes (*expr.children[1], aType, *expr.children[2], bType);

                if (! result.has_value())
                    error (expr.location, "select() branches must have compatible types (use an explicit cast)");

                return result.value_or (aType);
            }

            if (expr.text == "int" || expr.text == "int32")
            {
                analyzeExpr (*expr.children[0], proc);
                return YdspValueType::int32Type;
            }

            if (expr.text == "int64")
            {
                analyzeExpr (*expr.children[0], proc);
                return YdspValueType::int64Type;
            }

            if (expr.text == "float" || expr.text == "float32")
            {
                analyzeExpr (*expr.children[0], proc);
                return YdspValueType::float32Type;
            }

            if (expr.text == "float64")
            {
                analyzeExpr (*expr.children[0], proc);
                return YdspValueType::float64Type;
            }

            if (expr.text == "min" || expr.text == "max" || expr.text == "clamp" || expr.text == "abs" || expr.text == "sign")
            {
                std::vector<YdspValueType> argTypes;
                argTypes.reserve (expr.children.size());

                for (const auto& arg : expr.children)
                    argTypes.push_back (analyzeExpr (*arg, proc));

                bool sawInt = false;
                bool sawFloat = false;

                for (size_t i = 0; i < argTypes.size(); ++i)
                {
                    if (isAdaptableLiteral (*expr.children[i]))
                        continue;

                    if (isIntValueType (argTypes[i]))
                        sawInt = true;
                    else if (isFloatValueType (argTypes[i]))
                        sawFloat = true;
                }

                if (sawInt && ! sawFloat)
                {
                    YdspValueType resultType = YdspValueType::int32Type;
                    bool haveResultType = false;

                    for (size_t i = 0; i < argTypes.size(); ++i)
                    {
                        if (isAdaptableLiteral (*expr.children[i]))
                            continue;

                        if (haveResultType && argTypes[i] != resultType)
                            error (expr.children[i]->location, "Intrinsic '" + expr.text + "' requires operands of the same type (use an explicit cast)");
                        else
                        {
                            resultType = argTypes[i];
                            haveResultType = true;
                        }
                    }

                    return resultType;
                }

                YdspValueType resultType = YdspValueType::float32Type;
                bool haveResultType = false;

                for (size_t i = 0; i < argTypes.size(); ++i)
                {
                    if (isFloatValueType (argTypes[i]))
                    {
                        if (haveResultType && argTypes[i] != resultType)
                            error (expr.children[i]->location, "Intrinsic '" + expr.text + "' requires operands of the same type (use an explicit cast)");
                        else
                        {
                            resultType = argTypes[i];
                            haveResultType = true;
                        }
                    }
                    else if (! isAdaptableLiteral (*expr.children[i]))
                    {
                        error (expr.children[i]->location, "Intrinsic '" + expr.text + "' requires float operands (use an explicit float32(...)/float64(...) cast)");
                    }
                }

                return resultType;
            }

            YdspValueType resultType = YdspValueType::float32Type;
            bool haveResultType = false;

            for (const auto& arg : expr.children)
            {
                const auto argType = analyzeExpr (*arg, proc);

                if (isFloatValueType (argType))
                {
                    if (haveResultType && argType != resultType)
                        error (arg->location, "Intrinsic '" + expr.text + "' requires operands of the same type (use an explicit cast)");
                    else
                    {
                        resultType = argType;
                        haveResultType = true;
                    }
                }
                else if (! isAdaptableLiteral (*arg))
                {
                    error (arg->location, "Intrinsic '" + expr.text + "' requires float operands (use an explicit float32(...)/float64(...) cast)");
                }
            }

            return resultType;
        }

        case YdspExprKind::index:
        {
            analyzeArrayIndex (*expr.children[1], proc);

            if (expr.children[0]->kind == YdspExprKind::identifier)
            {
                YdspSymbolInfo info;

                if (findSymbol (expr.children[0]->text, info))
                {
                    if (info.kind == YdspSymbolKind::inputStream || info.kind == YdspSymbolKind::outputStream)
                    {
                        functionAccessesStreams = true;
                        if (isInitMode)
                            error (expr.location, "Streams are not accessible during init");
                    }

                    if (info.vectorWidth != 0)
                    {
                        expr.children[0]->vectorWidth = info.vectorWidth;
                        analyzeVectorLane (expr);
                        return info.type;
                    }
                    if (! info.isArray)
                        error (expr.location, "Cannot index non-array '" + expr.children[0]->text + "'");

                    const auto length = info.kind == YdspSymbolKind::stateArray && info.index >= 0
                                            ? procStates[static_cast<size_t> (info.index)]->arraySize
                                            : -1;
                    validateConstantIndex (*expr.children[1], length);

                    if (info.kind == YdspSymbolKind::stateArray && info.index >= 0 && info.index < static_cast<int> (procStates.size())
                        && ! procStates[static_cast<size_t> (info.index)]->structName.isEmpty())
                        error (expr.location, "Struct array element '" + expr.children[0]->text + "' must be accessed via a member ('.')");

                    return info.type;
                }
            }
            else if (expr.children[0]->kind == YdspExprKind::member)
            {
                const auto& instance = *expr.children[0]->children[0];
                if (instance.kind == YdspExprKind::index)
                    analyzeArrayIndex (*instance.children[1], proc);

                const YdspStateDecl* state = nullptr;
                const YdspStructField* field = nullptr;

                if (resolveStructField (*expr.children[0]->children[0], expr.children[0]->text, state, field))
                {
                    if (field->arraySize <= 0)
                        error (expr.location, "Cannot index the scalar field '" + expr.children[0]->text + "'");

                    validateConstantIndex (*expr.children[1], field->arraySize);

                    return toValueType (field->type);
                }
            }
            else
            {
                auto& base = *expr.children[0];
                analyzeValue (base, proc);
                if (base.vectorWidth != 0)
                {
                    analyzeVectorLane (expr);
                    return YdspValueType::float32Type;
                }
            }

            error (expr.location, "Invalid array index target");
            return YdspValueType::float32Type;
        }

        case YdspExprKind::prev:
        {
            functionUsesHiddenState = true;
            if (isBlockMode || isInitMode || isEventHandlerMode || loopDepth > 0)
            {
                if (isEventHandlerMode)
                    error (expr.location, "Delay primitives are not available inside event handlers");
                else
                    error (expr.location, "Delay primitives (mem, ', @) are only allowed in the per-sample body, outside loops");
                return YdspValueType::float32Type;
            }

            const auto operandType = analyzeExpr (*expr.children[0], proc);

            if (! canCoerce (operandType, YdspValueType::float32Type) && ! isAdaptableTo (*expr.children[0], YdspValueType::float32Type))
                error (expr.location, "Delay primitives (mem, ', @) require float32 operands (use float32(...) to convert)");

            return YdspValueType::float32Type;
        }

        case YdspExprKind::delay:
        {
            functionUsesHiddenState = true;
            if (isBlockMode || isInitMode || isEventHandlerMode || loopDepth > 0)
            {
                if (isEventHandlerMode)
                    error (expr.location, "Delay primitives are not available inside event handlers");
                else
                    error (expr.location, "Delay primitives (mem, ', @) are only allowed in the per-sample body, outside loops");
                return YdspValueType::float32Type;
            }

            const auto signalType = analyzeExpr (*expr.children[0], proc);

            if (! canCoerce (signalType, YdspValueType::float32Type) && ! isAdaptableTo (*expr.children[0], YdspValueType::float32Type))
                error (expr.location, "Delay primitives (mem, ', @) require float32 operands (use float32(...) to convert)");

            if (expr.children[1]->kind != YdspExprKind::intLiteral)
            {
                error (expr.location, "The '@' delay amount must be a non-negative integer literal");
                return signalType;
            }

            if (expr.children[1]->integer < 0)
                error (expr.location, "The '@' delay amount must be non-negative");

            const auto delaySamples = expr.children[1]->integer;
            if (delaySamples > YdspAnalyzedProcessor::maxDelay)
                error (expr.location, "The '@' delay amount exceeds the maximum of " + String (YdspAnalyzedProcessor::maxDelay) + " samples");

            return signalType;
        }

        default:
            error (expr.location, "Invalid expression");
            return YdspValueType::float32Type;
    }
}

std::optional<YdspValueType> YdspSemanticAnalyzer::analyzeLvalue (YdspExpr& expr, YdspAnalyzedProcessor& proc)
{
    if (expr.kind == YdspExprKind::identifier)
    {
        YdspSymbolInfo info;

        if (! findSymbol (expr.text, info))
        {
            error (expr.location, "Unknown symbol '" + expr.text + "'");
            return std::nullopt;
        }

        switch (info.kind)
        {
            case YdspSymbolKind::local:
                if (info.isLet)
                    error (expr.location, "Cannot assign to the immutable local '" + expr.text + "'");
                if (info.structType != nullptr)
                    expr.structName = info.structType->name;

                return info.type;

            case YdspSymbolKind::stateScalar:
                if (info.index >= 0 && info.index < static_cast<int> (procStates.size())
                    && ! procStates[static_cast<size_t> (info.index)]->structName.isEmpty())
                {
                    error (expr.location, "Struct state '" + expr.text + "' must be assigned via a member ('.')");
                    return std::nullopt;
                }

                return info.type;

            case YdspSymbolKind::stateArray:
                error (expr.location, "State array '" + expr.text + "' must be indexed when assigned");
                return std::nullopt;

            case YdspSymbolKind::arrayView:
                error (expr.location, "Array view '" + expr.text + "' is read-only");
                return std::nullopt;

            case YdspSymbolKind::outputStream:
                functionAccessesStreams = true;
                if (isInitMode)
                    error (expr.location, "Cannot write to an output stream during init");

                if (isBlockMode)
                    error (expr.location, "Output stream '" + expr.text + "' must be indexed in block mode");

                return info.type;

            case YdspSymbolKind::inputStream:
                error (expr.location, "Cannot write to the input stream '" + expr.text + "'");
                return std::nullopt;

            case YdspSymbolKind::inputParameter:
                if (! isBlockMode)
                {
                    if (info.type != YdspValueType::float64Type && info.type != YdspValueType::int64Type)
                    {
                        error (expr.location, "Parameters can only be written in block mode (per-block automation)");
                        return std::nullopt;
                    }
                }

                return info.type;

            case YdspSymbolKind::outputParameter:
                return info.type;

            case YdspSymbolKind::eventParam:
                error (expr.location, "Cannot assign to the event value '" + expr.text + "'");
                return std::nullopt;

            case YdspSymbolKind::builtinConstant:
                error (expr.location, "Cannot assign to the built-in constant '" + expr.text + "'");
                return std::nullopt;
        }

        return std::nullopt;
    }

    if (expr.kind == YdspExprKind::index)
    {
        analyzeArrayIndex (*expr.children[1], proc);

        if (expr.children[0]->kind == YdspExprKind::identifier)
        {
            YdspSymbolInfo info;

            if (findSymbol (expr.children[0]->text, info))
            {
                if (info.vectorWidth != 0)
                {
                    if (info.isLet)
                        error (expr.location, "Cannot assign to the immutable local '" + expr.children[0]->text + "'");
                    expr.children[0]->vectorWidth = info.vectorWidth;
                    analyzeVectorLane (expr);
                    return info.type;
                }
                switch (info.kind)
                {
                    case YdspSymbolKind::arrayView:
                        error (expr.location, "Array view '" + expr.children[0]->text + "' is read-only");
                        return std::nullopt;

                    case YdspSymbolKind::stateArray:
                        validateConstantIndex (*expr.children[1], procStates[static_cast<size_t> (info.index)]->arraySize);
                        if (info.index >= 0 && info.index < static_cast<int> (procStates.size())
                            && ! procStates[static_cast<size_t> (info.index)]->structName.isEmpty())
                            error (expr.location, "Struct array element '" + expr.children[0]->text + "' must be assigned via a member ('.')");

                        return info.type;

                    case YdspSymbolKind::outputStream:
                        functionAccessesStreams = true;
                        if (isInitMode)
                            error (expr.location, "Cannot write to an output stream during init");
                        validateConstantIndex (*expr.children[1], -1);
                        if (! isBlockMode)
                            error (expr.location, "Output stream '" + expr.children[0]->text + "' can only be indexed in block mode");

                        return info.type;

                    case YdspSymbolKind::inputStream:
                        error (expr.location, "Cannot write to the input stream '" + expr.children[0]->text + "'");
                        return std::nullopt;

                    default:
                        error (expr.location, "Cannot index '" + expr.children[0]->text + "' as an assignment target");
                        return std::nullopt;
                }
            }
        }
        else if (expr.children[0]->kind == YdspExprKind::member)
        {
            const auto& instance = *expr.children[0]->children[0];
            if (instance.kind == YdspExprKind::index)
                analyzeArrayIndex (*instance.children[1], proc);

            const YdspStateDecl* state = nullptr;
            const YdspStructField* field = nullptr;

            if (resolveStructField (*expr.children[0]->children[0], expr.children[0]->text, state, field))
            {
                if (field->arraySize <= 0)
                {
                    error (expr.location, "Cannot index the scalar field '" + expr.children[0]->text + "'");
                    return std::nullopt;
                }

                validateConstantIndex (*expr.children[1], field->arraySize);

                return toValueType (field->type);
            }
        }

        error (expr.location, "Invalid assignment target");
        return std::nullopt;
    }

    if (expr.kind == YdspExprKind::member)
    {
        if (expr.children.empty())
            return std::nullopt;

        const auto* root = &expr;
        while (root->kind == YdspExprKind::member && ! root->children.empty())
            root = root->children.front().get();
        YdspSymbolInfo local;
        if (root->kind == YdspExprKind::identifier && findSymbol (root->text, local)
            && local.kind == YdspSymbolKind::local && local.structType != nullptr)
        {
            if (local.isLet)
                error (expr.location, "Cannot assign to the immutable local '" + root->text + "'");
            return analyzeValue (expr, proc, nullptr, true);
        }
        if (root->kind == YdspExprKind::call || expr.children.front()->kind == YdspExprKind::member)
        {
            error (expr.location, "Invalid struct assignment target");
            return std::nullopt;
        }

        if (expr.children[0]->kind == YdspExprKind::index && ! expr.children[0]->children.empty())
            analyzeArrayIndex (*expr.children[0]->children[1], proc);

        if (isEventHandlerMode && expr.children[0]->kind == YdspExprKind::identifier)
        {
            YdspSymbolInfo info;

            if (findSymbol (expr.children[0]->text, info) && info.kind == YdspSymbolKind::eventParam)
            {
                error (expr.location, "Cannot assign to the event value '" + expr.children[0]->text + "'");
                return std::nullopt;
            }
        }

        const YdspStateDecl* state = nullptr;
        const YdspStructField* field = nullptr;

        if (resolveStructField (*expr.children[0], expr.text, state, field))
        {
            if (field->arraySize > 0)
            {
                error (expr.location, "Array field '" + expr.text + "' must be indexed when assigned");
                return std::nullopt;
            }

            return toValueType (field->type);
        }

        return std::nullopt;
    }

    error (expr.location, "Invalid assignment target");
    return std::nullopt;
}

} // namespace yup
