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

#include <memory>
#include <unordered_map>
#include <vector>

namespace yup
{

//==============================================================================
/** Maps identifiers to new ones during a deep clone (subgraph fusion). Functions
    and struct types have a namespace of their own, so a value can share a name
    with one of them. */
struct YdspRenameMap
{
    using Names = std::unordered_map<String, String>;

    Names values;  // endpoints, states and locals
    Names callees; // functions and struct types
};

/** Applies `renames` to `name`, or returns `name` unchanged. */
inline String ydspRenamedTo (const YdspRenameMap::Names& renames, const String& name)
{
    const auto entry = renames.find (name);
    return entry == renames.end() ? name : entry->second;
}

//==============================================================================
// One deep clone pair for the whole AST. Three implementations (the parser's
// expression clone, the compiler's statement clone and the subgraph-fusion
// rename clone) used to walk the same node fields with three bodies; they all
// live here now, parameterised by an optional rename map (nullptr = verbatim).
//
// A rename applies to identifier spellings only - expression text except the
// field of a `member` access (`a.b` renames `a` through the child expression,
// keeps `b`), and a statement's declared/assigned name.

YdspExprPtr ydspCloneExpr (const YdspExpr& source, const YdspRenameMap* renames = nullptr);
YdspStmtPtr ydspCloneStmt (const YdspStmt& source, const YdspRenameMap* renames = nullptr);

inline YdspExprPtr ydspCloneExpr (const YdspExpr& source, const YdspRenameMap* renames)
{
    auto copy = std::make_unique<YdspExpr>();

    copy->kind = source.kind;
    copy->location = source.location;
    copy->number = source.number;
    copy->integer = source.integer;
    copy->flag = source.flag;
    copy->op = source.op;
    copy->vectorWidth = source.functionIndex < 0 ? source.vectorWidth : 0;

    copy->text = renames != nullptr && source.kind != YdspExprKind::member
                   ? ydspRenamedTo (source.kind == YdspExprKind::call ? renames->callees : renames->values, source.text)
                   : source.text;

    for (const auto& child : source.children)
        copy->children.push_back (child != nullptr ? ydspCloneExpr (*child, renames) : YdspExprPtr {});

    for (const auto& [name, value] : source.overrides)
        copy->overrides.emplace_back (name, value != nullptr ? ydspCloneExpr (*value, renames) : YdspExprPtr {});

    return copy;
}

inline YdspStmtPtr ydspCloneStmt (const YdspStmt& source, const YdspRenameMap* renames)
{
    auto copy = std::make_unique<YdspStmt>();

    copy->kind = source.kind;
    copy->location = source.location;
    copy->name = renames != nullptr ? ydspRenamedTo (renames->values, source.name) : source.name;
    copy->isLet = source.isLet;
    copy->hasDeclType = source.hasDeclType;
    copy->declType = source.declType;
    copy->vectorWidth = source.vectorWidth;
    copy->structName = renames != nullptr ? ydspRenamedTo (renames->callees, source.structName) : source.structName;
    copy->isMatchSelector = source.isMatchSelector;
    for (const auto& name : source.tupleNames)
        copy->tupleNames.push_back (renames != nullptr ? ydspRenamedTo (renames->values, name) : name);

    const auto expr = [renames] (const YdspExprPtr& e)
    {
        return e != nullptr ? ydspCloneExpr (*e, renames) : YdspExprPtr {};
    };

    const auto stmt = [renames] (const YdspStmtPtr& s)
    {
        return s != nullptr ? ydspCloneStmt (*s, renames) : YdspStmtPtr {};
    };

    copy->isStaticIf = source.isStaticIf;
    copy->cond = expr (source.cond);
    copy->thenStmt = stmt (source.thenStmt);
    copy->elseStmt = stmt (source.elseStmt);
    copy->isStaticFor = source.isStaticFor;
    copy->startExpr = expr (source.startExpr);
    copy->endExpr = expr (source.endExpr);
    copy->body = stmt (source.body);
    copy->target = expr (source.target);
    copy->value = expr (source.value);
    copy->returnExpr = expr (source.returnExpr);
    for (const auto& value : source.tupleValues)
        copy->tupleValues.push_back (expr (value));

    copy->traceParts = source.traceParts;
    for (const auto& value : source.traceValues)
        copy->traceValues.push_back (expr (value));

    copy->shapeName = source.shapeName;
    copy->endpointName = source.endpointName;

    for (const auto& child : source.children)
        copy->children.push_back (stmt (child));

    for (const auto& [fieldName, valueExpr] : source.emitFields)
        copy->emitFields.emplace_back (fieldName, expr (valueExpr));

    return copy;
}

/** Clones a helper for imports, specialization or fusion, keeping parameter names local. */
inline YdspFuncDecl ydspCloneFunction (const YdspFuncDecl& func, const YdspRenameMap* renames = nullptr)
{
    YdspFuncDecl copy;
    copy.name = func.name;
    copy.location = func.location;
    copy.params = func.params;
    copy.paramStructs = func.paramStructs;
    copy.viewParams = func.viewParams;
    copy.inferredParams = func.inferredParams;
    copy.paramWidths = func.paramWidths;
    copy.returnType = func.returnType;
    copy.returnStruct = renames != nullptr ? ydspRenamedTo (renames->callees, func.returnStruct) : func.returnStruct;
    copy.returnWidth = func.returnWidth;
    copy.tupleTypes = func.tupleTypes;
    copy.hasReturnType = func.hasReturnType;

    YdspRenameMap bodyRenames;
    if (renames != nullptr)
    {
        copy.name = ydspRenamedTo (renames->callees, func.name);
        for (auto& [index, name] : copy.paramStructs)
            name = ydspRenamedTo (renames->callees, name);
        bodyRenames = *renames;

        // A parameter hides the value it is named after, but must not hide one renamed to its name.
        for (auto& param : copy.params)
        {
            const auto name = "_p_" + param.first;
            bodyRenames.values[param.first] = name;
            param.first = name;
        }
    }
    for (const auto& statement : func.body)
        copy.body.push_back (statement != nullptr ? ydspCloneStmt (*statement, renames != nullptr ? &bodyRenames : nullptr) : nullptr);
    return copy;
}

//==============================================================================
// Shared child enumeration for the recursive walks (recursion detection, the
// rename walk, constant substitution). Each walker keeps its own semantics but
// no longer re-iterates the AST node's child fields with its own loop.

namespace YdspAstDetail
{
template <typename F>
inline void forEachSubExpr (const YdspExpr& expr, F&& visit)
{
    for (const auto& child : expr.children)
        if (child != nullptr)
            visit (*child);

    for (const auto& override : expr.overrides)
        if (override.second != nullptr)
            visit (*override.second);
}

template <typename F>
inline void forEachSubExpr (const YdspStmt& stmt, F&& visit)
{
    for (auto* subExpr : { stmt.cond.get(), stmt.startExpr.get(), stmt.endExpr.get(),
                           stmt.target.get(), stmt.value.get(), stmt.returnExpr.get() })
        if (subExpr != nullptr)
            visit (*subExpr);

    for (const auto& value : stmt.tupleValues)
        if (value != nullptr)
            visit (*value);

    for (const auto& value : stmt.traceValues)
        if (value != nullptr)
            visit (*value);

    for (const auto& field : stmt.emitFields)
        if (field.second != nullptr)
            visit (*field.second);
}

template <typename F>
inline void forEachSubStmt (const YdspStmt& stmt, F&& visit)
{
    for (auto* subStmt : { stmt.thenStmt.get(), stmt.elseStmt.get(), stmt.body.get() })
        if (subStmt != nullptr)
            visit (*subStmt);

    for (const auto& child : stmt.children)
        if (child != nullptr)
            visit (*child);
}

} // namespace YdspAstDetail

// A const unique_ptr does not propagate constness to its child.
template <typename F>
inline void ydspForEachSubExpr (const YdspExpr& expr, F&& visit)
{
    YdspAstDetail::forEachSubExpr (expr, [&] (const YdspExpr& child) { visit (child); });
}

template <typename F>
inline void ydspForEachSubExpr (const YdspStmt& stmt, F&& visit)
{
    YdspAstDetail::forEachSubExpr (stmt, [&] (const YdspExpr& child) { visit (child); });
}

template <typename F>
inline void ydspForEachSubStmt (const YdspStmt& stmt, F&& visit)
{
    YdspAstDetail::forEachSubStmt (stmt, [&] (const YdspStmt& child) { visit (child); });
}

template <typename F>
inline void ydspForEachSubExpr (YdspExpr& expr, F&& visit)
{
    YdspAstDetail::forEachSubExpr (expr, visit);
}

template <typename F>
inline void ydspForEachSubExpr (YdspStmt& stmt, F&& visit)
{
    YdspAstDetail::forEachSubExpr (stmt, visit);
}

template <typename F>
inline void ydspForEachSubStmt (YdspStmt& stmt, F&& visit)
{
    YdspAstDetail::forEachSubStmt (stmt, visit);
}

} // namespace yup
