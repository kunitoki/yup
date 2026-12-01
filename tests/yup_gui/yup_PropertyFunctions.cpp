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

#include <yup_gui/yup_gui.h>
#include <yup_gui_markup/yup_gui_markup.h>

#include <gtest/gtest.h>

using namespace yup;

class PropertyFunctionsTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        ApplicationTheme::setGlobalTheme (new ApplicationTheme());

        functions = new PropertyFunctions();
    }

    void TearDown() override
    {
        ApplicationTheme::setGlobalTheme (oldTheme.get());
        oldTheme = nullptr;
    }

    String inlined (const String& text) const
    {
        const auto parsed = Expression::parse (text);
        EXPECT_TRUE (parsed.wasOk()) << parsed.getErrorMessage();

        const auto result = functions->inlineCalls (parsed.getReference());
        return result.wasOk() ? result.getReference().toString() : "error: " + result.getErrorMessage();
    }

    static var evaluate (Component& component, const String& text)
    {
        auto compiled = PropertyExpression::compile (component, text, ComponentProperty::Type::number);
        EXPECT_TRUE (compiled.wasOk()) << text << ": " << compiled.getErrorMessage();

        return compiled.wasOk() ? compiled.getReference()->evaluate() : var();
    }

    ApplicationTheme::Ptr oldTheme;
    PropertyFunctions::Ptr functions;
};

TEST_F (PropertyFunctionsTests, ACallGivesWayToWhatTheFunctionIsMadeOf)
{
    ASSERT_TRUE (functions->add ("twice", { "x" }, "x * 2").wasOk());
    ASSERT_TRUE (functions->add ("span", { "low", "high" }, "high - low").wasOk());
    ASSERT_TRUE (functions->add ("spread", { "v" }, "twice (span (v.x, v.y))").wasOk());
    ASSERT_TRUE (functions->add ("unit", {}, "0.5").wasOk());

    EXPECT_EQ (functions->getNames(), StringArray ({ "twice", "span", "spread", "unit" }));
    EXPECT_EQ (functions->getParameters ("span"), std::make_optional (StringArray ({ "low", "high" })));
    EXPECT_FALSE (functions->getParameters ("missing").has_value());

    EXPECT_EQ (inlined ("twice (a + 1)"), String ("(a + 1) * 2"));
    EXPECT_EQ (inlined ("twice (twice (a)) + sin (a)"), String ("a * 2 * 2 + sin (a)"));

    // The arguments take the place of the parameters all at once, whatever their names
    EXPECT_EQ (inlined ("span (high, low)"), String ("low - high"));

    // A function calls the others, and reads the members of what it is given
    EXPECT_EQ (inlined ("spread (knob.range)"), String ("(knob.range.y - knob.range.x) * 2"));
    EXPECT_EQ (inlined ("unit() + 1"), String ("0.5 + 1"));

    // What calls none is left as it is
    EXPECT_TRUE (functions->mayBeCalledBy ("1 + twice (2)"));
    EXPECT_FALSE (functions->mayBeCalledBy ("1 + sin (2)"));
    EXPECT_EQ (inlined ("max (a, b)"), String ("max (a, b)"));
}

TEST_F (PropertyFunctionsTests, TellsWhatIsWrongWithAFunctionAndWithACall)
{
    ASSERT_TRUE (functions->add ("twice", { "x" }, "x * 2").wasOk());

    EXPECT_EQ (functions->add ("twice", { "y" }, "y").getErrorMessage(), String ("The function 'twice' is declared more than once"));
    EXPECT_EQ (functions->add ("2x", {}, "1").getErrorMessage(), String ("'2x' is not a name for a function"));
    EXPECT_EQ (functions->add ("f", { "a", "a" }, "a").getErrorMessage(), String ("The parameter 'a' of 'f' is declared more than once"));
    EXPECT_EQ (functions->add ("f", { "a.b" }, "1").getErrorMessage(), String ("'a.b' is not a name for a parameter of 'f'"));
    EXPECT_TRUE (functions->add ("f", { "a" }, "a +").getErrorMessage().startsWith ("f: "));
    EXPECT_EQ (functions->add ("f", { "a" }, "a; b").getErrorMessage(), String ("f: unexpected text after the expression"));

    EXPECT_EQ (inlined ("twice (1, 2)"), String ("error: 'twice' takes 1 argument, not 2"));

    // A function calling itself, on its own or through another, has no end
    ASSERT_TRUE (functions->add ("ping", { "n" }, "pong (n) + 1").wasOk());
    ASSERT_TRUE (functions->add ("pong", { "n" }, "ping (n) + 1").wasOk());
    EXPECT_EQ (inlined ("ping (1)"), String ("error: The function 'ping' calls itself"));
}

TEST_F (PropertyFunctionsTests, TheExpressionsOfAComponentCallTheFunctionsItOrAParentIsGiven)
{
    ASSERT_TRUE (functions->add ("twice", { "x" }, "x * 2").wasOk());
    ASSERT_TRUE (functions->add ("wide", { "by" }, "width * by").wasOk());

    Component parent, child, other;
    parent.addChildComponent (child);
    child.setSize ({ 40.0f, 10.0f });

    EXPECT_EQ (PropertyFunctions::find (child), nullptr);
    EXPECT_TRUE (PropertyExpression::compile (child, "twice (4)", ComponentProperty::Type::number).failed());

    functions->attachTo (parent);
    EXPECT_EQ (PropertyFunctions::find (child), functions);
    EXPECT_EQ (PropertyFunctions::find (other), nullptr);

    EXPECT_DOUBLE_EQ (static_cast<double> (evaluate (child, "twice (4) + 1")), 9.0);

    // What a function reads besides its parameters is read where it is called
    EXPECT_DOUBLE_EQ (static_cast<double> (evaluate (child, " wide (twice (2)) ")), 160.0);

    EXPECT_EQ (PropertyExpression::compile (child, "twice (1, 2)", ComponentProperty::Type::number).getErrorMessage(), String ("'twice' takes 1 argument, not 2"));

    // The same text is another expression under other functions
    PropertyFunctions::Ptr others = new PropertyFunctions();
    ASSERT_TRUE (others->add ("twice", { "x" }, "x * 20").wasOk());
    others->attachTo (other);

    EXPECT_DOUBLE_EQ (static_cast<double> (evaluate (other, "twice (4) + 1")), 81.0);
    EXPECT_DOUBLE_EQ (static_cast<double> (evaluate (child, "twice (4) + 1")), 9.0);

    // The closest ones are the ones of a component
    others->attachTo (child);
    EXPECT_DOUBLE_EQ (static_cast<double> (evaluate (child, "twice (4) + 1")), 81.0);

    PropertyFunctions::detachFrom (child);
    PropertyFunctions::detachFrom (parent);
    EXPECT_EQ (PropertyFunctions::find (child), nullptr);
}

TEST_F (PropertyFunctionsTests, ADrawingCallsTheFunctionsOfItsComponent)
{
    const auto parsed = YuiParser::parse (R"yui(
        drawing Bar { let level: half (bounds.width); rect { bounds: rect (0, 0, half (level), 4); fill: #ffffff; } }
        )yui");
    ASSERT_TRUE (parsed.wasOk()) << parsed.diagnostics.front().toString();

    const auto drawing = parsed.document.getChildWithName ("drawing");

    Component bare, component;
    bare.setSize ({ 80.0f, 10.0f });
    component.setSize ({ 80.0f, 10.0f });

    EXPECT_TRUE (DrawingStyle::create (bare, drawing).failed());

    ASSERT_TRUE (functions->add ("half", { "x" }, "x / 2").wasOk());
    functions->attachTo (component);

    auto style = DrawingStyle::create (component, drawing);
    ASSERT_TRUE (style.wasOk()) << style.getErrorMessage();

    const auto measured = style.getReference()->measureElements (component);
    ASSERT_FALSE (measured.empty());
    EXPECT_FLOAT_EQ (measured.back().bounds.getWidth(), 20.0f);

    // The drawing compiled with these functions is not the one of a component with others, or with none
    EXPECT_TRUE (DrawingStyle::create (bare, drawing).failed());

    PropertyFunctions::Ptr others = new PropertyFunctions();
    ASSERT_TRUE (others->add ("half", { "x" }, "x / 4").wasOk());
    others->attachTo (bare);

    auto otherStyle = DrawingStyle::create (bare, drawing);
    ASSERT_TRUE (otherStyle.wasOk()) << otherStyle.getErrorMessage();
    EXPECT_FLOAT_EQ (otherStyle.getReference()->measureElements (bare).back().bounds.getWidth(), 5.0f);
}
