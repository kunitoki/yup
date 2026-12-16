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
            if (previous == nullptr || previous->startLine != location.startLine || previous->startColumn != location.startColumn)
                add (function.name, location, kind, container);
            previous = &location;
        }
    };
    const auto addEndpoints = [&] (const auto& declaration)
    {
        // A comma-separated endpoint list shares its input/output range.
        auto token = tokens.begin();
        for (const auto& port : declaration.endpoints)
        {
            token = std::lower_bound (token, tokens.end(), port.location, [] (const auto& item, const auto& location)
            {
                return item.range.startLine < location.startLine
                    || (item.range.startLine == location.startLine && item.range.startColumn < location.startColumn);
            });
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
    visitSymbols (*program, tokens, [&] (const String& name, const YdspLocation& location, int kind, const String& container = {})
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
        if (previous.is (Token::kwLet) || ((header || i == cursor) && previous.is (Token::kwFor))
            || ((header || i == cursor) && next.is (Token::colon) && (previous.is (Token::lParen) || previous.is (Token::comma)))
            || (previous.is (Token::identifier) && (next.is (Token::assign) || next.is (Token::semi))))
            return &token.range;
    }
    return nullptr;
}

struct NavigationDocument
{
    NavigationDocument (const File& sourceFile, const String& address, const YdspCompileOptions& options)
        : file (sourceFile), uri (address)
    {
        const auto source = sourceText (file, options);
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
        return document == &candidate && range->startLine == location.startLine && range->startColumn == location.startColumn;
    }

    const NavigationDocument* document = nullptr;
    const YdspLocation* range = nullptr;
};

static Definition resolveDefinition (File file, size_t index, const YdspCompileOptions& options, const auto& getDocument)
{
    using Token = YdspTokenType;
    auto& origin = getDocument (file);
    StringArray path;
    std::unordered_set<String> visited;
    while (visited.insert (file.getFullPathName()).second)
    {
        const auto& document = getDocument (file);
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
                return { &document, local };

            for (const auto& graph : program->graphs)
                if (graph.name == scope && path.size() == 2)
                    for (const auto& node : graph.nodes)
                        if (node.instanceName == path[0])
                            path = StringArray::fromTokens (node.processorName + "." + path[1], ".", "");
        }

        const auto& name = path[path.size() - 1];
        const YdspLocation* found = nullptr;
        if (path.size() <= 2)
            visitSymbols (*program, tokens, [&] (const String& symbol, const YdspLocation& range, int, const String& container = {})
            {
                if (name == symbol && (path.size() == 2 ? container == path[0] : container.isEmpty() || container == scope))
                    found = &range;
            });
        if (found != nullptr)
            return { &document, found };

        File target;
        for (const auto& module : program->imports)
        {
            const auto prefix = module.alias.isEmpty() ? module.path.fromLastOccurrenceOf (".", false, false) : module.alias;
            if (prefix != path[0])
                continue;
            if (path.size() == 1)
                return { &document, &module.location };
            const auto next = file.getSiblingFile (module.path.replaceCharacter ('.', '/') + ".ydsp");
            if (target != File() && target != next)
                return {};
            target = next;
        }
        if (target == File())
            return {};
        const auto& projectSources = origin.sources (options);
        if (! projectSources.isEmpty() && ! projectSources.contains (target.getFullPathName()))
            return {};
        path.remove (0);
        file = target;
    }
    return {};
}

static String navigate (const File& file, const String& uri, const var& params, const YdspCompileOptions& options, bool references)
{
    // One parse per file per request keeps declaration ranges stable across lookups.
    std::unordered_map<String, NavigationDocument> documents;
    const auto getDocument = [&] (const File& target) -> NavigationDocument&
    {
        return documents.try_emplace (target.getFullPathName(), target, target == file ? uri : URL (target).toString (false), options).first->second;
    };
    auto& origin = getDocument (file);
    const auto& position = params["position"];
    const int line = position["line"];
    const int character = position["character"];
    const String empty = references ? "[]" : "null";
    if (! isPositiveAndBelow (line, origin.lines.size()) || character < 0)
        return empty;
    int column = 1, units = 0;
    for (const auto ch : origin.lines[line])
    {
        if (units >= character)
            break;
        units += ch > 0xffff ? 2 : 1;
        ++column;
    }
    const auto cursor = std::find_if (origin.tokens.begin(), origin.tokens.end(), [&] (const auto& token)
    {
        return token.range.startLine == line + 1 && token.range.startColumn <= column && column < token.range.endColumn
            && (token.is (YdspTokenType::identifier) || isKeywordToken (token.type));
    });
    if (cursor == origin.tokens.end())
        return empty;

    const auto target = resolveDefinition (file, static_cast<size_t> (cursor - origin.tokens.begin()), options, getDocument);
    if (target.range == nullptr)
        return empty;
    const auto declaration = symbolLocation (target.document->uri, target.document->lines, *target.range);
    if (! references)
        return declaration;

    auto sources = origin.sources (options);
    sources.addIfNotAlreadyThere (file.getFullPathName());
    sources.addIfNotAlreadyThere (target.document->file.getFullPathName());
    for (const auto& [path, source] : options.sourceOverrides)
        if (File (path).hasFileExtension ("ydsp"))
            sources.addIfNotAlreadyThere (path);

    StringArray locations;
    if (static_cast<bool> (params["context"]["includeDeclaration"]))
        locations.add (declaration);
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
            const auto resolved = resolveDefinition (candidate, i, options, getDocument);
            if (resolved.range != nullptr && target.matches (*resolved.document, *resolved.range))
                locations.add (symbolLocation (document.uri, document.lines, token.range));
        }
    }
    return "[" + locations.joinIntoString (",") + "]";
}

int runYdspLspCommand()
{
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
                compiler.compileProject (project, options);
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
            sendLsp ("{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":{\"capabilities\":{\"documentSymbolProvider\":true,\"definitionProvider\":true,\"referencesProvider\":true,\"textDocumentSync\":{\"openClose\":true,\"change\":1,\"save\":true}}}}");
        else if (method == "textDocument/documentSymbol" || method == "textDocument/definition" || method == "textDocument/references")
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
                                 : navigate (file, address, params, options, references);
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

