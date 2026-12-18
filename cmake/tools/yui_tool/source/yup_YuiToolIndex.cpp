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


#include "yup_YuiToolIndex.h"

#include <algorithm>
#include <map>

using namespace yup;

namespace
{

constexpr size_t maximumSources = 64;

bool isNameStart (yup_wchar character)
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
}

bool isNameCharacter (yup_wchar character)
{
    return isNameStart (character) || (character >= '0' && character <= '9');
}

bool isSpace (yup_wchar character)
{
    return character == ' ' || character == '\t' || character == '\n' || character == '\r';
}

bool isQuote (yup_wchar character)
{
    return character == '"' || character == '\'';
}

// The value of a hexadecimal digit, or -1
int readHexDigit (yup_wchar character)
{
    if (character >= '0' && character <= '9')
        return static_cast<int> (character - '0');

    if (character >= 'a' && character <= 'f')
        return static_cast<int> (character - 'a') + 10;

    if (character >= 'A' && character <= 'F')
        return static_cast<int> (character - 'A') + 10;

    return -1;
}

String makeString (const std::vector<yup_wchar>& characters, int start, int end)
{
    start = jlimit (0, static_cast<int> (characters.size()), start);
    end = jlimit (start, static_cast<int> (characters.size()), end);

    return start < end ? String (CharPointer_UTF32 (characters.data() + start), static_cast<size_t> (end - start)) : String();
}

// What is written before a brace is a selector or a name, where `#add` is an id rather than a color
void markHeaders (const YuiToolBlock& block, std::vector<char>& isHeader)
{
    for (int position = block.start; position < block.open; ++position)
        isHeader[static_cast<size_t> (position)] = 1;

    for (const auto& held : block.blocks)
        markHeaders (*held, isHeader);
}

struct Word
{
    String name;
    int offset;
    yup_wchar before, after;
};

std::vector<Word> wordsIn (const YuiToolIndex& index, int start, int end)
{
    std::vector<Word> words;

    for (auto position = start; position < end;)
    {
        if (! isNameCharacter (index.getCodeAt (position)))
        {
            ++position;
            continue;
        }

        const auto from = position;

        while (position < end && isNameCharacter (index.getCodeAt (position)))
            ++position;

        if (! isNameStart (index.getCodeAt (from)))
            continue;

        auto before = from - 1;
        auto after = position;

        while (before >= start && isSpace (index.getCodeAt (before)))
            --before;

        while (after < end && isSpace (index.getCodeAt (after)))
            ++after;

        words.push_back ({ index.getCode (from, position), from, index.getCodeAt (before), index.getCodeAt (after) });
    }

    return words;
}

const YuiToolBlock* idScope (const YuiToolBlock* block)
{
    while (block->parent != nullptr && block->getKeyword() != "component" && block->getKeyword() != "repeat" && block->getKeyword() != "drawing")
        block = block->parent;

    return block;
}

} // namespace

//==============================================================================

bool YuiToolBlock::isElement() const
{
    auto characters = header.getCharPointer();

    if (! CharacterFunctions::isUpperCase (*characters))
        return false;

    while (isNameCharacter (*characters))
        ++characters;

    return characters.isEmpty();
}

String YuiToolBlock::getKeyword() const
{
    auto characters = header.getCharPointer();
    int length = 0;

    if (isNameStart (*characters))
    {
        while (isNameCharacter (*characters))
        {
            ++characters;
            ++length;
        }
    }

    return header.substring (0, length);
}

//==============================================================================

YuiToolIndex::YuiToolIndex (const String& textToRead)
{
    for (auto characters = textToRead.getCharPointer(); ! characters.isEmpty();)
        text.push_back (characters.getAndAdvance());

    code = text;
    lineStarts.push_back (0);

    for (int position = 0; position < getLength(); ++position)
        if (text[static_cast<size_t> (position)] == '\n')
            lineStarts.push_back (position + 1);

    blankCommentsAndStrings();
    readBlocks();
    readDeclarations();
    readSymbols (document);
}

bool YuiToolIndex::isInComment (int offset) const noexcept
{
    return std::any_of (comments.begin(), comments.end(), [offset] (auto range) { return range.contains (offset); });
}

void YuiToolIndex::blankCommentsAndStrings()
{
    const auto size = getLength();

    const auto at = [this, size] (int position)
    {
        return position < size ? text[static_cast<size_t> (position)] : yup_wchar (0);
    };

    // The lines are kept, so a place is the same in the text and in what is left of it
    const auto blank = [this] (int from, int to)
    {
        for (int position = from; position < to; ++position)
            if (code[static_cast<size_t> (position)] != '\n')
                code[static_cast<size_t> (position)] = ' ';
    };

    for (int position = 0; position < size;)
    {
        const auto character = at (position);
        const auto next = at (position + 1);

        if (character == '/' && next == '/')
        {
            auto stop = position;

            while (stop < size && at (stop) != '\n')
                ++stop;

            comments.emplace_back (position, stop + 1);
            blank (position, stop);
            position = stop;
        }
        else if (character == '/' && next == '*')
        {
            auto stop = position + 2;

            while (stop < size && ! (at (stop) == '*' && at (stop + 1) == '/'))
                ++stop;

            complete = complete && stop < size;
            comments.emplace_back (position, stop < size ? stop + 2 : size + 1);
            stop = jmin (size, stop + 2);
            blank (position, stop);
            position = stop;
        }
        else if (isQuote (character))
        {
            auto stop = position + 1;

            // A string ends with its line, so one being typed does not take the rest of the text
            while (stop < size && at (stop) != character && at (stop) != '\n')
                stop += at (stop) == '\\' ? 2 : 1;

            stop = jmin (size, stop);
            complete = complete && at (stop) == character;
            blank (position + 1, stop);
            position = at (stop) == character ? stop + 1 : stop;
        }
        else
        {
            ++position;
        }
    }
}

void YuiToolIndex::readBlocks()
{
    const auto size = getLength();
    std::vector<YuiToolBlock*> open { &document };
    int boundary = 0;

    document.end = size;
    document.isClosed = true;

    int parentheses = 0, brackets = 0;

    for (int position = 0; position <= size; ++position)
    {
        const auto character = getCodeAt (position);

        parentheses += (character == '(') - (character == ')');
        brackets += (character == '[') - (character == ']');
        complete = complete && parentheses >= 0 && brackets >= 0;

        if (position < size && character != '{' && character != '}' && character != ';')
            continue;

        // What is written since the last brace or semicolon, without the space around it
        auto from = boundary;
        auto to = position;

        while (from < to && isSpace (getCodeAt (from)))
            ++from;

        while (to > from && isSpace (getCodeAt (to - 1)))
            --to;

        if (character == '{')
        {
            auto block = std::make_unique<YuiToolBlock>();
            block->header = getCode (from, to);
            block->start = from;
            block->open = position;
            block->end = size;
            block->parent = open.back();

            auto* opened = block.get();
            open.back()->blocks.push_back (std::move (block));
            open.push_back (opened);
        }
        else
        {
            if (from < to)
            {
                complete = complete && character == ';';
                open.back()->statements.push_back ({ from, to, getCode (from, to) });
            }

            if (character == '}')
            {
                if (open.size() > 1)
                {
                    open.back()->end = position + 1;
                    open.back()->isClosed = true;
                    open.pop_back();
                }
                else
                {
                    complete = false;
                }
            }
        }

        boundary = position + 1;
    }

    complete = complete && open.size() == 1 && parentheses == 0 && brackets == 0;
}

void YuiToolIndex::readDeclarations()
{
    for (const auto& top : document.blocks)
    {
        addDeclaration (*top);

        // A style block declares drawings and palettes too
        if (top->header == "style")
        {
            for (const auto& nested : top->blocks)
                if (const auto keyword = nested->getKeyword(); keyword == "drawing" || keyword == "palette")
                    addDeclaration (*nested);
        }

        if (root == nullptr && top->isElement())
            root = top.get();
    }

    for (const auto& statement : document.statements)
    {
        if (! statement.text.startsWith ("import"))
            continue;

        // The path is between the quotes of the statement, which only the text as it is written still has
        auto start = statement.start;

        while (start < statement.end && ! isQuote (getCodeAt (start)))
            ++start;

        auto end = start + 1;

        while (end < statement.end && ! isQuote (getCodeAt (end)))
            ++end;

        if (end < statement.end)
            imports.push_back ({ getText (start + 1, end), start + 1, end });
    }
}

int YuiToolIndex::readName (int& position, int end, String& name) const
{
    while (position < end && isSpace (getCodeAt (position)))
        ++position;

    const auto start = position;

    if (position >= end || ! isNameStart (getCodeAt (position)))
        return -1;

    while (position < end && isNameCharacter (getCodeAt (position)))
        ++position;

    name = getCode (start, position);
    return start;
}

bool YuiToolIndex::readCharacter (int& position, int end, yup_wchar character) const
{
    while (position < end && isSpace (getCodeAt (position)))
        ++position;

    // With no character to read, tells whether nothing is left
    if (character == 0)
        return position >= end;

    if (position >= end || getCodeAt (position) != character)
        return false;

    ++position;
    return true;
}

void YuiToolIndex::addDeclaration (const YuiToolBlock& block)
{
    YuiToolDeclaration declaration;
    declaration.block = &block;

    if (block.header == "tokens")
    {
        declaration.kind = "tokens";
        declaration.name = "tokens";
        declaration.offset = block.start;
    }
    else
    {
        // `drawing Name`, `shader Name`, `palette Name` or `component Name : Base`, and nothing more
        auto position = block.start;

        if (readName (position, block.open, declaration.kind) < 0)
            return;

        if (declaration.kind != "drawing" && declaration.kind != "shader" && declaration.kind != "palette" && declaration.kind != "component")
            return;

        declaration.offset = readName (position, block.open, declaration.name);

        if (declaration.offset < 0)
            return;

        if (readCharacter (position, block.open, ':') && readName (position, block.open, declaration.base) < 0)
            return;

        if (! readCharacter (position, block.open, 0))
            return;
    }

    addMembers (declaration);
    declarations.push_back (std::move (declaration));
}

void YuiToolIndex::addMembers (YuiToolDeclaration& declaration) const
{
    const auto isPalette = declaration.kind == "palette";
    const auto isComponent = declaration.kind == "component";
    const auto declaresProperties = isComponent || declaration.kind == "drawing" || declaration.kind == "shader";

    for (const auto& statement : declaration.block->statements)
    {
        auto position = statement.start;
        YuiToolMember member;
        String first;

        member.offset = readName (position, statement.end, first);

        if (member.offset < 0)
            continue;

        if (isComponent && first == "signal")
        {
            member.offset = readName (position, statement.end, member.name);
            member.detail = "signal";
        }
        else if (declaresProperties || (declaration.kind == "tokens" && first == "property"))
        {
            // `property name: type = default`, or `property alias name: target`
            if (first != "property")
                continue;

            member.offset = readName (position, statement.end, member.name);

            if (auto after = position; member.name == "alias")
            {
                String aliased;

                if (const auto offset = readName (after, statement.end, aliased); offset >= 0)
                {
                    member.name = aliased;
                    member.offset = offset;
                    position = after;
                    if (readCharacter (position, statement.end, '<') && readCharacter (position, statement.end, '=') && readCharacter (position, statement.end, '>'))
                    {
                        member.detail = getCode (position, statement.end).trim();
                        declaration.members.push_back (member);
                        continue;
                    }
                }
            }

            if (member.offset < 0 || ! readCharacter (position, statement.end, ':'))
                continue;

            auto end = position;

            while (end < statement.end && getCodeAt (end) != '=')
                ++end;

            member.detail = getText (position, end).trim();
        }
        else
        {
            // The mode and the source colors of a palette are how it is made, not colors to name
            if (! readCharacter (position, statement.end, ':') || (isPalette && (first == "mode" || first == "colors")))
                continue;

            member.name = first;
            member.detail = getText (position, statement.end).trim();
        }

        if (member.offset >= 0)
            declaration.members.push_back (member);
    }
}

void YuiToolIndex::readSymbols (const YuiToolBlock& block)
{
    const auto header = wordsIn (*this, block.start, block.open);
    const auto keyword = block.getKeyword();

    if (block.parent != nullptr && block.parent->header == "style" && header.size() == 1 && header[0].before == '.')
        symbols.push_back ({ header[0].name, "class", {}, block.start, block.end, header[0].offset, &block, 0, getLength() });

    if (header.size() >= 2)
    {
        const auto& word = header[1];

        if (keyword == "repeat")
        {
            for (size_t i = 1; i < header.size() && header[i].name != "in"; ++i)
                symbols.push_back ({ header[i].name, "local", {}, block.start, block.end, header[i].offset, &block, block.open + 1, block.end });
        }
        else if (keyword == "machine" || keyword == "state" || keyword == "component" || keyword == "palette" || keyword == "drawing" || keyword == "shader"
                 || keyword == "pattern" || keyword == "marker" || block.header.startsWith ("@keyframes"))
        {
            const auto kind = header[0].name;
            const auto detail = kind == "component" && header.size() >= 3 ? header[2].name : String();
            symbols.push_back ({ word.name, kind, detail, block.start, block.end, word.offset, &block, block.parent->open + 1, block.parent->end });
        }
    }

    const auto addParameters = [&] (const std::vector<Word>& words, int start, int end, int body)
    {
        for (const auto& word : words)
        {
            if (word.offset >= body)
                break;

            if (word.before == '(' || word.before == ',')
                symbols.push_back ({ word.name, "parameter", {}, start, end, word.offset, &block, body, end });
        }
    };

    if (const auto arrow = block.header.indexOf ("=>"); arrow >= 0)
        addParameters (header, block.start, block.end, block.start + arrow + 2);

    for (const auto& statement : block.statements)
    {
        const auto words = wordsIn (*this, statement.start, statement.end);

        if (words.empty())
            continue;

        const auto& first = words.front().name;
        const auto add = [&] (size_t i, const String& kind, const String& detail, int scopeStart, int scopeEnd)
        {
            if (i < words.size())
                symbols.push_back ({ words[i].name, kind, detail, statement.start, statement.end, words[i].offset, &block, scopeStart, scopeEnd });
        };

        if (first == "function" && block.parent == nullptr)
        {
            add (1, "function", statement.text.upToFirstOccurrenceOf (":", false, false), 0, getLength());
            addParameters (words, statement.start, statement.end, statement.start + statement.text.indexOfChar (':') + 1);
        }
        else if (first == "id" && words.size() == 2 && words[0].after == ':' && keyword != "tokens" && keyword != "palette")
        {
            const auto* scope = idScope (&block);
            add (1, "id", keyword, scope->open + 1, scope->end);
        }
        else if (first == "let")
        {
            add (1, "local", {}, statement.end, block.end);
        }
        else if (first == "signal" && keyword == "component")
        {
            add (1, "signal", statement.text, block.open + 1, block.end);
        }
        else if (first == "property" && words.size() >= 2)
        {
            const auto alias = words[1].name == "alias" && words[1].after != ':';
            const auto detail = alias ? statement.text.fromFirstOccurrenceOf ("<=>", false, false).trim()
                                      : statement.text.fromFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf ("=", false, false).trim();
            add (alias ? 2 : 1, keyword == "tokens" ? "token" : alias ? "alias" : "property", detail, block.open + 1, block.end);
        }
        else if (words[0].after == ':' && (keyword == "tokens" || (keyword == "palette" && first != "mode" && first != "colors")))
        {
            add (0, keyword == "tokens" ? "token" : "color", getText (statement.start, statement.end).fromFirstOccurrenceOf (":", false, false).trim(), block.open + 1, block.end);
        }
        else if (const auto arrow = statement.text.indexOf ("=>"); arrow >= 0 && ! statement.text.contains ("<=>"))
        {
            addParameters (words, statement.start, statement.end, statement.start + arrow + 2);
        }
    }

    for (const auto& child : block.blocks)
        readSymbols (*child);
}

const YuiToolBlock* YuiToolIndex::findIdAt (const String& name, int offset) const
{
    const auto chain = findBlocksAt (offset);

    for (auto* scope = idScope (chain.empty() ? &document : chain.back()); scope != nullptr;)
    {
        const YuiToolBlock* found = nullptr;

        for (const auto& symbol : symbols)
        {
            if (symbol.kind != "id" || symbol.name != name || idScope (symbol.owner) != scope)
                continue;

            if (found != nullptr)
                return nullptr;

            found = symbol.owner;
        }

        if (found != nullptr || scope->getKeyword() != "repeat" || scope->parent == nullptr)
            return found;

        scope = idScope (scope->parent);
    }

    return nullptr;
}

const YuiToolDeclaration* YuiToolIndex::findDeclaration (const String& kind, const String& name) const
{
    const auto found = std::find_if (declarations.begin(), declarations.end(), [&] (const YuiToolDeclaration& declaration)
    {
        return declaration.kind == kind && declaration.name == name;
    });

    return found != declarations.end() ? &*found : nullptr;
}

std::vector<YuiToolColor> YuiToolIndex::findColors() const
{
    const auto size = getLength();
    std::vector<char> isHeader (code.size(), 0);
    std::vector<YuiToolColor> colors;

    markHeaders (document, isHeader);

    for (int position = 0; position < size; ++position)
    {
        const auto before = getCodeAt (position - 1);

        if (getCodeAt (position) != '#' || isHeader[static_cast<size_t> (position)] != 0 || isNameCharacter (before) || before == '#')
            continue;

        auto end = position + 1;

        while (readHexDigit (getCodeAt (end)) >= 0)
            ++end;

        const auto numDigits = end - position - 1;

        if ((numDigits != 3 && numDigits != 4 && numDigits != 6 && numDigits != 8) || isNameCharacter (getCodeAt (end)))
            continue;

        // One digit a part, or two: red, green, blue and then alpha when it is written
        const auto digitsPerPart = numDigits <= 4 ? 1 : 2;
        float parts[4] { 0.0f, 0.0f, 0.0f, 1.0f };

        for (int part = 0; part * digitsPerPart < numDigits; ++part)
        {
            const auto high = readHexDigit (getCodeAt (position + 1 + part * digitsPerPart));
            const auto low = digitsPerPart == 2 ? readHexDigit (getCodeAt (position + 2 + part * digitsPerPart)) : high;

            parts[part] = static_cast<float> (high * 16 + low) / 255.0f;
        }

        colors.push_back ({ position, end, parts[0], parts[1], parts[2], parts[3] });
        position = end - 1;
    }

    return colors;
}

//==============================================================================

std::vector<const YuiToolBlock*> YuiToolIndex::findBlocksAt (int offset, bool fromHeader) const
{
    std::vector<const YuiToolBlock*> chain;
    const auto* current = &document;

    for (;;)
    {
        const auto inside = std::find_if (current->blocks.begin(), current->blocks.end(), [offset, fromHeader] (const std::unique_ptr<YuiToolBlock>& block)
        {
            return (fromHeader ? block->start <= offset : block->open < offset)
                && (block->isClosed ? offset < block->end : offset <= block->end);
        });

        if (inside == current->blocks.end())
            return chain;

        chain.push_back (inside->get());
        current = inside->get();
    }
}

const YuiToolBlock* YuiToolIndex::findComponentAt (int offset) const
{
    const auto chain = findBlocksAt (offset, true);

    if (chain.empty() || ! (chain.front()->isElement() || chain.front()->getKeyword() == "component"))
        return nullptr;

    for (auto block = chain.rbegin(); block != chain.rend(); ++block)
        if ((*block)->isElement())
            return *block;

    return nullptr;
}

//==============================================================================

int YuiToolIndex::getOffset (YuiToolPlace place) const noexcept
{
    const auto numLines = static_cast<int> (lineStarts.size());
    const auto line = jlimit (1, numLines, place.line);
    const auto start = lineStarts[static_cast<size_t> (line - 1)];
    const auto end = line < numLines ? lineStarts[static_cast<size_t> (line)] - 1 : getLength();

    return jlimit (start, end, start + place.column - 1);
}

YuiToolPlace YuiToolIndex::getPlace (int offset) const noexcept
{
    offset = jlimit (0, getLength(), offset);

    // The lines starting at the place or before it: the last of them is the one it is in
    const auto line = static_cast<int> (std::upper_bound (lineStarts.begin(), lineStarts.end(), offset) - lineStarts.begin());

    return { line, offset - lineStarts[static_cast<size_t> (line - 1)] + 1 };
}

int YuiToolIndex::getLineStart (int offset) const noexcept
{
    return lineStarts[static_cast<size_t> (getPlace (offset).line - 1)];
}

String YuiToolIndex::getText (int start, int end) const
{
    return makeString (text, start, end);
}

String YuiToolIndex::getCode (int start, int end) const
{
    return makeString (code, start, end);
}

yup_wchar YuiToolIndex::getCodeAt (int offset) const noexcept
{
    return offset >= 0 && offset < getLength() ? code[static_cast<size_t> (offset)] : yup_wchar (0);
}

String YuiToolIndex::findNameAt (int offset, int& start) const
{
    start = jlimit (0, getLength(), offset);
    auto end = start;

    while (isNameCharacter (getCodeAt (start - 1)))
        --start;

    while (isNameCharacter (getCodeAt (end)))
        ++end;

    return start < end && isNameStart (getCodeAt (start)) ? getCode (start, end) : String();
}

bool YuiToolIndex::isPartOfName (yup_wchar character) noexcept
{
    return isNameCharacter (character);
}

//==============================================================================

std::vector<YuiToolSource> readYuiToolSources (const File& file)
{
    std::vector<YuiToolSource> sources;

    sources.push_back ({ file, std::make_unique<YuiToolIndex> (file.loadFileAsString()), true });

    // The files found are read in turn for what they import, which is added after them
    for (size_t next = 0; next < sources.size(); ++next)
    {
        const auto folder = sources[next].file.getParentDirectory();
        StringArray paths;

        for (const auto& imported : sources[next].index->getImports())
            paths.add (imported.path);

        for (const auto& path : paths)
        {
            bool found = false;

            for (const auto& candidate : { folder.getChildFile (path), file.getParentDirectory().getChildFile (path) })
            {
                const auto isKnown = std::any_of (sources.begin(), sources.end(), [&candidate] (const YuiToolSource& source)
                {
                    return source.file == candidate;
                });

                if (! isKnown && ! candidate.existsAsFile())
                    continue;

                if (! isKnown && sources.size() >= maximumSources)
                    break;

                if (! isKnown)
                    sources.push_back ({ candidate, std::make_unique<YuiToolIndex> (candidate.loadFileAsString()) });

                found = true;
                break;
            }

            if (! found)
                sources[next].importsComplete = false;
        }
    }

    return sources;
}

namespace
{

// Keep candidates separate until the full receiver and scope are known. In particular,
// a shared use may legitimately belong to more than one declaration.
class SymbolResolver
{
    using Matches = std::vector<YuiToolBinding*>;

public:
    std::vector<YuiToolBinding> resolve (const std::vector<YuiToolSource>& sources)
    {
        std::vector<YuiToolBinding> bindings;

        for (const auto& source : sources)
            for (const auto& symbol : source.index->getSymbols())
            {
                // Uniforms, drawing inputs and palette roles can also be set outside their lexical owner.
                const auto external = symbol.kind == "color" || symbol.kind == "class" || symbol.kind == "state"
                                   || (symbol.kind == "property" && symbol.owner->getKeyword() != "component")
                                   || (symbol.kind == "id" && idScope (symbol.owner)->getKeyword() == "drawing");
                bindings.push_back ({ &source, &symbol, {}, ! external });
            }

        for (auto& binding : bindings)
        {
            const auto& symbol = *binding.symbol;
            auto& group = names[symbol.name];

            for (auto* other : group)
            {
                const auto& candidate = *other->symbol;

                if (candidate.kind != symbol.kind)
                    continue;

                if (namespaceOf (symbol) == namespaceOf (candidate))
                    binding.renamable = other->renamable = false;
            }

            group.push_back (&binding);
        }

        for (const auto& source : sources)
            visit (source, source.index->getDocument());

        return bindings;
    }

private:
    std::map<String, Matches> names;

    static std::pair<const YuiToolBlock*, int> namespaceOf (const YuiToolSymbol& symbol)
    {
        if (symbol.kind == "parameter")
            return { symbol.owner, symbol.start };

        if (symbol.kind == "state")
            return { symbol.owner->parent, 0 };

        if (symbol.kind == "local" || symbol.kind == "property" || symbol.kind == "alias" || symbol.kind == "signal")
            return { symbol.owner, 0 };

        if (symbol.kind == "id")
        {
            const auto* scope = idScope (symbol.owner);
            return { scope->parent != nullptr ? scope : nullptr, 0 };
        }

        if (symbol.kind == "drawing" && symbol.owner->parent->getKeyword() == "drawing")
            return { symbol.owner->parent, 0 };

        return {};
    }

    template <typename Predicate>
    Matches select (const String& name, Predicate accepts) const
    {
        Matches result;

        if (const auto found = names.find (name); found != names.end())
            for (auto* binding : found->second)
                if (accepts (*binding->symbol))
                    result.push_back (binding);

        return result;
    }

    Matches named (const String& name, const String& kind) const
    {
        return select (name, [&] (const auto& symbol) { return symbol.kind == kind; });
    }

    static void record (const YuiToolSource& source, const Word& word, const Matches& matches)
    {
        for (auto* binding : matches)
        {
            if (! binding->references.empty() && binding->references.back().source == &source && binding->references.back().offset == word.offset)
                continue;

            binding->renamable = binding->renamable && matches.size() == 1;
            binding->references.push_back ({ &source, word.offset });
        }
    }

    static const YuiToolBlock* element (const YuiToolBlock* block)
    {
        while (block != nullptr && ! block->isElement() && block->getKeyword() != "component")
            block = block->parent;

        return block;
    }

    Matches ids (const YuiToolBlock& block, const String& name, bool selector = false) const
    {
        for (auto* scope = idScope (&block); scope != nullptr;)
        {
            auto matches = select (name, [&] (const auto& symbol)
            {
                if (symbol.kind != "id")
                    return false;

                const auto* owner = idScope (symbol.owner);

                if (selector)
                    return owner->getKeyword() != "drawing";

                return owner == scope || (owner->parent == nullptr && scope->parent == nullptr);
            });

            if (! matches.empty() || scope->getKeyword() != "repeat")
                return matches;

            scope = idScope (scope->parent);
        }

        return {};
    }

    Matches graphics (const YuiToolBlock& block, const String& name, const String& kind) const
    {
        for (auto* scope = &block; scope != nullptr; scope = scope->parent)
        {
            auto local = select (name, [&] (const auto& symbol)
            {
                return symbol.owner->parent == scope && symbol.kind == (kind == "use" ? "drawing" : kind) && scope->getKeyword() == "drawing";
            });

            if (! local.empty())
                return local;
        }

        return select (name, [&] (const auto& symbol)
        {
            return (symbol.kind == kind || (kind == "use" && (symbol.kind == "drawing" || symbol.kind == "shader")))
                && symbol.owner->parent != nullptr && symbol.owner->parent->getKeyword() != "drawing";
        });
    }

    Matches members (const YuiToolBlock& owner, const String& name) const
    {
        return select (name, [&] (const auto& symbol)
        {
            return symbol.owner == &owner && (symbol.kind == "property" || symbol.kind == "alias" || symbol.kind == "signal");
        });
    }

    Matches typeMembers (const String& type, const String& name, const ComponentTypeInfo*& builtin, int depth = 0) const
    {
        if (type.isEmpty() || depth >= 16)
            return {};

        if (const auto* info = ComponentTypeRegistry::getInstance().findType (Identifier (type)))
        {
            builtin = info;
            return {};
        }

        Matches result;

        for (auto* declaration : named (type, "component"))
        {
            auto matches = members (*declaration->symbol->owner, name);

            if (matches.empty())
                matches = typeMembers (declaration->symbol->detail, name, builtin, depth + 1);

            result.insert (result.end(), matches.begin(), matches.end());
        }

        return result;
    }

    Matches onElement (const YuiToolBlock* owner, const String& name, bool& builtIn) const
    {
        if (owner == nullptr)
            return {};

        const ComponentTypeInfo* info = nullptr;
        auto type = owner->getKeyword();

        if (type == "component")
        {
            if (auto local = members (*owner, name); ! local.empty())
                return local;

            type = owner->header.fromFirstOccurrenceOf (":", false, false).trim();
        }

        auto result = typeMembers (type, name, info);
        builtIn = info != nullptr && (info->hasProperty (Identifier (name)) || info->hasSignal (Identifier (name)));
        return result;
    }

    Matches localNames (const YuiToolSource& source, const Word& word) const
    {
        Matches result;

        if (const auto found = names.find (word.name); found != names.end())
        {
            for (auto* binding : found->second)
            {
                const auto& symbol = *binding->symbol;

                if (binding->source != &source || (symbol.kind != "local" && symbol.kind != "parameter")
                    || word.offset < symbol.scopeStart || word.offset >= symbol.scopeEnd)
                    continue;

                if (! result.empty() && symbol.scopeStart > result.front()->symbol->scopeStart)
                    result.clear();

                if (result.empty() || symbol.scopeStart == result.front()->symbol->scopeStart)
                    result.push_back (binding);
            }
        }

        return result;
    }

    Matches qualified (const YuiToolSource& source, const YuiToolBlock& block, const Word& receiver, const String& name) const
    {
        if (receiver.before == '.' || ! localNames (source, receiver).empty())
            return {};

        if (receiver.name == "palette" || receiver.name == "tokens")
            return named (name, receiver.name == "palette" ? "color" : "token");

        bool builtin = false;
        const auto* current = element (&block);

        if (receiver.name == "root")
        {
            while (current != nullptr && element (current->parent) != nullptr)
                current = element (current->parent);

            if (current == nullptr || current->getKeyword() != "component")
                if (auto machines = named (name, "machine"); ! machines.empty())
                    return machines;

            return onElement (current, name, builtin);
        }

        if (receiver.name == "self" || receiver.name == "parent")
            return onElement (receiver.name == "self" || current == nullptr ? current : element (current->parent), name, builtin);

        Matches result;

        for (auto* id : ids (block, receiver.name))
        {
            const auto matches = onElement (id->symbol->owner, name, builtin);
            result.insert (result.end(), matches.begin(), matches.end());
        }

        return result;
    }

    Matches property (const YuiToolSource& source, const YuiToolBlock& block, const String& name) const
    {
        bool builtin = false;
        auto matches = onElement (element (&block), name, builtin);

        if (! matches.empty() || builtin)
            return matches;

        if (block.getKeyword() == "use" || (block.parent != nullptr && block.parent->header == "style"))
        {
            const auto add = [&] (const Matches& owners)
            {
                for (auto* owner : owners)
                {
                    const auto found = members (*owner->symbol->owner, name);
                    matches.insert (matches.end(), found.begin(), found.end());
                }
            };

            if (block.getKeyword() == "use")
                add (graphics (block, block.header.fromFirstOccurrenceOf ("use", false, false).trim(), "use"));
            else
                for (const auto& statement : block.statements)
                {
                    const auto key = statement.text.upToFirstOccurrenceOf (":", false, false).trim();

                    if (key == "drawing" || key == "effect")
                        add (graphics (block, source.index->getCode (statement.start, statement.end).fromFirstOccurrenceOf (":", false, false).trim(), key == "drawing" ? "drawing" : "shader"));
                }
        }

        return matches;
    }

    Matches expression (const YuiToolSource& source, const YuiToolBlock& block, const Word& word) const
    {
        if (auto locals = localNames (source, word); ! locals.empty())
            return locals;

        if (word.after == '(')
            return named (word.name, "function");

        if (word.after == '.' && word.name != "root" && word.name != "parent" && word.name != "self"
            && word.name != "palette" && word.name != "tokens" && word.name != "theme")
            if (auto found = ids (block, word.name); ! found.empty())
                return found;

        for (auto* owner = &block; owner != nullptr; owner = owner->parent)
            if (owner->getKeyword() == "drawing")
                if (auto found = members (*owner, word.name); ! found.empty())
                    return found;

        bool builtin = false;
        auto found = onElement (element (&block), word.name, builtin);
        return builtin || ! found.empty() ? found : named (word.name, "token");
    }

    void scan (const YuiToolSource& source, const YuiToolBlock& block, int start, int end, bool header) const
    {
        const auto& index = *source.index;
        const auto words = wordsIn (index, start, end);

        if (words.empty())
            return;

        const auto& key = words.front().name;
        const auto selector = header && block.parent != nullptr && block.parent->header == "style"
                           && key != "drawing" && key != "palette" && key != "keyframes";

        if (! header && (key == "signal" || key == "id" || key == "import"))
            return;

        if (! header && key == "shader")
        {
            auto quote = start;

            while (quote < end && ! isQuote (index.getCodeAt (quote)))
                ++quote;

            if (quote < end && index.getCodeAt (end - 1) == index.getCodeAt (quote))
            {
                const auto name = index.getText (quote + 1, end - 1);
                record (source, { name, quote + 1, 0, 0 }, named (name, "shader"));
                return;
            }
        }

        int body = start;

        if (! header && (key == "function" || key == "property" || key == "let"))
        {
            const auto delimiter = key == "property" ? '=' : ':';

            while (body < end && index.getCodeAt (body) != delimiter)
                ++body;
        }

        for (size_t i = 0; i < words.size(); ++i)
        {
            const auto& word = words[i];
            const auto& name = word.name;

            if (name == "send" && word.after == '(' && word.before != '.')
            {
                auto quote = word.offset + name.length();
                while (quote < end && (isSpace (index.getCodeAt (quote)) || index.getCodeAt (quote) == '('))
                    ++quote;
                if (quote < end && isQuote (index.getCodeAt (quote)))
                {
                    auto stop = quote + 1;
                    while (stop < end && index.getCodeAt (stop) != index.getCodeAt (quote))
                        ++stop;
                    const auto machine = index.getText (quote + 1, stop);
                    record (source, { machine, quote + 1, 0, 0 }, named (machine, "machine"));
                }
            }

            const auto found = names.find (name);

            if (word.offset < body || found == names.end())
                continue;

            if (std::any_of (found->second.begin(), found->second.end(), [&] (const auto* binding)
            {
                return binding->source == &source && binding->symbol->offset == word.offset;
            }))
                continue;

            const auto use = [&] (const Matches& matches) { record (source, word, matches); };

            if (selector)
            {
                if (word.before == '[')
                    use (named (name, "machine"));
                else if (i > 0 && word.before == '=' && words[i - 1].before == '[')
                    for (auto* machine : named (words[i - 1].name, "machine"))
                        use (select (name, [&] (const auto& state) { return state.kind == "state" && state.owner->parent == machine->symbol->owner; }));
                else if (word.before == '#')
                    use (ids (block, name, true));
                else if (word.before == '.')
                    use (named (name, "class"));
                else if (CharacterFunctions::isUpperCase (name[0]))
                    use (named (name, "component"));
            }
            else if (i == 1 && ((header && key == "transition") || (! header && key == "initial" && block.getKeyword() == "machine")))
            {
                const auto* machine = header && block.parent != nullptr ? block.parent->parent : &block;
                use (select (name, [&] (const auto& state) { return state.kind == "state" && state.owner->parent == machine; }));
            }
            else if (! header && key == "finished" && block.getKeyword() == "transition" && word.before == '.')
            {
                use (named (name, "keyframes"));
            }
            else if (word.before == '#')
            {
                continue;
            }
            else if (header && (block.isElement() || key == "component"))
            {
                if (block.isElement() || i == 2)
                    use (named (name, "component"));
            }
            else if (header && key == "use")
            {
                if (i == 1)
                    use (graphics (block, name, "use"));
            }
            else if (header && key == "repeat" && (i == 0 || name == "in" || word.before == ',' || i == 1))
            {
                continue;
            }
            else if (header && key != "if" && key != "else" && key != "repeat" && words[0].after != ':')
            {
                continue;
            }
            else if (i == 0 && (word.after == ':' || word.after == '<'))
            {
                if (block.getKeyword() != "tokens" && block.getKeyword() != "palette")
                    use (property (source, header ? *block.parent : block, name));
            }
            else if (i == 1 && key == "changed")
            {
                use (property (source, header ? *block.parent : block, name));
            }
            else if (i > 0 && word.before == '.')
            {
                use (qualified (source, block, words[i - 1], name));
            }
            else if (i > 0 && key == "class")
            {
                use (named (name, "class"));
            }
            else if (i > 0 && key == "animation")
            {
                if (i == 1 || word.before == ',')
                    use (named (name, "keyframes"));
            }
            else if (i == 1 && (key == "drawing" || key == "placeholder" || key == "effect" || key == "shader" || key == "palette"
                                || key == "fillPattern" || key == "strokePattern" || key == "markerStart" || key == "markerMid" || key == "markerEnd"))
            {
                if (key == "palette")
                    use (named (name, "palette"));
                else if (key == "drawing" || key == "placeholder")
                    use (graphics (block, name, "drawing"));
                else if (key == "effect" || key == "shader")
                    use (named (name, "shader"));
                else
                    use (graphics (block, name, key.startsWith ("marker") ? "marker" : "pattern"));
            }
            else if (name != "true" && name != "false" && name != "none")
            {
                use (expression (source, block, word));
            }
        }
    }

    void visit (const YuiToolSource& source, const YuiToolBlock& block) const
    {
        if (block.parent != nullptr)
            scan (source, block, block.start, block.open, true);

        for (const auto& statement : block.statements)
            scan (source, block, statement.start, statement.end, false);

        for (const auto& child : block.blocks)
            visit (source, *child);
    }
};

} // namespace

std::vector<YuiToolBinding> resolveYuiToolSymbols (const std::vector<YuiToolSource>& sources)
{
    return SymbolResolver().resolve (sources);
}
