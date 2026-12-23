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
/** Recursive-descent parser for YDSP source.

    Produces a YdspProgram AST. Most syntax errors are recovered from
    (synchronize() skips to the next statement/declaration boundary) and
    recorded in the provided YdspDiagnostics, so the returned program is
    usually non-null and structurally complete even when errors were
    reported - check diagnostics.hasErrors(), not just the return value, to
    decide whether the program is usable. Supports both graph body forms:
    connection blocks and the Faust-style composition algebra.
*/
class YdspParser
{
public:
    /** Constructs a parser over a token stream. */
    YdspParser (std::vector<YdspToken> tokens, YdspDiagnostics& diagnostics);

    /** Parses a whole program. Almost always non-null, even when syntax
        errors were recorded - check diagnostics.hasErrors(), not this return
        value, to decide whether the program compiled cleanly. */
    std::unique_ptr<YdspProgram> parseProgram();

private:
    //==============================================================================
    // Token stream helpers

    [[nodiscard]] const YdspToken& current() const noexcept;
    [[nodiscard]] const YdspToken& peekNext() const noexcept;
    void advance() noexcept;

    [[nodiscard]] bool at (YdspTokenType type) const noexcept;
    [[nodiscard]] bool atIdentifier (StringRef text) const noexcept;

    bool match (YdspTokenType type);
    bool matchIdentifier (StringRef text);

    const YdspToken& expect (YdspTokenType type, StringRef what);
    const YdspToken& expectIdentifier (StringRef what);

    /** Consumes a name in a position that can only hold one, so a reserved
        word (`value`, `state`, ...) is accepted as an ordinary member name. */
    const YdspToken& expectMemberName (StringRef what);

    void error (const YdspToken& token, StringRef message);
    int64_t parseIntegerToken (const YdspToken& token, int64_t limit);
    void errorCurrent (StringRef message);
    void synchronize();

    //==============================================================================
    // Program structure

    std::unique_ptr<YdspProgram> parseProgramBody();

    void parseDeclare (YdspProgram& program);
    void parseImport (YdspProgram& program);
    void parseProgramConstant (YdspProgram& program);
    String parseConstantName();
    YdspEnumDecl parseEnum();
    std::unique_ptr<YdspProcessorDecl> parseProcessor();
    template <typename Declaration>
    void parseParameters (Declaration& declaration);
    std::unique_ptr<YdspGraphDecl> parseGraph();

    //==============================================================================
    // Declarations

    YdspEndpointDecl parseEndpoint (YdspEndpointKind kind, const YdspLocation& location, std::optional<YdspPrimitiveType> sharedType = std::nullopt);
    std::vector<YdspEndpointDecl> parseEndpointWithKind();
    std::vector<YdspEndpointDecl> parseEndpointList (YdspEndpointKind kind, const YdspLocation& location);
    YdspStructDecl parseStruct();
    std::vector<YdspStateDecl> parseStateList();
    std::unique_ptr<YdspProcessDecl> parseProcess();
    YdspEventHandlerDecl parseEventHandler();
    YdspNodeDecl parseNode();
    std::vector<std::pair<String, String>> parseAnnotations();

    //==============================================================================
    // Types

    /** Maps a type-name token ("float", "float32", "float64", "int", "int32",
        "int64" or "bool") to its primitive type. Returns std::nullopt when the
        token is not a known type name. Does not consume the token. */
    std::optional<YdspPrimitiveType> parsePrimitiveType (const YdspToken& token) const noexcept;

    //==============================================================================
    // Graph body forms

    YdspExprPtr parseGraphIndex();
    String parseConnectionPath (StringRef what, YdspConnection::Indices& indices);
    void parseConnectionBlock (YdspGraphDecl& graph);
    void parseAlgebraDefinition (YdspGraphDecl& graph);

    //==============================================================================
    // Functions

    void parseFunction (std::vector<YdspFuncDecl>& functions);

    //==============================================================================
    // Statements

    YdspStmtPtr parseStatement();
    YdspStmtPtr parseBlockStatement();
    YdspStmtPtr parseIfStatement();
    YdspStmtPtr parseMatchStatement();
    YdspStmtPtr parseTraceStatement();
    YdspStmtPtr parseForStatement();
    YdspStmtPtr parseLocalDeclaration();
    int parseVectorWidth (const YdspToken& type);
    YdspStmtPtr parseEmitStatement();
    [[nodiscard]] bool callsFunction (const YdspExpr& expr) const;
    YdspStmtPtr parseAssignment();
    YdspStmtPtr parseReturnStatement();

    //==============================================================================
    // Expressions

    YdspExprPtr parseExpression();
    YdspExprPtr parseTernary();
    YdspExprPtr parseBinary (int level);
    YdspExprPtr parseUnary();
    YdspExprPtr parsePostfix();
    YdspExprPtr parsePrimary();

    // Graph algebra expressions
    YdspExprPtr parseAlgebra();
    YdspExprPtr parseAlgebraParallel();
    YdspExprPtr parseAlgebraSequential();
    YdspExprPtr parseAlgebraRecursive();
    YdspExprPtr parseAlgebraPrimary();
    YdspExprPtr parseParenthesized();

    //==============================================================================

    String declarationTypeName;
    String functionTypeName;
    std::unordered_set<String> functionNames; // all that the source declares, wherever it does
    bool parsingTupleFunction = false;
    std::vector<YdspToken> tokens;
    YdspDiagnostics& diagnostics;
    size_t index = 0;

    //==============================================================================
    /** Counts the links of a left-associative chain as nesting, which no recursion of the
        parser sees: the tree of `a + b + c` is as deep as the chain is long, and what walks
        it later recurses that deep. Create it before parsing the first operand. */
    class ChainDepth
    {
    public:
        explicit ChainDepth (YdspParser& parserToUse) noexcept;
        ~ChainDepth() noexcept;

        /** Adds a link. Reports a chain that got too deep, and returns false. */
        bool extend();

    private:
        YdspParser& parser;
        const int outerDeepestNesting;
    };

    int recursionDepth = 0;
    int deepestNesting = 0; // the deepest recursion and chain links reached below the innermost ChainDepth
};

} // namespace yup
