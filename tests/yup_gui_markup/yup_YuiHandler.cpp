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

#include <yup_gui_widgets/yup_gui_widgets.h>
#include <yup_gui_markup/yup_gui_markup.h>
#include <yup_gui_markup/markup/yup_YuiHandler.h>

#include <gtest/gtest.h>

using namespace yup;

class YuiHandlerTests : public ::testing::Test
{
protected:
};

TEST_F (YuiHandlerTests, ParsesSingleCallArrowParametersAndCallBlocks)
{
    const auto single = YuiHandler::parse ("action (\"save\", 1 + 2)");
    ASSERT_TRUE (single.wasOk()) << single.getErrorMessage();
    EXPECT_TRUE (single.getReference().argumentNames.isEmpty());
    ASSERT_EQ (single.getReference().statements.size(), 1u);
    EXPECT_TRUE (single.getReference().statements[0].call.target.isEmpty());
    EXPECT_EQ (single.getReference().statements[0].call.name, "action");
    EXPECT_EQ (single.getReference().statements[0].call.arguments.size(), 2u);

    const auto arrow = YuiHandler::parse ("(value) => root.onChanged (value * 2.0)");
    ASSERT_TRUE (arrow.wasOk()) << arrow.getErrorMessage();
    EXPECT_EQ (arrow.getReference().argumentNames, StringArray ({ "value" }));
    ASSERT_EQ (arrow.getReference().statements.size(), 1u);
    EXPECT_EQ (arrow.getReference().statements[0].call.target, "root");
    EXPECT_EQ (arrow.getReference().statements[0].call.name, "onChanged");
    EXPECT_EQ (arrow.getReference().statements[0].call.arguments.size(), 1u);

    const auto block = YuiHandler::parse ("(index, label) => { action (\"pick\", label); bus.select (index); }");
    ASSERT_TRUE (block.wasOk()) << block.getErrorMessage();
    EXPECT_EQ (block.getReference().argumentNames, StringArray ({ "index", "label" }));
    ASSERT_EQ (block.getReference().statements.size(), 2u);
    EXPECT_EQ (block.getReference().statements[0].call.name, "action");
    EXPECT_EQ (block.getReference().statements[1].call.target, "bus");
    EXPECT_EQ (block.getReference().statements[1].call.name, "select");

    const auto empty = YuiHandler::parse ("(a) => { }");
    ASSERT_TRUE (empty.wasOk()) << empty.getErrorMessage();
    EXPECT_TRUE (empty.getReference().statements.empty());
}

TEST_F (YuiHandlerTests, TakesCommentsWhereverTheParserDoes)
{
    // What the parser accepts as a handler is kept as it is written, comments included
    const auto parsed = YuiParser::parse ("Slider { onValueChanged: (v /* the value */) /* then */ => // the call\n action (\"set\", v); }");
    ASSERT_TRUE (parsed.wasOk()) << DataTreeDiagnostic::join (parsed.diagnostics);

    const auto arrow = YuiHandler::parse (parsed.document.getChild (0).getProperty ("onValueChanged").toString());
    ASSERT_TRUE (arrow.wasOk()) << arrow.getErrorMessage();
    EXPECT_EQ (arrow.getReference().argumentNames, StringArray ({ "v" }));
    ASSERT_EQ (arrow.getReference().statements.size(), 1u);
    EXPECT_EQ (arrow.getReference().statements[0].call.name, "action");
    EXPECT_EQ (arrow.getReference().statements[0].call.arguments.size(), 2u);

    const auto block = YuiHandler::parse ("(index, /* the text */ label) /* then */ => /* both */ { action (\"pick\", label); /* and */ bus.select (index); }");
    ASSERT_TRUE (block.wasOk()) << block.getErrorMessage();
    EXPECT_EQ (block.getReference().argumentNames, StringArray ({ "index", "label" }));
    ASSERT_EQ (block.getReference().statements.size(), 2u);
    EXPECT_EQ (block.getReference().statements[1].call.name, "select");

    // A parenthesis that starts no names is not taken for them
    EXPECT_TRUE (YuiHandler::parse ("(a b) => action (a)").failed());
}

TEST_F (YuiHandlerTests, ParsesConditionsWithTheStatementsOfEachSide)
{
    const auto parsed = YuiHandler::parse ("(e) => if (e.right) { take (); action (\"menu\"); } else if (e.alt) set (root.value, 0.5); else drag (root.value);");
    ASSERT_TRUE (parsed.wasOk()) << parsed.getErrorMessage();

    const auto& statements = parsed.getReference().statements;
    ASSERT_EQ (statements.size(), 1u);
    ASSERT_TRUE (statements[0].condition.has_value());
    EXPECT_EQ (statements[0].condition->toString(), "e.right");

    ASSERT_EQ (statements[0].then.size(), 2u);
    EXPECT_EQ (statements[0].then[0].call.name, "take");
    EXPECT_EQ (statements[0].then[1].call.name, "action");

    // An `else if` is a condition in the other side of the first
    ASSERT_EQ (statements[0].otherwise.size(), 1u);
    const auto& second = statements[0].otherwise[0];
    ASSERT_TRUE (second.condition.has_value());
    ASSERT_EQ (second.then.size(), 1u);
    EXPECT_EQ (second.then[0].call.name, "set");
    ASSERT_EQ (second.otherwise.size(), 1u);
    EXPECT_EQ (second.otherwise[0].call.name, "drag");

    // A condition among the calls of a block, and one with no other side
    const auto block = YuiHandler::parse ("{ action (\"a\"); if (x > 1) action (\"b\"); action (\"c\"); }");
    ASSERT_TRUE (block.wasOk()) << block.getErrorMessage();
    ASSERT_EQ (block.getReference().statements.size(), 3u);
    EXPECT_FALSE (block.getReference().statements[0].condition.has_value());
    EXPECT_TRUE (block.getReference().statements[1].condition.has_value());
    EXPECT_TRUE (block.getReference().statements[1].otherwise.empty());
    EXPECT_EQ (block.getReference().statements[2].call.name, "action");

    // A name starting as a keyword is no keyword
    const auto named = YuiHandler::parse ("iffy.onDone ()");
    ASSERT_TRUE (named.wasOk()) << named.getErrorMessage();
    EXPECT_EQ (named.getReference().statements[0].call.target, "iffy");
}

TEST_F (YuiHandlerTests, RejectsMalformedHandlerSyntax)
{
    EXPECT_TRUE (YuiHandler::parse ("").failed());
    EXPECT_TRUE (YuiHandler::parse ("notACall").failed());
    EXPECT_TRUE (YuiHandler::parse ("(a, a) => action (a)").failed());
    EXPECT_TRUE (YuiHandler::parse ("(a) => { notACall; }").failed());
    EXPECT_TRUE (YuiHandler::parse ("action (1) extra").failed());
    EXPECT_TRUE (YuiHandler::parse ("if e.right take ()").failed());
    EXPECT_TRUE (YuiHandler::parse ("if (e.right take ()").failed());
    EXPECT_TRUE (YuiHandler::parse ("if (e.right) notACall;").failed());
    EXPECT_TRUE (YuiHandler::parse ("if (e.right) take () else pass ()").failed());
    EXPECT_TRUE (YuiHandler::parse ("{ action (1);").failed());
}

TEST_F (YuiHandlerTests, HandlerArgumentsExposeSignalValuesByNameAndPropertyWatcherFiresOnChanges)
{
    YuiHandlerArguments args (
        { "index", "title" },
        { ComponentSignal::Argument { .name = Identifier ("idx"), .type = ComponentProperty::Type::integer },
          ComponentSignal::Argument { .name = Identifier ("name"), .type = ComponentProperty::Type::string } });

    args.setValues ({ 3, "Preset A" });
    EXPECT_EQ (static_cast<int> (args.getProperty (Identifier ("index"))), 3);
    EXPECT_EQ (args.getProperty (Identifier ("title")).toString(), "Preset A");

    Slider slider (Slider::LinearHorizontal);
    slider.setRange (0.0, 10.0, 0.0);

    Array<double> observed;
    {
        YuiPropertyWatcher watcher (slider, Identifier ("value"), [&] (const Array<var>& values)
        {
            ASSERT_EQ (values.size(), 1);
            observed.add (static_cast<double> (values[0]));
        });

        slider.setValue (4.5, dontSendNotification);
        slider.setValue (7.0, dontSendNotification);
    }

    // After watcher destruction, subsequent changes are ignored cleanly
    slider.setValue (9.0, dontSendNotification);
    ASSERT_EQ (observed.size(), 2);
    EXPECT_DOUBLE_EQ (observed[0], 4.5);
    EXPECT_DOUBLE_EQ (observed[1], 7.0);
}
