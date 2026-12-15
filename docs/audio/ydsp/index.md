# YDSP - the JIT-compiled DSP language

**YDSP** is a realtime audio DSP language, compiled by the `yup_dsp_jit` module
straight to native AArch64 and x86-64 code, and to WebAssembly with SIMD in the
browser. A `.ydsp` file declares `processor` kernels and composes them into
`graph` signal flows; the compiler turns that into an allocation-free function
the audio thread calls.

<p align="center">
  <img class="rounded" src="../../_static/images/yup_dsp_jit.jpg" alt="A synthesizer written in YDSP, in the graphics example" width="640">
</p>

**Modules covered:** `yup_dsp_jit`, with the `asmjit_library` and
`sleef_library` third-party modules and the `yup_dsp_compiler` host tool.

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
