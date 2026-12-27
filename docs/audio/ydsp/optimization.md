# YDSP optimization

A JIT-compiled YDSP patch is optimized when you load it, so the compiler
has to decide - on the machine it is running on - how wide to vectorize, which
transcendental implementations to call and whether to contract multiplies and
adds. `YdspCompileOptions` lets you steer those decisions, and
`YdspOptimizationReport` tells you what was decided.

The defaults are the right choice for an audio plugin: compile for the host
CPU, pick the fastest safe code, and keep the result bit-identical across
runs of the same binary on the same machine. Reach for this page when you need
stricter numerics, reproducible output across machines, or an explanation for
why a patch is slower than you expect.

## Compile options

```cpp
yup::YdspCompileOptions options;
options.optimizationTier = yup::YdspOptimizationTier::automatic;
options.fastMath = true;
options.emitOptimizationReport = true;

yup::YdspCompiler compiler;
auto graph = compiler.compile (source, options);

if (! graph)
    yup::Logger::writeToLog (compiler.getDiagnostics().toString());
```

| Option | Default | What it does |
| --- | --- | --- |
| `targetPolicy` | `YdspTargetPolicy::host` | `host` compiles for the CPU the code is running on. `baseline` compiles for `baselineTarget` instead, so the same instructions are emitted everywhere. |
| `baselineTarget` | `YdspNativeTarget::scalar` | The instruction set used when the policy is `baseline`: `scalar`, `sse2`, `avx2`, `avx512` or `asimd`. Ignored under the `host` policy. |
| `optimizationTier` | `YdspOptimizationTier::automatic` | `baseline` turns every loop transform off and keeps the kernels scalar. `automatic` enables vectorization, unrolling and reduction splitting. `aggressive` also looks for independent state updates it can schedule together in large banks and rounded control values it can reuse. The same setting is available on `YdspGenerateOptions` for C11. |
| `loopSchedule` | `YdspLoopSchedule::automatic` | Balance dependency latency and register pressure. `natural` keeps the order produced by earlier passes, `latency` prioritizes the critical path and `pressure` favors freeing registers early. `mix2` and `mix4` group output calculations. Loop transforms can be combined with one instruction schedule (see below). |
| `fastMath` | `true` | See [Fast math](#fast-math) below. |
| `emitOptimizationReport` | `false` | Fills in the report described in [Reading the report](#reading-the-report). It costs a little compile time, nothing at runtime. |
| `emitAssemblyListing` | `false` | Adds the assembly of every kernel to the diagnostics, as info items. Writing it out takes about a third of a compilation, so it is for inspecting what the compiler made, not for a host. |
| `enableTracing` | `false` | Keeps `trace` statements alive. When false, all tracing work is removed from the kernels - but trace strings and names are still checked, so a patch that compiles with tracing off compiles with it on. |
| `sourceOverrides` | empty | Unsaved editor text, keyed by absolute path, used instead of reading those files from disk. This is what a hot-reloading editor compiles from; see [Hot reload](command-line.md#hot-reload). |

```{note}
`optimizationTier` and `targetPolicy` are requests. The compiler only emits an
instruction set the CPU actually has, and only applies a transform it finds
profitable, so what you asked for and what you get can differ. The report says
which it was.
```

Use [offline tuning](command-line.md#offline-tuning) to compare schedules
on the target CPU. Set `options.loopSchedule = yup::YdspLoopSchedule::pressure;`
if `pressure` wins, for example. `YdspGenerateOptions` has the same setting.
Combine a schedule and a loop transform with `|`, for example
`YdspLoopSchedule::mix2 | YdspLoopSchedule::rolled`. Neither compilation
nor playback runs a benchmark.

- `mix2` and `mix4` prioritize two or four outputs at a time in matrix mixes
  that share inputs. They leave the order of operations within each sum
  unchanged. Smaller groups can reduce register pressure but expose less
  parallel work.
- `separate` keeps adjacent loops separate if merging them puts too much
  pressure on registers.
- `rolled` disables full unrolling of bounded loops without disabling SIMD.
- `samples` uses SIMD across samples instead of voices when the sample loop
  widened. Recursive voices that cannot widen across time can still run in
  batches. The tuner compares the cost of these choices on the whole patch.

## Fast math

`fastMath` is on by default and changes three things:

- **Transcendentals.** Common float32 operations such as `sin`, `tanh`, `exp`
  and `log` can use inline polynomials in scalar and vector code. When an
  angle is known to be in `[-128, 128]` radians and only its sine is needed,
  `sin` can use one polynomial instead of evaluating both sine and cosine.
  This helps oscillator banks with wrapped phases. Paired
  `sin` and `cos` calls on the same angle can share the range reduction
  and both polynomials within a basic block, even when scalar and SIMD
  calls are interleaved. For opposite rotations such
  as `0.5 * angle` and `-0.5 * angle`, scalar float32 code can also reuse
  the cosine and negate the sine. Other paths
  use the platform math library or [SLEEF](https://sleef.org/) where available.
  `pow(x, n)` for constant integer exponents 2 through 10 becomes a short
  chain of multiplies. For finite negative bases, integral exponents keep
  the sign for odd powers and return a positive magnitude for even powers.
  Fractional powers of negative bases return NaN.
  `exp`, `tanh` and powers of a constant base, such as `pow(10, db * 0.05)`,
  stay within 2 float32 steps of the exact result. `pow(x, y)` stays within 4
  steps for `y` between -4 and 4, plus about one step per unit of `y` beyond.
- **Contraction.** Where the target has a fused multiply-add, a multiply
  followed by an add may be fused into a single rounded operation.
  For phase wraps and delay taps, the compiler keeps
  multiply-adds separate along chains of `+`, `-`, `*` and `/` feeding
  `floor`, as in `floor (scale * (tap * decay + bias) - 0.25)`.
  This reduces the risk of crossing an integer boundary a sample early.
  On WebAssembly, x86-64 without FMA and the `scalar` target, which bundles
  use, and everywhere with `fastMath` off, separate operations round
  separately. An explicit `fma()` always rounds once.
- **Order of operations.** Where a chain such as
  `a * b + c - d * e` computes state the next sample waits for, its additions
  may be reordered so the term that arrives last - a value fed back from the
  previous sample, or the output of the stage before - is added last. A chain
  that feeds no state keeps its order, so it rounds the same in a short block
  as in a long one. `x * k1 * k2` multiplies by `k1 * k2` once when both are
  fixed for the block. The fixed gains of a mixer,
  a mid/side stage or an Ambisonic decoder can likewise become one gain per
  input and output. Gains driven by a [settled
  control](#what-the-compiler-does-on-its-own) are fixed too, so the last bits
  can change when a fade ends.
  A sum built one term at a time over many statements -
  `acc = acc + c[i] * h[i]` across the taps of a FIR - may be added up in a
  few partial sums side by side. This also applies to long channel mixes
  vectorized across samples. With `fastMath` off, channel sums and loop
  accumulations keep source order, including in the scalar tail. Explicit
  `fma()` calls are never split into partial sums or reordered with each other.
  With fast math, eligible held voices also stay packed across parameter
  steps. Each batch reads the same control timeline and mixes its lanes as
  a group, which can change rounding. Voices with pending handlers run
  individually. Strict automation, per-voice traces and explicit meter
  aggregation keep the scalar voice path.

  For sparse banks, mark a `state int` with `[[ role: voiceActivity ]]`
  so released, silent slots can skip processing at the graph rate. The
  runtime still checks activity each block. It packs eligible slots in
  slot order, runs tails of one or two voices individually, and writes
  state back before the next block. A lone handler at frame zero can
  precede a full scalar block without splitting it. Automation, transport
  changes and all-sound-off events at that frame keep their usual priority.

Turn it off when a patch is a reference implementation, when you are comparing
output against a double-precision model, or when a resonant structure at the
edge of stability behaves differently from the offline version. Expect it to
cost throughput in code built out of transcendentals. Compare the audio
as well as the processing cost, especially for feedback loops.

```cpp
options.fastMath = false; // disable fast approximations and implicit contraction
```

In strict SIMD code, `pow(2.0, x)` and `pow(10.0, x)` can use SLEEF's
dedicated `exp2` and `exp10` functions with the same 1 ULP accuracy target
as vector `pow`. The last bit can differ. Scalar calls keep the original `pow`.
Extracting a lane from a vector of wrapped phases preserves its known range.
This lets strict SIMD `sin` and `cos` use the bounded 1 ULP implementation
even when the oscillator and its output run in separate loops. On targets
with packed FMA, a bounded sine alone needs only one polynomial. Both this
path and strict SIMD `tanh` can use fused operations internally.
That does not fuse separate operations in your patch.

```{admonition} Determinism
:class: tip
Do not assume bit-identical output across targets. SIMD width, math library
and available instructions, such as a fused multiply-add, can change rounding.
Compare representative renders on the targets you ship.
```

## Targets and portability

Under the default `host` policy the compiler reads the CPU's features and emits
the best instruction set it finds: SSE2 or AVX2 on x86-64, ASIMD on AArch64,
scalar code where there is nothing better. In the browser it emits four-lane
`f32x4` WebAssembly SIMD, as long as the application itself was built with
`-msimd128` - Emscripten's default. A scalar WASM build keeps every loop
transform off and records why in the report.

That is what you want in an application: the patch is compiled on the machine
that will run it. It is *not* what you want when you need two machines to
produce identical samples, or when you are measuring one instruction set on a
CPU that has a wider one. For those, pin the target:

```cpp
options.targetPolicy = yup::YdspTargetPolicy::baseline;
options.baselineTarget = yup::YdspNativeTarget::sse2;
```

Precompiled [bundles](bundle-format.md) take this further: their native kernels
always use baseline scalar instructions, so a `.ydsb` never depends on the CPU
features of the machine that built it, and instantiating one loads the stored
code rather than generating new code for the host. Compile from source with
`YdspCompiler::compile()` when you want the host's instruction set.

```{note}
AVX-512 is never selected today, even on a CPU that has it: on several
microarchitectures the wider registers cost more in clock throttling than they
return, and the compiler has no benchmark feedback to tell the two cases
apart. It uses AVX2 instead and says so in `rejectedTransforms`.
```

## Preparing browser audio

Each JavaScript realm has its own WebAssembly instances, even when two realms
share memory. `graph.prepare()` prepares the calling realm. If another realm
will render the graph, call `graph.prewarmKernels()` there **before** enabling
playback, not in the first render callback. Repeat for every new graph or
worklet. The call is idempotent and succeeds without doing work on native hosts.

With a YUP AudioWorklet device, use `yup::postToAudioWorklet()` from the main
thread to schedule setup outside the render callback. Check both the scheduling
result and the `Result` returned by `prewarmKernels()`. Keep the graph alive
and render silence until setup succeeds. The graphics demo's `YdspSynths.h`
shows how to publish readiness and report failures on the UI thread. For a
`YdspProcessor`, prewarm the graph returned by `getGraph()` the same way.
When replacing a graph in a long-lived worklet, stop rendering it, then
post `releaseKernelsInCurrentRealm()` there before dropping the graph.
Destruction alone releases registrations only in the realm that destroys it.

`process()` never compiles or logs. A missing kernel returns `notPrepared`
before consuming inputs or touching outputs. A WebAssembly trap returns
`kernelFailed` after potentially writing partial output. Discard that block
and reset the graph off the audio thread before resuming. `YdspProcessor`
discards the entire callback, including MIDI and any earlier chunks, and
stays silent until `prepareToPlay()` succeeds again.

## Reading the report

For C11, set `YdspGenerateOptions::emitOptimizationReport` before calling
`generateSource()` or `generateProjectSource()`. The target is `Portable C11`
or `AVX2 C11`, not the generator CPU. `vectorWidth` includes the widest emitted
voice batch. `generatedCodeSize` counts UTF-8 bytes in the `.c`
file only. Timing covers generation, not the downstream C build. The reported
width describes the optimized IR, not the instructions chosen by the C compiler.

Set `emitOptimizationReport` and read `YdspCompiler::getOptimizationReport()`
after a successful compile. It describes the code that was actually emitted:

```cpp
yup::YdspCompileOptions options;
options.emitOptimizationReport = true;

yup::YdspCompiler compiler;
auto graph = compiler.compile (source, options);

if (graph)
{
    const auto& report = compiler.getOptimizationReport();

    yup::Logger::writeToLog (yup::String ("isa: ") + report.selectedMicroarchitecture
                             + ", lanes: " + yup::String (report.vectorWidth)
                             + ", vectorized: " + yup::String (report.vectorizationEnabled ? "yes" : "no")
                             + ", code: " + yup::String (report.generatedCodeSize) + " bytes"
                             + ", compiled in " + yup::String (report.compileTimeMilliseconds, 2) + " ms");

    for (const auto& rejected : report.rejectedTransforms)
        yup::Logger::writeToLog ("rejected: " + rejected);
}
```

| Field | What it tells you |
| --- | --- |
| `optimizationTier`, `fastMath` | The settings the compile ran with, echoed back. |
| `selectedIsa` | The instruction set actually emitted, after capability and profitability checks. |
| `selectedMicroarchitecture` | The CPU the host policy identified, as a readable name. |
| `vectorWidth` | How many samples one widened operation processes. `1` means scalar code. |
| `vectorizationEnabled` | Whether the kernels were widened at all. |
| `unrollingEnabled` | Whether bounded loops were fully unrolled. |
| `reductionSplittingEnabled` | Whether accumulation chains were split so lanes accumulate independently. |
| `contractionEnabled` | Whether multiplies and adds may be fused: `fastMath` is on and the target has a fused multiply-add. |
| `rejectedTransforms` | Every transform the compiler considered and declined, with its reason. This is the field to read when a patch is slower than expected. |
| `generatedCodeSize` | Size of the emitted machine code, in bytes. |
| `compileTimeMilliseconds` | How long the compile took - useful when a hot-reload cycle starts to feel slow. |
| `cacheHit`, `cacheDecision` | Whether the compiled code came from the cache, and why. |
| `loopSchedule`, `benchmarkDecision` | The scheduling policy and whether the caller pinned it. The baseline tier keeps `automatic`. |

A report requested on one compile describes that compile only;
`getOptimizationReport()` always returns the most recent one. When the last
compile did not request a report, `generatedCodeSize` and
`compileTimeMilliseconds` are zero.

## Reading FFT work in the execution report

Read `graph->getExecutionReport().getKernels()` to see the work in each
kernel. `boundedIterationCount` and `getTotalBoundedIterations()` count
constant loop structure, not FFT arithmetic. A loop-free block with an
`fft` and an `ifft` still contributes one unit, but `kernel.transforms`
contains two entries in optimized IR order.

Each entry gives the real sample count `size` (not the length of the
interleaved spectrum), `inverse` (`true` for `ifft`) and the enclosing
loops' `iterationExpression`. For example, a site outside loops reports
`1`, while one in the sample loop reports `blockSize`. These expressions
use loop endpoints, not exact call counts. A branch can skip a site.

`bounded` means **one call** references a supported fixed-size plan with
the matching direction. A missing or inconsistent plan makes both
`kernel.provenRealtimeSafe` and `report.isProvenRealtimeSafe()` false.
A valid plan does not guarantee a callback deadline. Measure the prepared
graph at the block sizes and voice counts you use.

## What the compiler does on its own

You do not schedule any of this; it is listed so the report's fields mean
something. Between parsing and code generation the compiler folds constants,
simplifies arithmetic, turns small branches into selects, forwards stores to
loads, eliminates common subexpressions and dead code, hoists loop-invariant
work out of the sample loop, removes array bounds checks it can prove are never
taken, fuses and unrolls loops, widens them to the target's vector width,
splits reduction chains so lanes accumulate independently, keeps scalar state
and small constant-indexed state arrays in registers across the sample loop,
and contracts and reorders multiplies and adds where `fastMath` allows it.

A few consequences are worth knowing when you write a patch:

- **Intermediate arrays.** Adjacent loops can share a value when the first
  writes `temp[i]` and the second reads `temp[j]` at the same iteration.
  Matching indices such as `2 * i + 1` and `2 * j + 1` also allow fusion for
  fixed bounds. Loops over separate ranges or interleaved channels of the
  same array (such as `2 * i` and `2 * j + 1`) can also fuse when the compiler
  proves they never touch the same element.
  A consumer can also trail the producer: writing `temp[2 * i + 3]` and
  reading `temp[2 * j + 1]` keeps the read from the previous iteration.
  Fusion stops if a read needs a future write or only one of the two loops
  sharing the array can use SIMD. The compiler can
  remove the stores if no reads remain and the array is private to `process`.
- **Interleaved pairs.** Fixed-bound loops can read or write stereo pairs
  `a[2 * i]` and `a[2 * i + 1]` with two contiguous SIMD transfers on four-
  and eight-lane targets. Both channels must be in bounds. Write each
  channel once and use separate source and destination arrays. A loop
  that also reads the destination keeps its original ordering.
- **Mode switches.** When a block-stable parameter selects between two
  arithmetic expressions on the same input stream, the compiler can choose
  one loop per block and vectorize it. A sample-dependent condition still
  selects the result per sample.
- **Large filter banks.** For sample processors with at least 128 scalar
  `float` states, generated C11 and the ASIMD, SSE2 and AVX2 JIT backends
  access those states directly and keep each section's instructions together
  to reduce stack spills.
  On four-lane targets with packed FMA, two to four independent two-state
  sections can share a SIMD register for each state. Their coefficients can
  differ. `YdspOptimizationTier::aggressive` also considers sections with
  other state counts, history shifts such as `older = previous; previous = next;`
  and inputs computed between sections. Sections that feed one another stay
  in dependency order, and strict mode keeps the output sum in source order.
  Compare the two tiers on the deployment CPU. For a bank of smoothed
  gains, the first sample can also establish that the control arrays have
  settled. A new block always runs the first update again.
- **A `process block` keeps scalar state in registers too.** It is read once
  and written back once, so a recurrence written inside a
  `for n in 0..blockSize` loop does not go through memory on every sample.
  In either mode, adjacent filter stages can also share a private history
  when both cells start at zero and always receive the same sample. In
  strict mode, an output mix and a state update can reuse the same value
  from a SIMD lane without changing the order of the mix.
- **Long delay cascades.** In both modes, a mono chain of independent rings
  can run in batches that reuse the output buffer. Each stage needs its own
  cursor and passes one signal to the next. The gains and equations can
  differ, and declaration order does not matter. Four-lane targets can process
  consecutive samples together up to the first wrap. Strict mode preserves
  separate rounding. If a write would replace a later input sample, all
  stages finish that frame before advancing.
- **Feedback across samples.** In fast mode the compiler can group four
  samples of `y = drive + p * y` when `p` is fixed for the block and there
  is enough work to offset the extra arithmetic. The drive can include a
  one-sample delay or a wrapping integer sequence. Saturating updates are
  not interchangeable with wrapping ones. Nearly undamped or growing feedback
  and short tails use the original sample order.
- **Filter cascades.** A loop over the stages of an equalizer, such as
  `for k in 0..10 { ... x = y; }`, can run four stages at once, each on an
  earlier sample than the stage before it. Strict mode produces the same bits
  as the scalar loop. A stage may read and write its own state, and read
  coefficients that are computed ahead of the sample loop. Blocks of a few
  samples and partly overlapping buffers use the original loop.
- **Attack and release.** A one-pole envelope can evaluate both updates in
  parallel and select the result with the original comparison. Strict mode
  preserves the order and rounding of the selected calculation.
- **Hadamard mixing.** Fast mode can share sums and differences across a
  complete 4-, 8- or 16-channel Walsh-Hadamard mix. An eight-channel mix
  takes 24 additions and subtractions instead of 56 independent operations.
  Strict mode keeps the original evaluation order.
- **Feedback delay matrices.** Both modes can process four frames at once when
  the taps and write head have contiguous, nonoverlapping windows and the
  saved feedback matches the tap history. Short delays, wraps and mismatched
  history use the original sample loop.
  When feedback rows and output rows each use matching expressions, a
  block can reuse one mix per group. The coefficients must match bit for
  bit within each group. Changing a gain restores the separate mixes.
- **Symmetric output mixes.** In fast mode, vectorized outputs with constant
  gains can share their common terms and add or subtract the terms whose
  gains have opposite signs. Strict mode can reuse a product by subtracting
  it instead of adding its opposite, without reordering the sum. Both
  `gain * input` and `input * gain` are recognized.
- **Zero gains.** In either mode a product with a constant zero factor, such
  as an unused entry of a gain matrix, is left out of a sum. The result is
  equal while the other factor is finite, though a zero can have the other
  sign. An infinity or a NaN there does not reach the sum. Strict mode still
  computes `x * 0.0` on its own.
- **Settled controls.** In either mode a sample loop can check whether its
  input-independent smoothers or crossfade controls would leave every state
  bit unchanged. If so, their coefficients and fixed delay taps
  are computed once for that span. With `aggressive`, a coefficient such as
  `sin (target + error)` can also be reused while the error still decays.
  The compiler checks that the rounded argument has the same bits throughout
  the rest of the decay, not just on two consecutive samples. The error
  still advances every sample, including when the audio uses it directly.
  Delay heads, buffer accesses and decisions
  based on audio input still run in sample order. A new target or a fade in
  progress keeps the per-sample updates. On targets with vector math, the
  compiler can still apply a moving gain and shape several input samples
  at once before running a feedback filter in sample order. In strict mode,
  chains of expensive math calls can process up to four moving controls in
  32-sample chunks without increasing the scratch budget. Short tails and
  overlapping buffers that would overwrite unread samples use the scalar loop.
  Independent coefficients can be reused even without a vector math library.
  An oscillator's conditional phase wrap still runs every sample. In fast
  mode, a linear filter with four coupled states and one driving signal can
  update the states together once the controls settle. If the stability
  check fails, processing stays on the original loop.
- **Math calls.** Strict four-lane sine and cosine of the same angle
  can share range reduction even for large angles. The scheduler can pair
  separated calls when the angle is unchanged and moving the second result
  earlier cannot overwrite a live value. The native JIT can also
  pair scalar float32 `sin` and `cos` across intervening vector calls
  when their input is unchanged. The scheduler delays
  independent input reads and broadcasts to reduce spills across math calls.
  Independent channels can compute their angles together before processing
  feedback. Coefficients can stay in SIMD lanes through division and clamping
  even when the filter stages themselves must run in order.
- **Coefficients computed in the process body run once per block.** Anything
  that depends only on parameters, the sample rate and constants - a `tan`, an
  `exp`, a `?:` that picks between two such values - is moved ahead of the
  sample loop. You do not need to restructure the patch to get that.
- **A state array that only its `{ ... }` initializer writes is a table of
  constants.** `m[3]` is then the literal you wrote, and is folded like one.
  One assignment to an element anywhere in the processor makes the array
  ordinary state again.
- **A bank loop may use its variable as a number.** `float (i)` and
  `float (i + 1)` - the harmonic number of an additive bank - no longer keep a
  constant-bound loop scalar.

- **A small state array indexed by constants is as cheap as scalar state.** The
  stages of a filter written as `z[0]`, `z[1]`, ... (up to 8 elements per
  array, 16 per processor) live in registers for the whole block. An index
  that is only known at run time keeps the array in memory.
- **FIR filters can mirror a small history.** For an unrolled loop
  reading `history[(cursor - tap) & (size - 1)]`, a second copy of a private,
  initially zero power-of-two ring can replace repeated wrap calculations
  with constant offsets. This costs one extra store per sample and at most
  512 extra bytes per voice per eligible kernel. Kernels with four lanes can
  also reverse groups of read-only coefficients once per block, multiply four
  adjacent taps at a time and compute four consecutive outputs together, for
  16 to 64 taps. Short tails, unaligned write positions and unsafe buffer
  overlap use the one-sample loop. Strict mode, and fast mode without FMA, add
  the rounded products in the original tap order, starting from the original
  accumulator. Fast mode with FMA adds partial sums, so the last bits can
  depend on the block size.

- **Bounds checks disappear when they can be proven redundant.** Integer
  `min` and `max` disappear when the operand ranges prove which argument
  wins. An integer `clamp` disappears when the value is already in range.
  For a 64-element array, `if (i >= 0 && i < 64)` can remove the second
  check on `data[i]` inside the branch. The proof does not carry past a
  reassignment of `i` or a join with an unguarded path.
  Nested floating-point limits such as `max (-1.0, max (0.0, x))` keep
  only the stricter limit. Equal limits are retained to preserve signed zero.
  For example, a tap in `[0, 15]` needs no clamp, but its
  interpolating neighbor `tap + 1` still needs the upper limit. Indexing a
  delay line with an expression the compiler can bound - a wrapped counter, a
  `%` by the array length, a mask - costs nothing. An index it cannot bound
  keeps its check. The same reasoning removes the overflow checks of integer
  arithmetic, so it pays to let the compiler see the range of a position: write
  it as `i = i + 1; if (i >= n) { i = 0; }` or as `i = (i + 1) & mask`, and
  `i - k` and `(i - k) & mask` are then plain instructions. The mask can be
  a state variable if every write keeps it in range, including resets and
  event handlers. For fixed-point increments, bind the input once with `let`:
  the compiler knows that `x - floor (x)` and `x - rint (x)` have magnitude
  at most one for finite `x`. It can then prove that adding the scaled integer
  increment to a masked counter cannot overflow. A `for` variable with
  constant bounds has a known range too. On ARM64, constant shifts in
  fixed-point phase counters can use immediate instructions. When saturation
  is still needed, the JIT folds the sign shift into the overflow limit calculation.
- **Generated C11.** Four consecutive single-use gain broadcasts can share
  a vector. On ARM64, a bounded conversion such as `int (clamp (x, 0.0, 127.0))`
  can fold the NaN guard into the conversion. Scalar `float` min and max
  can use a single ARM64 instruction while still propagating NaNs and
  ordering `-0.0` below `+0.0`. Ring counters can test the last
  position before incrementing, without changing the wrap point. For banks
  of four or more long delay lines, the native JIT and generated C11 can advance the indices together
  until the next wrap or the end of the block. This keeps sample order and
  works in both math modes, even when the delays have different lengths.
- **A kernel calling SLEEF widens its loops to four lanes at most**, because the
  SLEEF routines come in four-lane form. On AVX2, one using `asin`, `sinh` or
  `fmod`, or any transcendental with `fastMath` off, gets four lanes instead of
  eight. With fast math, `sin` and `exp` are inline and keep the full width.

## Making a patch faster

1. Compile with `emitOptimizationReport` on and look at `vectorWidth` and
   `vectorizationEnabled` first. Scalar code is the single biggest thing to
   fix.
2. Read `rejectedTransforms`. It names what the compiler wanted to do and
   could not.
3. Keep the per-sample body branch-free where you can. Small branches become
   selects and stay vectorizable; branches around large blocks do not.
4. Keep expensive stateless math apart from per-sample state. A filter memory
   or a phase usually keeps its whole sample loop scalar, and
   [fusion](language.md#35-automatic-kernel-fusion) puts connected per-sample
   nodes in one loop. A node written as a `process block` that loops over
   `blockSize` is not fused, so its `tanh` or `pow` can run on several samples
   at a time.
5. Bound your array indices visibly, so the checks fold away.
6. Prefer the plain arithmetic operators over transcendentals in the inner
   loop, and lift anything that does not change per sample into an `init`
   block.
7. Leave `fastMath` on unless you have a reason not to.

## Checking optimizer passes

The compiler checks target capabilities before lowering and can rebuild at
a narrower SIMD width or use scalar code. With `emitOptimizationReport`,
`rejectedTransforms` records retries.

For compiler debugging, build `yup_dsp_jit` with
`YUP_DSP_JIT_VERIFY_PASSES=1`. The first failed structural check reports
the kernel, pass and IR before and after the change. This copies the kernel
at each pass, so leave it off when measuring compilation time.

## Measuring callback latency

The opt-in `StereoDelay` benchmark compares the native JIT or Wasm runtime
with generated C11 at 48 kHz. It times `process()` after warm-up, with and
without damping automation, at 32, 128 and 512 frames. It checks both output
channels outside the timed region.

```sh
GTEST_ALSO_RUN_DISABLED_TESTS=1 just test Release 'YdspGeneratedProgramTests.*Callback*' yup_dsp_jit
GTEST_ALSO_RUN_DISABLED_TESTS=1 just emscripten_test_release 'YdspGeneratedProgramTests.*Callback*' yup_dsp_jit
```

Read the `StereoDelay` rows in the CTest log. Compare the median and
interquartile range across repeated runs on the same machine. The 99th and
99.9th percentiles, maximum and deadline misses describe 1,000 calls per case,
not an audio driver's scheduling guarantees. A miss means `process()` took
longer than the block duration. Keep strict and fast-math results separate.

## Related pages

- [Language reference](language.md) - the realtime contract and the execution
  report that covers allocation and realtime safety, which are separate from
  the native-code report described here.
- [Compiler and player](command-line.md) - `yup_dsp_compiler --fast-math` and
  the rest of the command-line flags.
- [Bundle format](bundle-format.md) - what a precompiled `.ydsb` contains and
  how it is recompiled for the host.
