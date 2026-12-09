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

#include <gtest/gtest.h>

#include <vector>

using namespace yup;

//==============================================================================
class GenericAudioProcessorEditorTests : public ::testing::Test
{
protected:
    struct TestProcessor final : AudioProcessor
    {
        TestProcessor()
            : AudioProcessor ("Generic Test", AudioBusLayout ({}, {}))
        {
            addParameter (AudioParameterBuilder().withID ("gain").withName ("Gain").withRange (0.0f, 1.0f).withDefault (0.5f).withModulePath ("Main").build());
            addParameter (AudioParameterBuilder().withID ("bypass").withName ("Bypass").withRange ({ 0.0f, 1.0f, 1.0f }).withModulePath ("Main").build());
            addParameter (AudioParameterBuilder().withID ("shape").withName ("Shape").withRange ({ 0.0f, 2.0f, 1.0f }).withEnum (true).build());
            addParameter (AudioParameterBuilder().withID ("level").withName ("Level").withRange (0.0f, 1.0f).withCategory (AudioParameter::Category::OutputMeter).build());
        }

        void prepareToPlay (const AudioSpec&) override {}

        void releaseResources() override {}

        void processBlock (AudioProcessContext<float>& context) override { ignoreUnused (context); }

        int getCurrentPreset() const noexcept override { return 0; }

        void setCurrentPreset (int) noexcept override {}

        int getNumPresets() const override { return 0; }

        String getPresetName (int) const override { return {}; }

        void setPresetName (int, StringRef) override {}

        bool hasEditor() const override { return true; }
    };

    struct HostRecorder final : AudioParameter::Listener
    {
        void parameterValueChanged (const AudioParameter::Ptr& parameter, int) override { events.add ("value " + parameter->getID()); }

        void parameterGestureBegin (const AudioParameter::Ptr& parameter, int) override { events.add ("begin " + parameter->getID()); }

        void parameterGestureEnd (const AudioParameter::Ptr& parameter, int) override { events.add ("end " + parameter->getID()); }

        StringArray events;
    };

    template <typename ComponentType>
    static void collect (Component& parent, std::vector<ComponentType*>& found)
    {
        for (int index = 0; index < parent.getNumChildComponents(); ++index)
        {
            auto* child = parent.getChildComponent (index);

            if (auto* typed = dynamic_cast<ComponentType*> (child))
                found.push_back (typed);

            collect (*child, found);
        }
    }

    // The controls of the editor of a type, in the order of their parameters
    template <typename ComponentType>
    std::vector<ComponentType*> find()
    {
        std::vector<ComponentType*> found;
        collect (editor, found);
        return found;
    }

    AudioParameter::Ptr getParameter (const char* parameterID) const { return processor.getParameterByID (parameterID); }

    // No timer: the tests drive dispatchPendingParameterChanges() themselves
    TestProcessor processor;
    GenericAudioProcessorEditor editor { processor, 0 };
};

//==============================================================================
TEST_F (GenericAudioProcessorEditorTests, GivesEachParameterAControlOfItsKind)
{
    const auto sliders = find<Slider>();
    ASSERT_EQ (1u, sliders.size());
    EXPECT_FLOAT_EQ (0.5f, static_cast<float> (sliders[0]->getValue()));

    // The meter is a bar, not a control
    EXPECT_EQ (1u, find<ProgressBar>().size());

    EXPECT_EQ (1u, find<SwitchButton>().size());

    const auto lists = find<ComboBox>();
    ASSERT_EQ (1u, lists.size());
    EXPECT_EQ (0, lists[0]->getSelectedItemIndex());
}

TEST_F (GenericAudioProcessorEditorTests, ControlsWriteTheirParameterInsideAGesture)
{
    HostRecorder host;
    getParameter ("gain")->addListener (&host);

    find<Slider>()[0]->setValue (0.75);

    EXPECT_FLOAT_EQ (0.75f, getParameter ("gain")->getValue());
    EXPECT_EQ (StringArray ("begin gain", "value gain", "end gain"), host.events);

    getParameter ("gain")->removeListener (&host);

    find<SwitchButton>()[0]->setToggleState (true);
    EXPECT_FLOAT_EQ (1.0f, getParameter ("bypass")->getValue());

    find<ComboBox>()[0]->setSelectedItemIndex (2);
    EXPECT_FLOAT_EQ (2.0f, getParameter ("shape")->getValue());
}

TEST_F (GenericAudioProcessorEditorTests, ControlsFollowTheirParameter)
{
    getParameter ("gain")->setValue (0.25f);
    getParameter ("bypass")->setValue (1.0f);
    getParameter ("shape")->setValue (1.0f);
    getParameter ("level")->setValue (0.8f);
    editor.dispatchPendingParameterChanges();

    EXPECT_FLOAT_EQ (0.25f, static_cast<float> (find<Slider>()[0]->getValue()));
    EXPECT_FLOAT_EQ (0.8f, static_cast<float> (find<ProgressBar>()[0]->getProgress()));
    EXPECT_TRUE (find<SwitchButton>()[0]->getToggleState());
    EXPECT_EQ (1, find<ComboBox>()[0]->getSelectedItemIndex());
}
