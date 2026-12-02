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
/**
    Functions written as expressions, which the expressions of a component tree call.

    A function is a name, parameters and one expression of them. It is no code of its own: where an
    expression calls it, the call is replaced by the expression of the function, with the arguments in
    place of the parameters. So a formula several bindings, style rules and drawings share is written
    once, and what it reads besides its parameters is read where it is called, as a token or a model.

    The functions are given to a component with attachTo(). Every expression compiled for that component
    or for one it holds calls them: PropertyExpression, DrawingStyle and through them the bindings, the
    handlers and the stylesheets. A `.yui` document does this with its `function` statements.

    @code
    PropertyFunctions::Ptr functions = new PropertyFunctions();
    functions->add ("decibels", { "level" }, "lerp (-60, 6, level)");
    functions->attachTo (editor);

    // Any expression under `editor` can now read `decibels (gain.value)`
    @endcode

    @see PropertyExpression, DrawingStyle, Expression::withReplacedCalls

    @tags{UI}
*/
class YUP_API PropertyFunctions final : public ReferenceCountedObject
{
public:
    //==============================================================================
    using Ptr = ReferenceCountedObjectPtr<PropertyFunctions>;

    //==============================================================================
    PropertyFunctions();
    ~PropertyFunctions() override;

    //==============================================================================
    /** Adds a function.

        @param name        The name it is called by. A function given the name of a built-in one is called in its place.
        @param parameters  The names its expression reads its arguments by.
        @param expression  What it is worth: one expression of the parameters, which may call the other functions.

        @return A failure for a name or a parameter that is no identifier, a name or a parameter given twice,
                and an expression that does not parse.
    */
    Result add (const String& name, const StringArray& parameters, const String& expression);

    /** Returns the names of the functions, in the order they were added. */
    const StringArray& getNames() const noexcept { return names; }

    /** Returns the parameters of a function, or nothing for a name that is none. */
    std::optional<StringArray> getParameters (const String& name) const;

    //==============================================================================
    /** Tells whether a text may call one of the functions: one of their names is written in it.

        It is a quick way to leave alone the expressions that call none.
    */
    bool mayBeCalledBy (const String& text) const;

    /** Returns an expression with its calls of the functions replaced by what the functions are made of.

        @return A failure for a call giving another number of arguments than the function takes, and for
                a function that calls itself, directly or through another.
    */
    ResultValue<Expression> inlineCalls (const Expression& expression) const;

    /** Returns a number no other set of functions has, which tells what was compiled with these from
        what was compiled with others.
    */
    uint64 getSerial() const noexcept { return serial; }

    //==============================================================================
    /** Gives the functions to a component: its expressions and those of what it holds call them.
        A component given functions of its own inside it has only those.
    */
    void attachTo (Component& component);

    /** Removes the functions a component was given. */
    static void detachFrom (Component& component);

    /** Returns the functions the expressions of a component call: the ones it was given or, failing
        that, the ones of the closest component it is in that was given some. A PopupMenu, which is
        shown outside of what it was opened from, has the ones of the component its stylesheet is of.
        May be nullptr.
    */
    static Ptr find (const Component& component);

    /** Returns the name of the property a component keeps the functions it was given in, which is told
        to change, as any property, when it is given others.
    */
    static const Identifier& getPropertyId();

private:
    struct Function
    {
        StringArray parameters;
        Expression expression;
    };

    Expression expand (const Expression& expression, StringArray& calling, String& error) const;
    static uint64 makeSerial() noexcept;
    static Ptr findAround (const Component& component);

    StringArray names;
    std::map<String, Function> functions;
    uint64 serial = 0;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PropertyFunctions)
};

} // namespace yup
