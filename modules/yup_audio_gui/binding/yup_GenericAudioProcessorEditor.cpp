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

class GenericAudioProcessorEditor::GroupHeader final : public Component
{
public:
    static constexpr float headerHeight = 38.0f;

    explicit GroupHeader (const String& title)
    {
        setOpaque (false);

        label.setText (title.toUpperCase(), dontSendNotification);
        label.setFont (ApplicationTheme::getGlobalTheme()->getDefaultFont().withHeight (11.0f));
        label.setJustification (Justification::bottomLeft);
        label.setOpacity (0.6f);
        addAndMakeVisible (label);
    }

    void resized() override
    {
        label.setBounds (getLocalBounds().withTrimmedBottom (7.0f));
    }

    void paint (Graphics& g) override
    {
        g.setFillColor (ApplicationTheme::getGlobalTheme()->getPalette (*this).getColor (ThemePalette::Role::outline));
        g.fillRect (0.0f, getHeight() - 1.0f, getWidth(), 1.0f);
    }

private:
    Label label;
};

//==============================================================================

class GenericAudioProcessorEditor::ParameterRow final : public Component
{
public:
    static constexpr float rowHeight = 34.0f;

    ParameterRow (AudioProcessorEditor& editor, AudioParameter::Ptr parameterToShow)
        : parameter (std::move (parameterToShow))
    {
        setOpaque (false);

        const auto font = ApplicationTheme::getGlobalTheme()->getDefaultFont();

        nameLabel.setText (parameter->getName(), dontSendNotification);
        nameLabel.setFont (font.withHeight (14.0f));
        nameLabel.setJustification (Justification::centerLeft);

        valueLabel.setFont (font.withHeight (13.0f));
        valueLabel.setJustification (Justification::centerRight);
        valueLabel.setOpacity (0.75f);

        const auto& range = parameter->getMetadata().valueRange;
        const auto minimum = range.start;
        const auto maximum = range.end;
        const auto numSteps = parameter->getNumSteps();
        const auto stepSize = numSteps > 0 ? (maximum - minimum) / static_cast<float> (numSteps) : 0.0f;

        if (numSteps == 1)
        {
            auto button = std::make_unique<SwitchButton>();

            button->onClick = [this, minimum, maximum, button = button.get()]
            {
                write (button->getToggleState() ? maximum : minimum);
            };

            update = [this, minimum, maximum, button = button.get()]
            {
                button->setToggleState (parameter->getValue() > (minimum + maximum) * 0.5f, dontSendNotification);
            };

            controlSize = { 40.0f, 22.0f };
            control = std::move (button);
        }
        else if (parameter->isEnum() && numSteps > 1)
        {
            auto choice = std::make_unique<ComboBox>();

            for (int step = 0; step <= numSteps; ++step)
                choice->addItem (parameter->convertToString (minimum + stepSize * static_cast<float> (step)), step + 1);

            choice->onSelectedItemChanged = [this, minimum, stepSize, choice = choice.get()]
            {
                if (const auto step = choice->getSelectedItemIndex(); step >= 0)
                    write (minimum + stepSize * static_cast<float> (step));
            };

            update = [this, minimum, stepSize, choice = choice.get()]
            {
                choice->setSelectedId (roundToInt ((parameter->getValue() - minimum) / stepSize) + 1, dontSendNotification);
            };

            control = std::move (choice);
        }
        else if (parameter->isReadOnly())
        {
            // A meter: a bar as long as its value is far into its range
            auto bar = std::make_unique<ProgressBar>();

            update = [this, bar = bar.get()]
            {
                bar->setProgress (parameter->getNormalizedValue(), dontSendNotification);
            };

            controlSize = { 0.0f, 6.0f };
            showsValue = true;
            isMeter = true;
            control = std::move (bar);
        }
        else
        {
            auto slider = std::make_unique<Slider> (Slider::LinearBarHorizontal);

            slider->setRange (minimum, maximum, range.interval);
            slider->setSkewFactor (range.skew);
            slider->setDefaultValue (parameter->getDefaultValue());

            // A drag is one gesture, and a change outside of one, as a turn of the wheel, is its own
            slider->onDragStart = [this] (const MouseEvent&)
            {
                isDragging = true;
                parameter->beginChangeGesture();
            };

            slider->onDragEnd = [this] (const MouseEvent&)
            {
                parameter->endChangeGesture();
                isDragging = false;
            };

            slider->onValueChanged = [this] (double value)
            {
                write (static_cast<float> (value));
            };

            update = [this, slider = slider.get()]
            {
                slider->setValue (parameter->getValue(), dontSendNotification);
            };

            showsValue = true;
            control = std::move (slider);
        }

        // A meter is not a control that was switched off
        if (parameter->isReadOnly() && ! isMeter)
            control->setEnabled (false);

        addAndMakeVisible (nameLabel);
        addAndMakeVisible (*control);

        // A switch and a list already tell their value
        if (showsValue)
            addAndMakeVisible (valueLabel);

        attachment = std::make_unique<AudioParameterAttachment> (editor, parameter, [this]
        {
            update();
            valueLabel.setText (parameter->toString(), dontSendNotification);
        });
    }

    void resized() override
    {
        auto bounds = getLocalBounds();

        nameLabel.setBounds (bounds.removeFromLeft (bounds.getWidth() * 0.34f));

        if (showsValue)
        {
            valueLabel.setBounds (bounds.removeFromRight (jmin (bounds.getWidth(), 104.0f)));
            bounds.removeFromRight (jmin (bounds.getWidth(), 10.0f));
        }

        // A control with a size of its own keeps it, at the start of its column and half way up the row
        bounds = bounds.reduced (0.0f, 5.0f);

        if (controlSize.getHeight() > 0.0f)
            bounds = bounds.withSizeKeepingCenter (bounds.getWidth(), controlSize.getHeight());

        if (controlSize.getWidth() > 0.0f)
            bounds = bounds.removeFromLeft (jmin (bounds.getWidth(), controlSize.getWidth()));

        control->setBounds (bounds);
    }

private:
    void write (float value)
    {
        if (! isDragging)
            parameter->beginChangeGesture();

        parameter->setValueNotifyingHost (value);

        if (! isDragging)
            parameter->endChangeGesture();

        valueLabel.setText (parameter->toString(), dontSendNotification);
    }

    AudioParameter::Ptr parameter;
    Label nameLabel;
    Label valueLabel;
    std::unique_ptr<Component> control;
    std::function<void()> update;
    std::unique_ptr<AudioParameterAttachment> attachment;
    Size<float> controlSize;
    bool showsValue = false;
    bool isMeter = false;
    bool isDragging = false;
};

//==============================================================================

GenericAudioProcessorEditor::GenericAudioProcessorEditor (AudioProcessorBase& processor, int refreshRateHz)
{
    startParameterListening (processor, refreshRateHz);

    content.setOpaque (false);

    String group;

    for (const auto& parameter : processor.getParameters())
    {
        if (const auto path = parameter->getModulePath(); path != group)
        {
            group = path;

            if (group.isNotEmpty())
            {
                auto& header = *groupHeaders.emplace_back (std::make_unique<GroupHeader> (group));

                content.addAndMakeVisible (header);
                items.emplace_back (&header, GroupHeader::headerHeight);
            }
        }

        auto& row = *rows.emplace_back (std::make_unique<ParameterRow> (*this, parameter));

        content.addAndMakeVisible (row);
        items.emplace_back (&row, ParameterRow::rowHeight);
    }

    viewport.setScrollBarsShown (true, false);
    viewport.setViewedComponent (&content);
    addAndMakeVisible (viewport);

    setSize (getPreferredSize().to<float>());
}

GenericAudioProcessorEditor::~GenericAudioProcessorEditor() = default;

//==============================================================================

float GenericAudioProcessorEditor::getContentHeight() const
{
    auto height = topMargin + bottomMargin;

    for (const auto& item : items)
        height += item.second;

    return height;
}

Size<int> GenericAudioProcessorEditor::getPreferredSize() const
{
    return { 440, jlimit (140, 560, roundToInt (getContentHeight())) };
}

void GenericAudioProcessorEditor::resized()
{
    viewport.setBounds (getLocalBounds());

    // The scrollbar keeps its room, so the rows are as wide whether it shows or not
    const auto width = jmax (0.0f, getWidth() - viewport.getVerticalScrollBar().getScrollBarWidth());
    const auto itemWidth = jmax (0.0f, width - sideMargin * 2.0f);

    content.setSize (width, getContentHeight());

    auto y = topMargin;
    for (const auto& [component, height] : items)
    {
        component->setBounds (sideMargin, y, itemWidth, height);
        y += height;
    }
}

void GenericAudioProcessorEditor::paint (Graphics& g)
{
    g.setFillColor (ApplicationTheme::findComponentColor (*this, DocumentWindow::Style::backgroundColorId).value_or (Colors::dimgray));
    g.fillAll();
}

} // namespace yup
