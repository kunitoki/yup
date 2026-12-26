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

static String hiddenStateCallError (const YdspAnalyzedFunc& func)
{
    return "Function '" + func.decl->name + "' uses hidden state (mem, ', @ or smooth), which is only allowed in the per-sample body, outside loops";
}

//==============================================================================

void YdspSemanticAnalyzer::registerFunctions (const std::vector<YdspFuncDecl>& declarations, std::vector<YdspAnalyzedFunc>& functions)
{
    functions.reserve (declarations.size());
    for (const auto& func : declarations)
    {
        const auto duplicate = std::any_of (functions.begin(), functions.end(), [&] (const YdspAnalyzedFunc& other)
        {
            const auto& params = other.decl->params;
            return func.name == other.decl->name
                && func.paramStructs == other.decl->paramStructs
                && func.viewParams == other.decl->viewParams
                && func.paramWidths == other.decl->paramWidths
                && std::equal (params.begin(), params.end(), func.params.begin(), func.params.end(),
                               [] (const auto& a, const auto& b) { return a.second == b.second; });
        });
        if (duplicate)
        {
            error (func.location, "Duplicate function '" + func.name + "' with the same parameter types");
            continue;
        }
        functions.push_back ({ &func, func.returnType, func.hasReturnType });
    }
}

void YdspSemanticAnalyzer::analyzeFunctionBodies (YdspAnalyzedProcessor& proc)
{
    currentProcessorFunctions = &proc.functions;
    registerFunctions (proc.decl->functions, proc.functions);
    validateFunctionBodies (proc.functions, proc);
}

void YdspSemanticAnalyzer::analyzeProgramFunctions (YdspProgram& program, std::vector<YdspAnalyzedFunc>& out)
{
    currentProgramFunctions = &out;
    structDecls.clear();
    registerFunctions (program.functions, out);
    YdspAnalyzedProcessor context;
    for (const auto& [name, type] : builtinConstants)
    {
        YdspSymbolInfo info;
        info.kind = YdspSymbolKind::builtinConstant;
        info.type = type;
        symbols[name] = info;
    }
    validateFunctionBodies (out, context);
    symbols.clear();
}

//==============================================================================

void YdspSemanticAnalyzer::validateFunctionBodies (std::vector<YdspAnalyzedFunc>& functions, YdspAnalyzedProcessor& proc)
{
    std::vector<std::vector<int>> callees (functions.size());
    for (size_t i = 0; i < functions.size(); ++i)
    {
        const auto& function = functions[i];
        const auto savedSymbols = symbols;
        pushLocalScope();
        for (size_t param = 0; param < function.decl->params.size(); ++param)
        {
            const auto& [name, type] = function.decl->params[param];
            // Function arguments shadow the caller's processor symbols.
            if (std::find (localScopes.back().begin(), localScopes.back().end(), name) == localScopes.back().end())
                symbols.erase (name);
            YdspSymbolInfo info;
            info.isArray = function.decl->viewParams.contains (param);
            info.kind = info.isArray ? YdspSymbolKind::arrayView : YdspSymbolKind::local;
            info.type = toValueType (type);
            info.vectorWidth = function.decl->paramWidth (param);
            if (const auto it = function.decl->paramStructs.find (param); it != function.decl->paramStructs.end())
                info.structType = valueStruct (it->second, function.decl->location);
            addSymbol (name, info, function.decl->location);
        }
        currentCallees = &callees[i];
        functionAccessesStreams = false;
        functionUsesHiddenState = false;
        functionLoopsOverBlock = false;
        functionHasSideEffects = false;
        currentFunction = function.decl;
        if (currentFunction->returnStruct.isNotEmpty())
            valueStruct (currentFunction->returnStruct, currentFunction->location);
        for (const auto& statement : function.decl->body)
            analyzeStatement (*statement, proc);
        if (! currentFunction->tupleTypes.empty() || currentFunction->hasReturnType)
        {
            const auto returns = [] (auto&& self, const YdspStmt& stmt) -> bool
            {
                if (stmt.kind == YdspStmtKind::ifStmt)
                    return stmt.thenStmt && stmt.elseStmt && self (self, *stmt.thenStmt) && self (self, *stmt.elseStmt);
                if (stmt.kind == YdspStmtKind::block)
                    return std::any_of (stmt.children.begin(), stmt.children.end(), [&] (const auto& child) { return self (self, *child); });
                return stmt.kind == YdspStmtKind::returnStmt;
            };
            const auto& body = currentFunction->body;
            if (! std::any_of (body.begin(), body.end(), [&] (const auto& stmt) { return returns (returns, *stmt); }))
                error (currentFunction->location, "Function '" + currentFunction->name + "' must return " + (currentFunction->tupleTypes.empty() ? "a value" : "all results") + " on every path");
        }
        functions[i].accessesStreams = functionAccessesStreams;
        functions[i].usesHiddenState = functionUsesHiddenState;
        functions[i].loopsOverBlock = functionLoopsOverBlock;
        functions[i].hasSideEffects = functionHasSideEffects;
        currentFunction = nullptr;
        currentCallees = nullptr;
        popLocalScope();
        symbols = savedSymbols;
    }

    // Walk resolved declarations, not names: an overload may delegate to another.
    enum class State
    {
        unseen,
        active,
        done
    };
    std::vector<State> state (functions.size(), State::unseen);
    std::vector<size_t> stack;
    for (size_t i = 0; i < functions.size(); ++i)
    {
        if (state[i] != State::unseen)
            continue;
        stack.push_back (i);
        while (! stack.empty())
        {
            const auto caller = stack.back();
            state[caller] = State::active;
            if (callees[caller].empty())
            {
                state[caller] = State::done;
                stack.pop_back();
                continue;
            }
            const auto target = static_cast<size_t> (callees[caller].back());
            if (state[target] == State::unseen)
            {
                stack.push_back (target);
                continue;
            }
            callees[caller].pop_back();
            functions[caller].accessesStreams |= functions[target].accessesStreams;
            functions[caller].usesHiddenState |= functions[target].usesHiddenState;
            functions[caller].loopsOverBlock |= functions[target].loopsOverBlock;
            functions[caller].hasSideEffects |= functions[target].hasSideEffects;
            if (state[target] == State::active)
            {
                const auto& decl = *functions[target].decl;
                error (decl.location, String (target == caller ? "Recursive call" : "Mutual recursion")
                                          + " detected in function '" + decl.name + "'. Functions cannot recurse.");
            }
        }
    }

    // A callee can be declared after its caller, so its flags are complete only now.
    for (const auto& [callee, location] : callsInLoops)
        if (callee->usesHiddenState)
            error (location, hiddenStateCallError (*callee));
    callsInLoops.clear();
}

//==============================================================================

const YdspSymbolInfo* YdspSemanticAnalyzer::arrayViewArgument (const YdspExpr& expr) const
{
    if (expr.kind == YdspExprKind::call && expr.text == "slice" && expr.children.size() == 3)
        return arrayViewArgument (*expr.children[0]);

    if (expr.kind != YdspExprKind::identifier)
        return nullptr;

    const auto it = symbols.find (expr.text);
    if (it == symbols.end())
        return nullptr;

    const auto& info = it->second;
    if (info.kind == YdspSymbolKind::arrayView
        || (info.kind == YdspSymbolKind::stateArray && procStates[static_cast<size_t> (info.index)]->structName.isEmpty()))
        return &info;

    return nullptr;
}

int YdspSemanticAnalyzer::validateSlice (YdspExpr& expr, const YdspSymbolInfo& source, YdspAnalyzedProcessor& proc)
{
    // A view parameter's actual length is known only at the call site.
    if (expr.kind != YdspExprKind::call)
        return source.kind == YdspSymbolKind::stateArray ? procStates[static_cast<size_t> (source.index)]->arraySize
                                                        : std::numeric_limits<int32>::max();

    const auto length = validateSlice (*expr.children[0], source, proc);
    for (size_t i = 1; i <= 2; ++i)
    {
        auto& bound = *expr.children[i];
        double value = 0;
        if (! isIntValueType (analyzeExpr (bound, proc)) || ! tryConstantFold (bound, value)
            || value != std::floor (value) || value < (i == 1 ? 0 : 1) || value > std::numeric_limits<int32>::max())
        {
            error (bound.location, i == 1 ? "Slice offset must be a non-negative constant integer"
                                          : "Slice length must be a positive constant integer");
            return 0;
        }
        bound.kind = YdspExprKind::intLiteral;
        bound.integer = static_cast<int64> (value);
        bound.children.clear();
        bound.text.clear();
    }

    if (length > 0 && expr.children[1]->integer + expr.children[2]->integer > length)
        error (expr.location, "Slice range is out of bounds");

    return static_cast<int> (expr.children[2]->integer);
}

bool YdspSemanticAnalyzer::resolveFunctionCall (YdspExpr& call, const std::vector<YdspValueType>& argTypes, YdspValueType& returnType, const YdspFuncDecl** tuple)
{
    const auto& name = call.text;
    const auto* scope = currentProcessorFunctions;
    if (scope == nullptr || std::none_of (scope->begin(), scope->end(), [&] (const auto& f) { return f.decl->name == name; }))
        scope = currentProgramFunctions;
    if (scope == nullptr)
        return false;

    const auto rank = [&] (size_t i, const YdspFuncDecl& decl)
    {
        if (call.children[i]->vectorWidth != decl.paramWidth (i))
            return -1;
        const bool view = arrayViewArgument (*call.children[i]) != nullptr;
        if (view || decl.viewParams.contains (i))
            return view && decl.viewParams.contains (i) && argTypes[i] == toValueType (decl.params[i].second) ? 0 : -1;

        const auto& structure = call.children[i]->structName;
        if (const auto it = decl.paramStructs.find (i); it != decl.paramStructs.end())
            return structure == it->second ? 0 : -1;
        if (structure.isNotEmpty())
            return -1;
        const auto type = toValueType (decl.params[i].second);
        if (argTypes[i] == type)
            return 0;
        if (decl.inferredParams.contains (i))
            return -1;
        if (isImplicitlyConvertibleTo (argTypes[i], type))
            return isIntValueType (argTypes[i]) && isFloatValueType (type) ? 2 : 1;
        return isAdaptableTo (*call.children[i], type) ? 3 : -1;
    };

    std::vector<size_t> candidates;
    const YdspFuncDecl* single = nullptr;
    int named = 0;
    for (size_t index = 0; index < scope->size(); ++index)
    {
        const auto& decl = *(*scope)[index].decl;
        if (decl.name != name)
            continue;
        single = &decl;
        ++named;
        if (decl.params.size() != argTypes.size())
            continue;
        size_t i = 0;
        while (i < argTypes.size() && rank (i, decl) >= 0)
            ++i;
        if (i == argTypes.size())
            candidates.push_back (index);
    }
    if (single == nullptr)
        return false;

    returnType = YdspValueType::float32Type;
    if (candidates.empty())
    {
        if (named > 1)
            error (call.location, "No matching overload for '" + name + "' (check argument count and types)");
        else if (single->params.size() != argTypes.size())
            error (call.location, "Function '" + name + "' expects " + String (static_cast<int> (single->params.size()))
                                      + " arguments, got " + String (static_cast<int> (argTypes.size())));
        else
            for (size_t i = 0; i < argTypes.size(); ++i)
            {
                const auto& [param, type] = single->params[i];
                const auto expected = toValueType (type);
                if (rank (i, *single) < 0)
                {
                    if (single->paramWidth (i) != call.children[i]->vectorWidth)
                    {
                        error (call.children[i]->location, "Function '" + name + "' parameter '" + param + "' has an incompatible vector width");
                        continue;
                    }
                    if (single->viewParams.contains (i) || arrayViewArgument (*call.children[i]) != nullptr)
                    {
                        error (call.children[i]->location, "Function '" + name + "' parameter '" + param + "' "
                                   + (single->viewParams.contains (i) ? "requires a read-only array view of type '" + String (typeName (expected)) + "[]'"
                                                                     : "does not accept an array view"));
                        continue;
                    }
                    const auto& actual = call.children[i]->structName;
                    const auto it = single->paramStructs.find (i);
                    error (call.children[i]->location, "Function '" + name + "' parameter " + String (static_cast<int> (i + 1))
                               + " ('" + param + "') has an incompatible type: expected '" + (it == single->paramStructs.end() ? String (typeName (expected)) : it->second)
                               + "', got '" + (actual.isEmpty() ? String (typeName (argTypes[i])) : actual) + "' (use an explicit cast)");
                }
            }
        return true;
    }

    // A winner must beat every alternative without a worse conversion anywhere.
    const auto better = [&] (size_t a, size_t b)
    {
        bool improved = false;
        for (size_t i = 0; i < argTypes.size(); ++i)
        {
            const int lhs = rank (i, *(*scope)[a].decl);
            const int rhs = rank (i, *(*scope)[b].decl);
            if (lhs > rhs)
                return false;
            improved |= lhs < rhs;
        }
        return improved;
    };
    auto selected = candidates.front();
    for (auto index : candidates)
        if (index != selected && better (index, selected))
            selected = index;
    for (auto index : candidates)
        if (index != selected && ! better (selected, index))
        {
            error (call.location, "Ambiguous call to '" + name + "' (use an explicit cast)");
            return true;
        }

    call.functionIndex = static_cast<int> (selected);
    call.programFunction = scope == currentProgramFunctions;
    if (currentCallees != nullptr && (! call.programFunction || currentProcessorFunctions == nullptr))
        currentCallees->push_back (call.functionIndex);
    const auto& func = (*scope)[selected];
    if (isInitMode && func.accessesStreams)
        error (call.location, "Streams are not accessible during init");
    if (isEventHandlerMode && func.accessesStreams)
        error (call.location, "Streams are not accessible inside event handlers");
    if (isEventHandlerMode && func.loopsOverBlock)
        error (call.location, "Function '" + name + "' loops over blockSize, but loop bounds in an event handler must be compile-time constants");
    if (currentCallees == nullptr)
    {
        if (func.usesHiddenState && (isBlockMode || isInitMode || isEventHandlerMode || loopDepth > 0))
            error (call.location, hiddenStateCallError (func));
    }
    else
    {
        // The walk over currentCallees does not reach program functions.
        functionUsesHiddenState |= func.usesHiddenState;
        functionLoopsOverBlock |= func.loopsOverBlock;
        if (loopDepth > 0)
            callsInLoops.emplace_back (&func, call.location);
    }
    call.vectorWidth = func.decl->returnWidth;
    call.structName = func.decl->returnStruct;
    if (tuple != nullptr)
        *tuple = func.decl;
    else if (! func.decl->tupleTypes.empty())
        error (call.location, "Multiple results from '" + call.text + "' require a destructuring let");
    if (func.hasReturnType)
        returnType = toValueType (func.returnType);
    return true;
}

} // namespace yup
