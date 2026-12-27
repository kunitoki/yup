# Audio GUI

`yup_audio_gui` holds the components an audio application usually needs on
screen: device settings, level meters, waveform views, spectrum analyzers and
spectrograms, plots, a MIDI keyboard with its wheels, the node editor of the
[audio graph](audio-graph.md) and a generic editor for processors. The displays read data that the audio thread
pushes into lock-free state objects, so the audio callback never touches a
component.

**Module:** `yup_audio_gui`

## Device settings

The device settings are compiled when `yup_audio_devices` is linked too: list
it in the `MODULES` of your target next to `yup_audio_gui`.

`AudioDeviceManagerPanel` lets the user pick the device type, the output and
input devices, the sample rate, the buffer size, the active channels and the MIDI
devices of an `AudioDeviceManager`. Changes are applied to the manager as soon as
the user makes them: there is no Apply button.

Embed the panel in any component, for example as a page of a settings dialog.
When you do, hold the connection returned by `makeMidiDeviceListConnection()` so
the MIDI lists follow devices being plugged in and out:

```cpp
class SettingsPage : public yup::Component
{
public:
    explicit SettingsPage (yup::AudioDeviceManager& deviceManager)
        : panel (deviceManager)
    {
        midiDeviceListConnection = panel.makeMidiDeviceListConnection();
        addAndMakeVisible (panel);
    }

    void resized() override
    {
        panel.setBounds (getLocalBounds());
    }

private:
    yup::AudioDeviceManagerPanel panel;
    yup::MidiDeviceListConnection midiDeviceListConnection;
};
```

`getPreferredHeight()` returns the height that shows every list row, and
`onPreferredHeightChanged` is called when it changes, for example after selecting
another device. Given less space, the lists shrink and scroll. Set `onClose` to
show a Close button. Once it has a parent, the panel draws itself as a rounded
card with a drop shadow.

For a standalone settings window, use `AudioDeviceManagerWindow`, which manages
the MIDI connection itself. Create it once, show it with `setVisible (true)`, and
reuse it: closing it only hides it.

```cpp
settingsWindow = std::make_unique<yup::AudioDeviceManagerWindow> (deviceManager);
settingsWindow->setVisible (true);
```

If your application manages MIDI devices itself, pass `false` for
`showMidiSection`. The panel omits both MIDI inputs and output, leaves the
manager's MIDI settings unchanged and needs no MIDI device list connection.

```cpp
yup::AudioDeviceManagerPanel panel (deviceManager, false);
// Or, with default window options:
yup::AudioDeviceManagerWindow window (deviceManager, {}, false);
```

The selectors the panel is made of (`DeviceTypeSelector`, `DeviceIOSelector`,
`RateBufferSelector`, `ChannelSection` and `MidiSection`) are public too, for a
custom layout. They report the user's choices through callbacks such as
`onTypeChanged`, `onDeviceChanged`, `onChanged`, `onChannelsChanged`,
`onInputsChanged` and `onOutputChanged`, and leave applying them to you.

## Level meters

`KMeterComponent` draws a K-System meter for one channel of a `KMeterState`, or
for the loudest channel with a channel of `-1`. The state does the measuring (see
[KMeterState](dsp/dynamics.md#kmeterstate)): the audio thread pushes samples
into it and the component reads the levels at its refresh rate.

```cpp
// Members
yup::KMeterState meterState { 48000.0, 2 };
yup::KMeterComponent leftMeter { meterState, 0 };
yup::KMeterComponent rightMeter { meterState, 1 };

// Message thread
meterState.setScale (yup::KMeterState::Scale::k20);
leftMeter.setShowPeakHold (true);
rightMeter.setShowPeakHold (true);

// Audio thread
meterState.pushSamples (channelPointers, numChannels, numSamples);
meterState.processPendingAudio();
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/audio/audio-gui_meters_light.jpg#gh-light-mode-only" alt="Linear and segmented K-20 meters for a stereo signal" width="480">
  <img class="dark-only rounded" src="../_static/images/audio/audio-gui_meters_dark.jpg#gh-dark-mode-only" alt="Linear and segmented K-20 meters for a stereo signal" width="480">
</p>

Call `meterState.prepare (sampleRate, numChannels)` when the device sample rate
changes. The component can also:

- show or hide the peak and peak-hold markers (`setShowPeak()`,
  `setShowPeakHold()`, `setPeakHoldTime()`, where `-1` holds forever);
- use a `linear` or `segmented` scale (`setScaleMapping()`);
- choose how overs are counted (`setOverCounterMode()`);
- change the refresh rate from 10 to 60 Hz (`setRefreshRate()`, 30 by default);
- tune the average ballistics (`setAverageIntegrationTime()`,
  `setAverageFallTime()`).

`onLevelChanged (peakDb, averageDb)` and `onClippingChanged (isClipping)` report
the levels to the rest of the UI.

The meter repaints only when a level moved by a pixel. While it is hidden, or
once its levels kept still for a second, it stops asking for frames, so its
window can idle: it then looks at the state ten times a second and follows it
again as soon as a level moves. A hidden meter reports no level.

## Waveforms and thumbnails

The waveform classes are compiled when `yup_audio_formats` is linked too: list
it in the `MODULES` of your target next to `yup_audio_gui`.

`AudioViewComponent` draws a zoomable, scrollable multi-channel waveform. Give it
a buffer it snapshots, or a reader it takes ownership of:

```cpp
// Members
std::shared_ptr<yup::AudioPeakProfileCache> waveformCache = std::make_shared<yup::AudioPeakProfileCache>();
yup::ThreadPool threadPool;
yup::AudioViewComponent waveform { waveformCache };

// Message thread
waveformCache->setThreadPool (&threadPool);

yup::AudioFormatManager formatManager;
formatManager.registerDefaultFormats();
waveform.setSource (formatManager.createReaderFor (file));
```

Instead of reading every sample at each paint, the view draws from an
`AudioPeakProfile`: peaks computed once at an adaptive resolution and aggregated
at several levels (16, 256 and 4096 by default), so any zoom level draws quickly.

- **Navigation:** `setZoomFactor()`, `setViewRangeSamples()` and
  `scrollToSample()` move the view, and `setSelectable (true)` lets the user zoom
  and scroll with the mouse and keyboard. `getHorizontalScrollBar()` and
  `getProgressBar()` give access to the child components.
- **Labels:** `setChannelLabelsVisible()` and `setLabelWidth()` control the
  channel labels.
- **Coordinates:** `sampleToX()`, `xToSample()`, `timeToSample()`,
  `sampleToTime()` and `getWaveformBounds()` convert between samples, seconds
  and pixels, for drawing markers.
- **Custom drawing:** override `paintOverlay()`, `paintBackground()`,
  `paintPlaceholder()` or `getChannelLabel()` to draw on top of the waveform or
  change its look. To move what `paintOverlay()` draws, such as a playhead,
  call `repaint (area)` for the strip it left and the strip it entered: the
  labels, the lanes and the waveform columns outside them are not painted again.

<p align="center">
  <img class="rounded" src="../_static/images/yup_waveform_onsets.jpg" alt="A waveform view with onset markers drawn over it" width="640">
</p>

### Peak caching

`AudioPeakProfileCache` can be shared by every view. Buffer keys include the
sample rate and every sample in every channel. A reader alone has no stable
recording identifier, so thumbnails analyze each assigned reader separately.
For file-based reuse, use `generateCacheKey (file)` with `requestProfile()`:

- With `setThreadPool()`, profiles are computed in the background and the view
  shows a progress bar meanwhile. Without a pool they are computed synchronously.
- `setDiskCacheEnabled (true)` and `setCacheDirectory()` keep the profiles on disk
  between runs. `getDiskCacheSize()` and `clearDiskCache()` manage that folder.
- `getProfile (key)` looks a profile up in memory, and `requestProfile (key,
  buildFunction)` computes one when it's missing. `generateCacheKey()` makes the
  key of a file or a buffer.
- Cache listeners receive `profileProgress()`, `profileReady()` or
  `profileFailed()` on the message thread when a message manager is running.
  A failed request can be retried immediately.

Keep the pool alive while submitting requests. Cancelling a key or destroying
the cache suppresses late results, but a running builder can still finish.
Capture its inputs by value or shared ownership. `AudioPeakProfile` can also
be used on its own: build it from a buffer or a reader, then save it with
`saveToFile()` or `serialize()`. Profiles support up to `INT_MAX` samples;
`buildFromReader()` rejects longer recordings before allocating peaks.

### Thumbnails

`AudioThumbnail` holds the source metadata and peak profile without being a component, to
share them between views or draw them in your own `paint()`. It accepts the same
sources as the view, plus buffers it copies or takes over, and its listeners hear
about `thumbnailChanged()` and `thumbnailProgressChanged()`. Override
`paintChannel()` or `getChannelColor()` to change the drawing, and pass the
thumbnail to `AudioViewComponent (thumbnail)` to show it with zooming and
scrolling. Assigning another source clears the old peaks immediately. If the
build fails, progress stops and `getPeakProfile()` returns `nullptr`.

## Spectrum analyzer

`SpectrumAnalyzerComponent` draws the frequency spectrum of a signal on a
logarithmic frequency axis. The audio thread pushes samples into a
[SpectrumAnalyzerState](dsp/frequency.md#spectrumanalyzerstate), and the
component runs the FFT on the UI thread.

<p align="center">
  <img class="rounded" src="../_static/images/yup_spectrum.jpg" alt="A spectrum analyzer showing the spectrum of a signal" width="640">
</p>

```cpp
// Members
yup::SpectrumAnalyzerState analyzerState;
yup::SpectrumAnalyzerComponent analyzer { analyzerState };

// Message thread
analyzer.setWindowType (yup::WindowType::hann);
analyzer.setFrequencyRange (20.0f, 20000.0f);
analyzer.setDecibelRange (-100.0f, 10.0f);
analyzer.setDisplayType (yup::SpectrumAnalyzerComponent::DisplayType::filled);

// Audio thread
analyzerState.pushSamples (channelData, numSamples);
```

Tell the component the sample rate when the device starts, for example from
`audioDeviceAboutToStart()` with `analyzer.setSampleRate (device->getCurrentSampleRate())`.

- **FFT:** the FFT size and the overlap belong to the state: set them with
  `analyzerState.setFftSize()` and `analyzerState.setOverlapFactor()`. A state
  starts at 2048 with an overlap of 0.75, unless you pass another size to its
  constructor, and the component follows its state at the next update.
  `setWindowType()` chooses the window of the component.
- **Levels:** `setLevelMode()` shows peak, RMS or power decibels, or the power
  spectral density. `setReleaseTimeSeconds()` sets how fast the curve falls.
  `setDecibelRange()` keeps the scale between -200 and 60 dB.
- **Refresh:** `setUpdateRate()` sets a fixed refresh rate in Hz, up to the one of
  the display, or `0` to follow the display.
- **Conversions:** `getFrequencyForBin()` and `getBinForFrequency()` convert
  between bins and frequencies.

Give each display its own `SpectrumAnalyzerState`, so that two displays fed by
the same signal don't consume each other's samples.

A state allocates its FIFO once, when it is created, for the largest FFT size it
will take: any size up to 65536 unless you say otherwise, which is about 1 MB.
Pass the largest size you need as the second argument of its constructor to hold
less, for example `yup::SpectrumAnalyzerState analyzerState { 2048, 4096 }` for
an analyzer whose FFT size goes up to 4096 (64 KB). The state then ignores a
larger size, and the displays never go beyond it. `setFftSize()` and
`setOverlapFactor()` never allocate, so they can be called at any time and from
any thread, also while the audio thread is pushing samples and the component is
showing.

The analyzer works only while it has something to show: it repaints when a level
moved, and once the audio has stopped and the curve has come to rest it stops
taking the frames of its window, so a window with nothing else to do costs
nothing. It then looks at its state ten times a second, and is back within a
tenth of a second of new samples. A hidden analyzer does nothing. The
spectrogram does the same.

## Spectrogram

`SpectrogramComponent` draws the spectrum over time as a scrolling image, from a
`SpectrumAnalyzerState` fed the same way as the analyzer:

<p align="center">
  <img class="rounded" src="../_static/images/yup_spectrogram.jpg" alt="A scrolling spectrogram with a heatmap color map" width="640">
</p>

```cpp
yup::SpectrumAnalyzerState spectrogramState;
yup::SpectrogramComponent spectrogram { spectrogramState };

spectrogram.setFrequencyRange (20.0f, 20000.0f);
spectrogram.setDecibelRange (-100.0f, 10.0f);
spectrogram.setColorMap (yup::SpectrogramColorMap::Type::heatmap);
```

The spectrogram shares `setWindowType()`, `setSampleRate()`, the ranges and the
levels of the analyzer's peak mode (a full-scale sine is 0 dBFS in both), and
takes its FFT size and its overlap from its state the same way. It also has:

- `setScrollSpeed()`: `1` scrolls in real time and `0` pauses.
- `setColorMap()`: `heatmap`, `grayscale`, `cool`, `warm` or `viridis`.
- `setNumHistoryFrames()`: how many frames are kept (at least 4).
- `clearHistory()`: empties the image.
- `getSpectrogramImage()`: copies the current image back from the GPU, for
  example to export it. It returns an invalid image before the first paint.

`SpectrogramColorMap` can also be used on its own to map levels to colors.

## Custom spectrum displays

To draw a spectrum yourself, `SpectrumBinMapping` maps the points of a
logarithmic frequency axis onto the FFT bins. Instead of snapping each point to
the nearest bin, which draws a staircase at low frequencies, it interpolates
levels between bins:

```cpp
yup::SpectrumBinMapping mapping;
mapping.setFftParameters (fftSize, sampleRate);
mapping.setFrequencyRange (20.0f, 20000.0f);
mapping.setNumDisplayPoints (512);

for (int point = 0; point < mapping.getNumDisplayPoints(); ++point)
    displayLevels[point] = mapping.getBandLevel (binLevels, point, yup::SpectrumBinMapping::BandAggregation::peak);
```

`getRange (point)` returns the center frequency and the fractional bin range of a
display point. The band levels can be aggregated as their `peak`, `sum` or `mean`.

`SpectrumAnalysis` gives the bin levels to map. It is what the two displays read
their state with: it follows the FFT size of the state, runs the windowed FFT of
each frame and tells the amplitude of every bin, where a full-scale sine is 1.0.
Use it on the message thread:

```cpp
yup::SpectrumAnalysis analysis (512); // the display points of its mapping
analysis.setState (&analyzerState);
analysis.setSampleRate (sampleRate);

// At every update
analysis.syncWithState();
analysis.skipStaleFrames (4);

for (int frame = 0; frame < 4 && analysis.processNextFrame(); ++frame)
    for (int point = 0; point < analysis.getBinMapping().getNumDisplayPoints(); ++point)
        displayLevels[point] = analysis.getBinMapping().getBandLevel (analysis.getBinAmplitudes(), point, yup::SpectrumBinMapping::BandAggregation::peak);
```

## Cartesian plane

`CartesianPlane` plots signals on linear or logarithmic axes, with grid lines,
axis labels and a legend. It suits filter responses and other curves computed on
the message thread:

```cpp
plot.setTitle ("Crossover Frequency Response");
plot.setXRange (20.0, 20000.0);
plot.setXScaleType (yup::CartesianPlane::AxisScaleType::logarithmic);
plot.setYRange (-48.0, 12.0);
plot.setYScaleType (yup::CartesianPlane::AxisScaleType::linear);

plot.setVerticalGridLines ({ 20.0, 100.0, 1000.0, 10000.0, 20000.0 });
plot.setHorizontalGridLines ({ -48.0, -24.0, -12.0, 0.0, 12.0 });
plot.addHorizontalGridLine (0.0, yup::Color (0xff666666), 2.0f, true);
plot.setXAxisLabels ({ 100.0, 1000.0, 10000.0 });
plot.setYAxisLabels ({ -48.0, -24.0, -12.0, 0.0, 12.0 });

const int lowIndex = plot.addSignal ("Low", yup::Color (0xff4488ff), 2.0f);
plot.setLegendVisible (true);

std::vector<yup::Point<double>> response; // (frequency, decibels) pairs
plot.updateSignalData (lowIndex, response);
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/audio/audio-gui_cartesian-plane_light.jpg#gh-light-mode-only" alt="Low and high crossover responses on a CartesianPlane" width="560">
  <img class="dark-only rounded" src="../_static/images/audio/audio-gui_cartesian-plane_dark.jpg#gh-dark-mode-only" alt="Low and high crossover responses on a CartesianPlane" width="560">
</p>

`setMargins()` makes room for the labels, `setSignalVisible()` hides a signal,
`setLegendPosition()`, `setLegendBackgroundColor()` and `setLegendTextColor()`
place and color the legend, and `valueToX()`, `valueToY()`, `xToValue()`, `yToValue()` and `getPlotBounds()`
convert between values and pixels, for example to drag a crossover point.

## MIDI keyboard and wheels

`MidiKeyboardComponent` draws a playable piano keyboard over a
`MidiKeyboardState`. Its interaction, ranges and appearance are covered in
[MIDI keyboard](../ui/midi-keyboard.md).

<p align="center">
  <img class="light-only rounded" src="../_static/images/ui/midi-keyboard_keyboard_light.jpg#gh-light-mode-only" alt="A keyboard of three octaves holding a C major chord" width="560">
  <img class="dark-only rounded" src="../_static/images/ui/midi-keyboard_keyboard_dark.jpg#gh-dark-mode-only" alt="A keyboard of three octaves holding a C major chord" width="560">
</p>

```cpp
// Members
yup::MidiKeyboardState keyboardState;
yup::MidiKeyboardComponent keyboard { keyboardState, yup::MidiKeyboardComponent::horizontalKeyboard };

// Audio thread: merge the notes played on screen into the block's MIDI
keyboardState.processNextMidiBuffer (midiBuffer, 0, numSamples, true);
```

`ModWheelComponent` and `PitchWheelComponent` are the wheels next to the keys,
two kinds of `MidiWheelComponent`, which holds what they have in common.
The mod wheel reports a value from `0` to `1` and stays where it is left. The
pitch wheel reports `-1` to `1` and springs back to the center on release, unless
`setResetOnRelease (false)`. Both follow the modulation wheel (CC 1) or pitch
wheel of the `MidiKeyboardState` on the channel set with `setMidiChannel()`,
updating on the message thread, but they don't write to the state: turn
`onValueChanged` into MIDI messages yourself:

```cpp
yup::ModWheelComponent modWheel { keyboardState };
yup::PitchWheelComponent pitchWheel { keyboardState };

modWheel.onValueChanged = [this] (double value)
{
    sendMidi (yup::MidiMessage::controllerEvent (1, 1, static_cast<int> (value * 127.0)));
};

pitchWheel.onValueChanged = [this] (double value)
{
    sendMidi (yup::MidiMessage::pitchWheel (1, 8192 + static_cast<int> (value * 8191.0)));
};
```

<p align="center">
  <img class="light-only rounded" src="../_static/images/audio/audio-gui_wheels_light.jpg#gh-light-mode-only" alt="A ModWheelComponent and a PitchWheelComponent" width="280">
  <img class="dark-only rounded" src="../_static/images/audio/audio-gui_wheels_dark.jpg#gh-dark-mode-only" alt="A ModWheelComponent and a PitchWheelComponent" width="280">
</p>

Here `sendMidi()` stands for your own way of passing messages to the audio
thread. Double-clicking a wheel restores `setDefaultValue()`,
`setMouseDragSensitivity()` changes how far a drag moves it, and `onDragStart` /
`onDragEnd` mark the gesture.

The state doesn't move a wheel while it is dragged: the latest value it reported
during the drag is applied when the drag ends, after the spring-back of the
pitch wheel. Disabling or hiding a wheel that is being dragged ends the drag at
once, with the spring-back and `onDragEnd`, so a gesture never stays open.

## Graph editor

The graph editor is compiled when `yup_audio_graph` is linked too: list it in
the `MODULES` of your target next to `yup_audio_gui`.

`AudioGraphComponent` is a zoomable, pannable node editor for an
[audio graph](audio-graph.md). The graph model stays the source of truth: the
component draws node views and wires, and turns user gestures into requests that
your code applies to the model and commits.

```cpp
graphEditor = std::make_unique<yup::AudioGraphComponent> (graph, &undoManager);

graphEditor->onConnectionRequested = [this] (const yup::AudioGraphConnection& connection)
{
    if (model->addConnection (connection).failed())
        return false;

    if (graph->commitChanges().wasOk())
        return true;

    model->removeConnection (connection); // roll back an invalid graph
    graph->commitChanges();
    return false;
};

graphEditor->onConnectionRemovalRequested = [this] (const yup::AudioGraphConnection& connection)
{
    if (! model->removeConnection (connection))
        return false;

    if (graph->commitChanges().wasOk())
        return true;

    model->addConnection (connection);
    graph->commitChanges();
    return false;
};

addAndMakeVisible (*graphEditor);
```

Return `true` from a request to accept it:

| Callback | Requested edit |
|---|---|
| `onConnectionRequested` | The user dragged a wire between two ports. |
| `onConnectionRemovalRequested` | The user removed a wire. |
| `onEndpointConnectionsRemovalRequested` | The user cleared every wire of a port. |
| `onNodeMoveRequested (nodeID, oldPosition, newPosition)` | The user moved a node. Without this callback, the component stores the position in the model itself. |

Connections can only be edited when the connection callbacks are set. With an
`UndoManager`, accepted gestures are added to its history and the component
handles the undo and redo shortcuts while focused; undoing connections needs both
the add and removal callbacks.

Each node is drawn by a view you add with `addNodeView (nodeID, view, position)`
(and `setGraphInputView()` / `setGraphOutputView()` for the graph inputs and
outputs). Subclass `AudioGraphNodeView` to describe a node:

```cpp
class GainNodeView : public yup::AudioGraphNodeView
{
public:
    using AudioGraphNodeView::AudioGraphNodeView;

    yup::String getNodeTitle() const override { return "Gain"; }
    int getNumInputPorts() const override { return 1; }
    int getNumOutputPorts() const override { return 1; }
};

graphEditor->addNodeView (nodeID, std::make_unique<GainNodeView> (nodeID), { 100.0f, 80.0f });
```

Port indexes are the bus indexes of the node's processor. Override
`getInputPortInfo()` and `getOutputPortInfo()` to name and color the ports and set
their kind (`audio`, `midi` or `parameter`), `getNumParameterRows()` and
`getParameterInfo()` to show parameter rows, `paintNodeContent()` for custom
content, and `getNodeColor()`, `getNodeSubtitle()`, `getPreferredWidth()` and
`getPreferredHeight()` for the look.

Navigate with `setZoom()`, `setCanvasOffset()`, `resetView()`,
`centerViewOnNodes()` and `zoomToFitNodes()`, and convert positions with
`canvasToScreen()` and `screenToCanvas()`. An `AudioGraphComponent::Listener`
hears about accepted edits (`connectionAdded()`, `connectionRemoved()`,
`nodeViewMoved()`) and about `nodeDoubleClicked()`, `nodeContextMenu()` and
`canvasContextMenu()`, to open plugin editors or menus. The canvas colors are the
`backgroundColorId` and `gridColorId` style colors.

## Parameter binding

`AudioParameterBindingProvider` exposes the parameters of a processor to a
[YUI document](../ui/yui/documents.md#audio-parameters), so plugin editors written
in `.yui` can bind controls to them by ID:

```cpp
MyEditor (MyProcessor& processor)
    : params (*this, processor.getParameters())
{
    startParameterListening (processor);
    document.setModel ("params", params);
}
```

Each parameter holds its real (not normalized) value. Edits from the UI become
change gestures that the host records as automation, and read-only parameters
ignore them. The editor must outlive the provider, and parameter IDs must be
valid identifiers.

## Generic editor

`GenericAudioProcessorEditor` is an editor for a processor that has none of its
own: a row for each parameter, with its name and a control.

```cpp
yup::AudioProcessorEditor* MyProcessor::createEditor()
{
    return new yup::GenericAudioProcessorEditor (*this);
}
```

A parameter of two values is a switch, an enumerated one a list and any other a
slider with the range and the skew of the parameter, next to its value as text.
A meter is a bar. Rows come in the order of the parameters, under their module
path when they have one, and scroll when they don't fit. The controls write
inside a change gesture and follow the changes made by the host.

## In `.yui` documents

Linked next to `yup_gui_markup`, the module registers its components as types
a [`.yui` document](../ui/yui/documents.md) creates:

| Type | Component | Given in C++ |
|---|---|---|
| `MidiKeyboard` | `MidiKeyboardComponent` | `setState()` with a `MidiKeyboardState` |
| `PitchWheel`, `ModWheel` | `PitchWheelComponent`, `ModWheelComponent` | `setState()` with a `MidiKeyboardState` |
| `SpectrumAnalyzer` | `SpectrumAnalyzerComponent` | `setState()` with a `SpectrumAnalyzerState` |
| `Spectrogram` | `SpectrogramComponent` | `setState()` with a `SpectrumAnalyzerState` |
| `KMeter` | `KMeterComponent` | `setState()` with a `KMeterState` |
| `AudioView` (with `yup_audio_formats`) | `AudioViewComponent` | `setSource()` with a buffer or a reader |
| `CartesianPlane` | `CartesianPlane` | The signals, the grid lines and the axis labels |

The document writes how a component looks and behaves. What it shows belongs
to the application, which gives it with an
[initializer](../ui/yui/documents.md#setting-up-components-from-c), run each
time the document creates the component:

```cpp
document.setInitializer<yup::KMeterComponent> ([this] (yup::KMeterComponent& meter)
{
    meter.setState (&processor.getMeterState());
});

document.setInitializer<yup::SpectrumAnalyzerComponent> ("output", [this] (yup::SpectrumAnalyzerComponent& analyzer)
{
    analyzer.setState (&processor.getOutputAnalyzerState());
    analyzer.setSampleRate (processor.getSampleRate());
});
```

```yui
Row {
    KMeter { channel: 0; preferredWidth: 24; }
    KMeter { channel: 1; preferredWidth: 24; }

    SpectrumAnalyzer { id: output; displayType: SpectrumDisplay.lines; minFrequency: 30; maxFrequency: 18000; flexGrow: 1; }
}
```

Until it is given a state a component is idle: the keyboard shows the keys
held on it and plays them to nothing, the wheels are moved by the user alone,
the analyzers draw their grid and the meter shows silence. That is how they
appear in the [tools](../ui/yui/tooling.md) drawing a document, which have no
application to ask. The live preview of the VS Code extension feeds the
analyzers and the meters a generated signal instead.

`setState()` swaps or removes the state of a component built in C++ as well.
Call it on the message thread, and keep the state alive as long as a component
has it, or remove it first with `setState (nullptr)`.

What belongs to a state is set on the state in C++, not written in the
document: the FFT size and the overlap of a `SpectrumAnalyzerState`, which the
audio thread fills, and the scale and the ballistics of a `KMeterState`, which
several meters share. The FFT size and the overlap can be set at any time and
from any thread, also while the audio thread fills the state and the document
shows it: nothing is allocated, and the display follows at its next update. The
properties a document writes on each type are listed
by the [schema](../ui/yui/tooling.md#the-schema).

### Painting them with a drawing

A stylesheet can give these components a
[drawing](../ui/yui/drawing.md) instead of what they paint themselves. They
tell a drawing what they show:

| Type | A drawing reads |
|---|---|
| `SpectrumAnalyzer` | `levels`, the 512 levels of the curve from 0 to 1 (`getLevels()` in C++), with the ranges as `minFrequency`, `maxFrequency`, `minDecibels` and `maxDecibels` |
| `KMeter` | `peakDb`, `averageDb`, `peakHoldDb`, `clipping`, `rangeMinDb`, `rangeMaxDb` |
| `MidiKeyboard` | `keyBounds`, `keyNotes`, `keyBlack`, `keyPressed`, `keyHovered`, one value for each visible key |

```yui
drawing Spectrum {
    repeat i in 0 .. bounds.width {
        let x: bounds.x + i;

        vertex { at: point (x, bounds.bottom - sample (levels, i / bounds.width) * bounds.height);
                 base: point (x, bounds.bottom); smooth: 0.5;
                 fill: palette.accent.withAlpha (0.25); stroke: palette.accent; strokeWidth: 1.5; }
    }
}

style {
    SpectrumAnalyzer { drawing: Spectrum; }
}
```

The levels are read where the analyzer keeps them, at every frame it updates,
with no copy. A [shader](../ui/yui/shaders.md#series) reads the same `levels`
as a texture. See [Widgets in drawings](../ui/yui/widgets.md#audio) for the
meter and the keyboard.

## Threading rules

| Object | Audio thread | Message thread |
|---|---|---|
| `KMeterState` | `pushSamples()`, `processPendingAudio()` | `KMeterComponent` reads the levels |
| `SpectrumAnalyzerState` | `pushSample()`, `pushSamples()` | The analyzer and spectrogram run the FFT and draw; `setFftSize()` and `setOverlapFactor()` are safe from any thread |
| `MidiKeyboardState` | `processNextMidiBuffer()` | Keyboard and wheels |
| `AudioPeakProfileCache` | Not used | Requests and listeners; profiles built on its thread pool |
| Every component | Never | Everything |

See [the audio thread](../core/multithreading/index.md#the-audio-thread) for what
the audio callback may and may not do.

## Related pages

- [Audio graph](audio-graph.md) - the model edited by `AudioGraphComponent`.
- [Plugin hosting](plugin-hosting.md) - loading the plugins shown in a graph editor.
- [Audio devices](devices.md) - the `AudioDeviceManager` behind the settings panel.
- [Audio files](audio-files.md) - readers for the waveform view.
- [MIDI](midi.md) - `MidiKeyboardState` and MIDI messages.
- [MIDI keyboard](../ui/midi-keyboard.md) - the keyboard component in detail.
- [Dynamics and metering](dsp/dynamics.md) - `KMeterState` and level measurement.
- [Frequency domain](dsp/frequency.md) - FFT and `SpectrumAnalyzerState`.
- [YUI documents](../ui/yui/documents.md) - binding UI to models, including audio parameters.
