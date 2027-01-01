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

#include <yup_audio_gui/yup_audio_gui.h>
#include <yup_gui_code/yup_gui_code.h>
#include <yup_gui_markup/yup_gui_markup.h>
#include <yup_gui_theme/yup_gui_theme.h>

#include <gtest/gtest.h>

#include "../mocks/yup_gui.h"

using namespace yup;

namespace yup
{
extern std::unique_ptr<yup::GraphicsContext> yup_constructHeadlessGraphicsContext (yup::GpuDevice::Options, yup::GpuDevice::Ptr);
} // namespace yup

TEST (ThemeVersion1Tests, CreateReturnsNonNullTheme)
{
    auto theme = createThemeVersion1();
    EXPECT_NE (nullptr, theme.get());
}

TEST (ThemeVersion1Tests, SliderColorsAreRegistered)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    Slider slider (Slider::LinearHorizontal);
    EXPECT_TRUE (theme->findColor (slider, Slider::Style::backgroundColorId).has_value());
    EXPECT_TRUE (theme->findColor (slider, Slider::Style::trackColorId).has_value());
    EXPECT_TRUE (theme->findColor (slider, Slider::Style::thumbColorId).has_value());
    EXPECT_TRUE (theme->findColor (slider, Slider::Style::textColorId).has_value());
}

TEST (ThemeVersion1Tests, LabelColorsAreRegistered)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    Label label;
    EXPECT_TRUE (theme->findColor (label, Label::Style::textFillColorId).has_value());
    EXPECT_TRUE (theme->findColor (label, Label::Style::backgroundColorId).has_value());
}

TEST (ThemeVersion1Tests, ProgressBarColorsAreRegistered)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    ProgressBar progressBar;
    EXPECT_TRUE (theme->findColor (progressBar, ProgressBar::Style::backgroundColorId).has_value());
    EXPECT_TRUE (theme->findColor (progressBar, ProgressBar::Style::foregroundColorId).has_value());
}

TEST (ThemeVersion1Tests, ScrollBarColorsAreRegistered)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    ScrollBar scrollBar (ScrollBar::Orientation::vertical);
    EXPECT_TRUE (theme->findColor (scrollBar, ScrollBar::Style::trackColorId).has_value());
    EXPECT_TRUE (theme->findColor (scrollBar, ScrollBar::Style::thumbColorId).has_value());
}

TEST (ThemeVersion1Tests, ResizableDividerColorsAreRegistered)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    ResizableDivider divider;
    EXPECT_TRUE (theme->findColor (divider, ResizableDivider::Style::backgroundColorId).has_value());
    EXPECT_TRUE (theme->findColor (divider, ResizableDivider::Style::lineColorId).has_value());
    EXPECT_TRUE (theme->findColor (divider, ResizableDivider::Style::hoverColorId).has_value());
    EXPECT_TRUE (theme->findColor (divider, ResizableDivider::Style::draggingColorId).has_value());
    EXPECT_TRUE (theme->findColor (divider, ResizableDivider::Style::gripColorId).has_value());
}

TEST (ThemeVersion1Tests, DefaultFontHeightIsUnified)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    EXPECT_FLOAT_EQ (14.0f, theme->getDefaultFont().getHeight());
    EXPECT_FLOAT_EQ (14.0f, theme->getDefaultMonospaceFont().getHeight());
}

TEST (ThemeVersion1Tests, UsesPalettePassedAtCreation)
{
    const ThemePalette palette (std::vector<Color> { Color (0xff100b00), Color (0xff85cb33), Color (0xffefffc8), Color (0xffa5cbc3), Color (0xff3b341f) });
    auto theme = createThemeVersion1 (palette);
    ASSERT_NE (nullptr, theme.get());

    EXPECT_EQ (palette, theme->getPalette());

    Label label;
    EXPECT_EQ (palette.getColor (ThemePalette::Role::text), theme->findColor (label, Label::Style::textFillColorId));
}

TEST (ThemeVersion1Tests, ComponentPaletteColorsWidgetsInsideIt)
{
    const ThemePalette globalPalette (std::vector<Color> { Color (0xff100b00), Color (0xff85cb33), Color (0xffefffc8) });
    const ThemePalette ownPalette (std::vector<Color> { Color (0xff0b132b), Color (0xff5bc0be), Color (0xffe0fbfc) }, ThemePalette::Mode::light);
    auto theme = createThemeVersion1 (globalPalette);
    ASSERT_NE (nullptr, theme.get());

    Component panel ("panel");
    Label label;
    ComboBox comboBox;
    panel.addChildComponent (label);
    panel.addChildComponent (comboBox);
    panel.setPalette (ownPalette);

    EXPECT_EQ (ownPalette, theme->getPalette (label));
    EXPECT_EQ (ownPalette.getColor (ThemePalette::Role::text), theme->findColor (label, Label::Style::textFillColorId));
    EXPECT_EQ (ownPalette.getColor (ThemePalette::Role::surface), theme->findColor (comboBox, ComboBox::Style::backgroundColorId));
    EXPECT_EQ (ownPalette.getColor (ThemePalette::Role::surfaceRaised), theme->findColor (comboBox, PopupMenu::Style::menuBackground));

    Label outside;
    EXPECT_EQ (globalPalette.getColor (ThemePalette::Role::text), theme->findColor (outside, Label::Style::textFillColorId));
}

TEST (ThemeVersion1Tests, SetPaletteChangesWidgetColors)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    TextButton button;
    const auto before = theme->findColor (button, TextButton::Style::backgroundColorId);
    ASSERT_TRUE (before.has_value());
    EXPECT_EQ (theme->getPalette().getColor (ThemePalette::Role::surfaceRaised), *before);

    const ThemePalette palette (std::vector<Color> { Color (0xff100b00), Color (0xff85cb33), Color (0xffefffc8), Color (0xffa5cbc3), Color (0xff3b341f) });
    theme->setPalette (palette);

    const auto after = theme->findColor (button, TextButton::Style::backgroundColorId);
    ASSERT_TRUE (after.has_value());
    EXPECT_EQ (palette.getColor (ThemePalette::Role::surfaceRaised), *after);
    EXPECT_NE (*before, *after);
}

TEST (ThemeVersion1Tests, TreeViewColorsFollowThePalette)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    TreeView treeView;

    for (const auto mode : { ThemePalette::Mode::dark, ThemePalette::Mode::light })
    {
        theme->setPalette (ThemePalette (std::vector<Color> { Color (0xff100b00), Color (0xff85cb33), Color (0xffefffc8) }, mode));
        const auto& palette = theme->getPalette();

        EXPECT_EQ (palette.getColor (ThemePalette::Role::text), theme->findColor (treeView, TreeView::Style::itemTextColorId));
        EXPECT_EQ (palette.getColor (ThemePalette::Role::onAccent), theme->findColor (treeView, TreeView::Style::itemTextSelectedColorId));
        EXPECT_EQ (palette.getColor (ThemePalette::Role::textMuted), theme->findColor (treeView, TreeView::Style::disclosureColorId));
        EXPECT_EQ (palette.getColor (ThemePalette::Role::accent), theme->findColor (treeView, TreeView::Style::dropIndicatorColorId));
    }
}

TEST (ThemeVersion1Tests, ExplicitThemeColorBeatsPalette)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    ComboBox comboBox;
    theme->setColor (ComboBox::Style::backgroundColorId, Colors::red);
    theme->setPalette (ThemePalette (std::vector<Color> { Color (0xfff0f0f0), Color (0xff202020) }, ThemePalette::Mode::light));

    EXPECT_EQ (Colors::red, theme->findColor (comboBox, ComboBox::Style::backgroundColorId));
}

TEST (ThemeVersion1Tests, ComponentColorBeatsThemeAndPalette)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    ListBox listBox;
    theme->setColor (ListBox::Style::backgroundColorId, Colors::red);
    listBox.setColor (ListBox::Style::backgroundColorId, Colors::green);

    EXPECT_EQ (Colors::green, theme->findColor (listBox, ListBox::Style::backgroundColorId));
}

TEST (ThemeVersion1Tests, ProgressBarAndMeterColorsDoNotCollide)
{
    auto theme = createThemeVersion1();
    ASSERT_NE (nullptr, theme.get());

    EXPECT_NE (ProgressBar::Style::backgroundColorId, KMeterComponent::Style::backgroundColorId);
}

TEST (ThemeVersion1Tests, PaintsCoreComponents)
{
    auto context = yup_constructHeadlessGraphicsContext ({}, {});
    auto renderer = context->makeRenderer (800, 600);
    Graphics g (*context, *renderer);

    Slider slider (Slider::LinearHorizontal);
    slider.setRange (0.0, 1.0);
    slider.setValue (0.25);
    slider.setBounds (20.0f, 20.0f, 240.0f, 40.0f);
    slider.paint (g);

    TextButton textButton;
    textButton.setBounds (20.0f, 80.0f, 140.0f, 40.0f);
    textButton.paint (g);

    ToggleButton toggleButton;
    toggleButton.setToggleState (true, NotificationType::dontSendNotification);
    toggleButton.setBounds (20.0f, 140.0f, 160.0f, 40.0f);
    toggleButton.paint (g);

    SwitchButton switchButton;
    switchButton.setToggleState (true, NotificationType::dontSendNotification);
    switchButton.setBounds (20.0f, 200.0f, 120.0f, 40.0f);
    switchButton.paint (g);

    TextEditor textEditor;
    textEditor.setText ("Theme", NotificationType::dontSendNotification);
    textEditor.setBounds (20.0f, 260.0f, 240.0f, 40.0f);
    textEditor.paint (g);

    ComboBox comboBox;
    comboBox.addItem ("Item 1", 1);
    comboBox.setSelectedId (1, NotificationType::dontSendNotification);
    comboBox.setBounds (20.0f, 320.0f, 200.0f, 40.0f);
    comboBox.paint (g);

    Label label;
    label.setText ("Label", NotificationType::dontSendNotification);
    label.setBounds (20.0f, 380.0f, 200.0f, 30.0f);
    label.paint (g);

    ScrollBar scrollBar (ScrollBar::Orientation::horizontal);
    scrollBar.setRangeLimits (0.0, 100.0);
    scrollBar.setCurrentRange (20.0, 40.0);
    scrollBar.setBounds (20.0f, 430.0f, 240.0f, 18.0f);
    scrollBar.paint (g);

    ProgressBar progressBar;
    progressBar.setProgress (0.5, NotificationType::dontSendNotification);
    progressBar.setBounds (20.0f, 470.0f, 240.0f, 20.0f);
    progressBar.paint (g);

    KMeterState meterState (48000.0, 2);
    KMeterComponent meter (meterState, 0);
    meter.setBounds (300.0f, 20.0f, 60.0f, 240.0f);
    meter.paint (g);

    EXPECT_TRUE (true);
}

class ThemeVersion1GeometryTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        theme = createThemeVersion1();
        ApplicationTheme::setGlobalTheme (theme);
    }

    void TearDown() override
    {
        ApplicationTheme::setGlobalTheme (oldTheme.get());
    }

    ApplicationTheme::Ptr theme;
    ApplicationTheme::Ptr oldTheme;
};

TEST_F (ThemeVersion1GeometryTests, ThemeSetsGeometryPerWidgetType)
{
    theme->setProperty (TextButton::Style::cornerRadiusId, 9.0);

    TextButton button;
    ComboBox comboBox;
    EXPECT_FLOAT_EQ (9.0f, button.findPropertyAs<float> (Identifier ("cornerRadius")));
    EXPECT_FLOAT_EQ (4.0f, comboBox.findPropertyAs<float> (Identifier ("cornerRadius")));
}

TEST_F (ThemeVersion1GeometryTests, ContainerSetsGeometryOfTheWidgetsInside)
{
    Component panel;
    Slider slider (Slider::LinearHorizontal);
    ScrollBar scrollBar (ScrollBar::Orientation::vertical);
    panel.addChildComponent (slider);
    panel.addChildComponent (scrollBar);

    panel.setProperty (Slider::Style::thumbSizeId, 20.0);
    panel.setProperty (ScrollBar::Style::thumbInsetId, 1.0);

    EXPECT_FLOAT_EQ (20.0f, slider.findPropertyAs<float> (Identifier ("thumbSize")));
    EXPECT_FLOAT_EQ (1.0f, scrollBar.findPropertyAs<float> (Identifier ("thumbInset")));
}

TEST_F (ThemeVersion1GeometryTests, PlainCornerRadiusDoesNotLeakIntoWidgets)
{
    Component card;
    TextEditor editor;
    ToggleButton toggle;
    card.addChildComponent (editor);
    card.addChildComponent (toggle);

    card.setProperty (Identifier ("cornerRadius"), 12.0);

    EXPECT_FLOAT_EQ (4.0f, editor.findPropertyAs<float> (Identifier ("cornerRadius")));
    EXPECT_FLOAT_EQ (4.0f, toggle.findPropertyAs<float> (Identifier ("cornerRadius")));
}

TEST_F (ThemeVersion1GeometryTests, StylesheetSetsGeometryThroughQualifiedNames)
{
    Component root;
    SwitchButton switchButton;
    ProgressBar progressBar;
    root.addChildComponent (switchButton);
    root.addChildComponent (progressBar);

    auto sheet = YuiParser::parseStyleSheet ("style { :root { SwitchButton.thumbInset: 2; ProgressBar.cornerRadius: 3; } }");
    ASSERT_TRUE (sheet.wasOk()) << sheet.getErrorMessage();
    root.setStyleSheet (sheet.getReference());
    root.getStyleContext()->restyleNow();

    EXPECT_FLOAT_EQ (2.0f, switchButton.findPropertyAs<float> (Identifier ("thumbInset")));
    EXPECT_FLOAT_EQ (3.0f, progressBar.findPropertyAs<float> (Identifier ("cornerRadius")));
    EXPECT_TRUE (switchButton.findProperty (Identifier ("cornerRadius")).isVoid());
}

TEST_F (ThemeVersion1GeometryTests, PaintsThePartsOfTheWidgetsUnderTheNamesTheyTell)
{
    auto context = yup_constructHeadlessGraphicsContext ({}, {});
    auto renderer = context->makeRenderer (200, 100);
    Graphics g (*context, *renderer);

    TextButton textButton;
    ToggleButton toggleButton;
    ComboBox comboBox;
    Label label;
    TextEditor textEditor;
    ListBoxItem listBoxItem;
    TreeViewRow treeViewRow;
    TabBar tabBar;
    auto& tabButton = tabBar.addTab ("tab", "Tab");

    // A widget tells the name of each of its parts, the one a drawing places it with: its type declares the part
    // under that name and the theme paints it
    const auto isPainted = [&] (const Component& widget, const Identifier& partName, const char* nameInADrawing)
    {
        return partName == Identifier (nameInADrawing)
            && widget.getTypeInfo().hasPart (partName)
            && theme->paintPart (g, widget, partName, { 0.0f, 0.0f, 40.0f, 20.0f });
    };

    EXPECT_TRUE (isPainted (textButton, TextButton::Style::textPartId, "text"));
    EXPECT_TRUE (isPainted (toggleButton, ToggleButton::Style::textPartId, "text"));
    EXPECT_TRUE (isPainted (comboBox, ComboBox::Style::textPartId, "text"));
    EXPECT_TRUE (isPainted (label, Label::Style::textPartId, "text"));
    EXPECT_TRUE (isPainted (label, Label::Style::textOutlinePartId, "textOutline"));
    EXPECT_TRUE (isPainted (textEditor, TextEditor::Style::selectionPartId, "selection"));
    EXPECT_TRUE (isPainted (textEditor, TextEditor::Style::textPartId, "text"));
    EXPECT_TRUE (isPainted (textEditor, TextEditor::Style::caretPartId, "caret"));
    EXPECT_TRUE (isPainted (listBoxItem, ListBoxItem::Style::iconPartId, "icon"));
    EXPECT_TRUE (isPainted (listBoxItem, ListBoxItem::Style::textPartId, "text"));
    EXPECT_TRUE (isPainted (treeViewRow, TreeViewRow::Style::iconPartId, "icon"));
    EXPECT_TRUE (isPainted (treeViewRow, TreeViewRow::Style::textPartId, "text"));
    EXPECT_TRUE (isPainted (tabButton, TabButton::Style::iconPartId, "icon"));
    EXPECT_TRUE (isPainted (tabButton, TabButton::Style::textPartId, "text"));
}

TEST_F (ThemeVersion1GeometryTests, PaintsEveryPartARegisteredTypeDeclares)
{
    auto context = yup_constructHeadlessGraphicsContext ({}, {});
    auto renderer = context->makeRenderer (200, 100);
    Graphics g (*context, *renderer);

    registerBuiltInComponentTypes();
    registerGuiWidgetsComponentTypes();
    registerGuiCodeComponentTypes();

    int numParts = 0;

    for (const auto* type : ComponentTypeRegistry::getInstance().getRegisteredTypes())
    {
        const auto parts = type->getAllParts();

        // A type that can't be made by its name, as the one of a tab, is painted by the test above
        const auto component = parts.empty() ? nullptr : type->createInstance();
        if (component == nullptr)
            continue;

        for (const auto* part : parts)
        {
            EXPECT_TRUE (theme->paintPart (g, *component, part->name, { 0.0f, 0.0f, 40.0f, 20.0f }))
                << type->getTypeName().toString() << "." << part->name.toString();

            ++numParts;
        }
    }

    // Those of the buttons, the combo box, the label, the image, the editors and the rows
    EXPECT_GE (numParts, 14);
}

//==============================================================================
class ThemeVersion1PaintTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        ApplicationTheme::setGlobalTheme (createThemeVersion1());

        context = GraphicsContext::createContext (GpuPlatform::Headless, {});
    }

    void TearDown() override
    {
        ApplicationTheme::setGlobalTheme (oldTheme.get());
    }

    /** Counts the paths a component paints, with no GPU. */
    class PathCounter final : public rive::Renderer
    {
    public:
        using rive::Renderer::drawImage;
        using rive::Renderer::drawImageMesh;

        void save() override {}

        void restore() override {}

        void transform (const rive::Mat2D&) override {}

        void drawPath (rive::RenderPath*, rive::RenderPaint*) override { ++numPaths; }

        void clipPath (rive::RenderPath*) override {}

        void drawImage (const rive::RenderImage*, rive::ImageSampler, rive::BlendMode, float) override {}

        void drawImageMesh (const rive::RenderImage*,
                            rive::ImageSampler,
                            rive::rcp<rive::RenderBuffer>,
                            rive::rcp<rive::RenderBuffer>,
                            rive::rcp<rive::RenderBuffer>,
                            uint32_t,
                            uint32_t,
                            rive::BlendMode,
                            float) override {}

        void modulateOpacity (float) override {}

        int numPaths = 0;
    };

    /** Returns how many paths the theme paints a component with. */
    int countPaths (Component& component)
    {
        PathCounter counter;

        {
            Graphics g (*context, counter);
            g.setDrawingArea (component.getLocalBounds());
            component.paint (g);
        }

        return counter.numPaths;
    }

    template <typename Widget>
    void expectFocusOutline (Widget& component)
    {
        ComponentTestHelper<Component>::attachMockNative (component);
        const auto unfocused = countPaths (component);
        EXPECT_GT (unfocused, 0);
        component.takeKeyboardFocus();
        EXPECT_GT (countPaths (component), unfocused);
        component.setColor (Widget::Style::focusedOutlineColorId, Colors::transparentBlack);
        EXPECT_EQ (countPaths (component), unfocused);
        EXPECT_TRUE (component.hasKeyboardFocus());
        component.setColor (Widget::Style::focusedOutlineColorId, std::nullopt);
        component.leaveKeyboardFocus();
        EXPECT_EQ (countPaths (component), unfocused);
    }

    static std::vector<MidiKeyboardComponent::ScrollButton*> findScrollButtons (const MidiKeyboardComponent& keyboard)
    {
        std::vector<MidiKeyboardComponent::ScrollButton*> buttons;

        for (int i = 0; i < keyboard.getNumChildComponents(); ++i)
        {
            if (auto* button = dynamic_cast<MidiKeyboardComponent::ScrollButton*> (keyboard.getChildComponent (i)))
                buttons.push_back (button);
        }

        return buttons;
    }

    ApplicationTheme::Ptr oldTheme;
    std::unique_ptr<GraphicsContext> context;
};

TEST_F (ThemeVersion1PaintTests, PaintsSwitchFocusOutline)
{
    SwitchButton button;
    button.setBounds (0.0f, 0.0f, 56.0f, 28.0f);
    expectFocusOutline (button);
}

TEST_F (ThemeVersion1PaintTests, PaintsEverySliderType)
{
    for (const auto type : { Slider::LinearHorizontal, Slider::LinearVertical, Slider::LinearBarHorizontal, Slider::LinearBarVertical, Slider::Rotary, Slider::RotaryHorizontalDrag, Slider::RotaryVerticalDrag, Slider::IncDecButtons, Slider::TwoValueHorizontal, Slider::TwoValueVertical })
    {
        Slider slider (type);
        slider.setRange (0.0, 10.0, 1.0);
        slider.setValue (4.0, NotificationType::dontSendNotification);
        slider.setBounds (0.0f, 0.0f, 120.0f, 120.0f);

        SCOPED_TRACE (static_cast<int> (type));
        expectFocusOutline (slider);
    }
}

TEST_F (ThemeVersion1PaintTests, TwoValueSliderAddsTheSelectedRangeAndTheSecondThumb)
{
    Slider slider (Slider::LinearHorizontal);
    slider.setRange (0.0, 10.0);
    slider.setBounds (0.0f, 0.0f, 200.0f, 30.0f);

    const auto numPathsWithOneValue = countPaths (slider);

    for (const auto type : { Slider::TwoValueHorizontal, Slider::TwoValueVertical })
    {
        slider.setSliderType (type);
        slider.setMinValue (2.0, NotificationType::dontSendNotification);
        slider.setMaxValue (8.0, NotificationType::dontSendNotification);

        EXPECT_EQ (numPathsWithOneValue + 2, countPaths (slider));
    }
}

TEST_F (ThemeVersion1PaintTests, ResizableCornerPaintsThreeGripLines)
{
    ResizableCorner corner ("corner");
    corner.setBounds (0.0f, 0.0f, 16.0f, 16.0f);

    EXPECT_EQ (3, countPaths (corner));
}

TEST_F (ThemeVersion1PaintTests, JoystickGrabbedByItsThumbPaintsNoGuides)
{
    JoystickComponent joystick;
    joystick.setBounds (0.0f, 0.0f, 120.0f, 120.0f);

    joystick.setGrabMode (JoystickComponent::GrabMode::thumb);
    EXPECT_EQ (1, countPaths (joystick));

    joystick.setGrabMode (JoystickComponent::GrabMode::anywhere);
    EXPECT_GT (countPaths (joystick), 1);
}

TEST_F (ThemeVersion1PaintTests, TransparentFocusedOutlineKeepsJoystickIdleOutline)
{
    JoystickComponent joystick;
    joystick.setBounds (0.0f, 0.0f, 120.0f, 120.0f);
    joystick.setGrabMode (JoystickComponent::GrabMode::anywhere);
    ComponentTestHelper<Component>::attachMockNative (joystick);
    joystick.setColor (JoystickComponent::Style::focusedOutlineColorId, Colors::transparentBlack);
    const auto unfocused = countPaths (joystick);
    joystick.takeKeyboardFocus();
    EXPECT_EQ (countPaths (joystick), unfocused - 1);
    joystick.leaveKeyboardFocus();
    EXPECT_EQ (countPaths (joystick), unfocused);
}

TEST_F (ThemeVersion1PaintTests, ResizableDividerPaintsItsGripAsAPillOrThreeDots)
{
    for (const auto orientation : { ResizableDivider::Orientation::vertical, ResizableDivider::Orientation::horizontal })
    {
        ResizableDivider divider (orientation);

        if (orientation == ResizableDivider::Orientation::vertical)
            divider.setBounds (0.0f, 0.0f, 12.0f, 120.0f);
        else
            divider.setBounds (0.0f, 0.0f, 120.0f, 12.0f);

        divider.setGripStyle (ResizableDivider::GripStyle::none);
        const auto numLinePaths = countPaths (divider);

        divider.setGripStyle (ResizableDivider::GripStyle::pill);
        EXPECT_EQ (numLinePaths + 1, countPaths (divider));

        divider.setGripStyle (ResizableDivider::GripStyle::dots);
        EXPECT_EQ (numLinePaths + 3, countPaths (divider));
    }
}

TEST_F (ThemeVersion1PaintTests, ListBoxPaintsItsBackgroundAndOutline)
{
    ListBox listBox;
    listBox.setBounds (0.0f, 0.0f, 200.0f, 300.0f);

    EXPECT_EQ (2, countPaths (listBox));
}

TEST_F (ThemeVersion1PaintTests, PaintsTabBarsOfEveryVariantAndOrientation)
{
    for (const auto variant : { TabBar::Variant::pill, TabBar::Variant::underline })
    {
        for (const auto orientation : { TabBar::Orientation::horizontal, TabBar::Orientation::vertical })
        {
            TabBar bar;
            bar.setVariant (variant);
            bar.setOrientation (orientation);
            bar.addTab ("one", "One");
            bar.addTab ("two", "Two");
            bar.setBounds (0.0f, 0.0f, 240.0f, 240.0f);

            EXPECT_GT (countPaths (bar), 0);
        }
    }
}

TEST_F (ThemeVersion1PaintTests, HiddenScrollBarPaintsNothing)
{
    ScrollBar scrollBar (ScrollBar::Orientation::vertical);
    scrollBar.setRangeLimits (0.0, 100.0);
    scrollBar.setCurrentRange (20.0, 40.0);
    scrollBar.setBounds (0.0f, 0.0f, 12.0f, 200.0f);

    scrollBar.setVisibilityMode (ScrollBar::VisibilityMode::alwaysVisible);
    EXPECT_GT (countPaths (scrollBar), 0);

    scrollBar.setVisibilityMode (ScrollBar::VisibilityMode::alwaysHidden);
    EXPECT_EQ (0, countPaths (scrollBar));
}

TEST_F (ThemeVersion1PaintTests, MidiKeyboardPaintsEveryVisibleKeyInEachOrientation)
{
    for (const auto orientation : { MidiKeyboardComponent::horizontalKeyboard, MidiKeyboardComponent::verticalKeyboardFacingLeft, MidiKeyboardComponent::verticalKeyboardFacingRight })
    {
        MidiKeyboardState state;
        MidiKeyboardComponent keyboard (state, orientation);

        if (orientation == MidiKeyboardComponent::horizontalKeyboard)
            keyboard.setBounds (0.0f, 0.0f, 1000.0f, 120.0f);
        else
            keyboard.setBounds (0.0f, 0.0f, 120.0f, 1000.0f);

        state.noteOn (1, 60, 1.0f);
        state.noteOn (1, 61, 1.0f);

        const auto numVisibleKeys = keyboard.getHighestVisibleKey() - keyboard.getLowestVisibleKey() + 1;
        ASSERT_GT (numVisibleKeys, 0);

        EXPECT_GE (countPaths (keyboard), numVisibleKeys) << static_cast<int> (orientation);
    }
}

TEST_F (ThemeVersion1PaintTests, MidiKeyboardScrollButtonsPaintTheirBackgroundAndArrow)
{
    for (const auto orientation : { MidiKeyboardComponent::horizontalKeyboard, MidiKeyboardComponent::verticalKeyboardFacingLeft, MidiKeyboardComponent::verticalKeyboardFacingRight })
    {
        MidiKeyboardState state;
        MidiKeyboardComponent keyboard (state, orientation);
        keyboard.setBounds (0.0f, 0.0f, 400.0f, 400.0f);
        keyboard.setScrollButtonsVisible (true);
        keyboard.setVisibleRange (48, 72);

        const auto buttons = findScrollButtons (keyboard);
        ASSERT_EQ (2u, buttons.size());

        for (auto* button : buttons)
            EXPECT_EQ (2, countPaths (*button)) << static_cast<int> (orientation);
    }
}
