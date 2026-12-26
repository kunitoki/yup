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
struct CompiledExpression::Program
{
    struct Register
    {
        const ExpressionType* type = nullptr;
        std::shared_ptr<void> constant;
        int count = 1; // Values held per row: more than one for the elements of an array made by the program
    };

    struct Instruction
    {
        ExpressionThunk thunk = nullptr;
        ExpressionThunk inPlaceThunk = nullptr;
        std::shared_ptr<const void> state;
        int output = -1;
        std::vector<int> inputs;
        bool isPure = true;
    };

    struct Variable
    {
        String name;
        const ExpressionType* type = nullptr;
        int reg = -1;
    };

    std::vector<Register> registers;
    std::vector<Instruction> code;
    std::vector<Variable> inputs, outputs;
    std::vector<std::shared_ptr<ExpressionType>> types;
    std::vector<std::shared_ptr<void>> arrayValues; // The values of the constant arrays written in the program
};

//==============================================================================
namespace
{

struct ExpressionFusedThunks
{
    enum class Arithmetic
    {
        multiplyAdd,
        multiplySubtract,
        negativeMultiplyAdd
    };

    template <class T, Arithmetic kind>
    static void arithmetic (const void*, void* output, const void* const* args, int numRows)
    {
        auto* result = static_cast<T*> (output);
        auto* a = static_cast<const T*> (args[0]);
        auto* b = static_cast<const T*> (args[1]);
        auto* c = static_cast<const T*> (args[2]);

        for (int i = 0; i < numRows; ++i)
        {
            // Kept as a separate statement, so the product is rounded exactly like the unfused code
            const T product = a[i] * b[i];

            if constexpr (kind == Arithmetic::multiplyAdd)
                result[i] = product + c[i];
            else if constexpr (kind == Arithmetic::multiplySubtract)
                result[i] = product - c[i];
            else
                result[i] = c[i] - product;
        }
    }

    template <size_t N>
    struct Bytes
    {
        uint8 data[N];
    };

    template <class Compare, class T, class R>
    static void compareSelect (const void*, void* output, const void* const* args, int numRows)
    {
        auto* result = static_cast<R*> (output);
        auto* a = static_cast<const T*> (args[0]);
        auto* b = static_cast<const T*> (args[1]);
        auto* whenTrue = static_cast<const R*> (args[2]);
        auto* whenFalse = static_cast<const R*> (args[3]);

        for (int i = 0; i < numRows; ++i)
            result[i] = Compare() (a[i], b[i]) ? whenTrue[i] : whenFalse[i];
    }

    struct ArithmeticThunks
    {
        ExpressionThunk multiply = nullptr, add = nullptr, subtract = nullptr;
        ExpressionThunk multiplyAdd = nullptr, multiplySubtract = nullptr, negativeMultiplyAdd = nullptr;
    };

    struct ComparisonThunks
    {
        ExpressionThunk compare = nullptr;
        std::array<std::pair<size_t, ExpressionThunk>, 4> selects;

        ExpressionThunk findSelect (size_t size) const noexcept
        {
            for (const auto& [selectSize, select] : selects)
                if (selectSize == size)
                    return select;

            return nullptr;
        }
    };

    std::vector<ArithmeticThunks> arithmetics;
    std::vector<ComparisonThunks> comparisons;
};

struct FusedInPlaceChain
{
    struct Step
    {
        ExpressionThunk inPlaceThunk = nullptr;
        std::shared_ptr<const void> state;
        int argOffset = 0;
    };

    const ExpressionType* type = nullptr;
    std::vector<Step> steps;

    static void thunk (const void* rawState, void* output, const void* const* args, int numRows)
    {
        const auto& chain = *static_cast<const FusedInPlaceChain*> (rawState);
        chain.type->clone (output, args[0], numRows);

        for (const auto& step : chain.steps)
            step.inPlaceThunk (step.state.get(), output, args + step.argOffset, numRows);
    }
};

} // namespace

//==============================================================================
struct ExpressionCompiler
{
    using Kind = Expression::Kind;
    using Program = CompiledExpression::Program;

    struct Error
    {
        String message;
        std::pair<int, int> position;
    };

    struct Value
    {
        int reg = -1;
        const ExpressionType* type = nullptr;
        bool isAbstract = false;
        std::shared_ptr<const std::vector<Value>> elements; // The values of an array written in place
    };

    ExpressionCompiler (const ExpressionContext& c, Program& p)
        : context (c)
        , program (p)
    {
        program.types = context.types;

        for (const auto& input : context.inputs)
            program.inputs.push_back ({ input.name, input.type, -1 });
    }

    //==============================================================================
    void compileProgram (const Expression& root)
    {
        if (root.getKind() == Kind::block)
        {
            for (currentStatement = 0; currentStatement < root.getNumInputs(); ++currentStatement)
                compileStatement (root.getInput (currentStatement));
        }
        else
        {
            currentStatement = 0;
            compileStatement (root);
        }

        currentStatement = -1;

        if (program.outputs.empty())
            fail (root, "The expression has no outputs");

        finish();
    }

    /* Removes what no output needs and fuses what is left, once every statement is compiled. */
    void finish()
    {
        removeUnusedCode();

        if (fuseInstructions())
            removeUnusedCode();

        if (fuseInPlaceChains())
            removeUnusedCode();

        pureInstructions.clear();
        constantRegisters.clear();
    }

    /* Compiles a statement, and returns the index of the output it assigns, -1 for a let. */
    int compileStatement (const Expression& statement)
    {
        switch (statement.getKind())
        {
            case Kind::let:
                if (findLocal (statement.getName()) != nullptr)
                    fail (statement, "'" + statement.getName() + "' is already defined");

                addLocal (statement.getName(), compile (statement.getInput (0)), statement);
                return -1;

            case Kind::output:
                return addOutput (statement.getName(), compileOutputValue (statement), statement);

            default:
                break;
        }

        return addOutput ("result", compile (statement), statement);
    }

    Value compileOutputValue (const Expression& statement)
    {
        // Bare enumeration values shared by several enumerations resolve to the type of the output
        expectedType = context.findOutputType (statement.getName());
        auto value = compile (statement.getInput (0));
        expectedType = nullptr;

        return value;
    }

    Value convertForOutput (const String& name, Value value, const Expression& where)
    {
        if (const auto* declaredType = context.findOutputType (name))
        {
            if (conversionCost (value, declaredType) < 0)
                fail (where, "Cannot convert '" + describeType (value) + "' to '" + declaredType->getName() + "' for the output '" + name + "'");

            value = convert (value, declaredType, where);
        }

        return value;
    }

    int addOutput (const String& name, Value value, const Expression& where)
    {
        if (context.findInput (name) >= 0)
            fail (where, "Cannot assign to the input '" + name + "'");

        // The outputs of the scopes closed before are no longer in reach, so their names are free again
        for (auto output = program.outputs.begin() + scopeOutputsStart; output != program.outputs.end(); ++output)
            if (output->name == name)
                fail (where, "The output '" + name + "' is already assigned");

        if (findLocal (name) != nullptr)
            fail (where, "'" + name + "' is already defined");

        value = convertForOutput (name, std::move (value), where);
        value.isAbstract = false;
        addLocal (name, value, where);
        program.outputs.push_back ({ name, value.type, value.reg });

        return static_cast<int> (program.outputs.size()) - 1;
    }

    //==============================================================================
    /* What is declared from here on is forgotten by endScope, so that the next scope can declare it again. */
    void beginScope()
    {
        jassert (scopeLocalsStart < 0);

        scopeLocalsStart = static_cast<int> (locals.size());
        scopeOutputsStart = static_cast<std::ptrdiff_t> (program.outputs.size());
    }

    void endScope (bool discardsOutputs)
    {
        jassert (scopeLocalsStart >= 0);

        // What computed the outputs taken back is removed with what no output needs, once the program is finished
        if (discardsOutputs)
            program.outputs.resize (static_cast<size_t> (scopeOutputsStart));

        locals.resize (static_cast<size_t> (scopeLocalsStart));
        scopeLocalsStart = -1;
        scopeOutputsStart = static_cast<std::ptrdiff_t> (program.outputs.size());
    }

    void addLocal (const String& name, Value value, const Expression& where)
    {
        if (Expression::getReservedConstant (name))
            fail (where, "'" + name + "' is a reserved constant");

        // The ones of a scope are few and go with it: only the others are worth an index
        if (scopeLocalsStart < 0)
            localIndex[name] = locals.size();

        locals.emplace_back (name, std::move (value));
    }

    //==============================================================================
    Value compile (const Expression& e)
    {
        struct DepthGuard
        {
            DepthGuard (ExpressionCompiler& c, const Expression& e)
                : compiler (c)
            {
                if (++compiler.depth > 512)
                    compiler.fail (e, "Expression is too deeply nested");
            }

            ~DepthGuard() { --compiler.depth; }

            ExpressionCompiler& compiler;
        } guard (*this, e);

        switch (e.getKind())
        {
            case Kind::constant:
                return compileConstant (e);

            case Kind::symbol:
                return compileSymbol (e.getName(), e);

            case Kind::unary:
                if (e.getOperator() == ExpressionOperator::logicalNot)
                    return callOperator (e.getOperator(), { toBool (compile (e.getInput (0)), e.getInput (0)) }, e);

                return callOperator (e.getOperator(), { compile (e.getInput (0)) }, e);

            case Kind::binary:
                if (e.getOperator() == ExpressionOperator::logicalAnd || e.getOperator() == ExpressionOperator::logicalOr)
                    return callOperator (e.getOperator(), { toBool (compile (e.getInput (0)), e.getInput (0)), toBool (compile (e.getInput (1)), e.getInput (1)) }, e);

                return callOperator (e.getOperator(), { compile (e.getInput (0)), compile (e.getInput (1)) }, e);

            case Kind::ternary:
                return compileTernary (e);

            case Kind::call:
                return compileCall (e);

            case Kind::method:
                return compileMethod (e);

            case Kind::member:
                return compileMember (compile (e.getInput (0)), e.getName(), e);

            case Kind::index:
                return compileIndex (e);

            case Kind::let:
            case Kind::output:
            case Kind::block:
                break;
        }

        fail (e, "Statements are only allowed at the top level");
    }

    Value compileConstant (const Expression& e)
    {
        const auto& value = e.getValue();

        if (const auto* b = std::get_if<bool> (&value))
            return makeConstant (*b);

        if (const auto* i = std::get_if<int> (&value))
            return makeConstant (*i);

        if (const auto* f = std::get_if<float> (&value))
            return makeConstant (*f);

        if (const auto* d = std::get_if<double> (&value))
            return makeConstant (*d, true);

        return makeConstant (std::get<String> (value));
    }

    //==============================================================================
    Value compileSymbol (const String& name, const Expression& e)
    {
        for (auto lookup : { &ExpressionCompiler::findSymbol, &ExpressionCompiler::resolveSymbol, &ExpressionCompiler::findEnumValue })
        {
            for (auto length = name.length(); length > 0; length = name.substring (0, length).lastIndexOfChar ('.'))
            {
                const auto isWholeName = length == name.length();

                if (auto value = (this->*lookup) (isWholeName ? name : name.substring (0, length), e))
                {
                    if (! isWholeName)
                        for (const auto& member : StringArray::fromTokens (name.substring (length + 1), ".", {}))
                            *value = compileMember (*value, member, e);

                    return *value;
                }
            }
        }

        fail (e, "Unknown symbol '" + name + "'");
    }

    std::optional<Value> resolveSymbol (const String& name, const Expression& e)
    {
        if (context.symbolResolver == nullptr)
            return std::nullopt;

        for (const auto& input : program.inputs)
            if (input.name == name)
                return Value { input.reg, input.type };

        const auto* type = context.symbolResolver (name);

        if (type == nullptr)
            return std::nullopt;

        const auto isKnownType = ExpressionType::findBuiltin (type->getName()) == type
                              || std::any_of (program.types.begin(), program.types.end(), [type] (const auto& t) { return t.get() == type; });

        if (! isKnownType)
            fail (e, "The type of '" + name + "' isn't registered in the context");

        program.inputs.push_back ({ name, type, addRegister (type) });
        return Value { program.inputs.back().reg, type };
    }

    std::optional<Value> findSymbol (const String& name, const Expression& e)
    {
        if (const auto* local = findLocal (name))
            return *local;

        if (const auto* symbol = context.findSymbol (name))
        {
            switch (symbol->kind)
            {
                case ExpressionContext::SymbolKind::input:
                {
                    auto& input = program.inputs[(size_t) symbol->index];

                    if (input.reg < 0)
                        input.reg = addRegister (input.type);

                    return Value { input.reg, input.type };
                }

                case ExpressionContext::SymbolKind::constant:
                {
                    const auto& constant = context.getDeclarations().constants[(size_t) symbol->index];
                    return Value { addRegister (constant.type, constant.value), constant.type };
                }

                case ExpressionContext::SymbolKind::expression:
                    return compileNamedExpression (symbol->index, e);
            }
        }

        return std::nullopt;
    }

    std::optional<Value> findEnumValue (const String& name, const Expression& e)
    {
        const auto& enumValues = context.getDeclarations().enumValues;

        if (const auto it = enumValues.find (name); it != enumValues.end())
        {
            const auto& indices = it->second;

            const auto expected = std::find_if (indices.begin(), indices.end(), [this] (int index)
            {
                return context.getDeclarations().constants[(size_t) index].type == expectedType;
            });

            if (context.enumPrefix != nullptr || (indices.size() > 1 && expected == indices.end()))
            {
                StringArray candidates;

                for (const auto index : indices)
                {
                    const auto& type = context.getDeclarations().constants[(size_t) index].type->getName();
                    candidates.add ((context.enumPrefix != nullptr ? context.enumPrefix (type) : type + ".") + name);
                }

                if (context.enumPrefix != nullptr)
                    fail (e, "Unqualified enumeration value '" + name + "', use " + candidates.joinIntoString (" or "));

                fail (e, "'" + name + "' is ambiguous, use one of " + candidates.joinIntoString (", "));
            }

            const auto& constant = context.getDeclarations().constants[(size_t) (expected != indices.end() ? *expected : indices.front())];
            return Value { addRegister (constant.type, constant.value), constant.type };
        }

        return std::nullopt;
    }

    const Value* findLocal (const String& name) const
    {
        const auto numIndexed = scopeLocalsStart >= 0 ? static_cast<size_t> (scopeLocalsStart) : locals.size();

        for (auto index = locals.size(); index-- > numIndexed;)
            if (locals[index].first == name)
                return &locals[index].second;

        if (const auto found = localIndex.find (name); found != localIndex.end())
            return &locals[found->second].second;

        return nullptr;
    }

    Value compileNamedExpression (int index, const Expression& e)
    {
        if (const auto it = namedExpressionValues.find (index); it != namedExpressionValues.end())
            return it->second;

        const auto& [name, body] = context.getDeclarations().expressions[(size_t) index];

        if (std::find (namedExpressionStack.begin(), namedExpressionStack.end(), index) != namedExpressionStack.end())
            fail (e, "The sub-expression '" + name + "' references itself");

        namedExpressionStack.push_back (index);
        auto savedLocals = std::exchange (locals, {});
        auto savedLocalIndex = std::exchange (localIndex, {});
        const auto savedScopeStart = std::exchange (scopeLocalsStart, -1);

        // A failure leaves the compiler as it was: a program built statement by statement goes on with it
        const ScopeGuard restore { [&]
        {
            locals = std::move (savedLocals);
            localIndex = std::move (savedLocalIndex);
            scopeLocalsStart = savedScopeStart;
            namedExpressionStack.pop_back();
        } };

        Value value;

        if (body.getKind() == Kind::block)
        {
            for (int i = 0; i < body.getNumInputs(); ++i)
            {
                const auto statement = body.getInput (i);

                if (statement.getKind() == Kind::output)
                    fail (e, "The sub-expression '" + name + "' can't assign outputs");

                if (statement.getKind() == Kind::let)
                    addLocal (statement.getName(), compile (statement.getInput (0)), statement);
                else
                    value = compile (statement);
            }

            if (value.reg < 0)
                fail (e, "The sub-expression '" + name + "' has no value");
        }
        else
        {
            value = compile (body);
        }

        namedExpressionValues[index] = value;
        return value;
    }

    //==============================================================================
    Value compileCall (const Expression& e)
    {
        const auto& name = e.getName();

        std::vector<Value> args;

        for (int i = 0; i < e.getNumInputs(); ++i)
            args.push_back (compile (e.getInput (i)));

        if (name == "array")
            return makeArray (std::move (args), e);

        if (name == "len" && args.size() == 1 && args[0].type->getElementType() != nullptr)
        {
            if (args[0].elements != nullptr)
                return makeConstant ((int) args[0].elements->size());

            return emit (args[0].type->getLengthThunk(), {}, &ExpressionType::intType(), args, true);
        }

        if (name == "sample" && args.size() == 2 && args[0].type->getSampleThunk() != nullptr)
        {
            const auto position = convert (args[1], &ExpressionType::floatType(), e);

            return emit (args[0].type->getSampleThunk(), {}, &ExpressionType::floatType(), { args[0], position }, true);
        }

        // The extreme of a range of an array of numbers, rather than of three numbers
        if ((name == "min" || name == "max") && args.size() == 3 && args[0].type->getRangeMinThunk() != nullptr)
        {
            const auto thunk = name == "min" ? args[0].type->getRangeMinThunk() : args[0].type->getRangeMaxThunk();
            const auto from = convert (args[1], &ExpressionType::intType(), e);
            const auto to = convert (args[2], &ExpressionType::intType(), e);

            return emit (thunk, {}, args[0].type->getElementType(), { args[0], from, to }, true);
        }

        if ((name == "sum" || name == "mean") && args.size() == 1 && args[0].type->getSumThunk() != nullptr)
        {
            return name == "sum" ? emit (args[0].type->getSumThunk(), {}, args[0].type->getElementType(), args, true)
                                 : emit (args[0].type->getMeanThunk(), {}, &ExpressionType::floatType(), args, true);
        }

        // Where a value is in an array, rather than a text in another
        if ((name == "indexOf" || name == "contains") && args.size() == 2 && args[0].type->getFindThunk() != nullptr)
        {
            const auto value = convert (args[1], args[0].type->getElementType(), e);
            const auto index = emit (args[0].type->getFindThunk(), {}, &ExpressionType::intType(), { args[0], value }, true);

            return name == "indexOf" ? index : callOperator (ExpressionOperator::greaterOrEqual, { index, makeConstant (0) }, e);
        }

        if (name == "join" && args.size() == 2 && args[0].type->getJoinThunk() != nullptr)
        {
            const auto separator = convert (args[1], &ExpressionType::stringType(), e);

            return emit (args[0].type->getJoinThunk(), {}, &ExpressionType::stringType(), { args[0], separator }, true);
        }

        if ((name == "sum" || name == "mean") && findFunctions (name).empty())
            fail (e, "'" + name + "' takes an array of numbers");

        if (name == "join" && findFunctions (name).empty())
            fail (e, "'join' takes an array of numbers or of strings, then the text between its values");

        if ((name == "min" || name == "max") && args.size() > 2)
        {
            auto result = callFunction (name, { args[0], args[1] }, e);

            for (size_t i = 2; i < args.size(); ++i)
                result = callFunction (name, { result, args[i] }, e);

            return result;
        }

        if (name == "color" && findFunctions (name).empty())
            fail (e, "Unknown function 'color', color literals need a 'color' type in the context");

        return callFunction (name, std::move (args), e);
    }

    // The array of [a, b, ...]: numbers make a float[], other values the array of their type
    Value makeArray (std::vector<Value> elements, const Expression& e)
    {
        if (elements.empty())
            fail (e, "An array needs at least one value");

        const auto isNumeric = std::all_of (elements.begin(), elements.end(), [] (const auto& element) { return element.type->isNumeric(); });
        const auto* elementType = isNumeric ? &ExpressionType::floatType() : elements.front().type;

        for (auto& element : elements)
        {
            if (! isNumeric && element.type != elementType)
                fail (e, "The values of an array must be of one type, not '" + elementType->getName() + "' and '" + element.type->getName() + "'");

            element = convert (element, elementType, e);
        }

        const auto* arrayType = findArrayType (elementType, e);
        const auto numElements = (int) elements.size();
        auto values = std::make_shared<const std::vector<Value>> (elements);
        auto count = std::make_shared<const int> (numElements);

        const auto isConstant = std::all_of (elements.begin(), elements.end(), [this] (const auto& element) { return getConstant (element) != nullptr; });

        if (! isConstant)
        {
            // The array views a register holding its values for every row. Nothing is left of both when
            // the array is only converted or read at a known index, as these take the values themselves
            elements.push_back ({ addRegister (elementType, {}, numElements), elementType });

            auto array = emit (arrayType->getMakeThunk(), std::move (count), arrayType, elements, true);
            array.elements = std::move (values);
            return array;
        }

        std::vector<const void*> args;

        for (const auto& element : elements)
            args.push_back (getConstant (element));

        auto storage = elementType->createValue (numElements);
        args.push_back (storage.get());

        auto view = arrayType->createValue();
        arrayType->getMakeThunk() (count.get(), view.get(), args.data(), 1);

        // The program owns the values, as what a function makes of the array may still view them once the array is gone
        program.arrayValues.push_back (std::move (storage));

        return { addRegister (arrayType, std::move (view)), arrayType, false, std::move (values) };
    }

    const ExpressionType* findArrayType (const ExpressionType* elementType, const Expression& e)
    {
        for (const auto& type : program.types)
            if (type->getElementType() == elementType)
                return type.get();

        if (elementType != &ExpressionType::floatType())
            fail (e, "The context has no array type for '" + elementType->getName() + "'");

        program.types.push_back (ExpressionType::createArray<float> (ExpressionType::floatType()));
        return program.types.back().get();
    }

    Value compileMethod (const Expression& e)
    {
        const auto object = e.getInput (0);

        std::vector<Value> args;

        for (int i = 1; i < e.getNumInputs(); ++i)
            args.push_back (compile (e.getInput (i)));

        if (object.getKind() == Kind::symbol)
        {
            const auto qualifiedName = object.getName() + "." + e.getName();

            if (! findFunctions (qualifiedName).empty())
                return callFunction (qualifiedName, std::move (args), e);
        }

        args.insert (args.begin(), compile (object));

        if (args.front().type->getElementType() != nullptr && ! isOwnMember (args.front(), findOverload ("." + e.getName(), args).function))
            fail (e, "The type '" + args.front().type->getName() + "' has no method '" + e.getName() + "'");

        return callFunction ("." + e.getName(), std::move (args), e);
    }

    // An array isn't the point or the rect its values make until it is given to one, so it has none of their members
    static bool isOwnMember (const Value& object, const ExpressionFunction* function) noexcept
    {
        return object.type->getElementType() == nullptr || function == nullptr || function->parameterTypes[0] == object.type;
    }

    Value compileMember (Value object, const String& name, const Expression& e)
    {
        if (const auto* member = findOverload ("." + name, { object }).function; member != nullptr && isOwnMember (object, member))
            return callFunction ("." + name, { object }, e);

        const auto& components = object.type->getComponentNames();

        if (components.size() > 1 && name.length() == components.size())
        {
            std::vector<Value> args;

            for (int i = 0; i < name.length(); ++i)
            {
                const auto component = String::charToString (name[i]);

                if (! components.contains (component))
                    break;

                args.push_back (compileMember (object, component, e));
            }

            if ((int) args.size() == components.size())
                return callFunction (object.type->getName(), std::move (args), e);
        }

        fail (e, "The type '" + object.type->getName() + "' has no member '" + name + "'");
    }

    Value compileIndex (const Expression& e)
    {
        const auto array = compile (e.getInput (0));
        auto index = compile (e.getInput (1));

        if (array.type->getElementType() == nullptr)
            fail (e, "The type '" + array.type->getName() + "' can't be indexed");

        if (index.type != &ExpressionType::intType() && index.type != &ExpressionType::boolType())
            fail (e.getInput (1), "An array index must be an 'int', not '" + index.type->getName() + "'");

        index = convert (index, &ExpressionType::intType(), e);

        // An array written in place gives the value it holds at a known index, with no array to make
        if (const auto* known = array.elements != nullptr ? getConstant (index) : nullptr)
            return (*array.elements)[(size_t) jlimit (0, (int) array.elements->size() - 1, *static_cast<const int*> (known))];

        return emit (array.type->getIndexThunk(), {}, array.type->getElementType(), { array, index }, true);
    }

    Value compileTernary (const Expression& e)
    {
        const auto condition = toBool (compile (e.getInput (0)), e.getInput (0));
        auto whenTrue = compile (e.getInput (1));
        auto whenFalse = compile (e.getInput (2));

        const auto trueToFalse = conversionCost (whenTrue, whenFalse.type);
        const auto falseToTrue = conversionCost (whenFalse, whenTrue.type);

        if (trueToFalse < 0 && falseToTrue < 0)
            fail (e, "The branches of '?:' have incompatible types '" + whenTrue.type->getName() + "' and '" + whenFalse.type->getName() + "'");

        const auto* type = falseToTrue >= 0 && (trueToFalse < 0 || falseToTrue <= trueToFalse) ? whenTrue.type : whenFalse.type;

        if (whenTrue.isAbstract && whenFalse.isAbstract)
            type = &ExpressionType::doubleType();

        if (const auto* value = getConstant (condition))
        {
            const auto& chosen = *static_cast<const bool*> (value) ? whenTrue : whenFalse;
            return chosen.isAbstract && type == &ExpressionType::doubleType() ? chosen : convert (chosen, type, e);
        }

        whenTrue = convert (whenTrue, type, e);
        whenFalse = convert (whenFalse, type, e);
        return emit (type->getSelectThunk(), {}, type, { condition, whenTrue, whenFalse }, true);
    }

    Value toBool (Value value, const Expression& e)
    {
        if (value.type == &ExpressionType::boolType())
            return value;

        if (! value.type->isNumeric())
            fail (e, "The type '" + value.type->getName() + "' can't be used as a condition");

        return callFunction ("bool", { value }, e);
    }

    //==============================================================================
    struct Overload
    {
        const ExpressionFunction* function = nullptr;
        int numBest = 0;
    };

    template <class Callback>
    void forEachFunction (const String& name, Callback&& callback) const
    {
        const std::vector<ExpressionFunction>* custom = nullptr;
        const auto& functions = context.getDeclarations().functions;

        if (const auto it = functions.find (name); it != functions.end())
        {
            custom = &it->second;

            for (const auto& function : *custom)
                callback (function);
        }

        const auto& builtins = ExpressionContext::getBuiltinFunctions();

        if (const auto it = builtins.find (name); it != builtins.end())
        {
            for (const auto& function : it->second)
            {
                const auto isReplaced = custom != nullptr && std::any_of (custom->begin(), custom->end(), [&] (const auto& c)
                {
                    return c.hasSameSignature (function);
                });

                if (! isReplaced)
                    callback (function);
            }
        }
    }

    std::vector<const ExpressionFunction*> findFunctions (const String& name) const
    {
        std::vector<const ExpressionFunction*> result;
        forEachFunction (name, [&] (const auto& function) { result.push_back (&function); });
        return result;
    }

    Overload findOverload (const String& name, const std::vector<Value>& args) const
    {
        Overload result;
        auto bestCost = std::numeric_limits<int>::max();

        forEachFunction (name, [&] (const ExpressionFunction& function)
        {
            if (function.parameterTypes.size() != args.size())
                return;

            auto cost = 0;

            for (size_t i = 0; i < args.size() && cost >= 0; ++i)
            {
                const auto argumentCost = conversionCost (args[i], function.parameterTypes[i]);
                cost = argumentCost < 0 ? -1 : cost + argumentCost;
            }

            if (cost < 0 || cost > bestCost)
                return;

            result.numBest = cost == bestCost ? result.numBest + 1 : 1;
            result.function = cost == bestCost ? result.function : &function;
            bestCost = cost;
        });

        return result;
    }

    Value callOperator (ExpressionOperator op, std::vector<Value> args, const Expression& e)
    {
        if (op == ExpressionOperator::none)
            fail (e, "Invalid operator");

        return callFunction (Expression::getOperatorFunctionName (op), std::move (args), e);
    }

    Value callFunction (const String& name, std::vector<Value> args, const Expression& e)
    {
        bool hasAbstract = false, hasFloat = false, hasDouble = false, allConstant = true;

        for (const auto& arg : args)
        {
            hasAbstract |= arg.isAbstract;
            hasFloat |= ! arg.isAbstract && arg.type == &ExpressionType::floatType();
            hasDouble |= ! arg.isAbstract && arg.type == &ExpressionType::doubleType();
            allConstant &= getConstant (arg) != nullptr;
        }

        const auto* abstractType = hasFloat && ! hasDouble ? &ExpressionType::floatType() : &ExpressionType::doubleType();

        for (auto& arg : args)
        {
            if (arg.isAbstract)
            {
                arg = convert (arg, abstractType, e);
                arg.isAbstract = false;
            }
        }

        const auto overload = findOverload (name, args);

        if (overload.function == nullptr)
        {
            // A type named around a value none of its constructors take converts it, as rect ([x, y, width, height])
            if (const auto* type = args.size() == 1 ? context.findType (name) : nullptr; type != nullptr && conversionCost (args[0], type) >= 0)
                return convert (args[0], type, e);

            fail (e, describeMissingOverload (name, args));
        }

        if (overload.numBest > 1)
            fail (e, "The call to " + describeCall (name, args) + " is ambiguous");

        auto result = emitFunction (*overload.function, std::move (args), e);
        result.isAbstract = hasAbstract && allConstant && ! hasFloat && ! hasDouble
                         && result.type == &ExpressionType::doubleType() && getConstant (result) != nullptr;
        return result;
    }

    String describeCall (const String& name, const std::vector<Value>& args) const
    {
        StringArray types;

        for (const auto& arg : args)
            types.add (describeType (arg));

        if (name.startsWith ("operator"))
            return "'" + name.substring (8) + "' with '" + types.joinIntoString ("' and '") + "'";

        if (name.startsWithChar ('.'))
        {
            types.remove (0);
            return "'" + args.front().type->getName() + name + " (" + types.joinIntoString (", ") + ")'";
        }

        return "'" + name + " (" + types.joinIntoString (", ") + ")'";
    }

    String describeMissingOverload (const String& name, const std::vector<Value>& args) const
    {
        const auto candidates = findFunctions (name);

        if (candidates.empty())
        {
            if (name.startsWithChar ('.'))
                return "The type '" + args.front().type->getName() + "' has no method '" + name.substring (1) + "'";

            return "Unknown function '" + name + "'";
        }

        String message = "No matching overload for " + describeCall (name, args);

        if (! name.startsWith ("operator"))
        {
            StringArray signatures;

            for (const auto* candidate : candidates)
                signatures.add (candidate->getSignature());

            message << ", candidates are: " << signatures.joinIntoString ("; ");
        }

        return message;
    }

    //==============================================================================
    static int getNumericRank (const ExpressionType* type) noexcept
    {
        if (type == &ExpressionType::boolType())
            return 0;

        if (type == &ExpressionType::intType())
            return 1;

        if (type == &ExpressionType::floatType())
            return 2;

        return 3;
    }

    int conversionCost (const Value& value, const ExpressionType* target) const
    {
        if (value.type == target)
            return 0;

        if (value.isAbstract && target == &ExpressionType::floatType())
            return 0;

        if (value.type->isNumeric() && target->isNumeric() && target != &ExpressionType::boolType())
        {
            const auto from = getNumericRank (value.type), to = getNumericRank (target);

            if (to > from)
                return to - from;

            if (from == 3 && to == 2)
                return 10;
        }

        if (findConversion (value.type, target) == nullptr)
            return -1;

        // An array written in place has to hold the values the type is made of
        return value.elements == nullptr || findConstructor (target, *value.elements) != nullptr ? 20 : -1;
    }

    const ExpressionFunction* findConstructor (const ExpressionType* type, const std::vector<Value>& values) const
    {
        const auto overload = findOverload (type->getName(), values);
        return overload.numBest == 1 && overload.function->resultType == type ? overload.function : nullptr;
    }

    // Tells how many values an array written in place holds, as float[3]
    static String describeType (const Value& value)
    {
        if (value.elements == nullptr)
            return value.type->getName();

        return value.type->getElementType()->getName() + "[" + String ((int) value.elements->size()) + "]";
    }

    const ExpressionFunction* findConversion (const ExpressionType* from, const ExpressionType* to) const
    {
        static const String convertName ("@convert");
        const ExpressionFunction* result = nullptr;

        forEachFunction (convertName, [&] (const ExpressionFunction& function)
        {
            if (result == nullptr && function.parameterTypes.size() == 1 && function.parameterTypes[0] == from && function.resultType == to)
                result = &function;
        });

        return result;
    }

    Value convert (const Value& value, const ExpressionType* target, const Expression& e)
    {
        if (value.type == target)
            return value;

        if (value.isAbstract && target == &ExpressionType::floatType())
            return makeConstant ((float) *static_cast<const double*> (getConstant (value)));

        if (conversionCost (value, target) < 0)
            fail (e, "Cannot convert '" + describeType (value) + "' to '" + target->getName() + "'");

        // An array written in place gives its values to the constructor taking them, with no array to make
        if (value.elements != nullptr)
            return emitFunction (*findConstructor (target, *value.elements), *value.elements, e);

        const auto* function = findConversion (value.type, target);
        jassert (function != nullptr);

        return emitFunction (*function, { value }, e);
    }

    //==============================================================================
    Value emitFunction (const ExpressionFunction& function, std::vector<Value> args, const Expression& e)
    {
        for (size_t i = 0; i < args.size(); ++i)
            args[i] = convert (args[i], function.parameterTypes[i], e);

        return emit (function.thunk, function.state, function.resultType, args, function.isPure, function.inPlaceThunk);
    }

    Value emit (ExpressionThunk thunk,
                std::shared_ptr<const void> state,
                const ExpressionType* resultType,
                const std::vector<Value>& args,
                bool isPure,
                ExpressionThunk inPlaceThunk = nullptr)
    {
        if (isPure && std::all_of (args.begin(), args.end(), [this] (const auto& arg) { return getConstant (arg) != nullptr; }))
        {
            std::vector<const void*> constants;
            constants.reserve (args.size());

            for (const auto& arg : args)
                constants.push_back (getConstant (arg));

            auto box = resultType->createValue();
            thunk (state.get(), box.get(), constants.data(), 1);
            return { addRegister (resultType, std::move (box)), resultType };
        }

        std::vector<int> inputs;
        inputs.reserve (args.size());

        for (const auto& arg : args)
            inputs.push_back (arg.reg);

        // A computation made before is not made again: found by what it is made of, however long the program
        size_t key = 0;

        if (isPure)
        {
            key = std::hash<const void*>() (reinterpret_cast<const void*> (thunk)) ^ (std::hash<const void*>() (state.get()) << 1);

            for (const auto reg : inputs)
                key = key * 31 + static_cast<size_t> (reg);

            const auto [first, last] = pureInstructions.equal_range (key);

            for (auto found = first; found != last; ++found)
            {
                const auto& instruction = program.code[found->second];

                if (instruction.thunk == thunk && instruction.state == state && instruction.inputs == inputs)
                    return { instruction.output, resultType };
            }
        }

        const auto output = addRegister (resultType);
        program.code.push_back ({ thunk, inPlaceThunk, std::move (state), output, std::move (inputs), isPure });

        if (isPure)
            pureInstructions.emplace (key, program.code.size() - 1);

        return { output, resultType };
    }

    template <class T>
    Value makeConstant (const T& value, bool isAbstract = false)
    {
        const auto* type = ExpressionType::getBuiltin<T>();
        auto box = type->createValue();
        *static_cast<T*> (box.get()) = value;
        return { addRegister (type, std::move (box)), type, isAbstract };
    }

    int addRegister (const ExpressionType* type, std::shared_ptr<void> constant = {}, int count = 1)
    {
        // A constant written again is the one written before, so what is computed from it is found again too
        const bool isShared = constant != nullptr && count == 1 && type->isTriviallyCopyable();
        size_t key = std::hash<const void*>() (type);

        if (isShared)
        {
            const auto* bytes = static_cast<const uint8*> (constant.get());

            for (size_t index = 0; index < type->getSize(); ++index)
                key = (key ^ bytes[index]) * 1099511628211ull;

            const auto [first, last] = constantRegisters.equal_range (key);

            for (auto found = first; found != last; ++found)
            {
                const auto& known = program.registers[(size_t) found->second];

                if (known.type == type && std::memcmp (known.constant.get(), bytes, type->getSize()) == 0)
                    return found->second;
            }
        }

        program.registers.push_back ({ type, std::move (constant), count });
        const auto reg = (int) program.registers.size() - 1;

        if (isShared)
            constantRegisters.emplace (key, reg);

        return reg;
    }

    const void* getConstant (const Value& value) const noexcept
    {
        return program.registers[(size_t) value.reg].constant.get();
    }

    //==============================================================================
    void removeUnusedCode()
    {
        std::vector<bool> isLive (program.registers.size(), false);

        for (const auto& output : program.outputs)
            isLive[(size_t) output.reg] = true;

        std::vector<Program::Instruction> liveCode;

        for (auto it = program.code.rbegin(); it != program.code.rend(); ++it)
        {
            if (! isLive[(size_t) it->output])
                continue;

            for (auto reg : it->inputs)
                isLive[(size_t) reg] = true;

            liveCode.push_back (std::move (*it));
        }

        std::reverse (liveCode.begin(), liveCode.end());

        std::vector<int> remapped (program.registers.size(), -1);
        std::vector<Program::Register> liveRegisters;

        for (size_t reg = 0; reg < program.registers.size(); ++reg)
        {
            if (isLive[reg])
            {
                remapped[reg] = (int) liveRegisters.size();
                liveRegisters.push_back (std::move (program.registers[reg]));
            }
        }

        for (auto& instruction : liveCode)
        {
            instruction.output = remapped[(size_t) instruction.output];

            for (auto& reg : instruction.inputs)
                reg = remapped[(size_t) reg];
        }

        for (auto& output : program.outputs)
            output.reg = remapped[(size_t) output.reg];

        for (auto& input : program.inputs)
            if (input.reg >= 0)
                input.reg = remapped[(size_t) input.reg];

        program.code = std::move (liveCode);
        program.registers = std::move (liveRegisters);
    }

    //==============================================================================
    bool fuseInstructions()
    {
        const auto& fused = getFusedThunks();

        std::vector<int> uses (program.registers.size(), 0);
        std::vector<int> producers (program.registers.size(), -1);

        for (const auto& output : program.outputs)
            uses[(size_t) output.reg] += 2;

        for (size_t i = 0; i < program.code.size(); ++i)
        {
            producers[(size_t) program.code[i].output] = (int) i;

            for (auto reg : program.code[i].inputs)
                ++uses[(size_t) reg];
        }

        const auto findSingleUseProducer = [&] (int reg) -> const Program::Instruction*
        {
            const auto producer = producers[(size_t) reg];
            return producer >= 0 && uses[(size_t) reg] == 1 ? &program.code[(size_t) producer] : nullptr;
        };

        bool hasFused = false;

        for (auto& instruction : program.code)
        {
            if (fuseArithmetic (instruction, fused, findSingleUseProducer) || fuseCompareSelect (instruction, fused, findSingleUseProducer))
                hasFused = true;
        }

        return hasFused;
    }

    bool fuseInPlaceChains()
    {
        std::vector<int> uses (program.registers.size(), 0);
        std::vector<int> producers (program.registers.size(), -1);

        for (const auto& output : program.outputs)
            uses[(size_t) output.reg] += 2;

        for (size_t i = 0; i < program.code.size(); ++i)
        {
            producers[(size_t) program.code[i].output] = (int) i;

            for (auto reg : program.code[i].inputs)
                ++uses[(size_t) reg];
        }

        bool hasFused = false;

        for (size_t i = program.code.size(); i-- > 0;)
        {
            auto& tail = program.code[i];
            if (tail.inPlaceThunk == nullptr || ! tail.isPure || tail.inputs.empty())
                continue;

            std::vector<Program::Instruction*> chain { &tail };

            while (true)
            {
                const auto seedReg = chain.back()->inputs[0];
                const auto prodIdx = producers[(size_t) seedReg];
                if (prodIdx < 0 || uses[(size_t) seedReg] != 1)
                    break;

                auto& prev = program.code[(size_t) prodIdx];
                if (prev.inPlaceThunk == nullptr || ! prev.isPure || prev.inputs.empty())
                    break;

                chain.push_back (&prev);
            }

            if (chain.size() < 2)
                continue;

            std::reverse (chain.begin(), chain.end());

            auto fusedState = std::make_shared<FusedInPlaceChain>();
            fusedState->type = program.registers[(size_t) tail.output].type;
            fusedState->steps.reserve (chain.size());

            std::vector<int> fusedInputs { chain.front()->inputs[0] };

            for (auto* step : chain)
            {
                const int argOffset = (int) fusedInputs.size();
                fusedInputs.insert (fusedInputs.end(), step->inputs.begin() + 1, step->inputs.end());
                fusedState->steps.push_back ({ step->inPlaceThunk, step->state, argOffset });

                if (step != &tail)
                    step->inPlaceThunk = nullptr;
            }

            tail.thunk = &FusedInPlaceChain::thunk;
            tail.inPlaceThunk = nullptr;
            tail.state = std::move (fusedState);
            tail.inputs = std::move (fusedInputs);
            hasFused = true;
        }

        return hasFused;
    }

    template <class FindProducer>
    static bool fuseArithmetic (Program::Instruction& instruction, const ExpressionFusedThunks& fused, const FindProducer& findSingleUseProducer)
    {
        for (const auto& thunks : fused.arithmetics)
        {
            if (instruction.thunk != thunks.add && instruction.thunk != thunks.subtract)
                continue;

            for (size_t side = 0; side < 2; ++side)
            {
                const auto* product = findSingleUseProducer (instruction.inputs[side]);
                if (product == nullptr || product->thunk != thunks.multiply)
                    continue;

                if (instruction.thunk == thunks.add)
                    instruction.thunk = thunks.multiplyAdd;
                else
                    instruction.thunk = side == 0 ? thunks.multiplySubtract : thunks.negativeMultiplyAdd;

                instruction.inputs = { product->inputs[0], product->inputs[1], instruction.inputs[1 - side] };
                instruction.state.reset();
                return true;
            }

            return false;
        }

        return false;
    }

    template <class FindProducer>
    bool fuseCompareSelect (Program::Instruction& instruction, const ExpressionFusedThunks& fused, const FindProducer& findSingleUseProducer) const
    {
        const auto* type = program.registers[(size_t) instruction.output].type;

        if (instruction.thunk != type->getSelectThunk() || ! type->isTriviallyCopyable())
            return false;

        const auto* comparison = findSingleUseProducer (instruction.inputs[0]);
        if (comparison == nullptr)
            return false;

        for (const auto& thunks : fused.comparisons)
        {
            if (comparison->thunk != thunks.compare)
                continue;

            const auto select = thunks.findSelect (type->getSize());
            if (select == nullptr)
                return false;

            instruction.thunk = select;
            instruction.inputs = { comparison->inputs[0], comparison->inputs[1], instruction.inputs[1], instruction.inputs[2] };
            instruction.state.reset();
            return true;
        }

        return false;
    }

    static const ExpressionFusedThunks& getFusedThunks()
    {
        static const ExpressionFusedThunks thunks = []
        {
            using Fused = ExpressionFusedThunks;

            const auto findBuiltin = [] (ExpressionOperator op, const ExpressionType& type) -> ExpressionThunk
            {
                const auto& builtins = ExpressionContext::getBuiltinFunctions();
                const auto it = builtins.find (Expression::getOperatorFunctionName (op));
                if (it == builtins.end())
                    return nullptr;

                for (const auto& function : it->second)
                {
                    if (function.parameterTypes == std::vector<const ExpressionType*> { &type, &type })
                        return function.thunk;
                }

                return nullptr;
            };

            Fused result;

            const auto addArithmetic = [&] (auto tag)
            {
                using T = typename decltype (tag)::type;
                const auto& type = *ExpressionType::getBuiltin<T>();

                result.arithmetics.push_back ({ findBuiltin (ExpressionOperator::multiply, type),
                                                findBuiltin (ExpressionOperator::add, type),
                                                findBuiltin (ExpressionOperator::subtract, type),
                                                &Fused::arithmetic<T, Fused::Arithmetic::multiplyAdd>,
                                                &Fused::arithmetic<T, Fused::Arithmetic::multiplySubtract>,
                                                &Fused::arithmetic<T, Fused::Arithmetic::negativeMultiplyAdd> });
            };

            const auto addComparison = [&] (auto tag, ExpressionOperator op, auto compare)
            {
                using T = typename decltype (tag)::type;
                using Compare = decltype (compare);

                result.comparisons.push_back ({ findBuiltin (op, *ExpressionType::getBuiltin<T>()),
                                                { { { 1, &Fused::compareSelect<Compare, T, Fused::Bytes<1>> },
                                                    { 4, &Fused::compareSelect<Compare, T, Fused::Bytes<4>> },
                                                    { 8, &Fused::compareSelect<Compare, T, Fused::Bytes<8>> },
                                                    { 16, &Fused::compareSelect<Compare, T, Fused::Bytes<16>> } } } });
            };

            const auto addComparisons = [&] (auto tag)
            {
                addComparison (tag, ExpressionOperator::equal, std::equal_to<>());
                addComparison (tag, ExpressionOperator::notEqual, std::not_equal_to<>());
                addComparison (tag, ExpressionOperator::less, std::less<>());
                addComparison (tag, ExpressionOperator::lessOrEqual, std::less_equal<>());
                addComparison (tag, ExpressionOperator::greater, std::greater<>());
                addComparison (tag, ExpressionOperator::greaterOrEqual, std::greater_equal<>());
            };

            addArithmetic (std::type_identity<float>());
            addArithmetic (std::type_identity<double>());
            addComparisons (std::type_identity<int>());
            addComparisons (std::type_identity<float>());
            addComparisons (std::type_identity<double>());

            jassert (std::all_of (result.arithmetics.begin(), result.arithmetics.end(), [] (const auto& thunks)
            {
                return thunks.multiply != nullptr && thunks.add != nullptr && thunks.subtract != nullptr;
            }));

            jassert (std::all_of (result.comparisons.begin(), result.comparisons.end(), [] (const auto& thunks)
            {
                return thunks.compare != nullptr;
            }));

            return result;
        }();

        return thunks;
    }

    //==============================================================================
    [[noreturn]] void fail (const Expression& e, const String& message) const
    {
        throw Error { message, e.getPosition() };
    }

    const ExpressionContext& context;
    Program& program;
    std::vector<std::pair<String, Value>> locals;
    std::unordered_map<String, size_t> localIndex;
    std::unordered_multimap<size_t, size_t> pureInstructions;
    std::unordered_multimap<size_t, int> constantRegisters;
    int scopeLocalsStart = -1;
    std::ptrdiff_t scopeOutputsStart = 0;
    std::unordered_map<int, Value> namedExpressionValues;
    std::vector<int> namedExpressionStack;
    const ExpressionType* expectedType = nullptr;
    int depth = 0;
    int currentStatement = -1;
};

//==============================================================================
CompiledExpression::CompiledExpression()
    : program (std::make_shared<Program>())
{
}

ResultValue<CompiledExpression> CompiledExpression::compile (StringRef text, const ExpressionContext& context)
{
    auto expression = Expression::parse (text);

    if (expression.failed())
        return makeResultValueFail (expression.getErrorMessage());

    return compile (expression.getReference(), context);
}

ResultValue<CompiledExpression> CompiledExpression::compile (const Expression& expression, const ExpressionContext& context)
{
    int failedStatement = -1;
    return compile (expression, context, failedStatement);
}

ResultValue<CompiledExpression> CompiledExpression::compile (const Expression& expression, const ExpressionContext& context, int& failedStatement)
{
    auto newProgram = std::make_shared<Program>();
    ExpressionCompiler compiler (context, *newProgram);

    failedStatement = -1;

    try
    {
        compiler.compileProgram (expression);
    }
    catch (const ExpressionCompiler::Error& error)
    {
        failedStatement = compiler.currentStatement;

        if (error.position.first <= 0)
            return makeResultValueFail (error.message);

        return makeResultValueFail (String (error.position.first) + ":" + String (error.position.second) + ": " + error.message);
    }

    CompiledExpression result;
    result.program = std::move (newProgram);
    return makeResultValueOk (std::move (result));
}

//==============================================================================
int CompiledExpression::getNumOutputs() const noexcept
{
    return (int) program->outputs.size();
}

const String& CompiledExpression::getOutputName (int index) const
{
    jassert (isPositiveAndBelow (index, getNumOutputs()));
    return program->outputs[(size_t) index].name;
}

const ExpressionType* CompiledExpression::getOutputType (int index) const
{
    return isPositiveAndBelow (index, getNumOutputs()) ? program->outputs[(size_t) index].type : nullptr;
}

int CompiledExpression::findOutput (StringRef name) const
{
    for (size_t i = 0; i < program->outputs.size(); ++i)
        if (program->outputs[i].name == name)
            return (int) i;

    return -1;
}

int CompiledExpression::getNumInputs() const noexcept
{
    return (int) program->inputs.size();
}

const String& CompiledExpression::getInputName (int index) const
{
    jassert (isPositiveAndBelow (index, getNumInputs()));
    return program->inputs[(size_t) index].name;
}

const ExpressionType* CompiledExpression::getInputType (int index) const
{
    return isPositiveAndBelow (index, getNumInputs()) ? program->inputs[(size_t) index].type : nullptr;
}

int CompiledExpression::findInput (StringRef name) const
{
    for (size_t i = 0; i < program->inputs.size(); ++i)
        if (program->inputs[i].name == name)
            return (int) i;

    return -1;
}

bool CompiledExpression::usesInput (int index) const
{
    return isPositiveAndBelow (index, getNumInputs()) && program->inputs[(size_t) index].reg >= 0;
}

//==============================================================================
bool CompiledExpression::isConstant() const noexcept
{
    return std::all_of (program->outputs.begin(), program->outputs.end(), [this] (const auto& output)
    {
        return program->registers[(size_t) output.reg].constant != nullptr;
    });
}

const void* CompiledExpression::findConstantOutput (int index, std::type_index type) const
{
    if (! isPositiveAndBelow (index, getNumOutputs()))
        return nullptr;

    const auto& output = program->outputs[(size_t) index];

    return output.type->getCppType() == type ? program->registers[(size_t) output.reg].constant.get() : nullptr;
}

bool CompiledExpression::isOutputConstant (int index) const
{
    return isPositiveAndBelow (index, getNumOutputs())
        && program->registers[(size_t) program->outputs[(size_t) index].reg].constant != nullptr;
}

bool CompiledExpression::isAllocationFree() const noexcept
{
    return std::all_of (program->registers.begin(), program->registers.end(), [] (const auto& reg)
    {
        return reg.type->isTriviallyCopyable();
    });
}

int CompiledExpression::getNumInstructions() const noexcept
{
    return (int) program->code.size();
}

} // namespace yup
