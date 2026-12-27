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
#include <yup_gui_widgets/yup_gui_widgets.h>

#include <gtest/gtest.h>

using namespace yup;

class StyleSelectorTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        theme = new ApplicationTheme();
        ApplicationTheme::setGlobalTheme (theme);
    }

    void TearDown() override
    {
        ApplicationTheme::setGlobalTheme (oldTheme.get());
        theme = nullptr;
        oldTheme = nullptr;
    }

    static StyleSelector parse (const String& text)
    {
        auto parsed = StyleSelector::parse (text);
        EXPECT_FALSE (parsed.failed()) << parsed.getErrorMessage();
        return parsed.wasOk() ? parsed.getReference() : StyleSelector {};
    }

    ApplicationTheme::Ptr theme;
    ApplicationTheme::Ptr oldTheme;
};

TEST_F (StyleSelectorTests, MatchesTypeAndBaseTypes)
{
    Slider slider (Slider::LinearHorizontal, "slider");

    EXPECT_TRUE (parse ("Slider").matches (slider));
    EXPECT_TRUE (parse ("Component").matches (slider));
    EXPECT_TRUE (parse ("*").matches (slider));
    EXPECT_FALSE (parse ("TextButton").matches (slider));
}

TEST_F (StyleSelectorTests, MatchesIdentifierAndClasses)
{
    Component component ("panel");
    component.addStyleClass (Identifier ("dark"));

    EXPECT_TRUE (parse ("#panel").matches (component));
    EXPECT_TRUE (parse (".dark").matches (component));
    EXPECT_TRUE (parse ("Component#panel.dark").matches (component));
    EXPECT_FALSE (parse (".light").matches (component));

    component.removeStyleClass (Identifier ("dark"));
    EXPECT_FALSE (parse (".dark").matches (component));
}

TEST_F (StyleSelectorTests, MatchesPseudoClasses)
{
    Component component ("panel");

    EXPECT_TRUE (parse ("Component:enabled").matches (component));
    EXPECT_FALSE (parse ("Component:disabled").matches (component));

    component.setEnabled (false);

    EXPECT_TRUE (parse ("Component:disabled").matches (component));
    EXPECT_FALSE (parse ("Component:enabled").matches (component));
}

TEST_F (StyleSelectorTests, MatchesAttributeSelectors)
{
    Component component ("panel");
    component.setProperty (Identifier ("title"), "hello");

    EXPECT_TRUE (parse ("[title]").matches (component));
    EXPECT_TRUE (parse ("[title=\"hello\"]").matches (component));
    EXPECT_TRUE (parse ("[title!=\"other\"]").matches (component));
    EXPECT_FALSE (parse ("[title=\"other\"]").matches (component));
    EXPECT_TRUE (parse ("[focusDirection=FocusDirection.inherit]").matches (component));
    EXPECT_FALSE (parse ("[focusDirection=inherit]").matches (component));
    EXPECT_FALSE (parse ("[focusDirection!=Direction.rtl]").matches (component));
}

TEST_F (StyleSelectorTests, AttributeSelectorsCompareBooleansAndNumbersAsWritten)
{
    Component component ("panel");
    component.setProperty (Identifier ("lit"), true);
    component.setProperty (Identifier ("level"), 1.0);
    component.setProperty (Identifier ("title"), "1e");

    EXPECT_TRUE (parse ("[lit=true]").matches (component));
    EXPECT_FALSE (parse ("[lit=false]").matches (component));
    EXPECT_TRUE (parse ("[lit!=false]").matches (component));
    EXPECT_TRUE (parse ("[lit=1]").matches (component));

    EXPECT_TRUE (parse ("[level=1]").matches (component));
    EXPECT_FALSE (parse ("[level=2]").matches (component));
    EXPECT_TRUE (parse ("[level!=2]").matches (component));

    // A text that looks like a number stays a text
    EXPECT_TRUE (parse ("[title=\"1e\"]").matches (component));
    EXPECT_FALSE (parse ("[title=\"1\"]").matches (component));
}

TEST_F (StyleSelectorTests, AttributeSelectorsOrderNumbers)
{
    Component component ("panel");
    component.setProperty (Identifier ("level"), 0.5);
    component.setProperty (Identifier ("title"), "loud");
    component.setSize ({ 640.0f, 20.0f });

    EXPECT_TRUE (parse ("[level>0.25]").matches (component));
    EXPECT_FALSE (parse ("[level>0.5]").matches (component));
    EXPECT_TRUE (parse ("[level>=0.5]").matches (component));
    EXPECT_TRUE (parse ("[level < 1]").matches (component));
    EXPECT_FALSE (parse ("[level<0.5]").matches (component));
    EXPECT_TRUE (parse ("[level<=0.5][level>=0.5]").matches (component));

    // The size of a component is a property as any other
    EXPECT_TRUE (parse ("[width>600]").matches (component));
    EXPECT_FALSE (parse ("[width>600][height>=40]").matches (component));

    // What is no number is neither less nor more, and a property that is not set is none
    EXPECT_FALSE (parse ("[title>0]").matches (component));
    EXPECT_FALSE (parse ("[title<=0]").matches (component));
    EXPECT_FALSE (parse ("[missing<1]").matches (component));

    EXPECT_TRUE (StyleSelector::parse ("[level>high]").failed());
    EXPECT_TRUE (StyleSelector::parse ("[level>]").failed());
    EXPECT_TRUE (parse ("[level>1]").getReferencedProperties().contains (Identifier ("level")));
}

TEST_F (StyleSelectorTests, NotMatchesWhatNoneOfItsCompoundsMatch)
{
    Slider slider (Slider::LinearHorizontal, "gain");
    slider.addStyleClass (Identifier ("knob"));

    EXPECT_TRUE (parse ("Slider:not(.muted)").matches (slider));
    EXPECT_FALSE (parse ("Slider:not(.knob)").matches (slider));
    EXPECT_FALSE (parse (":not(Slider)").matches (slider));
    EXPECT_TRUE (parse (":not(TextButton)").matches (slider));
    EXPECT_FALSE (parse (":not(#gain)").matches (slider));
    EXPECT_TRUE (parse (":not(:disabled)").matches (slider));
    EXPECT_TRUE (parse (":not( .muted , :disabled )").matches (slider));
    EXPECT_FALSE (parse (":not(.muted, .knob)").matches (slider));
    EXPECT_TRUE (parse (":not(.muted.knob)").matches (slider));
    EXPECT_TRUE (parse (".knob:not(:not(Slider))").matches (slider));

    slider.setEnabled (false);
    EXPECT_FALSE (parse (":not(:disabled)").matches (slider));
    EXPECT_FALSE (parse (":not(.muted, :disabled)").matches (slider));

    // It counts as the most specific of what it holds, and what it reads restyles as what a compound reads does
    EXPECT_EQ (parse ("Slider:not(.muted)").getSpecificity(), 101);
    EXPECT_EQ (parse (":not(.muted, #gain, Slider)").getSpecificity(), 10000);
    EXPECT_TRUE (parse (":not(:hover)").getReferencedProperties().contains (Identifier ("hovered")));
    EXPECT_FALSE (parse ("Slider:not(:hover)").selectsDescendantsBy (Identifier ("hovered")));
    EXPECT_TRUE (parse (".row:not(:hover) Slider").selectsDescendantsBy (Identifier ("hovered")));
    EXPECT_TRUE (parse ("Slider:not([title])").selectsDescendantsBy (Identifier ("title")));

    // What it holds is not required of a component, so it does not tell which rules can match one
    EXPECT_FALSE (parse (":not(Slider.knob#gain)").getSubjectType().isValid());

    for (const auto* text : { ":not", ":not()", ":not(.a", ":not(.a > .b)", ":not(.a .b)", ":hover(.a)" })
        EXPECT_TRUE (StyleSelector::parse (text).failed()) << text;
}

TEST_F (StyleSelectorTests, MatchesThePlaceAmongTheChildrenOfTheParent)
{
    Component parent ("parent");
    Component children[5];

    for (auto& child : children)
        parent.addChildComponent (child);

    const auto places = [&] (const String& text)
    {
        const auto selector = parse (text);
        String matched;

        for (int i = 0; i < 5; ++i)
            if (selector.matches (children[i]))
                matched << (i + 1);

        return matched;
    };

    EXPECT_EQ (places (":first-child"), String ("1"));
    EXPECT_EQ (places (":last-child"), String ("5"));
    EXPECT_EQ (places (":only-child"), String());
    EXPECT_EQ (places (":nth-child(2)"), String ("2"));
    EXPECT_EQ (places (":nth-child(odd)"), String ("135"));
    EXPECT_EQ (places (":nth-child(even)"), String ("24"));
    EXPECT_EQ (places (":nth-child(2n+1)"), String ("135"));
    EXPECT_EQ (places (":nth-child( 3n )"), String ("3"));
    EXPECT_EQ (places (":nth-child(n+4)"), String ("45"));
    EXPECT_EQ (places (":nth-child(-n + 2)"), String ("12"));
    EXPECT_EQ (places (":nth-child(n)"), String ("12345"));
    EXPECT_EQ (places (":nth-last-child(2)"), String ("4"));
    EXPECT_EQ (places (":nth-last-child(-n+2)"), String ("45"));
    EXPECT_EQ (places (":not(:first-child):not(:last-child)"), String ("234"));
    EXPECT_EQ (places ("Component:nth-child(odd):not(:nth-child(3))"), String ("15"));

    // The only child of its parent, and a component with no parent, are the first and the last
    Component alone;
    children[0].addChildComponent (alone);
    EXPECT_TRUE (parse (":only-child").matches (alone));
    EXPECT_TRUE (parse (":first-child:last-child").matches (parent));

    EXPECT_EQ (parse ("Component:first-child").getSpecificity(), 101);
    EXPECT_TRUE (parse (".row:first-child").dependsOnSiblingOrder());
    EXPECT_TRUE (parse (":not(:nth-child(2))").dependsOnSiblingOrder());
    EXPECT_FALSE (parse (".row:first-child").hasSiblingCombinators());
    EXPECT_FALSE (parse (".row > .cell").dependsOnSiblingOrder());

    for (const auto* text : { ":nth-child", ":nth-child()", ":nth-child(two)", ":nth-child(2n+)", ":nth-child(n2)", ":nth-child(2", ":first-child(1)" })
        EXPECT_TRUE (StyleSelector::parse (text).failed()) << text;
}

TEST_F (StyleSelectorTests, MatchesSiblingCombinators)
{
    Component parent ("parent");
    Component title ("title"), first ("first"), second ("second"), inner ("inner");

    for (auto* child : { &title, &first, &second })
        parent.addChildComponent (child);

    second.addChildComponent (inner);
    title.addStyleClass (Identifier ("title"));

    // The sibling right before it
    EXPECT_TRUE (parse (".title + Component").matches (first));
    EXPECT_FALSE (parse (".title + Component").matches (second));
    EXPECT_FALSE (parse (".title + Component").matches (title));
    EXPECT_TRUE (parse (".title+#first").matches (first));

    // Any sibling before it
    EXPECT_TRUE (parse (".title ~ Component").matches (first));
    EXPECT_TRUE (parse (".title ~ Component").matches (second));
    EXPECT_FALSE (parse (".title ~ Component").matches (title));
    EXPECT_FALSE (parse ("#second ~ Component").matches (first));

    // With the other combinators, on either side
    EXPECT_TRUE (parse ("#parent > .title ~ #second #inner").matches (inner));
    EXPECT_TRUE (parse (".title + * + * > #inner").matches (inner));
    EXPECT_FALSE (parse (".title + * > #inner").matches (inner));
    EXPECT_FALSE (parse (".title ~ #inner").matches (inner));

    // The siblings of the component the stylesheet is on are not its to read
    EXPECT_FALSE (parse (".title ~ #second").matches (second, &second));

    // What a component before a `+` or a `~` is selects the siblings after it
    const auto checked = parse ("ToggleButton:checked + Label");
    EXPECT_TRUE (checked.hasSiblingCombinators());
    EXPECT_TRUE (checked.dependsOnSiblingOrder());
    EXPECT_TRUE (checked.selectsSiblingsBy (Identifier ("checked")));
    EXPECT_FALSE (checked.selectsDescendantsBy (Identifier ("checked")));
    EXPECT_TRUE (parse ("#a:not(:hover) ~ Label Slider").selectsSiblingsBy (Identifier ("hovered")));
    EXPECT_TRUE (parse ("#a ~ Label").selectsSiblingsBy (Identifier ("id")));
    EXPECT_FALSE (parse ("ToggleButton + Label:hover").selectsSiblingsBy (Identifier ("hovered")));
    EXPECT_FALSE (parse (".row:hover > ToggleButton + Label").selectsSiblingsBy (Identifier ("hovered")));
    EXPECT_FALSE (parse (".row > Label").hasSiblingCombinators());

    for (const auto* text : { "+ Label", "Label +", "Label + + Label", "Label ~ > Label" })
        EXPECT_TRUE (StyleSelector::parse (text).failed()) << text;
}

TEST_F (StyleSelectorTests, MatchesDescendantAndChildCombinators)
{
    Component root ("root");
    Component middle ("middle");
    Component leaf ("leaf");

    root.addStyleClass (Identifier ("panel"));
    root.addChildComponent (middle);
    middle.addChildComponent (leaf);

    EXPECT_TRUE (parse (".panel Component").matches (leaf));
    EXPECT_TRUE (parse (".panel #leaf").matches (leaf));
    EXPECT_FALSE (parse (".panel > #leaf").matches (leaf));
    EXPECT_TRUE (parse (".panel > #middle").matches (middle));
}

TEST_F (StyleSelectorTests, DescendantWalkStopsAtStyleRoot)
{
    Component outer ("outer");
    Component inner ("inner");
    Component leaf ("leaf");

    outer.addStyleClass (Identifier ("panel"));
    outer.addChildComponent (inner);
    inner.addChildComponent (leaf);

    EXPECT_TRUE (parse (".panel #leaf").matches (leaf, &outer));
    EXPECT_FALSE (parse (".panel #leaf").matches (leaf, &inner));
}

TEST_F (StyleSelectorTests, RootMatchesOnlyTheStyleRoot)
{
    Component root ("root");
    Component child ("child");
    root.addChildComponent (child);

    EXPECT_TRUE (parse (":root").matches (root, &root));
    EXPECT_FALSE (parse (":root").matches (child, &root));
}

TEST_F (StyleSelectorTests, ComputesCssSpecificity)
{
    EXPECT_EQ (parse ("Slider").getSpecificity(), 1);
    EXPECT_EQ (parse (".panel").getSpecificity(), 100);
    EXPECT_EQ (parse ("#panel").getSpecificity(), 10000);
    EXPECT_EQ (parse ("Slider.panel:hover").getSpecificity(), 201);
    EXPECT_GT (parse ("#panel Slider").getSpecificity(), parse (".panel Slider").getSpecificity());
}

TEST_F (StyleSelectorTests, ReportsReferencedProperties)
{
    const auto selector = parse ("Slider[title=\"a\"]:hover:focused:disabled");

    EXPECT_TRUE (selector.getReferencedProperties().contains (Identifier ("title")));
    EXPECT_TRUE (selector.getReferencedProperties().contains (Identifier ("hovered")));
    EXPECT_TRUE (selector.getReferencedProperties().contains (Identifier ("focused")));
    EXPECT_TRUE (selector.getReferencedProperties().contains (Identifier ("enabled")));
}

TEST_F (StyleSelectorTests, TellsWhatItsLastCompoundRequires)
{
    const auto selector = parse (".panel > Slider#gain.knob.wide:hover");

    EXPECT_EQ (selector.getSubjectId(), "gain");
    EXPECT_EQ (selector.getSubjectType(), Identifier ("Slider"));
    ASSERT_EQ (selector.getSubjectClasses().size(), 2);
    EXPECT_EQ (selector.getSubjectClasses()[0], Identifier ("knob"));
    EXPECT_EQ (selector.getSubjectClasses()[1], Identifier ("wide"));

    // What a compound before a combinator requires is asked of another component
    for (const auto* text : { "#panel *", ".panel :hover", "Slider > [title=\"a\"]", ":root" })
    {
        const auto other = parse (text);

        EXPECT_TRUE (other.getSubjectId().isEmpty()) << text;
        EXPECT_TRUE (other.getSubjectClasses().isEmpty()) << text;
        EXPECT_FALSE (other.getSubjectType().isValid()) << text;
    }

    const StyleSelector empty {};
    EXPECT_TRUE (empty.getSubjectId().isEmpty());
    EXPECT_TRUE (empty.getSubjectClasses().isEmpty());
    EXPECT_FALSE (empty.getSubjectType().isValid());
}

TEST_F (StyleSelectorTests, TellsThePropertiesSelectingTheDescendantsOfAComponent)
{
    // Read on the component the selector matches
    EXPECT_FALSE (parse ("Slider:hover").selectsDescendantsBy (Identifier ("hovered")));
    EXPECT_FALSE (parse (".panel Slider:hover:disabled").selectsDescendantsBy (Identifier ("hovered")));
    EXPECT_FALSE (parse (".panel Slider:hover:disabled").selectsDescendantsBy (Identifier ("enabled")));
    EXPECT_FALSE (parse ("ToggleButton:checked").selectsDescendantsBy (Identifier ("checked")));
    EXPECT_FALSE (parse ("#gain").selectsDescendantsBy (Identifier ("id")));
    EXPECT_FALSE (parse (".row:focus-within .icon:hover").selectsDescendantsBy (Identifier ("hovered")));

    // Read on a component the matched one is inside of
    EXPECT_TRUE (parse (".row:hover .icon").selectsDescendantsBy (Identifier ("hovered")));
    EXPECT_TRUE (parse (".row:active > .icon").selectsDescendantsBy (Identifier ("pressed")));
    EXPECT_TRUE (parse (".row:focus-within .icon:hover").selectsDescendantsBy (Identifier ("focus-within")));
    EXPECT_TRUE (parse (".row:hover .icon:hover").selectsDescendantsBy (Identifier ("hovered")));
    EXPECT_TRUE (parse ("ToggleButton:checked Label").selectsDescendantsBy (Identifier ("checked")));
    EXPECT_TRUE (parse ("#gain Label").selectsDescendantsBy (Identifier ("id")));

    // A component with no value of its own for an attribute takes the one of a parent
    EXPECT_TRUE (parse ("Slider[title=\"a\"]").selectsDescendantsBy (Identifier ("title")));
    EXPECT_TRUE (parse ("[title] Slider").selectsDescendantsBy (Identifier ("title")));

    EXPECT_FALSE (parse (".row:hover .icon").selectsDescendantsBy (Identifier ("pressed")));
}

TEST_F (StyleSelectorTests, AcceptsFocusedAndHoveredAliases)
{
    EXPECT_TRUE (StyleSelector::parse ("Slider:focused").wasOk());
    EXPECT_TRUE (StyleSelector::parse ("Slider:hovered").wasOk());
    EXPECT_TRUE (StyleSelector::parse ("Slider:active").wasOk());
    EXPECT_TRUE (StyleSelector::parse ("Component:focus-within").wasOk());

    EXPECT_TRUE (parse ("Slider:active").getReferencedProperties().contains (Identifier ("pressed")));
    EXPECT_TRUE (parse ("Component:focus-within").getReferencedProperties().contains (Identifier ("focus-within")));
}

TEST_F (StyleSelectorTests, CombinatorsDoNotEscapeTheStyleRoot)
{
    Component outer ("outer");
    outer.addStyleClass (Identifier ("card"));

    Component styleRoot ("panel");
    outer.addChildComponent (styleRoot);

    Slider knob (Slider::LinearHorizontal, "knob");
    styleRoot.addChildComponent (knob);

    EXPECT_FALSE (parse (".card > #panel").matches (styleRoot, &styleRoot));
    EXPECT_FALSE (parse ("#outer > #panel").matches (styleRoot, &styleRoot));
    EXPECT_FALSE (parse ("#outer #knob").matches (knob, &styleRoot));
    EXPECT_FALSE (parse (".card #knob").matches (knob, &styleRoot));
    EXPECT_TRUE (parse ("#panel > #knob").matches (knob, &styleRoot));
    EXPECT_TRUE (parse ("#panel #knob").matches (knob, &styleRoot));
}

TEST_F (StyleSelectorTests, FailsForInvalidText)
{
    EXPECT_TRUE (StyleSelector::parse ("").failed());
    EXPECT_TRUE (StyleSelector::parse (".").failed());
    EXPECT_TRUE (StyleSelector::parse ("Slider >").failed());
    EXPECT_TRUE (StyleSelector::parse ("TextButton, ComboBox").failed());
}

TEST_F (StyleSelectorTests, ParsesCommaSeparatedSelectorLists)
{
    const auto list = StyleSelector::parseList ("TextButton, ComboBox:hover:enabled,\n    #cutoff");
    ASSERT_TRUE (list.wasOk()) << list.getErrorMessage();

    const auto& selectors = list.getReference();
    ASSERT_EQ (selectors.size(), 3u);
    EXPECT_EQ (selectors[0].toString(), "TextButton");
    EXPECT_EQ (selectors[0].getSpecificity(), 1);
    EXPECT_EQ (selectors[1].toString(), "ComboBox:hover:enabled");
    EXPECT_EQ (selectors[1].getSpecificity(), 201);
    EXPECT_EQ (selectors[2].toString(), "#cutoff");
    EXPECT_EQ (selectors[2].getSpecificity(), 10000);

    const auto withNegations = StyleSelector::parseList ("Slider:not(.a, .b), Label:nth-child(2n+1)");
    ASSERT_TRUE (withNegations.wasOk()) << withNegations.getErrorMessage();
    ASSERT_EQ (withNegations.getReference().size(), 2u);
    EXPECT_EQ (withNegations.getReference()[0].toString(), "Slider:not(.a, .b)");

    const auto withQuotedComma = StyleSelector::parseList ("Label[text=\"Hello, world\"], Slider[title='a, b']");
    ASSERT_TRUE (withQuotedComma.wasOk()) << withQuotedComma.getErrorMessage();
    ASSERT_EQ (withQuotedComma.getReference().size(), 2u);

    Label label;
    label.setText ("Hello, world", dontSendNotification);
    EXPECT_TRUE (withQuotedComma.getReference()[0].matches (label));

    EXPECT_TRUE (StyleSelector::parseList ("").failed());
    EXPECT_TRUE (StyleSelector::parseList (", Slider").failed());
    EXPECT_TRUE (StyleSelector::parseList ("Slider, ").failed());
    EXPECT_TRUE (StyleSelector::parseList ("Slider, , Label").failed());
}

TEST_F (StyleSelectorTests, ListsThePseudoClassesOfEveryComponent)
{
    const auto names = StyleSelector::getPseudoClassNames();

    for (const auto* name : { "root", "hover", "pressed", "focus", "focus-within", "disabled", "enabled", "first-child", "last-child", "only-child", "nth-child", "nth-last-child", "not" })
        EXPECT_TRUE (names.contains (name)) << name;

    // The ones taking an argument are given one
    for (const auto& name : names)
    {
        const auto argument = name == "not" ? "(.muted)" : (name.startsWith ("nth-") ? "(2n+1)" : "");
        EXPECT_TRUE (StyleSelector::parse ("Slider:" + name + argument).wasOk()) << name.toStdString();
    }
}
