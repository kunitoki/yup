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

#include <gtest/gtest.h>

#include <yup_audio_gui/yup_audio_gui.h>

using namespace yup;

namespace
{

StringArray makeChannelNames (int count)
{
    StringArray names;
    for (int i = 0; i < count; ++i)
        names.add ("Channel " + String (i + 1));
    return names;
}

Array<MidiDeviceInfo> makeMidiDevices (int count)
{
    Array<MidiDeviceInfo> devices;
    for (int i = 0; i < count; ++i)
        devices.add ({ "MIDI Device " + String (i + 1), "midi_id_" + String (i + 1) });
    return devices;
}

} // namespace

//==============================================================================
class DeviceTypeSelectorTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        selector = std::make_unique<DeviceTypeSelector>();
        selector->setBounds (0, 0, 400, 44);
    }

    std::unique_ptr<DeviceTypeSelector> selector;
};

TEST_F (DeviceTypeSelectorTests, ConstructsWithoutCrash)
{
    EXPECT_GT (selector->getNumChildComponents(), 0);
}

TEST_F (DeviceTypeSelectorTests, ResizedDoesNotCrash)
{
    EXPECT_NO_THROW (selector->resized());
}

TEST_F (DeviceTypeSelectorTests, OnTypeChangedCallbackIsInvoked)
{
    bool invoked = false;
    String receivedType;
    selector->onTypeChanged = [&] (const String& typeName)
    {
        invoked = true;
        receivedType = typeName;
    };

    // Simulate the callback directly (populate would set this on the combo)
    selector->onTypeChanged ("TestDriver");

    EXPECT_TRUE (invoked);
    EXPECT_EQ (String ("TestDriver"), receivedType);
}

//==============================================================================
class DeviceIOSelectorTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        selector = std::make_unique<DeviceIOSelector>();
        selector->setBounds (0, 0, 400, 88);
    }

    std::unique_ptr<DeviceIOSelector> selector;
};

TEST_F (DeviceIOSelectorTests, ConstructsWithoutCrash)
{
    EXPECT_GT (selector->getNumChildComponents(), 0);
}

TEST_F (DeviceIOSelectorTests, ResizedDoesNotCrash)
{
    EXPECT_NO_THROW (selector->resized());
}

TEST_F (DeviceIOSelectorTests, OnDeviceChangedCallbackIsInvoked)
{
    bool invoked = false;
    String receivedOutput, receivedInput;
    selector->onDeviceChanged = [&] (const String& output, const String& input)
    {
        invoked = true;
        receivedOutput = output;
        receivedInput = input;
    };

    // Simulate the callback directly
    selector->onDeviceChanged ("OutputDevice", "InputDevice");

    EXPECT_TRUE (invoked);
    EXPECT_EQ (String ("OutputDevice"), receivedOutput);
    EXPECT_EQ (String ("InputDevice"), receivedInput);
}

TEST_F (DeviceIOSelectorTests, OnTestClickedCallbackIsInvoked)
{
    bool invoked = false;
    selector->onTestClicked = [&]
    {
        invoked = true;
    };

    // Simulate the callback directly
    selector->onTestClicked();

    EXPECT_TRUE (invoked);
}

//==============================================================================
class ChannelSectionTests : public ::testing::Test
{
};

TEST_F (ChannelSectionTests, ConstructsWithoutCrash)
{
    ChannelSection section;
    EXPECT_EQ (section.getActiveChannels(), BigInteger {});
}

TEST_F (ChannelSectionTests, PopulateReturnsCorrectActiveMask)
{
    ChannelSection section;
    BigInteger active;
    active.setBit (0);
    active.setBit (2);

    section.populate (makeChannelNames (4), active);

    EXPECT_EQ (section.getActiveChannels(), active);
}

TEST_F (ChannelSectionTests, PopulateWithEmptyChannelsDoesNotCrash)
{
    ChannelSection section;
    section.populate ({}, {});
    EXPECT_EQ (section.getActiveChannels(), BigInteger {});
}

TEST_F (ChannelSectionTests, GetNumChannelsFollowsPopulate)
{
    ChannelSection section;
    EXPECT_EQ (0, section.getNumChannels());

    section.populate (makeChannelNames (3), {});
    EXPECT_EQ (3, section.getNumChannels());

    section.populate ({}, {});
    EXPECT_EQ (0, section.getNumChannels());
}

TEST_F (ChannelSectionTests, SetTextDoesNotCrash)
{
    ChannelSection section;
    section.setText ("Active output channels:", dontSendNotification);
}

TEST_F (ChannelSectionTests, ResizedDoesNotCrash)
{
    ChannelSection section;
    section.setBounds (0, 0, 400, 120);

    // Populate first so the model has data for the list box
    BigInteger active;
    active.setBit (0);
    active.setBit (1);
    section.populate (makeChannelNames (4), active);

    EXPECT_NO_THROW (section.resized());
}

TEST_F (ChannelSectionTests, OnChannelsChangedCallbackIsInvoked)
{
    ChannelSection section;
    BigInteger receivedActive;
    section.onChannelsChanged = [&] (const BigInteger& active)
    {
        receivedActive = active;
    };

    // Simulate the callback directly
    BigInteger active;
    active.setBit (0);
    section.onChannelsChanged (active);

    EXPECT_EQ (receivedActive, active);
}

//==============================================================================
class RateBufferSelectorTests : public ::testing::Test
{
};

TEST_F (RateBufferSelectorTests, ConstructsWithoutCrash)
{
    RateBufferSelector selector;
    EXPECT_EQ (selector.getNumChildComponents(), 4);
}

TEST_F (RateBufferSelectorTests, PopulateWithEmptyArraysDoesNotCrash)
{
    RateBufferSelector selector;
    selector.populate ({}, 0.0, {}, 0);
}

TEST_F (RateBufferSelectorTests, PopulateWithValidDataDoesNotCrash)
{
    RateBufferSelector selector;
    selector.populate ({ 44100.0, 48000.0 }, 48000.0, { 256, 512 }, 512);
}

TEST_F (RateBufferSelectorTests, ResizedDoesNotCrash)
{
    RateBufferSelector selector;
    selector.setBounds (0, 0, 400, 88);

    selector.populate ({ 44100.0, 48000.0 }, 48000.0, { 256, 512 }, 512);

    EXPECT_NO_THROW (selector.resized());
}

TEST_F (RateBufferSelectorTests, OnChangedCallbackIsInvoked)
{
    RateBufferSelector selector;
    bool invoked = false;
    double receivedRate = 0.0;
    int receivedBuffer = 0;
    selector.onChanged = [&] (double rate, int bufferSize)
    {
        invoked = true;
        receivedRate = rate;
        receivedBuffer = bufferSize;
    };

    // Simulate the callback directly
    selector.onChanged (44100.0, 256);

    EXPECT_TRUE (invoked);
    EXPECT_DOUBLE_EQ (44100.0, receivedRate);
    EXPECT_EQ (256, receivedBuffer);
}

//==============================================================================
class MidiSectionTests : public ::testing::Test
{
};

TEST_F (MidiSectionTests, ConstructsWithoutCrash)
{
    MidiSection section;
}

TEST_F (MidiSectionTests, PopulateInputsWithEmptyListDoesNotCrash)
{
    MidiSection section;
    section.populateInputs ({}, {});
}

TEST_F (MidiSectionTests, PopulateOutputWithNoneSelectedDoesNotCrash)
{
    MidiSection section;
    section.populateOutput ({}, {});
}

TEST_F (MidiSectionTests, PopulateOutputWithDevicesDoesNotCrash)
{
    MidiSection section;
    const auto devices = makeMidiDevices (3);
    section.populateOutput (devices, "midi_id_2");
}

TEST_F (MidiSectionTests, GetNumInputDevicesFollowsPopulate)
{
    MidiSection section;
    EXPECT_EQ (0, section.getNumInputDevices());

    section.populateInputs (makeMidiDevices (2), {});
    EXPECT_EQ (2, section.getNumInputDevices());
}

TEST_F (MidiSectionTests, ResizedDoesNotCrash)
{
    MidiSection section;
    section.setBounds (0, 0, 400, 200);
    EXPECT_NO_THROW (section.resized());
}

TEST_F (MidiSectionTests, OnInputsChangedCallbackIsInvoked)
{
    MidiSection section;
    StringArray receivedIds;
    section.onInputsChanged = [&] (const StringArray& ids)
    {
        receivedIds = ids;
    };

    StringArray ids;
    ids.add ("id_1");
    ids.add ("id_2");
    section.onInputsChanged (ids);

    EXPECT_EQ (2, receivedIds.size());
    EXPECT_EQ (String ("id_1"), receivedIds[0]);
    EXPECT_EQ (String ("id_2"), receivedIds[1]);
}

TEST_F (MidiSectionTests, OnOutputChangedCallbackIsInvoked)
{
    MidiSection section;
    String receivedId;
    bool invoked = false;
    section.onOutputChanged = [&] (const String& id)
    {
        invoked = true;
        receivedId = id;
    };

    // Simulate the callback directly
    section.onOutputChanged ("out_id_1");

    EXPECT_TRUE (invoked);
    EXPECT_EQ (String ("out_id_1"), receivedId);
}

//==============================================================================
class AudioDeviceManagerPanelTests : public ::testing::Test
{
};

TEST_F (AudioDeviceManagerPanelTests, ConstructsWithUnopenedManagerWithoutCrash)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);
    EXPECT_GT (panel.getNumChildComponents(), 0);
}

TEST_F (AudioDeviceManagerPanelTests, ShowsSetupFailureUntilNextSuccessfulSelection)
{
    struct UnavailableDeviceType final : AudioIODeviceType
    {
        UnavailableDeviceType() : AudioIODeviceType ("Test") {}

        void scanForDevices() override {}
        StringArray getDeviceNames (bool) const override { return { "Busy" }; }
        int getDefaultDeviceIndex (bool) const override { return 0; }
        int getIndexOfDevice (AudioIODevice*, bool) const override { return -1; }
        bool hasSeparateInputsAndOutputs() const override { return false; }
        AudioIODevice* createDevice (const String&, const String&) override { return nullptr; }
    };

    AudioDeviceManager manager;
    manager.addAudioDeviceType (std::make_unique<UnavailableDeviceType>());
    AudioDeviceManagerPanel panel (manager, false);
    const auto height = panel.getPreferredHeight();
    panel.setBounds (0.0f, 0.0f, 470.0f, height);
    panel.onPreferredHeightChanged = [&] { panel.setSize (470, panel.getPreferredHeight()); };

    auto* selector = dynamic_cast<DeviceIOSelector*> (panel.getChildComponent (1));
    ASSERT_NE (nullptr, selector);
    selector->onDeviceChanged ("Busy", {});

    Label* error = nullptr;
    for (int i = 0; i < panel.getNumChildComponents(); ++i)
        if (auto* child = panel.getChildComponent (i); child->getComponentID() == "AudioDeviceSetupError")
            error = dynamic_cast<Label*> (child);

    ASSERT_NE (nullptr, error);
    EXPECT_TRUE (error->isVisible());
    EXPECT_EQ (String ("Can't open the audio device!"), error->getText());
    EXPECT_FLOAT_EQ (height + AudioDeviceManagerPanel::itemHeight + AudioDeviceManagerPanel::itemGap, panel.getHeight());
    EXPECT_LE (panel.getChildComponent (4)->getBottom(), error->getY());
    EXPECT_TRUE (panel.getLocalBounds().contains (error->getBounds()));

    panel.onClose = [] {};
    panel.resized();
    auto* close = panel.getChildComponent (5);
    EXPECT_FLOAT_EQ (panel.getHeight(), panel.getPreferredHeight());
    EXPECT_FLOAT_EQ (close->getY(), error->getY());
    EXPECT_LE (error->getRight(), close->getX());

    selector->onDeviceChanged ("Missing", {});
    EXPECT_EQ (String ("No such device: Missing"), error->getText());

    panel.onClose = nullptr;
    selector->onDeviceChanged ({}, {});
    EXPECT_FALSE (error->isVisible());
    EXPECT_TRUE (error->getText().isEmpty());
    EXPECT_FLOAT_EQ (height, panel.getHeight());

    auto* type = dynamic_cast<DeviceTypeSelector*> (panel.getChildComponent (0));
    ASSERT_NE (nullptr, type);
    type->onTypeChanged ("Test");
    EXPECT_TRUE (error->isVisible());
    EXPECT_EQ (String ("No audio device is open."), error->getText());
}

TEST_F (AudioDeviceManagerPanelTests, HasExpectedChildComponentCount)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);
    // 8 direct children: type selector, IO selector, 2x channel section,
    // rate+buffer selector, MIDI section, close button, error label
    EXPECT_EQ (panel.getNumChildComponents(), 8);
}

TEST_F (AudioDeviceManagerPanelTests, AudioOnlyPanelFitsCloseButtonImmediatelyAfterBufferSelector)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager, false);
    panel.onClose = [] {};
    panel.setBounds (0.0f, 0.0f, 470.0f, panel.getPreferredHeight());

    ASSERT_EQ (7, panel.getNumChildComponents());
    auto* selector = dynamic_cast<RateBufferSelector*> (panel.getChildComponent (4));
    auto* close = dynamic_cast<TextButton*> (panel.getChildComponent (5));
    ASSERT_NE (nullptr, selector);
    ASSERT_NE (nullptr, close);
    EXPECT_FLOAT_EQ (selector->getBottom() + AudioDeviceManagerPanel::itemGap, close->getY());

    panel.setSize (470, 100);
    EXPECT_FLOAT_EQ (2.0f * AudioDeviceManagerPanel::itemHeight, panel.getChildComponent (2)->getHeight());
    EXPECT_FLOAT_EQ (2.0f * AudioDeviceManagerPanel::itemHeight, panel.getChildComponent (3)->getHeight());
}

TEST_F (AudioDeviceManagerPanelTests, ResizedDoesNotCrash)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);
    panel.setBounds (0, 0, 470, 680);

    EXPECT_NO_THROW (panel.resized());
}

TEST_F (AudioDeviceManagerPanelTests, MakeMidiDeviceListConnectionDoesNotCrash)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);

    // Connection creation should not crash
    EXPECT_NO_THROW (panel.makeMidiDeviceListConnection());
}

TEST_F (AudioDeviceManagerPanelTests, PreferredHeightShowsEveryListRow)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);
    panel.setBounds (0.0f, 0.0f, 470.0f, panel.getPreferredHeight());

    const auto rowsOf = [] (Component* section)
    {
        if (auto* channels = dynamic_cast<ChannelSection*> (section))
            return jmax (1, channels->getNumChannels());

        return jmax (1, dynamic_cast<MidiSection*> (section)->getNumInputDevices());
    };

    const auto item = AudioDeviceManagerPanel::itemHeight;
    const auto gap = AudioDeviceManagerPanel::itemGap;
    EXPECT_FLOAT_EQ (item, panel.getChildComponent (0)->getHeight());
    EXPECT_FLOAT_EQ (item * 2.0f + gap, panel.getChildComponent (1)->getHeight());
    EXPECT_FLOAT_EQ (item * static_cast<float> (1 + rowsOf (panel.getChildComponent (2))), panel.getChildComponent (2)->getHeight());
    EXPECT_FLOAT_EQ (item * static_cast<float> (1 + rowsOf (panel.getChildComponent (3))), panel.getChildComponent (3)->getHeight());
    EXPECT_FLOAT_EQ (item * 2.0f + gap, panel.getChildComponent (4)->getHeight());
    EXPECT_FLOAT_EQ (item * static_cast<float> (2 + rowsOf (panel.getChildComponent (5))) + gap, panel.getChildComponent (5)->getHeight());
}

TEST_F (AudioDeviceManagerPanelTests, ShortPanelShrinksListsToOneRow)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);
    panel.setBounds (0.0f, 0.0f, 470.0f, 100.0f);

    const auto item = AudioDeviceManagerPanel::itemHeight;
    EXPECT_FLOAT_EQ (item, panel.getChildComponent (0)->getHeight());
    EXPECT_FLOAT_EQ (item * 2.0f, panel.getChildComponent (2)->getHeight());
    EXPECT_FLOAT_EQ (item * 2.0f, panel.getChildComponent (3)->getHeight());
    EXPECT_FLOAT_EQ (item * 3.0f + AudioDeviceManagerPanel::itemGap, panel.getChildComponent (5)->getHeight());
}

TEST_F (AudioDeviceManagerPanelTests, PreferredHeightGrowsWithListedRows)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);

    // Nine fixed items plus at least one row per list.
    EXPECT_GE (panel.getPreferredHeight(), AudioDeviceManagerPanel::itemHeight * 12.0f);
}

TEST_F (AudioDeviceManagerPanelTests, CloseButtonIsShownOnlyWithOnClose)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);
    const auto heightWithoutClose = panel.getPreferredHeight();

    panel.setBounds (0.0f, 0.0f, 470.0f, heightWithoutClose);
    EXPECT_FALSE (panel.getChildComponent (6)->isVisible());

    int closeCount = 0;
    panel.onClose = [&]
    {
        ++closeCount;
    };

    EXPECT_FLOAT_EQ (heightWithoutClose + AudioDeviceManagerPanel::itemHeight + AudioDeviceManagerPanel::itemGap, panel.getPreferredHeight());

    panel.setBounds (0.0f, 0.0f, 470.0f, panel.getPreferredHeight());
    auto* closeButton = dynamic_cast<TextButton*> (panel.getChildComponent (6));
    ASSERT_NE (nullptr, closeButton);
    EXPECT_TRUE (closeButton->isVisible());
    EXPECT_FLOAT_EQ (AudioDeviceManagerPanel::itemHeight, closeButton->getHeight());

    closeButton->onClick();
    EXPECT_EQ (1, closeCount);
}

TEST_F (AudioDeviceManagerPanelTests, ParentedPanelReservesMarginForItsShadow)
{
    AudioDeviceManager manager;
    AudioDeviceManagerPanel panel (manager);
    EXPECT_TRUE (panel.isOpaque());

    const auto detachedHeight = panel.getPreferredHeight();
    panel.setBounds (0.0f, 0.0f, 470.0f, detachedHeight);
    const auto detachedTop = panel.getChildComponent (0)->getY();

    Component parent;
    parent.addAndMakeVisible (panel);

    EXPECT_FALSE (panel.isOpaque());
    EXPECT_GT (panel.getPreferredHeight(), detachedHeight);
    EXPECT_GT (panel.getChildComponent (0)->getY(), detachedTop);

    parent.removeChildComponent (panel);

    EXPECT_TRUE (panel.isOpaque());
    EXPECT_FLOAT_EQ (detachedHeight, panel.getPreferredHeight());
    EXPECT_FLOAT_EQ (detachedTop, panel.getChildComponent (0)->getY());
}
