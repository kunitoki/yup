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
#include <yup_gui_markup/yup_gui_markup.h>

#include <gtest/gtest.h>

using namespace yup;

class StyleSheetTests : public ::testing::Test
{
protected:
    static DataTree declaration (const String& name, const String& value)
    {
        return DataTree ("declaration", { { "name", name }, { "value", value } });
    }

    static StyleSheet::Ptr build (const DataTree& style)
    {
        auto sheet = StyleSheet::fromTree (style);
        EXPECT_FALSE (sheet.failed()) << sheet.getErrorMessage();
        return sheet.wasOk() ? sheet.getReference() : nullptr;
    }
};

TEST_F (StyleSheetTests, ReadsRulesAndDeclarationsInOrder)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("rule", { { "selector", "Slider" } }, { declaration ("thumbColor", "#ff0000") }),
                                    DataTree ("rule", { { "selector", ".panel" } }, { declaration ("opacity", "0.5") }) }));

    ASSERT_NE (sheet, nullptr);
    ASSERT_EQ (sheet->getRules().size(), 2u);

    EXPECT_EQ (sheet->getRules()[0].selector.toString(), "Slider");
    EXPECT_EQ (sheet->getRules()[0].order, 0);
    EXPECT_EQ (sheet->getRules()[0].declarations.front().name, Identifier ("thumbColor"));
    EXPECT_EQ (sheet->getRules()[1].order, 1);
}

TEST_F (StyleSheetTests, SplitsQualifiedDeclarationNames)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("rule", { { "selector", ".panel" } }, { declaration ("Slider.thumbColor", "#ff0000") }) }));

    ASSERT_NE (sheet, nullptr);
    const auto& first = sheet->getRules().front().declarations.front();

    EXPECT_EQ (first.qualifier, Identifier ("Slider"));
    EXPECT_EQ (first.name, Identifier ("thumbColor"));
}

TEST_F (StyleSheetTests, AppliesTheDefaultsOfDeclaredProperties)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("rule", { { "selector", "Slider" } }, { DataTree ("property", { { "name", "glow" }, { "type", "number" }, { "value", "2" } }),
                                                                                     DataTree ("property", { { "name", "spin" }, { "type", "number" } }) }) }));

    ASSERT_NE (sheet, nullptr);
    const auto& declarations = sheet->getRules().front().declarations;

    ASSERT_EQ (declarations.size(), 1u);
    EXPECT_EQ (declarations.front().name, Identifier ("glow"));
    EXPECT_EQ (declarations.front().value, "2");
}

TEST_F (StyleSheetTests, ReadsPalettesWithRoleOverrides)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("palette", { { "name", "Ember" }, { "colors", "#100b00-#85cb33-#efffc8-#a5cbc3-#3b341f" }, { "mode", "PaletteMode.dark" }, { "accent", "#ff9a1f" } }) }));

    ASSERT_NE (sheet, nullptr);

    const auto* palette = sheet->findPalette ("Ember");
    ASSERT_NE (palette, nullptr);
    EXPECT_EQ (palette->getMode(), ThemePalette::Mode::dark);
    EXPECT_EQ (palette->getColor (ThemePalette::Role::accent), Color (0xffff9a1f));
    EXPECT_TRUE (sheet->getPaletteNames().contains ("Ember"));
    EXPECT_EQ (sheet->findPalette ("Missing"), nullptr);
}

TEST_F (StyleSheetTests, ReadsPalettesWithCustomColors)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("palette", { { "name", "Ember" }, { "colors", "#100b00-#85cb33" }, { "meterHot", "#f20707" } }) }));

    ASSERT_NE (sheet, nullptr);

    const auto* palette = sheet->findPalette ("Ember");
    ASSERT_NE (palette, nullptr);
    EXPECT_EQ (palette->findCustomColor ("meterHot"), std::optional<Color> (Color (0xfff20707)));
    EXPECT_FALSE (palette->findCustomColor ("missing").has_value());
}

TEST_F (StyleSheetTests, ReadsPalettesWithNamedColors)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("palette", { { "name", "Ember" }, { "colors", "#100b00-#85cb33" }, { "accent", "colors.tomato" }, { "meterHot", "colors.transparentBlack" } }) }));

    ASSERT_NE (sheet, nullptr);

    const auto* palette = sheet->findPalette ("Ember");
    ASSERT_NE (palette, nullptr);
    EXPECT_EQ (palette->getColor (ThemePalette::Role::accent), Colors::tomato);
    EXPECT_EQ (palette->findCustomColor ("meterHot"), std::optional<Color> (Colors::transparentBlack));

    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("style", { DataTree ("palette", { { "name", "Bad" }, { "colors", "#100b00-#85cb33" }, { "accent", "colors.notAColor" } }) })).failed());
}

TEST_F (StyleSheetTests, KeepsADarkAndALightVersionOfAPalette)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("palette", { { "name", "Skin" }, { "colors", "#100b00-#85cb33" }, { "accent", "#ff0000" } }),
                                    DataTree ("palette", { { "name", "Skin" }, { "colors", "#efffc8-#85cb33" }, { "mode", "PaletteMode.light" }, { "accent", "#0000ff" } }),
                                    DataTree ("palette", { { "name", "Plain" }, { "colors", "#efffc8-#85cb33" }, { "mode", "PaletteMode.light" } }) }));

    ASSERT_NE (sheet, nullptr);
    EXPECT_EQ (sheet->getPaletteNames(), StringArray ({ "Plain", "Skin" }));

    const auto* skin = sheet->findPaletteVersions ("Skin");
    ASSERT_NE (skin, nullptr);
    EXPECT_TRUE (skin->followsTheme());
    EXPECT_EQ (skin->find (ThemePalette::Mode::dark)->getColor (ThemePalette::Role::accent), Color (0xffff0000));
    EXPECT_EQ (skin->find (ThemePalette::Mode::light)->getColor (ThemePalette::Role::accent), Color (0xff0000ff));

    // A palette declared once is the one of both modes
    const auto* plain = sheet->findPaletteVersions ("Plain");
    ASSERT_NE (plain, nullptr);
    EXPECT_FALSE (plain->followsTheme());
    EXPECT_EQ (plain->find (ThemePalette::Mode::dark), plain->find (ThemePalette::Mode::light));
    EXPECT_EQ (plain->find (ThemePalette::Mode::dark)->getMode(), ThemePalette::Mode::light);
}

TEST_F (StyleSheetTests, ReadsKeyframesSortedByPosition)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("keyframes",
                                              { { "name", "flash" } },
                                              { DataTree ("keyframe", { { "at", 1.0 } }, { declaration ("opacity", "0") }),
                                                DataTree ("keyframe", { { "at", 0.0 } }, { declaration ("opacity", "1") }) }) }));

    ASSERT_NE (sheet, nullptr);

    const auto* sequence = sheet->findKeyframes (Identifier ("flash"));
    ASSERT_NE (sequence, nullptr);
    ASSERT_EQ (sequence->frames.size(), 2u);
    EXPECT_DOUBLE_EQ (sequence->frames[0].position, 0.0);
    EXPECT_DOUBLE_EQ (sequence->frames[1].position, 1.0);
    EXPECT_EQ (sequence->frames[0].declarations.front().value, "1");
    EXPECT_EQ (sheet->findKeyframes (Identifier ("missing")), nullptr);
}

TEST_F (StyleSheetTests, CollectsWatchedProperties)
{
    auto sheet = build (DataTree ("style",
                                  { DataTree ("rule", { { "selector", "Slider[title=\"a\"]" } }, { declaration ("opacity", "1") }) }));

    ASSERT_NE (sheet, nullptr);
    EXPECT_TRUE (sheet->watchesProperty (Identifier ("title")));
    EXPECT_FALSE (sheet->watchesProperty (Identifier ("opacity")));
}

TEST_F (StyleSheetTests, TellsThePropertiesWhoseChangeReachesTheDescendants)
{
    const auto rule = [] (const String& selector, const String& name)
    {
        return DataTree ("rule", { { "selector", selector } }, { declaration (name, "1") });
    };

    auto sheet = build (DataTree ("style",
                                  { rule ("Slider:hover", "opacity"),
                                    rule (".row:pressed .icon", "opacity"),
                                    rule ("ToggleButton:checked", "Slider.trackWidth"),
                                    rule ("Label[title=\"a\"]", "opacity"),
                                    rule ("#gain:focus", "opacity") }));

    ASSERT_NE (sheet, nullptr);

    // Read on the component a rule matches, by rules whose declarations stay on it
    for (const auto* name : { "hovered", "focused" })
    {
        EXPECT_TRUE (sheet->watchesProperty (Identifier (name))) << name;
        EXPECT_FALSE (sheet->watchesPropertyForDescendants (Identifier (name))) << name;
    }

    // Read before a combinator, by a rule the descendants inherit a declaration of, and as an attribute
    for (const auto* name : { "pressed", "checked", "title" })
    {
        EXPECT_TRUE (sheet->watchesProperty (Identifier (name))) << name;
        EXPECT_TRUE (sheet->watchesPropertyForDescendants (Identifier (name))) << name;
    }

    EXPECT_FALSE (sheet->watchesPropertyForDescendants (Identifier ("opacity")));
}

TEST_F (StyleSheetTests, FindsTheRulesAComponentCanMatchInSourceOrder)
{
    const auto rule = [] (const String& selector)
    {
        return DataTree ("rule", { { "selector", selector } }, { declaration ("opacity", "1") });
    };

    auto sheet = build (DataTree ("style",
                                  { rule ("*"),                  // 0
                                    rule ("Slider"),             // 1
                                    rule ("Component"),          // 2
                                    rule ("Label"),              // 3
                                    rule (".knob"),              // 4
                                    rule (".other"),             // 5
                                    rule ("#gain"),              // 6
                                    rule ("#pan"),               // 7
                                    rule (".panel Slider.knob"), // 8
                                    rule ("Slider#gain.wide"),   // 9
                                    rule (":hover"),             // 10
                                    rule ("[title=\"a\"]"),      // 11
                                    rule (":root"),              // 12
                                    rule (".panel > *"),         // 13
                                    rule ("#gain, .other") }));  // 14 and 15

    ASSERT_NE (sheet, nullptr);
    ASSERT_EQ (sheet->getRules().size(), 16u);

    const auto ordersOf = [] (const std::vector<const StyleSheet::Rule*>& rules)
    {
        std::vector<int> orders;

        for (const auto* found : rules)
            orders.push_back (found->order);

        return orders;
    };

    Slider slider (Slider::LinearHorizontal, "gain");
    slider.addStyleClass (Identifier ("knob"));

    // The rules requiring nothing, then a type of the slider, one of its classes or its id: not another type, class or id
    std::vector<const StyleSheet::Rule*> candidates;
    sheet->findCandidateRules (slider, candidates);
    EXPECT_EQ (ordersOf (candidates), (std::vector<int> { 0, 1, 2, 4, 6, 8, 9, 10, 11, 12, 13, 14 }));

    // What the vector held is replaced, and a class set twice finds its rules once
    Array<Identifier> twice;
    twice.add (Identifier ("knob"));
    twice.add (Identifier ("knob"));
    slider.setStyleClasses (twice);

    sheet->findCandidateRules (slider, candidates);
    EXPECT_EQ (ordersOf (candidates), (std::vector<int> { 0, 1, 2, 4, 6, 8, 9, 10, 11, 12, 13, 14 }));

    Component plain ("pan");
    plain.addStyleClass (Identifier ("other"));
    sheet->findCandidateRules (plain, candidates);
    EXPECT_EQ (ordersOf (candidates), (std::vector<int> { 0, 2, 5, 7, 10, 11, 12, 13, 15 }));

    // Every rule matching a component is among the ones found for it, in the same order
    Label label;
    label.setTitle ("a");
    slider.setHovered (true);

    for (auto* component : { static_cast<Component*> (&slider), &plain, static_cast<Component*> (&label) })
    {
        std::vector<int> scanned;

        for (const auto& scannedRule : sheet->getRules())
            if (scannedRule.selector.matches (*component, component))
                scanned.push_back (scannedRule.order);

        std::vector<int> indexed;
        sheet->findCandidateRules (*component, candidates);

        for (const auto* found : candidates)
            if (found->selector.matches (*component, component))
                indexed.push_back (found->order);

        EXPECT_FALSE (scanned.empty());
        EXPECT_EQ (indexed, scanned) << component->getComponentID();
    }
}

TEST_F (StyleSheetTests, ParsesWholeDocuments)
{
    auto sheet = YuiParser::parseStyleSheet (R"yui(
        palette Ember { colors: "#100b00-#85cb33-#efffc8-#a5cbc3-#3b341f"; accent: #ff9a1f; }
        drawing Knob { circle { center: bounds.center; radius: 4; fill: thumbColor; } }
        style {
            .synth { palette: Ember; Slider.thumbColor: palette.accent; }
            Slider { drawing: Knob; }
        })yui");

    ASSERT_TRUE (sheet.wasOk()) << sheet.getErrorMessage();

    const auto& parsed = sheet.getReference();
    EXPECT_NE (parsed->findPalette ("Ember"), nullptr);
    EXPECT_TRUE (parsed->findDrawing ("Knob").isValid());
    EXPECT_FALSE (parsed->findDrawing ("Missing").isValid());
    ASSERT_EQ (parsed->getRules().size(), 2u);
    EXPECT_EQ (parsed->getRules()[0].declarations[1].qualifier, Identifier ("Slider"));
}

TEST_F (StyleSheetTests, FindsTheShadersOfADocumentAndTypesTheirProperties)
{
    auto sheet = YuiParser::parseStyleSheet (R"yui(
        shader Crt {
            fragment: "fx/crt.frag";
            property intensity: number = 0.5;
            property tint: color = palette.accent;
            property steps: integer;
            property offsets: number[];
        }
        shader Hologram { material: "fx/hologram.glsl"; property rim: color = #00ffff; }
        drawing Knob { circle { center: bounds.center; radius: 4; } })yui");

    ASSERT_TRUE (sheet.wasOk()) << sheet.getErrorMessage();

    const auto& parsed = sheet.getReference();
    const auto crt = parsed->findShader ("Crt");
    ASSERT_TRUE (crt.isValid());
    EXPECT_EQ (crt.getType(), Identifier ("shader"));
    EXPECT_EQ (crt.getProperty ("fragment").toString(), "fx/crt.frag");
    EXPECT_EQ (crt.getNumChildren(), 4);
    EXPECT_EQ (crt.getRoot().getType(), Identifier ("yui"));

    EXPECT_EQ (parsed->findShader ("Hologram").getProperty ("material").toString(), "fx/hologram.glsl");
    EXPECT_FALSE (parsed->findShader ("Missing").isValid());

    // A shader is no drawing, and a drawing no shader
    EXPECT_FALSE (parsed->findShader ("Knob").isValid());
    EXPECT_FALSE (parsed->findDrawing ("Crt").isValid());

    const auto typeOf = [&parsed] (const char* name)
    {
        const auto* declared = parsed->findDeclaredProperty (Identifier (name));
        return declared != nullptr ? declared->type : ComponentProperty::Type::any;
    };

    EXPECT_EQ (typeOf ("intensity"), ComponentProperty::Type::number);
    EXPECT_EQ (typeOf ("tint"), ComponentProperty::Type::color);
    EXPECT_EQ (typeOf ("steps"), ComponentProperty::Type::integer);
    EXPECT_EQ (typeOf ("rim"), ComponentProperty::Type::color);

    const auto* offsets = parsed->findDeclaredProperty (Identifier ("offsets"));
    ASSERT_NE (offsets, nullptr);
    EXPECT_EQ (offsets->type, ComponentProperty::Type::array);
    EXPECT_EQ (offsets->elementType, ComponentProperty::Type::number);

    EXPECT_EQ (parsed->findDeclaredProperty (Identifier ("fragment")), nullptr);
}

TEST_F (StyleSheetTests, ReportsTheShadersThatAreInvalid)
{
    const auto locate = [] (const String& text)
    {
        const auto parsed = YuiParser::parse (text);
        EXPECT_TRUE (parsed.wasOk()) << text;

        DataTreeDiagnostic failure;
        EXPECT_TRUE (StyleSheet::fromTree (parsed.document, &failure).failed()) << text;
        return parsed.sourceMap.locate (failure).toString();
    };

    EXPECT_EQ (locate ("shader Crt {\n  fragment: \"a.frag\";\n  vertex: \"a.vert\";\n}"), "3:3: The shader 'Crt' has an unknown property 'vertex', expected 'fragment' or 'material'");
    EXPECT_EQ (locate ("\nshader Crt { property gain: number; }"), "2:1: The shader 'Crt' needs a 'fragment' or a 'material'");
    EXPECT_EQ (locate ("shader Crt {\n  fragment: \"a.frag\";\n  material: \"a.glsl\";\n}"), "3:3: The shader 'Crt' can't have both a 'fragment' and a 'material'");
    EXPECT_EQ (locate ("shader Crt {\n  fragment: \"\";\n}"), "2:3: The shader 'Crt' needs the path of its 'fragment'");
    EXPECT_EQ (locate ("shader Crt {\n  material: \" \";\n}"), "2:3: The shader 'Crt' needs the path of its 'material'");
    EXPECT_EQ (locate ("shader Crt { fragment: \"a.frag\"; }\nshader Crt { material: \"a.glsl\"; }"), "2:1: The shader 'Crt' is already declared");

    // A shader and a drawing can't share a name, in whatever order they are declared
    EXPECT_EQ (locate ("drawing Crt { }\nshader Crt { fragment: \"a.frag\"; }"), "2:1: The shader 'Crt' has the same name as a drawing");
    EXPECT_EQ (locate ("shader Crt { fragment: \"a.frag\"; }\ndrawing Crt { }"), "1:1: The shader 'Crt' has the same name as a drawing");

    // The parser always gives a shader its name, a tree made by hand may not
    DataTreeDiagnostic failure;
    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("yui", { DataTree ("shader", { { "fragment", "a.frag" } }) }), &failure).failed());
    EXPECT_EQ (failure.message, "A shader block needs a name");
    EXPECT_EQ (failure.element.getType(), Identifier ("shader"));
}

TEST_F (StyleSheetTests, FailsForInvalidInput)
{
    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("other")).failed());

    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("style", { DataTree ("rule", { { "selector", "" } }, { declaration ("opacity", "1") }) })).failed());

    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("style", { DataTree ("rule", { { "selector", "Slider" } }, { DataTree ("declaration", { { "name", "opacity" } }) }) })).failed());

    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("style", { DataTree ("palette", { { "name", "Bad" }, { "colors", "#100b00-#85cb33-#efffc8-#a5cbc3-#3b341f" }, { "dark", "#ff0000" } }) })).failed());
}

TEST_F (StyleSheetTests, ReportsTheElementOfTheFirstProblem)
{
    const auto locate = [] (const String& text)
    {
        const auto parsed = YuiParser::parse (text);
        EXPECT_TRUE (parsed.wasOk());

        DataTreeDiagnostic failure;
        EXPECT_TRUE (StyleSheet::fromTree (parsed.document, &failure).failed());
        return parsed.sourceMap.locate (failure).toString();
    };

    EXPECT_EQ (locate ("palette P {\n  colors: \"#100b00-#85cb33\";\n  dark: #ff0000;\n}"), "3:3: The palette 'P' can't name a color 'dark'");
    EXPECT_EQ (locate ("palette P {\n  colors: \"nope\";\n}"), "2:3: The palette 'P' is invalid: No valid colors found");
    EXPECT_EQ (locate ("palette P { colors: \"\"; }"), "1:1: The palette 'P' needs colors");
    EXPECT_EQ (locate ("palette P { colors: \"#100b00-#85cb33\"; }\npalette P { colors: \"#efffc8-#85cb33\"; }"), "2:1: The palette 'P' already has a dark version");
    EXPECT_EQ (locate ("style {\n  Slider::before { opacity: 1; }\n}"), "2:3: Pseudo-elements are not supported in selector 'Slider::before'");

    DataTreeDiagnostic failure;
    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("style", { DataTree ("keyframes") }), &failure).failed());
    EXPECT_EQ (failure.element.getType(), Identifier ("keyframes"));

    EXPECT_TRUE (StyleSheet::fromTree (DataTree ("other"), &failure).failed());
    EXPECT_EQ (failure.toString(), "Expected a 'yui' document or a 'style' element");
    EXPECT_FALSE (failure.element.isValid());
}

TEST_F (StyleSheetTests, KeepsTheElementsOfDeclarationsInTheirDocument)
{
    auto sheet = YuiParser::parseStyleSheet ("style {\n  Slider { opacity: 0.5; }\n}");
    ASSERT_TRUE (sheet.wasOk()) << sheet.getErrorMessage();

    const auto& element = sheet.getReference()->getRules().front().declarations.front().element;
    EXPECT_EQ (element.getType(), Identifier ("declaration"));
    EXPECT_EQ (element.getRoot().getType(), Identifier ("yui"));
}

TEST_F (StyleSheetTests, ExpandsCommaSeparatedSelectorBlocksWithPerBranchSpecificity)
{
    auto sheet = YuiParser::parseStyleSheet (R"yui(
        style {
            TextButton,
            ComboBox:open {
                cursor: MouseCursor.hand;
            }
            Slider, #special {
                opacity: 0.4;
            }
            .override {
                opacity: 0.8;
            }
        })yui");

    ASSERT_TRUE (sheet.wasOk()) << sheet.getErrorMessage();

    const auto& rules = sheet.getReference()->getRules();
    ASSERT_EQ (rules.size(), 5u);
    EXPECT_EQ (rules[0].selector.toString(), "TextButton");
    EXPECT_EQ (rules[1].selector.toString(), "ComboBox:open");
    EXPECT_TRUE (sheet.getReference()->watchesProperty (Identifier ("open")));

    Component root;
    Slider normalSlider (Slider::LinearHorizontal, "normal");
    normalSlider.addStyleClass (Identifier ("override"));
    Slider specialSlider (Slider::LinearHorizontal, "special");
    specialSlider.addStyleClass (Identifier ("override"));
    root.addChildComponent (normalSlider);
    root.addChildComponent (specialSlider);

    root.setStyleSheet (sheet.getReference());
    ASSERT_NE (root.getStyleContext(), nullptr);
    root.getStyleContext()->restyleNow();

    // `.override` (100) beats the `Slider` branch (1), while the `#special` branch (10000) beats `.override`.
    EXPECT_NEAR (normalSlider.getOpacity(), 0.8f, 1.0e-5f);
    EXPECT_NEAR (specialSlider.getOpacity(), 0.4f, 1.0e-5f);
}

TEST_F (StyleSheetTests, ListsTheDeclarationsThatAreNotProperties)
{
    const auto& names = StyleSheet::getDeclarationNames();

    for (const auto* name : { "palette", "drawing", "transition", "animation", "cursor", "effect", "filter", "shadow", "glow" })
        EXPECT_TRUE (names.contains (name)) << name;

    EXPECT_EQ (names.size(), 9);
}
