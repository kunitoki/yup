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

void YdspSemanticAnalyzer::registerFunctions (const std::vector<YdspFuncDecl>& declarations, std::vector<YdspAnalyzedFunc>& functions)
{
    functions.reserve (declarations.size());
    for (const auto& func : declarations)
    {
        const auto duplicate = std::any_of (functions.begin(), functions.end(), [&] (const YdspAnalyzedFunc& other)
        {
            const auto& params = other.decl->params;
            return func.name == other.decl->name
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

void YdspSemanticAnalyzer::validateFunctionBodies (const std::vector<YdspAnalyzedFunc>& functions, YdspAnalyzedProcessor& proc)
{
    std::vector<std::vector<int>> callees (functions.size());
    for (size_t i = 0; i < functions.size(); ++i)
    {
        const auto& function = functions[i];
        const auto savedSymbols = symbols;
        pushLocalScope();
        for (const auto& [name, type] : function.decl->params)
        {
            // Function arguments shadow the caller's processor symbols.
            if (std::find (localScopes.back().begin(), localScopes.back().end(), name) == localScopes.back().end())
                symbols.erase (name);
            YdspSymbolInfo info;
            info.kind = YdspSymbolKind::local;
            info.type = toValueType (type);
            addSymbol (name, info, function.decl->location);
        }
        currentCallees = &callees[i];
        currentFunction = function.decl;
        for (const auto& statement : function.decl->body)
            analyzeStatement (*statement, proc);
        if (! currentFunction->tupleTypes.empty())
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
                error (currentFunction->location, "Function '" + currentFunction->name + "' must return all results on every path");
        }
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
            callees[caller].pop_back();
            if (state[target] == State::unseen)
                stack.push_back (target);
            else if (state[target] == State::active)
            {
                const auto& decl = *functions[target].decl;
                error (decl.location, String (target == caller ? "Recursive call" : "Mutual recursion")
                                          + " detected in function '" + decl.name + "'. Functions cannot recurse.");
            }
        }
    }
}

//==============================================================================

bool YdspSemanticAnalyzer::resolveFunctionCall (YdspExpr& call, const std::vector<YdspValueType>& argTypes, YdspValueType& returnType, const YdspFuncDecl** tuple)
{
    const auto& name = call.text;
    const auto* scope = currentProcessorFunctions;
    if (scope == nullptr || std::none_of (scope->begin(), scope->end(), [&] (const auto& f) { return f.decl->name == name; }))
        scope = currentProgramFunctions;
    if (scope == nullptr)
        return false;

    const auto rank = [&] (size_t i, YdspValueType type)
    {
        if (argTypes[i] == type)
            return 0;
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
        while (i < argTypes.size() && rank (i, toValueType (decl.params[i].second)) >= 0)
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
                if (rank (i, expected) < 0)
                    error (call.children[i]->location, "Function '" + name + "' parameter " + String (static_cast<int> (i + 1))
                               + " ('" + param + "') has an incompatible type: expected '" + typeName (expected)
                               + "', got '" + typeName (argTypes[i]) + "' (use an explicit cast)");
            }
        return true;
    }

    // A winner must beat every alternative without a worse conversion anywhere.
    const auto better = [&] (size_t a, size_t b)
    {
        bool improved = false;
        for (size_t i = 0; i < argTypes.size(); ++i)
        {
            const int lhs = rank (i, toValueType ((*scope)[a].decl->params[i].second));
            const int rhs = rank (i, toValueType ((*scope)[b].decl->params[i].second));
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
    if (tuple != nullptr)
        *tuple = func.decl;
    else if (! func.decl->tupleTypes.empty())
        error (call.location, "Multiple results from '" + call.text + "' require a destructuring let");
    if (func.hasReturnType)
        returnType = toValueType (func.returnType);
    return true;
}

} // namespace yup
