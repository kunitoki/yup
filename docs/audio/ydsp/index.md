# YDSP - the JIT-compiled DSP language

**YDSP** is a realtime audio DSP language, compiled by the `yup_dsp_jit` module
straight to native AArch64 and x86-64 code, and to WebAssembly with SIMD in the
browser. A `.ydsp` file declares `processor` kernels and composes them into
`graph` signal flows. Prepare the graph before processing audio.

<p align="center">
  <img class="rounded" src="../../_static/images/yup_dsp_jit.jpg" alt="A synthesizer written in YDSP, in the graphics example" width="640">
</p>

**Modules covered:** `yup_dsp_jit`, with the `asmjit_library` and
`sleef_library` third-party modules and the `yup_dsp_compiler` host tool.

## Choosing a deployment

| Workflow | What runs | Requirements |
|---|---|---|
| Live editing | Native JIT or browser Wasm | Compile off the audio thread. Prepare Wasm kernels in the rendering realm before playback. |
| [Bundle](bundle-format.md) | Stored native or Wasm kernels | The compiler reconstructs the graph from packaged sources. Include the matching native target explicitly. |
| [Generated C11](generated-c.md) | Compiled C kernels and generated graph metadata | Supports compiler-free applications, including iOS. Portable by default; opt into AVX2 only for a known x86-64 target. |

Live compilation and C11 generation default to fast math. Bundles and offline
`render` default to strict math. Check [compatibility](command-line.md#compatibility)
before reusing artifacts. A successful Wasm build does not establish
AudioWorklet latency, and an execution report is not a deadline guarantee.

## Play and edit a patch

Open **YDSP Synths** in the graphics example. Choose an instrument and play
the keyboard or a MIDI input. For Stereo Delay and Zita Reverb, select an
audio source instead. Each panel controls the running graph.

In **Editor**, change the source and press **Compile**. Fast Math starts on.
Switch it off for stricter arithmetic on the next compile or patch load.
The setting and successful edits last for this session. A compile error
leaves the previous sound playing.

The panels live in `examples/graphics/data/synths/ui/` beside the patch
collection. If you add, remove or rename a parameter, the demo can use
generated controls instead, so you can try changes without editing YUI.

## Why a language

The [`yup_dsp`](../dsp/index.md) classes are C++ building blocks you assemble by
hand, recompiling for every change. YDSP trades that for text the application
compiles at runtime: a patch can be edited while it plays, shipped as a
precompiled `.ydsb` bundle or compiled into the application as C, and composed
out of subgraphs with automatic delay compensation - things that are tedious to
maintain as C++ templates.

Both live side by side: a `YdspAudioGraph` is just another processor inside an
audio graph, next to filters, dynamics and oscillators written in C++.

## Pitch, level and time

Copy `examples/graphics/data/synths/math/Units.ydsp` to `math/Units.ydsp`
beside your patch. For a project manifest, include it in `sources`. These
are ordinary YDSP functions, with no extra runtime dependency.

```ydsp
import math.Units as units;

processor Convert {
    input stream pitch;
    input stream levelDb;
    input stream seconds;
    output stream frequency;
    output stream gain;
    output stream delaySamples;
    process {
        frequency = units.midiToHz (pitch);
        gain = units.dbToAmplitude (levelDb);
        delaySamples = units.secondsToSamples (seconds, sampleRate);
    }
}
```

- `midiToHz(pitch)` and `hzToMidi(hz)` use 12 equal semitones per octave,
  with MIDI 69 at 440 Hz. Pitch can be fractional and is not clamped to
  0-127. Supply strictly positive Hz.
- `dbToAmplitude(db)` and `amplitudeToDb(amplitude)` use amplitude ratios,
  not power: 0 dB gives 1, -20 dB gives 0.1. Supply a strictly positive
  amplitude. For silence, choose a floor before taking the logarithm.
- `secondsToSamples(seconds, rate)` and `samplesToSeconds(samples, rate)`
  take a strictly positive rate in Hz. Offsets can be negative and sample
  counts are not rounded.

Use finite `float32` or `float64` arguments of the same width. Results have
that width too. For `float64` offsets, pass `float64 (sampleRate)`. The
functions do not check domains or guard against overflow or underflow.

## MIDI controls and velocity

Copy `midi/Conversions.ydsp` from `examples/graphics/data/synths/` and
`import midi.Conversions as convert;`. The helpers accept `float32` or
`float64` values and clamp the input to its valid range.

```ydsp
let bend = convert.pitchBendToSemitones (wheel, 12.0);
let amount = convert.controllerToNormalized (cc);
let gain = convert.velocityCurve (velocity, 2.0);
```

Raw wheel values 0, 8192 and 16383 give exactly -12, 0 and +12 semitones
here. YDSP pitch-bend events already carry semitones. A raw controller
value of 127 gives 1.0. For normalized note velocity, use exponent 2 for a
squared response, 0.5 for a square root or 1 for linear. Nonpositive
exponents also select linear response.

## Fractional delays

Copy `examples/graphics/data/synths/math/Interpolation.ydsp` to
`math/Interpolation.ydsp` beside your patch and include it in `sources` if
using a project manifest.

```ydsp
import math.Interpolation as interp;

processor FractionalDelay {
    input stream a;
    input stream b;
    input stream c;
    input stream d;
    input stream t;
    output stream out;
    process {
        out = interp.hermite (a, b, c, d, t);
    }
}
```

For a delay of `n + t` samples, supply four consecutive taps `a, b, c, d`
at delays `n - 1, n, n + 1, n + 2` (newest to oldest, `n >= 1`). Supply
`t` in `[0, 1]`: 0 selects `b` and 1 selects `c`. The caller manages the
delay line. Use finite arguments of the same type (`float32` or `float64`)
with representable intermediates. Neither function clamps `t` or the result.

`hermite` uses Catmull-Rom slopes for a continuous first derivative across
adjacent intervals. Use `interp.lagrange (a, b, c, d, t)` instead to fit a
cubic through all four samples.

## Mapping control ranges

Copy `math/Ranges.ydsp` from `examples/graphics/data/synths/` and use
`import math.Ranges as ranges;`. All arguments must share one precision
(`float32` or `float64`). For a bipolar control `x`:

```ydsp
let mix = ranges.toNormalized (x, -1.0, 1.0);
let levelDb = ranges.fromNormalized (mix, -60.0, 0.0);
```

Both helpers clamp the normalized value to `[0, 1]`. To extrapolate instead,
use `ranges.mapLinear (x, -1.0, 1.0, -60.0, 0.0)`. Either range can run
backwards. A zero-width input maps to the first output value, or zero for
`toNormalized`.

## Fractional sample playback

Copy `math/SamplePlayback.ydsp` and `math/Interpolation.ydsp` from
`examples/graphics/data/synths/` beside your patch, keeping the `math/`
folder. Include both in the project manifest's `sources` if using one.
Bind a [prepared sample](language.md#prepared-samples) to slot 0:

```ydsp
import math.SamplePlayback as player;

processor Loop {
    output stream out;
    state float64 position;
    process {
        out = player.cubic (0, 0, position, true);
        position = player.advance (0, position, 1.0, true);
    }
}
graph Main { node p = Loop; output p.out; }
```

`linear` and `cubic` (Catmull-Rom) read a zero-based slot and channel at
a fractional source frame. Share one `float64` position across channels
and advance it once per output frame. At speed `1.0` the cursor advances
by `sampleSourceRate (slot) / sampleRate`; `2.0` plays twice as fast.
Use finite values. Nonpositive speeds pause playback.

Pass `true` to both calls to wrap the cursor and all neighboring taps
across the whole recording, even for steps longer than a loop. With
`false`, missing taps read as zero and the cursor stops at `sampleFrames (slot)`.
Both modes return silence for invalid slots, channels or positions outside
`[0, sampleFrames (slot))`. Reset the position to zero to retrigger.
Interpolation does not filter out aliasing at high speeds.

To play an attack once and sustain a section, replace the two calls with:

```ydsp
out = player.cubicLoop (0, 0, position, 12000, 36000);
position = player.advanceLoop (0, position, 1.0, 12000, 36000);
```

The region includes frame 12000 but excludes 36000. `linearLoop` and
`cubicLoop` wrap interpolation taps at the seam. Bounds must satisfy
`0 <= start < end <= sampleFrames (slot)`; otherwise playback is a one-shot.
See [StereoSampler](generated-c.md) for host-controlled speed and loop points.

## Short impulse responses

`fx/StereoConvolution.ydsp` filters a mono input with the first two channels
of a stereo impulse response in sample slot zero. Bind the response at the
processing rate before preparation. To use one channel in your own graph:

```ydsp
import fx.Convolution as fir;

graph Cabinet {
    node filter = fir.Convolution (Taps = 64, slot = 0, channel = 0);
    input filter.in;
    output filter.out;
}
```

Tap zero multiplies the current input. Short responses are zero-padded,
longer responses are truncated, and unbound channels produce silence.
Changing `slot` or `channel` preserves input history. Reset clears it.
Direct convolution adds no buffering latency and costs one multiply per
tap per sample. Use it for short filters, not long reverb tails.

## Partitioned convolution

For up to 1024 taps, use `fx/PartitionedConvolution.ydsp`. Bind the impulse
response at the processing rate before rendering. `Slot` and `Channel` are
compile-time choices. Reset the graph after replacing the response to clear
the cached spectra, input history and overlap.

```ydsp
import fx.PartitionedConvolution as fx;

graph Cabinet {
    node filter = fx.PartitionedConvolution (Slot = 0, Channel = 0);
    input filter.in;
    output filter.out;
}
```

The filter adds **128 samples of latency** regardless of host block size.
It transforms one 128-tap partition per hop for the first eight hops, just
before that partition first contributes. Short responses are zero-padded;
frames beyond 1024 are ignored. Each hop multiplies the eight spectra by
the corresponding input spectra, sums them and runs one 256-point `ifft`.
Overlap-add carries the second half into the next hop. Feed zeros after the
input ends to hear the tail.

## Wavetable playback

Place `math/Wavetable.ydsp` alongside `math/SamplePlayback.ydsp` and
`math/Interpolation.ydsp`. Bind one cycle per channel, **without** a duplicate
endpoint. Phase rather than the recording's sample rate sets the pitch.

```ydsp
import math.Wavetable as wave;
import synth.Oscillators as osc;

processor Tone {
    state float phase;
    output stream out;
    process {
        out = wave.cubic (0, 0, phase);
        phase = osc.advance (phase, 440.0 * samplePeriod);
    }
}
```

`wave.linear` and `wave.cubic` take a slot, channel and phase in cycles
(`float32` or `float64`). They wrap negative and positive phases and return
`float32` audio, or silence for an unavailable slot or channel. Interpolation
does not band-limit the table.

## Complex arithmetic

Copy `examples/graphics/data/synths/math/Complex.ydsp` to `math/Complex.ydsp`
beside your patch. If using a project manifest, list it in `sources` too.
This is ordinary YDSP source, not a built-in type. Pass each complex number
as two scalars, real first, and destructure each pair of results immediately.

```ydsp
import math.Complex as cx;

processor Rotate {
    input stream re;
    input stream im;
    output stream rotatedRe;
    output stream rotatedIm;
    output stream power;
    process {
        let (x, y) = cx.multiply (re, im, 0.0, 1.0);
        rotatedRe = x;
        rotatedIm = y;
        power = cx.magnitudeSquared (x, y);
    }
}
```

Multiplication by `i` rotates `(re, im)` to `(-im, re)`. For the conjugate
use `let (x, y) = cx.conjugate (re, im);`. For `(a + bi) / (c + di)` use
`let (x, y) = cx.divide (a, b, c, d);`.

All four functions accept either `float32` or `float64` components of the
same width and return that width. Multiplication and squared magnitude use
direct products, which can overflow or underflow. Division returns `(0, 0)`
for an exactly zero divisor, with no epsilon cutoff. It uses `float64`
intermediates and scales the divisor before squaring, so even very large or
small normal divisors need not overflow or underflow their squared norm.
Use finite inputs; out-of-range results, subnormals and precision lost to
cancellation are not protected.

## Streaming FFT analysis

Copy `math/FFT.ydsp` from
`examples/graphics/data/synths/` beside your patch, keeping the `math/`
folder. List it in `sources` if using a project manifest.

```ydsp
import math.FFT as fft;

graph Spectrum {
    node analysis = fft.FFT64;
    input analysis.in;
    output analysis.re;
    output analysis.im;
}
```

Feed real `float32` samples to `in`. The first 64 output pairs are zero.
During each subsequent 64 samples, `re` and `im` emit bins 0 through 63
of the previous frame, one complex bin per sample. Frames do not overlap
and use a rectangular window. Host block boundaries do not affect framing.
Reset discards any partial frame and pending bins. To drain the last
complete frame, feed another 64 zeros.

The forward transform uses a negative exponent and no normalization.
Bin `k` represents `k * sampleRate / 64` Hz up to Nyquist (bin 32);
bins 33 through 63 mirror the positive frequencies with conjugated values.
The processor calls `fft (frame, bins)` on the last sample of each frame.
For other frame sizes or inverse transforms, use the
[real FFT intrinsics](language.md#real-fft-transforms) directly.

### Windowed overlap-add reconstruction

Use `STFT64` from the same `math/FFT.ydsp` file to pass mono audio through
the forward and inverse transforms with **64 samples of latency**.

```ydsp
import math.FFT as fft;

graph Identity {
    node transform = fft.STFT64;
    input transform.in;
    output transform.out;
}
```

Every 32 samples the processor transforms a 64-sample frame, starting
with 32 zeros and the first 32 input samples. It applies the same sine
window before `fft` and after `ifft`. The squared window weights of the
two overlapping frames sum to one, so unchanged bins reconstruct the
input without a gain correction. To make a spectral effect, edit bins
0 through 32 between the two calls.

Host blocks can be any size. Reset clears the history and pending output.
After startup or reset, expect 64 samples of silence (up to roundoff).
Feed 64 zeros at the end to recover the last input samples.

## One-pole and biquad filters

Copy `examples/graphics/data/synths/synth/Filters.ydsp` to `synth/Filters.ydsp`
beside your patch and list it in the project manifest's `sources` if you use
one. Design coefficients from a cutoff in Hz at the processor's sample rate.
The last argument selects low-pass (`false`) or high-pass (`true`).

```ydsp
import synth.Filters as filters;

processor Band {
    input stream x;
    output stream y;
    state float z, z1, z2;
    process {
        let (b0, b1, a1) = filters.onePoleCoefficients (80.0, true);
        let (c0, c1, c2, d1, d2) = filters.biquadCoefficients (4000.0, 0.707107, false);
        let (v, next) = filters.onePole (x, z, b0, b1, a1);
        let (outSample, next1, next2) = filters.biquad (v, z1, z2, c0, c1, c2, d1, d2);
        y = outSample;
        z = next;
        z1 = next1;
        z2 = next2;
    }
}
```

The first stage removes bass below 80 Hz, the second rolls off treble above
4 kHz. At cutoff the one-pole gain is `1 / sqrt(2)` and the biquad gain is
its Q (use `1 / sqrt(2)` for Butterworth). For finite inputs, design clamps
cutoff to `[0.0001, 0.4999]` times the sample rate and Q to `[0.05, 100]`.
Design uses double precision and returns coefficients in the input precision.
Use matching `float32` or `float64` samples, state and coefficients. Prefer
`float64` close to DC or Nyquist. Share coefficients between channels, but
keep separate zero-initialized state for each channel and stage. Save every
delay result for the next sample.

## Running power, RMS and peak hold

Import `synth/Analysis.ydsp` for sample-by-sample levels in linear units.
At 48 kHz this meter averages over 10 ms and holds peaks for 100 ms:

```ydsp
import synth.Analysis as analysis;

graph Meter {
    input stream x;
    node level = analysis.RunningPower (Window = 480);
    node hold = analysis.PeakHold (HoldSamples = 4800);
    output level.power;
    output level.rms;
    output hold.peak;
    connection { x -> level.in; x -> hold.in; }
}
```

`power` is the sum of squares of the last `Window` samples, including the
current one, divided by `Window`. Use a positive window size. Missing
history counts as silence. `rms` is the square root of that mean.
`peak` holds an absolute amplitude for the next `HoldSamples` samples.
An equal or larger magnitude restarts the hold. On expiry the current
magnitude becomes the new peak. Set `HoldSamples = 0` for instantaneous
magnitude. Both nodes preserve state across blocks and reset to silence.
For double precision, declare `input stream float64 x;` and set
`Sample = float64` on both nodes.

## Peak following and compression

Use `synth/Dynamics.ydsp` with `math/Units.ydsp` to apply a 4:1 compressor
above -12 dB with a 6 dB soft knee:

```ydsp
import synth.Dynamics as dyn;
import math.Units as units;

processor Compressor {
    input stream x;
    output stream y;
    state float level;
    process {
        level = dyn.envelopeFollower (level, x, 0.005 * sampleRate, 0.1 * sampleRate);
        let db = units.amplitudeToDb (max (level, 1.0e-10));
        y = x * units.dbToAmplitude (dyn.compressorGainDb (db, -12.0, 4.0, 6.0));
    }
}
```

Save the returned peak level between samples. Attack and release are
exponential time constants in samples; nonpositive values respond immediately.
`compressorGainDb` returns a gain adjustment, not the output level. Ratios
at or below one give unity gain. A nonpositive knee width selects a hard
knee. Both helpers support matching `float32` or `float64` arguments.

## Plucked-string waveguide

Play `ControlRateWah.ydsp` to hear four plucked strings through an auto-wah.
For a dry mono instrument, import the voice from `examples/graphics/data/synths/`:

```ydsp
import synth.PluckedString as strings;

graph Instrument {
    node voice = strings.PluckedString (damping = 0.5, decay = 1.0, mute = 0.2);
    input voice.midi;
    output voice.out;
}
```

Each note-on fills a 2048-sample ring with velocity-scaled noise. The
Karplus-Strong loop reads a fractional delay and feeds a low-pass filtered
copy back at less than unity gain. Higher `damping` (0 to 0.9) darkens the
tone. `decay` (0.1 to 8 seconds) sets the nominal time to lose 60 dB;
`mute` (0.02 to 1 second) applies an additional fade on note-off.

Pitch bend and mod-wheel vibrato move the read tap. The delay saturates
at 2 and 2040 samples, so very low notes stop tracking below roughly
`sampleRate / 2040` Hz. For polyphony, use `strings.PluckedString[4]`
and leave headroom for the summed voices.

## Noise, slew limiting and stereo mixing

Play `Shaker.ydsp` to hear a short noise burst on each note. **Drive**
changes how strongly the noise is clipped, and **Pan** moves it between
the two outputs. The patch combines four imports from `examples/graphics/data/synths/`:

```ydsp
import synth.Noise as random;
import synth.Smoothing as smooth;
import math.Saturation as shape;
import math.Mixing as mix;

processor NoiseBed {
    input parameter float gain = 0.1;
    input parameter float pan = 0.0;
    output stream left, right;
    state int seed;
    state float level;
    process {
        let (noise, nextSeed) = random.white (seed);
        seed = nextSeed;
        level = smooth.slew (level, gain, 2.0, 4.0, sampleRate);
        let signal = level * shape.softClip (noise);
        left = signal * mix.panLeft (pan);
        right = signal * mix.panRight (pan);
    }
}
```

`white` returns a `float32` sample in `[-1, 1)` and the next `int` seed.
Zero is a valid seed. Reusing the same seed replays the sequence; keep
separate, distinct seeds for different noise streams.

The other helpers accept matching `float32` or `float64` arguments:

- `slew` limits rise and fall in units per second without passing the target.
  Pass the update rate in Hz. A nonpositive rate or active limit holds the current value.
- `hardClip` clamps to `[-1, 1]`. `softClip` applies `(3x - x³) / 2` to the
  clamped value, reaching each limit with zero slope. Neither suppresses aliasing.
- `panLeft` and `panRight` return equal-power gains for pan from `-1` (left)
  to `1` (right). `crossfade (a, b, mix)` uses the same law from `0` (only `a`)
  to `1` (only `b`). Both controls clamp at their endpoints. Correlated signals
  can sum above unity in the middle of a fade.

## Mid/side and stereo width

Copy `examples/graphics/data/synths/math/Spatial.ydsp` to `math/Spatial.ydsp`
beside your patch. Use matching `float32` or `float64` arguments.

```ydsp
import math.Spatial as spatial;

processor StereoWidth {
    input stream left, right;
    input parameter float amount = 1.0;
    output stream outL, outR;
    process {
        let (l, r) = spatial.width (left, right, amount);
        outL = l;
        outR = r;
    }
}
```

`width` scales only the side signal. Set `amount` to `0` for mono, `1` for
the original stereo image or above `1` to widen it. The gain is not clamped:
`-1` swaps channels and widening can push peaks above unity.

To process the channels separately, `encodeMidSide (left, right)` returns
the mid `(left + right) / 2` and side `(left - right) / 2`. Call
`decodeMidSide (mid, side)` to recover left and right.

## Horizontal ambisonics

Copy `math/Ambisonics.ydsp` from `examples/graphics/data/synths/` and
`import math.Ambisonics as ambi;`. In `process`, encode a mono source and
decode the horizontal sound field to stereo:

```ydsp
let (w, y, x) = ambi.encodeHorizontal (mono, azimuth);
let (left, right) = ambi.decodeStereo (w, y, x);
```

Azimuth is in radians, from front (+X) toward left (+Y). The encoder uses
first-order SN3D normalization and ACN channels 0, 1 and 3, omitting the
silent vertical channel. For multiple sources, sum each component before
decoding. The decoder uses two unit-peak cardioids aimed 45 degrees left
and right of front.

## Oscillators and envelopes

Play `Blend.ydsp` in the graphics demo's YDSP synth panel and move **Pulse
Mix** to crossfade from saw to square. To reuse the helpers, copy
`synth/Oscillators.ydsp` and `synth/Envelopes.ydsp` from
`examples/graphics/data/synths/` beside your patch, keeping the `synth/`
directory. Include the files you import in the project manifest's `sources`.

```ydsp
import synth.Oscillators as osc;
import synth.Envelopes as env;

processor Tone {
    input stream trigger;
    output stream out;
    state float phase, level;
    state bool decaying;
    process {
        let dt = 440.0 * samplePeriod;
        let (gain, afterPeak) = env.adsr (level, decaying, trigger > 0.0,
                                         0.01 * sampleRate, 0.1 * sampleRate,
                                         0.6, 0.25 * sampleRate);
        level = gain;
        decaying = afterPeak;
        out = gain * osc.saw (phase, dt);
        phase = osc.advance (phase, dt);
    }
}
```

Keep phase in cycles `[0, 1)` and advance it once per sample, even when
sharing it between waveforms. Use `osc.sine (phase)` or
`osc.pulse (phase, dt, width)` for a sine or pulse. Width is the fraction
of the cycle spent high (`0.5` for a square). Use `dt` from zero to `0.5`
cycles per sample. Saw and pulse use polynomial edge corrections (PolyBLEP)
to reduce, not eliminate, aliasing.

For attack and release only, use `level = env.ar (level, gate, attack, release);`.
Times are in samples, with a one-sample minimum. Attack and release specify
linear full-scale travel times, so retriggering partway through release starts
from the current level and takes less time. ADSR decays from the peak to the
sustain level (clamped to `[0, 1]`) while the gate stays high. Keep both ADSR
results between calls. Both libraries accept `float32` or `float64`; use the
same precision for all floating-point arguments.

## In this area

- [Language reference](language.md) - program structure, `processor` and
  `graph` definitions, the Faust-style composition algebra, the type system,
  intrinsics, the realtime contract, the public C++ API, diagnostics and
  project manifests.
- [Optimization](optimization.md) - the compile options that steer vectorization
  and numerics, fast math, portable targets, and how to read the optimization
  report.
- [Compiler and player](command-line.md) - the `yup_dsp_compiler` host tool:
  building bundles, listing audio and MIDI devices, playing a patch, hot
  reloading, and the editor diagnostics mode behind the VS Code extension.
- [Bundle format](bundle-format.md) - the RIFF `YDSP` container that carries a
  patch's editable source closure, metadata and diagnostics, and the CMake
  helper that embeds one.
- [Compiled patches](generated-c.md) - a patch generated as C when the project
  is built: `yup_add_ydsp_patch`, `YdspPatch` and `YdspProcessor`, a plugin
  with nothing of the compiler in it, and debugging a patch in its source.

## Related areas

- [DSP](../dsp/index.md) - the C++ processing blocks YDSP patches sit next to.
- [Audio graph](../audio-graph.md) and [processors](../processors.md) - what hosts a
  compiled patch.
- [Code editor](../../ui/code-editor.md) - the `CodeEditor` component, which
  has a built-in YDSP `SyntaxDefinition`.

```{toctree}
:hidden:
:maxdepth: 1

language
optimization
command-line
bundle-format
generated-c
```
