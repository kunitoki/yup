# Patches compiled into the application

A YDSP patch does not have to be compiled while the application runs. The
`yup_dsp_compiler` host tool turns it into C when the project is built, and the
application runs it as the same `YdspAudioGraph`: the same samples, with nothing
of the compiler in the binary.

**Module:** `yup_dsp_jit`, with the `yup_add_ydsp_patch` CMake function.

When upgrading, check `yup_dsp_compiler --version` and [regenerate the C11
kernels and metadata together](bundle-format.md#upgrading-bundles).
`YdspPatch::fromGenerated` checks the generated header's kernel ABI at
compile time. It cannot detect a stale `.c` file paired with a new header.

Generated C11 calls `fft` and `ifft` through the kernel context. The graph
prepares one `FFTProcessor<float>` per transform size per node, just as for
live patches. No compiler or C++ FFT headers are needed in the C source.

`YdspGenerateOptions::optimizationTier` selects the same [optimization
tiers](optimization.md) as live compilation. It defaults to `automatic`.
Changing the tier does not change `fastMath` or the deployment target.

Set `YdspGenerateOptions::emitOptimizationReport` before generation, then read
`compiler.getOptimizationReport().executionReport.getKernels()`. Each kernel
reports a structural `iterationExpression`. Its `transforms` list gives each
FFT's real sample count (`size`), direction (`inverse` is true for `ifft`)
and enclosing loop expression (`1` outside loops). These expressions describe
loop bounds, not measured call counts or processing time.

The generation report also lists scheduled nodes and event handlers. An
instantiated generated patch exposes node metadata and, after `prepare()`,
[buffer sizes and queue limits](language.md#7-realtime-safety-and-the-execution-report).
It does not embed optimizer IR: kernel and handler lists are empty at runtime
and a graph with nodes cannot pass the IR safety check there.

## How it works

```mermaid
flowchart LR
    patch[".ydsp<br/>.ydsp-project"] -- "yup_dsp_compiler generate<br/>when building" --> kernels["Kernels, as C"]
    patch --> class["Program class, as C++"]
    kernels --> patch["YdspPatch"]
    class --> patch
    patch --> graph["YdspAudioGraph"]
    patch --> processor["YdspProcessor"]
    processor --> formats["CLAP, VST3, AU, AUv3,<br/>LV2, AAX, standalone"]
```

The patch goes through the whole compiler - parser, analysis, optimizer,
vectorizer - and only its last step changes: where the JIT writes machine code,
`generate` writes two files.

| File | What it holds |
| --- | --- |
| `MySynth.c` | The kernels of the patch: one C function for each processor, event handler and voice bank. |
| `MySynth.h` | The class `MySynth`, which describes the graph: its nodes, wiring, parameters and meters. |

Both stand on their own. The C source carries what it is written with and needs
the C library alone; the header includes nothing and names no type of YUP. They
can be compiled where YUP is not at hand, and read like any other source.

Pick this over the JIT when the patches of an application are known when it is
built: a plugin, a mobile application, anything that should not ship a compiler.
Keep the JIT for patches the user writes or edits while the application runs.
One patch can do both: it is auditioned with
[`yup_dsp_compiler run --hotreload`](command-line.md#hot-reload) and shipped
compiled.

## Building a patch

`yup_add_ydsp_patch` generates and compiles a patch, and the library it makes
carries the include path of the generated header:

```cmake
yup_add_ydsp_patch (my_synth_patch PATCH "patch/MySynth.ydsp")

yup_audio_plugin (
    TARGET_NAME my_synth
    PLUGIN_NAME "MySynth"
    PLUGIN_IS_SYNTH ON
    PLUGIN_CREATE_CLAP ON
    PLUGIN_CREATE_STANDALONE ON
    # ...
    DEFINITIONS YUP_DSP_JIT_ENABLE_COMPILER=0
    MODULES yup::yup_gui yup::yup_gui_theme yup::yup_audio_processors yup::yup_audio_gui yup::yup_dsp_jit)

target_sources (my_synth_shared PRIVATE source/MySynthPlugin.cpp)
target_link_libraries (my_synth_shared PRIVATE my_synth_patch)
```

The header and the class are named after the patch file, or after `CLASS_NAME`:

```cpp
#include <yup_dsp_jit/yup_dsp_jit.h>

#include "MySynth.h" // generated

extern "C" yup::AudioProcessor* createPluginProcessor()
{
    return new yup::YdspProcessor (yup::YdspPatch::fromGenerated<MySynth>(), "MySynth");
}
```

That is a whole plugin. Editing the patch, a source of its project or a file one
of them imports only builds again: nothing of the patch is read when
configuring. The compiler is built for the host by the first build needing it.
See the [CMake API](../../build-system/cmake-api.md#yup_add_ydsp_patch).

Each patch of a build needs a class name of its own: the kernels are C functions
named after it. CMake stops when two patches share one.

### Leaving the compiler out

`YUP_DSP_JIT_ENABLE_COMPILER=0` builds `yup_dsp_jit` without the language, the
optimizer, the JIT and bundles. `YdspPatch`, `YdspProcessor` and
`YdspAudioGraph` remain, which is all a compiled patch needs. On iOS the module
enforces `YUP_DSP_JIT_ENABLE_COMPILER=0`. Ship generated C there.

### Could iOS run interpreted WebAssembly instead?

**No-go for release.** An interpreter-only prototype using bundled, host-built
kernels is plausible, but YDSP has no iOS Wasm runtime. The [WAMR 2.4.6 iOS configuration](https://github.com/bytecodealliance/wasm-micro-runtime/blob/WAMR-2.4.6/product-mini/platforms/ios/CMakeLists.txt)
enables the interpreter with AOT and both JITs off. Keep those settings
and exclude LLVM and `wamrc`. Avoiding [executable-memory restrictions](https://support.apple.com/guide/security/security-of-runtime-process-sec15bfe098e/web)
does not establish App Store eligibility. Review [guideline 2.5.2](https://developer.apple.com/app-store/review/guidelines/#software-requirements)
separately before considering downloaded or user-authored patches.

The browser backend is not a drop-in replacement:

- `YdspWasmCodegen` exports `ydsp_kernel(i32) -> void` for both processing and
  events. The argument is a wasm32 context offset into shared `env.memory`
  (1 to 65,536 pages, not a required 4 GiB allocation). Emscripten already
  lives in that memory. An arm64 host cannot cast its pointers to `i32`.
  Provide bounded linear memory, marshal both context layouts and nested
  offsets for channels, state, parameters and samples, preserve state across
  calls and copy results back. Account for transfers between kernel instances.
- Replace the Emscripten registry with [WAMR embedding calls](https://github.com/bytecodealliance/wasm-micro-runtime/blob/WAMR-2.4.6/core/iwasm/include/wasm_export.h).
  Bind the requested `env` math functions with matching `f32`/`f64` signatures
  and bridge `ydspCommitOutputEvent` and `ydspTrace*` to bounded host queues.
  [WAMR build options](https://github.com/bytecodealliance/wasm-micro-runtime/blob/WAMR-2.4.6/doc/build_wamr.md)
  default shared memory off. Test the actual import or emit private memory;
  start scalar, then check SIMD with the fast interpreter and SIMDe.

No iOS size, memory, startup or callback measurements are available. Before
reconsidering, compare signed Release builds against generated C on the oldest
supported iPhone and a current device. Measure binary size delta, peak resident
memory and cold load time. Instantiate and warm off the audio thread. At 48 kHz
and 64/128 frames, stress a polyphonic patch with events and sample playback
under sustained load. Verify sample and event parity, silence on traps, no
callback allocations, locks or memory growth, and zero underruns. Record p99
and worst callback times including copies; require headroom within the
1.33/2.67 ms deadlines.

## Running a patch

Without a plugin around it, a patch is a graph:

```cpp
auto patch = yup::YdspPatch::fromGenerated<MySynth>();
auto graph = patch.instantiate();

if (graph.wasOk())
{
    graph.getReference()->prepare (48000.0, 512);
    // process() as for a graph the compiler made
}
```

`instantiate()` builds the graph from constants: nothing is parsed, analyzed or
compiled. Each call makes a graph with its own state. From there on it is the
`YdspAudioGraph` of the [language reference](language.md): parameters, meters,
events, MPE and latency behave as for a JIT-compiled patch.

## What the host sees

`YdspProcessor` shows the graph of the patch as an
[audio processor](../processors.md):

| In the patch | In the processor |
| --- | --- |
| Streams | The channels of one input and one output bus, in the order they are declared. `float32` ones are processed in place, `float64` ones converted. |
| `input event` endpoints | All receive the MIDI of the host. |
| `output event` endpoints of the graph | The MIDI output, sample accurate. |
| `input parameter` endpoints | Parameters, with their qualified name as ID: `cutoff` for one of the graph, `filter.cutoff` for one of a node. |
| `output parameter` endpoints | Read-only meter parameters, of any type but limited to 0 to 1. For other values read the graph: `processor.getGraph()->getIntOutputValue ("steps")`. |
| [Host transport](language.md#host-transport) | Tempo, play/record/loop flags, loop points, meter, PPQ, bar start and timeline samples from `AudioProcessContext::playHead`, read once even across chunks. Check the `hostHas…` flags for missing data. |

For mid-block changes call `YdspProcessor::processBlock (context, changes)`
with a span of `YdspTransportChange` snapshots. Use strictly increasing
offsets from the start of the entire callback. The processor rebases changes
and carries the latest position across its internal chunks. Invalid changes
silence the whole callback and clear MIDI.

MIDI offsets also refer to the full callback. The processor reads the host
buffer directly, even across chunks, and replaces its contents with the
patch's output. For allocation-free MIDI storage, prepare for the largest
callback and reserve `processor.getGraph()->getMidiOutputBufferSizeBytes()`
bytes in the host `MidiBuffer` after successful preparation. A larger callback
can accumulate more output than one prepared block and grow either buffer.

A parameter takes its name from `name`, its range from `min`, `max` and `step`,
its skew from `mid`, its unit from `unit`, and becomes an enumerated one with
`values`. The parameters of a node are grouped under its name. Each gets a host
ID hashed from its ID, so automation survives parameters being added or
reordered; renaming one makes it another parameter.
The processor sends up to 64 changed parameters per host callback. If it hits
the limit, the next callback resumes at the next parameter so continuous
automation cannot indefinitely delay later controls.

Parameter values are sent to the patch at the start of each block, and are the
state saved in a session. The latency of the patch is reported to the host.

For a live patch, pass the graph returned by `YdspCompiler::compile` to
`YdspProcessor` with `std::move`. The processor takes ownership of the graph,
including any samples already bound to it.

For either kind of patch, call `processor.bindSample (slot, buffer, sourceRate)`
on the control thread with processing stopped. Start at slot zero and append
without gaps, or replace an existing slot. The graph copies the audio, so you
can release the buffer. Bind before `prepareToPlay()` or `flush()` if `init`
reads the sample or its metadata. Both calls keep the bank. Saved processor
state does not include samples, so bind them again for a new instance.
For host-decoded audio, `processor.bindSample (slot, channels, frames, sourceRate)`
accepts a span of channel pointers without requiring a file format library.

For a complete example, build `examples/graphics/data/synths/samples/StereoSampler.ydsp`
with `yup_add_ydsp_patch`. Bind a mono or stereo recording in slot zero before
preparation. The patch duplicates mono input to both outputs. By default it
plays once at the recording's original speed. Set `speed` to `2` to play an
octave higher or `0` to hold the current frame. Set `loopStart` and `loopEnd`
in integer source frames with `setIntParameter`. The prefix plays once, then
the region repeats up to but excluding the end frame. Invalid regions play
the recording once. For example,
`[12000, 36000)` repeats half a second of a 48 kHz recording at normal speed.
The example limits these controls to `2^24` frames so each integer is exactly
representable by a float host parameter. See [prepared samples](language.md#prepared-samples).

Without an editor of its own, a `YdspProcessor` opens the
[generic editor](../audio-gui.md#generic-editor) when `yup_audio_gui` is part of
the build. For an interface of your own, subclass it and return your editor: a
[`.yui` document](../../ui/yui/documents.md#audio-parameters) binds its controls
to `params.<id>`, meters included.

## Speed and numbers

The kernels are optimized twice. The YDSP optimizer does what it does for the
JIT - it vectorizes loops, runs the voices of a bank together, fuses
multiply-adds and removes the checks it can prove - and writes the result with
SIMD intrinsics: SSE2, NEON or WebAssembly SIMD, four lanes by default. The
C compiler then optimizes that, whatever the configuration of the build: a Debug
application runs the kernels it will ship.

For an x86-64 deployment with AVX2 and FMA, enable eight-lane loops and voice
batches:

```cmake
yup_add_ydsp_patch (my_synth_patch PATCH "patch/MySynth.ydsp" C11_TARGET avx2)
```

This sets `generate --c11-target avx2` and compiles only the kernels with
`-mavx2 -mfma`, or `/arch:AVX2` with MSVC. In C++, set
`options.target = yup::YdspGenerateTarget::avx2` and supply the same flags when
compiling the generated C. Compiled with `-mavx2` alone, it also runs on CPUs
without FMA. The generator can run on any host. There is no runtime dispatch:
keep `portable` for universal binaries or unknown CPUs.

The C compiler is given no license to change a result. The kernels are compiled without
contraction or fast math, and call the C library where the patch does: without
fast math a `float` call is evaluated in `double` and rounded once, as the JIT
does. A patch generated with `--no-fast-math` renders the samples of the JIT
bit for bit. With
fast math, the default, it does so on ARM; on x86-64 the JIT at four lanes has
no fused multiply-add, so some operations round differently by one unit in the
last place, which a filter with feedback can amplify.

| | JIT | Compiled |
| --- | --- | --- |
| Lanes | 4, or 8 with AVX2 | 4, or up to 8 with `C11_TARGET avx2` |
| Transcendentals of a vectorized loop | `sleef_library` | `sleef_library`, and the C library on WebAssembly and iOS |
| Optimized for | The CPU it runs on | The flags the application is built with |

## Debugging a patch

The generated C maps each statement back to the patch with `#line` directives,
and is built with debug information. A breakpoint set in the `.ydsp` file stops
there, a debugger steps through the statements of the patch, and a profiler
attributes time to its lines. Errors of the C compiler, should there be any,
point at the patch as well.

The kernels are always optimized, so stepping follows optimized code: it can
jump between lines, run those of a vectorized loop more than once, and not show
a value that was optimized away. Locals are the values of the compiler, not the
variables of the patch. What reliably works is breaking on a line and seeing
where time goes.

`OPTIONS --no-line-directives` generates plain C, to read it or to debug the
generated code itself.

## Limits

- The kernel and event handler lists of the generated graph's execution report
  are empty at runtime. The compiler collects them only on request during
  generation and does not export them.
- Two patches generated as a class of the same name can't be linked in one
  binary.
- With the Visual C++ compiler, Debug builds optimize the kernels through
  pragmas of the generated source.

## Related pages

- [Language reference](language.md) - what a patch is made of.
- [Compiler and player](command-line.md) - the `generate` mode of the tool.
- [Bundles](bundle-format.md) - the other way to ship a patch: precompiled
  machine code, loaded while running.
- [Cmajor patches](https://kunitoki.github.io/yup-marketplace/#/module/cmajor) - the same workflow for a patch written in
  Cmajor.
- [ydsp example](https://github.com/kunitoki/yup/tree/main/examples/ydsp) - a
  small synth as a plugin and a standalone application, the same patch as the
  cmajor example.
