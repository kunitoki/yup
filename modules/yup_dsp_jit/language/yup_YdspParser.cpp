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

StringRef toString (YdspPrimitiveType type) noexcept
{
    switch (type)
    {
        case YdspPrimitiveType::float32Type:
            return "float32";
        case YdspPrimitiveType::float64Type:
            return "float64";
        case YdspPrimitiveType::int32Type:
            return "int32";
        case YdspPrimitiveType::int64Type:
            return "int64";
        case YdspPrimitiveType::boolType:
            return "bool";
        case YdspPrimitiveType::functionType:
        case YdspPrimitiveType::processorType:
            return "type";
    }

    return "?";
}

//==============================================================================

namespace
{

String stripDigitSeparators (StringRef textRef)
{
    const String text (textRef);
    String result;

    for (int i = 0; i < text.length(); ++i)
        if (text[i] != '_')
            result += text[i];

    return result;
}

std::optional<uint64_t> parseIntegerMagnitude (StringRef textRef, uint64_t limit)
{
    const auto text = stripDigitSeparators (textRef);
    const auto radix = text.startsWithIgnoreCase ("0x") ? 16u : text.startsWithIgnoreCase ("0b") ? 2u : 10u;
    const auto start = radix == 10 ? 0 : 2;
    if (text.length() <= start)
        return std::nullopt;

    uint64_t value = 0;
    for (int i = start; i < text.length(); ++i)
    {
        const auto ch = text[i];
        const auto digit = ch >= '0' && ch <= '9' ? static_cast<unsigned> (ch - '0')
                         : ch >= 'a' && ch <= 'f' ? static_cast<unsigned> (ch - 'a' + 10)
                         : ch >= 'A' && ch <= 'F' ? static_cast<unsigned> (ch - 'A' + 10)
                                                  : radix;
        if (digit >= radix || value > (limit - digit) / radix)
            return std::nullopt;
        value = value * radix + digit;
    }
    return value;
}

double parseFloatLiteralText (StringRef textRef)
{
    return stripDigitSeparators (textRef).getDoubleValue();
}

} // namespace

//==============================================================================

static std::optional<YdspPrimitiveType> primitiveTypeNamed (const String& name) noexcept
{
    if (name == "float" || name == "float32")
        return YdspPrimitiveType::float32Type;

    if (name == "float64")
        return YdspPrimitiveType::float64Type;

    if (name == "int" || name == "int32")
        return YdspPrimitiveType::int32Type;

    if (name == "int64")
        return YdspPrimitiveType::int64Type;

    if (name == "bool")
        return YdspPrimitiveType::boolType;

    return std::nullopt;
}

std::optional<YdspPrimitiveType> YdspParser::parsePrimitiveType (const YdspToken& token) const noexcept
{
    if (token.type != YdspTokenType::identifier)
        return std::nullopt;
    if (declarationTypeName.isNotEmpty() && token.text == declarationTypeName)
        return YdspPrimitiveType::processorType;
    if (functionTypeName.isNotEmpty() && token.text == functionTypeName)
        return YdspPrimitiveType::functionType;
    return primitiveTypeNamed (token.text);
}

//==============================================================================

namespace YdspExprFactory
{

YdspExprPtr makeInt (YdspLocation location, long long value)
{
    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::intLiteral;
    expr->location = location;
    expr->integer = value;
    return expr;
}

YdspExprPtr makeFloat (YdspLocation location, double value)
{
    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::floatLiteral;
    expr->location = location;
    expr->number = value;
    return expr;
}

YdspExprPtr makeBool (YdspLocation location, bool value)
{
    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::boolLiteral;
    expr->location = location;
    expr->flag = value;
    return expr;
}

YdspExprPtr makeIdentifier (YdspLocation location, String name)
{
    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::identifier;
    expr->location = location;
    expr->text = std::move (name);
    return expr;
}

YdspExprPtr makeBinary (YdspLocation location, YdspOperator op, YdspExprPtr lhs, YdspExprPtr rhs)
{
    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::binary;
    expr->location = location;
    expr->op = op;
    expr->children.push_back (std::move (lhs));
    expr->children.push_back (std::move (rhs));
    return expr;
}

YdspExprPtr makeUnary (YdspLocation location, YdspOperator op, YdspExprPtr operand)
{
    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::unary;
    expr->location = location;
    expr->op = op;
    expr->children.push_back (std::move (operand));
    return expr;
}

YdspExprPtr makeCall (YdspLocation location, String callee, std::vector<YdspExprPtr> args)
{
    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::call;
    expr->location = location;
    expr->text = std::move (callee);
    expr->children = std::move (args);
    return expr;
}

YdspExprPtr clone (const YdspExpr& expr)
{
    // Single AST clone pair lives in yup_YdspAstVisitor.h.
    return ydspCloneExpr (expr);
}

} // namespace YdspExprFactory

//==============================================================================

YdspParser::YdspParser (std::vector<YdspToken> tokens, YdspDiagnostics& diagnostics)
    : tokens (std::move (tokens))
    , diagnostics (diagnostics)
{
    for (size_t i = 1; i < this->tokens.size(); ++i)
        if (this->tokens[i - 1].type == YdspTokenType::kwFunc)
            functionNames.insert (this->tokens[i].text);
}

const YdspToken& YdspParser::current() const noexcept
{
    jassert (! tokens.empty());
    return tokens[std::min (index, tokens.size() - 1)];
}

const YdspToken& YdspParser::peekNext() const noexcept
{
    jassert (! tokens.empty());
    return tokens[std::min (index + 1, tokens.size() - 1)];
}

void YdspParser::advance() noexcept
{
    if (index < tokens.size() - 1)
        ++index;
}

bool YdspParser::at (YdspTokenType type) const noexcept
{
    return current().type == type;
}

bool YdspParser::atIdentifier (StringRef text) const noexcept
{
    return current().type == YdspTokenType::identifier && current().text == text;
}

bool YdspParser::match (YdspTokenType type)
{
    if (at (type))
    {
        advance();
        return true;
    }

    return false;
}

bool YdspParser::matchIdentifier (StringRef text)
{
    if (atIdentifier (text))
    {
        advance();
        return true;
    }

    return false;
}

const YdspToken& YdspParser::expect (YdspTokenType type, StringRef what)
{
    if (at (type))
    {
        const auto& token = tokens[index];

        if (index < tokens.size() - 1)
            ++index;

        return token;
    }

    errorCurrent (String ("Expected ") + what);

    if (type == YdspTokenType::semi && at (YdspTokenType::rBrace))
        return current();

    synchronize();

    return tokens[index > 0 ? index - 1 : 0];
}

const YdspToken& YdspParser::expectMemberName (StringRef what)
{
    if (isKeywordToken (current().type))
    {
        const auto& token = tokens[index];

        if (index < tokens.size() - 1)
            ++index;

        return token;
    }

    return expectIdentifier (what);
}

const YdspToken& YdspParser::expectIdentifier (StringRef what)
{
    if (current().type == YdspTokenType::identifier)
    {
        const auto& token = tokens[index];

        if (index < tokens.size() - 1)
            ++index;

        return token;
    }

    errorCurrent (String ("Expected ") + what);

    synchronize();

    return tokens[index > 0 ? index - 1 : 0];
}

void YdspParser::error (const YdspToken& token, StringRef message)
{
    diagnostics.addError (token.range, message);
}

void YdspParser::errorCurrent (StringRef message)
{
    const auto text = String (message);
    if (text.startsWith ("Expected "))
    {
        const auto found = at (YdspTokenType::endOfFile) ? String ("end of file")
                         : at (YdspTokenType::stringLiteral) ? String ("a string literal")
                         : "'" + current().text.substring (0, 48) + "'";
        error (current(), text + "; found " + found);
        return;
    }
    error (current(), message);
}

void YdspParser::synchronize()
{
    // Skip forward to a statement/declaration boundary to avoid cascading errors.
    while (! at (YdspTokenType::endOfFile) && ! at (YdspTokenType::semi) && ! at (YdspTokenType::rBrace))
        advance();

    if (at (YdspTokenType::semi) || at (YdspTokenType::rBrace))
        advance();
}

//==============================================================================

std::unique_ptr<YdspProgram> YdspParser::parseProgram()
{
    return parseProgramBody();
}

std::unique_ptr<YdspProgram> YdspParser::parseProgramBody()
{
    auto program = std::make_unique<YdspProgram>();

    while (! at (YdspTokenType::endOfFile))
    {
        if (match (YdspTokenType::kwDeclare))
        {
            parseDeclare (*program);
            continue;
        }

        if (match (YdspTokenType::kwImport))
        {
            parseImport (*program);
            continue;
        }

        if (match (YdspTokenType::kwLet))
        {
            parseProgramConstant (*program);
            continue;
        }

        if (matchIdentifier ("enum"))
        {
            program->enums.push_back (parseEnum());
            continue;
        }

        if (match (YdspTokenType::kwFunc))
        {
            parseFunction (program->functions);
            continue;
        }

        if (match (YdspTokenType::kwEvent))
        {
            program->eventShapes.push_back (parseStruct());
            continue;
        }

        if (match (YdspTokenType::kwProcessor))
        {
            program->processors.push_back (std::move (*parseProcessor()));
            continue;
        }

        if (match (YdspTokenType::kwGraph))
        {
            program->graphs.push_back (std::move (*parseGraph()));
            continue;
        }

        errorCurrent ("Expected 'declare', 'import', 'let', 'enum', 'func', 'event', 'processor' or 'graph'");
        synchronize();
    }

    return program;
}

void YdspParser::parseDeclare (YdspProgram& program)
{
    const auto keyToken = expectIdentifier ("a metadata key after 'declare'");

    if (at (YdspTokenType::stringLiteral))
    {
        YdspDeclare declare;
        declare.key = keyToken.text;
        declare.value = current().text;
        declare.location = keyToken.range;

        advance();

        if (match (YdspTokenType::semi))
            program.declares.push_back (std::move (declare));
    }
    else
    {
        errorCurrent ("Expected a string literal metadata value after 'declare'");
        synchronize();
    }
}

void YdspParser::parseImport (YdspProgram& program)
{
    const auto& token = current();

    if (token.type == YdspTokenType::identifier)
    {
        YdspImportDecl importDecl;
        importDecl.path = token.text;
        importDecl.location = token.range;

        advance();

        // Dotted module path: `import X.Y.Z` maps to the file `X/Y/Z.ydsp`.
        while (match (YdspTokenType::dot))
            importDecl.path += "." + expectIdentifier ("a module path segment after '.'").text;

        // Optional alias: `import X.Y.Z as W` forces access as `W.*`.
        if (matchIdentifier ("as"))
        {
            const auto& aliasToken = expectIdentifier ("an alias name after 'as'");
            importDecl.alias = aliasToken.text;
        }

        expect (YdspTokenType::semi, "';' after the import directive");

        program.imports.push_back (std::move (importDecl));
    }
    else
    {
        errorCurrent ("Expected a dotted module path after 'import' (e.g. 'import fx.Delay')");
        synchronize();
    }
}

void YdspParser::parseProgramConstant (YdspProgram& program)
{
    const auto& nameToken = expectIdentifier ("a constant name after 'let'");

    YdspLetDecl constant;
    constant.name = nameToken.text;
    constant.location = nameToken.range;

    expect (YdspTokenType::assign, "'=' after the constant name");

    constant.value = parseExpression();

    expect (YdspTokenType::semi, "';' after the constant declaration");

    program.constants.push_back (std::move (constant));
}

YdspEnumDecl YdspParser::parseEnum()
{
    const auto& name = expectIdentifier ("an enum name");
    YdspEnumDecl decl { name.text, name.range, {} };
    expect (YdspTokenType::lBrace, "'{' after enum name");

    int64 next = 0;
    constexpr int64 maximum = std::numeric_limits<int32>::max();
    while (at (YdspTokenType::identifier))
    {
        const auto& member = expectIdentifier ("an enum member");
        if (match (YdspTokenType::assign))
        {
            const bool negative = match (YdspTokenType::minus);
            const auto& literal = expect (YdspTokenType::intLiteral, "an integer enum value");
            const auto magnitude = parseIntegerToken (literal, maximum + (negative ? 1 : 0));
            next = negative ? -magnitude : magnitude;
        }

        if (next > maximum)
            error (member, "Enum value exceeds the int32 range");
        else
            decl.members.push_back ({ member.text, member.range, static_cast<int32> (next++) });

        if (! match (YdspTokenType::comma))
            break;
    }

    if (decl.members.empty())
        error (name, "An enum requires at least one member");
    expect (YdspTokenType::rBrace, "'}' after enum members");
    return decl;
}

//==============================================================================

template <typename Declaration>
void YdspParser::parseParameters (Declaration& declaration)
{
    constexpr bool isGraph = std::is_same_v<Declaration, YdspGraphDecl>;
    if (match (YdspTokenType::lParen))
    {
        do
        {
            const auto& parameter = expectIdentifier ("a compile-time parameter name");
            expect (YdspTokenType::colon, "':' after the parameter name");
            const auto& type = expectIdentifier ("'int' or 'type'");
            if (type.text == "type")
            {
                if (declaration.typeParameter.isNotEmpty())
                    error (parameter, isGraph ? "A graph can declare only one type parameter" : "A processor can declare only one type parameter");
                if (primitiveTypeNamed (parameter.text) || isIntrinsicName (parameter.text))
                    error (parameter, "A type parameter cannot shadow a primitive or intrinsic");
                declaration.typeParameter = parameter.text;
                expect (YdspTokenType::assign, "'=' before the default type");
                const auto& value = expectIdentifier ("a primitive default type");
                if (const auto defaultType = primitiveTypeNamed (value.text))
                    declaration.typeArgument = *defaultType;
                else
                    error (value, "Expected a primitive default type");
                continue;
            }
            if (parsePrimitiveType (type) != YdspPrimitiveType::int32Type)
                error (type, isGraph ? "Graph constants require type 'int' or 'int32'" : "Processor constants require type 'int' or 'int32'");
            expect (YdspTokenType::assign, "'=' before the constant default");
            const auto& value = expect (YdspTokenType::intLiteral, "a non-negative integer default");
            declaration.constants.emplace_back (parameter.text, static_cast<int> (parseIntegerToken (value, std::numeric_limits<int32>::max())));
        } while (match (YdspTokenType::comma));
        expect (YdspTokenType::rParen, "')' after compile-time parameters");
    }
    declarationTypeName = declaration.typeParameter;
}

std::unique_ptr<YdspProcessorDecl> YdspParser::parseProcessor()
{
    auto processor = std::make_unique<YdspProcessorDecl>();

    const auto& nameToken = expectIdentifier ("a processor name");
    processor->name = nameToken.text;
    processor->location = nameToken.range;

    parseParameters (*processor);

    // Optional latency declaration: [[ latency: N ]]
    processor->annotations = parseAnnotations();

    expect (YdspTokenType::lBrace, "'{' after processor name");

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        if (at (YdspTokenType::kwInput) || at (YdspTokenType::kwOutput))
        {
            for (auto& ep : parseEndpointWithKind())
                processor->endpoints.push_back (std::move (ep));
            continue;
        }

        if (match (YdspTokenType::kwState))
        {
            for (auto& state : parseStateList())
                processor->states.push_back (std::move (state));
            continue;
        }

        if (match (YdspTokenType::kwStruct))
        {
            processor->structs.push_back (parseStruct());
            continue;
        }

        if (match (YdspTokenType::kwInit))
        {
            if (processor->init != nullptr)
            {
                errorCurrent ("A processor may only have one init block");
                synchronize();
                continue;
            }

            // Reuse the process-body parser; init runs once, before audio starts.
            auto initBody = parseProcess();
            initBody->mode = YdspProcessMode::block;
            processor->init = std::move (initBody);
            continue;
        }

        if (match (YdspTokenType::kwFunc))
        {
            parseFunction (processor->functions);
            continue;
        }

        if (match (YdspTokenType::kwEvent))
        {
            processor->eventHandlers.push_back (parseEventHandler());
            continue;
        }

        if (match (YdspTokenType::kwProcess))
        {
            if (processor->process != nullptr)
            {
                errorCurrent ("A processor may only have one process body");
                synchronize();
                continue;
            }

            processor->process = parseProcess();
            continue;
        }

        if (at (YdspTokenType::identifier))
        {
            // Struct-typed state declarations (`Voice mono;` / `Voice voices[4];`).
            for (auto& state : parseStateList())
                processor->states.push_back (std::move (state));
            continue;
        }

        errorCurrent ("Expected an endpoint, 'state', 'func', 'event' or 'process' declaration");
        synchronize();
    }

    expect (YdspTokenType::rBrace, "'}' to close the processor");
    declarationTypeName.clear();

    return processor;
}

std::vector<YdspEndpointDecl> YdspParser::parseEndpointWithKind()
{
    const auto kindTokenLoc = current().range;
    const bool isInput = current().type == YdspTokenType::kwInput;

    advance(); // 'input' or 'output'

    if (at (YdspTokenType::kwEvent))
    {
        advance(); // 'event'

        const auto& shapeToken = expectIdentifier ("an event shape name after 'event'");

        YdspEndpointDecl endpoint;
        endpoint.kind = isInput ? YdspEndpointKind::inputEvent : YdspEndpointKind::outputEvent;
        endpoint.name = shapeToken.text;
        endpoint.location = shapeToken.range;

        expect (YdspTokenType::semi, "';' after the event endpoint declaration");

        std::vector<YdspEndpointDecl> endpoints;
        endpoints.push_back (std::move (endpoint));
        return endpoints;
    }

    YdspEndpointKind kind = isInput ? YdspEndpointKind::inputStream : YdspEndpointKind::outputStream;

    if (at (YdspTokenType::kwParameter))
    {
        kind = isInput ? YdspEndpointKind::inputParameter : YdspEndpointKind::outputParameter;
        advance();
    }
    else if (at (YdspTokenType::identifier) && current().text == "value")
    {
        errorCurrent (isInput ? "'input value' has been replaced by 'input parameter'; update this declaration"
                              : "'output value' has been replaced by 'output parameter'; update this declaration");

        kind = isInput ? YdspEndpointKind::inputParameter : YdspEndpointKind::outputParameter;
        advance();
    }
    else if (at (YdspTokenType::kwStream))
    {
        advance();
    }
    else
    {
        errorCurrent ("Expected 'stream', 'parameter' or 'event' after 'input'/'output'");
    }

    return parseEndpointList (kind, kindTokenLoc);
}

std::vector<YdspEndpointDecl> YdspParser::parseEndpointList (YdspEndpointKind kind, const YdspLocation& location)
{
    std::vector<YdspEndpointDecl> endpoints;

    std::optional<YdspPrimitiveType> sharedType;
    if (current().type == YdspTokenType::identifier)
    {
        sharedType = parsePrimitiveType (current());

        if (sharedType.has_value())
            advance();
    }

    for (;;)
    {
        endpoints.push_back (parseEndpoint (kind, location, sharedType));

        if (! match (YdspTokenType::comma))
            break;
    }

    expect (YdspTokenType::semi, "';' after endpoint declaration");

    return endpoints;
}

YdspEndpointDecl YdspParser::parseEndpoint (YdspEndpointKind kind, const YdspLocation& location, std::optional<YdspPrimitiveType> sharedType)
{
    YdspEndpointDecl endpoint;
    endpoint.kind = kind;
    endpoint.location = location;

    const bool isValueKind = kind == YdspEndpointKind::inputParameter || kind == YdspEndpointKind::outputParameter;

    if (sharedType.has_value())
    {
        endpoint.type = *sharedType;
    }
    else if (isValueKind)
    {
        const auto& typeToken = expectIdentifier ("a type (float, int, float64, int64 or bool)");
        const auto type = parsePrimitiveType (typeToken);

        if (type.has_value())
            endpoint.type = *type;
        else
            error (typeToken, "Unknown type '" + typeToken.text + "' (expected float, int, float64, int64 or bool)");
    }

    const auto& nameToken = expectIdentifier ("an endpoint name");
    endpoint.name = nameToken.text;

    if (match (YdspTokenType::lBracket))
    {
        if ((kind == YdspEndpointKind::inputStream || kind == YdspEndpointKind::outputStream)
            && ! (at (YdspTokenType::intLiteral) && peekNext().type == YdspTokenType::rBracket))
            endpoint.channelCountExpr = parseExpression();
        else
        {
            const auto& countToken = expect (YdspTokenType::intLiteral, "a channel count");
            endpoint.channelCount = static_cast<int> (parseIntegerToken (countToken, std::numeric_limits<int32>::max()));
        }

        expect (YdspTokenType::rBracket, "']' after channel count");
    }

    if (kind == YdspEndpointKind::inputParameter && match (YdspTokenType::assign))
        endpoint.defaultValue = parseExpression();

    endpoint.annotations = parseAnnotations();

    return endpoint;
}

String YdspParser::parseConstantName()
{
    auto name = current().text;
    advance();
    while (match (YdspTokenType::dot))
        name += "." + expectIdentifier ("a constant name after '.'").text;
    return name;
}

std::vector<YdspStateDecl> YdspParser::parseStateList()
{
    std::vector<YdspStateDecl> states;

    const auto& typeToken = expectIdentifier ("a type (float, int, float64, int64, bool) or a struct name");
    const auto sharedType = parsePrimitiveType (typeToken);
    const auto vectorWidth = at (YdspTokenType::less) ? parseVectorWidth (typeToken) : 0;

    for (;;)
    {
        YdspStateDecl state;
        state.vectorWidth = vectorWidth;

        if (sharedType.has_value())
            state.type = *sharedType;
        else
            state.structName = typeToken.text;

        // A missing declarator name cannot be recovered inside the list, and
        // expectIdentifier()'s synchronize would already have skipped past the
        // statement boundary - so report it and give up on the remaining
        // declarators instead of parsing a bogus one over the next declaration.
        if (! at (YdspTokenType::identifier))
        {
            errorCurrent ("Expected a state name");
            synchronize();
            return states;
        }

        const auto& nameToken = expectIdentifier ("a state name");
        state.name = nameToken.text;
        state.location = nameToken.range;

        if (match (YdspTokenType::lBracket))
        {
            if (vectorWidth != 0)
                error (nameToken, "Arrays of vectors are not supported");

            if (at (YdspTokenType::rBracket))
            {
                // `[]` without a size: the element count comes from the
                // `{ ... }` initializer list parsed below (-1 = to be inferred).
                state.arraySize = -1;
            }
            else if (at (YdspTokenType::identifier))
            {
                state.arraySizeName = parseConstantName();
            }
            else
            {
                const auto& sizeToken = expect (YdspTokenType::intLiteral, "a constant array size");
                state.arraySize = static_cast<int> (parseIntegerToken (sizeToken, std::numeric_limits<int32_t>::max()));
            }

            expect (YdspTokenType::rBracket, "']' after the array size");
        }

        if (match (YdspTokenType::assign))
        {
            if (match (YdspTokenType::lBrace))
            {
                if (vectorWidth != 0)
                    error (nameToken, "Use a vector expression to initialize vector state");

                if (! at (YdspTokenType::rBrace))
                {
                    for (;;)
                    {
                        state.initializers.push_back (parseExpression());

                        if (! match (YdspTokenType::comma))
                            break;

                        if (at (YdspTokenType::rBrace))
                            break;
                    }
                }

                expect (YdspTokenType::rBrace, "'}' to close the state initializer list");

                if (state.arraySize < 0 && state.structName.isEmpty() && ! state.initializers.empty())
                    state.arraySize = static_cast<int> (state.initializers.size());
            }
            else
            {
                state.initializers.push_back (parseExpression());
            }
        }

        state.annotations = parseAnnotations();

        states.push_back (std::move (state));

        if (! match (YdspTokenType::comma))
            break;
    }

    expect (YdspTokenType::semi, "';' after state declaration");

    return states;
}

YdspStructDecl YdspParser::parseStruct()
{
    YdspStructDecl structDecl;

    const auto& nameToken = expectIdentifier ("a struct name");
    structDecl.name = nameToken.text;
    structDecl.location = nameToken.range;

    expect (YdspTokenType::lBrace, "'{' after the struct name");

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        const auto& typeToken = expectIdentifier ("a field type");
        const auto type = parsePrimitiveType (typeToken);

        YdspStructField field;
        field.location = typeToken.range;

        if (type.has_value())
            field.type = *type;
        else
            field.structName = typeToken.text;

        const auto& fieldNameToken = expectIdentifier ("a field name");
        field.name = fieldNameToken.text;

        if (match (YdspTokenType::lBracket))
        {
            const auto& sizeToken = expect (YdspTokenType::intLiteral, "a constant field array size");
            field.arraySize = static_cast<int> (parseIntegerToken (sizeToken, std::numeric_limits<int32_t>::max()));
            if (field.arraySize == 0)
                error (sizeToken, "Field array size must be positive");

            expect (YdspTokenType::rBracket, "']' after the field array size");
        }

        expect (YdspTokenType::semi, "';' after the field declaration");

        structDecl.fields.push_back (std::move (field));
    }

    expect (YdspTokenType::rBrace, "'}' to close the struct");

    return structDecl;
}

std::unique_ptr<YdspProcessDecl> YdspParser::parseProcess()
{
    auto process = std::make_unique<YdspProcessDecl>();

    const auto& processToken = tokens[std::min (index - 1, tokens.size() - 1)];
    process->location = processToken.range;

    if (match (YdspTokenType::kwBlock))
        process->mode = YdspProcessMode::block;

    expect (YdspTokenType::lBrace, "'{' after 'process'");

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        auto stmt = parseStatement();

        if (stmt != nullptr)
            process->body.push_back (std::move (stmt));
    }

    expect (YdspTokenType::rBrace, "'}' to close the process body");

    return process;
}

YdspEventHandlerDecl YdspParser::parseEventHandler()
{
    YdspEventHandlerDecl handler;

    const auto& inputToken = expectIdentifier ("an event input name after 'event'");
    handler.endpointName = inputToken.text;
    handler.location = inputToken.range;

    expect (YdspTokenType::lParen, "'(' after the event input name");

    const auto& paramToken = expectIdentifier ("an event parameter name");
    handler.paramName = paramToken.text;

    expect (YdspTokenType::colon, "':' after the event parameter name");

    const auto& shapeToken = expectIdentifier ("an event shape name after ':'");
    handler.shapeName = shapeToken.text;

    expect (YdspTokenType::rParen, "')' after the event shape name");

    expect (YdspTokenType::lBrace, "'{' to open the event handler body");

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        auto stmt = parseStatement();

        if (stmt != nullptr)
            handler.body.push_back (std::move (stmt));
    }

    expect (YdspTokenType::rBrace, "'}' to close the event handler body");

    return handler;
}

std::vector<std::pair<String, String>> YdspParser::parseAnnotations()
{
    std::vector<std::pair<String, String>> annotations;

    if (! match (YdspTokenType::lAnnotation))
        return annotations;

    auto parseValue = [this]() -> String
    {
        if (current().type == YdspTokenType::identifier
            || current().type == YdspTokenType::stringLiteral
            || current().type == YdspTokenType::intLiteral
            || current().type == YdspTokenType::floatLiteral
            || current().type == YdspTokenType::kwTrue
            || current().type == YdspTokenType::kwFalse)
        {
            auto value = current().text;
            advance();
            return value;
        }

        if (current().type == YdspTokenType::minus || current().type == YdspTokenType::plus)
        {
            auto sign = current().text;
            advance();

            if (current().type == YdspTokenType::intLiteral || current().type == YdspTokenType::floatLiteral)
            {
                auto value = sign + current().text;
                advance();
                return value;
            }
        }

        errorCurrent ("Expected an annotation value");
        return {};
    };

    auto parseListValue = [this, &parseValue]() -> String
    {
        expect (YdspTokenType::lBrace, "'{' to open the annotation list value");

        String joined;

        for (;;)
        {
            const auto entry = parseValue();

            if (entry.isNotEmpty())
                joined += (joined.isNotEmpty() ? "," : "") + entry;

            if (! match (YdspTokenType::comma))
                break;
        }

        expect (YdspTokenType::rBrace, "'}' to close the annotation list value");

        return joined;
    };

    String key, value;

    for (;;)
    {
        key.clear();

        if (current().type == YdspTokenType::identifier
            || current().type == YdspTokenType::stringLiteral
            || isKeywordToken (current().type))
        {
            key = current().text;
            advance();
        }
        else
        {
            errorCurrent ("Expected an annotation key");
        }

        value.clear();

        if (match (YdspTokenType::colon))
            value = current().type == YdspTokenType::lBrace ? parseListValue() : parseValue();

        if (key.isNotEmpty())
            annotations.emplace_back (std::move (key), std::move (value));

        if (! match (YdspTokenType::comma))
            break;
    }

    // The lexer keeps every ']' single: 'table[order[i]]' closes two indices with the same characters.
    const auto& first = current().range;
    const auto& second = peekNext().range;

    if (at (YdspTokenType::rBracket) && peekNext().type == YdspTokenType::rBracket
        && first.endLine == second.startLine && first.endColumn == second.startColumn)
    {
        advance();
        advance();
    }
    else
    {
        errorCurrent ("Expected ']]' to close the annotation block");
        synchronize();
    }

    return annotations;
}

//==============================================================================

std::unique_ptr<YdspGraphDecl> YdspParser::parseGraph()
{
    auto graph = std::make_unique<YdspGraphDecl>();

    const auto& nameToken = expectIdentifier ("a graph name");
    graph->name = nameToken.text;
    graph->location = nameToken.range;

    parseParameters (*graph);
    graph->annotations = parseAnnotations();

    expect (YdspTokenType::lBrace, "'{' after graph name");

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        if (at (YdspTokenType::kwInput) || at (YdspTokenType::kwOutput))
        {
            if (peekNext().type == YdspTokenType::identifier && peekNext().text != "value")
            {
                if (graph->bodyKind == YdspGraphBodyKind::algebra)
                    errorCurrent ("A graph cannot have both exposed ports and a 'process =' definition");

                const auto location = current().range;
                const bool input = at (YdspTokenType::kwInput);
                advance();
                YdspConnection::Indices indices;
                const auto path = parseConnectionPath ("a node name", indices);
                if (! path.containsChar ('.'))
                    errorCurrent ("Expected a node.endpoint path after 'input' or 'output'");
                const auto alias = matchIdentifier ("as") ? expectIdentifier ("an exposed port name").text
                                                         : path.fromFirstOccurrenceOf (".", false, false);
                expect (YdspTokenType::semi, "';' after the exposed port");
                graph->expose (input, path, alias, location, std::move (indices));
            }
            else
            {
                for (auto& ep : parseEndpointWithKind())
                    graph->endpoints.push_back (std::move (ep));
            }
            continue;
        }

        if (match (YdspTokenType::kwNode))
        {
            graph->nodes.push_back (parseNode());
            continue;
        }

        if (match (YdspTokenType::kwConnection))
        {
            if (graph->bodyKind == YdspGraphBodyKind::algebra)
                errorCurrent ("A graph cannot have both a connection block and a 'process =' definition");

            graph->bodyKind = YdspGraphBodyKind::connections;
            parseConnectionBlock (*graph);
            continue;
        }

        if (match (YdspTokenType::kwProcess))
        {
            if (graph->bodyKind == YdspGraphBodyKind::connections)
                errorCurrent ("A graph cannot have both a connection block and a 'process =' definition");

            graph->bodyKind = YdspGraphBodyKind::algebra;
            parseAlgebraDefinition (*graph);
            continue;
        }

        errorCurrent ("Expected an endpoint, 'node', 'connection' or 'process' declaration");
        synchronize();
    }

    expect (YdspTokenType::rBrace, "'}' to close the graph");
    declarationTypeName.clear();

    return graph;
}

YdspNodeDecl YdspParser::parseNode()
{
    YdspNodeDecl node;

    const auto& instanceToken = expectIdentifier ("a node instance name");
    node.instanceName = instanceToken.text;
    node.location = instanceToken.range;

    node.arraySizeExpr = parseGraphIndex();

    expect (YdspTokenType::assign, "'=' after the node instance name");

    const auto& processorToken = expectIdentifier ("a processor name");
    node.processorName = processorToken.text;

    while (match (YdspTokenType::dot))
    {
        const auto& partToken = expectIdentifier ("a processor name after '.'");
        node.processorName += "." + partToken.text;
    }

    if (match (YdspTokenType::lBracket))
    {
        const auto& countToken = expect (YdspTokenType::intLiteral, "a voice count");
        node.voiceCount = static_cast<int> (parseIntegerToken (countToken, std::numeric_limits<int32_t>::max()));

        expect (YdspTokenType::rBracket, "']' after the voice count");
    }

    if (match (YdspTokenType::lParen))
    {
        if (! at (YdspTokenType::rParen))
        {
            for (;;)
            {
                const auto& paramToken = expectIdentifier ("a parameter name in the override list");

                expect (YdspTokenType::assign, "'=' after the parameter name");

                auto value = parseExpression();

                node.overrides.emplace_back (paramToken.text, std::move (value));

                if (! match (YdspTokenType::comma))
                    break;
            }
        }

        expect (YdspTokenType::rParen, "')' to close the override list");
    }

    if (match (YdspTokenType::star))
    {
        const auto& multToken = expect (YdspTokenType::intLiteral, "an integer multiplier after '*'");
        node.rateMultiplier = static_cast<int> (parseIntegerToken (multToken, std::numeric_limits<int32_t>::max()));
    }
    else if (match (YdspTokenType::slash))
    {
        const auto& divToken = expect (YdspTokenType::intLiteral, "an integer divider after '/'");
        node.rateDivider = static_cast<int> (parseIntegerToken (divToken, std::numeric_limits<int32_t>::max()));
    }

    node.annotations = parseAnnotations();

    expect (YdspTokenType::semi, "';' after node declaration");

    return node;
}

YdspExprPtr YdspParser::parseGraphIndex()
{
    if (! match (YdspTokenType::lBracket))
        return nullptr;

    auto index = parseExpression();
    expect (YdspTokenType::rBracket, "']' after the graph index");
    return index;
}

String YdspParser::parseConnectionPath (StringRef what, YdspConnection::Indices& indices)
{
    auto path = expectIdentifier (what).text;
    indices.channel = parseGraphIndex();
    if (match (YdspTokenType::dot))
    {
        indices.node = std::move (indices.channel);
        path += "." + expectIdentifier ("an endpoint name after '.'").text;
        indices.channel = parseGraphIndex();
    }

    return path;
}

void YdspParser::parseConnectionBlock (YdspGraphDecl& graph)
{
    expect (YdspTokenType::lBrace, "'{' after 'connection'");

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        YdspConnection connection;

        connection.location = current().range;
        connection.sourcePath = parseConnectionPath ("a connection source", connection.sourceIndices);

        expect (YdspTokenType::arrow, "'->' in connection");

        if (match (YdspTokenType::lBracket))
        {
            const auto& delayToken = expect (YdspTokenType::intLiteral, "a delay amount in samples");
            connection.delaySamples = static_cast<int> (parseIntegerToken (delayToken, std::numeric_limits<int32_t>::max()));

            expect (YdspTokenType::rBracket, "']' after delay amount");

            expect (YdspTokenType::arrow, "'->' after inline delay");
        }

        connection.destPath = parseConnectionPath ("a connection destination", connection.destIndices);

        expect (YdspTokenType::semi, "';' after connection");

        graph.connections.push_back (std::move (connection));
    }

    expect (YdspTokenType::rBrace, "'}' to close the connection block");
}

void YdspParser::parseAlgebraDefinition (YdspGraphDecl& graph)
{
    expect (YdspTokenType::assign, "'=' after 'process'");

    graph.algebraRoot = parseAlgebra();

    expect (YdspTokenType::semi, "';' after the process definition");
}

//==============================================================================

YdspStmtPtr YdspParser::parseStatement()
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        errorCurrent ("Statement nested too deeply");
        synchronize();
        return nullptr;
    }

    if (at (YdspTokenType::lBrace))
        return parseBlockStatement();

    if (at (YdspTokenType::identifier) && current().text == "trace" && peekNext().type == YdspTokenType::lParen)
        return parseTraceStatement();

    if (at (YdspTokenType::kwMatch))
        return parseMatchStatement();

    const auto isStatic = at (YdspTokenType::identifier) && current().text == "static";
    if (at (YdspTokenType::kwIf) || (isStatic && peekNext().type == YdspTokenType::kwIf))
        return parseIfStatement();

    if (at (YdspTokenType::kwFor) || (isStatic && peekNext().type == YdspTokenType::kwFor))
        return parseForStatement();

    if (at (YdspTokenType::kwReturn))
        return parseReturnStatement();

    if (at (YdspTokenType::kwLet))
        return parseLocalDeclaration();

    if (at (YdspTokenType::kwEmit))
        return parseEmitStatement();

    if (at (YdspTokenType::identifier) && current().text == "cancel" && peekNext().type == YdspTokenType::identifier)
    {
        auto stmt = std::make_unique<YdspStmt>();
        stmt->kind = YdspStmtKind::cancelStmt;
        stmt->location = current().range;
        advance();
        stmt->endpointName = expectIdentifier ("an endpoint name after 'cancel'").text;
        expect (YdspTokenType::semi, "';' after the cancel statement");
        return stmt;
    }

    if (at (YdspTokenType::identifier))
    {
        if ((current().text == "fft" || current().text == "ifft") && peekNext().type == YdspTokenType::lParen)
        {
            auto stmt = std::make_unique<YdspStmt>();
            stmt->kind = current().text == "fft" ? YdspStmtKind::fftStmt : YdspStmtKind::ifftStmt;
            stmt->location = current().range;
            advance();
            advance();
            stmt->value = parseExpression();
            expect (YdspTokenType::comma, "',' between transform buffers");
            stmt->target = parseExpression();
            expect (YdspTokenType::rParen, "')' after transform buffers");
            expect (YdspTokenType::semi, "';' after the transform");
            return stmt;
        }

        if (peekNext().type == YdspTokenType::identifier || (peekNext().type == YdspTokenType::less && parsePrimitiveType (current()).has_value()))
            return parseLocalDeclaration();

        return parseAssignment();
    }

    errorCurrent ("Expected a statement");

    synchronize();

    return nullptr;
}

YdspStmtPtr YdspParser::parseBlockStatement()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::block;
    stmt->location = current().range;

    expect (YdspTokenType::lBrace, "'{'");

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        auto child = parseStatement();

        if (child != nullptr)
            stmt->children.push_back (std::move (child));
    }

    expect (YdspTokenType::rBrace, "'}'");

    return stmt;
}

YdspStmtPtr YdspParser::parseTraceStatement()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::traceStmt;
    stmt->location = current().range;
    advance();
    expect (YdspTokenType::lParen, "'(' after 'trace'");
    if (! at (YdspTokenType::stringLiteral))
    {
        errorCurrent ("trace requires one string literal, for example trace(\"x = {x}\")");
        synchronize();
        return nullptr;
    }
    const auto token = current();
    advance();
    expect (YdspTokenType::rParen, "')' after the trace string");
    expect (YdspTokenType::semi, "';' after trace");

    String part;
    for (int i = 0; i < token.text.length(); ++i)
    {
        const auto c = token.text[i];
        if ((c == '{' || c == '}') && token.text[i + 1] == c)
        {
            part += c;
            ++i;
        }
        else if (c == '{')
        {
            const int start = ++i;
            while (i < token.text.length() && token.text[i] != '}')
                ++i;
            const auto name = token.text.substring (start, i);
            const auto validFirst = [] (yup_wchar ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_'; };
            bool valid = ! name.isEmpty() && validFirst (name[0]);
            for (int j = 1; j < name.length(); ++j)
                valid = valid && (validFirst (name[j]) || (name[j] >= '0' && name[j] <= '9'));
            if (i == token.text.length() || ! valid || stmt->traceValues.size() == YdspTraceQueue::maxValues)
            {
                diagnostics.addError (token.range, "Invalid trace placeholder: use {variable}, at most 8 per message; escape literal braces as {{ and }}");
                return nullptr;
            }
            stmt->traceParts.push_back (part);
            part.clear();
            auto value = std::make_unique<YdspExpr>();
            value->kind = YdspExprKind::identifier;
            value->text = name;
            value->location = token.range;
            stmt->traceValues.push_back (std::move (value));
        }
        else if (c == '}')
        {
            diagnostics.addError (token.range, "Unmatched '}' in trace string; use '}}' for a literal brace");
            return nullptr;
        }
        else
            part += c;
    }
    stmt->traceParts.push_back (part);
    return stmt;
}

YdspStmtPtr YdspParser::parseMatchStatement()
{
    auto block = std::make_unique<YdspStmt>();
    block->location = current().range;
    advance();
    expect (YdspTokenType::lParen, "'(' after 'match'");

    auto selector = std::make_unique<YdspStmt>();
    selector->kind = YdspStmtKind::localDecl;
    selector->location = block->location;
    selector->isLet = true;
    selector->isMatchSelector = true;
    // '$' cannot occur in a source identifier.
    selector->name = "$match" + String (block->location.startLine) + "_" + String (block->location.startColumn);
    const auto name = selector->name;
    selector->value = parseExpression();
    block->children.push_back (std::move (selector));
    expect (YdspTokenType::rParen, "')' after the match selector");
    expect (YdspTokenType::lBrace, "'{' before match arms");

    YdspStmtPtr chain;
    auto* next = &chain;
    int patternCount = 0;
    int boolPatterns = 0;
    bool fallback = false;
    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        const YdspLocation location = current().range;
        if (fallback)
        {
            errorCurrent ("The '_' match arm must be last");
            break;
        }
        fallback = match (YdspTokenType::underscore);
        if (! fallback && ++patternCount > 128)
        {
            errorCurrent ("A match block supports at most 128 pattern arms");
            break;
        }
        YdspExprPtr pattern;
        if (! fallback)
        {
            if (! at (YdspTokenType::intLiteral) && ! at (YdspTokenType::minus)
                && ! at (YdspTokenType::kwTrue) && ! at (YdspTokenType::kwFalse) && ! at (YdspTokenType::identifier))
            {
                errorCurrent ("Expected an integer or boolean literal, integer constant or '_' in a match arm");
                break;
            }
            if (at (YdspTokenType::minus) && peekNext().type != YdspTokenType::intLiteral)
            {
                errorCurrent ("Expected an integer literal after '-' in a match pattern");
                break;
            }
            pattern = parseUnary();
            if (pattern->kind == YdspExprKind::unary && pattern->op == YdspOperator::neg
                && pattern->children[0]->kind == YdspExprKind::intLiteral)
                pattern = YdspExprFactory::makeInt (location, -pattern->children[0]->integer);
            if (pattern->kind != YdspExprKind::intLiteral && pattern->kind != YdspExprKind::boolLiteral && dottedPathOf (*pattern).isEmpty())
            {
                errorCurrent ("Match patterns must be integer or boolean literals or integer constants");
                break;
            }
        }
        expect (YdspTokenType::matchArrow, "'=>' after a match pattern");
        if (! at (YdspTokenType::lBrace))
        {
            errorCurrent ("Expected '{' for the match arm body");
            break;
        }
        auto body = parseBlockStatement();
        if (fallback)
        {
            *next = std::move (body);
        }
        else
        {
            auto arm = std::make_unique<YdspStmt>();
            arm->kind = YdspStmtKind::ifStmt;
            arm->location = location;
            auto selectorValue = YdspExprFactory::makeIdentifier (location, name);
            if (pattern->kind == YdspExprKind::boolLiteral)
            {
                boolPatterns |= pattern->flag ? 1 : 2;
                arm->cond = pattern->flag ? std::move (selectorValue)
                                          : YdspExprFactory::makeUnary (location, YdspOperator::notL, std::move (selectorValue));
            }
            else
            {
                arm->cond = YdspExprFactory::makeBinary (location, YdspOperator::eq, std::move (selectorValue), std::move (pattern));
            }
            arm->thenStmt = std::move (body);
            *next = std::move (arm);
            next = &(*next)->elseStmt;
        }
        if (! match (YdspTokenType::comma))
            break;
    }
    // `true` and `false` arms cover every value: the second one is a plain else.
    if (boolPatterns == 3 && patternCount == 2 && ! fallback && chain->elseStmt != nullptr)
        chain->elseStmt = std::move (chain->elseStmt->thenStmt);

    if (chain == nullptr)
        errorCurrent ("A match block requires at least one arm");
    else
        block->children.push_back (std::move (chain));
    expect (YdspTokenType::rBrace, "'}' after match arms (separate arms with ',')");
    return block;
}

YdspStmtPtr YdspParser::parseIfStatement()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::ifStmt;
    stmt->location = current().range;
    stmt->isStaticIf = match (YdspTokenType::identifier);

    advance(); // 'if'

    expect (YdspTokenType::lParen, "'(' after 'if'");

    stmt->cond = parseExpression();

    expect (YdspTokenType::rParen, "')' after the if condition");

    stmt->thenStmt = parseStatement();

    if (match (YdspTokenType::kwElse))
        stmt->elseStmt = parseStatement();

    return stmt;
}

YdspStmtPtr YdspParser::parseForStatement()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::forStmt;
    stmt->location = current().range;
    stmt->isStaticFor = match (YdspTokenType::identifier);

    advance(); // 'for'

    const auto& nameToken = expectIdentifier ("a loop variable name");
    stmt->name = nameToken.text;

    if (! matchIdentifier ("in"))
        errorCurrent ("Expected 'in' after the loop variable");

    stmt->startExpr = parseExpression();

    expect (YdspTokenType::range, "'..' between the loop bounds");

    stmt->endExpr = parseExpression();

    stmt->body = parseStatement();

    return stmt;
}

int YdspParser::parseVectorWidth (const YdspToken& type)
{
    if (parsePrimitiveType (type) != YdspPrimitiveType::float32Type)
        error (type, "Only float32 vectors are supported");

    expect (YdspTokenType::less, "'<' before the vector width");
    const auto& token = expect (YdspTokenType::intLiteral, "an integer literal vector width");
    const auto width = parseIntegerToken (token, std::numeric_limits<int64_t>::max());
    expect (YdspTokenType::greater, "'>' after the vector width");
    if (width < 2 || width > YdspExpr::maxVectorWidth)
    {
        error (token, "Vector width must be between 2 and " + String (YdspExpr::maxVectorWidth));
        return 0;
    }
    return static_cast<int> (width);
}

YdspStmtPtr YdspParser::parseLocalDeclaration()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::localDecl;
    stmt->location = current().range;

    if (match (YdspTokenType::kwLet))
    {
        stmt->isLet = true;

        if (match (YdspTokenType::lParen))
        {
            do
            {
                stmt->tupleNames.push_back (expectIdentifier ("a result name").text);
            } while (match (YdspTokenType::comma));
            expect (YdspTokenType::rParen, "')' after result names");
            if (stmt->tupleNames.size() < 2)
                errorCurrent ("Destructuring requires at least two result names");
        }
        else
            stmt->name = expectIdentifier ("a variable name after 'let'").text;

        expect (YdspTokenType::assign, "'=' after the variable name");

        stmt->value = parseExpression();
    }
    else
    {
        const auto& typeToken = expectIdentifier ("a type name (float, int, float64, int64 or bool)");
        const auto type = parsePrimitiveType (typeToken);

        if (type.has_value())
            stmt->declType = *type;
        else
            stmt->structName = typeToken.text;

        stmt->hasDeclType = true;

        if (at (YdspTokenType::less))
            stmt->vectorWidth = parseVectorWidth (typeToken);

        const auto& nameToken = expectIdentifier ("a variable name");
        stmt->name = nameToken.text;

        if (match (YdspTokenType::assign))
            stmt->value = parseExpression();
    }

    expect (YdspTokenType::semi, "';' after the local declaration");

    return stmt;
}

YdspStmtPtr YdspParser::parseEmitStatement()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::emitStmt;
    stmt->location = current().range;

    advance(); // 'emit'

    const auto& shapeToken = expectIdentifier ("an event shape name after 'emit'");
    stmt->shapeName = shapeToken.text;

    expect (YdspTokenType::lParen, "'(' after the shape name");

    if (! at (YdspTokenType::rParen))
    {
        for (;;)
        {
            const auto& fieldToken = expectIdentifier ("a field name in the emit field list");

            expect (YdspTokenType::colon, "':' after the field name");

            auto value = parseExpression();

            stmt->emitFields.emplace_back (fieldToken.text, std::move (value));

            if (! match (YdspTokenType::comma))
                break;
        }
    }

    expect (YdspTokenType::rParen, "')' to close the emit field list");

    expect (YdspTokenType::arrow, "'->' after the emit field list");

    const auto& endpointToken = expectIdentifier ("an endpoint name after '->'");
    stmt->endpointName = endpointToken.text;

    if (at (YdspTokenType::identifier) && current().text == "after")
    {
        advance();
        stmt->value = parseExpression();
    }

    expect (YdspTokenType::semi, "';' after the emit statement");

    return stmt;
}

bool YdspParser::callsFunction (const YdspExpr& expr) const
{
    // A dotted name is a function of an imported file.
    bool found = expr.kind == YdspExprKind::call && (functionNames.contains (expr.text) || expr.text.containsChar ('.'));
    ydspForEachSubExpr (expr, [&] (const YdspExpr& child) { found = found || callsFunction (child); });
    return found;
}

YdspStmtPtr YdspParser::parseAssignment()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::assign;
    stmt->location = current().range;

    auto target = std::make_unique<YdspExpr>();
    target->kind = YdspExprKind::identifier;
    target->location = current().range;
    target->text = current().text;

    advance();

    for (;;)
    {
        if (match (YdspTokenType::lBracket))
        {
            auto indexExpr = parseExpression();

            expect (YdspTokenType::rBracket, "']' after the index");

            auto indexed = std::make_unique<YdspExpr>();
            indexed->kind = YdspExprKind::index;
            indexed->location = target->location;
            indexed->children.push_back (std::move (target));
            indexed->children.push_back (std::move (indexExpr));

            target = std::move (indexed);
            continue;
        }

        if (match (YdspTokenType::dot))
        {
            const auto& memberToken = expectMemberName ("a member name after '.'");

            auto memberExpr = std::make_unique<YdspExpr>();
            memberExpr->kind = YdspExprKind::member;
            memberExpr->location = target->location;
            memberExpr->text = memberToken.text;
            memberExpr->children.push_back (std::move (target));

            target = std::move (memberExpr);
            continue;
        }

        break;
    }

    stmt->target = std::move (target);

    YdspOperator compoundOp = YdspOperator::none;
    if (match (YdspTokenType::plusEq))
        compoundOp = YdspOperator::add;
    else if (match (YdspTokenType::minusEq))
        compoundOp = YdspOperator::sub;
    else if (match (YdspTokenType::starEq))
        compoundOp = YdspOperator::mul;
    else if (match (YdspTokenType::slashEq))
        compoundOp = YdspOperator::div;
    else if (match (YdspTokenType::percentEq))
        compoundOp = YdspOperator::mod;
    else if (match (YdspTokenType::ampersandEq))
        compoundOp = YdspOperator::bitAnd;
    else if (match (YdspTokenType::pipeEq))
        compoundOp = YdspOperator::bitOr;
    else if (match (YdspTokenType::caretEq))
        compoundOp = YdspOperator::bitXor;
    else if (match (YdspTokenType::shlEq))
        compoundOp = YdspOperator::shl;
    else if (match (YdspTokenType::shrEq))
        compoundOp = YdspOperator::shr;
    else
        expect (YdspTokenType::assign, "'=' in assignment");

    stmt->value = parseExpression();

    std::vector<YdspStmtPtr> indexLocals;
    if (compoundOp != YdspOperator::none)
    {
        // The target is both read and written: an index calling a function goes to a local, to call it once.
        for (auto* node = stmt->target.get(); ! node->children.empty(); node = node->children[0].get())
        {
            if (node->kind != YdspExprKind::index || ! callsFunction (*node->children[1]))
                continue;

            const auto location = node->children[1]->location;
            auto local = std::make_unique<YdspStmt>();
            local->kind = YdspStmtKind::localDecl;
            local->location = location;
            local->isLet = true;
            // '$' cannot occur in a source identifier.
            local->name = "$index" + String (location.startLine) + "_" + String (location.startColumn);
            local->value = std::exchange (node->children[1], YdspExprFactory::makeIdentifier (location, local->name));
            indexLocals.insert (indexLocals.begin(), std::move (local));
        }

        auto targetExpr = YdspExprFactory::clone (*stmt->target);
        stmt->value = YdspExprFactory::makeBinary (stmt->location, compoundOp, std::move (targetExpr), std::move (stmt->value));
    }

    expect (YdspTokenType::semi, "';' after the assignment");

    if (indexLocals.empty())
        return stmt;

    auto block = std::make_unique<YdspStmt>();
    block->kind = YdspStmtKind::block;
    block->location = stmt->location;
    block->children = std::move (indexLocals);
    block->children.push_back (std::move (stmt));
    return block;
}

//==============================================================================

YdspStmtPtr YdspParser::parseReturnStatement()
{
    auto stmt = std::make_unique<YdspStmt>();
    stmt->kind = YdspStmtKind::returnStmt;
    stmt->location = current().range;

    advance(); // 'return'

    if (parsingTupleFunction && match (YdspTokenType::lParen))
    {
        do
        {
            stmt->tupleValues.push_back (parseExpression());
        } while (match (YdspTokenType::comma));
        expect (YdspTokenType::rParen, "')' after return values");
    }
    else if (! at (YdspTokenType::semi))
        stmt->returnExpr = parseExpression();

    expect (YdspTokenType::semi, "';' after the return statement");

    return stmt;
}

static void specializeFunction (YdspFuncDecl& func, const String& typeName, YdspPrimitiveType type)
{
    const auto resolve = [type] (YdspPrimitiveType& t)
    {
        if (t == YdspPrimitiveType::functionType)
            t = type;
    };
    for (auto index : func.inferredParams)
        func.params[index].second = type;
    resolve (func.returnType);
    for (auto& result : func.tupleTypes)
        resolve (result);

    const auto visitExpr = [&] (auto&& self, YdspExpr& expr) -> void
    {
        if (expr.kind == YdspExprKind::call && expr.text == typeName)
            expr.text = toString (type);
        ydspForEachSubExpr (expr, [&] (YdspExpr& child) { self (self, child); });
    };
    const auto visitStmt = [&] (auto&& self, YdspStmt& stmt) -> void
    {
        resolve (stmt.declType);
        ydspForEachSubExpr (stmt, [&] (YdspExpr& expr) { visitExpr (visitExpr, expr); });
        ydspForEachSubStmt (stmt, [&] (YdspStmt& child) { self (self, child); });
    };
    for (auto& stmt : func.body)
        visitStmt (visitStmt, *stmt);
}

void YdspParser::parseFunction (std::vector<YdspFuncDecl>& functions)
{
    YdspFuncDecl func;

    const auto& nameToken = expectIdentifier ("a function name");
    func.name = nameToken.text;
    func.location = nameToken.range;

    if (match (YdspTokenType::less))
    {
        const auto& parameter = expectIdentifier ("a function type parameter");
        if (parsePrimitiveType (parameter) || isIntrinsicName (parameter.text) || parameter.text == func.name)
            error (parameter, "A function type parameter cannot shadow a type, intrinsic or its function");
        functionTypeName = parameter.text;
        expect (YdspTokenType::greater, "'>' after the single function type parameter");
    }

    expect (YdspTokenType::lParen, "'(' after function name");

    if (! at (YdspTokenType::rParen))
    {
        for (;;)
        {
            const auto& nameToken = expectIdentifier ("a parameter name");

            expect (YdspTokenType::colon, "':' after the parameter name");

            const auto& typeToken = expectIdentifier ("a parameter type (float, int, float64, int64 or bool)");

            YdspPrimitiveType paramType = YdspPrimitiveType::float32Type;
            const auto type = parsePrimitiveType (typeToken);

            if (type.has_value())
                paramType = *type;
            else
                func.paramStructs.emplace (func.params.size(), typeToken.text);

            if (at (YdspTokenType::less))
            {
                func.paramWidths.resize (func.params.size() + 1);
                func.paramWidths.back() = parseVectorWidth (typeToken);
            }
            else if (match (YdspTokenType::lBracket))
            {
                if (! type.has_value())
                    error (typeToken, "Array views require a primitive element type");
                expect (YdspTokenType::rBracket, "']' after '[' in an array view parameter");
                func.viewParams.insert (func.params.size());
            }

            if (paramType == YdspPrimitiveType::functionType)
                func.inferredParams.insert (func.params.size());
            if (functionTypeName.isNotEmpty() && nameToken.text == functionTypeName)
                error (nameToken, "A parameter cannot shadow the function type parameter");
            func.params.emplace_back (nameToken.text, paramType);

            if (! match (YdspTokenType::comma))
                break;
        }
    }

    expect (YdspTokenType::rParen, "')' after function parameters");

    if (match (YdspTokenType::colon))
    {
        const auto resultType = [&] (bool tuple)
        {
            const auto& token = expectIdentifier ("a return type");
            const auto type = parsePrimitiveType (token);
            if (! type && ! tuple)
                func.returnStruct = token.text;
            else if (! type)
                error (token, "Unknown type '" + token.text + "' (expected float, int, float64, int64 or bool)");
            return type.value_or (YdspPrimitiveType::float32Type);
        };
        if (match (YdspTokenType::lParen))
        {
            do
            {
                func.tupleTypes.push_back (resultType (true));
            } while (match (YdspTokenType::comma));
            expect (YdspTokenType::rParen, "')' after return types");
            if (func.tupleTypes.size() < 2)
                errorCurrent ("A tuple requires at least two return types");
        }
        else
        {
            func.hasReturnType = true;
            const auto& token = current();
            func.returnType = resultType (false);
            if (at (YdspTokenType::less))
                func.returnWidth = parseVectorWidth (token);
        }
    }

    expect (YdspTokenType::lBrace, "'{' to start the function body");
    parsingTupleFunction = ! func.tupleTypes.empty();

    while (! at (YdspTokenType::rBrace) && ! at (YdspTokenType::endOfFile))
    {
        auto stmt = parseStatement();

        if (stmt != nullptr)
            func.body.push_back (std::move (stmt));
    }

    expect (YdspTokenType::rBrace, "'}' to close the function body");
    parsingTupleFunction = false;

    if (functionTypeName.isNotEmpty())
    {
        if (func.inferredParams.empty())
            error (nameToken, "Cannot infer '" + functionTypeName + "' without a parameter of that type");

        // Exactly two concrete overloads per declaration, independent of call count.
        auto single = ydspCloneFunction (func);
        specializeFunction (single, functionTypeName, YdspPrimitiveType::float32Type);
        specializeFunction (func, functionTypeName, YdspPrimitiveType::float64Type);
        functionTypeName.clear();
        functions.push_back (std::move (single));
    }
    functions.push_back (std::move (func));
}

//==============================================================================

namespace
{

struct YdspBinaryOperator
{
    int level = -1;
    YdspOperator op = YdspOperator::none;
};

/** Returns the precedence level of a binary operator, the loosest being 0, and what it
    makes. All of them are left-associative. `a @ n` is a delay, not an operator. */
constexpr YdspBinaryOperator binaryOperatorOf (YdspTokenType token) noexcept
{
    switch (token)
    {
        case YdspTokenType::orOr:
            return { 0, YdspOperator::orL };
        case YdspTokenType::andAnd:
            return { 1, YdspOperator::andL };
        case YdspTokenType::pipe:
            return { 2, YdspOperator::bitOr };
        case YdspTokenType::caret:
            return { 3, YdspOperator::bitXor };
        case YdspTokenType::ampersand:
            return { 4, YdspOperator::bitAnd };
        case YdspTokenType::equal:
            return { 5, YdspOperator::eq };
        case YdspTokenType::notEqual:
            return { 5, YdspOperator::ne };
        case YdspTokenType::less:
            return { 6, YdspOperator::lt };
        case YdspTokenType::lessEqual:
            return { 6, YdspOperator::le };
        case YdspTokenType::greater:
            return { 6, YdspOperator::gt };
        case YdspTokenType::greaterEqual:
            return { 6, YdspOperator::ge };
        case YdspTokenType::shl:
            return { 7, YdspOperator::shl };
        case YdspTokenType::shr:
            return { 7, YdspOperator::shr };
        case YdspTokenType::at:
            return { 8, YdspOperator::none };
        case YdspTokenType::plus:
            return { 9, YdspOperator::add };
        case YdspTokenType::minus:
            return { 9, YdspOperator::sub };
        case YdspTokenType::star:
            return { 10, YdspOperator::mul };
        case YdspTokenType::slash:
            return { 10, YdspOperator::div };
        case YdspTokenType::percent:
            return { 10, YdspOperator::mod };
        default:
            return {};
    }
}

} // namespace

//==============================================================================

YdspParser::ChainDepth::ChainDepth (YdspParser& parserToUse) noexcept
    : parser (parserToUse)
    , outerDeepestNesting (std::exchange (parserToUse.deepestNesting, parserToUse.recursionDepth))
{
}

YdspParser::ChainDepth::~ChainDepth() noexcept
{
    parser.deepestNesting = jmax (parser.deepestNesting, outerDeepestNesting);
}

bool YdspParser::ChainDepth::extend()
{
    // The new link sits above every operand of the chain so far, however deep they went
    if (++parser.deepestNesting <= YdspRecursionGuard::maxDepth)
        return true;

    parser.errorCurrent ("Expression nested too deeply");
    return false;
}

//==============================================================================

YdspExprPtr YdspParser::parseExpression()
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        errorCurrent ("Expression nested too deeply");
        return std::make_unique<YdspExpr>();
    }

    deepestNesting = jmax (deepestNesting, recursionDepth);

    return parseTernary();
}

YdspExprPtr YdspParser::parseTernary()
{
    auto cond = parseBinary (0);

    if (match (YdspTokenType::question))
    {
        auto expr = std::make_unique<YdspExpr>();
        expr->kind = YdspExprKind::ternary;
        expr->location = cond->location;

        auto thenExpr = parseExpression();

        expect (YdspTokenType::colon, "':' in the ternary expression");

        auto elseExpr = parseExpression();

        expr->children.push_back (std::move (cond));
        expr->children.push_back (std::move (thenExpr));
        expr->children.push_back (std::move (elseExpr));

        return expr;
    }

    return cond;
}

YdspExprPtr YdspParser::parseBinary (int level)
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        errorCurrent ("Expression nested too deeply");
        return std::make_unique<YdspExpr>();
    }

    ChainDepth chain (*this);
    auto lhs = parseUnary();

    for (;;)
    {
        const auto binary = binaryOperatorOf (current().type);

        if (binary.level < level || ! chain.extend())
            break;

        // Only the operators binding tighter recurse: a frame per level would be a stack of them per parenthesis
        const auto& opToken = tokens[index++];
        auto rhs = parseBinary (binary.level + 1);

        if (binary.op != YdspOperator::none)
        {
            lhs = YdspExprFactory::makeBinary (opToken.range, binary.op, std::move (lhs), std::move (rhs));
            continue;
        }

        auto expr = std::make_unique<YdspExpr>();
        expr->kind = YdspExprKind::delay;
        expr->location = opToken.range;
        expr->children.push_back (std::move (lhs));
        expr->children.push_back (std::move (rhs));
        lhs = std::move (expr);
    }

    return lhs;
}

YdspExprPtr YdspParser::parseUnary()
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        errorCurrent ("Expression nested too deeply");
        return std::make_unique<YdspExpr>();
    }

    deepestNesting = jmax (deepestNesting, recursionDepth);

    if (at (YdspTokenType::minus))
    {
        const auto& opToken = tokens[index++];
        constexpr auto minimumMagnitude = uint64_t { 1 } << 63;
        if (at (YdspTokenType::intLiteral)
            && parseIntegerMagnitude (current().text, minimumMagnitude) == minimumMagnitude)
        {
            advance();
            return YdspExprFactory::makeInt (opToken.range, std::numeric_limits<int64_t>::min());
        }
        auto operand = parseUnary();
        return YdspExprFactory::makeUnary (opToken.range, YdspOperator::neg, std::move (operand));
    }

    if (at (YdspTokenType::not_))
    {
        const auto& opToken = tokens[index++];
        auto operand = parseUnary();
        return YdspExprFactory::makeUnary (opToken.range, YdspOperator::notL, std::move (operand));
    }

    if (at (YdspTokenType::tilde))
    {
        const auto& opToken = tokens[index++];
        auto operand = parseUnary();
        return YdspExprFactory::makeUnary (opToken.range, YdspOperator::notI, std::move (operand));
    }

    return parsePostfix();
}

YdspExprPtr YdspParser::parsePostfix()
{
    ChainDepth chain (*this);
    auto expr = parsePrimary();

    for (;;)
    {
        const auto continues = at (YdspTokenType::apostrophe) || at (YdspTokenType::lBracket) || at (YdspTokenType::dot);

        if (! continues || ! chain.extend())
            break;

        if (match (YdspTokenType::apostrophe))
        {
            auto prevExpr = std::make_unique<YdspExpr>();
            prevExpr->kind = YdspExprKind::prev;
            prevExpr->location = expr->location;
            prevExpr->children.push_back (std::move (expr));
            expr = std::move (prevExpr);
            continue;
        }

        if (at (YdspTokenType::lBracket))
        {
            advance();

            auto indexExpr = parseExpression();

            expect (YdspTokenType::rBracket, "']' after the index");

            auto indexed = std::make_unique<YdspExpr>();
            indexed->kind = YdspExprKind::index;
            indexed->location = expr->location;
            indexed->children.push_back (std::move (expr));
            indexed->children.push_back (std::move (indexExpr));

            expr = std::move (indexed);
            continue;
        }

        if (match (YdspTokenType::dot))
        {
            const auto& memberToken = expectMemberName ("a member name after '.'");

            if (at (YdspTokenType::lParen))
            {
                auto dottedName = dottedPathOf (*expr);

                if (dottedName.isNotEmpty())
                {
                    dottedName += "." + memberToken.text;
                    advance(); // '('

                    std::vector<YdspExprPtr> args;

                    if (! at (YdspTokenType::rParen))
                    {
                        for (;;)
                        {
                            args.push_back (parseExpression());

                            if (! match (YdspTokenType::comma))
                                break;
                        }
                    }

                    expect (YdspTokenType::rParen, "')' to close the call");

                    expr = YdspExprFactory::makeCall (expr->location, dottedName, std::move (args));
                    continue;
                }
            }

            auto memberExpr = std::make_unique<YdspExpr>();
            memberExpr->kind = YdspExprKind::member;
            memberExpr->location = expr->location;
            memberExpr->text = memberToken.text;
            memberExpr->children.push_back (std::move (expr));

            expr = std::move (memberExpr);
        }
    }

    return expr;
}

int64_t YdspParser::parseIntegerToken (const YdspToken& token, int64_t limit)
{
    if (const auto value = parseIntegerMagnitude (token.text, static_cast<uint64_t> (limit)))
        return static_cast<int64_t> (*value);
    error (token, "Integer literal exceeds the supported range");
    return 0;
}

YdspExprPtr YdspParser::parsePrimary()
{
    const auto& token = current();

    if (token.type == YdspTokenType::intLiteral)
    {
        advance();
        return YdspExprFactory::makeInt (token.range, parseIntegerToken (token, std::numeric_limits<int64_t>::max()));
    }

    if (token.type == YdspTokenType::floatLiteral)
    {
        advance();
        const auto value = parseFloatLiteralText (token.text);
        if (! std::isfinite (value))
            error (token, "Nonfinite source constants are not allowed");
        return YdspExprFactory::makeFloat (token.range, std::isfinite (value) ? value : 0.0);
    }

    if (token.type == YdspTokenType::kwTrue || token.type == YdspTokenType::kwFalse)
    {
        advance();
        return YdspExprFactory::makeBool (token.range, token.type == YdspTokenType::kwTrue);
    }

    if (token.type == YdspTokenType::identifier)
    {
        advance();

        if (token.text == "inf" || token.text == "nan")
            error (token, "Nonfinite source constants are not allowed");

        int vectorWidth = 0;
        if (at (YdspTokenType::less) && parsePrimitiveType (token).has_value()
            && index + 3 < tokens.size() && tokens[index + 2].type == YdspTokenType::greater && tokens[index + 3].type == YdspTokenType::lParen)
            vectorWidth = parseVectorWidth (token);

        if (at (YdspTokenType::lParen))
        {
            advance();

            std::vector<YdspExprPtr> args;

            if (! at (YdspTokenType::rParen))
            {
                for (;;)
                {
                    args.push_back (parseExpression());

                    if (! match (YdspTokenType::comma))
                        break;
                }
            }

            expect (YdspTokenType::rParen, "')' to close the call");

            auto call = YdspExprFactory::makeCall (token.range, token.text, std::move (args));
            if (vectorWidth != 0)
                call->text += "<" + String (vectorWidth) + ">";
            call->vectorWidth = vectorWidth;
            return call;
        }

        return YdspExprFactory::makeIdentifier (token.range, token.text);
    }

    if (token.type == YdspTokenType::lParen)
        return parseParenthesized();

    errorCurrent ("Expected an expression");

    synchronize();

    return YdspExprFactory::makeInt (token.range, 0);
}

YdspExprPtr YdspParser::parseParenthesized()
{
    advance(); // '('

    auto expr = parseExpression();

    expect (YdspTokenType::rParen, "')'");

    return expr;
}

//==============================================================================

YdspExprPtr YdspParser::parseAlgebra()
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        errorCurrent ("Graph expression nested too deeply");
        return std::make_unique<YdspExpr>();
    }

    deepestNesting = jmax (deepestNesting, recursionDepth);

    return parseAlgebraParallel();
}

YdspExprPtr YdspParser::parseAlgebraParallel()
{
    ChainDepth chain (*this);
    auto lhs = parseAlgebraSequential();

    while (at (YdspTokenType::comma) && chain.extend())
    {
        const auto& opToken = tokens[index++];
        auto rhs = parseAlgebraSequential();

        auto expr = std::make_unique<YdspExpr>();
        expr->kind = YdspExprKind::graphOp;
        expr->op = YdspOperator::par;
        expr->location = opToken.range;
        expr->children.push_back (std::move (lhs));
        expr->children.push_back (std::move (rhs));
        lhs = std::move (expr);
    }

    return lhs;
}

YdspExprPtr YdspParser::parseAlgebraSequential()
{
    ChainDepth chain (*this);
    auto lhs = parseAlgebraRecursive();

    for (;;)
    {
        YdspOperator op = YdspOperator::none;

        if (at (YdspTokenType::colon))
            op = YdspOperator::seq;
        else if (at (YdspTokenType::lessColon))
            op = YdspOperator::split;
        else if (at (YdspTokenType::colonGreater))
            op = YdspOperator::merge;

        if (op == YdspOperator::none || ! chain.extend())
            break;

        const auto& opToken = tokens[index++];
        auto rhs = parseAlgebraRecursive();

        auto expr = std::make_unique<YdspExpr>();
        expr->kind = YdspExprKind::graphOp;
        expr->op = op;
        expr->location = opToken.range;
        expr->children.push_back (std::move (lhs));
        expr->children.push_back (std::move (rhs));
        lhs = std::move (expr);
    }

    return lhs;
}

YdspExprPtr YdspParser::parseAlgebraRecursive()
{
    YdspRecursionGuard guard (recursionDepth);

    if (guard.exceeded())
    {
        errorCurrent ("Graph expression nested too deeply");
        return std::make_unique<YdspExpr>();
    }

    deepestNesting = jmax (deepestNesting, recursionDepth);

    ChainDepth chain (*this);
    auto lhs = parseAlgebraPrimary();

    while (at (YdspTokenType::tilde) && chain.extend())
    {
        const auto& opToken = tokens[index++];
        auto rhs = parseAlgebraRecursive();

        auto expr = std::make_unique<YdspExpr>();
        expr->kind = YdspExprKind::graphOp;
        expr->op = YdspOperator::recurse;
        expr->location = opToken.range;
        expr->children.push_back (std::move (lhs));
        expr->children.push_back (std::move (rhs));
        lhs = std::move (expr);
    }

    return lhs;
}

YdspExprPtr YdspParser::parseAlgebraPrimary()
{
    const auto& token = current();

    if (token.type == YdspTokenType::underscore)
    {
        advance();

        auto expr = std::make_unique<YdspExpr>();
        expr->kind = YdspExprKind::graphLeaf;
        expr->text = "_";
        expr->location = token.range;
        return expr;
    }

    if (token.type == YdspTokenType::identifier)
    {
        advance();

        auto expr = std::make_unique<YdspExpr>();
        expr->kind = YdspExprKind::graphLeaf;
        expr->text = token.text;
        expr->location = token.range;

        while (at (YdspTokenType::dot))
        {
            advance();

            const auto& partToken = expectIdentifier ("a processor name after '.'");
            expr->text += "." + partToken.text;
        }

        if (auto index = parseGraphIndex())
        {
            expr->children.push_back (std::move (index));
            return expr;
        }

        if (at (YdspTokenType::lParen))
        {
            advance();

            if (! at (YdspTokenType::rParen))
            {
                for (;;)
                {
                    const auto& paramToken = expectIdentifier ("a parameter name in the override list");

                    expect (YdspTokenType::assign, "'=' after the parameter name");

                    auto value = parseExpression();

                    expr->overrides.emplace_back (paramToken.text, std::move (value));

                    if (! match (YdspTokenType::comma))
                        break;
                }
            }

            expect (YdspTokenType::rParen, "')' to close the override list");
        }

        return expr;
    }

    if (token.type == YdspTokenType::lParen)
    {
        advance();

        auto expr = parseAlgebra();

        expect (YdspTokenType::rParen, "')'");

        return expr;
    }

    errorCurrent ("Expected a graph expression (a name, '_' or '(')");

    synchronize();

    auto expr = std::make_unique<YdspExpr>();
    expr->kind = YdspExprKind::graphLeaf;
    expr->text = "_";
    expr->location = token.range;
    return expr;
}

} // namespace yup
