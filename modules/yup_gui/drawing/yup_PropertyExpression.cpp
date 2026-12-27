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

namespace
{

constexpr const char* outputName = "_value";

/* Drops the "line:column: " an expression parser error starts with, so only the caller gives positions. */
String withoutPosition (const String& message)
{
    const auto position = message.upToFirstOccurrenceOf (": ", false, false);

    return position.isNotEmpty() && position.containsOnly ("0123456789:")
             ? message.fromFirstOccurrenceOf (": ", false, false)
             : message;
}

// Registering the graphics types is far slower than compiling a typical value, so every expression
// starts from a copy of this context, which shares its types and declarations
const ExpressionContext& getPropertyExpressionBaseContext()
{
    static const ExpressionContext context = []
    {
        ExpressionContext result;
        result.requireQualifiedEnumValues (PropertyExpression::getDrawingEnumPrefix);
        addGraphicsExpressionTypes (result);
        DrawingScope::addExpressionArrayTypes (result);
        return result;
    }();

    return context;
}

// What the scope of an expression looks its types up in once its program is compiled: a copy of the base context
// that no scope installs itself in, so every expression shares it instead of keeping one of its own
ExpressionContext& getPropertyExpressionScopeContext()
{
    static ExpressionContext context = getPropertyExpressionBaseContext();
    return context;
}

// A font file is loaded once, and again when it changes. A file that can't be loaded gives the theme font
Font loadFontFile (const String& path, const File& baseDirectory)
{
    const auto folder = baseDirectory != File() ? baseDirectory : File::getCurrentWorkingDirectory();
    const auto file = File::isAbsolutePath (path) ? File (path) : folder.getChildFile (path);
    const auto modified = file.getLastModificationTime();

    static std::mutex mutex;
    static std::map<String, std::pair<Time, Font>> cache;

    const std::scoped_lock lock (mutex);
    const auto [entry, isNew] = cache.try_emplace (file.getFullPathName());

    if (isNew || entry->second.first != modified)
    {
        auto loaded = Font::loadFontFromFile (file);
        entry->second = { modified, loaded.wasOk() ? loaded.getValue() : Font() };
    }

    if (! entry->second.second.isEmpty())
        return entry->second.second;

    const auto theme = ApplicationTheme::getGlobalTheme();
    return theme != nullptr ? theme->getDefaultFont() : Font();
}

void addFontFiles (ExpressionContext& context, const File& baseDirectory)
{
    context.addFunction ("font", [baseDirectory] (const String& path)
    {
        return loadFontFile (path, baseDirectory);
    });

    context.addFunction ("font", [baseDirectory] (const String& path, float height)
    {
        return loadFontFile (path, baseDirectory).withHeight (height);
    });
}

// An integer takes any number, cut to a whole one as `int (...)` cuts it: the numbers of a model are never
// integers by type. A double holds every integer as it is
int cutToInteger (double value) noexcept
{
    if (std::isnan (value))
        return 0;

    return static_cast<int> (jlimit (static_cast<double> (std::numeric_limits<int>::min()), static_cast<double> (std::numeric_limits<int>::max()), value));
}

/* Returns what a text that is nothing but a number, `true`, `false` or a string evaluates to, with the type it is of,
   or void for any other text. Most values of a document are such texts, and each would get a program compiled to
   run it once. Only what the compiler makes the very same value of is read here: a number with a unit, a suffix or
   another base, a string with an escape and a literal the type of the property converts are all left to it. */
var readLiteral (const String& text, std::optional<ComponentProperty::Type> type, ComponentProperty::Type& valueType)
{
    using Type = ComponentProperty::Type;

    const auto isSpace = [] (char c)
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };

    const auto isDigit = [] (char c)
    {
        return c >= '0' && c <= '9';
    };

    const auto* begin = text.toRawUTF8();

    while (isSpace (*begin))
        ++begin;

    const auto* end = begin + std::strlen (begin);

    while (end > begin && isSpace (end[-1]))
        --end;

    const std::string_view literal (begin, static_cast<size_t> (end - begin));
    const bool isUntyped = ! type.has_value() || *type == Type::any;

    if (literal == "true" || literal == "false")
    {
        if (! isUntyped && *type != Type::boolean)
            return {};

        valueType = Type::boolean;
        return VariantConverter<bool>::toVar (literal == "true");
    }

    if (literal.size() >= 2 && literal.front() == '"' && literal.back() == '"')
    {
        const auto characters = literal.substr (1, literal.size() - 2);

        // A quote inside makes it more than one string, as "a" + "b" is
        if ((! isUntyped && *type != Type::string) || characters.find_first_of ("\"\\\n") != std::string_view::npos)
            return {};

        valueType = Type::string;
        return VariantConverter<String>::toVar (String::fromUTF8 (characters.data(), static_cast<int> (characters.size())));
    }

    if (! isUntyped && *type != Type::number && *type != Type::integer)
        return {};

    const bool isNegative = *begin == '-';
    const auto* digits = isNegative ? begin + 1 : begin;
    const auto* position = digits;

    while (isDigit (*position))
        ++position;

    const auto numWholeDigits = position - digits;
    bool isFloating = false;

    if (*position == '.' && isDigit (position[1]))
    {
        isFloating = true;
        ++position;

        while (isDigit (*position))
            ++position;
    }

    if ((*position == 'e' || *position == 'E')
        && (isDigit (position[1]) || ((position[1] == '+' || position[1] == '-') && isDigit (position[2]))))
    {
        isFloating = true;
        position += 2;

        while (isDigit (*position))
            ++position;
    }

    // A whole number of more digits may not fit an integer, which is for the compiler to tell
    if (numWholeDigits == 0 || position != end || (! isFloating && numWholeDigits > 9))
        return {};

    double number = 0.0;

    if (isFloating)
    {
        number = CharacterFunctions::getDoubleValue (CharPointer_UTF8 (digits));

        if (isNegative)
            number = -number;
    }
    else
    {
        int whole = 0;

        for (const auto* digit = digits; digit != position; ++digit)
            whole = whole * 10 + (*digit - '0');

        number = static_cast<double> (isNegative ? -whole : whole);
    }

    if (type == Type::integer)
    {
        valueType = Type::integer;
        return cutToInteger (number);
    }

    valueType = Type::number;

    if (type == Type::number)
        return VariantConverter<float>::toVar (static_cast<float> (number));

    return number;
}

// Types that aren't bridged are compiled as numbers, which is what an untyped value falls back to
void declareValueOutput (ExpressionContext& context, ComponentProperty::Type type)
{
    if (type == ComponentProperty::Type::integer)
    {
        context.declareOutput<double> (outputName);
        return;
    }

    if (! DrawingScope::withExpressionType (type, [&] (auto tag)
        {
            context.declareOutput<typename decltype (tag)::type> (outputName);
        }))
    {
        context.declareOutput<float> (outputName);
    }
}

std::optional<ComponentProperty::Type> findMatchingExpressionType (const DrawingScope& scope, const ExpressionType& target)
{
    for (const auto candidate : ComponentProperty::expressionTypes)
        if (scope.getExpressionType (candidate) == &target)
            return candidate;

    return std::nullopt;
}

var readValueOutput (const CompiledExpression& program,
                     ExpressionState& state,
                     ComponentProperty::Type type,
                     ComponentProperty::Type elementType)
{
    if (type == ComponentProperty::Type::array)
    {
        var value;

        DrawingScope::withExpressionType (elementType, [&] (auto tag)
        {
            using Type = typename decltype (tag)::type;

            const auto view = state.get (ExpressionOutput<ExpressionArrayView<Type>> { 0 });
            Array<var> values;
            values.ensureStorageAllocated (view.size);

            for (int i = 0; i < view.size; ++i)
                values.add (VariantConverter<Type>::toVar (view.data[i]));

            value = var (std::move (values));
        });

        return value;
    }

    if (type == ComponentProperty::Type::number)
    {
        const auto* outputType = program.getOutputType (0);

        if (outputType != nullptr && outputType->is<double>())
            return state.get (ExpressionOutput<double> { 0 });

        if (outputType != nullptr && outputType->is<int>())
            return static_cast<double> (state.get (ExpressionOutput<int> { 0 }));

        return VariantConverter<float>::toVar (state.get (ExpressionOutput<float> { 0 }));
    }

    if (type == ComponentProperty::Type::integer)
        return cutToInteger (state.get (ExpressionOutput<double> { 0 }));

    var value;

    if (! DrawingScope::withExpressionType (type, [&] (auto tag)
        {
            using Type = typename decltype (tag)::type;
            value = VariantConverter<Type>::toVar (state.get (ExpressionOutput<Type> { 0 }));
        }))
    {
        value = VariantConverter<float>::toVar (state.get (ExpressionOutput<float> { 0 }));
    }

    return value;
}

} // namespace

//==============================================================================

/* What the expressions of one text share: its program, the type of its value, and what its compiler asked of the
   scope it was compiled in. Another scope that answers the same is one the program was compiled for as well.
*/
struct PropertyExpression::Program
{
    CompiledExpression compiled;
    ComponentProperty::Type type = ComponentProperty::Type::number;
    ComponentProperty::Type elementType = ComponentProperty::Type::any;

    // Each name asked, with the type it was told: nullptr for a name the scope does not know
    std::vector<std::pair<String, const ExpressionType*>> answers;
};

/* The programs in use, by what they were compiled from. Weak entries, so a program goes away with its last
   expression.
*/
class PropertyExpression::ProgramCache
{
public:
    static ProgramCache& getInstance()
    {
        static ProgramCache cache;
        return cache;
    }

    std::shared_ptr<const Program> find (const String& key, const DrawingScope& scope)
    {
        const std::scoped_lock scopedLock (lock);
        const auto found = entries.find (key);

        if (found == entries.end())
            return nullptr;

        auto& programs = found->second;

        std::erase_if (programs, [] (const auto& program)
        {
            return program.expired();
        });

        for (const auto& entry : programs)
        {
            const auto program = entry.lock();
            if (program == nullptr)
                continue;

            const auto isAnsweredAlike = std::all_of (program->answers.begin(), program->answers.end(), [&scope] (const auto& answer)
            {
                return scope.resolveSymbol (answer.first) == answer.second;
            });

            if (isAnsweredAlike)
                return program;
        }

        if (programs.empty())
            entries.erase (found);

        return nullptr;
    }

    void add (const String& key, const std::shared_ptr<const Program>& program)
    {
        const std::scoped_lock scopedLock (lock);

        // The texts no expression is left of are forgotten now and then, as nothing looks them up again
        if (++numAdded % 256 == 0)
        {
            std::erase_if (entries, [] (auto& entry)
            {
                std::erase_if (entry.second, [] (const auto& program)
                {
                    return program.expired();
                });

                return entry.second.empty();
            });
        }

        entries[key].push_back (program);
    }

private:
    std::mutex lock;
    std::unordered_map<String, std::vector<std::weak_ptr<const Program>>> entries;
    int numAdded = 0;
};

//==============================================================================

PropertyExpression::PropertyExpression() = default;

ExpressionContext PropertyExpression::createContext (const File& baseDirectory)
{
    auto context = getPropertyExpressionBaseContext();
    addFontFiles (context, baseDirectory);

    return context;
}

ResultValue<std::unique_ptr<PropertyExpression>> PropertyExpression::compile (Component& component,
                                                                              const String& text,
                                                                              std::optional<ComponentProperty::Type> type,
                                                                              DrawingScope::ComponentResolver resolver,
                                                                              Component* locals,
                                                                              const File& baseDirectory)
{
    auto literalType = ComponentProperty::Type::any;

    if (auto value = readLiteral (text, type, literalType); ! value.isVoid())
    {
        std::unique_ptr<PropertyExpression> expression (new PropertyExpression());
        expression->source = text;
        expression->type = literalType;
        expression->literal = std::move (value);

        return makeResultValueOk (std::move (expression));
    }

    // An array literal is a var of its elements, but for a point and a rectangle, which the expression makes of them
    const bool isMadeOfNumbers = type == ComponentProperty::Type::point || type == ComponentProperty::Type::rectangle;

    if (! isMadeOfNumbers && text.trimStart().startsWithChar ('['))
        return compileArrayLiteral (component, text, type, std::move (resolver), locals, baseDirectory);

    std::unique_ptr<PropertyExpression> expression (new PropertyExpression());
    expression->source = text;

    expression->scope.emplace (component, getPropertyExpressionScopeContext());
    expression->scope->setComponentResolver (std::move (resolver));
    expression->scope->setLocals (locals);

    // The functions the component is given are no code of their own: a call gives way to what its function is made
    // of. A text that does not parse is left to be told about as any other is
    std::optional<Expression> inlined;
    String functionsKey;

    // `none` is no call of a function, whatever the functions are named: it is the transform changing nothing
    const bool isNoTransform = type == ComponentProperty::Type::transform && text.trim() == "none";

    if (const auto functions = PropertyFunctions::find (component); functions != nullptr && ! isNoTransform && functions->mayBeCalledBy (text))
    {
        const auto trimmed = text.trim();
        int offset = 0;

        if (const auto parsed = Expression::parseExpression (trimmed, offset); parsed.wasOk() && offset == static_cast<int> (trimmed.getNumBytesAsUTF8()))
        {
            auto result = functions->inlineCalls (parsed.getReference());

            if (result.failed())
                return makeResultValueFail (result.getErrorMessage());

            inlined = std::move (result.getReference());
            functionsKey = "\nfunctions " + String (functions->getSerial());
        }
    }

    // What a function is made of may load a font, which the text calling it does not tell
    const bool loadsFonts = inlined.has_value() || text.contains ("font");
    const auto key = String (type.has_value() ? static_cast<int> (*type) : -1) + "\n" + (loadsFonts ? baseDirectory.getFullPathName() : String()) + "\n" + text + functionsKey;

    auto& cache = ProgramCache::getInstance();
    expression->program = cache.find (key, *expression->scope);

    if (expression->program == nullptr)
    {
        auto compiled = compileProgram (*expression->scope, text, type, loadsFonts, baseDirectory, inlined.has_value() ? std::addressof (*inlined) : nullptr);

        if (compiled.failed())
            return makeResultValueFail (compiled.getErrorMessage());

        expression->program = std::move (compiled.getReference());
        cache.add (key, expression->program);
    }

    expression->type = expression->program->type;
    expression->elementType = expression->program->elementType;
    expression->state.emplace (expression->program->compiled, 1);
    expression->inputs = expression->scope->bindInputs (expression->program->compiled);
    expression->paletteDependent = expression->inputs.readsPalette();

    return makeResultValueOk (std::move (expression));
}

ResultValue<std::shared_ptr<const PropertyExpression::Program>> PropertyExpression::compileProgram (const DrawingScope& scope,
                                                                                                   const String& text,
                                                                                                   std::optional<ComponentProperty::Type> type,
                                                                                                   bool loadsFonts,
                                                                                                   const File& baseDirectory,
                                                                                                   const Expression* inlined)
{
    auto program = std::make_shared<Program>();

    auto context = getPropertyExpressionBaseContext();

    if (loadsFonts)
        addFontFiles (context, baseDirectory);

    const bool hasFixedScalarType = type.has_value()
                                 && *type != ComponentProperty::Type::array
                                 && *type != ComponentProperty::Type::any;

    if (hasFixedScalarType)
    {
        program->type = *type;
        declareValueOutput (context, *type);
    }

    context.setSymbolResolver ([&scope, &answers = program->answers] (const String& name)
    {
        const auto* answer = scope.resolveSymbol (name);

        const auto isKnown = std::any_of (answers.begin(), answers.end(), [&name] (const auto& known)
        {
            return known.first == name;
        });

        if (! isKnown)
            answers.emplace_back (name, answer);

        return answer;
    });

    const String expressionText = (type == ComponentProperty::Type::transform && text.trim() == "none") ? String ("transform()") : text;
    auto compiled = inlined != nullptr
                      ? CompiledExpression::compile (Expression::block ({ Expression::output (outputName, *inlined) }), context)
                      : CompiledExpression::compile (String (outputName) + " = (" + expressionText + "\n);\n", context);
    if (compiled.failed())
        return makeResultValueFail (compiled.getErrorMessage());

    program->compiled = compiled.getReference();

    if (! hasFixedScalarType)
    {
        const auto* outputType = program->compiled.getOutputType (0);
        jassert (outputType != nullptr);

        if (outputType == nullptr)
            return makeResultValueFail ("Expression produced no output");

        if (const auto* elem = outputType->getElementType())
        {
            const auto matchedElement = findMatchingExpressionType (scope, *elem);
            if (! matchedElement.has_value())
                return makeResultValueFail ("Unsupported array element type '" + elem->getName() + "'");

            program->type = ComponentProperty::Type::array;
            program->elementType = *matchedElement;
        }
        else if (type == ComponentProperty::Type::array)
        {
            return makeResultValueFail ("Cannot convert '" + outputType->getName() + "' to an array");
        }
        else if (outputType->is<float>() || outputType->is<double>() || outputType->is<int>())
        {
            program->type = ComponentProperty::Type::number;
        }
        else if (const auto matched = findMatchingExpressionType (scope, *outputType))
        {
            program->type = *matched;
        }
        else
        {
            return makeResultValueFail ("Unsupported expression type '" + outputType->getName() + "'");
        }
    }

    return makeResultValueOk (std::shared_ptr<const Program> (std::move (program)));
}

ResultValue<std::unique_ptr<PropertyExpression>> PropertyExpression::compileArrayLiteral (Component& component,
                                                                                          const String& text,
                                                                                          std::optional<ComponentProperty::Type> type,
                                                                                          DrawingScope::ComponentResolver resolver,
                                                                                          Component* locals,
                                                                                          const File& baseDirectory)
{
    StringArray elementTexts;
    int offset = 0;

    if (auto result = splitArrayLiteral (text, elementTexts, offset); result.failed())
        return makeResultValueFail (result.getErrorMessage());

    const auto* raw = text.toRawUTF8();
    for (;;)
    {
        if (raw[offset] != 0 && CharacterFunctions::isWhitespace (raw[offset]))
        {
            ++offset;
        }
        else if (raw[offset] == '/' && raw[offset + 1] == '/')
        {
            offset += 2;
            while (raw[offset] != 0 && raw[offset] != '\n')
                ++offset;
        }
        else if (raw[offset] == '/' && raw[offset + 1] == '*')
        {
            const auto* end = std::strstr (raw + offset + 2, "*/");
            if (end == nullptr)
                return makeResultValueFail ("Unterminated comment");

            offset = static_cast<int> (end - raw) + 2;
        }
        else
        {
            break;
        }
    }

    // Read at an index, the array is part of an expression: [10, 20, 30][step]
    if (raw[offset] == '[')
    {
        auto indexed = compile (component, "(" + text + "\n)", type, std::move (resolver), locals, baseDirectory);

        if (indexed.wasOk())
            indexed.getReference()->source = text;

        return indexed;
    }

    if (type.has_value() && *type != ComponentProperty::Type::array && *type != ComponentProperty::Type::any)
        return makeResultValueFail ("An array can't be the value of this property");

    if (raw[offset] != 0)
        return makeResultValueFail ("Expected the end of the array");

    std::unique_ptr<PropertyExpression> expression (new PropertyExpression());
    expression->source = text;
    expression->type = ComponentProperty::Type::array;

    for (const auto& elementText : elementTexts)
    {
        auto element = compile (component, elementText, std::nullopt, resolver, locals, baseDirectory);

        if (element.failed())
            return makeResultValueFail (element.getErrorMessage());

        expression->paletteDependent |= element.getReference()->readsPalette();
        expression->elements.push_back (std::move (element.getReference()));
    }

    return makeResultValueOk (std::move (expression));
}

Result PropertyExpression::splitArrayLiteral (StringRef text, StringArray& elements, int& offset)
{
    const auto* chars = text.text.getAddress();

    const auto skipSpaces = [&] (int& pos) -> Result
    {
        for (;;)
        {
            if (chars[pos] != 0 && CharacterFunctions::isWhitespace (chars[pos]))
            {
                ++pos;
            }
            else if (chars[pos] == '/' && chars[pos + 1] == '/')
            {
                pos += 2;
                while (chars[pos] != 0 && chars[pos] != '\n')
                    ++pos;
            }
            else if (chars[pos] == '/' && chars[pos + 1] == '*')
            {
                const auto* end = std::strstr (chars + pos + 2, "*/");
                if (end == nullptr)
                    return Result::fail ("Unterminated comment");

                pos = static_cast<int> (end - chars) + 2;
            }
            else
            {
                return Result::ok();
            }
        }
    };

    auto position = offset;
    if (auto res = skipSpaces (position); res.failed())
    {
        offset = position;
        return res;
    }

    if (chars[position] != '[')
    {
        offset = position;
        return Result::fail ("Expected '['");
    }

    ++position;
    if (auto res = skipSpaces (position); res.failed())
    {
        offset = position;
        return res;
    }

    if (chars[position] != ']')
    {
        for (;;)
        {
            if (auto res = skipSpaces (position); res.failed())
            {
                offset = position;
                return res;
            }

            const auto elementStart = position;

            if (chars[elementStart] == '[')
            {
                StringArray nested;

                if (auto result = splitArrayLiteral (text, nested, position); result.failed())
                {
                    offset = position;
                    return result;
                }
            }
            else
            {
                const auto parsed = Expression::parseExpression (text, position);

                if (parsed.failed())
                {
                    offset = position;
                    return Result::fail (withoutPosition (parsed.getErrorMessage()));
                }
            }

            elements.add (String::fromUTF8 (chars + elementStart, position - elementStart).trimEnd());

            if (auto res = skipSpaces (position); res.failed())
            {
                offset = position;
                return res;
            }

            if (chars[position] != ',')
                break;

            ++position;
        }

        if (chars[position] != ']')
        {
            offset = position;
            return Result::fail ("Expected ',' or ']'");
        }
    }

    offset = position + 1;
    return Result::ok();
}

PropertyExpression::~PropertyExpression() = default;

String PropertyExpression::getDrawingEnumPrefix (const String& name)
{
    static constexpr std::pair<const char*, const char*> prefixes[] = {
        { "cap", "StrokeCap." },
        { "join", "StrokeJoin." },
        { "blend", "BlendMode." },
        { "fitting", "ContentFit." },
        { "spread", "GradientSpread." },
        { "maskMode", "LayerMaskMode." },
        { "ellipsis", "TextEllipsis." },
        { "orient", "MarkerOrientation." },
        { "units", "MarkerUnits." },
        { "operator", "CompositeOperator." },
        { "xChannel", "ColorChannel." },
        { "yChannel", "ColorChannel." },
        { "cursor", "MouseCursor." }
    };

    if (const auto prefix = detail::findNamed (prefixes, name))
        return *prefix;

    return ExpressionContext::getEnumPrefix (name);
}

//==============================================================================

var PropertyExpression::evaluate()
{
    if (! literal.isVoid())
        return literal;

    if (! state.has_value())
    {
        Array<var> values;
        values.ensureStorageAllocated (static_cast<int> (elements.size()));

        for (const auto& element : elements)
            values.add (element->evaluate());

        return var (std::move (values));
    }

    scope->updateInputs (inputs, *state);
    state->evaluate();

    return readValueOutput (program->compiled, *state, type, elementType);
}

bool PropertyExpression::hasInputs() const noexcept
{
    if (! state.has_value())
        return std::any_of (elements.begin(), elements.end(), [] (const auto& element)
        {
            return element->hasInputs();
        });

    return ! inputs.isEmpty();
}

std::vector<DrawingScope::Dependency> PropertyExpression::getDependencies() const
{
    if (! state.has_value())
    {
        std::vector<DrawingScope::Dependency> dependencies;

        for (const auto& element : elements)
            for (const auto& dependency : element->getDependencies())
                dependencies.push_back (dependency);

        return dependencies;
    }

    return scope->getDependencies (program->compiled);
}

} // namespace yup
