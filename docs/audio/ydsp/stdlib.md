# YDSP standard library

Import a module by its full name, for example `import std.math.Units as units;`.
See [standard library usage](index.md#standard-library) for examples.

## std.fx.Convolution

```ydsp
processor Convolution (Taps: int = 64)
    input stream in;
    output stream out;
    input parameter int slot = 0;
    input parameter int channel = 0;
```

## std.fx.PartitionedConvolution

```ydsp
processor PartitionedConvolution (Slot: int = 0, Channel: int = 0) [[ latency: 128 ]]
    input stream in;
    output stream out;
```

## std.math.Ambisonics

```ydsp
func encodeHorizontal<T> (mono: T, azimuth: T): (T, T, T)
func decodeStereo<T> (w: T, y: T, x: T): (T, T)
```

## std.math.Complex

```ydsp
func multiply<T> (a: T, b: T, c: T, d: T): (T, T)
func conjugate<T> (a: T, b: T): (T, T)
func magnitudeSquared<T> (a: T, b: T): T
func divide (a: float64, b: float64, c: float64, d: float64): (float64, float64)
func divide (a: float32, b: float32, c: float32, d: float32): (float32, float32)
```

## std.math.FFT

```ydsp
processor FFT64
    input stream in;
    output stream re, im;
processor STFT64 [[ latency: 64 ]]
    input stream in;
    output stream out;
graph Spectrum
    input analysis.in;
    output analysis.re;
    output analysis.im;
```

## std.math.Interpolation

```ydsp
func hermite<T> (a: T, b: T, c: T, d: T, t: T): T
func lagrange<T> (a: T, b: T, c: T, d: T, t: T): T
```

## std.math.Mixing

```ydsp
func panRight<T> (pan: T): T
func panLeft<T> (pan: T): T
func crossfade<T> (a: T, b: T, mix: T): T
```

## std.math.Ranges

```ydsp
func mapLinear<T> (value: T, inStart: T, inEnd: T, outStart: T, outEnd: T): T
func toNormalized<T> (value: T, first: T, last: T): T
func fromNormalized<T> (value: T, first: T, last: T): T
```

## std.math.SamplePlayback

```ydsp
func validLoop (loopStart: int, loopEnd: int, count: int): bool
func advanceLoop (slot: int, position: float64, speed: float, loopStart: int, loopEnd: int): float64
func advance (slot: int, position: float64, speed: float, looping: bool): float64
func nextLoopFrame (frame: int, loopStart: int, loopEnd: int, looping: bool): int
func nextFrame (frame: int, count: int, looping: bool): int
func linearLoop (slot: int, channel: int, position: float64, loopStart: int, loopEnd: int): float
func linear (slot: int, channel: int, position: float64, looping: bool): float
func cubicLoop (slot: int, channel: int, position: float64, loopStart: int, loopEnd: int): float
func cubic (slot: int, channel: int, position: float64, looping: bool): float
```

## std.math.Saturation

```ydsp
func hardClip<T> (x: T): T
func softClip<T> (x: T): T
```

## std.math.Spatial

```ydsp
func encodeMidSide<T> (left: T, right: T): (T, T)
func decodeMidSide<T> (mid: T, side: T): (T, T)
func width<T> (left: T, right: T, amount: T): (T, T)
```

## std.math.Units

```ydsp
func midiToHz<T> (pitch: T): T
func hzToMidi<T> (hz: T): T
func dbToAmplitude<T> (db: T): T
func amplitudeToDb<T> (amplitude: T): T
func secondsToSamples<T> (seconds: T, rate: T): T
func samplesToSeconds<T> (samples: T, rate: T): T
```

## std.math.Wavetable

```ydsp
func position (slot: int, phase: float64): float64
func linear<T> (slot: int, channel: int, phase: T): float
func cubic<T> (slot: int, channel: int, phase: T): float
```

## std.midi.Conversions

```ydsp
func pitchBendToSemitones<T> (wheel: T, semitones: T): T
func controllerToNormalized<T> (value: T): T
func velocityCurve<T> (velocity: T, exponent: T): T
```

## std.synth.Analysis

```ydsp
processor RunningPower (Window: int = 1024, Sample: type = float)
    input stream Sample in;
    output stream Sample power, rms;
processor PeakHold (HoldSamples: int = 1024, Sample: type = float)
    input stream Sample in;
    output stream Sample peak;
```

## std.synth.Dynamics

```ydsp
func envelopeFollower<T> (level: T, x: T, attackSamples: T, releaseSamples: T): T
func compressorGainDb<T> (levelDb: T, thresholdDb: T, ratio: T, kneeDb: T): T
```

## std.synth.Envelopes

```ydsp
func ar<T> (level: T, gate: bool, attack: T, release: T): T
func adsr<T> (level: T, decaying: bool, gate: bool, attack: T, decay: T, sustain: T, release: T): (T, bool)
```

## std.synth.Filters

```ydsp
func prewarp (hz: float64): float64
func onePoleCoefficients<T> (hz: T, highPass: bool): (T, T, T)
func biquadCoefficients<T> (hz: T, q: T, highPass: bool): (T, T, T, T, T)
func onePole<T> (x: T, z: T, b0: T, b1: T, a1: T): (T, T)
func biquad<T> (x: T, z1: T, z2: T, b0: T, b1: T, b2: T, a1: T, a2: T): (T, T, T)
```

## std.synth.Noise

```ydsp
func white (seed: int): (float, int)
```

## std.synth.Oscillators

```ydsp
func advance<T> (phase: T, increment: T): T
func sine<T> (phase: T): T
func polyBlep<T> (phase: T, increment: T): T
func saw<T> (phase: T, increment: T): T
func pulse<T> (phase: T, increment: T, width: T): T
```

## std.synth.PluckedString

```ydsp
processor PluckedString
    output stream out;
    input parameter float damping = 0.5 [[ name: "Damping", min: 0.0, max: 0.9, smoothing: 0.02 ]];
    input parameter float decay = 1.6 [[ name: "Decay", min: 0.1, max: 8.0, unit: "s" ]];
    input parameter float mute = 0.2 [[ name: "Mute Time", min: 0.02, max: 1.0, unit: "s" ]];
    input event midi;
```

## std.synth.Smoothing

```ydsp
func slew<T> (current: T, target: T, risePerSecond: T, fallPerSecond: T, rate: T): T
```
