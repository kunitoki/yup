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
/** Native routine executed by a CompiledExpression instruction.

    It processes @p numRows rows at once: every argument points to @p numRows
    contiguous values of the argument type, and @p output points to @p numRows
    already constructed values of the result type, which must be assigned.

    @param state    Opaque per-function state (for example the stored callable).
    @param output   The destination lanes.
    @param args     One pointer to the lanes of each argument.
    @param numRows  The number of rows to process.

    @see ExpressionContext::addFunction
*/
using ExpressionThunk = void (*) (const void* state, void* output, const void* const* args, int numRows);

//==============================================================================
/** View of an array: an input bound to an ExpressionState, or the values of an array written
    `[a, b, ...]` in an expression.

    Arrays are read-only for expressions, indexing is clamped to the valid range.

    @see ExpressionContext::addArray, ExpressionState::bindArray
*/
template <class T>
struct ExpressionArrayView
{
    const T* data = nullptr;
    int size = 0;
};

//==============================================================================
/** Describes a value type known to the expression language.

    Built-in types are `bool`, `int` (int32), `float`, `double` and `string` (yup::String).
    Custom C++ types are registered through ExpressionContext::addType, which returns an
    ExpressionTypeBuilder used to describe constructors, members, methods, operators and
    conversions.

    Registered types must be default constructible and copy assignable. Values of types that
    are not trivially copyable (like `string`) are supported, but evaluating programs that use
    them may allocate.

    @see ExpressionContext, ExpressionTypeBuilder

    @tags{Core}
*/
class YUP_API ExpressionType
{
public:
    //==============================================================================
    /** Creates a type descriptor for the C++ type T. */
    template <class T>
    static std::shared_ptr<ExpressionType> create (const String& name)
    {
        static_assert (std::is_default_constructible_v<T> && std::is_copy_assignable_v<T>,
                       "Expression types must be default constructible and copy assignable");

        auto type = std::shared_ptr<ExpressionType> (new ExpressionType (name, typeid (T), sizeof (T), alignof (T)));
        type->triviallyCopyable = std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>;
        type->constructFunction = &Operations<T>::construct;
        type->destroyFunction = &Operations<T>::destroy;
        type->copyFunction = &Operations<T>::copy;
        type->cloneFunction = &Operations<T>::clone;
        type->selectThunk = &Operations<T>::select;

        if constexpr (std::is_trivially_copyable_v<T>)
            type->equalsFunction = &Operations<T>::equalBytes;
        else if constexpr (std::equality_comparable<T>)
            type->equalsFunction = &Operations<T>::equal;

        return type;
    }

    /** Creates the array type descriptor for arrays of the given element type. */
    template <class T>
    static std::shared_ptr<ExpressionType> createArray (const ExpressionType& elementType)
    {
        jassert (elementType.is<T>());

        auto type = create<ExpressionArrayView<T>> (elementType.getName() + "[]");
        type->elementType = &elementType;
        type->indexThunk = &ArrayOperations<T>::index;
        type->lengthThunk = &ArrayOperations<T>::length;
        type->makeThunk = &ArrayOperations<T>::make;

        if constexpr (std::equality_comparable<T>)
            type->findThunk = &ArrayOperations<T>::find;

        if constexpr (std::is_arithmetic_v<T> && ! std::is_same_v<T, bool>)
        {
            type->sampleThunk = &NumericArrayOperations<T>::sample;
            type->rangeMinThunk = &NumericArrayOperations<T>::rangeMin;
            type->rangeMaxThunk = &NumericArrayOperations<T>::rangeMax;
            type->sumThunk = &NumericArrayOperations<T>::sum;
            type->meanThunk = &NumericArrayOperations<T>::mean;
            type->joinThunk = &ArrayOperations<T>::join;
        }
        else if constexpr (std::is_same_v<T, String>)
        {
            type->joinThunk = &ArrayOperations<T>::join;
        }

        return type;
    }

    //==============================================================================
    /** The built-in `bool` type. */
    static const ExpressionType& boolType();
    /** The built-in `int` type (32 bit signed integer). */
    static const ExpressionType& intType();
    /** The built-in `float` type (32 bit floating point). */
    static const ExpressionType& floatType();
    /** The built-in `double` type (64 bit floating point). */
    static const ExpressionType& doubleType();
    /** The built-in `string` type (yup::String). */
    static const ExpressionType& stringType();

    /** Returns the built-in type matching the C++ type T, or nullptr if T is not a built-in type. */
    template <class T>
    static const ExpressionType* getBuiltin() noexcept
    {
        if constexpr (std::is_same_v<T, bool>)
            return &boolType();
        else if constexpr (std::is_same_v<T, int>)
            return &intType();
        else if constexpr (std::is_same_v<T, float>)
            return &floatType();
        else if constexpr (std::is_same_v<T, double>)
            return &doubleType();
        else if constexpr (std::is_same_v<T, String>)
            return &stringType();
        else
            return nullptr;
    }

    /** Returns the built-in type with the given name, or nullptr. */
    static const ExpressionType* findBuiltin (StringRef name) noexcept;

    //==============================================================================
    /** Returns the name used for this type in expressions and error messages. */
    const String& getName() const noexcept { return name; }

    /** Returns the C++ type this descriptor refers to. */
    std::type_index getCppType() const noexcept { return cppType; }

    /** Returns true if this descriptor refers to the C++ type T. */
    template <class T>
    bool is() const noexcept
    {
        return cppType == std::type_index (typeid (T));
    }

    /** Returns the size in bytes of a single value. */
    size_t getSize() const noexcept { return size; }

    /** Returns the alignment in bytes of a single value. */
    size_t getAlignment() const noexcept { return alignment; }

    /** Returns true if values can be copied with memcpy and never allocate. */
    bool isTriviallyCopyable() const noexcept { return triviallyCopyable; }

    /** Returns true for the built-in `bool`, `int`, `float` and `double` types. */
    bool isNumeric() const noexcept;

    /** Returns the element type for array types, nullptr otherwise. */
    const ExpressionType* getElementType() const noexcept { return elementType; }

    /** Returns the component names declared for swizzling, empty if none.
        @see ExpressionTypeBuilder::components
    */
    const StringArray& getComponentNames() const noexcept { return componentNames; }

    //==============================================================================
    /** Default constructs @p count consecutive values in uninitialised memory. */
    void construct (void* destination, int count) const { constructFunction (destination, count); }

    /** Destroys @p count consecutive values. */
    void destroy (void* destination, int count) const { destroyFunction (destination, count); }

    /** Assigns @p count values, using the given byte strides (a source stride of 0 broadcasts a single value). */
    void copy (void* destination, size_t destinationStride, const void* source, size_t sourceStride, int count) const
    {
        copyFunction (destination, destinationStride, source, sourceStride, count);
    }

    /** Assigns @p count independent copies of @p source to @p destination before mutating @p destination in place. */
    void clone (void* destination, const void* source, int count) const
    {
        cloneFunction (cloneState.get(), destination, source, count);
    }

    /** Returns true if two values are known to be interchangeable.

        Trivially copyable values are compared bitwise (so `0.0` and `-0.0` differ), other values with
        their `operator==` when they have one. Returns false when values can't be compared.
    */
    bool areEqual (const void* a, const void* b) const { return equalsFunction != nullptr && equalsFunction (a, b); }

    /** Allocates and default constructs @p count consecutive values, owned by the returned pointer. */
    std::shared_ptr<void> createValue (int count = 1) const;

    /** Returns the text of a number as `%s` of `format` and `join` print it: a whole number in
        full, any other with six significant digits.
    */
    static String formatNumber (double value);

    /** Returns the thunk implementing `condition ? a : b` for this type. */
    ExpressionThunk getSelectThunk() const noexcept { return selectThunk; }

    /** Returns the thunk implementing `array[index]` for array types. */
    ExpressionThunk getIndexThunk() const noexcept { return indexThunk; }

    /** Returns the thunk implementing `len (array)` for array types. */
    ExpressionThunk getLengthThunk() const noexcept { return lengthThunk; }

    /** Returns the thunk implementing `sample (array, position)` for arrays of numbers, nullptr for any other type.

        The position goes from 0 at the first value to 1 at the last one, and the value there is
        interpolated between the two around it, as a `float`.
    */
    ExpressionThunk getSampleThunk() const noexcept { return sampleThunk; }

    /** Returns the thunk implementing `min (array, from, to)` for arrays of numbers, nullptr for any other type.

        The result is the smallest of the values from the index `from` up to `to`, which is left out.
    */
    ExpressionThunk getRangeMinThunk() const noexcept { return rangeMinThunk; }

    /** Returns the thunk implementing `max (array, from, to)` for arrays of numbers, nullptr for any other type.

        The result is the largest of the values from the index `from` up to `to`, which is left out.
    */
    ExpressionThunk getRangeMaxThunk() const noexcept { return rangeMaxThunk; }

    /** Returns the thunk implementing `sum (array)` for arrays of numbers, nullptr for any other type.

        The result is of the type of the values, 0 for an empty array. Integers wrap as they do when added.
    */
    ExpressionThunk getSumThunk() const noexcept { return sumThunk; }

    /** Returns the thunk implementing `mean (array)` for arrays of numbers, nullptr for any other type.

        The result is a `float`, 0 for an empty array.
    */
    ExpressionThunk getMeanThunk() const noexcept { return meanThunk; }

    /** Returns the thunk implementing `indexOf (array, value)` for arrays of values that compare, nullptr for any other type.

        The result is the index of the first value equal to the one given, -1 when there is none.
    */
    ExpressionThunk getFindThunk() const noexcept { return findThunk; }

    /** Returns the thunk implementing `join (array, separator)` for arrays of numbers and of strings, nullptr for any other type.

        The result is a `string`: the values, numbers as formatNumber() writes them, with the separator between them.
    */
    ExpressionThunk getJoinThunk() const noexcept { return joinThunk; }

    /** Returns the thunk implementing `[a, b, ...]` for array types.

        Its state is the number of values, an `int`. Its arguments are the values, followed by the
        memory it stores them in for the arrays to view: as many elements as values for every row.
    */
    ExpressionThunk getMakeThunk() const noexcept { return makeThunk; }

private:
    //==============================================================================
    template <class T>
    struct Operations
    {
        static void construct (void* destination, int count)
        {
            std::uninitialized_value_construct_n (static_cast<T*> (destination), count);
        }

        static void destroy (void* destination, int count)
        {
            std::destroy_n (static_cast<T*> (destination), count);
        }

        static void copy (void* destination, size_t destinationStride, const void* source, size_t sourceStride, int count)
        {
            auto* d = static_cast<uint8*> (destination);
            auto* s = static_cast<const uint8*> (source);

            for (int i = 0; i < count; ++i)
                *reinterpret_cast<T*> (d + (size_t) i * destinationStride) = *reinterpret_cast<const T*> (s + (size_t) i * sourceStride);
        }

        static void clone (const void*, void* destination, const void* source, int count)
        {
            auto* d = static_cast<T*> (destination);
            const auto* s = static_cast<const T*> (source);

            for (int i = 0; i < count; ++i)
                d[i] = s[i];
        }

        static bool equalBytes (const void* a, const void* b)
        {
            return std::memcmp (a, b, sizeof (T)) == 0;
        }

        static bool equal (const void* a, const void* b)
        {
            return *static_cast<const T*> (a) == *static_cast<const T*> (b);
        }

        static void select (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<T*> (output);
            auto* condition = static_cast<const bool*> (args[0]);
            auto* a = static_cast<const T*> (args[1]);
            auto* b = static_cast<const T*> (args[2]);

            for (int i = 0; i < numRows; ++i)
                result[i] = condition[i] ? a[i] : b[i];
        }
    };

    template <class T>
    struct ArrayOperations
    {
        static void index (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<T*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);
            auto* indices = static_cast<const int*> (args[1]);

            for (int i = 0; i < numRows; ++i)
                result[i] = arrays[i].size > 0 ? arrays[i].data[jlimit (0, arrays[i].size - 1, indices[i])] : T();
        }

        static void length (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<int*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);

            for (int i = 0; i < numRows; ++i)
                result[i] = arrays[i].size;
        }

        static void make (const void* state, void* output, const void* const* args, int numRows)
        {
            const auto count = *static_cast<const int*> (state);
            auto* result = static_cast<ExpressionArrayView<T>*> (output);
            auto* elements = const_cast<T*> (static_cast<const T*> (args[count]));

            for (int row = 0; row < numRows; ++row, elements += count)
            {
                for (int i = 0; i < count; ++i)
                    elements[i] = static_cast<const T*> (args[i])[row];

                result[row] = { elements, count };
            }
        }

        static void find (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<int*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);
            auto* values = static_cast<const T*> (args[1]);

            for (int i = 0; i < numRows; ++i)
            {
                const auto* first = arrays[i].data;
                const auto* last = first + jmax (0, arrays[i].size);
                const auto* found = std::find (first, last, values[i]);

                result[i] = found != last ? static_cast<int> (found - first) : -1;
            }
        }

        static void join (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<String*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);
            auto* separators = static_cast<const String*> (args[1]);

            for (int i = 0; i < numRows; ++i)
            {
                String joined;

                for (int index = 0; index < arrays[i].size; ++index)
                {
                    if (index > 0)
                        joined << separators[i];

                    if constexpr (std::is_same_v<T, String>)
                        joined << arrays[i].data[index];
                    else
                        joined << formatNumber (static_cast<double> (arrays[i].data[index]));
                }

                result[i] = std::move (joined);
            }
        }
    };

    /* What is read of an array of numbers at once: a value between two of them, and the extreme of a range.
       An empty array gives zero, and what is asked outside the array is read at its ends. */
    template <class T>
    struct NumericArrayOperations
    {
        static void sample (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<float*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);
            auto* positions = static_cast<const float*> (args[1]);

            for (int i = 0; i < numRows; ++i)
            {
                const auto& array = arrays[i];

                if (array.size <= 0)
                {
                    result[i] = 0.0f;
                    continue;
                }

                // A position that is not a number reads the first value
                const auto position = positions[i] > 0.0f ? jmin (positions[i], 1.0f) * static_cast<float> (array.size - 1) : 0.0f;
                const auto lower = jmin (static_cast<int> (position), array.size - 1);
                const auto upper = jmin (lower + 1, array.size - 1);
                const auto lowerValue = static_cast<float> (array.data[lower]);

                result[i] = lowerValue + (static_cast<float> (array.data[upper]) - lowerValue) * (position - static_cast<float> (lower));
            }
        }

        static void sum (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<T*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);

            for (int i = 0; i < numRows; ++i)
            {
                T total {};

                for (int index = 0; index < arrays[i].size; ++index)
                {
                    // Integers wrap, as the ones an expression adds do
                    if constexpr (std::is_integral_v<T>)
                        total = static_cast<T> (static_cast<std::make_unsigned_t<T>> (total) + static_cast<std::make_unsigned_t<T>> (arrays[i].data[index]));
                    else
                        total += arrays[i].data[index];
                }

                result[i] = total;
            }
        }

        static void mean (const void*, void* output, const void* const* args, int numRows)
        {
            auto* result = static_cast<float*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);

            for (int i = 0; i < numRows; ++i)
            {
                double total = 0.0;

                for (int index = 0; index < arrays[i].size; ++index)
                    total += static_cast<double> (arrays[i].data[index]);

                result[i] = arrays[i].size > 0 ? static_cast<float> (total / static_cast<double> (arrays[i].size)) : 0.0f;
            }
        }

        static void rangeMin (const void*, void* output, const void* const* args, int numRows)
        {
            findExtremes (output, args, numRows, [] (T value, T best) { return value < best; });
        }

        static void rangeMax (const void*, void* output, const void* const* args, int numRows)
        {
            findExtremes (output, args, numRows, [] (T value, T best) { return value > best; });
        }

        template <class IsBetter>
        static void findExtremes (void* output, const void* const* args, int numRows, IsBetter&& isBetter)
        {
            auto* result = static_cast<T*> (output);
            auto* arrays = static_cast<const ExpressionArrayView<T>*> (args[0]);
            auto* starts = static_cast<const int*> (args[1]);
            auto* ends = static_cast<const int*> (args[2]);

            for (int i = 0; i < numRows; ++i)
            {
                const auto& array = arrays[i];

                if (array.size <= 0)
                {
                    result[i] = T();
                    continue;
                }

                // A range always holds the value it starts at, so one narrower than a value still reads it
                const auto first = jlimit (0, array.size - 1, starts[i]);
                const auto last = jlimit (first + 1, array.size, ends[i]);
                auto best = array.data[first];

                for (int index = first + 1; index < last; ++index)
                {
                    if (isBetter (array.data[index], best))
                        best = array.data[index];
                }

                result[i] = best;
            }
        }
    };

    ExpressionType (const String& typeName, const std::type_info& type, size_t typeSize, size_t typeAlignment);

    template <class>
    friend class ExpressionTypeBuilder;

    String name;
    std::type_index cppType;
    size_t size = 0, alignment = 0;
    bool triviallyCopyable = false;
    void (*constructFunction) (void*, int) = nullptr;
    void (*destroyFunction) (void*, int) = nullptr;
    void (*copyFunction) (void*, size_t, const void*, size_t, int) = nullptr;
    void (*cloneFunction) (const void*, void*, const void*, int) = nullptr;
    std::shared_ptr<const void> cloneState;
    bool (*equalsFunction) (const void*, const void*) = nullptr;
    ExpressionThunk selectThunk = nullptr;
    ExpressionThunk indexThunk = nullptr;
    ExpressionThunk lengthThunk = nullptr;
    ExpressionThunk makeThunk = nullptr;
    ExpressionThunk sampleThunk = nullptr;
    ExpressionThunk rangeMinThunk = nullptr;
    ExpressionThunk rangeMaxThunk = nullptr;
    ExpressionThunk sumThunk = nullptr;
    ExpressionThunk meanThunk = nullptr;
    ExpressionThunk findThunk = nullptr;
    ExpressionThunk joinThunk = nullptr;
    const ExpressionType* elementType = nullptr;
    StringArray componentNames;

    YUP_DECLARE_NON_COPYABLE (ExpressionType)
};

} // namespace yup
