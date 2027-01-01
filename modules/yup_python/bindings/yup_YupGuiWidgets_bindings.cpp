/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

#include "yup_YupGuiWidgets_bindings.h"

#include "../utilities/yup_ClassDemangling.h"
#include "../utilities/yup_PythonInterop.h"

// =================================================================================================

namespace yup::Bindings
{

// clang-format off

namespace py = pybind11;
using namespace py::literals;

// ============================================================================================

void registerYupGuiWidgetsBindings (py::module_& m)
{
    // ============================================================================================ yup::Button

    py::class_<Button, Component, PyButton<>, py::smart_holder> (m, "Button")
        .def (py::init<StringRef>(), "componentID"_a = StringRef())
        .def ("isButtonOver", &Button::isButtonOver)
        .def ("isButtonDown", &Button::isButtonDown)
        .def_readwrite ("onClick", &Button::onClick)
        .def ("paintButton", &Button::paintButton);

    // ============================================================================================ yup::TextButton

    py::class_<TextButton, Button, PyButton<TextButton>, py::smart_holder> (m, "TextButton")
        .def (py::init<StringRef>(), "componentID"_a = StringRef())
        .def ("getButtonText", &TextButton::getButtonText)
        .def ("setButtonText", &TextButton::setButtonText);

    // ============================================================================================ yup::ToggleButton

    py::class_<ToggleButton, Button, PyButton<ToggleButton>, py::smart_holder> (m, "ToggleButton")
        .def (py::init<StringRef>(), "componentID"_a = StringRef())
        .def ("getToggleState", &ToggleButton::getToggleState)
        .def ("setToggleState", &ToggleButton::setToggleState,
              "shouldBeToggled"_a, "notification"_a = sendNotification)
        .def ("getButtonText", &ToggleButton::getButtonText)
        .def ("setButtonText", &ToggleButton::setButtonText);

    // ============================================================================================ yup::Slider::SliderType

    py::enum_<Slider::SliderType> (m, "SliderType")
        .value ("LinearHorizontal", Slider::LinearHorizontal)
        .value ("LinearVertical", Slider::LinearVertical)
        .value ("LinearBarHorizontal", Slider::LinearBarHorizontal)
        .value ("LinearBarVertical", Slider::LinearBarVertical)
        .value ("Rotary", Slider::Rotary)
        .value ("RotaryHorizontalDrag", Slider::RotaryHorizontalDrag)
        .value ("RotaryVerticalDrag", Slider::RotaryVerticalDrag)
        .value ("IncDecButtons", Slider::IncDecButtons)
        .value ("TwoValueHorizontal", Slider::TwoValueHorizontal)
        .value ("TwoValueVertical", Slider::TwoValueVertical)
        .export_values();

    // Make SliderType accessible as Slider.SliderType via the class
    py::class_<Slider, Component, PySlider<>, py::smart_holder> (m, "Slider")
        .def (py::init<Slider::SliderType, StringRef>(),
              "sliderType"_a, "componentID"_a = StringRef())
        .def (py::init<Slider::SliderType>(),
              "sliderType"_a)
        .def ("setValue", &Slider::setValue,
              "newValue"_a, "notification"_a = sendNotification)
        .def ("getValue", &Slider::getValue)
        .def ("setValueNormalised", &Slider::setValueNormalised,
              "newValue"_a, "notification"_a = sendNotification)
        .def ("getValueNormalised", &Slider::getValueNormalised)
        .def ("setMinValue", &Slider::setMinValue,
              "newMinValue"_a, "notification"_a = sendNotification, "allowNudgingOfOtherValues"_a = false)
        .def ("getMinValue", &Slider::getMinValue)
        .def ("setMaxValue", &Slider::setMaxValue,
              "newMaxValue"_a, "notification"_a = sendNotification, "allowNudgingOfOtherValues"_a = false)
        .def ("getMaxValue", &Slider::getMaxValue)
        .def ("setRange", py::overload_cast<double, double, double> (&Slider::setRange),
              "minValue"_a, "maxValue"_a, "stepSize"_a = 0.0)
        .def ("setSkewFactor", &Slider::setSkewFactor)
        .def ("setSkewFactorFromMidpoint", &Slider::setSkewFactorFromMidpoint)
        .def ("setNumDecimalPlacesToDisplay", &Slider::setNumDecimalPlacesToDisplay)
        .def ("setTextBoxStyle", &Slider::setTextBoxStyle,
              "position"_a, "isReadOnly"_a = false, "textEntryBoxWidth"_a = 80, "textEntryBoxHeight"_a = 20)
        .def_readwrite ("onValueChanged", &Slider::onValueChanged)
        .def_readwrite ("onMinValueChanged", &Slider::onMinValueChanged)
        .def_readwrite ("onMaxValueChanged", &Slider::onMaxValueChanged)
        .def ("__repr__", [] (const Slider& self)
        {
            String result;
            result
                << "<" << Helpers::pythonizeModuleClassName (PythonModuleName, typeid (self).name(), 1)
                << " value=" << self.getValue() << ">";
            return result;
        });

    // ============================================================================================ yup::Slider::TextEntryBoxPosition

    py::enum_<Slider::TextEntryBoxPosition> (m, "TextEntryBoxPosition")
        .value ("NoTextBox", Slider::NoTextBox)
        .value ("TextBoxLeft", Slider::TextBoxLeft)
        .value ("TextBoxRight", Slider::TextBoxRight)
        .value ("TextBoxAbove", Slider::TextBoxAbove)
        .value ("TextBoxBelow", Slider::TextBoxBelow)
        .export_values();

    // ============================================================================================ yup::Label

    py::class_<Label, Component, PyComponent<Label>, py::smart_holder> labelClass (m, "Label");

    labelClass
        .def (py::init<StringRef>(), "componentID"_a = StringRef())
        .def ("getText", &Label::getText)
        .def ("setText", &Label::setText,
              "newText"_a, "notification"_a = sendNotification)
        .def ("__repr__", [] (const Label& self)
        {
            String result;
            result
                << "<" << Helpers::pythonizeModuleClassName (PythonModuleName, typeid (self).name(), 1)
                << " text=\"" << self.getText() << "\">";
            return result;
        });

    // The nested C++ Style struct, so Python can name the same identifiers the widget's theme
    // style reads, e.g. label.setColor (Label.Style.backgroundColorId, color). The struct only
    // holds static members, so it is intentionally not constructible from Python.
    py::class_<Label::Style> labelStyle (labelClass, "Style");
    labelStyle.attr ("textFillColorId") = Label::Style::textFillColorId;
    labelStyle.attr ("textStrokeColorId") = Label::Style::textStrokeColorId;
    labelStyle.attr ("backgroundColorId") = Label::Style::backgroundColorId;
    labelStyle.attr ("outlineColorId") = Label::Style::outlineColorId;
    labelStyle.attr ("textHeightProportionId") = Label::Style::textHeightProportionId;

    // ============================================================================================ yup::ProgressBar

    py::class_<ProgressBar, Component, PyProgressBar<>, py::smart_holder> classProgressBar (m, "ProgressBar");

    classProgressBar
        .def (py::init<StringRef>(), "componentID"_a = StringRef())
        .def ("setProgress", &ProgressBar::setProgress,
              "newProgress"_a, "notification"_a = NotificationType::sendNotificationAsync)
        .def ("getProgress", &ProgressBar::getProgress)
        .def ("isIndeterminate", &ProgressBar::isIndeterminate)
        .def ("progressChanged", &ProgressBar::progressChanged)
        .def_readwrite ("onProgressChanged", &ProgressBar::onProgressChanged);

    // ============================================================================================ yup::SwitchButton

    py::class_<SwitchButton, Button, PySwitchButton<>, py::smart_holder> classSwitchButton (m, "SwitchButton");

    classSwitchButton
        .def (py::init<StringRef, bool>(), "componentID"_a = StringRef(), "isVertical"_a = false)
        .def ("getToggleState", &SwitchButton::getToggleState)
        .def ("setToggleState", &SwitchButton::setToggleState,
              "shouldBeToggled"_a, "notification"_a = NotificationType::sendNotification)
        .def ("setVertical", &SwitchButton::setVertical, "shouldBeVertical"_a)
        .def ("isVertical", &SwitchButton::isVertical)
        .def ("setMillisecondsToSpendMoving", &SwitchButton::setMillisecondsToSpendMoving, "newValue"_a)
        .def ("toggleStateChanged", &SwitchButton::toggleStateChanged);

    // ============================================================================================ yup::ScrollBar

    py::class_<ScrollBar, Component, PyComponent<ScrollBar>, py::smart_holder> classScrollBar (m, "ScrollBar");

    py::enum_<ScrollBar::Orientation> (classScrollBar, "Orientation")
        .value ("vertical", ScrollBar::Orientation::vertical)
        .value ("horizontal", ScrollBar::Orientation::horizontal)
        .export_values();

    py::enum_<ScrollBar::VisibilityMode> (classScrollBar, "VisibilityMode")
        .value ("alwaysVisible", ScrollBar::VisibilityMode::alwaysVisible)
        .value ("autoHide", ScrollBar::VisibilityMode::autoHide)
        .value ("alwaysHidden", ScrollBar::VisibilityMode::alwaysHidden)
        .export_values();

    classScrollBar
        .def (py::init<ScrollBar::Orientation>(), "orientation"_a = ScrollBar::Orientation::vertical)

        .def ("setOrientation", &ScrollBar::setOrientation, "newOrientation"_a)
        .def ("getOrientation", &ScrollBar::getOrientation)
        .def ("setVisibilityMode", &ScrollBar::setVisibilityMode, "mode"_a)
        .def ("getVisibilityMode", &ScrollBar::getVisibilityMode)

        .def ("setRangeLimits", &ScrollBar::setRangeLimits, "minimum"_a, "maximum"_a)
        .def ("getRangeMinimum", &ScrollBar::getRangeMinimum)
        .def ("getRangeMaximum", &ScrollBar::getRangeMaximum)

        .def ("setCurrentRange", &ScrollBar::setCurrentRange, "start"_a, "end"_a)
        .def ("getCurrentRangeStart", &ScrollBar::getCurrentRangeStart)
        .def ("getCurrentRangeEnd", &ScrollBar::getCurrentRangeEnd)
        .def ("getCurrentRangeSize", &ScrollBar::getCurrentRangeSize)
        .def ("setCurrentRangeStart", &ScrollBar::setCurrentRangeStart,
              "newPosition"_a, "notification"_a = NotificationType::sendNotification)
        .def ("scrollBy", &ScrollBar::scrollBy, "delta"_a, "notification"_a = NotificationType::sendNotification)

        .def ("setAutoHide", &ScrollBar::setAutoHide, "shouldAutoHide"_a)
        .def ("isAutoHide", &ScrollBar::isAutoHide)
        .def ("isScrollingNeeded", &ScrollBar::isScrollingNeeded)

        .def ("setScrollBarWidth", &ScrollBar::setScrollBarWidth, "newSize"_a)
        .def ("getScrollBarWidth", &ScrollBar::getScrollBarWidth)

        .def ("isDragging", &ScrollBar::isDragging)
        // ScrollBar also declares a private isThumbHovered (Point<float>) helper, so the
        // no-argument getter has to be selected explicitly - and being const, with py::const_.
        .def ("isThumbHovered", py::overload_cast<> (&ScrollBar::isThumbHovered, py::const_))
        .def ("getThumbBounds", &ScrollBar::getThumbBounds)
        .def ("getTrackBounds", &ScrollBar::getTrackBounds)

        .def_readwrite ("onScrollPositionChanged", &ScrollBar::onScrollPositionChanged,
                        "Called with the new scroll position when it changes.");

    // The nested Style struct only holds static members, so it is exposed for its ids only -
    // the same shape as Label.Style, so Python can name what the theme looks up.
    py::class_<ScrollBar::Style> scrollBarStyle (classScrollBar, "Style");
    scrollBarStyle.attr ("trackColorId") = ScrollBar::Style::trackColorId;
    scrollBarStyle.attr ("thumbColorId") = ScrollBar::Style::thumbColorId;
    scrollBarStyle.attr ("thumbHoverColorId") = ScrollBar::Style::thumbHoverColorId;
    scrollBarStyle.attr ("thumbDraggingColorId") = ScrollBar::Style::thumbDraggingColorId;
    scrollBarStyle.attr ("thumbInsetId") = ScrollBar::Style::thumbInsetId;
    scrollBarStyle.attr ("cornerRadiusId") = ScrollBar::Style::cornerRadiusId;

    // ============================================================================================ yup::ResizableDivider

    py::class_<ResizableDivider, Component, PyComponent<ResizableDivider>, py::smart_holder> classResizableDivider (m, "ResizableDivider");

    py::enum_<ResizableDivider::Orientation> (classResizableDivider, "Orientation")
        .value ("vertical", ResizableDivider::Orientation::vertical)
        .value ("horizontal", ResizableDivider::Orientation::horizontal)
        .export_values();

    py::enum_<ResizableDivider::Unit> (classResizableDivider, "Unit")
        .value ("pixels", ResizableDivider::Unit::pixels)
        .value ("percent", ResizableDivider::Unit::percent)
        .export_values();

    py::enum_<ResizableDivider::ResizePolicy> (classResizableDivider, "ResizePolicy")
        .value ("proportional", ResizableDivider::ResizePolicy::proportional)
        .value ("preserveLeading", ResizableDivider::ResizePolicy::preserveLeading)
        .value ("preserveTrailing", ResizableDivider::ResizePolicy::preserveTrailing)
        .export_values();

    py::enum_<ResizableDivider::CollapseSide> (classResizableDivider, "CollapseSide")
        .value ("none", ResizableDivider::CollapseSide::none)
        .value ("leading", ResizableDivider::CollapseSide::leading)
        .value ("trailing", ResizableDivider::CollapseSide::trailing)
        .export_values();

    py::enum_<ResizableDivider::GripStyle> (classResizableDivider, "GripStyle")
        .value ("none", ResizableDivider::GripStyle::none)
        .value ("pill", ResizableDivider::GripStyle::pill)
        .value ("dots", ResizableDivider::GripStyle::dots)
        .export_values();

    py::class_<ResizableDivider::Length> (classResizableDivider, "Length")
        .def (py::init<>())
        .def (py::init ([] (float value, ResizableDivider::Unit unit) { return ResizableDivider::Length { value, unit }; }), "value"_a, "unit"_a = ResizableDivider::Unit::pixels)
        .def_readwrite ("value", &ResizableDivider::Length::value)
        .def_readwrite ("unit", &ResizableDivider::Length::unit)
        .def_static ("pixels", &ResizableDivider::Length::pixels, "value"_a)
        .def_static ("percent", &ResizableDivider::Length::percent, "value"_a)
        .def ("resolve", &ResizableDivider::Length::resolve, "usableExtent"_a)
        .def (py::self == py::self);

    classResizableDivider
        .def (py::init<ResizableDivider::Orientation, StringRef>(), "orientation"_a = ResizableDivider::Orientation::vertical, "componentID"_a = StringRef())

        .def ("setOrientation", &ResizableDivider::setOrientation, "newOrientation"_a)
        .def ("getOrientation", &ResizableDivider::getOrientation)
        .def ("setThickness", &ResizableDivider::setThickness, "newThickness"_a)
        .def ("getThickness", &ResizableDivider::getThickness)
        .def ("setLineThickness", &ResizableDivider::setLineThickness, "newThickness"_a)
        .def ("getLineThickness", &ResizableDivider::getLineThickness)
        .def ("setActiveLineThickness", &ResizableDivider::setActiveLineThickness, "newThickness"_a)
        .def ("getActiveLineThickness", &ResizableDivider::getActiveLineThickness)
        .def ("setGripStyle", &ResizableDivider::setGripStyle, "newGripStyle"_a)
        .def ("getGripStyle", &ResizableDivider::getGripStyle)
        .def ("isHovered", &ResizableDivider::isHovered)
        .def ("isDragging", &ResizableDivider::isDragging)

        .def ("setAvailableExtent", &ResizableDivider::setAvailableExtent, "newExtent"_a)
        .def ("getAvailableExtent", &ResizableDivider::getAvailableExtent)
        .def ("getUsableExtent", &ResizableDivider::getUsableExtent)
        .def ("setPosition", py::overload_cast<float, NotificationType> (&ResizableDivider::setPosition),
              "newPosition"_a, "notification"_a = NotificationType::sendNotification)
        .def ("setPosition", py::overload_cast<ResizableDivider::Length, NotificationType> (&ResizableDivider::setPosition),
              "newPosition"_a, "notification"_a = NotificationType::sendNotification)
        .def ("getPosition", &ResizableDivider::getPosition)
        .def ("setNormalizedPosition", &ResizableDivider::setNormalizedPosition,
              "newRatio"_a, "notification"_a = NotificationType::sendNotification)
        .def ("getNormalizedPosition", &ResizableDivider::getNormalizedPosition)
        .def ("getEffectivePosition", &ResizableDivider::getEffectivePosition)
        .def ("layoutComponents", &ResizableDivider::layoutComponents, "area"_a, "leading"_a, "trailing"_a)

        .def ("setMinPosition", &ResizableDivider::setMinPosition, "newMinPosition"_a)
        .def ("getMinPosition", &ResizableDivider::getMinPosition)
        .def ("setMaxPosition", &ResizableDivider::setMaxPosition, "newMaxPosition"_a)
        .def ("getMaxPosition", &ResizableDivider::getMaxPosition)
        .def ("setMinTrailingSize", &ResizableDivider::setMinTrailingSize, "newMinTrailingSize"_a)
        .def ("getMinTrailingSize", &ResizableDivider::getMinTrailingSize)
        .def ("getResolvedMinPosition", &ResizableDivider::getResolvedMinPosition)
        .def ("getResolvedMaxPosition", &ResizableDivider::getResolvedMaxPosition)
        .def ("setResizePolicy", &ResizableDivider::setResizePolicy, "newPolicy"_a)
        .def ("getResizePolicy", &ResizableDivider::getResizePolicy)
        .def ("setDefaultPosition", &ResizableDivider::setDefaultPosition, "newDefaultPosition"_a)
        .def ("getDefaultPosition", &ResizableDivider::getDefaultPosition)

        .def ("setSnapPositions", [] (ResizableDivider& self, const std::vector<ResizableDivider::Length>& positions)
        {
            self.setSnapPositions (Span<const ResizableDivider::Length> (positions.data(), positions.size()));
        },
              "newSnapPositions"_a)
        .def ("addSnapPosition", &ResizableDivider::addSnapPosition, "snapPosition"_a)
        .def ("clearSnapPositions", &ResizableDivider::clearSnapPositions)
        .def ("getSnapPositions", &ResizableDivider::getSnapPositions)
        .def ("setSnapThreshold", &ResizableDivider::setSnapThreshold, "newThreshold"_a)
        .def ("getSnapThreshold", &ResizableDivider::getSnapThreshold)

        .def ("setCanCollapseLeading", &ResizableDivider::setCanCollapseLeading, "shouldBeAllowed"_a)
        .def ("canCollapseLeading", &ResizableDivider::canCollapseLeading)
        .def ("setCanCollapseTrailing", &ResizableDivider::setCanCollapseTrailing, "shouldBeAllowed"_a)
        .def ("canCollapseTrailing", &ResizableDivider::canCollapseTrailing)
        .def ("setCollapseThreshold", &ResizableDivider::setCollapseThreshold, "newThreshold"_a)
        .def ("getCollapseThreshold", &ResizableDivider::getCollapseThreshold)
        .def ("setCollapsedSide", &ResizableDivider::setCollapsedSide,
              "newSide"_a, "notification"_a = NotificationType::sendNotification)
        .def ("getCollapsedSide", &ResizableDivider::getCollapsedSide)
        .def ("isCollapsed", &ResizableDivider::isCollapsed)

        .def ("setKeyboardStep", &ResizableDivider::setKeyboardStep, "newStep"_a)
        .def ("getKeyboardStep", &ResizableDivider::getKeyboardStep)

        .def_readwrite ("onPositionChanged", &ResizableDivider::onPositionChanged)
        .def_readwrite ("onDragDelta", &ResizableDivider::onDragDelta)
        .def_readwrite ("onDragStarted", &ResizableDivider::onDragStarted)
        .def_readwrite ("onDragEnded", &ResizableDivider::onDragEnded)
        .def_readwrite ("onCollapsedChanged", &ResizableDivider::onCollapsedChanged)
        .def_readwrite ("onDoubleClick", &ResizableDivider::onDoubleClick);

    py::class_<ResizableDivider::Style> resizableDividerStyle (classResizableDivider, "Style");
    resizableDividerStyle.attr ("backgroundColorId") = ResizableDivider::Style::backgroundColorId;
    resizableDividerStyle.attr ("lineColorId") = ResizableDivider::Style::lineColorId;
    resizableDividerStyle.attr ("hoverColorId") = ResizableDivider::Style::hoverColorId;
    resizableDividerStyle.attr ("draggingColorId") = ResizableDivider::Style::draggingColorId;
    resizableDividerStyle.attr ("gripColorId") = ResizableDivider::Style::gripColorId;

    // ============================================================================================ yup::ListBoxModel

    py::class_<ListBoxModel, PyListBoxModel<>> classListBoxModel (m, "ListBoxModel");

    classListBoxModel
        .def (py::init<>())
        .def ("getNumRows", &ListBoxModel::getNumRows,
              "Returns the number of rows in the list; a Python subclass must override it.")
        .def ("getRowSize", &ListBoxModel::getRowSize, "rowIndex"_a,
              "The row's size along the scroll axis; 0 or less uses the ListBox's row size.")
        .def ("getRowText", &ListBoxModel::getRowText, "rowIndex"_a)
        .def ("getRowIcon", &ListBoxModel::getRowIcon, "rowIndex"_a)
        .def ("selectedRowsChanged", &ListBoxModel::selectedRowsChanged, "selectedRows"_a)
        .def ("rowClicked", &ListBoxModel::rowClicked, "rowIndex"_a, "event"_a)
        .def ("rowDoubleClicked", &ListBoxModel::rowDoubleClicked, "rowIndex"_a, "event"_a)
        .def ("returnKeyPressed", &ListBoxModel::returnKeyPressed, "currentRow"_a)
        .def ("deleteKeyPressed", &ListBoxModel::deleteKeyPressed, "selectedRows"_a)
        .def ("getDragSourceDescription", &ListBoxModel::getDragSourceDescription, "selectedRows"_a);

    // ============================================================================================ yup::ListBoxItem

    py::class_<ListBoxItem, Component, PyComponent<ListBoxItem>, py::smart_holder> classListBoxItem (m, "ListBoxItem");

    py::enum_<ListBoxItem::IconPosition> (classListBoxItem, "IconPosition")
        .value ("left", ListBoxItem::IconPosition::left)
        .value ("right", ListBoxItem::IconPosition::right)
        .value ("above", ListBoxItem::IconPosition::above)
        .value ("below", ListBoxItem::IconPosition::below)
        .export_values();

    // setIconDrawable/getIconDrawable are not bound: they traffic in std::shared_ptr<Drawable>,
    // while Drawable is registered with the default unique_ptr holder, so pybind11 cannot
    // convert either way. setIcon takes an Image and covers the same ground.
    classListBoxItem
        .def (py::init<>())
        .def ("setText", &ListBoxItem::setText, "newText"_a)
        .def ("getText", &ListBoxItem::getText)
        .def ("setIcon", &ListBoxItem::setIcon, "newIcon"_a)
        .def ("setIconPosition", &ListBoxItem::setIconPosition, "position"_a)
        .def ("getIconPosition", &ListBoxItem::getIconPosition)
        .def ("getIconImage", &ListBoxItem::getIconImage)
        .def ("setSelected", &ListBoxItem::setSelected, "shouldBeSelected"_a)
        .def ("isSelected", &ListBoxItem::isSelected)
        .def ("setHovered", &ListBoxItem::setHovered, "shouldBeHovered"_a)
        .def ("isHovered", &ListBoxItem::isHovered)
        .def ("getTextBounds", &ListBoxItem::getTextBounds)
        .def ("getIconBounds", &ListBoxItem::getIconBounds);

    py::class_<ListBoxItem::Style> listBoxItemStyle (classListBoxItem, "Style");
    listBoxItemStyle.attr ("textColorId") = ListBoxItem::Style::textColorId;
    listBoxItemStyle.attr ("textColorSelectedId") = ListBoxItem::Style::textColorSelectedId;
    listBoxItemStyle.attr ("backgroundColorId") = ListBoxItem::Style::backgroundColorId;
    listBoxItemStyle.attr ("backgroundColorSelectedId") = ListBoxItem::Style::backgroundColorSelectedId;
    listBoxItemStyle.attr ("backgroundColorHoveredId") = ListBoxItem::Style::backgroundColorHoveredId;

    // ============================================================================================ yup::ListBox

    py::class_<ListBox, Component, PyComponent<ListBox>, py::smart_holder> classListBox (m, "ListBox");

    py::enum_<ListBox::Orientation> (classListBox, "Orientation")
        .value ("vertical", ListBox::Orientation::vertical)
        .value ("horizontal", ListBox::Orientation::horizontal)
        .export_values();

    py::enum_<ListBox::SelectionMode> (classListBox, "SelectionMode")
        .value ("none", ListBox::SelectionMode::none)
        .value ("single", ListBox::SelectionMode::single)
        .value ("multiple", ListBox::SelectionMode::multiple)
        .export_values();

    py::enum_<ListBox::ScrollAlignment> (classListBox, "ScrollAlignment")
        .value ("nearest", ListBox::ScrollAlignment::nearest)
        .value ("start", ListBox::ScrollAlignment::start)
        .value ("center", ListBox::ScrollAlignment::center)
        .value ("end", ListBox::ScrollAlignment::end)
        .export_values();

    py::enum_<ListBox::ScrollState> (classListBox, "ScrollState")
        .value ("idle", ListBox::ScrollState::idle)
        .value ("dragging", ListBox::ScrollState::dragging)
        .value ("settling", ListBox::ScrollState::settling)
        .export_values();

    classListBox
        .def (py::init<StringRef, ListBox::Orientation>(),
              "componentID"_a = StringRef(), "orientation"_a = ListBox::Orientation::vertical)

        // The ListBox never owns its model and only holds it while it is set, so the model has to
        // outlive the ListBox - which is what keep_alive pins down for a Python model.
        .def ("setModel", &ListBox::setModel, "newModel"_a, py::keep_alive<1, 2>())
        .def ("getModel", &ListBox::getModel, py::return_value_policy::reference)

        .def ("setSelectionMode", &ListBox::setSelectionMode, "mode"_a)
        .def ("getSelectionMode", &ListBox::getSelectionMode)

        .def ("getSelectedRow", &ListBox::getSelectedRow)
        .def ("selectRow", &ListBox::selectRow,
              "rowIndex"_a, "scrollToShowRow"_a = true, "notification"_a = NotificationType::sendNotification)
        .def ("deselectRow", &ListBox::deselectRow, "rowIndex"_a, "notification"_a = NotificationType::sendNotification)
        .def ("deselectAllRows", &ListBox::deselectAllRows, "notification"_a = NotificationType::sendNotification)
        .def ("getSelectedRows", &ListBox::getSelectedRows)
        .def ("setSelectedRows", &ListBox::setSelectedRows,
              "rows"_a, "notification"_a = NotificationType::sendNotification)
        .def ("isRowSelected", &ListBox::isRowSelected, "rowIndex"_a)
        .def ("getNumSelectedRows", &ListBox::getNumSelectedRows)

        .def ("setCurrentRow", &ListBox::setCurrentRow, "rowIndex"_a, "notification"_a = NotificationType::sendNotification)
        .def ("getCurrentRow", &ListBox::getCurrentRow)

        .def ("updateContent", &ListBox::updateContent)
        .def ("setRowComponents", [] (ListBox& self, const std::vector<Component*>& rows)
        {
            self.setRowComponents (rows);
        }, "rows"_a, "Makes the rows of the list the given components, which the caller keeps alive.")
        .def ("rowsInserted", &ListBox::rowsInserted, "startRow"_a, "count"_a)
        .def ("rowsRemoved", &ListBox::rowsRemoved, "startRow"_a, "count"_a)
        .def ("rowMoved", &ListBox::rowMoved, "fromRow"_a, "toRow"_a)
        .def ("rowsChanged", &ListBox::rowsChanged, "startRow"_a, "count"_a)
        .def ("repaintRow", &ListBox::repaintRow, "rowIndex"_a)

        .def ("scrollToRow", &ListBox::scrollToRow,
              "rowIndex"_a, "alignment"_a = ListBox::ScrollAlignment::nearest, "animated"_a = false)
        .def ("setScrollPosition", &ListBox::setScrollPosition, "newOffset"_a, "animated"_a = false)
        .def ("getScrollPosition", &ListBox::getScrollPosition)
        .def ("getScrollState", &ListBox::getScrollState)
        .def ("setMouseDragScrollingEnabled", &ListBox::setMouseDragScrollingEnabled, "shouldBeEnabled"_a)
        .def ("isMouseDragScrollingEnabled", &ListBox::isMouseDragScrollingEnabled)
        .def ("setPullToRefreshEnabled", &ListBox::setPullToRefreshEnabled, "shouldBeEnabled"_a)
        .def ("isPullToRefreshEnabled", &ListBox::isPullToRefreshEnabled)
        .def ("setRefreshing", &ListBox::setRefreshing, "shouldBeRefreshing"_a)
        .def ("isRefreshing", &ListBox::isRefreshing)
        .def ("getPullToRefreshProgress", &ListBox::getPullToRefreshProgress)
        .def ("setEndReachedThreshold", &ListBox::setEndReachedThreshold, "viewportFraction"_a)
        .def ("getEndReachedThreshold", &ListBox::getEndReachedThreshold)

        .def ("setOrientation", &ListBox::setOrientation, "newOrientation"_a)
        .def ("getOrientation", &ListBox::getOrientation)
        .def ("setRowSize", &ListBox::setRowSize, "newSize"_a)
        .def ("getRowSize", &ListBox::getRowSize)
        .def ("setRowSpacing", &ListBox::setRowSpacing, "newSpacing"_a)
        .def ("getRowSpacing", &ListBox::getRowSpacing)
        .def ("setContentInsets", &ListBox::setContentInsets, "leading"_a, "trailing"_a)
        .def ("setMinimumContentSize", &ListBox::setMinimumContentSize, "minSize"_a)
        .def ("getMinimumContentSize", &ListBox::getMinimumContentSize)

        .def ("setVerticalScrollBarVisibility", &ListBox::setVerticalScrollBarVisibility, "mode"_a)
        .def ("setHorizontalScrollBarVisibility", &ListBox::setHorizontalScrollBarVisibility, "mode"_a)
        .def ("getVerticalScrollBar", &ListBox::getVerticalScrollBar, py::return_value_policy::reference_internal)
        .def ("getHorizontalScrollBar", &ListBox::getHorizontalScrollBar, py::return_value_policy::reference_internal)

        .def ("getVisibleRowsCount", &ListBox::getVisibleRowsCount)
        .def ("getVisibleRowRange", &ListBox::getVisibleRowRange)
        .def ("getRowAt", &ListBox::getRowAt, "position"_a)
        .def ("getComponentForRow", &ListBox::getComponentForRow, "rowIndex"_a, py::return_value_policy::reference_internal)
        .def ("getRowBounds", &ListBox::getRowBounds, "rowIndex"_a)
        .def ("getHoveredRow", &ListBox::getHoveredRow)

        .def_readwrite ("onRowClicked", &ListBox::onRowClicked, "Called with the row the user clicked.")
        .def_readwrite ("onRowDoubleClicked", &ListBox::onRowDoubleClicked, "Called with the row the user double-clicked.")
        .def_readwrite ("onSelectionChanged", &ListBox::onSelectionChanged, "Called when the selected rows change.")
        .def_readwrite ("onRowEntered", &ListBox::onRowEntered, "Called with the row the mouse moved onto.")
        .def_readwrite ("onRowExited", &ListBox::onRowExited, "Called with the row the mouse left.")
        .def_readwrite ("onCurrentRowChanged", &ListBox::onCurrentRowChanged, "Called with the new current row.")
        .def_readwrite ("onScroll", &ListBox::onScroll, "Called with the new scroll position.")
        .def_readwrite ("onVisibleRowsChanged", &ListBox::onVisibleRowsChanged, "Called with the new range of visible rows.")
        .def_readwrite ("onScrollStateChanged", &ListBox::onScrollStateChanged, "Called with the new scroll state.")
        .def_readwrite ("onRefresh", &ListBox::onRefresh, "Called when a pull triggers a refresh.")
        .def_readwrite ("onEndReached", &ListBox::onEndReached, "Called once when the end of the content comes within the end-reached threshold.");

    py::class_<ListBox::Style> listBoxStyle (classListBox, "Style");
    listBoxStyle.attr ("backgroundColorId") = ListBox::Style::backgroundColorId;
    listBoxStyle.attr ("outlineColorId") = ListBox::Style::outlineColorId;
    listBoxStyle.attr ("rowBackgroundColorId") = ListBox::Style::rowBackgroundColorId;
    listBoxStyle.attr ("selectedRowBackgroundColorId") = ListBox::Style::selectedRowBackgroundColorId;
    listBoxStyle.attr ("hoveredRowBackgroundColorId") = ListBox::Style::hoveredRowBackgroundColorId;
    listBoxStyle.attr ("refreshIndicatorColorId") = ListBox::Style::refreshIndicatorColorId;
    listBoxStyle.attr ("refreshIndicatorSizeId") = ListBox::Style::refreshIndicatorSizeId;

    // ============================================================================================ yup::TreeViewItem

    const auto toItemList = [] (const std::vector<TreeViewItem*>& items)
    {
        py::list result;

        for (auto* item : items)
            result.append (py::cast (item, py::return_value_policy::reference));

        return result;
    };

    py::class_<TreeViewItem, PyTreeViewItem<>, py::smart_holder> classTreeViewItem (m, "TreeViewItem");

    classTreeViewItem
        .def (py::init<>())

        // The parent takes the item over; trampoline_self_life_support keeps a Python subclass alive with it.
        .def ("addSubItem", [] (TreeViewItem& self, std::unique_ptr<TreeViewItem> newItem, int index) -> TreeViewItem&
        {
            if (newItem == nullptr)
                throw py::value_error ("newItem must not be None");

            return self.addSubItem (std::move (newItem), index);
        }, "newItem"_a, "index"_a = -1, py::return_value_policy::reference)
        .def ("removeSubItem", &TreeViewItem::removeSubItem, "index"_a)
        .def ("moveSubItem", &TreeViewItem::moveSubItem, "currentIndex"_a, "newIndex"_a)
        .def ("clearSubItems", &TreeViewItem::clearSubItems)
        .def ("getNumSubItems", &TreeViewItem::getNumSubItems)
        .def ("getSubItem", &TreeViewItem::getSubItem, "index"_a, py::return_value_policy::reference)
        .def ("getParentItem", &TreeViewItem::getParentItem, py::return_value_policy::reference)
        .def ("getIndexInParent", &TreeViewItem::getIndexInParent)
        .def ("getDepth", &TreeViewItem::getDepth)
        .def ("getOwnerView", &TreeViewItem::getOwnerView, py::return_value_policy::reference)
        .def ("isEqualToOrDescendantOf", &TreeViewItem::isEqualToOrDescendantOf, "possibleAncestor"_a)

        .def ("setOpen", &TreeViewItem::setOpen, "shouldBeOpen"_a)
        .def ("isOpen", &TreeViewItem::isOpen)
        .def ("setOpenRecursively", &TreeViewItem::setOpenRecursively, "shouldBeOpen"_a)
        .def ("isSelected", &TreeViewItem::isSelected)
        .def ("isHovered", &TreeViewItem::isHovered)
        .def ("setSelected", &TreeViewItem::setSelected, "shouldBeSelected"_a, "deselectOthers"_a = true)
        .def ("itemChanged", &TreeViewItem::itemChanged)
        .def ("repaintItem", &TreeViewItem::repaintItem)

        .def ("mightContainSubItems", &TreeViewItem::mightContainSubItems)
        .def ("getItemText", &TreeViewItem::getItemText)
        .def ("getItemIcon", &TreeViewItem::getItemIcon)
        .def ("hasItemIcon", &TreeViewItem::hasItemIcon)
        .def ("paintItemIcon", &TreeViewItem::paintItemIcon, "g"_a, "area"_a, "isSelected"_a)
        .def ("getUniqueName", &TreeViewItem::getUniqueName)
        .def ("getItemHeight", &TreeViewItem::getItemHeight)
        .def ("itemOpennessChanged", &TreeViewItem::itemOpennessChanged, "isNowOpen"_a)
        .def ("itemClicked", &TreeViewItem::itemClicked, "event"_a)
        .def ("itemDoubleClicked", &TreeViewItem::itemDoubleClicked, "event"_a)
        .def ("itemSelectionChanged", &TreeViewItem::itemSelectionChanged, "isNowSelected"_a)
        .def ("itemEntered", &TreeViewItem::itemEntered)
        .def ("itemExited", &TreeViewItem::itemExited)
        .def ("getDragSourceDescription", &TreeViewItem::getDragSourceDescription)
        .def ("isInterestedInDragSource", &TreeViewItem::isInterestedInDragSource, "details"_a)
        .def ("itemDropped", &TreeViewItem::itemDropped, "details"_a, "insertIndex"_a);

    // ============================================================================================ yup::DataTreeViewItem

    py::class_<DataTreeViewItem, TreeViewItem, PyTreeViewItem<DataTreeViewItem>, py::smart_holder> classDataTreeViewItem (m, "DataTreeViewItem");

    classDataTreeViewItem
        .def (py::init<DataTree>(), "node"_a)
        .def (py::init<DataTree, UndoManager::Ptr>(), "node"_a, "undoManager"_a)
        .def ("getDataTree", &DataTreeViewItem::getDataTree)
        .def ("getUndoManager", &DataTreeViewItem::getUndoManager);

    // ============================================================================================ yup::TreeViewRow

    py::class_<TreeViewRow, Component, PyComponent<TreeViewRow>, py::smart_holder> classTreeViewRow (m, "TreeViewRow");

    classTreeViewRow
        .def (py::init<>())
        .def ("getItem", &TreeViewRow::getItem, py::return_value_policy::reference)
        .def ("getOwnerView", &TreeViewRow::getOwnerView, py::return_value_policy::reference)
        .def ("getDepth", &TreeViewRow::getDepth)
        .def ("isItemSelected", &TreeViewRow::isItemSelected)
        .def ("isItemHovered", &TreeViewRow::isItemHovered)
        .def ("getOpenFraction", &TreeViewRow::getOpenFraction)
        .def ("getItemHeight", &TreeViewRow::getItemHeight)
        .def ("getItemText", &TreeViewRow::getItemText)
        .def ("hasItemIcon", &TreeViewRow::hasItemIcon)
        .def ("hasCustomContent", &TreeViewRow::hasCustomContent)
        .def ("getDisclosureBounds", &TreeViewRow::getDisclosureBounds)
        .def ("getIconBounds", &TreeViewRow::getIconBounds)
        .def ("getTextBounds", &TreeViewRow::getTextBounds);

    // ============================================================================================ yup::TreeView

    // The item callbacks are write-only: an item reference would be copied into Python, and items are not copyable.
    const auto setItemCallback = [] (std::function<void (TreeViewItem&)> TreeView::* member)
    {
        return [member] (TreeView& self, std::function<void (TreeViewItem*)> callback)
        {
            if (! callback)
            {
                self.*member = nullptr;
                return;
            }

            self.*member = [callback = std::move (callback)] (TreeViewItem& item)
            {
                callback (&item);
            };
        };
    };

    py::class_<TreeView, Component, PyComponent<TreeView>, py::smart_holder> classTreeView (m, "TreeView");

    classTreeView
        .def (py::init<StringRef>(), "componentID"_a = StringRef())

        // The view takes the root over; trampoline_self_life_support keeps a Python subclass alive with it.
        .def ("setRootItem", [] (TreeView& self, std::unique_ptr<TreeViewItem> newRootItem)
        {
            self.setRootItem (std::move (newRootItem));
        }, py::arg ("newRootItem").none (true))
        .def ("getRootItem", &TreeView::getRootItem, py::return_value_policy::reference)
        .def ("setRootItemVisible", &TreeView::setRootItemVisible, "shouldBeVisible"_a)
        .def ("isRootItemVisible", &TreeView::isRootItemVisible)
        .def ("setOpenCloseButtonsVisible", &TreeView::setOpenCloseButtonsVisible, "shouldBeVisible"_a)
        .def ("areOpenCloseButtonsVisible", &TreeView::areOpenCloseButtonsVisible)

        .def ("setIndentSize", &TreeView::setIndentSize, "newIndentSize"_a)
        .def ("getIndentSize", &TreeView::getIndentSize)
        .def ("setDefaultItemHeight", &TreeView::setDefaultItemHeight, "newHeight"_a)
        .def ("getDefaultItemHeight", &TreeView::getDefaultItemHeight)
        .def ("setIndentGuidesVisible", &TreeView::setIndentGuidesVisible, "shouldBeVisible"_a)
        .def ("areIndentGuidesVisible", &TreeView::areIndentGuidesVisible)
        .def ("setExpandAnimationTime", &TreeView::setExpandAnimationTime, "seconds"_a)
        .def ("getExpandAnimationTime", &TreeView::getExpandAnimationTime)

        .def ("setVerticalScrollBarVisibility", &TreeView::setVerticalScrollBarVisibility, "mode"_a)
        .def ("setScrollPosition", &TreeView::setScrollPosition, "newPosition"_a, "animated"_a = false)
        .def ("getScrollPosition", &TreeView::getScrollPosition)

        .def ("setSelectionMode", &TreeView::setSelectionMode, "mode"_a)
        .def ("getSelectionMode", &TreeView::getSelectionMode)
        .def ("getNumSelectedItems", &TreeView::getNumSelectedItems)
        .def ("getSelectedItems", [toItemList] (const TreeView& self)
        {
            return toItemList (self.getSelectedItems());
        })
        .def ("clearSelectedItems", &TreeView::clearSelectedItems)

        .def ("getNumRowsInTree", &TreeView::getNumRowsInTree)
        .def ("getItemOnRow", &TreeView::getItemOnRow, "rowIndex"_a, py::return_value_policy::reference)
        .def ("getRowOf", &TreeView::getRowOf, "item"_a)
        .def ("getItemAt", &TreeView::getItemAt, "position"_a, py::return_value_policy::reference)
        .def ("getHoveredItem", &TreeView::getHoveredItem, py::return_value_policy::reference)
        .def ("getItemBounds", &TreeView::getItemBounds, "item"_a)
        .def ("scrollToItem", &TreeView::scrollToItem,
              "item"_a, "alignment"_a = ListBox::ScrollAlignment::nearest, "animated"_a = false)

        .def ("getOpennessState", &TreeView::getOpennessState, "includeScrollPosition"_a)
        .def ("restoreOpennessState", &TreeView::restoreOpennessState, "state"_a, "restoreSelection"_a)

        .def_static ("getDraggedItems", [toItemList] (const DragAndDropSourceDetails& details)
        {
            return toItemList (TreeView::getDraggedItems (details));
        }, "details"_a)

        .def_readwrite ("onSelectionChanged", &TreeView::onSelectionChanged, "Called when the selection changes.")
        .def_property ("onItemClicked", nullptr, setItemCallback (&TreeView::onItemClicked), "Called with the item whose row was clicked.")
        .def_property ("onItemDoubleClicked", nullptr, setItemCallback (&TreeView::onItemDoubleClicked), "Called with the item whose row was double-clicked.")
        .def_property ("onItemEntered", nullptr, setItemCallback (&TreeView::onItemEntered), "Called with the item whose row the mouse moved onto.")
        .def_property ("onItemExited", nullptr, setItemCallback (&TreeView::onItemExited), "Called with the item whose row the mouse left.")
        .def_property ("onReturnKeyPressed", nullptr, setItemCallback (&TreeView::onReturnKeyPressed), "Called with the item on the current row when Return is pressed.")
        .def_property ("onDeleteKeyPressed", nullptr, [toItemList] (TreeView& self, std::function<void (py::list)> callback)
        {
            if (! callback)
            {
                self.onDeleteKeyPressed = nullptr;
                return;
            }

            self.onDeleteKeyPressed = [callback = std::move (callback), toItemList] (std::vector<TreeViewItem*> items)
            {
                py::gil_scoped_acquire gil;
                callback (toItemList (items));
            };
        }, "Called with the selected items when Delete or Backspace is pressed.");

    py::class_<TreeView::Style> treeViewStyle (classTreeView, "Style");
    treeViewStyle.attr ("indentGuideColorId") = TreeView::Style::indentGuideColorId;
    treeViewStyle.attr ("disclosureColorId") = TreeView::Style::disclosureColorId;
    treeViewStyle.attr ("itemTextColorId") = TreeView::Style::itemTextColorId;
    treeViewStyle.attr ("itemTextSelectedColorId") = TreeView::Style::itemTextSelectedColorId;
    treeViewStyle.attr ("dropIndicatorColorId") = TreeView::Style::dropIndicatorColorId;
    treeViewStyle.attr ("itemHoveredColorId") = TreeView::Style::itemHoveredColorId;

    // ============================================================================================ yup::TabButton

    // Tabs are created and owned by their bar, so they have no constructor here.
    py::class_<TabButton, Button, py::smart_holder> classTabButton (m, "TabButton");

    classTabButton
        .def ("getTabId", &TabButton::getTabId)
        .def ("getTabBar", &TabButton::getTabBar, py::return_value_policy::reference)
        .def ("setText", &TabButton::setText, "newText"_a)
        .def ("getText", &TabButton::getText)
        .def ("setIconGlyph", py::overload_cast<const String&> (&TabButton::setIconGlyph), "newGlyph"_a)
        .def ("getIconGlyph", &TabButton::getIconGlyph)
        .def ("setIconImage", &TabButton::setIconImage, "newImage"_a)
        .def ("getIconImage", &TabButton::getIconImage)
        .def ("hasIcon", &TabButton::hasIcon)
        .def ("setClosable", &TabButton::setClosable, "shouldBeClosable"_a)
        .def ("isClosable", &TabButton::isClosable)

        // The tab takes the component over; trampoline_self_life_support keeps a Python subclass alive with it.
        .def ("setCustomComponent", [] (TabButton& self, std::unique_ptr<Component> newComponent)
        {
            self.setCustomComponent (std::move (newComponent));
        }, py::arg ("newComponent").none (true))
        .def ("getCustomComponent", &TabButton::getCustomComponent, py::return_value_policy::reference)

        .def ("isSelected", &TabButton::isSelected)
        .def ("isCloseButtonOver", &TabButton::isCloseButtonOver)
        .def ("isOverflowButton", &TabButton::isOverflowButton)
        .def ("getPreferredLength", &TabButton::getPreferredLength)
        .def ("getFont", &TabButton::getFont, "forSelectedTab"_a)
        .def ("getIconBounds", &TabButton::getIconBounds)
        .def ("getTextBounds", &TabButton::getTextBounds)
        .def ("getCloseBounds", &TabButton::getCloseBounds)
        .def ("getArrowBounds", &TabButton::getArrowBounds);

    py::class_<TabButton::Style> tabButtonStyle (classTabButton, "Style");
    tabButtonStyle.attr ("textColorId") = TabButton::Style::textColorId;
    tabButtonStyle.attr ("textSelectedColorId") = TabButton::Style::textSelectedColorId;
    tabButtonStyle.attr ("hoveredBackgroundColorId") = TabButton::Style::hoveredBackgroundColorId;
    tabButtonStyle.attr ("closeButtonColorId") = TabButton::Style::closeButtonColorId;

    // ============================================================================================ yup::TabBar

    py::class_<TabBar, Component, PyComponent<TabBar>, py::smart_holder> classTabBar (m, "TabBar");

    py::enum_<TabBar::Orientation> (classTabBar, "Orientation")
        .value ("horizontal", TabBar::Orientation::horizontal)
        .value ("vertical", TabBar::Orientation::vertical)
        .export_values();

    py::enum_<TabBar::Variant> (classTabBar, "Variant")
        .value ("pill", TabBar::Variant::pill)
        .value ("underline", TabBar::Variant::underline)
        .export_values();

    py::enum_<TabBar::Layout> (classTabBar, "Layout")
        .value ("natural", TabBar::Layout::natural)
        .value ("fill", TabBar::Layout::fill)
        .export_values();

    py::enum_<TabBar::Overflow> (classTabBar, "Overflow")
        .value ("menu", TabBar::Overflow::menu)
        .value ("scroll", TabBar::Overflow::scroll)
        .value ("shrink", TabBar::Overflow::shrink)
        .export_values();

    classTabBar
        .def (py::init<StringRef>(), "componentID"_a = StringRef())

        .def ("addTab", &TabBar::addTab, "tabId"_a, "text"_a, "insertIndex"_a = -1, py::return_value_policy::reference_internal)
        .def ("removeTab", &TabBar::removeTab, "tabId"_a)
        .def ("clearTabs", &TabBar::clearTabs)
        .def ("moveTab", &TabBar::moveTab, "tabId"_a, "newIndex"_a, "notification"_a = sendNotification)
        .def ("getNumTabs", &TabBar::getNumTabs)
        .def ("getTabId", &TabBar::getTabId, "index"_a)
        .def ("indexOfTab", &TabBar::indexOfTab, "tabId"_a)
        .def ("getTabButton", &TabBar::getTabButton, "tabId"_a, py::return_value_policy::reference_internal)

        .def ("setSelectedTab", &TabBar::setSelectedTab, "tabId"_a, "notification"_a = sendNotification)
        .def ("getSelectedTabId", &TabBar::getSelectedTabId)
        .def ("getSelectedTabIndex", &TabBar::getSelectedTabIndex)

        .def ("setOrientation", &TabBar::setOrientation, "newOrientation"_a)
        .def ("getOrientation", &TabBar::getOrientation)
        .def ("setVariant", &TabBar::setVariant, "newVariant"_a)
        .def ("getVariant", &TabBar::getVariant)
        .def ("setLayout", &TabBar::setLayout, "newLayout"_a)
        .def ("getLayout", &TabBar::getLayout)
        .def ("setOverflow", &TabBar::setOverflow, "newOverflow"_a)
        .def ("getOverflow", &TabBar::getOverflow)
        .def ("setFlipped", &TabBar::setFlipped, "shouldBeFlipped"_a)
        .def ("isFlipped", &TabBar::isFlipped)
        .def ("setReorderable", &TabBar::setReorderable, "shouldBeReorderable"_a)
        .def ("isReorderable", &TabBar::isReorderable)
        .def ("setOverflowText", &TabBar::setOverflowText, "newText"_a)
        .def ("getOverflowText", &TabBar::getOverflowText)
        .def ("setAnimationDuration", &TabBar::setAnimationDuration, "newDurationSeconds"_a)
        .def ("getAnimationDuration", &TabBar::getAnimationDuration)

        .def ("getOverflowButton", &TabBar::getOverflowButton, py::return_value_policy::reference_internal)
        .def ("getScrollOffset", &TabBar::getScrollOffset)
        .def ("getIndicatorBounds", &TabBar::getIndicatorBounds)
        .def ("getTabArea", &TabBar::getTabArea)
        .def ("isFocusIndicatorVisible", &TabBar::isFocusIndicatorVisible)
        .def_readonly_static ("minimumTabLength", &TabBar::minimumTabLength)

        .def_readwrite ("onSelectionChanged", &TabBar::onSelectionChanged,
                        "Called with the newly selected tab, or a null Identifier when the selection is cleared.")
        .def_readwrite ("onTabMoved", &TabBar::onTabMoved,
                        "Called with the tab, its old index and its new index after it moved.")
        .def_readwrite ("onTabCloseRequested", &TabBar::onTabCloseRequested,
                        "Called when the close button of a tab is clicked. When not set, the tab is removed.");

    py::class_<TabBar::Style> tabBarStyle (classTabBar, "Style");
    tabBarStyle.attr ("trackColorId") = TabBar::Style::trackColorId;
    tabBarStyle.attr ("indicatorColorId") = TabBar::Style::indicatorColorId;
    tabBarStyle.attr ("underlineColorId") = TabBar::Style::underlineColorId;
    tabBarStyle.attr ("focusedOutlineColorId") = TabBar::Style::focusedOutlineColorId;

    // ============================================================================================ yup::TabComponent

    py::class_<TabComponent, Component, PyComponent<TabComponent>, py::smart_holder> classTabComponent (m, "TabComponent");

    py::enum_<TabComponent::Placement> (classTabComponent, "Placement")
        .value ("top", TabComponent::Placement::top)
        .value ("bottom", TabComponent::Placement::bottom)
        .value ("left", TabComponent::Placement::left)
        .value ("right", TabComponent::Placement::right)
        .export_values();

    classTabComponent
        .def (py::init<StringRef>(), "componentID"_a = StringRef())

        // Only the owning overload is bound: a page owned by Python could be collected while still shown.
        .def ("addTab", [] (TabComponent& self, const Identifier& tabId, const String& text, std::unique_ptr<Component> content, int insertIndex) -> TabButton&
        {
            return self.addTab (tabId, text, std::move (content), insertIndex);
        }, "tabId"_a, "text"_a, "content"_a, "insertIndex"_a = -1, py::return_value_policy::reference_internal)
        .def ("removeTab", &TabComponent::removeTab, "tabId"_a)
        .def ("getTabContent", &TabComponent::getTabContent, "tabId"_a, py::return_value_policy::reference_internal)
        .def ("getTabBar", py::overload_cast<> (&TabComponent::getTabBar), py::return_value_policy::reference_internal)
        .def ("setTabBarPlacement", &TabComponent::setTabBarPlacement, "newPlacement"_a)
        .def ("getTabBarPlacement", &TabComponent::getTabBarPlacement)
        .def ("setTabBarThickness", &TabComponent::setTabBarThickness, "newThickness"_a)
        .def ("getTabBarThickness", &TabComponent::getTabBarThickness);

    // ============================================================================================ yup::ComboBox

    py::class_<ComboBox, Component, PyComboBox<>, py::smart_holder> classComboBox (m, "ComboBox");

    classComboBox
        .def (py::init<StringRef>(), "componentID"_a = StringRef())

        .def ("addItem", &ComboBox::addItem, "newItemText"_a, "newItemId"_a)
        .def ("addItemList", &ComboBox::addItemList, "itemsToAdd"_a, "firstItemId"_a)
        .def ("addSeparator", &ComboBox::addSeparator)
        .def ("clear", &ComboBox::clear)

        .def ("getNumItems", &ComboBox::getNumItems)
        .def ("getItemText", &ComboBox::getItemText, "index"_a)
        .def ("getItemId", &ComboBox::getItemId, "index"_a)
        .def ("changeItemText", &ComboBox::changeItemText, "index"_a, "newText"_a)

        .def ("getSelectedItemIndex", &ComboBox::getSelectedItemIndex)
        .def ("getSelectedId", &ComboBox::getSelectedId)
        .def ("getText", &ComboBox::getText)
        .def ("setSelectedItemIndex", &ComboBox::setSelectedItemIndex,
              "newItemIndex"_a, "notification"_a = NotificationType::sendNotification)
        .def ("setSelectedId", &ComboBox::setSelectedId,
              "newItemId"_a, "notification"_a = NotificationType::sendNotification)
        .def ("setTextWhenNothingSelected", &ComboBox::setTextWhenNothingSelected, "newPlaceholderText"_a)
        .def ("getTextWhenNothingSelected", &ComboBox::getTextWhenNothingSelected)

        .def ("setEditableText", &ComboBox::setEditableText, "isEditable"_a)
        .def ("isTextEditable", &ComboBox::isTextEditable)
        .def ("isPopupShown", &ComboBox::isPopupShown)

        .def ("selectedItemChanged", &ComboBox::selectedItemChanged,
              "Called when the selected item changes; a Python subclass overrides it.")
        .def_readwrite ("onSelectedItemChanged", &ComboBox::onSelectedItemChanged);

    py::class_<ComboBox::Style> comboBoxStyle (classComboBox, "Style");
    comboBoxStyle.attr ("backgroundColorId") = ComboBox::Style::backgroundColorId;
    comboBoxStyle.attr ("textColorId") = ComboBox::Style::textColorId;
    comboBoxStyle.attr ("borderColorId") = ComboBox::Style::borderColorId;
    comboBoxStyle.attr ("arrowColorId") = ComboBox::Style::arrowColorId;
    comboBoxStyle.attr ("focusedOutlineColorId") = ComboBox::Style::focusedOutlineColorId;
    comboBoxStyle.attr ("cornerRadiusId") = ComboBox::Style::cornerRadiusId;
    comboBoxStyle.attr ("outlineWidthId") = ComboBox::Style::outlineWidthId;
    comboBoxStyle.attr ("focusedOutlineWidthId") = ComboBox::Style::focusedOutlineWidthId;

    // ============================================================================================ yup::TextEditor

    py::class_<TextEditor, Component, PyTextEditor<>, py::smart_holder> classTextEditor (m, "TextEditor");

    classTextEditor
        .def (py::init<StringRef>(), "componentID"_a = StringRef())

        .def ("getText", &TextEditor::getText)
        .def ("setText", &TextEditor::setText, "newText"_a, "notification"_a = NotificationType::sendNotification)
        .def ("insertText", &TextEditor::insertText,
              "textToInsert"_a, "notification"_a = NotificationType::sendNotification)

        .def ("isMultiLine", &TextEditor::isMultiLine)
        .def ("setMultiLine", &TextEditor::setMultiLine, "shouldBeMultiLine"_a)
        .def ("getTabKeySpaces", &TextEditor::getTabKeySpaces)
        .def ("setTabKeySpaces", &TextEditor::setTabKeySpaces, "numSpaces"_a)
        .def ("isReadOnly", &TextEditor::isReadOnly)
        .def ("setReadOnly", &TextEditor::setReadOnly, "shouldBeReadOnly"_a)

        .def ("getCaretPosition", &TextEditor::getCaretPosition)
        .def ("setCaretPosition", &TextEditor::setCaretPosition, "newPosition"_a)
        .def ("isCaretVisible", &TextEditor::isCaretVisible)
        .def ("moveCaretUp", &TextEditor::moveCaretUp, "extendSelection"_a = false)
        .def ("moveCaretDown", &TextEditor::moveCaretDown, "extendSelection"_a = false)
        .def ("moveCaretLeft", &TextEditor::moveCaretLeft, "extendSelection"_a = false)
        .def ("moveCaretRight", &TextEditor::moveCaretRight, "extendSelection"_a = false)
        .def ("moveCaretToStartOfLine", &TextEditor::moveCaretToStartOfLine, "extendSelection"_a = false)
        .def ("moveCaretToEndOfLine", &TextEditor::moveCaretToEndOfLine, "extendSelection"_a = false)
        .def ("moveCaretToStart", &TextEditor::moveCaretToStart, "extendSelection"_a = false)
        .def ("moveCaretToEnd", &TextEditor::moveCaretToEnd, "extendSelection"_a = false)

        .def ("getSelection", &TextEditor::getSelection)
        .def ("setSelection", &TextEditor::setSelection, "newSelection"_a)
        .def ("selectAll", &TextEditor::selectAll)
        .def ("hasSelection", &TextEditor::hasSelection)
        .def ("getSelectedText", &TextEditor::getSelectedText)
        .def ("getSelectedTextAreas", &TextEditor::getSelectedTextAreas)
        .def ("deleteSelectedText", &TextEditor::deleteSelectedText, "notification"_a = NotificationType::sendNotification)

        .def ("copy", &TextEditor::copy)
        .def ("cut", &TextEditor::cut)
        .def ("paste", &TextEditor::paste)

        .def ("getFont", &TextEditor::getFont, "Returns None while the editor uses the theme font.")
        .def ("setFont", &TextEditor::setFont, "newFont"_a)
        .def ("resetFont", &TextEditor::resetFont)
        .def ("getFontSize", &TextEditor::getFontSize, "Returns None while the editor uses the theme font size.")
        .def ("setFontSize", &TextEditor::setFontSize, "newFontSize"_a)
        .def ("resetFontSize", &TextEditor::resetFontSize)

        .def ("getTextBounds", &TextEditor::getTextBounds)
        .def ("getCaretBounds", &TextEditor::getCaretBounds)
        .def ("getScrollOffset", &TextEditor::getScrollOffset)

        .def_readwrite ("onTextChange", &TextEditor::onTextChange);

    // TextEditor implements TextInputTarget, but pybind11 allows only one Python base per class,
    // so the interface's methods are re-exposed here with an explicit TextEditor receiver. Taking
    // the member functions directly would not do: the four that TextInputTarget only declares
    // (everything but the getTextInputRect override) would be registered as TextInputTarget
    // methods, and pybind11 cannot convert a TextEditor instance to TextInputTarget.
    classTextEditor
        .def ("getTextInputRect", [] (const TextEditor& self) { return self.getTextInputRect(); },
              "The screen rectangle being edited, so on-screen keyboards avoid covering it.")
        .def ("requestTextInput", [] (TextEditor& self) { self.requestTextInput(); },
              "Asks the system to start accepting text input, typically from focusGained().")
        .def ("relinquishTextInput", [] (TextEditor& self) { self.relinquishTextInput(); },
              "Tells the system this editor no longer needs text input, typically from focusLost().")
        .def ("updateTextInputRect", [] (TextEditor& self) { self.updateTextInputRect(); },
              "Pushes a moved caret or edited area to the system while text input is active.")
        .def ("isTextInputActive", [] (const TextEditor& self) { return self.isTextInputActive(); });

    py::class_<TextEditor::Style> textEditorStyle (classTextEditor, "Style");
    textEditorStyle.attr ("backgroundColorId") = TextEditor::Style::backgroundColorId;
    textEditorStyle.attr ("textColorId") = TextEditor::Style::textColorId;
    textEditorStyle.attr ("caretColorId") = TextEditor::Style::caretColorId;
    textEditorStyle.attr ("selectionColorId") = TextEditor::Style::selectionColorId;
    textEditorStyle.attr ("outlineColorId") = TextEditor::Style::outlineColorId;
    textEditorStyle.attr ("focusedOutlineColorId") = TextEditor::Style::focusedOutlineColorId;
    textEditorStyle.attr ("cornerRadiusId") = TextEditor::Style::cornerRadiusId;
    textEditorStyle.attr ("outlineWidthId") = TextEditor::Style::outlineWidthId;
    textEditorStyle.attr ("focusedOutlineWidthId") = TextEditor::Style::focusedOutlineWidthId;

    // ============================================================================================ yup::registerGuiWidgetsComponentTypes

    m.def ("registerGuiWidgetsComponentTypes", &registerGuiWidgetsComponentTypes,
           "Registers the type infos of the yup_gui_widgets components into the ComponentTypeRegistry.");
}

// clang-format on

} // namespace yup::Bindings
