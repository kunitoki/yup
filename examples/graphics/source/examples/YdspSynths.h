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

#pragma once

#include <yup_audio_basics/yup_audio_basics.h>
#include <yup_audio_devices/yup_audio_devices.h>
#include <yup_audio_formats/yup_audio_formats.h>
#include <yup_audio_gui/yup_audio_gui.h>
#include <yup_dsp_jit/yup_dsp_jit.h>

#include "YdspPanel.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

//==============================================================================
// The demo colors, taken from the roles of the theme palette so the instrument
// follows palette switches.
namespace
{
yup::Color paletteRoleColor (yup::ThemePalette::Role role) { return yup::ApplicationTheme::getGlobalTheme()->getPalette().getColor (role); }

yup::Color paletteVoidColor() { return paletteRoleColor (yup::ThemePalette::Role::background); }
yup::Color paletteSurfaceColor() { return paletteRoleColor (yup::ThemePalette::Role::surface); }
yup::Color paletteEdgeColor() { return paletteRoleColor (yup::ThemePalette::Role::outline); }
yup::Color paletteInkColor() { return paletteRoleColor (yup::ThemePalette::Role::text); }
yup::Color paletteMutedColor() { return paletteRoleColor (yup::ThemePalette::Role::textMuted); }
yup::Color paletteGlowColor() { return paletteRoleColor (yup::ThemePalette::Role::accent); }
yup::Color paletteGlowSoftColor() { return paletteGlowColor().mixedWith (paletteInkColor(), 0.35f, yup::ColorSpace::SRGB); }
yup::Color paletteRaisedColor() { return paletteRoleColor (yup::ThemePalette::Role::surfaceRaised); }
yup::Color paletteDangerColor() { return yup::Color (0xffff6b5a); }
} // namespace

//==============================================================================
/** A small waveform display fed from the audio thread. */
class YdspSynthOscilloscope : public yup::Component
{
public:
    YdspSynthOscilloscope()
        : Component ("YdspSynthOscilloscope")
    {
    }

    /** Takes the latest audio block. Returns false when it is the block already
        shown (silence, or the audio thread has not produced a new one), in
        which case there is nothing to repaint. */
    bool setRenderData (const std::vector<float>& data)
    {
        if (data == renderData)
            return false;

        renderData = data;
        return true;
    }

    void paint (yup::Graphics& g) override
    {
        g.setFillColor (paletteVoidColor());
        g.fillAll();

        auto bounds = getLocalBounds().reduced (4.0f);
        if (renderData.empty() || bounds.isEmpty())
            return;

        updatePath (bounds);

        auto lineColor = paletteGlowColor();

        g.setStrokeColor (lineColor);
        g.setStrokeWidth (1.0f);
        g.strokePath (path);

        g.setStrokeColor (lineColor.brighter (0.3f));
        g.setStrokeWidth (0.5f);
        g.strokePath (path);
    }

private:
    /** Rebuilds the trace with one column per pixel. Each column spans the
        lowest and highest sample that fall in it, in the order they occur, so
        a block of any length keeps its peaks without a point per sample. */
    void updatePath (const yup::Rectangle<float>& bounds)
    {
        const auto numSamples = renderData.size();
        const auto numColumns = yup::jlimit (std::size_t (1), numSamples, static_cast<std::size_t> (bounds.getWidth()));
        const auto columnWidth = bounds.getWidth() / static_cast<float> (numColumns);
        const auto halfHeight = bounds.getHeight() * 0.5f;

        // Square-root companding keeps a quiet signal visible.
        const auto toY = [&] (float sample)
        {
            const auto shaped = std::copysign (std::sqrt (std::abs (sample)), sample);
            return bounds.getY() + (shaped + 1.0f) * halfHeight;
        };

        path.clear();
        path.reserveSpace (static_cast<int> (numColumns * 2));

        for (std::size_t column = 0; column < numColumns; ++column)
        {
            const auto first = column * numSamples / numColumns;
            const auto last = yup::jmax (first + 1, (column + 1) * numSamples / numColumns);

            auto lowest = first, highest = first;

            for (auto i = first + 1; i < last; ++i)
            {
                if (renderData[i] < renderData[lowest])
                    lowest = i;

                if (renderData[i] > renderData[highest])
                    highest = i;
            }

            const auto x = bounds.getX() + static_cast<float> (column) * columnWidth;
            const auto earlier = yup::jmin (lowest, highest);
            const auto later = yup::jmax (lowest, highest);

            if (column == 0)
                path.moveTo (x, toY (renderData[earlier]));
            else
                path.lineTo (x, toY (renderData[earlier]));

            if (later != earlier)
                path.lineTo (x, toY (renderData[later]));
        }
    }

    std::vector<float> renderData;
    yup::Path path;
};

//==============================================================================
/** A small icon button drawn with the theme's Font Awesome icon font. */
class YdspIconButton : public yup::Button
{
public:
    YdspIconButton (const char* glyphText,
                    yup::Color backgroundColour = paletteSurfaceColor(),
                    yup::Color idleColour = paletteInkColor())
        : Button ("YdspIconButton")
        , glyphText (glyphText)
        , backgroundColour (backgroundColour)
        , idleColour (idleColour)
    {
        setOpaque (false);
        setClickingGrabFocus (false);
    }

    void paintButton (yup::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const auto bounds = yup::Rectangle<float> ((float) b.getX(),
                                                   (float) b.getY(),
                                                   (float) b.getWidth(),
                                                   (float) b.getHeight());

        g.setFillColor (backgroundColour);
        g.fillRoundedRect (bounds, 8.0f);

        if (isButtonOver() || isButtonDown())
        {
            g.setStrokeColor (isButtonDown() ? paletteGlowColor() : paletteEdgeColor());
            g.setStrokeWidth (1.0f);
            g.strokeRoundedRect (bounds, 8.0f);
        }

        auto iconColour = isEnabled()
                            ? (isButtonOver() ? paletteGlowSoftColor() : idleColour)
                            : paletteMutedColor();

        g.setFillColor (iconColour);
        auto iconFont = yup::ApplicationTheme::getGlobalTheme()->getDefaultIconFont();
        g.fillFittedText (yup::String (yup::CharPointer_UTF8 (glyphText)),
                          iconFont.withHeight (bounds.getHeight() * 0.4f),
                          bounds,
                          yup::Justification::center);
    }

private:
    const char* glyphText = nullptr;
    yup::Color backgroundColour;
    yup::Color idleColour;
};

//==============================================================================
/** Plays the YDSP synth patches found in `data/synths/` with extension `.ydsp`.

    Each patch is compiled lazily and paired with a YUI panel. Edited graphs
    without a matching panel use generated controls from their parameter metadata.
*/
class YdspSynthDemo
    : public yup::Component
    , public yup::AudioIODeviceCallback
    , public yup::MidiInputCallback
    , public LoadingDemo
{
public:
    YdspSynthDemo()
        : Component ("YdspSynthDemo")
        , keyboardComponent (keyboardState, yup::MidiKeyboardComponent::horizontalKeyboard)
        , pitchWheelComponent (keyboardState, "PitchWheel")
        , modWheelComponent (keyboardState, "ModWheel")
        , codeEditor (codeDocument)
    {
        setColor (yup::DocumentWindow::Style::backgroundColorId, paletteVoidColor());

        midiCollector.reset (44100.0);
        keyboardState.addListener (&midiCollector);

        keyboardComponent.setAvailableRange (36, 84);
        keyboardComponent.setLowestVisibleKey (48);
        keyboardComponent.setMidiChannel (1);
        keyboardComponent.setVelocity (0.7f);
        addAndMakeVisible (keyboardComponent);

        pitchWheelComponent.setClickingGrabFocus (false);
        pitchWheelComponent.onValueChanged = [this] (double value)
        {
            sendExpressionMessage (yup::MidiMessage::pitchWheel (1, 8192 + static_cast<int> (value * 8191.0)));
        };
        addAndMakeVisible (pitchWheelComponent);

        modWheelComponent.setClickingGrabFocus (false);
        modWheelComponent.onValueChanged = [this] (double value)
        {
            sendExpressionMessage (yup::MidiMessage::controllerEvent (1, 1, static_cast<int> (value * 127.0)));
        };
        addAndMakeVisible (modWheelComponent);

        auto font = yup::ApplicationTheme::getGlobalTheme()->getDefaultFont();

        performanceTabButton = std::make_unique<YdspIconButton> (YUP_ICON_KEYBOARD, paletteRaisedColor());
        performanceTabButton->setClickingGrabFocus (false);
        performanceTabButton->onClick = [this]
        {
            setEditorTabActive (false);
        };
        addAndMakeVisible (*performanceTabButton);

        editorTabButton = std::make_unique<YdspIconButton> (YUP_ICON_PENCIL, paletteRaisedColor());
        editorTabButton->setClickingGrabFocus (false);
        editorTabButton->onClick = [this]
        {
            setEditorTabActive (true);
        };
        addAndMakeVisible (*editorTabButton);

        brandLabel = std::make_unique<yup::Label> ("Brand");
        brandLabel->setText ("YDSP");
        brandLabel->setColor (yup::Label::Style::textFillColorId, paletteInkColor());
        brandLabel->setJustification (yup::Justification::centerLeft);
        brandLabel->setClickingGrabFocus (false);
        brandLabel->setFont (font.withHeight (21.0f).withAxisValue ("wght", 700.0f));
        addAndMakeVisible (*brandLabel);

        synthCombo = std::make_unique<yup::ComboBox> ("Synth");
        synthCombo->setWantsKeyboardFocus (false);
        synthCombo->onSelectedItemChanged = [this]
        {
            selectSynth (synthCombo->getSelectedId() - 1);
        };
        addAndMakeVisible (*synthCombo);

        createSynthNavButtons();

        volumeSlider = std::make_unique<yup::Slider> (yup::Slider::LinearHorizontal, "Volume");
        volumeSlider->setRange ({ 0.0, 1.0 });
        volumeSlider->setValue (0.5);
        volumeSlider->setClickingGrabFocus (false);
        volumeSlider->onValueChanged = [this] (double value)
        {
            masterVolume = static_cast<float> (value);
        };
        addAndMakeVisible (*volumeSlider);

        masterLabel = std::make_unique<yup::Label> ("Master");
        masterLabel->setText ("Master", yup::dontSendNotification);
        masterLabel->setColor (yup::Label::Style::textFillColorId, paletteMutedColor());
        masterLabel->setFont (font.withHeight (12.0f));
        masterLabel->setJustification (yup::Justification::centerLeft);
        addAndMakeVisible (*masterLabel);

        clearButton = std::make_unique<YdspIconButton> (YUP_ICON_SKULL, paletteRaisedColor());
        clearButton->onClick = [this]
        {
            keyboardState.allNotesOff (0);

            focusActiveTab();
        };
        addAndMakeVisible (*clearButton);

#if YUP_WASM
        yup::String dumpText = "Dump Wasm";
#else
        yup::String dumpText = "Dump Asm";
#endif
        dumpAsmButton = std::make_unique<yup::TextButton> (dumpText);
        dumpAsmButton->onClick = [this]
        {
            dumpGeneratedAssembly();
        };
        addChildComponent (*dumpAsmButton); // lives in the editor tab, next to Compile - hidden until that tab is active

        createMidiInputCombo();
        createExpressionControls();

        createEffectInputControls();
        createParamPageControls();
        addChildComponent (panelViewport);

        addAndMakeVisible (oscilloscope);

        codeEditor.setSyntaxDefinition ("ydsp");
        codeEditor.setScheme (yup::CodeEditorScheme::getBuiltIn ("onedark"));
        addChildComponent (codeEditor);

        compileButton = std::make_unique<yup::TextButton> ("Compile");
        compileButton->onClick = [this]
        {
            selectSynth (activeSynthIndex, true);
        };
        addChildComponent (*compileButton);

        fastMathToggle.setButtonText ("Fast Math");
        fastMathToggle.setToggleState (true, yup::dontSendNotification);
        fastMathToggle.setClickingGrabFocus (false);
        addChildComponent (fastMathToggle);

        diagnosticsEditor = std::make_unique<yup::TextEditor> ("diagnostics");
        diagnosticsEditor->setMultiLine (true);
        diagnosticsEditor->setReadOnly (true);
        diagnosticsEditor->setColor (yup::TextEditor::Style::textColorId, paletteDangerColor());
        diagnosticsEditor->setFont (yup::ApplicationTheme::getGlobalTheme()->getDefaultMonospaceFont());
        addChildComponent (*diagnosticsEditor);
        updateTab();

        addLoadingStep ([this]
        {
            loadLogo();

            // CoreMIDI and friends can take a while to come up the first time
            refreshMidiInputCombo();
            midiDeviceListConnection = yup::MidiDeviceListConnection::make ([this]
            {
                refreshMidiInputCombo();
            });
        });

        addLoadingStep ([this]
        {
            loadDrumLoop();
        });

        addLoadingStep ([this]
        {
            loadSynthSources();
        });

        addLoadingStep ([this]
        {
            selectSynth (0); // JIT compiles the first patch
        });

        addLoadingStep ([this]
        {
            // Last, so audioDeviceAboutToStart prepares the compiled graph
            deviceManager.initialiseWithDefaultDevices (0, 2);
        });
    }

    ~YdspSynthDemo() override
    {
        setEnabledMidiInput ({});
        keyboardState.removeListener (&midiCollector);

        deviceManager.removeAudioCallback (this);
        deviceManager.closeAudioDevice();
    }

    //==============================================================================
    // yup::Component

    float measureBrandLabelWidth() const
    {
        auto font = brandLabel->getFont();
        if (! font.has_value())
            return proportionOfWidth (0.05f);

        yup::StyledText styledText;
        {
            auto modifier = styledText.startUpdate();
            modifier.setWrap (yup::StyledText::noWrap);
            modifier.appendText (brandLabel->getText(), *font);
        }

        return styledText.getComputedTextBounds().getWidth();
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        if (bounds.isEmpty())
            return;

        constexpr float rowHeight = 44.0f;
        auto header = bounds.removeFromTop (rowHeight);
        logoBounds = header.removeFromLeft (40.0f).withSizeKeepingCenter (30.0f, 30.0f);
        clearButton->setBounds (header.removeFromRight (40.0f).reduced (3.0f, 5.0f));
        editorTabButton->setBounds (header.removeFromRight (40.0f).reduced (3.0f, 5.0f));
        performanceTabButton->setBounds (header.removeFromRight (40.0f).reduced (3.0f, 5.0f));
        brandLabel->setBounds (header.removeFromLeft (measureBrandLabelWidth() + 12.0f));

        if (header.getWidth() < 248.0f)
            header = bounds.removeFromTop (rowHeight);

        const bool wrapMaster = header.getWidth() < 460.0f;
        auto patchNav = header.removeFromLeft (wrapMaster ? header.getWidth() : std::clamp (header.getWidth() * 0.45f, 248.0f, 420.0f));
        patchPrevButton->setBounds (patchNav.removeFromLeft (40.0f).reduced (3.0f, 5.0f));
        patchNextButton->setBounds (patchNav.removeFromRight (40.0f).reduced (3.0f, 5.0f));
        synthCombo->setBounds (patchNav.reduced (2.0f, 5.0f));

        if (wrapMaster)
            header = bounds.removeFromTop (rowHeight);

        masterLabel->setBounds (header.removeFromLeft (60.0f).reduced (4.0f));
        volumeSlider->setBounds (header.removeFromLeft (std::clamp (header.getWidth() * 0.5f, 96.0f, 220.0f)).reduced (4.0f));
        oscilloscope.setBounds (header.reduced (6.0f));

        const bool midi = midiInputCombo->isVisible();
        const bool audio = inputSourceCombo->isVisible();
        if (midi || audio)
        {
            auto inputs = bounds.removeFromTop (rowHeight);
            const bool wrapExpression = midi && inputs.getWidth() < (audio ? 740.0f : 540.0f);
            if (audio)
            {
                const auto width = midi && wrapExpression ? inputs.getWidth() * 0.5f : std::min (inputs.getWidth(), 208.0f);
                inputSourceCombo->setBounds (inputs.removeFromRight (width).reduced (5.0f));
            }

            if (midi)
            {
                midiInputCombo->setBounds (inputs.removeFromRight (wrapExpression ? inputs.getWidth() : 204.0f).reduced (5.0f));
                layoutExpressionBar (wrapExpression ? bounds.removeFromTop (rowHeight) : inputs);
            }
        }

        railBounds = getLocalBounds().withHeight (bounds.getY());
        keyboardRailBounds = {};

        if (showingEditorTab)
        {
            layoutEditorTab (bounds);
            return;
        }

        if (midi)
        {
            keyboardRailBounds = bounds.removeFromBottom (proportionOfHeight (0.18f));
            auto keyboardRow = keyboardRailBounds.reduced (proportionOfWidth (0.015f), proportionOfHeight (0.015f));
            const auto wheelWidth = std::max (32.0f, proportionOfWidth (0.025f));
            pitchWheelComponent.setBounds (keyboardRow.removeFromLeft (wheelWidth).reduced (2.0f, 0.0f));
            modWheelComponent.setBounds (keyboardRow.removeFromLeft (wheelWidth).reduced (2.0f, 0.0f));
            keyboardComponent.setBounds (keyboardRow.withTrimmedLeft (proportionOfWidth (0.01f)));
        }

        if (! meters.empty())
        {
            bounds.removeFromBottom (proportionOfHeight (0.01f));
            layoutMeters (bounds.removeFromBottom (proportionOfHeight (0.06f)).reduced (proportionOfWidth (0.04f), 0.0f));
        }

        if (panel != nullptr)
        {
            panelViewport.setBounds (bounds);
            const auto width = bounds.getWidth() - (bounds.getHeight() < 420.0f ? 14.0f : 0.0f);
            const auto height = bounds.getHeight() - (width < 640.0f ? 14.0f : 0.0f);
            panel->getView().setSize (std::max (640.0f, width), std::max (420.0f, height));
        }
        else
            layoutParamArea (bounds);
    }

    void paint (yup::Graphics& g) override
    {
        pumpLoading();

        g.setFillColor (findColor (yup::DocumentWindow::Style::backgroundColorId).value_or (paletteVoidColor()));
        g.fillAll();

        paintRail (g, railBounds, true);
        g.setFillColor (paletteGlowColor());
        const auto tab = (showingEditorTab ? editorTabButton : performanceTabButton)->getBounds();
        g.fillRoundedRect (tab.withHeight (2.0f).withY (tab.getBottom() + 1.0f), 1.0f);

        // The white logo on dark palettes, the black one on bright palettes
        const auto& logo = paletteSurfaceColor().getLuminance() > 0.5f ? logoBlackImage : logoImage;
        if (logo.isValid())
            g.drawImage (logo, logoBounds);

        if (! showingEditorTab)
        {
            paintRail (g, keyboardRailBounds, false);
            if (panel == nullptr)
                paintParamCards (g);
            paintMeters (g);
        }
    }

    void paintRail (yup::Graphics& g, yup::Rectangle<float> bounds, bool edgeAtBottom)
    {
        if (bounds.isEmpty())
            return;

        g.setFillColor (paletteSurfaceColor());
        g.fillRect (bounds);

        g.setStrokeColor (paletteEdgeColor());
        g.setStrokeWidth (1.0f);

        const auto edgeY = edgeAtBottom ? bounds.getBottom() : bounds.getY();
        g.strokeLine (yup::Point<float> (bounds.getX(), edgeY), yup::Point<float> (bounds.getRight(), edgeY));
    }

    void mouseDown (const yup::MouseEvent&) override
    {
        focusActiveTab();
    }

    void refreshDisplay (double)
    {
#if YUP_EMSCRIPTEN
        if (workletSetup != nullptr && ! workletSetup->reported && workletSetup->done.load()
            && (workletSetup->result.failed() || renderFailed.load()))
        {
            workletSetup->reported = true;
            showCompileError (workletSetup->result.failed() ? workletSetup->result.getErrorMessage()
                                                            : "Wasm rendering failed. Recompile the patch to restart playback.");
        }
#endif

        if (panel != nullptr && ! showingEditorTab)
            panel->refresh();

        bool waveformChanged = false;

        {
            const yup::AudioLockType::ScopedLockType sl (renderMutex);
            waveformChanged = oscilloscope.setRenderData (renderData);
        }

        if (waveformChanged)
            oscilloscope.repaint();

        if (! meters.empty() && ! showingEditorTab)
        {
            if (auto graph = getCurrentGraph())
                for (auto& meter : meters)
                    meter.value = graph->getOutputValue (meter.name);

            repaint();
        }
    }

    void visibilityChanged() override
    {
        if (! isVisible())
            deviceManager.removeAudioCallback (this);
        else
            deviceManager.addAudioCallback (this);
    }

    //==============================================================================
    // yup::AudioIODeviceCallback

    void audioDeviceAboutToStart (yup::AudioIODevice* device) override
    {
        deviceSampleRate = device->getCurrentSampleRate();
        deviceBufferSize = device->getCurrentBufferSizeSamples();

        renderBuffer.assign (static_cast<size_t> (deviceBufferSize), 0.0f);
        renderBufferRight.assign (static_cast<size_t> (deviceBufferSize), 0.0f);
        renderData.assign (static_cast<size_t> (deviceBufferSize), 0.0f);
        inputBufferL.assign (static_cast<size_t> (deviceBufferSize), 0.0f);
        inputBufferR.assign (static_cast<size_t> (deviceBufferSize), 0.0f);

        midiMessages.ensureSize (4096);

        midiCollector.reset (deviceSampleRate);
        midiCollector.ensureStorageAllocated (4096);

        if (auto graph = getCurrentGraph())
        {
            [[maybe_unused]] const auto result = graph->prepare (deviceSampleRate, deviceBufferSize);
#if YUP_EMSCRIPTEN
            const yup::AudioLockType::ScopedLockType sl (graphLock);
            prepareWorklet (*device, graph, result);
#endif
        }
    }

    void audioDeviceStopped() override
    {
    }

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const yup::AudioIODeviceCallbackContext&) override
    {
        (void) inputChannelData;
        (void) numInputChannels;

        auto graph = getCurrentGraph (true);

        const auto graphOutputs = graph != nullptr ? graph->getOutputStreamCount() : 0;

        const auto silence = [&]
        {
            for (int channel = 0; channel < numOutputChannels; ++channel)
                std::fill_n (outputChannelData[channel], numSamples, 0.0f);
        };

        if (graph == nullptr || graphOutputs < 1 || graphOutputs > 2)
            return silence();

        midiMessages.clear();
        midiCollector.removeNextBlockOfMessages (midiMessages, numSamples);

        if (renderBuffer.size() < static_cast<size_t> (numSamples)
            || renderBufferRight.size() < static_cast<size_t> (numSamples)
            || inputBufferL.size() < static_cast<size_t> (numSamples)
            || inputBufferR.size() < static_cast<size_t> (numSamples))
            return silence();

        yup::YdspOutputBuffer outputBuffers[] = {
            yup::Span<float> (renderBuffer.data(), static_cast<size_t> (numSamples)),
            yup::Span<float> (renderBufferRight.data(), static_cast<size_t> (numSamples))
        };

        const auto graphInputs = graph->getInputStreamCount();

        yup::Span<const yup::YdspInputBuffer> inputBuffersSpan;
        yup::YdspInputBuffer inputBuffers[2] = {};

        if (graphInputs > 0)
        {
            fillEffectInputSource (inputChannelData, numInputChannels, numSamples);

            if (graphInputs == 1)
            {
                for (int sample = 0; sample < numSamples; ++sample)
                    inputBufferL[static_cast<size_t> (sample)] = (inputBufferL[static_cast<size_t> (sample)]
                                                                 + inputBufferR[static_cast<size_t> (sample)])
                                                                * 0.5f;
            }

            inputBuffers[0] = yup::Span<const float> (inputBufferL.data(), static_cast<size_t> (numSamples));

            if (graphInputs > 1)
                inputBuffers[1] = yup::Span<const float> (inputBufferR.data(), static_cast<size_t> (numSamples));

            inputBuffersSpan = yup::Span<const yup::YdspInputBuffer> (inputBuffers, static_cast<size_t> (graphInputs));
        }

        const yup::MidiBuffer* processEventInputs[] { &midiMessages };

        const auto result = graph->process (yup::YdspProcessRequest {
            inputBuffersSpan,
            yup::Span<yup::YdspOutputBuffer> (outputBuffers, static_cast<size_t> (graphOutputs)),
            numSamples,
            yup::Span<const yup::MidiBuffer*> (processEventInputs, graph->getEventInputCount() > 0 ? 1 : 0),
            {}
        });

        if (result != yup::YdspProcessResult::ok)
        {
#if YUP_EMSCRIPTEN
            renderFailed = true;
#endif
            return silence();
        }

        const yup::AudioLockType::ScopedLockType sl (renderMutex);
        const auto volume = masterVolume.load();

        for (int sample = 0; sample < numSamples; ++sample)
        {
            const auto left = std::tanh (renderBuffer[static_cast<size_t> (sample)] * volume);
            const auto right = graphOutputs > 1
                                 ? std::tanh (renderBufferRight[static_cast<size_t> (sample)] * volume)
                                 : left;

            for (int channel = 0; channel < numOutputChannels; ++channel)
                outputChannelData[channel][sample] = (channel % 2) == 0 ? left : right;

            renderData[static_cast<size_t> (sample)] = graphOutputs > 1 ? (left + right) * 0.5f : left;
        }
    }

    //==============================================================================
    // yup::MidiInputCallback

    void handleIncomingMidiMessage (yup::MidiInput*, const yup::MidiMessage& message) override
    {
        // Sysex is of no use to the graph, and reading it back on the audio thread allocates.
        if (message.isSysEx())
            return;

        keyboardState.processNextMidiEvent (message);

        if (! message.isNoteOnOrOff())
            midiCollector.addMessageToQueue (message);
    }

private:
    //==============================================================================
    // MIDI input and expression controls

    void createMidiInputCombo()
    {
        midiInputCombo = std::make_unique<yup::ComboBox> ("MIDI In");
        midiInputCombo->setWantsKeyboardFocus (false);
        midiInputCombo->onSelectedItemChanged = [this]
        {
            const int index = midiInputCombo->getSelectedId() - 1;

            setEnabledMidiInput (index > 0 && index <= midiInputDevices.size()
                                     ? midiInputDevices.getReference (index - 1).identifier
                                     : yup::String());
        };
        addAndMakeVisible (*midiInputCombo);
    }

    void refreshMidiInputCombo()
    {
        const auto previouslyEnabled = enabledMidiInput;

        midiInputDevices = yup::MidiInput::getAvailableDevices();

        midiInputCombo->clear();
        midiInputCombo->addItem ("MIDI In: None", 1);

        int selectedIndex = 0;

        for (int i = 0; i < midiInputDevices.size(); ++i)
        {
            midiInputCombo->addItem (midiInputDevices.getReference (i).name, i + 2);

            if (midiInputDevices.getReference (i).identifier == previouslyEnabled)
                selectedIndex = i + 1;
        }

        if (selectedIndex == 0 && ! midiInputDevices.isEmpty())
        {
            setEnabledMidiInput (midiInputDevices.getReference (0).identifier);
            selectedIndex = 1;
        }

        midiInputCombo->setSelectedItemIndex (selectedIndex, yup::dontSendNotification);
    }

    void setEnabledMidiInput (const yup::String& deviceIdentifier)
    {
        if (enabledMidiInput.isNotEmpty())
        {
            deviceManager.removeMidiInputDeviceCallback (enabledMidiInput, this);
            deviceManager.setMidiInputDeviceEnabled (enabledMidiInput, false);
        }

        enabledMidiInput = deviceIdentifier;

        if (enabledMidiInput.isNotEmpty())
        {
            deviceManager.setMidiInputDeviceEnabled (enabledMidiInput, true);
            deviceManager.addMidiInputDeviceCallback (enabledMidiInput, this);
        }
    }

    void sendExpressionMessage (yup::MidiMessage message)
    {
        message.setTimeStamp (yup::Time::getMillisecondCounterHiRes() * 0.001);

        midiCollector.addMessageToQueue (message);
    }

    void createExpressionControls()
    {
        auto font = yup::ApplicationTheme::getGlobalTheme()->getDefaultFont();

        const auto addControl = [&] (const char* caption,
                                     double minValue,
                                     double maxValue,
                                     double initialValue,
                                     double stepSize)
        {
            auto* label = expressionLabels.add (std::make_unique<yup::Label> (yup::String ("ExprLabel") + caption));
            label->setText (caption, yup::dontSendNotification);
            label->setColor (yup::Label::Style::textFillColorId, paletteMutedColor());
            label->setFont (font.withHeight (13.0f));
            label->setJustification (yup::Justification::centerLeft);
            label->setWantsMouseEvents (false, false);
            addAndMakeVisible (*label);

            auto* slider = expressionSliders.add (std::make_unique<yup::Slider> (yup::Slider::LinearHorizontal, caption));
            slider->setRange (minValue, maxValue, stepSize);
            slider->setValue (initialValue, yup::dontSendNotification);
            slider->setDefaultValue (initialValue);
            slider->setClickingGrabFocus (false);
            addAndMakeVisible (*slider);

            return slider;
        };

        addControl ("Press", 0.0, 1.0, 0.0, 0.0)->onValueChanged = [this] (double value)
        {
            sendExpressionMessage (yup::MidiMessage::channelPressureChange (1, static_cast<int> (value * 127.0)));
        };

        addControl ("Slide", 0.0, 1.0, 0.5, 0.0)->onValueChanged = [this] (double value)
        {
            sendExpressionMessage (yup::MidiMessage::controllerEvent (1, 74, static_cast<int> (value * 127.0)));
        };

        addControl ("Prog", 0.0, 7.0, 0.0, 1.0)->onValueChanged = [this] (double value)
        {
            sendExpressionMessage (yup::MidiMessage::programChange (1, static_cast<int> (value)));
        };
    }

    //==============================================================================
    // Meters

    struct MeterDisplay
    {
        yup::String name;
        float value = 0.0f;
        yup::Rectangle<float> bounds;
    };

    void rebuildMeters (const yup::YdspAudioGraph& graph)
    {
        meters.clear();

        for (int i = 0; i < graph.getOutputValueCount(); ++i)
            meters.push_back ({ graph.getOutputValueName (i), 0.0f, {} });
    }

    void layoutMeters (yup::Rectangle<float> bounds)
    {
        if (meters.empty())
            return;

        const float cellWidth = bounds.getWidth() / static_cast<float> (meters.size());

        for (size_t i = 0; i < meters.size(); ++i)
            meters[i].bounds = yup::Rectangle<float> (bounds.getX() + static_cast<float> (i) * cellWidth,
                                                      bounds.getY(),
                                                      cellWidth,
                                                      bounds.getHeight())
                                   .reduced (6.0f, 2.0f);
    }

    void paintMeters (yup::Graphics& g)
    {
        auto font = yup::ApplicationTheme::getGlobalTheme()->getDefaultMonospaceFont().withHeight (12.0f);

        for (const auto& meter : meters)
        {
            auto track = meter.bounds;
            auto caption = track.removeFromTop (track.getHeight() * 0.5f);

            g.setFillColor (paletteMutedColor());
            g.fillFittedText (meter.name, font, caption, yup::Justification::centerLeft);

            g.setFillColor (paletteEdgeColor());
            g.fillRoundedRect (track, 3.0f);

            const auto filled = std::clamp (meter.value, 0.0f, 1.0f);
            if (filled > 0.0f)
            {
                g.setFillColor (paletteGlowColor());
                g.fillRoundedRect (track.withWidth (track.getWidth() * filled), 3.0f);
            }
        }
    }

    //==============================================================================
    // Synth loading

    struct SynthSource
    {
        std::string name;
        std::string path;
        std::string source;
        std::shared_ptr<yup::YdspAudioGraph> graph {};
        bool fastMath = true;

        yup::String displayName() const
        {
            std::string text;
            for (size_t i = 0; i < name.size(); ++i)
            {
                if (i > 0 && std::isupper (static_cast<unsigned char> (name[i]))
                    && (std::islower (static_cast<unsigned char> (name[i - 1]))
                        || (i + 1 < name.size() && std::islower (static_cast<unsigned char> (name[i + 1])))))
                    text += ' ';

                text += name[i];
            }
            return yup::String (text);
        }
    };

    yup::String activeSynthStem() const
    {
        return activeSynthIndex >= 0 ? yup::String (synthSources[static_cast<size_t> (activeSynthIndex)].name) : yup::String();
    }

    void loadSynthSources()
    {
        synthSources.clear();

        auto synthsFolder = getAssetPath ("data/synths");
        if (synthsFolder.isDirectory())
        {
            for (yup::DirectoryEntry entry : yup::RangedDirectoryIterator (synthsFolder, false, "*.ydsp", yup::File::findFiles))
            {
                if (! entry.isDirectory() && ! entry.isHidden())
                {
                    auto patchFile = entry.getFile();
                    synthSources.push_back ({ patchFile.getFileNameWithoutExtension().toStdString(),
                                              patchFile.getFullPathName().toStdString(),
                                              patchFile.loadFileAsString().toStdString() });
                }
            }
        }

        std::sort (synthSources.begin(), synthSources.end(), [] (const SynthSource& a, const SynthSource& b)
        {
            return a.name < b.name;
        });

        synthCombo->clear();

        for (int i = 0; i < static_cast<int> (synthSources.size()); ++i)
            synthCombo->addItem (synthSources[static_cast<size_t> (i)].displayName(), i + 1);
    }

    void selectSynth (int index, bool fromEditor = false)
    {
        if (index < 0 || index >= static_cast<int> (synthSources.size()))
            return;

        auto& source = synthSources[static_cast<size_t> (index)];
        yup::YdspCompileOptions options;
        options.fastMath = fastMathToggle.getToggleState();

        auto graph = source.graph;
        const auto text = fromEditor ? codeEditor.getText() : yup::String (source.source);
        if (fromEditor || ! graph || source.fastMath != options.fastMath)
        {
            yup::YdspCompiler compiler;
            auto result = compiler.compile (text, options, source.path);
            if (! result.wasOk())
            {
                showCompileError (source.displayName() + ": " + compiler.getDiagnostics().toString());
                return;
            }

            graph = std::move (result).getValue();
            if (graph->getInputStreamCount() > 2 || graph->getOutputStreamCount() < 1 || graph->getOutputStreamCount() > 2)
            {
                showCompileError (source.displayName() + ": the demo supports up to two inputs and one or two outputs.");
                return;
            }
        }

        auto prepared = yup::Result::ok();
        {
            const yup::AudioLockType::ScopedLockType audioLock (deviceManager.getAudioCallbackLock());

            if (deviceBufferSize > 0 && graph != getCurrentGraph())
                prepared = graph->prepare (deviceSampleRate, deviceBufferSize);

            if (prepared.wasOk())
            {
                const yup::AudioLockType::ScopedLockType sl (graphLock);
                if (fromEditor && currentGraph && source.graph == currentGraph)
                    graph->transferPersistentStateFrom (*currentGraph);

                currentGraph = graph;
#if YUP_EMSCRIPTEN
                if (auto* device = deviceManager.getCurrentAudioDevice())
                    prepareWorklet (*device, graph);
#endif
            }
        }

        if (prepared.failed())
        {
            showCompileError (source.displayName() + ": " + prepared.getErrorMessage());
            return;
        }

        // The callback lock above drained readers of the old graph. Release the
        // cache reference here, outside both locks, on the message thread.
#if YUP_EMSCRIPTEN
        if (source.graph && source.graph != graph)
        {
            source.graph->releaseKernelsInCurrentRealm();
            if (auto* device = deviceManager.getCurrentAudioDevice(); device != nullptr && device->isOpen())
                if (! yup::postToAudioWorklet (*device, [old = source.graph] { old->releaseKernelsInCurrentRealm(); }))
                    showCompileError ("Cannot schedule cleanup of the previous audio worklet kernels.");
        }
#endif
        source.graph = graph;
        source.fastMath = options.fastMath;
        if (fromEditor)
            source.source = text.toStdString();
        else
            codeEditor.setText (text);

        activeSynthIndex = index;
        synthCombo->setSelectedItemIndex (index, yup::dontSendNotification);
        updateSynthNavButtons();
        hasCompileError = false;
        rebuildParamUI (graph);
        updateTab();
    }

    std::shared_ptr<yup::YdspAudioGraph> getCurrentGraph ([[maybe_unused]] bool forPlayback = false) const
    {
        const yup::AudioLockType::ScopedLockType sl (graphLock);
#if YUP_EMSCRIPTEN
        if (forPlayback && (workletSetup == nullptr || ! workletSetup->done.load() || workletSetup->result.failed() || renderFailed.load()))
            return {};
#endif
        return currentGraph;
    }

#if YUP_EMSCRIPTEN
    struct WorkletSetup
    {
        yup::Result result = yup::Result::ok();
        std::atomic<bool> done { false };
        bool reported = false;
    };

    void prepareWorklet (yup::AudioIODevice& device, const std::shared_ptr<yup::YdspAudioGraph>& graph, yup::Result result = yup::Result::ok())
    {
        renderFailed = false;
        workletSetup = std::make_shared<WorkletSetup>();
        if (result.wasOk() && yup::postToAudioWorklet (device, [graph, setup = workletSetup]
            {
                setup->result = graph->prewarmKernels();
                setup->done = true;
            }))
            return;

        workletSetup->result = result.failed() ? result : yup::Result::fail ("Cannot schedule audio worklet preparation.");
        workletSetup->done = true;
    }
#endif

    //==============================================================================
    // Performance / Editor tab switching

    void setEditorTabActive (bool active)
    {
        if (showingEditorTab == active)
            return;

        showingEditorTab = active;
        updateTab();
    }

    void focusActiveTab()
    {
        if (showingEditorTab)
            codeEditor.takeKeyboardFocus();
        else if (keyboardComponent.isVisible())
            keyboardComponent.takeKeyboardFocus();
    }

    void updateTab()
    {
        const bool visible = ! showingEditorTab;
        const auto graph = getCurrentGraph();
        const bool midi = visible && graph && graph->getEventInputCount() > 0;

        keyboardComponent.setVisible (midi);
        pitchWheelComponent.setVisible (midi);
        modWheelComponent.setVisible (midi);
        midiInputCombo->setVisible (midi);
        inputSourceCombo->setVisible (visible && graph && graph->getInputStreamCount() > 0);
        panelViewport.setVisible (visible && panel != nullptr);

        for (auto* slider : expressionSliders)
            slider->setVisible (midi);

        for (auto* label : expressionLabels)
            label->setVisible (midi);

        for (auto* slider : paramSliders)
            slider->setVisible (visible);

        for (auto* label : paramLabels)
            label->setVisible (visible);

        for (auto* valueLabel : paramValueLabels)
            valueLabel->setVisible (visible);

        setParamPageControlsVisible (paramPageCount > 1);
        codeEditor.setVisible (showingEditorTab);
        compileButton->setVisible (showingEditorTab);
        compileButton->setEnabled (activeSynthIndex >= 0);
        fastMathToggle.setVisible (showingEditorTab);
        dumpAsmButton->setVisible (showingEditorTab);
        diagnosticsEditor->setVisible (showingEditorTab && hasCompileError);
        resized();
        focusActiveTab();
        repaint();
    }

    void showCompileError (const yup::String& diagnostics)
    {
        diagnosticsEditor->setText (diagnostics, yup::dontSendNotification);
        YUP_DBG ("Compile error:\n" << diagnostics);

        hasCompileError = true;
        synthCombo->setSelectedItemIndex (activeSynthIndex, yup::dontSendNotification);
        showingEditorTab = true;
        updateTab();
    }

    //==============================================================================
    // Parameter sliders

    void rebuildParamUI (const std::shared_ptr<yup::YdspAudioGraph>& source)
    {
        panelViewport.setViewedComponent (nullptr);
        panel.reset();
        paramSliders.clear();
        paramLabels.clear();
        paramValueLabels.clear();

        const auto& graph = *source;
        rebuildMeters (graph);

        paramPageIndex = 0;
        paramPageCount = 1;
        paramCardBounds.clear();

        panel = std::make_unique<YdspPanel> (source);
        const auto file = getAssetPath ("data/synths").getChildFile ("ui").getChildFile (activeSynthStem() + ".yui");
        const auto loaded = panel->load (file);
        if (loaded.wasOk())
        {
            panelViewport.setViewedComponent (&panel->getView());
            return;
        }

        yup::Logger::writeToLog (activeSynthStem() + ": using generated controls: " + loaded.getErrorMessage());
        panel.reset();

        auto font = yup::ApplicationTheme::getGlobalTheme()->getDefaultFont();
        auto monospaceFont = yup::ApplicationTheme::getGlobalTheme()->getDefaultMonospaceFont();

        const auto accentColor = paletteGlowColor();

        for (int i = 0; i < graph.getParameterCount(); ++i)
        {
            const auto& info = graph.getParameterInfo (i);
            if (info.type != yup::YdspElementType::float32)
                continue;

            const auto step = info.isDiscrete()
                                ? (info.maxValue - info.minValue) / static_cast<double> (info.discreteValues.size() - 1)
                                : 0.0;

            const auto sliderStep = info.isDiscrete() ? step : info.stepSize;

            const auto current = graph.getParameter (info.name);
            const auto valueString = info.isDiscrete() ? info.labelForValue (current) : yup::String (current, 3);

            auto slider = paramSliders.add (std::make_unique<yup::Slider> (yup::Slider::RotaryVerticalDrag));
            slider->setRange (info.minValue, info.maxValue, sliderStep);

            std::optional<float> mid;
            if (info.midValue.has_value())
                mid = static_cast<float> (*info.midValue);

            if (mid.has_value() && ! info.isDiscrete())
                slider->setSkewFactorFromMidpoint (static_cast<double> (*mid));

            slider->setDefaultValue (info.defaultValue);
            slider->setNumDecimalPlacesToDisplay (3);
            slider->setValue (current, yup::dontSendNotification);
            slider->setClickingGrabFocus (false);
            slider->setColor (yup::Slider::Style::trackColorId, paletteEdgeColor());
            slider->setColor (yup::Slider::Style::thumbColorId, accentColor);
            slider->setColor (yup::Slider::Style::thumbOverColorId, paletteGlowSoftColor());
            slider->setColor (yup::Slider::Style::thumbDownColorId, accentColor.brighter (0.3f));
            addAndMakeVisible (slider);

            auto label = paramLabels.add (std::make_unique<yup::Label> (yup::String ("ParamLabel") + yup::String (i)));
            label->setText (yup::String (info.displayName), yup::dontSendNotification);
            label->setColor (yup::Label::Style::textFillColorId, paletteMutedColor());
            label->setFont (font.withHeight (14.0f));
            label->setJustification (yup::Justification::center);
            label->setWantsMouseEvents (false, false);
            addAndMakeVisible (*label);

            auto valueLabel = paramValueLabels.add (std::make_unique<yup::Label> (yup::String ("ParamValue") + yup::String (i)));
            valueLabel->setText (valueString, yup::dontSendNotification);
            valueLabel->setColor (yup::Label::Style::textFillColorId, paletteInkColor());
            valueLabel->setFont (monospaceFont.withHeight (13.0f));
            valueLabel->setJustification (yup::Justification::center);
            valueLabel->setWantsMouseEvents (false, false);
            addAndMakeVisible (*valueLabel);

            slider->onValueChanged = [this, name = info.name, valueLabel, &info, step] (double value)
            {
                if (auto graph = getCurrentGraph())
                    graph->setParameter (name, static_cast<float> (value));

                valueLabel->setText (step > 0.0 ? info.labelForValue (value)
                                                : yup::String (value, 3),
                                     yup::dontSendNotification);
            };
        }
    }

    void paintParamCards (yup::Graphics& g)
    {
        for (const auto& card : paramCardBounds)
        {
            g.setFillColor (paletteSurfaceColor());
            g.fillRoundedRect (card, 14.0f);

            g.setStrokeColor (paletteEdgeColor());
            g.setStrokeWidth (1.0f);
            g.strokeRoundedRect (card, 14.0f);
        }
    }

    void layoutParamArea (yup::Rectangle<float> bounds)
    {
        const int total = paramSliders.size();

        if (total == 0)
        {
            paramPageCount = 1;
            paramPageIndex = 0;
            setParamPageControlsVisible (false);
            return;
        }

        constexpr float navHeight = 40.0f;

        yup::Rectangle<float> gridBounds;
        yup::Rectangle<float> navBounds;

        if (total > computeParamPageCapacity (bounds))
        {
            navBounds = bounds.removeFromTop (navHeight);
            gridBounds = bounds;
        }
        else
        {
            gridBounds = bounds;
        }

        const int capacity = computeParamPageCapacity (gridBounds);
        paramPageCount = std::max (1, (total + capacity - 1) / capacity);
        paramPageIndex = std::clamp (paramPageIndex, 0, paramPageCount - 1);

        const int startIndex = paramPageIndex * capacity;
        const int countOnPage = std::min (capacity, total - startIndex);

        layoutParamSliders (gridBounds, startIndex, countOnPage);

        setParamPageControlsVisible (paramPageCount > 1);

        if (paramPageCount > 1)
            layoutParamNav (navBounds);
    }

    int computeParamPageCapacity (const yup::Rectangle<float>& bounds) const
    {
        constexpr float minKnobCell = 110.0f;
        constexpr int maxKnobsPerPage = 8;

        const int columns = std::max (1, (int) std::floor (bounds.getWidth() / minKnobCell));
        const int rows = std::max (1, (int) std::floor (bounds.getHeight() / minKnobCell));

        return std::min (columns * rows, maxKnobsPerPage);
    }

    void layoutParamSliders (yup::Rectangle<float> bounds, int startIndex, int countOnPage)
    {
        paramCardBounds.clear();

        const int total = paramSliders.size();

        if (total == 0 || countOnPage <= 0)
        {
            for (int i = 0; i < total; ++i)
            {
                paramSliders.getUnchecked (i)->setVisible (false);
                paramLabels.getUnchecked (i)->setVisible (false);
                paramValueLabels.getUnchecked (i)->setVisible (false);
            }

            return;
        }

        auto grid = bounds.reduced (proportionOfWidth (0.04f), proportionOfHeight (0.02f));

        constexpr float maxCellSize = 200.0f;
        int columns = 1;
        float cellSize = 0.0f;

        for (int c = 1; c <= countOnPage; ++c)
        {
            const int rows = (countOnPage + c - 1) / c;
            const float candidate = std::min ({ grid.getWidth() / static_cast<float> (c),
                                                grid.getHeight() / static_cast<float> (rows),
                                                maxCellSize });

            if (candidate > cellSize)
            {
                cellSize = candidate;
                columns = c;
            }
        }

        const int rows = (countOnPage + columns - 1) / columns;
        const float gridWidth = cellSize * static_cast<float> (columns);
        const float gridHeight = cellSize * static_cast<float> (rows);
        const float originX = grid.getX() + (grid.getWidth() - gridWidth) * 0.5f;
        const float originY = grid.getY() + (grid.getHeight() - gridHeight) * 0.5f;

        paramCardBounds.reserve (static_cast<size_t> (countOnPage));

        for (int i = 0; i < total; ++i)
        {
            const bool onPage = i >= startIndex && i < startIndex + countOnPage;

            paramSliders.getUnchecked (i)->setVisible (onPage);
            paramLabels.getUnchecked (i)->setVisible (onPage);
            paramValueLabels.getUnchecked (i)->setVisible (onPage);

            if (! onPage)
                continue;

            const int local = i - startIndex;
            const float col = static_cast<float> (local % columns);
            const float row = static_cast<float> (local / columns);

            auto card = yup::Rectangle<float> (originX + col * cellSize, originY + row * cellSize, cellSize, cellSize)
                            .reduced (9.0f);
            paramCardBounds.push_back (card);

            auto cell = card.reduced (10.0f);

            const float captionHeight = std::clamp (cell.getHeight() * 0.13f, 12.0f, 18.0f);
            auto labelBounds = cell.removeFromTop (captionHeight);
            auto valueBounds = cell.removeFromBottom (captionHeight);

            auto knobArea = cell.largestFittingSquare();
            paramSliders.getUnchecked (i)->setBounds (knobArea);

            paramLabels.getUnchecked (i)->setBounds (labelBounds);
            paramValueLabels.getUnchecked (i)->setBounds (valueBounds);
        }
    }

    void setParamPageControlsVisible (bool visible)
    {
        paramPrevButton->setVisible (visible && ! showingEditorTab);
        paramNextButton->setVisible (visible && ! showingEditorTab);
        paramPageLabel->setVisible (visible && ! showingEditorTab);
    }

    void layoutParamNav (yup::Rectangle<float> bounds)
    {
        auto area = bounds.reduced (proportionOfWidth (0.03f), 1.0f);

        const auto buttonWidth = std::max (area.getHeight(), 32.0f);
        paramPrevButton->setBounds (area.removeFromLeft (buttonWidth).reduced (2.0f));
        paramNextButton->setBounds (area.removeFromRight (buttonWidth).reduced (2.0f));
        paramPageLabel->setBounds (area);

        paramPageLabel->setText (yup::String (paramPageIndex + 1) + " / " + yup::String (paramPageCount),
                                 yup::dontSendNotification);

        paramPrevButton->setEnabled (paramPageIndex > 0);
        paramNextButton->setEnabled (paramPageIndex < paramPageCount - 1);
    }

    void layoutExpressionBar (yup::Rectangle<float> bounds)
    {
        const int count = expressionSliders.size();
        if (count == 0)
            return;

        const float cellWidth = bounds.getWidth() / static_cast<float> (count);

        for (int i = 0; i < count; ++i)
        {
            auto cell = bounds.removeFromLeft (cellWidth).reduced (4.0f, 4.0f);

            expressionLabels.getUnchecked (i)->setBounds (cell.removeFromLeft (cell.getWidth() * 0.38f));
            expressionSliders.getUnchecked (i)->setBounds (cell);
        }
    }

    //==============================================================================
    // Synth navigation

    void createSynthNavButtons()
    {
        patchPrevButton = std::make_unique<YdspIconButton> (YUP_ICON_CHEVRON_LEFT, paletteRaisedColor());
        patchPrevButton->setClickingGrabFocus (false);
        patchPrevButton->onClick = [this]
        {
            const int current = synthCombo->getSelectedId() - 1;
            if (current > 0)
                selectSynth (current - 1);
        };
        addAndMakeVisible (*patchPrevButton);

        patchNextButton = std::make_unique<YdspIconButton> (YUP_ICON_CHEVRON_RIGHT, paletteRaisedColor());
        patchNextButton->setClickingGrabFocus (false);
        patchNextButton->onClick = [this]
        {
            const int current = synthCombo->getSelectedId() - 1;
            const int last = static_cast<int> (synthSources.size()) - 1;
            if (current >= 0 && current < last)
                selectSynth (current + 1);
        };
        addAndMakeVisible (*patchNextButton);

        patchPrevButton->setEnabled (false);
        patchNextButton->setEnabled (false);
    }

    void updateSynthNavButtons()
    {
        const int current = synthCombo->getSelectedId() - 1;
        const int last = static_cast<int> (synthSources.size()) - 1;

        patchPrevButton->setEnabled (current > 0);
        patchNextButton->setEnabled (current >= 0 && current < last);
    }

    //==============================================================================
    // Effect audio input

    void createEffectInputControls()
    {
        inputSourceCombo = std::make_unique<yup::ComboBox> ("Input Source");
        inputSourceCombo->setWantsKeyboardFocus (false);
        inputSourceCombo->addItem ("Input: Test Tone", 1);
        inputSourceCombo->addItem ("Input: Drum Loop", 2);
        inputSourceCombo->addItem ("Input: Audio Device", 3);
        inputSourceCombo->onSelectedItemChanged = [this]
        {
            setEffectInputSource (inputSourceCombo->getSelectedId());
            focusActiveTab();
        };
        inputSourceCombo->setSelectedItemIndex (1, yup::dontSendNotification); // Drum Loop
        inputSourceCombo->setClickingGrabFocus (false);
        addChildComponent (*inputSourceCombo);
    }

    void setEffectInputSource (int sourceId)
    {
        const bool wantsDeviceInput = (sourceId == 3);

        if (wantsDeviceInput != deviceInputChannelsEnabled)
        {
            deviceManager.initialiseWithDefaultDevices (wantsDeviceInput ? 2 : 0, 2);
            deviceInputChannelsEnabled = wantsDeviceInput;
        }

        effectInputSource.store (sourceId, std::memory_order_relaxed);

        if (sourceId == 2)
            drumReadPos.store (0.0);
    }

    void createParamPageControls()
    {
        paramPrevButton = std::make_unique<YdspIconButton> (YUP_ICON_CHEVRON_LEFT);
        paramPrevButton->setClickingGrabFocus (false);
        paramPrevButton->onClick = [this]
        {
            paramPageIndex = std::max (0, paramPageIndex - 1);

            resized();
            repaint();

            focusActiveTab();
        };
        addAndMakeVisible (*paramPrevButton);

        paramNextButton = std::make_unique<YdspIconButton> (YUP_ICON_CHEVRON_RIGHT);
        paramNextButton->setClickingGrabFocus (false);
        paramNextButton->onClick = [this]
        {
            paramPageIndex = std::min (paramPageCount - 1, paramPageIndex + 1);

            resized();
            repaint();

            focusActiveTab();
        };
        addAndMakeVisible (*paramNextButton);

        paramPageLabel = std::make_unique<yup::Label> ("ParamPage");
        paramPageLabel->setColor (yup::Label::Style::textFillColorId, paletteMutedColor());
        paramPageLabel->setFont (yup::ApplicationTheme::getGlobalTheme()->getDefaultMonospaceFont().withHeight (13.0f));
        paramPageLabel->setJustification (yup::Justification::center);
        paramPageLabel->setVisible (false);
        addAndMakeVisible (*paramPageLabel);

        paramPrevButton->setVisible (false);
        paramNextButton->setVisible (false);
    }

    void loadLogo()
    {
        auto loadImage = [] (const char* path, yup::Image& destination)
        {
            yup::MemoryBlock mb;
            if (! getAssetPath (path).loadFileAsData (mb))
                return;

            auto loadedImage = yup::Image::loadFromData (mb.asBytes());
            if (loadedImage.wasOk())
                destination = std::move (loadedImage.getReference());
        };

        loadImage ("data/logo.png", logoImage);
        loadImage ("data/logo_black.png", logoBlackImage);
    }

    void loadDrumLoop()
    {
        const auto drumFile = getAssetPath ("data/audio/break_boomblastic_92bpm.wav");
        if (! drumFile.existsAsFile())
            return;

        yup::AudioFormatManager formatManager;
        formatManager.registerDefaultFormats();
        auto reader = formatManager.createReaderFor (drumFile);
        if (reader == nullptr)
            return;

        const int numChannels = std::min (reader->numChannels, 2);
        const auto numSamples = static_cast<int> (reader->lengthInSamples);

        if (numChannels <= 0 || numSamples <= 0)
            return;

        yup::AudioBuffer<float> buffer;
        buffer.setSize (numChannels, numSamples);

        if (! reader->read (&buffer, 0, numSamples, 0, true, true))
            return;

        drumSampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;

        const auto* left = buffer.getReadPointer (0);
        drumBufferL.assign (left, left + numSamples);

        if (numChannels > 1)
        {
            const auto* right = buffer.getReadPointer (1);
            drumBufferR.assign (right, right + numSamples);
        }
        else
        {
            drumBufferR = drumBufferL;
        }

        drumLoopReady = true;
        drumReadPos.store (0.0);
    }

    void fillEffectInputSource (const float* const* deviceInputs, int numDeviceInputChannels, int numSamples)
    {
        switch (effectInputSource.load (std::memory_order_relaxed))
        {
            case 2:
                if (drumLoopReady)
                    fillDrumLoop (numSamples);
                else
                    fillZeros (numSamples);
                break;

            case 3:
                if (deviceInputs != nullptr && numDeviceInputChannels > 0)
                {
                    for (int i = 0; i < numSamples; ++i)
                    {
                        inputBufferL[static_cast<size_t> (i)] = deviceInputs[0][i];
                        inputBufferR[static_cast<size_t> (i)] = numDeviceInputChannels > 1
                                                                  ? deviceInputs[1][i]
                                                                  : deviceInputs[0][i];
                    }
                }
                else
                {
                    fillZeros (numSamples);
                }
                break;

            default:
                fillTestTone (numSamples);
                break;
        }
    }

    void fillDrumLoop (int numSamples)
    {
        const auto length = static_cast<int> (drumBufferL.size());
        if (length <= 0)
        {
            fillZeros (numSamples);
            return;
        }

        const double step = drumSampleRate / (deviceSampleRate > 0.0 ? deviceSampleRate : 44100.0);

        auto pos = drumReadPos.load (std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
        {
            while (pos >= static_cast<double> (length))
                pos -= static_cast<double> (length);

            const int index0 = static_cast<int> (pos);
            const int index1 = index0 + 1 < length ? index0 + 1 : 0;
            const float frac = static_cast<float> (pos - static_cast<double> (index0));

            const auto sampleL = drumBufferL[static_cast<size_t> (index0)]
                                 + (drumBufferL[static_cast<size_t> (index1)] - drumBufferL[static_cast<size_t> (index0)]) * frac;
            const auto sampleR = drumBufferR[static_cast<size_t> (index0)]
                                 + (drumBufferR[static_cast<size_t> (index1)] - drumBufferR[static_cast<size_t> (index0)]) * frac;

            inputBufferL[static_cast<size_t> (i)] = sampleL;
            inputBufferR[static_cast<size_t> (i)] = sampleR;

            pos += step;
        }

        drumReadPos.store (pos, std::memory_order_relaxed);
    }

    void fillTestTone (int numSamples)
    {
        const double sampleRate = deviceSampleRate > 0.0 ? deviceSampleRate : 44100.0;
        constexpr double twoPi = 6.283185307179586476925286766559005768;

        constexpr double freqA = 220.0;    // A3
        constexpr double freqB = 329.6276; // E4

        for (int i = 0; i < numSamples; ++i)
        {
            const float sample = static_cast<float> (0.4 * std::sin (tonePhaseA) + 0.22 * std::sin (tonePhaseB));

            inputBufferL[static_cast<size_t> (i)] = sample;
            inputBufferR[static_cast<size_t> (i)] = sample;

            tonePhaseA += twoPi * freqA / sampleRate;
            tonePhaseB += twoPi * freqB / sampleRate;

            if (tonePhaseA >= twoPi)
                tonePhaseA -= twoPi;

            if (tonePhaseB >= twoPi)
                tonePhaseB -= twoPi;
        }
    }

    void fillZeros (int numSamples)
    {
        std::fill (inputBufferL.begin(), inputBufferL.begin() + numSamples, 0.0f);
        std::fill (inputBufferR.begin(), inputBufferR.begin() + numSamples, 0.0f);
    }

    //==============================================================================
    // Layout tabs

    void layoutEditorTab (yup::Rectangle<float> bounds)
    {
        auto compileRow = bounds.removeFromTop (44.0f);
        const auto width = std::min (130.0f, compileRow.getWidth() / 3.0f);
        compileButton->setBounds (compileRow.removeFromLeft (width).reduced (4));
        fastMathToggle.setBounds (compileRow.removeFromLeft (width).reduced (4));
        dumpAsmButton->setBounds (compileRow.removeFromLeft (width).reduced (4));

        if (hasCompileError)
            diagnosticsEditor->setBounds (bounds.removeFromBottom (proportionOfHeight (0.2f)).reduced (4));

        codeEditor.setBounds (bounds.reduced (4));
    }

    //==============================================================================
    // Prints the assembly listing of every compiled kernel of the current patch to the console. The patch is
    // compiled again for this, as writing the listing would slow down every normal compilation.

    void dumpGeneratedAssembly()
    {
        if (activeSynthIndex < 0)
            return;

        const auto& source = synthSources[static_cast<size_t> (activeSynthIndex)];
        yup::YdspCompileOptions options;
        options.fastMath = source.fastMath;
        options.emitAssemblyListing = true;

        yup::YdspCompiler compiler;
        const auto result = compiler.compile (yup::String (source.source), options, source.path);
        const auto& diagnostics = compiler.getDiagnostics();
        if (! result.wasOk())
        {
            showCompileError (source.displayName() + ": " + diagnostics.toString());
            return;
        }

        yup::String asmType =
#if YUP_WASM
            "wasm";
#else
            "asm";
#endif

        yup::Logger::outputDebugString ("--- YDSP generated " + asmType + ": " + activeSynthStem() + " ---");

        for (int i = 0; i < diagnostics.getCount(); ++i)
        {
            const auto& item = diagnostics.getItem (i);

            if (item.severity == yup::YdspSeverity::info)
                yup::Logger::outputDebugString (item.message);
        }
    }

    //==============================================================================

    yup::AudioDeviceManager deviceManager;
    double deviceSampleRate = 0.0;
    int deviceBufferSize = 0;
    std::atomic<float> masterVolume { 0.5f };

    std::unique_ptr<yup::ComboBox> inputSourceCombo;
    std::atomic<int> effectInputSource { 2 };
    bool deviceInputChannelsEnabled = false;
    bool drumLoopReady = false;
    double drumSampleRate = 44100.0;
    std::atomic<double> drumReadPos { 0.0 };
    std::vector<float> drumBufferL;
    std::vector<float> drumBufferR;
    std::vector<float> inputBufferL;
    std::vector<float> inputBufferR;
    double tonePhaseA = 0.0;
    double tonePhaseB = 0.0;

    // The patch currently being processed
    mutable yup::AudioLockType graphLock;
    std::shared_ptr<yup::YdspAudioGraph> currentGraph;
#if YUP_EMSCRIPTEN
    std::shared_ptr<WorkletSetup> workletSetup;
    std::atomic<bool> renderFailed { false };
#endif

    // Lazily compiled patches, cached per combo index
    std::vector<SynthSource> synthSources;
    int activeSynthIndex = -1;

    // MIDI keyboard, hardware input and the on-screen expression controls, all
    // merged into one collector that the audio callback drains.
    yup::MidiKeyboardState keyboardState;
    yup::MidiKeyboardComponent keyboardComponent;
    yup::PitchWheelComponent pitchWheelComponent;
    yup::ModWheelComponent modWheelComponent;
    yup::MidiMessageCollector midiCollector;
    yup::Array<yup::MidiDeviceInfo> midiInputDevices;
    yup::String enabledMidiInput;
    yup::MidiDeviceListConnection midiDeviceListConnection;

    // Editor tab: live-editable YDSP source bound to the selected patch
    yup::CodeDocument codeDocument;
    yup::CodeEditor codeEditor;

    // Audio/Midi rendering
    std::vector<float> renderBuffer;
    std::vector<float> renderBufferRight;
    std::vector<float> renderData;
    yup::AudioLockType renderMutex;
    yup::MidiBuffer midiMessages;

    // UI
    yup::Image logoImage;
    yup::Image logoBlackImage;
    yup::Rectangle<float> logoBounds;
    yup::Rectangle<float> railBounds;
    yup::Rectangle<float> keyboardRailBounds;
    std::unique_ptr<yup::Label> brandLabel;
    std::unique_ptr<YdspIconButton> performanceTabButton;
    std::unique_ptr<YdspIconButton> editorTabButton;
    std::unique_ptr<yup::ComboBox> synthCombo;
    std::unique_ptr<YdspIconButton> patchPrevButton;
    std::unique_ptr<YdspIconButton> patchNextButton;
    std::unique_ptr<yup::Slider> volumeSlider;
    std::unique_ptr<yup::Label> masterLabel;
    std::unique_ptr<YdspIconButton> clearButton;
    std::unique_ptr<yup::TextButton> dumpAsmButton;
    std::unique_ptr<yup::ComboBox> midiInputCombo;
    yup::OwnedArray<yup::Slider> expressionSliders;
    yup::OwnedArray<yup::Label> expressionLabels;
    std::vector<MeterDisplay> meters;
    std::unique_ptr<YdspPanel> panel;
    yup::Viewport panelViewport { "patchViewport" };
    yup::OwnedArray<yup::Slider> paramSliders;
    yup::OwnedArray<yup::Label> paramLabels;
    yup::OwnedArray<yup::Label> paramValueLabels;
    std::vector<yup::Rectangle<float>> paramCardBounds;

    std::unique_ptr<YdspIconButton> paramPrevButton;
    std::unique_ptr<YdspIconButton> paramNextButton;
    std::unique_ptr<yup::Label> paramPageLabel;
    int paramPageIndex = 0;
    int paramPageCount = 1;

    YdspSynthOscilloscope oscilloscope;

    // Editor tab
    std::unique_ptr<yup::TextButton> compileButton;
    yup::ToggleButton fastMathToggle { "FastMath" };
    std::unique_ptr<yup::TextEditor> diagnosticsEditor;
    bool showingEditorTab = false;
    bool hasCompileError = false;
    yup::FrameAttachment frameAttachment { *this, yup::bindFront (&YdspSynthDemo::refreshDisplay, this) };
};
