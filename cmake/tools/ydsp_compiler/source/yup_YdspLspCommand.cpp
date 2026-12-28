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

#include "yup_YdspCommands.h"
#include <yup_dsp_jit/yup_dsp_jit.h>

#include <iostream>
#include <limits>

#if YUP_WINDOWS
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

using namespace yup;

static String readLine()
{
    String result;
    char character = 0;

    while (std::cin.get (character) && character != '\n')
        result += character;

    return result;
}

static void sendLsp (const String& body)
{
    std::cout << "Content-Length: " << body.getNumBytesAsUTF8() << "\r\n\r\n";
    std::cout.write (body.toRawUTF8(), static_cast<std::streamsize> (body.getNumBytesAsUTF8()));
    std::cout.flush();
}

static String quoted (const String& value)
{
    return JSON::toString (var (value), true);
}

static String sourceText (const File& file, const YdspCompileOptions& options)
{
    const auto overlay = options.sourceOverrides.find (file.getFullPathName());
    if (overlay != options.sourceOverrides.end())
        return overlay->second;
    return file.getSize() <= YdspInputLimits::maxSourceBytes ? file.loadFileAsString() : String();
}

static File projectForSource (const File& source, const YdspCompileOptions& options, StringArray* sources = nullptr)
{
    if (source.hasFileExtension ("ydsp-project"))
        return source;
    for (auto directory = source.getParentDirectory();;)
    {
        for (const auto& candidate : directory.findChildFiles (File::findFiles, false, "*.ydsp-project"))
        {
            YdspDiagnostics diagnostics;
            const auto overlay = options.sourceOverrides.find (candidate.getFullPathName());
            auto project = overlay != options.sourceOverrides.end()
                             ? YdspProject::parse (overlay->second, candidate, diagnostics)
                             : YdspProject::load (candidate, diagnostics);
            if (project.wasOk())
                for (const auto& path : project.getReference().getSources())
                    if (directory.getChildFile (path) == source)
                    {
                        if (sources != nullptr)
                            for (const auto& entry : project.getReference().getSources())
                                sources->add (directory.getChildFile (entry).getFullPathName());
                        return candidate;
                    }
        }
        const auto parent = directory.getParentDirectory();
        if (parent == directory)
            return {};
        directory = parent;
    }
}

static int utf16Column (const StringArray& lines, int line, int column)
{
    if (! isPositiveAndBelow (line, lines.size()))
        return column;
    int units = 0;
    for (const auto character : lines[line].substring (0, column))
        units += character > 0xffff ? 2 : 1;
    return units;
}

static String symbolLocation (const String& uri, const StringArray& lines, const YdspLocation& location)
{
    const int line = location.startLine - 1;
    const int start = utf16Column (lines, line, location.startColumn - 1);
    const int end = utf16Column (lines, line, location.endColumn - 1);
    return "{\"uri\":" + quoted (uri)
         + ",\"range\":{\"start\":{\"line\":" + String (line) + ",\"character\":" + String (start)
         + "},\"end\":{\"line\":" + String (line) + ",\"character\":" + String (end) + "}}}";
}

static bool tokenBefore (const YdspToken& token, const YdspLocation& location)
{
    return token.range.startLine < location.startLine
        || (token.range.startLine == location.startLine && token.range.startColumn < location.startColumn);
}

static bool sameStart (const YdspLocation& a, const YdspLocation& b)
{
    return a.startLine == b.startLine && a.startColumn == b.startColumn;
}

using Functions = std::vector<YdspFuncDecl>;

static void visitSymbols (const YdspProgram& program, const std::vector<YdspToken>& tokens, const auto& add)
{
    for (const auto& constant : program.constants)
        add (constant.name, constant.location, 14);
    for (const auto& decl : program.enums)
    {
        add (decl.name, decl.location, 10);
        for (const auto& member : decl.members)
            add (member.name, member.location, 22, decl.name);
    }
    const auto addFunctions = [&] (const auto& functions, int kind, const String& container)
    {
        // Specializations of one declaration share its source range.
        const YdspLocation* previous = nullptr;
        for (const auto& function : functions)
        {
            const auto& location = function.location;
            if (previous == nullptr || ! sameStart (*previous, location))
                add (function.name, location, kind, container, &functions);
            previous = &location;
        }
    };
    const auto addEndpoints = [&] (const auto& declaration)
    {
        // A comma-separated endpoint list shares its input/output range.
        auto token = tokens.begin();
        for (const auto& port : declaration.endpoints)
        {
            token = std::lower_bound (token, tokens.end(), port.location, tokenBefore);
            for (; token != tokens.end() && ! token->is (YdspTokenType::semi); ++token)
            {
                if (token->is (YdspTokenType::identifier) && token->text == port.name)
                {
                    add (port.name, token->range, 7, declaration.name);
                    ++token;
                    break;
                }
            }
        }
    };
    addFunctions (program.functions, 12, {});
    for (const auto& processor : program.processors)
    {
        add (processor.name, processor.location, 5);
        addEndpoints (processor);
        for (const auto& type : processor.structs)
            add (type.name, type.location, 23, processor.name);
        for (const auto& state : processor.states)
            add (state.name, state.location, 8, processor.name);
        addFunctions (processor.functions, 6, processor.name);
    }
    for (const auto& graph : program.graphs)
    {
        add (graph.name, graph.location, 2);
        addEndpoints (graph);
        for (const auto& node : graph.nodes)
            add (node.instanceName, node.location, 13, graph.name);
    }
}

static String documentSymbols (const String& uri, const String& source)
{
    YdspDiagnostics diagnostics;
    YdspLexer lexer (source, diagnostics);
    const auto tokens = lexer.tokenize();
    YdspParser parser (tokens, diagnostics);
    const auto program = parser.parseProgram();
    if (program == nullptr)
        return "[]";

    const auto lines = StringArray::fromLines (source);
    StringArray symbols;
    visitSymbols (*program, tokens, [&] (const String& name, const YdspLocation& location, int kind, const String& container = {}, const Functions* = nullptr)
    {
        if (name.isNotEmpty() && location.startLine > 0 && location.startColumn > 0)
            symbols.add ("{\"name\":" + quoted (name) + ",\"kind\":" + String (kind)
                         + ",\"containerName\":" + quoted (container) + ",\"location\":" + symbolLocation (uri, lines, location) + "}");
    });
    return "[" + symbols.joinIntoString (",") + "]";
}

static const YdspLocation* findLocal (const std::vector<YdspToken>& tokens, size_t cursor, const String& name, String& scope)
{
    using Token = YdspTokenType;
    // Parameter and statement names have no individual AST range. Only inspect
    // enclosing blocks and their headers, skipping closed siblings.
    int closed = 0;
    bool skipHeader = false, header = false;
    for (size_t i = cursor; i > 0; --i)
    {
        const auto& token = tokens[i];
        if (token.is (Token::rBrace))
            ++closed;
        if (closed > 0)
        {
            if (token.is (Token::lBrace) && --closed == 0)
                skipHeader = true;
            continue;
        }
        if (token.is (Token::lBrace) || token.is (Token::semi))
        {
            skipHeader = false;
            header = token.is (Token::lBrace);
            continue;
        }
        if (skipHeader)
            continue;

        const auto& previous = tokens[i - 1];
        if (previous.is (Token::kwProcessor) || previous.is (Token::kwGraph))
        {
            scope = token.text;
            break;
        }
        if (previous.is (Token::kwFunc) || token.is (Token::kwProcess) || token.is (Token::kwInit))
            header = false;
        if (! token.is (Token::identifier) || token.text != name)
            continue;
        const auto& next = tokens[i + 1];
        // let (a, b) = ...
        auto group = i - 1;
        while (group > 1 && tokens[group].is (Token::comma))
            group -= 2;
        const bool destructured = group > 0 && tokens[group].is (Token::lParen) && tokens[group - 1].is (Token::kwLet);
        // `cancel gate;` and `after hold;` only use the name, and the type of `float<4> v` ends in '>'.
        const bool typed = (previous.is (Token::identifier) && previous.text != "cancel" && previous.text != "after")
                        || (i > 3 && previous.is (Token::greater) && tokens[i - 3].is (Token::less));
        if (previous.is (Token::kwLet) || destructured || ((header || i == cursor) && previous.is (Token::kwFor))
            || ((header || i == cursor) && next.is (Token::colon) && (previous.is (Token::lParen) || previous.is (Token::comma)))
            || (typed && (next.is (Token::assign) || next.is (Token::semi))))
            return &token.range;
    }
    return nullptr;
}

struct NavigationDocument
{
    NavigationDocument (const File& sourceFile, const String& address, const YdspCompileOptions& options)
        : file (sourceFile), uri (address)
    {
        const auto source = file == File() ? YdspCompiler::getStandardLibrarySource (address) : sourceText (file, options);
        lines = StringArray::fromLines (source);
        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        tokens = lexer.tokenize();
        YdspParser parser (tokens, diagnostics);
        program = parser.parseProgram();
        if (program == nullptr)
            return;

        // Imports point to the first module segment, not the name bound in this file.
        auto token = tokens.begin();
        for (auto& module : program->imports)
        {
            while (token != tokens.end() && ! token->is (YdspTokenType::kwImport))
                ++token;
            for (; token != tokens.end() && ! token->is (YdspTokenType::semi); ++token)
                if (token->is (YdspTokenType::identifier))
                    module.location = token->range;
        }
    }

    const StringArray& sources (const YdspCompileOptions& options)
    {
        if (! projectSources)
            projectForSource (file, options, &projectSources.emplace());
        return *projectSources;
    }

    File file;
    String uri;
    StringArray lines;
    std::vector<YdspToken> tokens;
    std::unique_ptr<YdspProgram> program;
    std::optional<StringArray> projectSources;
};

struct Definition
{
    bool matches (const NavigationDocument& candidate, const YdspLocation& location) const
    {
        return document == &candidate && std::any_of (ranges.begin(), ranges.end(), [&] (const auto* range) { return sameStart (*range, location); });
    }

    bool intersects (const Definition& other) const
    {
        return std::any_of (other.ranges.begin(), other.ranges.end(), [&] (const auto* range) { return matches (*other.document, *range); });
    }

    const NavigationDocument* document = nullptr;
    std::vector<const YdspLocation*> ranges;
    int kind = 0;
    const Functions* functions = nullptr;
};

static String scalarArgumentType (const NavigationDocument& origin, size_t first, size_t end)
{
    using Token = YdspTokenType;
    const auto& tokens = origin.tokens;
    const auto canonical = [] (const String& type) { return type == "float" || type == "int" ? type + "32" : type; };
    if (tokens[first].is (Token::minus))
        ++first;
    const auto& token = tokens[first];
    if (end == first + 4 && token.is (Token::identifier) && tokens[first + 1].is (Token::lParen) && tokens[end - 1].is (Token::rParen))
        return canonical (token.text);
    if (end != first + 1)
        return {};
    if (token.is (Token::floatLiteral))
        return "float32";
    if (token.is (Token::intLiteral) && token.text.containsOnly ("0123456789"))
        return token.text.getDoubleValue() <= std::numeric_limits<int32>::max() ? "int32" : "int64";
    if (token.is (Token::kwTrue) || token.is (Token::kwFalse))
        return "bool";

    if (! token.is (Token::identifier))
        return {};
    String scope;
    if (const auto* local = findLocal (tokens, first, token.text, scope))
    {
        const auto name = std::lower_bound (tokens.begin(), tokens.end(), *local, tokenBefore);
        if (name != tokens.begin() && (name - 1)->is (Token::identifier))
            return canonical ((name - 1)->text);
        if (tokens.end() - name > 3 && name[1].is (Token::colon) && (name[3].is (Token::comma) || name[3].is (Token::rParen)))
            return canonical (name[2].text);
        return {};
    }
    for (const auto& processor : origin.program->processors)
        if (processor.name == scope)
            for (const auto& port : processor.endpoints)
                if (port.name == token.text && port.kind != YdspEndpointKind::inputEvent && port.kind != YdspEndpointKind::outputEvent)
                    return toString (port.type);
    return {};
}

static void selectOverloads (Definition& target, const NavigationDocument& origin, size_t index)
{
    using Token = YdspTokenType;
    const auto& tokens = origin.tokens;
    const auto& cursor = tokens[index];
    if (target.matches (origin, cursor.range))
    {
        target.ranges = { &cursor.range };
        return;
    }
    if (! tokens[index + 1].is (Token::lParen))
        return;

    // In incomplete code, narrow only by a complete argument list and unambiguous exact types.
    std::vector<String> types;
    int depth = 0;
    auto first = index + 2;
    for (size_t i = first; i < tokens.size(); ++i)
    {
        const auto& token = tokens[i];
        if (token.is (Token::semi) || token.is (Token::lBrace) || token.is (Token::rBrace) || token.is (Token::endOfFile))
            return;
        if (depth == 0 && (token.is (Token::comma) || token.is (Token::rParen)))
        {
            if (first != i)
                types.push_back (scalarArgumentType (origin, first, i));
            else if (token.is (Token::comma) || ! types.empty())
                return;
            if (token.is (Token::rParen))
                break;
            first = i + 1;
        }
        else if (token.is (Token::lParen) || token.is (Token::lBracket))
            ++depth;
        else if (token.is (Token::rParen) || token.is (Token::rBracket))
            --depth;
    }

    std::vector<const YdspLocation*> arity, exact;
    for (const auto& function : *target.functions)
    {
        if (function.name != cursor.text || function.params.size() != types.size())
            continue;
        const auto& location = function.location;
        const auto add = [&] (auto& matches)
        {
            if (matches.empty() || ! sameStart (*matches.back(), location))
                matches.push_back (&location);
        };
        add (arity);
        if (function.paramWidths.empty() && function.viewParams.empty() && function.paramStructs.empty()
            && std::equal (types.begin(), types.end(), function.params.begin(), [] (const String& type, const auto& param) { return type == toString (param.second); }))
            add (exact);
    }
    if (! arity.empty())
        target.ranges = std::move (exact.empty() ? arity : exact);
}

static String importName (const YdspImportDecl& module)
{
    return module.alias.isEmpty() ? module.path.fromLastOccurrenceOf (".", false, false) : module.alias;
}

static const NavigationDocument* importedDocument (NavigationDocument& origin, const NavigationDocument& document, const String& name, const YdspCompileOptions& options, const auto& getDocument)
{
    String path;
    for (const auto& module : document.program->imports)
    {
        if (importName (module) != name)
            continue;
        if (path.isNotEmpty() && path != module.path)
            return nullptr;
        path = module.path;
    }
    if (path.startsWith ("std."))
        return &getDocument (File(), path);
    if (path.isEmpty() || document.file == File())
        return nullptr;
    const auto target = document.file.getSiblingFile (path.replaceCharacter ('.', '/') + ".ydsp");
    const auto& projectSources = origin.sources (options);
    return projectSources.isEmpty() || projectSources.contains (target.getFullPathName()) ? &getDocument (target) : nullptr;
}

static Definition resolveDefinition (File file, size_t index, const YdspCompileOptions& options, const auto& getDocument)
{
    using Token = YdspTokenType;
    auto& origin = getDocument (file);
    StringArray path;
    std::unordered_set<const NavigationDocument*> visited;
    const auto* current = &origin;
    while (current != nullptr && visited.insert (current).second)
    {
        const auto& document = *current;
        const auto& tokens = document.tokens;
        const auto& program = document.program;
        if (program == nullptr)
            return {};

        String scope;
        if (path.isEmpty())
        {
            const auto cursor = tokens.begin() + static_cast<std::ptrdiff_t> (index);
            auto first = cursor;
            while (first - tokens.begin() >= 2 && (first - 1)->is (Token::dot))
                first -= 2;
            if (first != tokens.begin() && (first - 1)->is (Token::kwImport))
            {
                if ((cursor + 1)->is (Token::dot) || (cursor + 1)->text == "as")
                    return {};
                first = cursor;
            }
            for (auto part = first; part <= cursor; ++part)
                if (! part->is (Token::dot))
                    path.add (part->text);

            if (const auto* local = findLocal (tokens, index, path.size() == 1 ? path[0] : String(), scope))
                return { &document, { local } };

            for (const auto& graph : program->graphs)
                if (graph.name == scope && path.size() == 2)
                    for (const auto& node : graph.nodes)
                        if (node.instanceName == path[0])
                            path = StringArray::fromTokens (node.processorName + "." + path[1], ".", "");
        }

        const auto& name = path[path.size() - 1];
        Definition found;
        if (path.size() <= 2)
            visitSymbols (*program, tokens, [&] (const String& symbol, const YdspLocation& range, int kind, const String& container = {}, const Functions* functions = nullptr)
            {
                if (name == symbol && (path.size() == 2 ? container == path[0] : container.isEmpty() || container == scope))
                {
                    // A processor-local helper hides the entire top-level overload set.
                    if (functions == nullptr || functions != found.functions)
                        found = { &document, {}, kind, functions };
                    found.ranges.push_back (&range);
                }
            });
        if (found.document != nullptr)
            return found;

        if (path.size() == 1)
        {
            for (const auto& module : program->imports)
                if (importName (module) == path[0])
                    return { &document, { &module.location } };
            return {};
        }
        current = importedDocument (origin, document, path[0], options, getDocument);
        path.remove (0);
    }
    return {};
}

static String functionSignatures (const Definition& target, const String& name, int argument)
{
    using Token = YdspTokenType;
    const auto& document = *target.document;

    // Read each source declaration once, not the parser's generic specializations.
    StringArray signatures;
    int active = -1;
    auto token = document.tokens.begin();
    for (const auto& function : *target.functions)
    {
        if (function.name != name)
            continue;
        const auto& location = function.location;
        token = std::lower_bound (token, document.tokens.end(), location, tokenBefore);
        if (token == document.tokens.end() || ! sameStart (token->range, location))
            continue;

        String label, parameter;
        StringArray parameters;
        enum class Part { name, params, result };
        auto part = Part::name;
        for (; token != document.tokens.end() && ! token->is (Token::lBrace); ++token)
        {
            if (part == Part::params && (token->is (Token::comma) || token->is (Token::rParen)))
            {
                if (parameter.isNotEmpty())
                    parameters.add ("{\"label\":" + quoted (parameter) + "}");
                label += parameter + (token->is (Token::comma) ? ", " : ")");
                parameter.clear();
                if (token->is (Token::rParen))
                    part = Part::result;
            }
            else if (part == Part::params)
                parameter += token->is (Token::colon) ? String (": ") : token->text;
            else if (part == Part::name && token->is (Token::lParen))
            {
                label += " (";
                part = Part::params;
            }
            else if (token->is (Token::colon))
                label += " : ";
            else if (token->is (Token::comma))
                label += ", ";
            else
                label += token->text;
        }
        if (token == document.tokens.end() || part != Part::result)
            continue;
        if (active < 0 && argument < parameters.size())
            active = signatures.size();
        signatures.add ("{\"label\":" + quoted (label) + ",\"parameters\":[" + parameters.joinIntoString (",") + "]}");
    }
    if (signatures.isEmpty())
        return "null";
    return "{\"signatures\":[" + signatures.joinIntoString (",") + "],\"activeSignature\":" + String (jmax (0, active))
         + ",\"activeParameter\":" + String (argument) + "}";
}

struct TransformHelp
{
    String name, input, output, description;

    String label() const { return name + " (" + input + ", " + output + ")"; }

    String documentation() const
    {
        return description + " Use whole float32 state arrays in process or process block. N must be a power of two from 64 to 65536.";
    }
};

static const TransformHelp transforms[] {
    { "fft", "frame: float32[N]", "bins: float32[2N]", "Writes all N complex bins as interleaved real and imaginary values, without scaling." },
    { "ifft", "bins: float32[2N]", "frame: float32[N]", "Reads interleaved bins 0 through N/2 and writes real samples scaled by 1/N." }
};

static bool atStatement (const std::vector<YdspToken>& tokens, size_t index)
{
    using Token = YdspTokenType;
    if (index == 0)
        return false;
    const auto& previous = tokens[index - 1];
    if (index >= 2 && tokens[index - 2].is (Token::range))
        return previous.is (Token::intLiteral) || previous.is (Token::identifier);

    return previous.is (Token::lBrace) || previous.is (Token::rBrace) || previous.is (Token::semi)
        || previous.is (Token::rParen) || previous.is (Token::kwElse);
}

static const TransformHelp* transformCall (const std::vector<YdspToken>& tokens, size_t index)
{
    if (index + 1 < tokens.size() && tokens[index + 1].is (YdspTokenType::lParen) && atStatement (tokens, index))
        for (const auto& transform : transforms)
            if (tokens[index].text == transform.name)
                return &transform;
    return nullptr;
}

static int sourceColumn (const String& text, int character)
{
    int column = 1, units = 0;
    for (const auto ch : text)
    {
        if (units >= character)
            break;
        units += ch > 0xffff ? 2 : 1;
        ++column;
    }
    return units == character ? column : 0;
}

static String completions (NavigationDocument& origin, int line, int column, const YdspCompileOptions& options, const auto& getDocument)
{
    using Token = YdspTokenType;
    // A marker makes even an empty prefix an identifier, except inside comments and strings.
    auto lines = origin.lines;
    lines.set (line, lines[line].substring (0, column - 1) + "x");
    const auto text = lines.joinIntoString ("\n", 0, line + 1);
    YdspDiagnostics diagnostics;
    YdspLexer lexer (text, diagnostics);
    const auto tokens = lexer.tokenize();
    if (tokens.size() < 2)
        return "[]";
    const auto index = tokens.size() - 2;
    const auto& cursor = tokens[index];
    if (! cursor.is (Token::identifier) || cursor.range.endLine != line + 1 || cursor.range.endColumn != column + 1)
        return "[]";

    int depth = 0, processDepth = 0;
    for (size_t i = 0; i < index; ++i)
    {
        const auto& token = tokens[i];
        if (token.is (Token::lBrace))
        {
            ++depth;
            if ((i >= 1 && tokens[i - 1].is (Token::kwProcess))
                || (i >= 2 && tokens[i - 2].is (Token::kwProcess) && tokens[i - 1].is (Token::kwBlock)))
                processDepth = depth;
        }
        else if (token.is (Token::rBrace) && --depth < processDepth)
            processDepth = 0;
    }
    String scope;
    findLocal (tokens, index, {}, scope);
    if (depth <= (scope.isEmpty() ? 0 : 1) || origin.program == nullptr)
        return "[]";

    const auto prefix = cursor.text.dropLastCharacters (1);
    StringArray items;
    std::unordered_set<String> names;
    const auto addFunctions = [&] (const auto& functions)
    {
        for (const auto& function : functions)
            if (function.name.isNotEmpty() && function.name.startsWith (prefix) && names.insert (function.name).second)
                items.add ("{\"label\":" + quoted (function.name) + ",\"kind\":3}");
    };
    if (index > 0 && tokens[index - 1].is (Token::dot))
    {
        auto first = index;
        while (first >= 2 && tokens[first - 1].is (Token::dot) && tokens[first - 2].is (Token::identifier))
            first -= 2;
        if (first > 0 && tokens[first - 1].is (Token::dot))
            return "[]";

        const auto* document = &origin;
        for (auto i = first; i < index; i += 2)
        {
            document = importedDocument (origin, *document, tokens[i].text, options, getDocument);
            if (document == nullptr || document->program == nullptr)
                return "[]";
        }
        addFunctions (document->program->functions);
    }
    else
    {
        if (processDepth != 0 && atStatement (tokens, index))
            for (const auto& transform : transforms)
                if (transform.name.startsWith (prefix))
                    items.add ("{\"label\":" + quoted (transform.name) + ",\"kind\":3,\"detail\":" + quoted (transform.label())
                               + ",\"documentation\":" + quoted (transform.documentation()) + "}");
        addFunctions (origin.program->functions);
        for (const auto& processor : origin.program->processors)
            if (processor.name == scope)
                addFunctions (processor.functions);
    }
    return "[" + items.joinIntoString (",") + "]";
}

static String signatureHelp (const NavigationDocument& origin, int line, int column, const YdspCompileOptions& options, const auto& getDocument)
{
    using Token = YdspTokenType;
    struct Frame
    {
        size_t open;
        int argument = 0;
    };

    const auto& tokens = origin.tokens;
    std::vector<Frame> stack;
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        const auto& token = tokens[i];
        if (token.range.startLine > line || (token.range.startLine == line && token.range.startColumn >= column))
            break;
        if (token.is (Token::lParen) || token.is (Token::lBracket))
            stack.push_back ({ i });
        else if (token.is (Token::semi) || token.is (Token::lBrace) || token.is (Token::rBrace))
            stack.clear();
        else if (! stack.empty())
        {
            if (token.is (Token::rParen) || token.is (Token::rBracket))
                stack.pop_back();
            else if (token.is (Token::comma))
                ++stack.back().argument;
        }
    }

    while (! stack.empty())
    {
        const auto [open, argument] = stack.back();
        stack.pop_back();
        if (open == 0 || ! tokens[open].is (Token::lParen) || ! tokens[open - 1].is (Token::identifier))
            continue;
        if (open >= 2 && tokens[open - 2].is (Token::kwFunc))
            return "null";
        if (const auto* transform = transformCall (tokens, open - 1))
            return "{\"signatures\":[{\"label\":" + quoted (transform->label()) + ",\"documentation\":" + quoted (transform->documentation())
                 + ",\"parameters\":[{\"label\":" + quoted (transform->input) + "},{\"label\":" + quoted (transform->output)
                 + "}]}],\"activeSignature\":0,\"activeParameter\":" + String (argument) + "}";

        const auto target = resolveDefinition (origin.file, open - 1, options, getDocument);
        return target.functions != nullptr ? functionSignatures (target, tokens[open - 1].text, argument) : "null";
    }
    return "null";
}

static constexpr auto semanticTokenLegend = R"({"tokenTypes":["keyword","type","class","struct","enum","enumMember","namespace","function","parameter","property","variable","string","number","operator"],"tokenModifiers":["declaration","readonly","defaultLibrary"]})";

static String semanticTokens (const NavigationDocument& document, const YdspCompileOptions& options, const auto& getDocument)
{
    using Token = YdspTokenType;
    // Indices and bits follow semanticTokenLegend.
    enum Kind { keyword, type, className, structure, enumeration, member, module, function, parameter, property, variable, stringLiteral, number, operation };
    enum Modifier { declaration = 1, readOnly = 2, library = 4 };
    struct Style
    {
        Kind kind;
        int modifiers = 0;
    };
    const auto symbolStyle = [] (int kind) -> Style
    {
        switch (kind)
        {
            case 2:
            case 5: return { className };
            case 6:
            case 12: return { function };
            case 7:
            case 8: return { property };
            case 10: return { enumeration };
            case 14: return { variable, readOnly };
            case 22: return { member };
            case 23: return { structure };
            default: return { variable };
        }
    };

    const auto& tokens = document.tokens;
    using Names = std::unordered_map<String, Style>;
    std::unordered_map<String, Names> symbols;
    std::unordered_map<const YdspToken*, Style> declarations;
    if (document.program != nullptr)
    {
        visitSymbols (*document.program, tokens, [&] (const String& name, const YdspLocation& range, int kind, const String& container = {}, const Functions* = nullptr)
        {
            const auto token = std::lower_bound (tokens.begin(), tokens.end(), range, tokenBefore);
            if (token != tokens.end() && token->text == name)
                declarations[&*token] = symbols[container][name] = symbolStyle (kind);
        });
        for (const auto& imported : document.program->imports)
        {
            const auto token = std::lower_bound (tokens.begin(), tokens.end(), imported.location, tokenBefore);
            if (token != tokens.end())
                declarations[&*token] = symbols[String()][token->text] = { module };
        }
    }

    static const std::unordered_set<String> types { "bool", "float", "float32", "float64", "int", "int32", "int64" };
    static const std::unordered_set<String> constants {
        "pi", "e", "sampleRate", "samplePeriod", "sampleFrames", "sampleChannels", "sampleSourceRate", "blockSize", "voiceIndex", "sampleCount",
        "hostTempo", "hostPlaying", "hostRecording", "hostLooping", "hostLoopStart", "hostLoopEnd", "hostPpq", "hostBarStart", "hostBarCount",
        "hostTimeInSamples", "hostNumerator", "hostDenominator", "hostHasPosition", "hostHasLoopPoints", "hostHasTempo", "hostHasPpq",
        "hostHasBarStart", "hostHasBarCount", "hostHasTimeSignature", "hostHasTimeInSamples"
    };
    String container;
    std::vector<Names> scopes (1);
    Names header;
    const auto classify = [&] (size_t i) -> std::optional<Style>
    {
        const auto& token = tokens[i];
        const auto& name = token.text;
        const auto previous = i == 0 ? Token::endOfFile : tokens[i - 1].type;
        const auto next = tokens[i + 1].type;
        if (token.is (Token::lBrace))
        {
            scopes.push_back (std::move (header));
            header.clear();
        }
        if (token.is (Token::rBrace) && scopes.size() > 1)
        {
            scopes.pop_back();
            if (scopes.size() == 1)
                container.clear();
        }
        if (const auto found = declarations.find (&token); found != declarations.end())
        {
            const auto style = found->second;
            if (style.kind == className)
                container = name;
            return Style { style.kind, style.modifiers | declaration };
        }
        if (token.is (Token::stringLiteral))
            return Style { stringLiteral };
        if (token.is (Token::intLiteral) || token.is (Token::floatLiteral))
            return Style { number };
        if (token.type >= Token::assign || (token.type >= Token::tilde && token.type <= Token::range)
            || token.is (Token::question) || token.is (Token::at))
            return Style { operation };
        if (previous == Token::dot && (token.is (Token::identifier) || isKeywordToken (token.type)))
        {
            const auto target = resolveDefinition (document.file, i, options, getDocument);
            return target.kind != 0 ? symbolStyle (target.kind) : Style { next == Token::lParen ? function : property };
        }
        if (isKeywordToken (token.type))
            return Style { keyword };
        if (! token.is (Token::identifier))
            return {};
        if (name == "as" || name == "enum" || name == "static" || (name == "in" && i >= 2 && tokens[i - 2].is (Token::kwFor)))
            return Style { keyword };
        if (previous == Token::less && i >= 3 && tokens[i - 3].is (Token::kwFunc))
        {
            header[name] = { type };
            return Style { type, declaration };
        }
        if (header.contains (name))
            return header.at (name);
        if (types.contains (name))
            return Style { type, library };
        if ((previous == Token::lParen || previous == Token::comma) && next == Token::colon)
        {
            header[name] = { parameter };
            return Style { parameter, declaration };
        }
        if (previous == Token::kwFor || previous == Token::kwLet || (previous == Token::identifier && types.contains (tokens[i - 1].text)))
        {
            (previous == Token::kwFor ? header : scopes.back())[name] = { variable };
            return Style { variable, declaration };
        }
        for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope)
            if (const auto found = scope->find (name); found != scope->end())
                return found->second;
        for (const auto& scope : { container, String() })
            if (const auto found = symbols[scope].find (name); found != symbols[scope].end())
                return found->second;
        if (next == Token::lParen)
            return Style { function, isIntrinsicName (name) || name == "size" ? library : 0 };
        if (constants.contains (name))
            return Style { variable, library | readOnly };
        return Style { variable };
    };

    String data;
    int lastLine = 0, lastStart = 0, column = 1, units = 0;
    auto cursor = document.lines[0].getCharPointer();
    // Token ranges are ordered. Scan each line once, even for long generated expressions.
    const auto advanceTo = [&] (int target)
    {
        while (column < target && ! cursor.isEmpty())
        {
            units += cursor.getAndAdvance() > 0xffff ? 2 : 1;
            ++column;
        }
        return units;
    };
    for (size_t i = 0; i + 1 < tokens.size(); ++i)
    {
        const auto style = classify (i);
        const auto& range = tokens[i].range;
        if (! style || range.startLine != range.endLine)
            continue;
        const auto line = range.startLine - 1;
        if (line != lastLine)
        {
            cursor = document.lines[line].getCharPointer();
            column = 1;
            units = 0;
        }
        const auto start = advanceTo (range.startColumn);
        const auto length = advanceTo (range.endColumn) - start;
        if (length <= 0)
            continue;
        if (data.isNotEmpty())
            data << ',';
        data << (line - lastLine) << ',' << (line == lastLine ? start - lastStart : start) << ','
             << length << ',' << static_cast<int> (style->kind) << ',' << style->modifiers;
        lastLine = line;
        lastStart = start;
    }
    return "{\"data\":[" + data + "]}";
}

static String navigate (const File& file, const String& uri, const var& params, const YdspCompileOptions& options, const String& method)
{
    // One parse per file per request keeps declaration ranges stable across lookups.
    std::unordered_map<String, NavigationDocument> documents;
    const auto getDocument = [&] (const File& target, const String& module = {}) -> NavigationDocument&
    {
        if (module.isNotEmpty())
            return documents.try_emplace (module, target, module, options).first->second;
        return documents.try_emplace (target.getFullPathName(), target, target == file ? uri : URL (target).toString (false), options).first->second;
    };
    const auto& position = params["position"];
    const int line = position["line"];
    const int character = position["character"];
    auto& origin = getDocument (file);
    if (method == "textDocument/semanticTokens/full")
        return semanticTokens (origin, options, getDocument);
    const bool references = method == "textDocument/references";
    const String empty = references || method == "textDocument/completion" ? "[]" : "null";
    if (! isPositiveAndBelow (line, origin.lines.size()) || character < 0)
        return empty;
    const auto column = sourceColumn (origin.lines[line], character);
    if (column == 0)
        return empty;
    if (method == "textDocument/completion")
        return completions (origin, line, column, options, getDocument);
    if (method == "textDocument/signatureHelp")
        return signatureHelp (origin, line + 1, column, options, getDocument);

    const auto cursor = std::find_if (origin.tokens.begin(), origin.tokens.end(), [&] (const auto& token)
    {
        return token.range.startLine == line + 1 && token.range.startColumn <= column && column < token.range.endColumn
            && (token.is (YdspTokenType::identifier) || isKeywordToken (token.type));
    });
    if (cursor == origin.tokens.end())
        return empty;

    const auto index = static_cast<size_t> (cursor - origin.tokens.begin());
    if (method == "textDocument/hover")
    {
        if (const auto* transform = transformCall (origin.tokens, index))
            return "{\"contents\":{\"kind\":\"plaintext\",\"value\":" + quoted (transform->label() + "\n" + transform->documentation()) + "}}";
        return "null";
    }
    const auto resolve = [&] (const NavigationDocument& document, size_t i)
    {
        auto result = resolveDefinition (document.file, i, options, getDocument);
        if (result.ranges.size() > 1)
            selectOverloads (result, document, i);
        return result;
    };
    const auto target = resolve (origin, index);
    if (target.document == nullptr)
        return empty;
    StringArray locations;
    if (target.document->file != File() && (! references || static_cast<bool> (params["context"]["includeDeclaration"])))
        for (const auto* range : target.ranges)
            locations.add (symbolLocation (target.document->uri, target.document->lines, *range));
    if (! references)
        return locations.size() == 1 ? locations[0] : "[" + locations.joinIntoString (",") + "]";

    auto sources = origin.sources (options);
    sources.addIfNotAlreadyThere (file.getFullPathName());
    if (target.document->file != File())
        sources.addIfNotAlreadyThere (target.document->file.getFullPathName());
    for (const auto& [path, source] : options.sourceOverrides)
        if (File (path).hasFileExtension ("ydsp"))
            sources.addIfNotAlreadyThere (path);

    for (const auto& path : sources)
    {
        const File candidate (path);
        const auto& document = getDocument (candidate);
        for (size_t i = 0; i < document.tokens.size(); ++i)
        {
            const auto& token = document.tokens[i];
            if (token.text != cursor->text || (! token.is (YdspTokenType::identifier) && ! isKeywordToken (token.type)))
                continue;
            if (target.matches (document, token.range))
                continue;
            if (target.intersects (resolve (document, i)))
                locations.add (symbolLocation (document.uri, document.lines, token.range));
        }
    }
    return "[" + locations.joinIntoString (",") + "]";
}

int runYdspLspCommand()
{
#if YUP_WINDOWS
    // Text mode rewrites line endings, which breaks the length of each message.
    _setmode (_fileno (stdin), _O_BINARY);
    _setmode (_fileno (stdout), _O_BINARY);
#endif

    YdspCompileOptions options;
    std::unordered_set<String> published;
    const auto validate = [&]
    {
        std::unordered_map<String, String> items;
        std::unordered_set<String> roots;
        for (const auto& [path, source] : options.sourceOverrides)
        {
            const File file (path);
            const auto project = projectForSource (file, options);
            const auto root = project != File() ? project : file;
            if (! roots.insert (root.getFullPathName()).second)
                continue;
            YdspCompiler compiler;
            if (project != File())
                compiler.validateProject (project, options);
            else
                compiler.validate (source, options, path);
            const auto& diagnostics = compiler.getDiagnostics();
            for (int i = 0; i < diagnostics.getCount(); ++i)
            {
                const auto& item = diagnostics.getItem (i);
                if (item.severity == YdspSeverity::info)
                    continue;
                const auto location = item.sourceId.isNotEmpty() && File::isAbsolutePath (item.sourceId)
                                        ? File (item.sourceId) : root;
                auto& list = items[URL (location).toString (false)];
                if (list.isNotEmpty())
                    list += ',';
                const auto line = jmax (0, item.range.startLine - 1);
                const auto column = jmax (0, item.range.startColumn - 1);
                const auto endLine = jmax (line, item.range.endLine - 1);
                const auto endColumn = jmax (endLine == line ? column + 1 : 0, item.range.endColumn - 1);
                const auto lines = StringArray::fromLines (sourceText (location, options));
                list += "{\"range\":{\"start\":{\"line\":" + String (line) + ",\"character\":" + String (utf16Column (lines, line, column))
                      + "},\"end\":{\"line\":" + String (endLine) + ",\"character\":" + String (utf16Column (lines, endLine, endColumn))
                      + "}},\"severity\":" + String (item.severity == YdspSeverity::error ? 1 : 2)
                      + ",\"source\":\"ydsp\",\"message\":" + quoted (item.message) + "}";
            }
        }
        for (const auto& uri : published)
            items.try_emplace (uri, String());
        published.clear();
        for (const auto& [uri, list] : items)
        {
            sendLsp ("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":"
                     + quoted (uri) + ",\"diagnostics\":[" + list + "]}}");
            if (list.isNotEmpty())
                published.insert (uri);
        }
    };

    while (std::cin.good())
    {
        int length = 0;
        for (;;)
        {
            const auto header = readLine().trim();
            if (header.isEmpty())
                break;
            if (header.startsWithIgnoreCase ("Content-Length:"))
                length = header.substring (15).getIntValue();
        }
        if (length <= 0 || length > 16 * 1024 * 1024)
            return 0;
        MemoryBlock data (static_cast<size_t> (length), false);
        if (! std::cin.read (static_cast<char*> (data.getData()), length))
            return 0;
        var message;
        if (JSON::parse (String::fromUTF8 (static_cast<const char*> (data.getData()), length), message).failed())
            continue;
        const auto method = message["method"].toString();
        const auto id = JSON::toString (message["id"], true);
        const auto& params = message["params"];
        if (method == "initialize")
            sendLsp ("{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":{\"capabilities\":{\"documentSymbolProvider\":true,\"definitionProvider\":true,\"referencesProvider\":true,"
                     "\"completionProvider\":{\"triggerCharacters\":[\".\"]},\"hoverProvider\":true,\"semanticTokensProvider\":{\"full\":true,\"legend\":" + semanticTokenLegend + "},"
                     "\"signatureHelpProvider\":{\"triggerCharacters\":[\"(\",\",\"]},\"textDocumentSync\":{\"openClose\":true,\"change\":1,\"save\":true}}}}");
        else if (method == "textDocument/documentSymbol" || method == "textDocument/definition" || method == "textDocument/references"
                 || method == "textDocument/completion" || method == "textDocument/hover"
                 || method == "textDocument/signatureHelp" || method == "textDocument/semanticTokens/full")
        {
            const auto address = params["textDocument"]["uri"].toString();
            const URL uri (address);
            const bool symbols = method == "textDocument/documentSymbol";
            const bool references = method == "textDocument/references";
            String result = symbols || references ? "[]" : "null";
            if (uri.isLocalFile() && uri.getLocalFile().hasFileExtension ("ydsp"))
            {
                const auto file = uri.getLocalFile();
                result = symbols ? documentSymbols (address, sourceText (file, options))
                                 : navigate (file, address, params, options, method);
            }
            sendLsp ("{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":" + result + "}");
        }
        else if (method == "shutdown")
            sendLsp ("{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":null}");
        else if (method == "exit")
            return 0;
        else if (method == "textDocument/didOpen" || method == "textDocument/didChange" || method == "textDocument/didClose")
        {
            const auto& document = params["textDocument"];
            const URL uri (document["uri"].toString());
            if (! uri.isLocalFile())
                continue;
            const auto path = uri.getLocalFile().getFullPathName();
            if (method == "textDocument/didClose")
                options.sourceOverrides.erase (path);
            else if (method == "textDocument/didOpen")
                options.sourceOverrides[path] = document["text"].toString();
            else if (const auto* changes = params["contentChanges"].getArray(); changes != nullptr && ! changes->isEmpty())
                options.sourceOverrides[path] = changes->getLast()["text"].toString();
            validate();
        }
        else if (method == "textDocument/didSave" || method == "workspace/didChangeWatchedFiles")
            validate();
        else if (message.hasProperty ("id"))
            sendLsp ("{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"error\":{\"code\":-32601,\"message\":\"Method not found\"}}");
    }
    return 0;
}

