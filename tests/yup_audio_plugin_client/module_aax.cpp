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

// =============================================================================
#define YUP_AUDIO_PLUGIN_ENABLE_AAX 1
#define YupPlugin_Id "test.aax.plugin"
#define YupPlugin_Name "Test AAX Plugin"
#define YupPlugin_Vendor "TestVendor"
#define YupPlugin_Description "Test AAX wrapper for yup"
#define YupPlugin_IsSynth 0
#define YupPlugin_AAX_ManufacturerID 'YupT'
#define YupPlugin_AAX_ProductID 'YtPr'
#define YupPlugin_AAX_PlugInID_Native 'YtNa'
#define YupPlugin_AAX_PlugInID_AudioSuite 'YtAs'

// =============================================================================
#include <yup_audio_processors/yup_audio_processors.h>
#include "yup_TestPluginProcessor.h"

#define YUP_AUDIO_PLUGIN_CREATE_FUNCTION createPluginProcessorAAX
#include <yup_audio_plugin_client/aax/yup_audio_plugin_client_AAX.cpp>

#include <AAX_IACFAutomationDelegate.h>
#include <AAX_IACFController.h>
#include <acfresult.h>

#include <cstring>

extern "C" yup::AudioProcessor* createPluginProcessorAAX()
{
    return new TestPluginProcessor (testPluginBusLayoutStereo());
}

using namespace yup;

// =============================================================================
class AAXWrapperTests : public ::testing::Test
{
protected:
    /** What Pro Tools is to the data model: its controller and its automation delegate.

        A set value request comes back through UpdateParameterNormalizedValue and GenerateCoefficients,
        as Pro Tools answers one.
    */
    class FakeHost final
        : public AAX_IACFController_V2
        , public AAX_IACFAutomationDelegate
    {
    public:
        struct Event
        {
            String type;
            String paramID;
            double value = 0.0;
        };

        IACFUnknown* asUnknown() { return static_cast<AAX_IACFController*> (this); }

        ACFRESULT ACFMETHODCALLTYPE QueryInterface (const acfIID& iid, void** result) override
        {
            const auto is = [&iid] (const acfIID& other)
            {
                return std::memcmp (&iid, &other, sizeof (acfIID)) == 0;
            };

            if (is (IID_IAAXControllerV1) || is (IID_IAAXControllerV2))
                *result = static_cast<AAX_IACFController_V2*> (this);
            else if (is (IID_IAAXAutomationDelegateV1))
                *result = static_cast<AAX_IACFAutomationDelegate*> (this);
            else
                *result = nullptr;

            return *result != nullptr ? ACF_OK : ACF_E_NOINTERFACE;
        }

        acfUInt32 ACFMETHODCALLTYPE AddRef() override { return 1; }

        acfUInt32 ACFMETHODCALLTYPE Release() override { return 1; }

        // AAX_IACFController
        AAX_Result GetEffectID (AAX_IString*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetSampleRate (AAX_CSampleRate* sampleRate) const override
        {
            *sampleRate = 48000.0f;
            return AAX_SUCCESS;
        }

        AAX_Result GetInputStemFormat (AAX_EStemFormat* format) const override
        {
            *format = AAX_eStemFormat_Stereo;
            return AAX_SUCCESS;
        }

        AAX_Result GetOutputStemFormat (AAX_EStemFormat* format) const override
        {
            *format = AAX_eStemFormat_Stereo;
            return AAX_SUCCESS;
        }

        AAX_Result GetSignalLatency (int32_t*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetCycleCount (AAX_EProperty, AAX_CPropertyValue*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetTODLocation (AAX_CTimeOfDay*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result SetSignalLatency (int32_t) override { return AAX_SUCCESS; }

        AAX_Result SetCycleCount (AAX_EProperty*, AAX_CPropertyValue*, int32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result PostPacket (AAX_CFieldIndex field, const void* payload, uint32_t payloadSize) override
        {
            if (field != fieldParameterSequence)
                return AAX_SUCCESS;

            if (failSequencePackets || payloadSize != sizeof (int64))
                return AAX_ERROR_NULL_OBJECT;

            std::memcpy (&postedSequence, payload, sizeof (int64));
            return AAX_SUCCESS;
        }

        AAX_Result GetCurrentMeterValue (AAX_CTypeID, float*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetMeterPeakValue (AAX_CTypeID, float*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result ClearMeterPeakValue (AAX_CTypeID) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetMeterClipped (AAX_CTypeID, AAX_CBoolean*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result ClearMeterClipped (AAX_CTypeID) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetMeterCount (uint32_t*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetNextMIDIPacket (AAX_CFieldIndex*, AAX_CMidiPacket*) override { return AAX_ERROR_UNIMPLEMENTED; }

        // AAX_IACFController_V2
        AAX_Result SendNotification (AAX_CTypeID, const void*, uint32_t) override { return AAX_SUCCESS; }

        AAX_Result GetHybridSignalLatency (int32_t*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result GetCurrentAutomationTimestamp (AAX_CTransportCounter* timestamp) const override
        {
            *timestamp = automationTimestamp;
            return AAX_SUCCESS;
        }

        AAX_Result GetHostName (AAX_IString*) const override { return AAX_ERROR_UNIMPLEMENTED; }

        // AAX_IACFAutomationDelegate
        AAX_Result RegisterParameter (AAX_CParamID) override { return AAX_SUCCESS; }

        AAX_Result UnregisterParameter (AAX_CParamID) override { return AAX_SUCCESS; }

        AAX_Result PostSetValueRequest (AAX_CParamID paramID, double value) const override
        {
            events.push_back ({ "set", paramID, value });

            if (dataModel != nullptr)
            {
                dataModel->UpdateParameterNormalizedValue (paramID, value, AAX_eUpdateSource_Unspecified);
                dataModel->GenerateCoefficients();
            }

            return AAX_SUCCESS;
        }

        AAX_Result PostCurrentValue (AAX_CParamID, double) const override { return AAX_SUCCESS; }

        AAX_Result PostTouchRequest (AAX_CParamID paramID) override
        {
            events.push_back ({ "touch", paramID });
            return AAX_SUCCESS;
        }

        AAX_Result PostReleaseRequest (AAX_CParamID paramID) override
        {
            events.push_back ({ "release", paramID });
            return AAX_SUCCESS;
        }

        AAX_Result GetTouchState (AAX_CParamID, AAX_CBoolean* isTouched) override
        {
            *isTouched = false;
            return AAX_SUCCESS;
        }

        AAX_IEffectParameters* dataModel = nullptr;
        AAX_CTransportCounter automationTimestamp = 0;
        int64 postedSequence = -1;
        bool failSequencePackets = false;
        mutable std::vector<Event> events;
    };

    /** The plugin window of the host, answering the mouse presses the editor offers. */
    class FakeViewContainer final : public AAX_IViewContainer
    {
    public:
        int32_t GetType() override { return AAX_eViewContainer_Type_NULL; }

        void* GetPtr() override { return nullptr; }

        AAX_Result GetModifiers (uint32_t* result) override
        {
            *result = modifiers;
            return AAX_SUCCESS;
        }

        AAX_Result SetViewSize (AAX_Point&) override { return AAX_SUCCESS; }

        AAX_Result GetScalingFactor (float*) const { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result HandleParameterMouseDown (AAX_CParamID paramID, uint32_t mouseDownModifiers) override
        {
            offeredParamIDs.add (paramID);
            offeredModifiers = mouseDownModifiers;
            return handlesMouseDown ? AAX_SUCCESS : AAX_ERROR_UNIMPLEMENTED;
        }

        AAX_Result HandleParameterMouseDrag (AAX_CParamID, uint32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result HandleParameterMouseUp (AAX_CParamID, uint32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result HandleParameterMouseEnter (AAX_CParamID, uint32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result HandleParameterMouseExit (AAX_CParamID, uint32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result HandleMultipleParametersMouseDown (const AAX_CParamID*, uint32_t, uint32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result HandleMultipleParametersMouseDrag (const AAX_CParamID*, uint32_t, uint32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        AAX_Result HandleMultipleParametersMouseUp (const AAX_CParamID*, uint32_t, uint32_t) override { return AAX_ERROR_UNIMPLEMENTED; }

        uint32_t modifiers = 0;
        bool handlesMouseDown = false;
        StringArray offeredParamIDs;
        uint32_t offeredModifiers = 0;
    };

    void SetUp() override
    {
        dataModel.reset (YupAAX_Processor::Create());
        host.dataModel = dataModel.get();

        ASSERT_EQ (AAX_SUCCESS, dataModel->Initialize (host.asUnknown()));
        ASSERT_EQ (AAX_SUCCESS, dataModel->ResetFieldData (fieldPluginInfo, pluginInfo, sizeof (pluginInfo)));

        gain = getProcessor().getParameters()[0];
        host.events.clear();
    }

    void TearDown() override
    {
        gain = nullptr;
        dataModel->Uninitialize();
    }

    YupAAX_Processor& getWrapper() { return static_cast<YupAAX_Processor&> (*dataModel); }

    TestPluginProcessor& getProcessor() { return static_cast<TestPluginProcessor&> (getWrapper().getAudioProcessor()); }

    /** Sends a value the way Pro Tools does, a non zero timestamp meaning automation playback. */
    void sendHostValue (const char* paramID, double value, AAX_CTransportCounter automationTimestamp)
    {
        host.automationTimestamp = automationTimestamp;
        dataModel->UpdateParameterNormalizedValue (paramID, value, AAX_eUpdateSource_Unspecified);
        dataModel->GenerateCoefficients();
        host.automationTimestamp = 0;
    }

    /** Runs one buffer through the algorithm, with the sequence the host delivers along with it. */
    float render (int64 deliveredSequence)
    {
        float left[bufferSize] {}, right[bufferSize] {};
        right[bufferSize - 1] = 1.0f;
        float* channels[] = { left, right };
        int32_t numSamples = bufferSize;
        int32_t bypass = 0;

        YupAlgorithmContext context;
        context.inputChannels = channels;
        context.outputChannels = channels;
        context.bufferSize = &numSamples;
        context.bypass = &bypass;
        context.pluginInfo = pluginInfo;
        context.parameterSequence = &deliveredSequence;

        YupAlgorithmContext* instances[] = { &context };
        yupAAXAlgorithmCallback (reinterpret_cast<void* const*> (instances), instances + 1);
        return right[bufferSize - 1];
    }

    static MouseEvent makePress (MouseEvent::Buttons button)
    {
        return MouseEvent().withButtons (button);
    }

    static constexpr int bufferSize = 64;
    static constexpr const char* gainParamID = "par_0";

    FakeHost host;
    FakeViewContainer viewContainer;
    std::unique_ptr<AAX_CEffectParameters> dataModel;
    alignas (YupPluginInstanceInfo) char pluginInfo[sizeof (YupPluginInstanceInfo)];
    AudioParameter::Ptr gain;
};

// =============================================================================
TEST_F (AAXWrapperTests, SuspensionSilencesInPlaceAudioUntilResumed)
{
    auto& processor = getProcessor();
    processor.suspendProcessing (true);
    EXPECT_FLOAT_EQ (0.0f, render (0));
    EXPECT_EQ (0, processor.processCallCount);

    processor.suspendProcessing (false);
    processor.outputFillValue = 0.5f;
    EXPECT_FLOAT_EQ (0.5f, render (0));
    EXPECT_EQ (1, processor.processCallCount);
}

TEST_F (AAXWrapperTests, AutomationWaitsForTheBufferItBelongsTo)
{
    sendHostValue (gainParamID, 0.25, 1000);

    EXPECT_FLOAT_EQ (0.5f, gain->getNormalizedValue());
    EXPECT_EQ (1, host.postedSequence);

    render (host.postedSequence - 1);
    EXPECT_FLOAT_EQ (0.5f, gain->getNormalizedValue());

    render (host.postedSequence);
    EXPECT_FLOAT_EQ (0.25f, gain->getNormalizedValue());
    EXPECT_EQ (2, getProcessor().processCallCount);
}

TEST_F (AAXWrapperTests, ValuesThatAreNotAutomationLandAtOnce)
{
    sendHostValue (gainParamID, 0.25, 0);

    EXPECT_FLOAT_EQ (0.25f, gain->getNormalizedValue());
}

TEST_F (AAXWrapperTests, LaterImmediateValueIsNotOverwrittenByQueuedAutomation)
{
    sendHostValue (gainParamID, 0.25, 1000);
    sendHostValue (gainParamID, 0.75, 0);

    render (host.postedSequence);
    EXPECT_FLOAT_EQ (0.75f, gain->getNormalizedValue());
}

TEST_F (AAXWrapperTests, AutomationLandsAtOnceWhenTheHostRefusesThePacket)
{
    host.failSequencePackets = true;
    sendHostValue (gainParamID, 0.25, 1000);

    EXPECT_FLOAT_EQ (0.25f, gain->getNormalizedValue());
}

TEST_F (AAXWrapperTests, QueuedAutomationLandsBeforeAChunkIsLoaded)
{
    uint32_t chunkSize = 0;
    ASSERT_EQ (AAX_SUCCESS, dataModel->GetChunkSize ('YUpS', &chunkSize));

    std::vector<char> storage (sizeof (AAX_SPlugInChunk) + chunkSize);
    auto* chunk = reinterpret_cast<AAX_SPlugInChunk*> (storage.data());
    ASSERT_EQ (AAX_SUCCESS, dataModel->GetChunk ('YUpS', chunk));

    sendHostValue (gainParamID, 0.25, 1000);
    const auto queuedSequence = host.postedSequence;

    ASSERT_EQ (AAX_SUCCESS, dataModel->SetChunk ('YUpS', chunk));
    EXPECT_FLOAT_EQ (0.25f, gain->getNormalizedValue());

    // Nothing is left to overwrite what the state restored
    gain->setNormalizedValue (0.9f);
    render (queuedSequence);
    EXPECT_FLOAT_EQ (0.9f, gain->getNormalizedValue());
}

TEST_F (AAXWrapperTests, EditorGestureIsReportedToTheHost)
{
    gain->beginChangeGesture();
    gain->setValueNotifyingHost (0.75f);
    gain->endChangeGesture();

    ASSERT_GE (host.events.size(), 3u);
    EXPECT_EQ (String ("touch"), host.events.front().type);
    EXPECT_EQ (String ("release"), host.events.back().type);

    const auto set = std::find_if (host.events.begin(), host.events.end(), [] (const FakeHost::Event& event)
    {
        return event.type == "set";
    });

    ASSERT_NE (host.events.end(), set);
    EXPECT_EQ (String (gainParamID), set->paramID);
    EXPECT_DOUBLE_EQ (0.75, set->value);

    EXPECT_FLOAT_EQ (0.75f, gain->getValue());
}

TEST_F (AAXWrapperTests, HostValuesDoNotFightAnEditorGesture)
{
    gain->beginChangeGesture();
    gain->setValueNotifyingHost (0.75f);

    sendHostValue (gainParamID, 0.1, 0);
    EXPECT_FLOAT_EQ (0.75f, gain->getValue());

    gain->endChangeGesture();
}

TEST_F (AAXWrapperTests, ParametersMapToTheirAaxIDs)
{
    EXPECT_EQ (String ("par_1"), getWrapper().getAaxParamID (*getProcessor().getParameters()[1]));

    TestPluginProcessor otherProcessor (testPluginBusLayoutStereo());
    EXPECT_TRUE (getWrapper().getAaxParamID (*otherProcessor.getParameters()[1]).isEmpty());
}

// =============================================================================
TEST_F (AAXWrapperTests, HostShortcutOnAParameterGoesToTheHost)
{
    viewContainer.modifiers = AAX_eModifiers_Command | AAX_eModifiers_Control | AAX_eModifiers_Option;
    viewContainer.handlesMouseDown = true;

    EXPECT_TRUE (handleAaxEditorMouseDown (viewContainer, gainParamID, makePress (MouseEvent::leftButton)));
    EXPECT_EQ (StringArray (String (gainParamID)), viewContainer.offeredParamIDs);
    EXPECT_EQ (viewContainer.modifiers, viewContainer.offeredModifiers);
}

TEST_F (AAXWrapperTests, HostShortcutOutsideParametersIsSwallowed)
{
    viewContainer.modifiers = AAX_eModifiers_Command | AAX_eModifiers_Control;

    EXPECT_TRUE (handleAaxEditorMouseDown (viewContainer, {}, makePress (MouseEvent::leftButton)));
    EXPECT_TRUE (viewContainer.offeredParamIDs.isEmpty());
}

TEST_F (AAXWrapperTests, RightClickIsOfferedAsTheSecondaryButton)
{
    viewContainer.modifiers = AAX_eModifiers_Command;

    EXPECT_TRUE (handleAaxEditorMouseDown (viewContainer, gainParamID, makePress (MouseEvent::rightButton)));
    EXPECT_EQ (static_cast<uint32_t> (AAX_eModifiers_Command | AAX_eModifiers_SecondaryButton), viewContainer.offeredModifiers);
}

TEST_F (AAXWrapperTests, ClicksTheHostDoesNotOwnStayInTheEditor)
{
    EXPECT_FALSE (handleAaxEditorMouseDown (viewContainer, gainParamID, makePress (MouseEvent::leftButton)));
    EXPECT_FALSE (handleAaxEditorMouseDown (viewContainer, gainParamID, makePress (MouseEvent::rightButton)));

    viewContainer.modifiers = AAX_eModifiers_Command;
    EXPECT_FALSE (handleAaxEditorMouseDown (viewContainer, gainParamID, makePress (MouseEvent::leftButton)));

    viewContainer.modifiers = AAX_eModifiers_Control | AAX_eModifiers_Option;
    EXPECT_FALSE (handleAaxEditorMouseDown (viewContainer, gainParamID, makePress (MouseEvent::leftButton)));

    EXPECT_EQ (4, viewContainer.offeredParamIDs.size());
}
