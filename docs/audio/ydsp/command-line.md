# YDSP compiler and player

`yup_dsp_compiler` builds and inspects bundles, generates C11, inspects graphs,
renders and tunes offline, provides language-server support and plays patches through
the computer's audio and MIDI devices. Run `yup_dsp_compiler --help` for usage.

## Compatibility

```sh
yup_dsp_compiler --version
yup_dsp_compiler --inspect Patch.ydsb
```

`--version` prints the YUP build version, supported bundle formats, language,
runtime and native ABI versions, codegen revision and generated C11 kernel ABI.
`--inspect` validates the bundle before printing its format and required
revisions. It does not execute the kernels. If the loader rejects an older
bundle, [regenerate it from source](bundle-format.md#upgrading-bundles).
The project manifest's `formatVersion` stays at `1`.

## Bundles

```sh
yup_dsp_compiler Main.ydsp --output Main.ydsb --target macos-arm64
yup_dsp_compiler Patch.ydsp-project --output Patch.ydsb --main AlternateMain --target macos-arm64 --fast-math
yup_dsp_compiler --inspect Patch.ydsb --list
```

Both inputs package explicit imports. Projects select the manifest's `main`
unless `--main` overrides it. Files remain separately scoped. Project bundles
retain the chosen entry point and patch metadata; they do not need the original
manifest or source files when instantiated. Unused alternate source files are
not packaged. Projects with declared samples use version 4 and embed the
original files. `--inspect --list` shows the slot, relative path and byte
count. Projects without samples use version 3; plain patches use version 2.

`--target` can be repeated, using `macos`, `linux`, or `windows` with `arm64` or
`x64`, separated by a hyphen. WebAssembly is included by default. Without a
`--target`, the bundle contains only WebAssembly artifacts. Native playback of a
bundle through the library requires its native target. `--fast-math` enables
fast math in bundles; source playback uses the compiler's default host policy.
`--listing` keeps the assembly of every kernel in the diagnostics of the
bundle, which makes it larger and slower to compile.

`--depfile FILE` writes the sources the bundle was compiled from as a rule a
build system reads, which is how `yup_add_ydsp_bundle` compiles a bundle again
when one of them changes.

The corresponding library API is
`YdspCompiler::compileProjectBundle(file, bundleOptions, mainOverride)`.

## Graph inspection

```sh
yup_dsp_compiler graph Main.ydsp
yup_dsp_compiler graph Patch.ydsp-project --main AlternateMain --json
```

`graph` compiles the patch with the host's playback settings without opening
devices or processing audio. It prints one JSON object, indented by default
or on one line with `--json`. `--main` overrides a project's entry point;
standalone sources must supply an executable graph. Invalid arguments exit
with status 2. Missing files and compilation errors exit with status 1.
Diagnostics go to stderr, leaving stdout empty on failure.

- `ports` describes the graph boundary. Each `nodes` entry has its own
  `ports`, instance `name`, `processor`, voice count, rate multiplier and
  divider, and `latencySamples` at the graph rate. These are the resolved
  nodes after subgraph expansion and fusion, not necessarily the nodes as
  written. `topologicalOrder` lists zero-based indices into `nodes`.
- `edges` connects `srcNode` and `srcPort` to `dstNode` and `dstPort`.
  Node `-1` means the graph boundary. Port indices count from zero **within
  the relevant kind and direction**: a `stream` from the boundary to a node
  connects two `inputStream` ports, while a node-to-node `event` connects
  `outputEvent` to `inputEvent`. A `parameter` connects two `inputParameter`
  ports and a `meter` connects two `outputParameter` ports. `delaySamples`
  excludes the compiler's separate `compensationSamples`.
- `samples` lists project sample slots and manifest-relative paths in binding
  order. Inspection does not open the audio files.
- Top-level `latencySamples` is the latency a host should report.
  `executionReport` includes total bounded iterations and per-kernel
  instruction counts, loop bounds and optimization decisions. `iterationExpression`
  includes block-dependent loop endpoints. Each kernel's `transforms` lists
  `fft` and `ifft` call sites, their frame sizes, whether the plan is bounded
  and the enclosing loop expression. Branches can reduce the actual call count.
  `executionReport.nodes` describes scheduled instances, voice counts, rate
  factors, feedback regions, state bytes per voice and float voice scratch
  channels. Each such channel holds one block, or one sample per voice in
  feedback. `eventHandlers` lists per-call work separately. Both `graph` and
  `generate` leave `prepared` null: no host limits or scratch allocations are
  assumed. `unknownCosts` lists work or storage the report cannot quantify.
  See [the execution report](language.md#7-realtime-safety-and-the-execution-report).
  `provenRealtimeSafe` describes structural bounds, not a guarantee that a callback meets
  its deadline. Results omit timings and are deterministic for the same
  inputs, compiler and host target; vectorization can differ between CPUs.

## Offline render

```sh
yup_dsp_compiler render Main.ydsp --request probe.json
yup_dsp_compiler render Patch.ydsp-project --main AlternateMain --request probe.json
```

`render` runs a short probe on a freshly prepared host graph with fast math
disabled, without opening devices. Save this `probe.json` for a mono patch
that doubles its input:

```json
{
  "sampleRate": 48000,
  "blocks": [1, 3, 2],
  "inputs": [[0, 1, -1, 0.25, 2, 0]],
  "reference": [[0, 2, -2, 0.5, 4, 0]],
  "absTolerance": 0.000001,
  "relTolerance": 0.00001
}
```

`blocks` gives the exact sequence of host block lengths, not a repeating
pattern. Each row in `inputs` holds one stream in declaration order, with
one finite float32 sample per frame across all blocks. Use `[]` for synths.
The JSON result on stdout contains `sampleRate`, `blocks` and `outputs`
in the same layout. Keep the request alongside the patch to replay it on
the same host and compiler. Different CPUs can produce different results.

To replay a host position, add `"transport": {"playing": true, "bpm": 120,
"ppq": 1.5, "timeInSamples": -3}`. Supply all four fields. BPM must be
positive and the sample position is a signed integer. This snapshot describes
the start of the render. While playing, both positions advance continuously
across blocks and event splits. When stopped they stay fixed. Event offsets
are always relative to the render, not the host position. Omit `transport`
to render without a host position.

Omit `reference` and both tolerances to just render. To compare, supply all
three, using a previous `outputs` array or another float32 reference.
Alternatively, save a render and pass it back with `--reference`. Keep
both tolerances in the second request but omit its inline `reference`:

```sh
yup_dsp_compiler render Main.ydsp --request probe.json > baseline.json
yup_dsp_compiler render Main.ydsp --request compare.json --reference baseline.json
```

The saved JSON (up to 32 MiB) must match the sample rate, channel count
and total frames. Block sizes may differ. Only audio is compared.
Both tolerances must be nonnegative. Every sample must satisfy
`abs(actual - expected) <= absTolerance + relTolerance * abs(expected)`.
The result adds `comparison` with `passed`, `maxAbsoluteError` and
`firstMismatch` (null on success, otherwise the zero-based channel and
sample, expected and actual values, `absoluteError` and `allowedError`,
scanned channel by channel). A mismatch still
prints the render but exits 1. Other errors leave stdout empty, with
diagnostics on stderr and exit 2 for usage or 1 for render failures.

For a patch with a MIDI input and a float32 parameter, add an `events`
array in nondecreasing absolute sample order, for example:

```json
[
  { "sample": 1, "input": 0, "midi": [144, 60, 127] },
  { "sample": 3, "parameter": "p.gain", "value": 0.5 },
  { "sample": 5, "input": 0, "midi": [128, 60, 0] }
]
```

Samples start at zero. An event on a block boundary lands at offset zero
of the next block. `input` indexes graph event inputs from zero; `midi`
accepts three-byte channel messages. Automation uses the graph or qualified
node parameter name and the runtime's sample-accurate step semantics.
For undersampled nodes, opt in with `"allowQuantizedAutomation": true`.
Each `/ N` node latches the last step on completion of each `N`-frame group,
including groups split across blocks.
Unsupported automation and dropped events fail the render. The response's
`midiOut` lists emitted MIDI bytes with absolute `sample` positions, up to
4096 messages. Audio reference comparisons do not compare MIDI.

For sample playback, supply decoded planar PCM in slot order. Projects
declaring samples require one entry per slot. The renderer uses these values
instead of opening the original files. Each of up to 256 entries has its
own sample rate and 1..16 equal channels of 1..65536 frames:

```json
{"sampleRate":48000, "blocks":[4], "inputs":[],
 "samples":[{"sampleRate":24000, "channels":[[1,0],[0,1]]}]}
```

Limits: 4 MiB request, integer sample rate 1..384000 Hz, 1..4096 frames
per block, 65536 frames total, 4096 events subject to runtime queue limits,
and up to 16 streams per direction and 16 event inputs. Only float32 audio
is returned.

## Offline tuning

```sh
yup_dsp_compiler tune Main.ydsp
yup_dsp_compiler tune Patch.ydsp-project --main AlternateMain --request probe.json --fast-math
```

`tune` measures 13 schedules on the host JIT in two stages:

1. Compare `automatic`, `natural`, `latency`, `pressure`, `mix2` and `mix4`.
   The last two schedule shared-input dot products in groups of two or four
   outputs respectively.
2. With the fastest accepted instruction policy, try the seven nonempty
   combinations of three flags. `separate` skips loop fusion, `rolled` skips
   bounded-loop unrolling and `samples` prefers an already vectorized sample
   loop to batching voices.

Use a representative number of active voices and block sizes when comparing
the two SIMD directions. The probe defaults to
strict math and 64 blocks of 256 frames at 48 kHz with deterministic noise
on the inputs. Use a [render request](#offline-render) for real block sizes,
MIDI, automation or samples. Use `--fast-math` to match default playback.

The JSON lists each candidate's median `nsPerSample` over nine timed rounds
or its rejection reason. `relativeToAutomatic` divides the median by the
`automatic` median from the same stage. The tuner ranks these ratios so
changes in machine load between stages have less influence.
MIDI must match `automatic` exactly. So must the audio,
unless you supply both `--fast-math` and a reference with tolerances. All
candidates, including `automatic`, must pass any supplied reference.

The selected `schedule` stays `automatic` unless another takes more than 5%
less time. Pass the returned name directly to `generate --loop-schedule`.
For example, `mix2+separate+rolled` pins the two-output policy and disables
fusion and unrolling. Append flags in the order `separate`, `rolled`, `samples`;
omit the `automatic` prefix when using flags alone. In C++, set
`YdspCompileOptions::loopSchedule` to `YdspLoopSchedule::mix2 | YdspLoopSchedule::separate | YdspLoopSchedule::rolled`
for the same result. Nothing is saved to the patch. Remeasure on
the deployment CPU and check generated C11 separately: the C compiler can
schedule instructions differently.

## Generated C

```sh
yup_dsp_compiler generate Main.ydsp --output generated
yup_dsp_compiler generate Patch.ydsp-project --output generated --name MySynth --main AlternateMain
yup_dsp_compiler generate Main.ydsp --output generated --no-fast-math --no-line-directives --depfile generated/Main.d
```

`generate` writes `<name>.c`, the kernels of the patch, and `<name>.h`, the
class describing its graph, into the output directory. `--name` is the name of
the class and of the files, the name of the input file by default: it must be a
C identifier. Neither file includes anything of YUP. See
[Compiled patches](generated-c.md) for what they are and how an application
runs them; `yup_add_ydsp_patch` invokes this mode when building.

| Option | Effect |
| --- | --- |
| `--main NAME` | Of a project: the processor or graph to generate, in the place of its `main`. |
| `--c11-target portable\|avx2` | Four lanes by default. `avx2` allows eight lanes and requires compiling the C file for x86-64 with `-mavx2 -mfma` (`-mavx2` alone for CPUs without FMA) or `/arch:AVX2`. No runtime CPU detection. |
| `--loop-schedule NAME` | Pin a [schedule or combination](#offline-tuning) before generating C11. Defaults to `automatic`. |
| `--no-fast-math` | Strict numerics, as `fastMath = false` for the JIT. Fast math is on by default, as it is for playback. |
| `--trace` | Keeps `trace` statements recording. |
| `--no-vector-math` | Keeps loops calling a transcendental scalar, for targets built without `sleef_library` (WebAssembly, iOS). |
| `--no-line-directives` | Leaves out the `#line` directives mapping the kernels to the patch. |
| `--optimization-report` | Prints JSON on stdout after generation: deployment target, math mode, IR width, enabled passes, rejected transforms, diagnostics, generation time and UTF-8 kernel source bytes before file newline conversion. `executionReport` uses the same layout as `graph --json` but describes the C11 target's optimized kernels, not the downstream C compiler's output. |
| `--depfile FILE` | Writes the sources the patch was generated from as a rule a build system reads. |

The corresponding library API is `YdspCompiler::generateSource(source, options, path)`
and `YdspCompiler::generateProjectSource(file, options, mainOverride)`.

## Devices and playback

```sh
yup_dsp_compiler devices
yup_dsp_compiler devices --json
yup_dsp_compiler run Main.ydsp --hotreload
yup_dsp_compiler run Patch.ydsp-project --hotreload
yup_dsp_compiler run Patch.ydsp-project --audio-type CoreAudio --audio-output "External Headphones" --audio-input none --midi-input "DEVICE-ID"
yup_dsp_compiler run Patch.ydsp-project --midi-output "DEVICE-ID" --sample-rate 48000 --block-size 256
yup_dsp_compiler run Patch.ydsp-project --verbose --test-note 60
```

Copy audio type and device names from `devices`. For MIDI, prefer the identifier;
a unique name is also accepted. MIDI input and output default to disconnected.
Use `--midi-input` and `--midi-output` to connect one of each. MIDI input is
broadcast to the graph's event inputs. Only short MIDI messages are accepted;
SysEx is not supported by this player.

Audio uses default devices unless selected explicitly. `--audio-input none`
feeds silence into the patch's inputs. Float32 stream endpoints map to hardware
channels in declaration order. Mono output is duplicated to the remaining
output channels. Multichannel patches require enough channels on the selected
device. Other stream element types are rejected. The actual sample rate and
buffer size are printed after opening the device; the device may negotiate
values different from those requested.

`--verbose` prints the selected audio backend, connected audio channels, MIDI
names and identifiers, patch stream counts, and - with `--hotreload` - how many
files are being watched. It also prints cumulative audio
callback and MIDI counters, the maximum output peak since startup, and non-finite
sample counts approximately once per second. If callback counts stay at zero,
the audio device is not delivering callbacks. If note counts stay at zero while
playing a keyboard, check the MIDI selection. A nonzero peak with no audible
sound points to the output routing or device volume.

Use `--test-note 60` to send middle C on MIDI channel 1 for two seconds without
a MIDI controller. This requires a patch event input. Synth patches normally
remain silent until they receive notes.

Startup and runtime errors print to stderr even without `--verbose`. Runtime
messages distinguish device stops, format/layout changes, and graph processing
errors, preserving device error text (up to 511 UTF-8 bytes). Callback errors are
captured in bounded storage; console printing happens on the control thread.

The player maps MIDI input timestamps from the block duration immediately
before each audio callback to sample offsets in the new block. For example,
a note received half a block before the callback plays halfway through the
block. Older messages start at sample zero; messages at or after the callback
are clamped to the last sample. Messages stay in arrival order even if their
timestamps go backward. MIDI output is drained on the control thread
approximately every 5 ms, without preserving sample offsets.
This is an auditioning host, not a sample-accurate external MIDI sequencer.
Queues are bounded; overflow counts are printed outside the audio callback and
all-sound-off messages prevent dropped note-offs from leaving voices held.
Press Ctrl+C to stop. Device loss or a device format change stops playback with
a message; restart to use the new configuration.

`run` accepts both an individual `.ydsp` file and a `.ydsp-project`. `--main`
requires a project; `--hotreload` works for either input. Playing `.ydsb` files
directly is not currently a CLI mode. The CLI player rejects projects with
declared samples instead of silently playing unbound slots. Use a host with
a decoder and [bind the samples before preparation](language.md#prepared-samples).

## Hot reload

The player polls the entry file and every file the last successful compile read,
waits for a stable poll, then compiles and prepares a new graph on a worker
thread. It swaps graphs at an audio block boundary and destroys the old graph on
the control thread. Audio processing does not load files, compile, allocate host
buffers, or print.

The watch list comes from the compiler itself, not from a second scan of the
sources: `YdspCompiler::getDiagnostics().getSourceIds()` returns the source
closure of the most recent compilation - the root source, every source listed in
a project manifest, and each transitively imported file that was found. A
standalone `.ydsp` therefore reloads when an imported library changes, not only
when the entry file does.

Invalid saves keep the previous graph playing and print diagnostics with
`path:line:column`, source context, and a caret. Fixing and saving the file
triggers another attempt. A failed reload retains the last valid watch list.
Changes made while compilation is underway cause that result to be
discarded and the latest files to be compiled.

A successful reload starts from a freshly prepared graph. At the block
boundary the player transfers compatible [persistent state](language.md#22-state-history)
marked `[[ role: persistent ]]`. An incompatible layout keeps the fresh state.
Voices and unmarked delay tails reset. There is no crossfade. Changes to audio channel counts require
stopping and starting the player. Device selections belong to the host and are
not stored in the portable project manifest.

## Editor diagnostics

`yup_dsp_compiler --lsp` reserves stdout for LSP messages. The VS Code extension
watches `.ydsp` and `.ydsp-project` files. Project manifests carry the YDSP icon
and are highlighted as YAML.
Editors that support `textDocument/semanticTokens/full` can highlight YDSP
declarations and references, helper calls, built-ins, keywords, operators and
literals. The server uses UTF-16 positions and the latest unsaved source.
Comments retain the editor's syntax highlighting.
Use **Go to Symbol in Editor** to jump to constants, functions, processors,
state fields, structs, graphs and nodes in the current unsaved `.ydsp` file.
**Go to Definition** follows local declarations, graph nodes and endpoints,
and qualified imports. It reads unsaved editor text before disk contents.
For overloaded helpers, **Go to Definition** and **Find All References** use
the argument count and recognizable scalar types. If the call is ambiguous,
the editor shows all matching declarations and their references.
**Completion** suggests matching functions from the current file and enclosing
processor, once per name even for overloads. Type an import name or alias and
`.` (for example, `g.` after `import lib.Gain as g;`) to see that module's
helpers. Suggestions follow unsaved edits and the prefix typed so far.
Inside `process` and `process block`, completion also suggests `fft` and `ifft`
at the start of a statement. **Hover** over a transform call to see the buffer
order, sizes and scaling. **Signature Help** highlights the current array
argument, including while you type an unfinished call in an unsaved file.
See [Real FFT transforms](language.md#real-fft-transforms).

**Signature Help** also opens on `(` and updates on `,` for user-defined helpers
in the file, the enclosing processor or a qualified import. It shows overloads
in declaration order and tracks the active argument of the innermost call,
including in unsaved edits. It selects the first overload with that parameter,
not by argument type. Generic declarations appear once. Other built-ins and
unresolved calls have no signature help.
Diagnostics support unsaved source and manifest contents, explicit imports,
UTF-16 editor positions, and clearing errors after a fix or document closure.
Errors in imports are published against their own file URI.

For a source document, the server searches its directory and parents for a
manifest that lists it. If multiple manifests list a file, open the intended
manifest to validate that project explicitly; diagnostics for a shared source
can be contributed by multiple open projects. Open manifests are validated even
when they contain errors. Standalone processor and function libraries receive
semantic validation without requiring a graph or generating executable code.
Bundle compilation and playback still require an executable entry point.

Library clients get the same checks from `YdspCompiler::validate()` for a source
and `validateProject()` for a project. They can supply unsaved file contents
using `YdspCompileOptions::sourceOverrides`, keyed by absolute paths.

## VS Code playback workflow

The VS Code extension plays patches through this command rather than
reimplementing playback. It contributes a **YDSP** Activity Bar container whose
**Patch Player** view has two tabs, each with an icon: **Performance** (keyboard)
holds the transport (Run, Stop, Restart) and the workspace patch list, while
**Settings** (gear) holds the audio backend, audio output, audio input and MIDI
input/output selects plus sample rate, block size, a test note, verbose
diagnostics and following the active patch:

1. **YDSP: Run Patch** is also available from a patch's editor title, the
   explorer context menu and the command palette. Pick a patch if several exist,
   then start one player subprocess. The patch list is ordered naturally by path
   (`Saw2.ydsp` before `Saw10.ydsp`) and never reorders between refreshes. Both
   input kinds start with `--hotreload`.
2. The panel's device selects and **YDSP: Select Audio/MIDI Devices** share one
   `devices --json` result, cached and refreshed on demand. Choices are
   remembered in workspace state. Audio offers Default, MIDI offers Disabled,
   and the audio input offers None.
3. A status-bar item shows the playing patch, with Run, Stop, Restart and device
   selection. Stopping sends SIGTERM; the child also exits when the extension
   closes. Device changes restart the player.
4. Playback is pinned: only one player subprocess exists per window, an identical
   request is never respawned, and switching editors changes nothing unless
   `ydsp.player.followActiveEditor` is set, which retargets that same player
   after a debounce.
5. Playback always starts with `--hotreload`, so saving an entry file or any
   file it imports updates the player once the compile succeeds. Unsaved typing
   updates diagnostics without changing the sound, and unsaved patch files are
   listed in the panel because playback compiles from disk. The player owns file
   watching, so terminal playback and VS Code behave the same way.
6. The LSP process stays separate from the player. Runtime messages appear in a
   YDSP Playback output channel; source diagnostics remain in Problems.

The panel keeps audio playback independent of language server restarts. The
player runs wherever the extension host runs, so in a remote, SSH or container
workspace the audio comes out of that machine and a note is written to the
playback channel. A future structured player status channel can report
compiling, playing, and failed reload states without interpreting console text.

## Verification

Build the host tool and the existing test target using your normal workflow,
then run:

- `YdspProjectTests.*` and `YdspBundle*` for project selection, nested imports,
  standalone bundles, and source-free round trips.
- `YdspJitDiagnosticsTests.*` for the registered source ids that drive hot reload.
- `YdspJitGraphTests.ReservedHostMidiOutputCapacityCoversDenseOutputWithoutAllocation`,
  preferably with allocation hooks enabled.
- `YdspGeneratedProgramTests.*`, `YdspSourceGenerationTests.*` and
  `YdspKernelSupportTests.*` for generated C: the example patches beside the
  JIT, the generated text, and what the kernels are written with.
- `python3 cmake/tools/ydsp_compiler/tests/test_cli.py /absolute/path/to/yup_dsp_compiler`
  for bundle CLI, `graph`, `generate`, invalid arguments, standalone `--hotreload`, and
  LSP framing, ranges, unsaved imports, semantic tokens and signature help. CI
  also runs it on macOS, Linux and Windows.
- The VS Code extension's TypeScript build, then open a source and manifest,
  introduce an imported-file error, and verify Problems and its caret range.
- On hardware: enumerate devices, play a generator and an audio-input effect,
  connect MIDI input/output, then test valid reload, invalid save, corrected
  save, manifest source-list changes, Ctrl+C, and device disconnection. Repeat
  the reload checks for a standalone source with an import.
- In the extension: run a patch from the panel, the editor title and the context
  menu; verify the status bar, the patch pin and the YDSP Playback channel; edit
  a source to trigger hot reload; save an invalid edit and confirm the previous
  patch keeps playing; change a device mid-playback; toggle Follow the active
  patch; then Stop and Restart and check that the child exits when the window
  closes.
