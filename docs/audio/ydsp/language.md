# YDSP - A Realtime JIT-Compiled Audio DSP Language

YDSP is a small programming language for audio signal processing, embedded in
the `yup_dsp_jit` module. A YDSP program is compiled ahead of the audio
callback into machine code that runs under hard-realtime constraints: the
generated code performs **zero heap allocation, takes no locks and can never
block or throw**. Two backends are provided: an [AsmJit](https://asmjit.com)
backend that emits native x86-64/AArch64 code on desktop targets, and a
WebAssembly backend (used on `YUP_WASM`/emscripten targets) that emits a
portable wasm module instantiated and run by the browser's native
`WebAssembly` engine.

<p align="center">
  <img class="rounded" src="../../_static/images/yup_dsp_jit.jpg" alt="A synthesizer written in YDSP, in the graphics example" width="640">
</p>

YDSP borrows two ideas:

- From **Faust**: a block-diagram *composition algebra* (`:` sequential,
  `,` parallel, `<:` split, `:>` merge, `~` recursion, `_` passthrough), a
  `process = ...;` entry definition, one-sample delay primitives (`mem`,
  `'`, `@`) and UI-style parameter annotations.
- From **Cmajor**: a readable `processor` surface with typed endpoints
  (`input stream`, `output stream`, `input event`, `output event`, `input parameter`, `output parameter`),
  `state` history variables, `graph`/`node`/`connection` declarative wiring, and the
  deterministic-realtime ethos (no pointers, no dynamic allocation, no
  recursion, statically bounded loops).

Endpoints use `input parameter` and `output parameter` in processors and graphs.
The old `input value` and `output value` spellings are rejected with migration
diagnostics, with no aliases. `value` is an ordinary identifier. Input defaults,
annotations, smoothing, automation, graph forwarding, and host parameter APIs
are unchanged. Output parameters retain meter behavior. Regenerate bundles
after migrating their source.

## 1. Program structure

A YDSP program is a list of statements:

```ebnf
program        = { import_statement | declare_statement | constant_declaration | enum_declaration
                 | function_declaration | event_declaration | processor_definition | graph_definition } ;
event_declaration = "event" identifier "{" event_field [ event_field [ event_field ] ] "}" ;
event_field = ( "float" | "float32" | "int" | "int32" | "bool" ) identifier ";" ;
import_statement = "import" identifier { "." identifier } [ "as" identifier ] ";" ;
constant_declaration = "let" identifier "=" expression ";" ;
enum_declaration = "enum" identifier "{" enum_member { "," enum_member } [ "," ] "}" ;
enum_member = identifier [ "=" [ "-" ] integer ] ;
function_declaration = "func" identifier [ "<" identifier ">" ] "(" [ param_list ] ")" [ ":" result_type ]
    "{" { statement } "}" ;
result_type = type | vector_type | "(" type "," type { "," type } ")" ;
```

A valid program contains exactly one `graph` definition (the entry point) and
any number of `processor` definitions it references. Metadata is optional. A
file that declares only top-level `func`s is a **library**: it has no graph of
its own and is pulled into other programs with `import` (see [1.3](#13-imports)).

#### Function overloads

Top-level, imported and processor-local functions can share a name when
their parameter types or argument counts differ. For example, a library can
offer a default gain and an explicit gain:

```ydsp
func amplify (x: float, gain: float): float { return x * gain; }
func amplify (x: float): float { return amplify (x, 2.0); }
func amplify (x: int): int { return x * 2; }
```

`amplify (3)` selects the integer version, `amplify (3.0)` selects the
single-argument float version, and `amplify (x, 0.25)` supplies a gain.
YDSP resolves the call at compile time and inlines the selected body.
Parameter names and return types do not distinguish overloads.

Exact matches take priority, followed by widening within a numeric kind,
integer-to-float conversion, then literal adaptation. A candidate must be
at least as good for every argument and better for at least one than each
alternative. If the choice is ambiguous, cast the argument explicitly.
A local function name hides the entire top-level set of that name. One
overload can call another, but direct and indirect recursion are errors.

#### Results and hidden state

A function with a declared result type must return a value on every path, even
if it is never called, and a bare `return;` is an error. Integers convert to a
declared float type and narrower types widen, but a float needs a cast to become
an integer. Without a declared type the result is always a `float`, so
`f() / 2` is not an integer division even when `f` returns an integer. `return`
is only allowed inside a function.

Only the `return` that is taken runs its calls and state updates. `@` and
`smooth` advance on that path alone, while `'` and `mem` record every sample
(see [2.9](#29-delay-and-smoothing-primitives)).

A function that uses `mem`, `'`, `@` or `smooth`, directly or through another
function, can only be called from the per-sample body, outside loops: not from
an event handler, `init` or `process block`. One that loops over `blockSize`
cannot be called from an event handler.

Calls are inlined, up to 65536 instructions in each `process`, `init` or handler
body. Functions that each call the next one twice double the code at every
level.

#### Generic floating-point helpers

Declare one type parameter after the function name to share a helper
between `float32` and `float64`. Use it for arguments, local variables,
casts and results, including tuple components:

```ydsp
func splitPair<T> (left: T, right: T): (T, T) {
    T half = T (0.5);
    return ((left + right) * half, (left - right) * half);
}
```

Call `splitPair (left, right)` without a type argument. At least one parameter
must use `T`, and all arguments for `T` must have the same floating-point
type. Cast integers or mixed precisions explicitly. The compiler checks
both concrete overloads even if only one is called. An ordinary function
with either signature is a duplicate. There is no runtime dispatch.

#### Read-only array views

Use `[]` after a primitive parameter type to read a fixed `state` array
without copying its elements. The same helper accepts different lengths:

```ydsp
func sum (samples: float[]): float {
    float total = 0.0;
    for i in 0..size (samples) { total += samples[i]; }
    return total;
}

processor Tables {
    output stream out;
    state float a[] = { 1.0, 2.0 }, b[4];
    process { out = sum (a) + sum (b); }
}
```

Each call binds the array and its length at compile time, both in the JIT
and in generated C11. `size (samples)` is a constant for that call.
An out-of-range runtime index reads as zero. A view can be forwarded to
another helper but cannot be written, stored or returned. Pass a primitive
`state` array or another view with the exact element type, not a stream or
struct field. `float` and `float[]` are distinct overloads.

Use `slice (array, offset, length)` to pass just part of an array or view
without copying it. For example, `sum (slice (b, 1, 2))` reads `b[1]` and
`b[2]`. Inside `sum`, `samples[0]` is `b[1]` and `size (samples)` is `2`.
You can also use `size (slice (b, 1, 2))` directly. The zero-based offset
and positive length must be compile-time integers. The slice must fit
entirely within its source, even when that source is itself a slice.

#### Multiple function results

Return a tuple when several outputs share a calculation or a state update.
Declare each result type and bind all the results with one `let`:

```ydsp
func midSide (left: float, right: float): (float, float) {
    return ((left + right) * 0.5, (left - right) * 0.5);
}

processor Encode {
    input stream left, right;
    output stream mid, side;
    process {
        let (m, s) = midSide (left, right);
        mid = m;
        side = s;
    }
}
```

The call runs once. Return expressions run left to right, and each result
is captured before the next expression runs. Every path must return the
declared number of values. Results may have different scalar types, including
a processor's type parameter. The bindings are immutable.

Tuples are limited to function results and immediate destructuring. They
cannot be stored in state, passed as a single argument or used as a scalar.

### 1.0 Program constants

A program-scope `let` declares a **compile-time constant**. It is const-folded
before name resolution. Use it in expressions, `for` bounds and `state` array
sizes. Integer constants can also size graph stream buses and node arrays.
A node's voice count `Processor[N]`, an oversampling factor `* N` and a
connection's inline delay `[N]` still require an integer literal.

```ydsp
let harmonics = 32;
let twoPi     = 2.0 * pi;

processor P {
    state float amp[harmonics];
    process { for i in 0..harmonics { /* ... */ } }
}
```

The initializer must fold at compile time: literals, the numeric builtin
constants (`pi`, `e`), unary `- ~ !`, the arithmetic operators
`+ - * / %`, comparisons, logical `&& ||` and bitwise/shift operators, over
previously declared or imported constants. `sampleRate` and `blockSize` are
runtime values and are rejected.

An integer-valued constant stays an integer (so it can size an array); anything
else becomes a `float32`. Constants cost nothing at runtime: no IR is emitted
for them. Redeclaring a constant's name as an endpoint, state, local, loop
variable, function, node or event parameter is an error in the file that
declares it. Other files can reuse the name.

Imported constants are namespaced like imported processors - `import x as fx;`
exposes `fx.someConstant`.

#### Scoped integer enums

Use an `enum` to name the integer values of a mode or selector:

```ydsp
enum Mode { mute, bypass, invert, boost = 8 }

processor Switch {
    input stream x;
    output stream y;
    input parameter int mode = Mode.bypass;
    process {
        match (mode) {
            Mode.bypass => { y = x; },
            Mode.invert => { y = -x; },
            Mode.boost  => { y = x * 2.0; },
            _           => { y = 0.0; }
        }
    }
}
```

Members start at zero and increment from the preceding value. Explicit
values must be signed `int32` literals. Names and values must be unique
within each enum. Use `Mode.invert` locally or `fx.Mode.invert` after
`import Effects as fx;`.

Members are compile-time integer constants, not a new storage type.
Use `int` for parameters and state. Other integer values are still legal,
so include a fallback when an unknown mode needs defined behavior.

### 1.1 Metadata

```ydsp
declare name        "MyPatch";
declare author      "Jane Doe";
declare description "A saturating delay";
```

Allowed keys: `name`, `author`, `version`, `license`, `description`. Metadata
is surfaced through `YdspDiagnostics`/the compiler result and is otherwise
ignored by code generation.

### 1.2 Comments and literals

- Comments: `// line` and `/* block */`.
- Integer literals: `0`, `42`, `-7`, `0xff`, `0b1010`; underscores separate digits, as in `1_000`.
- Float literals: `1.0`, `0.5`, `1e-3`, `2.5e+2`.
- Boolean literals: `true`, `false`.
- Strings: `"..."` (metadata and annotations only).

Integer literals preserve their exact signed 64-bit value, including
`-9223372036854775808`. Uncontextualized literals outside the `int32` range
have type `int64`. Out-of-range literals are compile errors. Array sizes,
channel counts, voice counts, rate factors and connection delays are checked
before narrowing to their 32-bit representation; their individual semantic
limits still apply.

Explicit nonfinite constants (`inf`, `nan`, or overflowing floating literals
such as `1e9999`) are compile errors.

Identifiers are `[A-Za-z_][A-Za-z0-9_]*`. The identifiers `in` and `out` are
reserved and may only be used as stream names in endpoint declarations.

### 1.3 Imports

A program may pull processor definitions from other `.ydsp` files:

```ydsp
import fx.Delay as fx;
```

- `import` is a top-level statement, legal anywhere among the other top-level
  statements. The dotted path `X.Y.Z` maps to the file `X/Y/Z.ydsp`; the
  optional `as alias` namespaces the imported names (without an alias, the
  last path segment is used, so `import fx.Delay` exposes `Delay.*`).
  Imported processors are then referenced as `alias.ProcessorName` in `node`
  declarations, e.g. `node dly = fx.Delay;`.
- An imported file is lexed, parsed and recursively import-resolved; its
  `constant`, `func`, `processor` and `graph` definitions are merged into the
  program under the namespace prefix, so an imported graph is used as
  `node bus = fx.MasterBus;` (see [3.3](#33-subgraphs)) and an imported
  library function as `fx.helper (x)` inside any processor body. An imported
  graph is always a subgraph: any `[[ main ]]` it carries applies to its own
  file, never to the importing program.
- `std.` is reserved for [standard modules](stdlib.md). These imports
  use the sources embedded in the compiler, not files or editor overrides.
  Unknown standard modules are errors. Bundles load their captured sources.
- Other paths resolve relative to the importing file: nested imports inside an
  imported file resolve against that file's folder, and the top-level
  program's imports resolve against the `importBasePath` argument of
  `YdspCompiler::compile()` (falling back to the process's current working
  directory when it is empty - see [6](#6-public-api-c)). Circular imports are
  an error, as is importing two different files that would share a namespace
  (use `as` to disambiguate); importing the same file twice is fine. The same
  file may also be pulled in by several importers (a diamond): each importer
  gets its own merged copy under its own namespace, so two files importing the
  same library under different aliases both work.

## 2. Processors (kernels)

A `processor` is a reusable signal-processing kernel. It declares typed
endpoints, persistent `state`, and a `process` body that runs either **per
sample** or **per block**.

```ydsp
processor Saturator {
    input  stream in;
    input  stream side;                      // sidechain input
    output stream out;

    input  parameter float drive = 0.5 [[ name: "Drive", min: 0, max: 2 ]];
    output parameter float level;                // meter, written by the kernel

    state  float z;                          // scalar history
    state  float buf[256];                   // history array (e.g. delay memory)
    state  int   wp;                         // integer state

    process {                                // per-sample body
        out = tanh (in * drive) * (1 + 0.5 * side);
        z   = 0.999 * z + in;
        level = abs (z);
    }
}
```

#### Compile-time processor parameters

Use a processor constant for a fixed delay, state array size or loop bound.
Use an `input parameter` for a value the host can change while audio runs.

```ydsp
let Long = 64;
processor Echo (N: int = 4) {
    input stream in;
    output stream out;
    input parameter float gain = 1.0;
    process { out = (in @ N) * gain; }
}
graph Pair {
    input stream x;
    output stream early, late;
    node a = Echo;
    node b = Echo (N = Long, gain = 0.5);
    connection { x -> a.in; x -> b.in; a.out -> early; b.out -> late; }
}
```

`a` delays by four samples and `b` by 64. Only `gain` is automatable.
Each `int` or `int32` constant requires a non-negative integer literal default.
Named overrides on nodes and inline processors accept a non-negative int32
literal or an integer program constant. For arithmetic, define a `let` first.
Names must not conflict with program constants, built-ins or local declarations.
Array and delay limits still apply.

Add one `type` parameter to reuse the same processor at different precisions:

```ydsp
processor Gain (Sample: type = float32) {
    input stream Sample in;
    output stream Sample out;
    input parameter Sample gain = 0.5;
    process { out = in * gain; }
}
graph Wide {
    input stream float64 x;
    output stream float64 y;
    node g = Gain (Sample = float64);
    connection { x -> g.in; g.out -> y; }
}
```

The default and override must name a primitive type (`float32`, `float64`,
`int32`, `int64` or `bool`). `float` and `int` mean their 32-bit forms.
You can mix a type with integer parameters, for example
`Filter (Sample: type = float, Taps: int = 16)`. Use `Sample` for endpoints,
state, struct fields, locals and helper signatures, or `Sample (x)` for a
numeric cast. The compiler resolves the type before selecting overloads.
The usual rules for the chosen type still apply, including stream matching.

Equal settings reuse one processor definition, not its state. The compiler
allows up to 64 additional specializations across the program beyond the
first configuration of each processor.

### 2.1 Endpoints

| Kind | Syntax | Semantics |
|------|--------|-----------|
| Audio input | `input stream name;` | A block of `blockSize` samples. Element type is `float32` by default (declared with a type keyword for `float64`/`int32`/`int64` streams). |
| Audio output | `output stream name;` | Written by the kernel. |
| Sidechain | an extra `input stream` | Just another input stream. |
| Parameter (read) | `input parameter float name = default;` | Host-automatable value, **sampled once per block**. Element type from the type keyword (`float32` default; `float64`/`int32`/`int64` supported). |
| Meter (write) | `output parameter float name;` | Written by the kernel, read by the host. |
| Event input | `input event <name>;` | A named event input channel (processor and graph scope). A processor may declare several, each carrying built-in or custom shapes; a handler selects the shape it processes (see [2.11](#211-events)). A graph's own `input event` reaches a node only through an explicit `connection { }` entry, exactly like a stream. |

Endpoint annotations `[[ key: value, ... ]]` carry UI metadata (`name`,
`min`, `max`, `step`, `unit`, `style`, `mid`, `bipolar`) and are exposed
through the public API. The closing `]]` cannot contain a space.

`[[ init: <value> ]]` is accepted as an alias for the endpoint's default value,
so an annotation block pastes in unchanged. An explicit `= <value>` always
wins; the annotation only applies when there is none:

```ydsp
input parameter float rate [[ name: "Rate", min: 0.5, max: 12.0, init: 4 ]];
```

`[[ smoothing: <seconds> ]]` de-zippers a `float32` parameter: the per-sample
body reads a one-pole ramp towards the parameter instead of the stepped value
the host writes. It is pure sugar for a `smooth()` local (see
[2.9](#29-delay-and-smoothing-primitives)) and is legal only on an `input parameter
float` of a processor with a per-sample `process { }` body:

```ydsp
input parameter float cutoff = 1500.0 [[ name: "Cutoff", min: 60.0, max: 12000.0, smoothing: 0.02 ]];
```

`[[ values: { "a", "b", ... } ]]` marks a parameter as **discrete**: the list's
labels are exposed through the public API (`YdspParameterInfo::discreteValues`)
and sit evenly spaced over `[min, max]`, so a UI snaps the control to those
steps and shows the matching label instead of the raw number. It is legal on any
`input parameter` parameter - of a processor or of a graph - and needs at least two
labels:

```ydsp
input parameter float wave = 0.0 [[ name: "Waveform", min: 0.0, max: 3.0,
                               values: { "Saw", "Square", "Triangle", "Pulse" } ]];
```

Unlike `[[ smoothing ]]`, it carries no codegen - it is host-facing metadata, like
the `name`/`min`/`max` a graph endpoint already publishes - so graph scope is
allowed, and is where a selector that drives *several* nodes has to declare it. A
graph parameter aliased onto node parameters replaces them in the host's
enumeration (see [3.1](#31-graph-declarations)), so labels on the node's own
parameter would never be read; one vowel control moving three formant filters has
to name its five vowels on the graph endpoint.

`[[ mid: <value> ]]` names the value that should sit at the middle of a host
slider's travel, so a UI can derive a logarithmic skew for the control
(`YdspParameterInfo::midValue`, absent unless annotated). Combined with
`[[ min: ... ]]` / `[[ max: ... ]]` it lets a frequency knob spend half its
travel below the midpoint and the rest above it:

```ydsp
input parameter float cutoff = 700.0 [[ name: "Cutoff", min: 30.0, max: 12000.0, mid: 632.46 ]];
```

`[[ bipolar: true ]]` (default `false`) marks a parameter whose range is centered
on zero, e.g. a pan or pitch-offset control (`YdspParameterInfo::bipolar`). Like
`mid`, it carries no codegen - it is host-facing metadata.


At **graph scope** event inputs are named channels too, declared as
`input event <name>;`. They carry no state and produce no IR; the runtime
dispatches each one's `MidiBuffer` only to the nodes it is explicitly
connected to (`<name> -> node.event;` in a `connection { }` block - see
[2.11](#211-events) and the request-based `process()` API in
[6](#6-public-api-c)).

### 2.2 State (history)

`state` variables persist across blocks. They may be scalars (`float`, `int`),
[fixed float vectors](#fixed-float-vectors) (`float<2>`)
or arrays of compile-time constant size (`float buf[256]`, or `float buf[N]`
for a program or processor constant `N`). State memory is
allocated once in `YdspAudioGraph::prepare()` and lives for the lifetime of the
graph, and is zeroed by `prepare()` and `reset()`.

One statement may declare several states of the same type by separating the
declarators with commas: `state float x, y, z;`. Each declarator keeps its own
array size and optional initializer (`state float freq = 440.0, table[4] = {
1.0, 0.5, 0.25 }, amp;`), so the list is exactly equivalent to one `state`
statement per declarator. An annotation block applies to the declarator it
trails: `state int active [[ role: voiceActivity ]], released;` marks only
`active`.

To retain an effect's history across compatible edits, mark the data and its
cursor together:

```ydsp
state float delayLine[4096] [[ role: persistent ]];
state int writeIndex [[ role: persistent ]];
```

Prepare the replacement off the audio thread, then call
`replacement.transferPersistentStateFrom(previous)` between blocks on
`YdspAudioGraph` or `YdspProcessor`. Both graphs must be quiescent. The call
checks the sample rate, latency and complete set of qualified node/field names,
types and array lengths before copying. Reordering is fine. A mismatch or
empty set returns `false` and leaves the replacement untouched. Rename a
field when its meaning changes. Normal `reset()` still clears the history.

Use primitive scalars and fixed arrays in single-voice, base-rate nodes.
The graph limit is 256 fields, 256 UTF-8 bytes per qualified name and
64 KiB total. The transfer allocates nothing and copies neither hidden delay
storage nor voice allocation, parameter values, samples or pending events.
Generated C11 patches use the same contract. Session saves remain parameter-only.

A `state` declaration may carry an initializer:

```ydsp
state float feedback = 0.5;                 // scalar
state float table[4]  = { 1.0, 0.5, 0.25 }; // fewer values than N: the rest stay zero
```

An array size may instead be omitted: `state float wavetable[] = { ... }` sizes
the array from the number of values in the `{ ... }` list, so a table never has
to keep a hand-written `N` in step with its contents:

```ydsp
state float wavetable[] = { 0.0, 0.707, 1.0, 0.707, 0.0 };
process {
    for i in 0..size (wavetable) { /* ... */ }
}
```

`size (name)` is a compile-time pseudo function that resolves to an array's
element count - the size written explicitly or inferred from the list - and is
substituted for that constant before code generation, so it may appear anywhere
a constant integer can (a `for` bound, an index, an arithmetic expression). It
takes any expression that names an array:
`size (buf)` / `size (combs)` for a `state` array (an array of struct
instances yields its instance count), and `size (comb.buf)` /
`size (combs[i].buf)` for a struct array field. A `[]` array must carry a
**non-empty** `{ ... }` list: `state float a[];`, `state float a[] = {}` or a
scalar initializer are errors, and arrays of struct instances always state
their size explicitly. In a block-mode processor the streams are arrays of
`blockSize` samples, so `size (in)` / `size (out)` resolve to the (runtime)
block size, exactly like writing `blockSize`.

Initializers are lowered into the processor's `init` kernel (synthesizing one if
the processor has no explicit `init { }` block) and therefore run once per voice
slice before audio, and again on `reset()`. They are prepended, so an explicit
`init { }` body observes the initialized values. Supplying more values than the
array holds is an error, and struct-typed state cannot be initialized this way.
Audio streams are unavailable during `init`, including indexed reads and writes
in block-mode processors and calls to helpers that access streams.

#### Struct state

A processor may declare `struct` types and use them as state, which is how a
patch groups the per-instance state of a repeated algorithm (a voice, a comb
filter, a biquad section) without four parallel arrays:

```ydsp
processor CombBank {
    struct Comb {
        float buf[1024];
        int   writePos;
        float feedback;
    }

    state Comb combs[4];      // an array of instances
    state Comb single;        // a single instance

    process {
        for i in 0..4 {
            let delayed = combs[i].buf[combs[i].writePos];
            combs[i].buf[combs[i].writePos] = in + delayed * combs[i].feedback;
        }
    }
}
```

For persistent struct state, the IR
builder flattens each field into the scalar or array segment (a scalar field of
a scalar instance becomes a scalar slot; every other combination becomes an
array region of `fields * instances` elements). Access forms are
`instance.field`, `instances[i].field`, `instance.arrayField[j]` and
`instances[i].arrayField[j]`. Struct-typed state cannot carry an initializer list.

Because each field is laid out separately, an array field is *not* interleaved
per instance - `instances[i].buf[j]` addresses `base + i * fieldSize + j`. Four
parallel `state float` arrays remain the better choice when a loop needs to walk
one field of every instance with unit stride.

#### Struct values

A processor-local struct with one or more scalar or value-struct fields can be a local
variable, a by-value argument or the result of a function in that processor:

```ydsp
processor Mix {
    input stream in;
    output stream out;
    struct Pair { float x; float y; }
    func make (x: float): Pair { return Pair (x, 0.5); }
    func sum (p: Pair): float {
        p.x = p.x + p.y;
        return p.x;
    }
    process {
        Pair p = make (in);
        let original = p;
        p.y = 1.0;
        out = sum (p) - original.x; // sum changes only its copy
    }
}
```

`Pair p;` zeros every field. `Pair (x, y)` takes one argument per field in
declaration order. Assignment copies all fields before replacing any of them.
`let` makes every field immutable. A state instance or an indexed element
such as `voices[i]` can also be copied into a local or passed by value.
Struct types match by name, not by layout, including in overload resolution.
Every path must return the declared struct type. You can pass the result
directly to another function (`sum (make (in))`) or read a field (`make (in).x`).
The compiler lowers copies and returns to scalar values in both JIT and C11
output. Array fields remain state-only. Structs cannot be endpoints or tuple
components.

Nest structs to group related values without flattening helper signatures:

```ydsp
struct Position { int index; }
struct Window { Position head; int offset; }
func windowAt (i: int): Window { return Window (Position (i), 0); }
func advance (w: Window): Position {
    w.head.index = w.head.index + 1;
    return w.head;
}
```

`advance (windowAt (3)).index` is `4`. You can also read `windowAt (3).head.index`
or replace an entire nested field (`w.head = Position (0)`) on a mutable copy.
Each nested argument must have the declared struct type. Nested structs are
by-value only, not persistent state. They must be nonrecursive, contain no
arrays and expand to at most 16 struct levels and 256 scalar fields.

### 2.3 Process bodies

**Per-sample** (`process { ... }`): the body is run once per input sample,
inside an implicit loop over the block. Stream endpoints are scalars: `in`
and `out` name a single sample. Reading a scalar `state` variable loads its
previous value; assigning it persists the new value for the next sample. Local
variables are re-initialized every sample. Reading an output returns the last
value written to it on this sample. Before the first write it returns whatever
the buffer holds, which can be the input when the host shares buffers.

**Per-block** (`process block { ... }`): the body is run once per block.
Stream endpoints are arrays: `in[i]`/`out[i]` index samples (`i` in
`0..blockSize`). State reads/writes are ordinary memory accesses (the
optimizer may hoist or reg-promote them). This mode is required for block-wise
algorithms (delay-line index updates, meters, FFT-style processing).

State arrays, struct-array instances and array fields, and indexed streams
check runtime indices. Out-of-range reads return zero and writes are discarded.
Bounds checks use an unsigned comparison to reject negative and oversized indices
together. Reads from nonempty fixed state arrays select a valid fallback index
before loading, then return zero for invalid indices without a bounds branch.
Unconditional parameter-derived delay clamps can still be evaluated
once per kernel call when later accesses require guards.
Each struct dimension is checked separately before flattening, so indexing past
one instance's field cannot access the next instance. Constant invalid indices
are compilation errors. Stream bounds use the current kernel block length,
including partial blocks. Checks are omitted for proven in-range constants and
simple bounded loop indices, including nonnegative loops ending at
`blockSize - N` for nonnegative `N`; other checked accesses can keep a loop scalar.
The optimizer also removes checks when a scalar `int32` range proves the entire
index range fits the allocation, for example `index & 7` or
`clamp (index, 0, 7)` for an eight-element array. Proofs can flow through integer
min/max, selects, copies and nonoverflowing addition, subtraction and multiplication
(for example `(index & 3) * 4 + 3` in a 16-element array). A condition in `?:`
or `if` can prove an index as well. A `select` condition cannot, since both
arguments are computed, and no condition can around an access inside `'` or
`mem`, which runs at the end of the sample. Those accesses are checked, and an
out-of-range one reads `0`. Mutable values
with multiple definitions generally remain unknown. Sample processors also
recognize persistent counters updated by `wp = wp + 1; if (wp >= N) { wp = 0; }`
when initialization and every other write, including event handlers, preserve
`0..N-1`. This removes checks on ring accesses and on proven wrapped delay taps.
Bounded nonnegative float-to-int conversions used by these proofs map any NaN
reaching the conversion to zero. Unsupported updates and processors with local
functions retain their checks.
Declared state layouts that exceed the compiler's address range are rejected.

A processor has exactly one `process` body, in exactly one mode.

### 2.4 Local stack variables

```ydsp
process {
    let t = in * drive;          // immutable local
    float smoothed = 0.9 * t;    // mutable local
    int   i = 0;                 // typed local
    ...
}
```

Locals are stack slots (AsmJit virtual registers), never heap. `let` bindings
are immutable; typed locals are mutable. Typing is **strict**: implicit
conversions are not allowed - only the *contextual literal adaptation* rule
(an integer literal may take any integer type, a float literal any float
type) and explicit casts (`int32(x)`, `int64(x)`, `float32(x)`, `float64(x)`;
`int(x)`/`float(x)` are aliases of the 32-bit casts).

#### Fixed float vectors

Use `float<N>` (or `float32<N>`) for a group of 2 to 16 float32
values. The width is an integer literal, independent of the machine's SIMD
width. The compiler lowers each lane to scalar operations with no runtime
allocation.

```ydsp
process {
    let stereo = float<2>(left, right);
    float<2> mix = stereo * float<2>(0.5);
    mix[1] = -mix[1];
    side = mix[0] + mix[1];
}
```

Supply one scalar per lane or a single scalar, evaluated once and repeated.
`float<2> v;` initializes both lanes to zero. Unary `-` and the binary
operators `+`, `-`, `*`, `/` act lane by lane. Both operands must have the
same width; use the single-argument constructor to scale by a scalar.

`dot (a, b)` returns a scalar `float32` for two vectors of the same width.
For example, `dot (stereo, float<2>(0.5, -0.5))` computes the side signal.
Both operands are evaluated once, left to right. In strict math, the sum
starts with `a[0] * b[0]` and adds each remaining product in lane order.

Index a vector expression with a zero-based integer literal or a substituted
integer constant. Out-of-range and runtime indices are errors. Assignment
copies all lanes before overwriting any of them. A `let` binding freezes
every lane.

Functions can take and return vectors by value. Widths must match exactly
and distinguish overloads, so `float<2>` and `float<3>` can have separate
implementations. Changing a parameter never changes the caller's lanes.

```ydsp
func midSide (v: float<2>): float<2> {
    return float<2>(v[0] + v[1], v[0] - v[1]) * float<2>(0.5);
}
```

Use `let pair = midSide (stereo);` to keep both lanes, or index the result
directly with `midSide (stereo)[1]`. Use individual lanes for endpoints
and tuple components.

Vector state persists across blocks, with one scalar state slot per lane.
`prepare()` and `reset()` zero every lane and then apply any initializer.
Use a matching vector expression for an initializer, not an array list.

```ydsp
state float<2> history;
state float<2> decay = float<2>(0.9, 0.8);
process {
    history = history * decay + midSide (float<2>(left, right));
    history[1] *= 0.5;
    side = history[1];
}
```

Arrays of vectors are not supported. For runtime indexing, use a scalar array.

### 2.5 Statements

```ebnf
statement = assignment | ["static"] if_statement | match_statement | ["static"] for_statement
          | local_declaration | block | transform ;
transform = ("fft" | "ifft") "(" identifier "," identifier ")" ";" ;
```

- `target = expression ;` where target is a local, a `state` variable
  (`z = ...`, `buf[i] = ...`), a stream output (`out = ...`, `out[i] = ...`)
  or an endpoint value (see below).
- `if (condition) statement [else statement]`.
- `static if (constant) statement [else statement]` selects a branch at compile time.
- `match (expression) { pattern => { statements }, _ => { statements } }`.
- `for ident in start .. end statement` - see [2.6](#26-loops).
- `static for ident in 0 .. N statement` expands the body at compile time.
- Local declarations: `let ident = expr;` or `type ident [= expr];`.
  The type may also be a [scalar-field struct](#struct-values).
- `{ statement* }` blocks introduce a scope.

**Parameter writing**: an `output parameter` endpoint may be assigned in either
mode. An `input parameter` endpoint (parameter) may be *read* in both modes but
only *written* in block mode (per-block automation, e.g. an envelope driving a
filter cutoff). Sample-mode writes to parameters are rejected.

Use `static if` to specialize a processor without a runtime branch. For example,
with a processor parameter `N` and `state float buf[N];`:

```ydsp
static if (N > 1) { out = buf[1]; }
else { out = buf[0]; }
```

Both branches must parse, but only the selected one is checked and emitted.
For `N = 1`, `buf[1]` is never checked. Conditions use the same folding rules as
[program constants](#10-program-constants) (zero is false), including processor
constants and `size` of fixed state arrays. Locals, function arguments, streams,
`sampleRate` and `blockSize` are runtime values. Use ordinary `if` for those.

Match statements evaluate an integer (`int32` or `int64`) or boolean selector
once and execute the matching arm, without fallthrough:

```ydsp
match (mode) {
    1 => { out = in; },
    2 => { out = -in; },
    _ => { out = 0.0; },
}
```

Patterns are integer literals (including negative values), integer constants
such as `Mode.bypass`, or `true`/`false`,
compatible with the selector type. Arms require braces and commas between them;
a trailing comma is allowed. Each arm introduces its own local scope, using the
same rules as `if`/`else`: sibling arms may reuse a local name, but an outer
local cannot be redeclared. Duplicate
patterns are errors. The optional `_` fallback must be last; without it, an
unmatched selector does nothing. A `true` and a `false` arm cover every value,
so a function can return from both without a `_`.
Matches lower to ordinary `if`/`else if`/`else`
branches and participate in the same optimizations. A compile-time constant
selector eliminates the other arms, leaving only the selected block. Boolean
patterns use the predicate directly (`true`) or its negation (`false`), so they
follow the same optimizer and vectorizer paths as equivalent `if` conditions.
Vectorization still depends on the operations and control flow in the arms. A block requires at least one arm and supports
up to 128 non-fallback arms. Matches can nest and can appear in process, init, event,
and function bodies. They are statements, not expressions; ranges, guards,
floating-point patterns and destructuring are not supported.

### 2.6 Loops

Loops are the only iteration construct - there is **no `while`, `do`, `break`
or `continue`**, and no recursion. A loop bound must be *statically provable*:

```ydsp
for i in 0..blockSize { out[i] = in[i] * drive; }   // block-driven bound
for j in 0..16     { sum += buf[j]; }               // constant bound
```

`0..N` iterates `i = 0, 1, ..., N-1` (upper bound exclusive). `N` must be a
non-negative integer literal, a program constant (which folds to one - see
[1.0](#10-program-constants)), `size (...)` for an array (substituted for its
element count: a compile-time constant for a `state` array, view or struct array
field, or `blockSize` for a stream in a block-mode processor - see
[2.2](#22-state-history)), or `blockSize`
(or `blockSize` plus/minus an integer literal, e.g. `blockSize - 1`). Inside an
event handler the bound must be constant. Nested loops are allowed; the product
of all loop bounds is the loop's worst-case iteration count, reported by the
optimizer (see [7](#7-realtime-safety-and-the-execution-report)).

The loop variable is scoped to the body: it is not visible after the loop, and
sibling loops may reuse the same name.

#### Compile-time loops

Use `static for` for small, fixed repetitions. For example, to sum all but
the first element of a fixed state array:

```ydsp
float sum = 0.0;
static for i in 0..size (buf) {
    static if (i > 0) { sum += buf[i]; }
}
```

The lower bound must fold to zero and the exclusive upper bound to a
non-negative integer, using the [program constant](#10-program-constants)
rules. Processor constants and outer static indices work; `blockSize` does
not. Each copy has its own scope, with the index replaced by an integer
literal before nested `static if` and `static for` statements are resolved.
No runtime loop remains. A zero-trip body must parse but is not checked.

Each loop permits at most 256 iterations. Across the program, including
specializations and nested expansions, the compiler copies at most 16,384
statement and expression nodes, counting even branches later discarded by
`static if`. Use ordinary `for` for larger loops.

#### Automatic vectorization

On the native (asmjit) backends the optimizer widens a constant-bound loop over
parallel `state` arrays - and the loop over the samples of a block, written over
`in[i]` / `out[i]` in block mode or implied by a per-sample `process` - to the
selected float32 width: four lanes for the
portable SSE2/ASIMD targets, eight lanes for AVX2, and four f32x4 lanes on the
WebAssembly backend when the module is compiled with `-msimd128` (the emscripten
default). This is the shape an oscillator bank, a modal filter bank, a partial
bank, or a per-sample gain/mix has:

```ydsp
for i in 0..16 {
    z[i] = z[i] * coeff + in;   // one packed operation per target lane group
    sum = sum + z[i];           // one packed add, folded once after the loop
}
```

This is an optimization, not a language feature: nothing in the patch selects
it, and a loop that does not qualify simply stays scalar. A loop is widened only
when **all** of the following hold:

- the trip count is a compile-time constant with a constant start, or the loop
  runs from a non-negative constant to `blockSize` or `blockSize - N` (`N` not
  negative) and the body reads or writes a stream at the loop variable. When
  the constant span is not a whole multiple of the vector width, the leading
  scalar remainder is peeled as straight-line copies before the vector loop; a
  `blockSize` loop gets a rolled scalar tail loop after the vector loop instead
  (a runtime remainder cannot be peeled). A constant-bound `state`-array bank
  whose span is shorter than one vector stays scalar;
- the body has no nested loop, and no `if` except a small one that sets a local
  on a test that varies per element (`if (x > 0.0) { y = a; } else { y = b; }`).
  An `if` that touches an output or a `state` array, or calls a transcendental
  or `fmod`, keeps the loop scalar;
- every array or stream element is reached through the loop variable itself or,
  in an array, at a constant distance from it (`z[i]`, `in[i]`, `z[i + 16]`, not
  `z[j]` or `z[wp]`). An array the loop does not write can also be read at an
  index that stays the same (`table[k]`);
- no iteration uses an array element that one less than a vector before it
  wrote: `z[i] = z[i + 1]` qualifies, `z[i + 1] = z[i]` does not;
- a loop that writes a stream reads none at an index that stays the same, and
  uses no other stream when its trip count is constant: the buffers may overlap;
- the loop variable is used for nothing else, except as `float (i)` or
  `float (i + N)` in a loop with a constant trip count (not on WebAssembly and
  iOS);
- the only value carried between iterations is a `float32` accumulation
  (`sum = sum + x` or `sum = sum - x`), one per accumulator. This includes
  subtracting a dot product, as in `sum = sum - a[i] * b[i]`, but not
  `sum = x - sum`, which changes the sign of the previous sum;
- apart from that, the body writes no scalar `state` or output parameter, uses
  no `'`, `@` or `smooth` slot, and neither emits events nor records traces. A
  stream store anywhere but through the loop variable disqualifies the loop
  (it would write the same element every iteration);
- the widened values are `float32` or `int32`, and the body applies only the
  operations below to them. A `?:` that computes something in a branch (unless
  it only shapes an output, see [2.7](#27-expressions)), or a `&&`, `||`,
  `round`, `sign`, `copysign` or integer `/` or `%` applied to a widened value
  leaves the loop scalar - but work that is *invariant* across the
  loop (a shared `exp`-derived coefficient, say) has already been hoisted into
  the loop's preheader by then, so it stays scalar and is broadcast once.
  - Both types: `+ - *`, `min`, `max`, `abs`, `clamp`, comparisons, `!`,
    conversions between the two, and `select` or `?:` on a test that varies per
    element.
  - `float32`: `/`, `sqrt`, `floor`, `ceil`, `rint`, `lerp`, `fmod`, the
    transcendentals, and `fma` except on a JIT target without packed FMA. On
    WebAssembly and iOS, `fmod` stays scalar, and so do the transcendentals
    except `sin`, `cos`, `tan`, `atan`, `atan2`, `tanh`, `exp`, `log`, `log10`
    and `pow` with `fastMath`.
  - `int32`: `& | ^ ~ << >>`.

**Accumulation order depends on `fastMath`.** With fast math, lane *j*
accumulates elements *j*, *j+W*, *j+2W* … and the lanes are then added in a
target-specific tree. In strict mode the independent terms can still be
computed together, but each term is added to or subtracted from the accumulator in
source order, including the scalar remainder.

**Why a loop stayed scalar is reported, per loop.** `YdspKernelReport` gained
`loopVectorization`, one `YdspVectorizationResult` per original loop: `widened`
with the lane count, or the exact rejection reason (`shortTripCount`,
`unsupportedWidenedOp` - an operation missing from the list above on a
widened value - `indirectAccess`, `loopCarriedValue`, `nonConstantStart`, and
so on). `YdspVectorizationReport::rejectionReasons()` deduplicates the human
text, and `YdspVectorizationResult::describe()` renders one line ("loop 1 was
not vectorized: an unsupported operation consumes a
widened value"). When `YdspCompileOptions::emitOptimizationReport` is set,
the same lines are also emitted as *info* diagnostics, the LLVM `-Rpass`
equivalent; without it, compilation stays silent and the structured report is
still available from the execution report.

The WebAssembly backend lowers the same widened IR to f32x4 when the module is
compiled with `-msimd128` (the emscripten default, which defines
`__wasm_simd128__`); without it, wasm stays scalar and a widened kernel is
rejected rather than silently miscompiled. wasm SIMD is 128-bit, so the wasm
vector width is always four lanes. It is deliberately separate from the x86 and
AArch64 host target selection. An accumulating bank loop can therefore differ in
the last bits between a desktop build and a browser build.
`YdspAudioGraph::getExecutionReport()` reports which kernels were widened and at
what lane count (see [7](#7-realtime-safety-and-the-execution-report)).

#### Automatic loop unrolling

On the native backends and the wasm SIMD backend (compiled with `-msimd128`),
a small loop whose trip count is a compile-time constant is then written out in
full, so the per-iteration bound compare and back edge disappear. This runs
*after* widening, and so unrolls at the widened trip count - `for i in 0..16`
over four lanes is four copies, not sixteen - and it declines a loop that is
nested, runtime-bound, or large enough that the copies would cost more in
instruction cache than the branches cost in issue slots. A scalar wasm build
(no `-msimd128`) stays rolled: a module is downloaded and parsed before it
runs, and the browser's own engine re-optimizes the loop regardless.

It is bit-exact by construction: the body is copied verbatim, in order,
including the loop variable's own increment, so the unrolled code is the
identical instruction sequence the loop executed. Nothing about it is visible to
a patch, and the execution report still states the worst-case iteration count
rather than 1 - `YdspKernelReport::unrolled` is what tells the two forms
apart.

With fast math, an unrolled chain of scalar or vector additions can be split
into a tree or several independent partial sums. Explicit `fma()` chains
retain their original addends in either mode.

### 2.7 Expressions

```ebnf
expression = ternary ;
ternary    = or_expr [ "?" expression ":" expression ] ;
or_expr    = and_expr { "||" and_expr } ;
and_expr   = bit_or { "&&" bit_or } ;
bit_or     = bit_xor { "|" bit_xor } ;
bit_xor    = bit_and { "^" bit_and } ;
bit_and    = equality { "&" equality } ;
equality   = relational { ("==" | "!=") relational } ;
relational = shift { ("<" | "<=" | ">" | ">=") shift } ;
shift      = delay { ("<<" | ">>") delay } ;
delay      = additive { "@" additive } ;
additive   = multiplicative { ("+" | "-") multiplicative } ;
multiplicative = unary { ("*" | "/" | "%") unary } ;
unary      = [ "-" | "!" | "~" ] postfix ;
postfix    = primary { "'" | "[" expression "]" } ;
primary    = literal | identifier | call | vector_constructor | "(" expression ")" ;
vector_type = ( "float" | "float32" ) "<" integer ">" ;
vector_constructor = vector_type "(" expression { "," expression } ")" ;
```

- Arithmetic: `+ - * / %` (float and int), unary `-`, logical `&& || !`
  (short-circuit), comparisons, ternary `cond ? a : b`.
  `&&` evaluates its right operand only when the left is true; `||` only
  when the left is false. A ternary evaluates only its selected branch.
  `select(cond,a,b)` evaluates both arguments. These rules also hold with
  `fastMath` enabled. Two ternaries inside the sample loop are exceptions and
  evaluate both branches, when these are free of side effects: one whose
  condition and branches are all fixed for the block - a coefficient chosen from
  a parameter - is computed once per block ahead of the loop, and one that only
  shapes an output with a few additions and multiplications - a clipper - lets
  the loop run on several samples at once. Short-circuit and memory-guard branches retain conditional
  evaluation. Unrelated branches may still optimize, and unconditional
  loop-invariant work can move out of the sample loop; optimization reports
  describe the remaining restrictions.
- Bitwise (int only): `& | ^ ~ << >>` and the compound forms `&= |= ^= <<= >>=`,
  at the precedence shown above - notably *tighter* than comparisons, unlike C.
  Unary `~` (bitwise not) is unrelated to the graph algebra's binary `~`
  (recursion composition, [3.2](#32-the-faust-style-algebra)): different
  grammars, different arities, no ambiguity between them.
- Calls: [user functions](#function-overloads), intrinsics (see [2.8](#28-intrinsics)) and the delay
  primitives. `size (...)` is a compile-time pseudo function, not a runtime
  call: it is replaced before code generation by the element count of the array
  it names - a `state` array, a view, a struct array field, or, in block mode, the
  runtime length of a stream (see [2.2](#22-state-history)).
- Indexing: `state` arrays and views (`buf[i]`) and, in block mode, stream arrays
  (`in[i]`). Indices are `int`. In a compound assignment such as
  `buf[next()] += x`, an index that calls a function runs once, before the
  value.
- Operands, call arguments and `emit` fields run left to right and keep the
  value they had when read, even if a later call changes that state:
  `counter + advance()` uses the old `counter`. An assignment runs its right
  side before an index on the left, so `buf[pos] += step()` reads at the old
  `pos` and writes at the one `step` leaves.
- The postfix `'` (one-sample delay) - see [2.9](#29-delay-and-smoothing-primitives).

Built-in constants:

| Name | Type | Value |
|------|------|-------|
| `sampleRate` | `float32` | sample rate in Hz |
| `samplePeriod` | `float32` | `1 / sampleRate` - seconds per sample |
| `sampleCount` | `int32` | number of slots in the [prepared sample bank](#prepared-samples) |
| `sampleFrames`, `sampleChannels` | `int32` | frames per channel and channel count of slot 0, or `0` |
| `sampleSourceRate` | `float32` | original sample rate of slot 0 in Hz, or `0.0` |
| `voiceIndex` | `int32` | zero-based slot in the current [voice bank](#voice-banks-and-voice-modes), `0` outside a bank |
| `hostTempo` | `float32` | host tempo in beats per minute, default `120.0` |
| `hostPlaying` | `bool` | host transport running, default `false` |
| `hostRecording`, `hostLooping` | `bool` | host recording and loop flags, default `false` |
| `hostLoopStart`, `hostLoopEnd` | `float64` | loop boundaries in quarter notes, both default to `0.0` |
| `hostHasLoopPoints` | `bool` | the host supplied a finite loop range with start strictly before end |
| `hostPpq` | `float64` | play position in quarter notes, default `0.0` |
| `hostBarStart` | `float64` | start of the current bar in quarter notes, default `0.0` |
| `hostBarCount` | `int64` | host count of bars since the timeline began, default `0` |
| `hostHasBarCount` | `bool` | the host supplied a bar count, including zero |
| `hostNumerator`, `hostDenominator` | `int32` | time signature, default `4/4` |
| `hostTimeInSamples` | `int64` | timeline position in host samples, default `0` |
| `hostHasPosition` | `bool` | a host position snapshot was supplied |
| `hostHasTempo`, `hostHasPpq`, `hostHasBarStart`, `hostHasTimeSignature`, `hostHasTimeInSamples` | `bool` | the corresponding field was supplied and valid, not a default |
| `blockSize` | `int32` | samples per block (the `numSamples` argument) |
| `pi`, `e` | `float32` | mathematical constants |
| `true`, `false` | `bool` | booleans |

`samplePeriod` is loop-invariant, so its division is hoisted out of the sample
loop by the optimizer and paid once per block. `blockSize` is unavailable inside
an event handler (there is no sample loop to measure) and reads `0` in a
function called from one; every other builtin is available everywhere. A stream,
parameter or state of a processor cannot take a name from this table, `e`
included; an event can. Program constants declared with `let` join this table in
the file that declares them (see [1.0](#10-program-constants)).

For example, `let beatSamples = 60.0 * sampleRate / hostTempo;` gives the
length of a quarter note at the current node's sample rate. `hostPlaying` does not
mute or reset a patch: use it to decide whether to advance a sequencer.

#### Prepared samples

On the control thread with processing stopped, append samples in order starting
at slot 0. Bind an existing slot again to replace only that recording.

```cpp
if (auto result = graph->bindSample (0, kick, 44100.0); result.failed())
    return result;
if (auto result = graph->bindSample (1, snare, 48000.0); result.failed())
    return result;
```

Each slot owns a copy of a nonempty `yup::AudioBuffer<float>` shared by all
nodes and voices. Its rate must be finite and positive as a `float`, and its
total number of values must fit `int32`. Gaps and invalid arguments fail
without replacing a binding. Bind before `prepare()` or `reset()` if `init`
needs the samples. Both operations keep the bank.

File decoding belongs to the host. Instead of constructing an `AudioBuffer`,
pass one pointer per channel to `YdspAudioGraph` or `YdspProcessor`:

```cpp
const float* channels[] { left, right };
return graph->bindSample (0, channels, frames, sourceRate);
```

Replace a slot only while processing is stopped. The graph copies all
channels before replacing the slot, so the source may be its existing
audio. A successful replacement invalidates pointers to the previous audio;
a rejected binding leaves the slot unchanged.

Each pointer must address at least `frames` contiguous floats. Binding copies
the channels in order without resampling. The host can release its buffers
when the call returns.

`readSample (slot, channel, frame)` takes zero-based `int32` indices and
returns a `float32`. Use `sampleFrames (slot)`, `sampleChannels (slot)` and
`sampleSourceRate (slot)` for that recording. Invalid slots return zero for
both metadata and audio. Invalid channels and frames also read as zero.
`bindSample (buffer, sourceRate)`, `readSample (channel, frame)` and the
unqualified metadata constants use slot 0.

Reads never allocate, interpolate or change playback position. This player
uses the first channel of the selected recording at its original speed:

```ydsp
processor Sampler {
    input parameter int slot = 0;
    output stream out;
    state float64 position = 0.0;
    process {
        out = readSample (slot, 0, int (position));
        position = position + float64 (sampleSourceRate (slot)) / float64 (sampleRate);
    }
}
```

##### Dense neural effect

`examples/graphics/data/synths/samples/Neural.ydsp` uses a prepared sample as a
weight table, not audio. It supports only a **1 → 4 → 1** mono network with
`tanh` after both dense layers. Each input sample is processed independently.

```ydsp
import samples.Neural as fx;
graph Effect {
    input stream x;
    output stream y;
    node model = fx.DenseTanh (slot = 0);
    connection { x -> model.in; model.out -> y; }
}
```

Bind one channel of exactly 13 finite floats with `bindSample`. Frames 0-3
are input weights, 4-7 hidden biases, 8-11 output weights (all in the same
hidden-unit order), and 12 the output bias. The source rate must be valid
but does not affect inference. The effect passes the input through unchanged
if the selected slot (default 0) is missing, has the wrong dimensions or
contains a nonfinite coefficient. Rebinding while stopped takes effect on
the next block without a reset.

#### Host transport

Each host block starts from a fresh snapshot, including after seeks or loops.
Tempo, transport flags, loop points and meter stay fixed until the next snapshot.
Hosts can replace the snapshot at exact sample offsets, including at a tempo
change, stop, seek or loop jump. A replacement takes effect before handlers
and audio at that sample. It starts a new sub-block, not a new callback.
There is no interpolation between snapshots. Preparation and reset use the defaults.
Invalid tempo, non-finite PPQ or bar start, and non-positive time signature
components count as missing. Missing positions stay zero even during playback.

Check `hostLooping && hostHasLoopPoints` for an enabled loop with known bounds.
The host can supply a range while looping is off, or enable looping without a
valid range. Negative starts are valid. Crossing `hostLoopEnd` does not wrap
PPQ, bar start, bar count or sample time mid-block. A jump takes effect when the host
supplies a new snapshot.

While playing, sample-mode code reads positions at the current sample, handlers
at the triggering event, and `process block` at the start of its current
sub-block (not at a user loop's index). Stopping freezes all positions at the
snapshot. No position carries over to the next callback. `hostTimeInSamples`
saturates at the `int64` limits and stays in host samples at other rates:
oversampled ticks within one host sample share its integer position. An
undersampled tick reads the position of the **last** frame in its group.
`hostPpq` advances continuously at the node's rate using the host tempo,
or 120 BPM when tempo is missing.

When both PPQ and bar start are supplied, `hostBarStart` advances at bar
boundaries using `4 * numerator / denominator` quarter notes per bar
(3.5 in 7/8). Without PPQ it holds the supplied start. `hostBarCount` adds
one per crossed boundary to the host's count, saturating at the `int64`
limits. It holds the supplied count if either PPQ or bar start is missing.
Without a host count it stays zero, even when bar boundaries are known.

To find the sample offset within the bar and within a notated beat at the current tempo:

```ydsp
if (hostHasPpq && hostHasBarStart && hostHasTempo && hostHasTimeSignature) {
    let quarters = hostPpq - hostBarStart;
    let perBeat = 4.0 / float64 (hostDenominator);
    let perQuarter = 60.0 * float64 (sampleRate) / float64 (hostTempo);
    let inBar = round (quarters * perQuarter);
    let inBeat = round ((quarters - floor (quarters / perBeat) * perBeat) * perQuarter);
    barSamples = float (inBar);
    beatSamples = float (inBeat);
}
```

In 6/8 this counts eighth notes, not dotted quarters. These offsets are
estimates if tempo changed earlier in the bar. For the absolute host timeline
use `hostTimeInSamples` when `hostHasTimeInSamples` is true.

### 2.8 Intrinsics

`abs sqrt min max fmod floor ceil rint` · `sin cos tan asin acos atan atan2`
· `sinh cosh tanh asinh acosh atanh` · `exp log log10 pow round copysign(x,y)`
· `clamp(x,lo,hi) sign(x) lerp(a,b,t) fma(a,b,c) select(cond,a,b)` ·
[`dot(a,b)`](#fixed-float-vectors) · `wrapIndex(i,n) clampIndex(i,n)` ·
`smooth(x,tau)` (stateful, see [2.9](#29-delay-and-smoothing-primitives)) ·
conversions `int(x)`/`int32(x)`, `int64(x)`, `float(x)`/`float32(x)`,
`float64(x)`.

A top-level function with the name of an intrinsic replaces it in its own file,
and a processor-local one in its processor.

`size (...)` is not a runtime intrinsic: it is resolved at compile time to the
element count of the array it names - a `state` array, a view, a struct array field, or
the runtime length of a block-mode stream - and substituted for that before
code generation (see [2.2](#22-state-history)).

`wrapIndex (i, n)` and `clampIndex (i, n)` take an `int32` or `int64` index
and return an `int32` in `[0, n)`. The length must be a positive compile-time
integer that fits in `int32`, including `size (array)` or `size (view)` but
not `blockSize`. Wrapping uses non-negative modulo, so `wrapIndex (-1, 5)`
returns `4`. Clamping picks the nearest valid index, so `clampIndex (-1, 5)`
returns `0`. Both normalize before narrowing, even for the most negative
`int64`. Use `data[wrapIndex (i, size (data))]` for a circular read.

Float intrinsics require float operands of a single width and preserve that
width (f32 lowers to `sinf`/`powf`/..., f64 to `sin`/`pow`/...).

For a finite negative base, `pow` returns a negative result for odd integer
exponents, a positive result for even ones, and NaN for fractional exponents.
This applies to runtime exponents too, even with [fast math](optimization.md#fast-math).
For dynamic exponents, `pow(x, 0)` and `pow(1, x)` return one even for NaN,
as does `pow(-1, x)` when `x` is infinite. Negative zero and negative infinity
give a negative result only for odd integer exponents.

`min`, `max`, `clamp` and `abs`/`sign` also have an integer overload: if every
non-literal argument is `int32` or `int64`, the result stays integral instead
of promoting to float (a bare int literal alone still adapts to float32, same
as everywhere else). Mixing an int and a float argument is a compile error -
cast explicitly instead. Integer `abs(INT_MIN)` and negation of `INT_MIN`
saturate to `INT_MAX` for the operand width. Integer kernel division truncates
toward zero; `INT_MIN / -1` saturates to `INT_MAX`, with remainder zero.
Division and remainder by zero return zero. These rules also apply when the
kernel optimizer folds these operations, regardless of `fastMath`.

Integer kernel addition, subtraction and multiplication saturate on overflow to
the signed minimum or maximum of the operand width, independently of `fastMath`.
Constant folding follows the same rule. Proven nonoverflowing operations retain
direct arithmetic instructions, including validated ring-counter updates.

Algorithms that require modular arithmetic, such as integer noise generators,
must preserve wraparound explicitly. An `int64` to `int32` cast keeps the low
32 bits rather than saturating. For an `int32` random state, the following
computes the intermediate without overflow and retains the original modulo-2^32
sequence:

```ydsp
rng = int32 (int64 (rng) * 1664525 + 1013904223);
```

The kernel computes this step with 32-bit instructions, so the wider
intermediate costs nothing.

Integer kernel shifts use the low five bits of the count for `int32`, or the
low six bits for `int64`, including negative counts. Left shifts discard bits
beyond the operand width; right shifts preserve the sign. Constant folding
uses the same rules as native and WebAssembly execution.

Float-to-integer conversions truncate toward zero, saturate to the destination
integer limits on overflow (including infinities), and return zero for NaN.
These rules apply to both float widths and both integer widths, including
implicit conversions and constant folding, independently of `fastMath`.

`fma(a,b,c)` computes `a * b + c` with a **single** rounding to float32,
whether `fastMath` is on or off. On targets without a fused instruction
(including WebAssembly), the fallback accounts for bits lost when the float64
sum lands exactly halfway between two float32 values. This costs more than a
plain multiply and add. `fma` rejects float64 operands.

With `YdspCompileOptions::fastMath` enabled, the compiler may also contract
`a * b + c` and `c - a * b` when the float32 multiply feeds only the addition
or subtraction, on targets with a fused instruction. WebAssembly, x86-64
without FMA and the `scalar` target, which bundles use, round the product and
the sum separately, which is faster there. Write `fma` when the single rounding
matters. Strict mode keeps separate operations separate, and float64 arithmetic
is never contracted.

Where it pays is a per-sample recurrence, in which the multiply and the add are
consecutive links of the loop-carried chain and fusing them removes one - a
one-pole `y = y * a + x * b`, or a ladder stage `z = z + g * (x - z)`.

In v1 the arithmetic intrinsics (`sqrt`, `abs`, `min`, `max`, `floor`,
`ceil`) lower to native instructions. Floating `x % y` is equivalent to
`fmod (x, y)`: the remainder has the sign of `x`, including for zero.
A scalar `float32` phasor needs no call: every backend returns `x` itself when
`abs (x) < y`, and uses an exact subtraction when
`0 < y <= x < 2*y`. Other scalar cases use `libm`. Both shortcuts are exact, in
strict and fast math. Transcendentals (`sin`, `tanh`, `pow`, ...) use
`libm` in scalar code and [SLEEF](https://sleef.org/) in widened native loops,
unless [fast math](optimization.md#fast-math) computes them inline.

#### Real FFT transforms

`fft` and `ifft` operate on whole `float32` state arrays inside `process`
or `process block`. The sample array determines the size N, a power of two
from 64 to 65536. The spectrum array must hold exactly 2N floats.

```ydsp
state float frame[1024], bins[2048];

// In process, once the frame is ready:
fft (frame, bins);
bins[0] = 0.0;       // remove DC
ifft (bins, frame);
```

`fft` writes all N bins in frequency order. Bin `k` has real part
`bins[2 * k]` and imaginary part `bins[2 * k + 1]`. The forward transform
uses a negative exponent and no scaling. `ifft` reads bins 0 through N/2,
ignores the imaginary parts of DC and Nyquist, and scales by 1/N.
Neither call modifies its input.

Each call transforms a complete frame immediately, regardless of host block
size. Choose the window, hop and overlap in your processor. Calling `fft`
unconditionally in a sample process computes a full transform **per sample**.

### 2.9 Delay and smoothing primitives

The stateful primitives, and the
[functions that use them](#results-and-hidden-state), are available in
**per-sample bodies** only (outside loops, never in an event handler). They
require **float32 operands**, and are lowered
to hidden `state` slots - one per call site, reserved by the IR builder:

- `x'` and `mem(x)`: the value `x` had one sample ago. A local declared in a
  block counts as `0` on the samples where that block did not run.
- `x @ n`: `x` delayed by `n` samples; `n` must be a non-negative integer
  literal, program constant or processor constant. `x @ 0` is `x`. Compiles to
  a ring buffer of `n + 1` state slots. A tap inside a branch advances only when
  that branch runs. Two or more taps of one input in the declarations and
  assignments that open `process` share a delay line that records every sample,
  even when one sits in `?:`, `&&` or `||` (taps in call arguments do not
  count).
- `smooth(x, tau)`: a one-pole ramp towards `x` reaching ~63% of a step in
  `tau` seconds. Compiles to one float slot (the running value) plus one int
  slot (a primed flag).

Their hidden slots do not cost memory traffic per sample: like the declared
scalar `state`, each is loaded into a register once when the kernel is entered
and written back once when it returns, so the per-sample body only touches
registers. The `@` ring's write pointer is advanced with a branchless wrap
rather than an integer modulo - on x86-64 the modulo was a helper call, once
per tap per sample.

```ydsp
processor OnePole {
    input stream in; output stream out;
    input parameter float a = 0.5;
    process { out = (1 - a) * in + a * out'; }
}
```

#### Smoothing parameters

Parameter automation is **stepped** (see [2.12](#212-sample-accurate-dispatch-and-automation)), so
a `setParameter()` or an automation event changes a value at an exact sample and
clicks. `smooth()` de-zippers it in one token:

```ydsp
process { out = in * smooth (gain, 0.02); }
```

Per sample it is one `lerp` plus a compare that snaps to the target on the first
sample where the ramp cannot advance, so the value arrives *exactly* and leaves
no denormal tail. The compare tests the step, not the remaining distance: a
float32 lerp stalls once its increment falls below half an ulp, while still
short of the target by roughly `ulp / coeff`, so any fixed epsilon would either
be unreachable (a permanent offset) or loose enough to truncate a fast ramp.
Testing the step is scale-free - while the ramp advances it advances by at least
one ulp, so it is strictly monotone, and the sample it cannot advance is the
sample it arrives. The coefficient `1 - exp (-samplePeriod / tau)` is
loop-invariant for a constant `tau`, so the optimizer hoists the `exp` out of
the sample loop and it is paid once per kernel invocation.

The primed flag makes the *first* sample snap rather than ramp: `prepare()` and
`reset()` zero all state, so without it a patch would audibly sweep from 0 on
the first block after either.

`[[ smoothing: t ]]` on an `input parameter float` (see [2.1](#21-endpoints)) is
sugar for exactly this. It prepends one synthetic local to the top of the
per-sample body and rewrites that body's references to the endpoint, so these
two patches compile to identical code:

```ydsp
input parameter float cutoff = 1500.0 [[ smoothing: 0.02 ]];
process { out = in * cutoff; }
```

```ydsp
input parameter float cutoff = 1500.0;
process {
    float cutoffSmoothed = smooth (cutoff, 0.02);
    out = in * cutoffSmoothed;
}
```

Points to watch:

- **Event handlers and `func` bodies keep reading the raw target.** That is the
  right semantics for a handler - `envCoeff = pow (0.001, 1.0 / (decay *
  sampleRate))` on `noteOn` wants the value the user dialled in, not a value
  one third of the way through a ramp - and it is a consequence of the rewrite
  being scoped to the per-sample body. A `func` that reads a smoothed parameter
  directly (rather than taking it as an argument) sees the stepped value; pass
  the smoothed local in as an argument instead. `getParameter()` likewise keeps
  returning the target.
- **The sugar hoists; the intrinsic does not.** A `smooth()` call written inside
  an `if` only ticks on the samples where that branch is taken. `[[ smoothing ]]`
  always puts its smoother at the top of the body, so it ticks every sample.
- **`tau` may be any float expression, but keep it out of the sample loop.** A
  literal, a program constant or a parameter all leave the smoother's own
  coefficient loop-invariant, so its `exp` is paid once per kernel invocation. A
  `tau` computed from `state` or from a stream is genuinely per-sample and drags
  that `exp` into the loop.
- **Smoothing a parameter does have a cost, and it is not the `lerp`.** A value
  derived only from parameters - `float k = 1 - exp (-6.283185307 * cutoff /
  sampleRate)` - is loop-invariant and hoisted out of the sample loop entirely,
  because a parameter cannot change within one kernel invocation. Smoothing
  `cutoff` makes `k` depend on the smoother's state, so the whole expression
  drops back into the loop. Smooth the *coefficient* instead - `float k = smooth
  (1 - exp (...), 0.02)` - to keep the `exp` hoisted and pay only the `lerp`,
  or gate the recompute with the `'` idiom below.
- **A `'` on a smoothed local gates the work downstream of it.** The snap makes
  a settled smoother compare bit-exactly equal to its own previous sample, so a
  per-sample coefficient can be recomputed only while the parameter is actually
  moving - and, because the snap guarantees exact arrival, the branch really
  does close rather than staying alive on a residual offset:

  ```ydsp
  state float k;
  float c = smooth (cutoff, 0.02);
  if (c != c') { k = 1.0 - exp (-6.283185307 * c / sampleRate); }
  ```

  The deferred `'` write happens at the loop tail, so `c'` still ticks on every
  sample even though it is only read inside the `if`. This trades a uniform
  per-sample cost for a data-dependent branch: the worst case (a parameter under
  continuous automation) is unchanged, only the settled case gets cheaper. Bind
  the smoother to a local first - `smooth (...)'` re-lowers its operand at flush
  time and would allocate a *second* smoother.
- **The ramp is linear in the smoothed quantity.** For a log-domain sweep, wrap
  it: `float c = exp (smooth (log (cutoff), 0.02));`. Gain should ramp in linear
  amplitude, never in dB (dB goes to -inf at silence).
- **Not every parameter should be smoothed.** Mode, enum and bool parameters
  need a hard switch or a crossfade, so the feature is opt-in per endpoint.
- **Think in slew rate before smoothing a delay-line read position.** The index
  is an integer sample count either way, so what matters is how fast smoothing
  makes it move. A short span (a chorus depth of ~880 samples ramped over 20 ms)
  slews at about one sample per sample, which is what an LFO does anyway. A long
  span (a delay time of ~88000 samples over the same 20 ms) slews ~100 samples
  per sample and scrubs audibly through the buffer - worse than the single jump
  it replaced. Click-free modulation of a long delay time needs a
  fractional-delay read, which the language does not provide yet.

### 2.10 Processor grammar

```ebnf
processor_definition = "processor" identifier
    [ "(" processor_parameter { "," processor_parameter } ")" ] [ annotations ] "{"
    { endpoint_declaration | struct_declaration | state_declaration
    | function_declaration | event_handler | process_declaration
    | init_declaration } "}" ;

processor_parameter = identifier ":" ( ("int" | "int32") "=" integer
                                      | "type" "=" type ) ;

endpoint_declaration = ("input" | "output") "stream" [ type ]
    stream_item { "," stream_item } ";"
    | "input" "parameter" type parameter_item { "," parameter_item } ";"
    | "output" "parameter" type meter_item { "," meter_item } ";"
    | ("input" | "output") "event" identifier ";" ;

stream_item    = identifier [ "[" integer "]" ] [ annotations ] ;
parameter_item = identifier [ "=" expression ] [ annotations ] ;
meter_item     = identifier [ annotations ] ;

struct_declaration = "struct" identifier "{"
    { ( type | struct_name ) identifier [ "[" integer "]" ] ";" } "}" ;

state_declaration = "state" ( type | struct_name )
    state_item { "," state_item } ";"
    | "state" vector_type vector_item { "," vector_item } ";" ;

state_item  = identifier [ "[" [ ( integer | constant_name ) ] "]" ]
    [ "=" initializer ] [ annotations ] ;
vector_item = identifier [ "=" expression ] ;

initializer = expression | "{" [ expression { "," expression } [ "," ] ] "}" ;

function_declaration = "func" identifier [ "<" identifier ">" ] "(" [ param_list ] ")" [ ":" result_type ]
    "{" { statement } "}" ;

result_type = type | vector_type | struct_name | "(" type "," type { "," type } ")" ;
tuple_return = "return" "(" expression "," expression { "," expression } ")" ";" ;
destructuring = "let" "(" identifier "," identifier { "," identifier } ")" "=" call ";" ;

param_list = parameter { "," parameter } ;
parameter = identifier ":" ( type [ "[" "]" ] | struct_name | vector_type ) ;

event_handler = "event" identifier "(" identifier ":" identifier ")"
    "{" { statement } "}" ;

process_declaration = "process" [ "block" ] "{"
    { statement } "}" ;

init_declaration = "init" "{" { statement } "}" ;
```

### 2.11 Events

YDSP supports MIDI and MPE instruments and custom events. It provides a
named `input event <name>;` per processor (several are allowed, like streams)
with one `event` handler per shape, a voice-bank suffix on node
instantiations, and voice behavior declared as node annotations. MIDI byte
decoding and voice allocation happen in the C++ runtime (`YdspAudioGraph`), not
in the language.

```ydsp
processor Voice {
    output stream out;

    input parameter float decay = 0.25;

    input event midi;

    state float freq;
    state float env;
    state float phase;
    state float bend;
    state float press;
    state float modWheel;

    event midi (e: noteOn) {
        freq = e.pitch;
        if (! e.isLegato) { env = e.velocity; }
    }

    event midi (e: noteOff)       { env = 0.0; }
    event midi (e: pitchBend)     { bend = e.bendSemitones; }
    event midi (e: pressure)      { press = e.pressure; }
    event midi (e: controlChange) { if (e.control == 1) { modWheel = e.value; } }

    process {
        phase = phase + 440.0 * pow (2.0, (freq + bend - 69.0) / 12.0) / sampleRate;
        if (phase >= 1.0) { phase = phase - 1.0; }
        out = sin (phase * 6.283185307) * env * press * modWheel;
    }
}
```

#### Shapes and payload fields

The built-in shapes are:

| Shape | Fields | Source |
|-------|--------|--------|
| `noteOn` | `.pitch`, `.velocity`, `.bendSemitones`, `.isLegato` | note start |
| `noteOff` | `.pitch`, `.velocity` | note end |
| `pitchBend` | `.bendSemitones` | per-note or channel bend |
| `pressure` | `.pressure` | channel aftertouch, poly aftertouch, MPE Z |
| `slide` | `.slide` | CC74 / MPE Y |
| `controlChange` | `.control` (`int`), `.value` | any CC |
| `programChange` | `.program` (`int`) | program change |
| `sysEx` | `.size`, `.word0` through `.word3` (all `int`) | framed MIDI 1.0 System Exclusive |
| `ump` | `.word0` through `.word3` (all `int`) | Universal MIDI Packet |

The first seven shapes also carry `.channel` (zero-based `int`). The first five
carry `.noteId` (`int`), the note's identity, not its `voiceIndex`. For MIDI
and MPE this is `MPENote::noteID`, which can repeat on a later key press.

All floats are normalized to `[0, 1]` except `.pitch` (MIDI note scale) and
`.bendSemitones` (signed semitones). `.isLegato` is a `bool`, true only for a
mono-mode legato continuation. Reading a field that does not belong to the
handler's shape is a compile error naming the legal fields.

A `noteOn` handler can read `.bendSemitones` to start a freshly triggered
voice at the bend already in effect: for a host note it is the note's total
pitch-bend at trigger time (in legacy mode the last wheel position on the
channel, in MPE mode the per-note bend), so a key pressed while the wheel is
held up starts bent instead of resetting to center. Mono legato continuations
carry the latest bend of the note that is now sounding, including changes
while another key had priority. A note `emit`ted from another
node carries `.bendSemitones == 0` unless the emitter wrote one.

Polyphonic aftertouch is *not* a separate shape: it folds into the affected
note's `pressure`, so a patch handles per-note and channel aftertouch with
one handler.

#### SysEx and Universal MIDI Packets

Use ordinary event endpoints to inspect or forward packets without allocating
notes. This relay forwards only non-commercial SysEx (manufacturer ID 125)
and passes all UMPs unchanged:

```ydsp
processor Relay {
    input event midi;
    output event bus;
    event midi (e: sysEx) {
        if (e.size > 0 && (e.word0 >> 24) == 125) {
            emit sysEx (size: e.size, word0: e.word0, word1: e.word1,
                        word2: e.word2, word3: e.word3) -> bus;
        }
    }
    event midi (e: ump) {
        emit ump (word0: e.word0, word1: e.word1, word2: e.word2, word3: e.word3) -> bus;
    }
    process {}
}
```

Supply complete `F0 ... F7` messages in the host's `eventInputs` MIDI buffers.
`size` counts **0 to 16 seven-bit data bytes**, excluding framing. Each word
holds four bytes, first byte in bits 31-24, padded with zeros on input.
`midiOut` restores framing. Missing terminators, oversized messages and
non-data bytes drop the whole message, not a truncated prefix. Reserve
`graph.getMidiOutputBufferSizeBytes()` bytes before real-time processing.

UMP uses a separate span on the same graph inputs. Words are native integers
in packet order. The top nibble of `word0` determines the length (one to
four words); unused words read as zero. No MIDI conversion or reassembly is
performed. Use shifts and masks such as `(e.word0 >> 28) & 15` for the type.

```cpp
const yup::YdspUmpEvent packets[] { { 0, 3, { 0x40903c00, 0xffff0000 } } };
yup::YdspUmpEvent storage[32];
yup::YdspUmpOutput output { storage };
request.umpEvents = packets;
request.umpOut = &output;
graph.process (request); // at least four frames
```

Use zero-based event indices in declaration order. Invalid input indices or
unsorted or out-of-block offsets reject the request. Each successful call
replaces `storage[0..output.count)` in sample order, with the output index in
`eventIndex`. Both packet types use normal event timing and queue limits.
Invalid SysEx input increments `getDroppedEventCount()`. Invalid SysEx emits
and UMP arrivals beyond the supplied output capacity increment
`getDroppedOutputEventCount()`. Omit `umpOut` to ignore UMP output.

#### Custom shapes

Declare a shape at file scope, then use it on an ordinary event connection:

```ydsp
event Pulse { float level; int step; bool gate; }

processor Trigger {
    input stream x;
    output event bus;
    process {
        if (x != 0.0) { emit Pulse (level: x, step: 7, gate: x > 0.0) -> bus; }
    }
}

processor Hold {
    input event bus;
    output stream out;
    state float held;
    event bus (e: Pulse) {
        held = 0.0;
        if (e.gate) { held = e.level * float (e.step); }
    }
    process { out = held; }
}

graph G {
    input stream x;
    output stream y;
    node t = Trigger;
    node h = Hold;
    connection { x -> t.x; t.bus -> h.bus; h.out -> y; }
}
```

A program, including imports, can declare up to four uniquely named shapes.
Names are shared across files; `midi` and the built-in shape names are reserved.
A file reached through several imports declares its shapes once.
Each payload has one to three distinct scalar fields of type `float`, `int`
(both 32-bit) or `bool`. Supply each field exactly once, in any order. Values
are not MIDI-normalized. Arrays, structs and 64-bit fields are not supported.

Custom events use the same bounded queues and sample timing as MIDI events.
They reach each voice with a matching handler without allocating a note.
They stay inside the graph: the host's MIDI output ignores them.

#### Handlers

`event midi (<param>: <shape>) { ... }` fires once per dequeued event of
`<shape>` on the processor's `midi` input. The handler shares the processor's
`state` and reads its parameters; streams, meters, `blockSize` and the delay
primitives (`'`, `@`, `mem`) are not accessible inside a handler, and loop
bounds must be compile-time constants. The functions a handler calls cannot use
streams, the delay primitives or `smooth`, or loop over `blockSize`, which is
`0` there. A shape the processor declares no
handler for costs nothing at runtime - it is never queued and forces no
sub-block split. Two handlers for the same shape on the same input, or a
handler for an undeclared input, are compile errors.

#### Emitting events

A processor generates events with `output event <name>;` and an `emit`
statement, legal in `process` (sample mode only) and in event handlers:

```ydsp
processor Arp {
    input event midi;
    output event midiOut;

    event midi (e: noteOn) { ... }

    process {
        ...
        emit noteOn (pitch: nextPitch, velocity: nextVelocity) -> midiOut;
    }
}
```

`<name>` is a channel identifier, not a shape: it need not equal a shape
name, and a single `output event` channel may carry several
different shapes over its lifetime (one `emit <shape> (...) -> <name>;` per
shape it emits). Every declared `output event` endpoint must be connected at
least once. In a `connection { }` block, a node's `output event` wires to
another node's `input event` (any name on either side, including the
polymorphic `midi` input) or to the graph's own `output event` boundary,
which the host reads back as MIDI or UMP:

```ydsp
graph G {
    input event midi;
    output stream out;

    node arp = Arp;
    node voice = Voice[8];

    connection {
        midi -> arp.midi;

        arp.midiOut -> voice.midi;
        voice.out -> out;
    }
}
```

A cycle through an event edge is always rejected, even if another edge
delays audio. An inline delay (`[N]`) is not supported on an event
connection; latency compensation instead aligns an emitted event with the
already-compensated audio its source node produces in the same block.

#### Scheduling and cancelling emits

Use `after` to snapshot a payload now and send it later. For example, a
monophonic gate can replace its pending close whenever a new note arrives:

```ydsp
event midi (e: noteOn) {
    cancel gate;
    emit controlChange (control: 64, value: 1.0) -> gate;
    emit controlChange (control: 64, value: 0.0) -> gate after 4800;
}
```

The delay is an `int32` expression in **host samples**, even on a rate-converted
node. It starts at the current sample or the handler's triggering frame.
Zero sends immediately. Delays cross any number of blocks; a deadline at the
end of a block falls on frame zero of the next. Normal latency compensation
applies after the delay. Equal deadlines on a node preserve scheduling order,
before new commands at that frame. Ties between commands follow execution order.

`cancel gate;` removes still-future sends on that output across all voices
of the node. It cannot recall events already due or in latency compensation.
`reset()` and `prepare()` discard all pending sends.

`prepare()`'s `maxOutputEventsPerBlock` bounds both the commands a node can
issue in a block (including cancellations) and its separate pending queue.
Each delayed send uses one pending slot until due or cancelled. Latency
compensation across a block boundary uses a slot per destination. A full
queue drops the incoming command or send, never an older one. Drops and
negative delays increment `getDroppedOutputEventCount()`.

#### Voice banks and voice modes

`node v = Voice[8];` runs eight independent copies of the processor
(independent per-voice state, shared parameters) and sums their outputs. A
voice may declare several float32 output streams, such as the two sides of a
stereo voice (`output stream outL, outR;`): each is summed across the voices
on its own.
`Voice[1]` (or a bare `Voice`) is a degenerate one-voice bank and still
receives MIDI. A voice bank is only legal on processors that declare event
handlers. Add a rate factor after the count, for example
`node v = Voice[8] * 2;` or `node v = Voice[8] / 4;`. Each slot keeps its own
filter history and partial frames across blocks, retriggers and steals.
`reset()` clears them and restarts every slot's clock.

Use the read-only `voiceIndex` in `init`, event handlers or `process` to give
each slot a distinct starting phase, for example `init { phase = float (voiceIndex) / 8.0; }`
in an eight-voice bank. All processors in the same banked graph see the same
index for a given voice. A single voice always sees `0`.

The index belongs to the **slot**, not the MIDI note or a SIMD lane. It stays
with that slot through retriggers, release tails and stealing. A stolen note's
`noteOff` and the replacement `noteOn` see the same index. A later press of
the same key may land in a different slot. Both `reset()` and a successful
`prepare()` forget the notes, clear state and run `init` again with the
original indices. To restart a phase on each note instead, set it in `noteOn`.

A bank may also sit on a **graph** instantiation, which replicates the whole
chain rather than one node:

```ydsp
graph VoiceChain {
    input event midi;
    output stream out;

    node osc = Osc;
    node flt = fx.Ladder * 2;
    node dly = fx.Delay;

    connection { midi -> osc.midi; osc.out -> flt.in; flt.out -> dly.in; dly.out -> out; }
}

graph Patch [[ main ]] {
    input event midi;
    output stream out;

    node v = VoiceChain[8] [[ mode: poly, stealing: oldest ]];

    connection { midi -> v.midi; v.out -> out; }
}
```

Each of the eight voices now runs the whole `VoiceChain` - its own oscillator,
filter and delay - so two simultaneous notes never share effect state. The
runtime keeps one kernel per member and N state slices; only the *unit* the
voice loop wraps around changes (voice-major over the group's members, with
intra-group delay rings strided per voice). A banked graph must declare at
least one `input event` and at least one output stream, all of them float32,
and contain at least one member that declares an event handler. Members must
use float32 streams and cannot be MIDI-only. Set rates on individual
processors, not the graph: here only the filter runs at twice the host
rate. Wires between members carry host-rate samples for that slot, so a
chain can mix `*N`, `/N` and base-rate processors. Annotations are
accepted on the banked instantiation only (`mode: mono` is still rejected on
`[N > 1]`, and a `[1]` or bare instantiation behaves exactly like a plain
subgraph - bit-identical output to writing the chain inline).

A plain subgraph can wrap several independent banks. Its event inputs must
route to banks, and each instance keeps its own note allocation and state.
If a wrapper contains just one voice pool, banking the wrapper multiplies
its capacity. For example:

```ydsp
graph Layer {
    input event midi;
    output stream out;
    node voices = VoiceChain[4];
    connection { midi -> voices.midi; voices.out -> out; }
}
```

`node pad = Layer[2];` creates **one eight-voice pool**, not two copies of
each note. A connection from `voices` back to itself inside `Layer` carries the
sum of all eight voices. Both levels must use the same stealing policy and the
product must not exceed 256. Keep shared effects outside the banked wrapper so
that the compiler can distinguish per-voice processing from processing the mix.

Because one note event is allocated once per group and then fanned out to
*every* member that subscribes to the event, two subscribing members of one
chain always handle a given note on the same voice.

Adjacent members of one chain that are pure per-sample processors (no events,
no activity flag, no `persistent` state, no rate change) are fused by the
optimizer into a single kernel, exactly as plain chains are - the fused member
still runs once per voice under the group's slot table, so per-voice state and
parameter behavior are unchanged while the intra-group junction stops being a
per-voice scratch round-trip. Fusion never crosses a group boundary.

Put a feedback delay **inside** `VoiceChain` to give each voice its own
delay buffer. Each note then feeds only its own repeats. Put the delay
**after** `voices.out` to share one buffer across the mix, including when
feeding that mix [back into the bank](#feedback).

Voice behavior is declared with node annotations:

```ydsp
node lead = Voice[8] [[ mode: poly, stealing: oldest ]];
node bass = Bass     [[ mode: mono, priority: last ]];
```

| Key | Values | Default |
|-----|--------|---------|
| `mode` | `poly`, `mono` | `poly` |
| `stealing` | `oldest`, `newest`, `none` | `oldest` |
| `priority` | `last`, `low`, `high` (mono only) | `last` |

The defaults reproduce the behavior of an unannotated node exactly.

- **`mode: poly`** - each note takes its own voice slot: a free slot
  (oldest-released first) or, when every slot is held, the slot chosen by
  `stealing`. A steal runs the stolen voice's `noteOff` before the new
  `noteOn` at the same instant, so state is never left inconsistent.
  `stealing: none` ignores the note-on instead.
- **`mode: mono`** - requires exactly one voice (a compile error otherwise)
  and keeps a fixed-capacity stack of the notes whose keys are still down (16
  entries, no allocation). `priority` selects which one sounds. When a note
  displaces another, the new `noteOn` carries `.isLegato == true` and *no*
  `noteOff` is dispatched, so the patch decides whether to retrigger its
  envelope. Releasing the sounding note falls back to whatever is still held,
  again as a legato `noteOn`.

The mono idiom is to branch the whole note-start on `.isLegato` - a fresh press
re-attacks from silence, a continuation keeps the envelope and slides the pitch:

```ydsp
event midi (e: noteOn) {
    freqTarget = noteToFreq (e.pitch);
    envTarget  = e.velocity;

    if (e.isLegato) {
        glideCoeff = 1.0 - exp (-1.0 / (glide * sampleRate));  // portamento
    } else {
        env        = 0.0;                                      // re-attack
        glideCoeff = 1.0;                                      // take the pitch at once
    }
}
```

`examples/graphics/data/synths/PulseBass.ydsp` is a complete worked example.

#### Skipping idle voices

By default every voice of a bank runs every block, whether it is sounding or
not. A processor opts out of that by nominating one `state int` scalar as its
voice-activity flag:

```ydsp
state int active [[ role: voiceActivity ]];
```

The runtime reads that scalar out of each voice's state slice at the top of
every block. `0` means "this voice will produce nothing until its next event"
and the kernel is skipped entirely - no call, no output accumulation. Non-zero
means run it.

The contract is the patch's to keep: **clearing the flag asserts that the voice
cannot revive on its own.** A sleeping voice does not run, so it cannot set its
own flag back to 1 - only an incoming event can wake it. Delay lines, high-Q
filters and release curves are the patch's own business, so test what the voice
actually *emits*, not the envelope behind it:

```ydsp
event midi (e: noteOn) { active = 1; }  // re-arm on every note

process {
    ...
    float gain = smooth (env, 0.003);   // what the output is scaled by

    active = select (gain < 0.000001, 0, 1);

    out = osc * gain;
}
```

Never test the output *sample* - an oscillator crosses zero every cycle, and the
flag is only read at block boundaries, so a zero crossing landing on the last
sample of a block would sleep a loudly sounding voice. Test the amplitude.

The rules:

- **A released voice only.** The runtime predicate is `flag == 0 && ! held`, so
  a voice whose key is still down always runs regardless of its flag. That makes
  clearing the flag too early cost some wasted CPU on a held voice rather than
  producing a stuck silent one, and the main win - most of a bank idle while a
  few notes play - lives entirely in released voices anyway. The patch therefore
  never has to reason about held state: it only answers "am I audible?".
- **Whole-kernel, per block.** The flag is read once per voice per block, and
  re-checked only after an event handler runs (so a mid-block note-on wakes the
  voice for the remainder of the block). A voice is never put back to sleep
  mid-block: it keeps rendering to the block boundary and sleeps from the next
  block.
- **Opt-in, with no runtime switch.** A processor that declares no flag never
  sleeps a voice, so every patch keeps byte-identical behavior until it opts
  in. The declaration *is* the switch.
- **The flag must be a scalar `int` with no initializer** ("starts at 0,
  therefore starts asleep" is load-bearing), and at most one per processor. An
  unknown `role:` value, a non-`int` or array-typed flag, a second flag or an
  initializer are all
  compile errors - a mis-declared flag would silently never take effect. Writing
  the flag from an `init { }` block is not rejected, but do not: `prepare()` and
  `reset()` zero the state, which is exactly the right starting point.
- **Sleeping freezes the voice's state**, so anything free-running inside it (a
  per-voice LFO, a filter driven by a still-running oscillator) resumes from
  where it left off rather than from where it would have been. That is inherent
  to skipping the kernel.

`YdspAudioGraph::getActiveVoiceCount ("nodeName")` reports how many voices of a
node will run on the next block, using the scheduler's own predicate (`held`
term included) so the count can never disagree with what actually ran. It
returns the full voice count for a processor that declares no flag, and 0 for
an unknown node name. After inlining, a banked chain leaves no node named after
the bank, so the query also accepts the group name (`getActiveVoiceCount
("v")`); a chain member carrying an activity flag drives the predicate, and a
chain whose members all lack one reports the number of held voices instead.

In a banked chain the unit of skipping is the whole voice, not the member. A
voice runs while any member is awake or held (or has a pending event, or a
block-wide automation/all-sound-off timeline); it is skipped - all members
frozen, per-voice delay rings included - only when *every* member reports its
`voiceActivity` flag asleep. That makes the effect members' flags load-bearing:
a delay or reverb that wants its voice skipped must keep its flag set until its
own tail has genuinely died (flag 0 asserts "nothing audible remains and
nothing revives me on its own", the usual contract). An effect member without a
flag never sleeps, so a chain only skips when every one of its members opts in
- fused effect members (which cannot carry a flag) therefore keep their voice
running. `getActiveVoiceCount` follows the same predicate: it reports the voice
count of the first flag-carrying chain member, or the held count when no member
carries a flag - do not assert `== 1` after one note on a chain whose members
carry no flag.

`examples/graphics/data/synths/ElectricPiano.ydsp` is the worked example: 16
voices of a 32-partial oscillator bank, with the activity test folded into the
existing per-chunk envelope loop so it costs one compare per partial every 64
samples rather than per sample.

#### MIDI, MPE and routing

Ingestion goes through `yup::MPEInstrument`, so plain MIDI and MPE share one
path and note expression is always addressed by a stable note identity rather
than by pitch. The host picks the mode; the patch is unaware of the
difference:

```cpp
graph.setLegacyMidiMode (2);      // plain MIDI (the default), ±2 semitone bend
graph.setMpeZoneLayout (layout);  // MPE
```

Under plain MIDI, channel bend, channel pressure and CC74 are broadcast to
every note on the channel. Under MPE they are resolved per member channel.

For overlapping notes on the same channel and pitch, supply `YdspNoteEvent`s
directly instead of encoding them as MIDI. Use a positive 32-bit ID per live
note on each graph input, and send expression and release with the same ID:

```cpp
using Shape = yup::YdspEventShape;
const yup::YdspNoteEvent notes[] {
    { Shape::noteOn,  0, 0, 101, 0, 60.0f, 0.8f },
    { Shape::noteOn,  0, 1, 102, 0, 60.0f, 0.6f },
    { Shape::pressure, 0, 2, 102, 0, 0, 0, 0, 0.75f },
    { Shape::noteOff, 0, 3, 102, 0, 60.0f }
};
request.noteEvents = notes;
graph.process (request); // at least four frames; note 101 remains held
```

Sort by nondecreasing host sample offset within the block. Invalid payloads,
inputs, offsets or order reject the block with `invalidArgument`. These
events bypass MIDI pedal tracking. A repeated live ID retriggers its polyphonic
slot. Stealing sends the displaced ID, channel and pitch to `noteOff`; a late
release cannot silence its replacement. MIDI and explicit IDs have separate
allocation namespaces, even on the same input.

Forward the ID on **each** emitted note and expression, for example
`emit pressure (noteId: e.noteId, pressure: e.pressure) -> bus;`. Nonzero
IDs are scoped to the emitting node and destination input. When a bank input
feeds several members, they receive the same voice's onset and release.
Remap IDs when combining sources that reuse numbers. With `noteId` omitted
or zero, emitted notes still match by source and rounded pitch, and emitted
expression still broadcasts. MIDI output cannot represent the extra identity.

A shape with no explicit routing (every host-originated shape, and any
emitted shape whose channel is left unconnected past its required connection)
keeps this structural broadcast behavior:

- **Note-scoped** (`noteOn`, `noteOff`, `pitchBend`, `pressure`, `slide`) -
  delivered to the single voice holding that note. Expression for a note with
  no allocated voice is discarded and counted in
  `YdspAudioGraph::getDroppedEventCount()`.
- **Graph-scoped** (`controlChange`, `programChange`, `sysEx`, `ump`) - broadcast to every voice of
  every event-driven node that declares a handler for the shape.

By default all voices run every block, even idle ones (fixed worst-case
cost). A processor that declares a `[[ role: voiceActivity ]]` state opts into
having its released, finished voices skipped - see
[Skipping idle voices](#skipping-idle-voices).

#### Channel-mode messages

Sustain (CC64), sostenuto (CC66), reset-all-controllers (CC121) and
all-notes-off (CC123) are honoured as ordinary note lifecycle: a note held by
a pedal simply does not receive its `noteOff` until the pedal lifts, so there
is no separate sustain state in the patch. All-sound-off (CC120) additionally
silences every event-driven node at its exact sample offset: voice state is
zeroed and the processor's `init` block re-runs, with no release tail. Every
CC - including these - is also delivered as a `controlChange` event.
CC120 clears converter history but does not restart the low-rate clock. It also
empties the delay lines between the nodes of a voice bank, at the same offset.

### 2.12 Sample-accurate dispatch and automation

Events and parameter automation land at their **exact sample offset** within
a block, not at the block boundary. The runtime splits the block into
sub-blocks at each event/automation offset and calls the *same* compiled
kernel once per sub-block with `ctx.numSamples` and the buffer pointers
advanced to that offset - no codegen or IR changes are involved, and state
persists across the sub-block calls exactly as across blocks.

A node that is **not** event-driven and has no automation in a block takes the
single-call fast path at zero added overhead. Event-driven nodes always take
the sub-block path, even a single-voice one with nothing pending: that is where
per-voice work such as [idle-voice skipping](#skipping-idle-voices) lives, and
keeping it in one place is worth one extra call per block.

A voice bank's parameters are shared by every voice, so an automation point
inside a block is applied once per voice and every voice observes the same
pre/post timeline - the value changes at the same sample in all of them.
Sleeping voices do not need to replay those steps. Even if every voice is
asleep, the bank retains the final value for the next note.

Automation offsets are in host frames. All nodes driven by a graph parameter
start with its value at the block boundary and receive the same steps.
An oversampled node applies a step at frame `k` before processing internal
sample `k * factor`, preserving resampler history and latency. This is
equivalent to splitting the host block at `k` and changing the parameter
between the two calls. Query
`supportsSampleAccurateAutomation(slot)` before scheduling: if a slot drives
any undersampled node, `process()` defaults to rejecting the entire request
with `unsupportedAutomation`, including automation at offset zero.

Set `request.allowQuantizedAutomation = true` to accept low-rate steps.
A `/ N` processor reads the latest value when each group of `N` host frames
completes. For `/ 4`, frames 3, 7, 11 and so on latch the controls, even if a
group spans callbacks. Steps at frames 1 and 3 therefore produce one update
using the value at 3. Equal-offset steps keep submission order. Frames already
rendered are never changed. This does not change converter latency or make
`supportsSampleAccurateAutomation()` true for the slot.

**Event timing at other rates.** A processor, including a voice bank or a
MIDI-only processor, can use `*N` or `/N` for `N` = 2, 4 or 8. `sampleRate`
reports the processor rate in `init`, handlers and `process`. Handlers run
at the triggering host frame, before its processing, and their `emit`s keep
that timestamp. Unlike automation, events are never coalesced and need no
opt-in. Only the tick that observes the resulting state is quantized:

- `*N` runs `N` ticks per host frame. Tick `i` emits at `floor(i / N)`;
  events sharing a frame retain their emission order.
- `/N` runs tick `i` at frame `(i + 1) * N - 1`, counting from preparation
  or reset. With `/4`, events at 1, 2 and 3 all run in order before the
  first tick at 3. An event at 4 affects the tick at 7. A callback boundary
  or transport change inside the group does not restart it.

Route latency compensation is added **after** this conversion. A processor
with no audio streams has no resampler delay.

Dispatch uses ordered cursors rather than rescanning every queue at every split.
Node-wide automation is ordered once and reused across voices. At equal offsets,
automation runs first, then all-sound-off, then handlers; automation and handler
entries retain their arrival order within each queue.

Latency-compensated output events remain pending across as many blocks as needed,
including when the host changes block sizes. Blocks cover offsets `[0, numSamples)`:
an event exactly at the end belongs to offset zero of the next block, both for
node routing and host MIDI output. Pending events use the capacity reserved by
`prepare()`; overflow increments `getDroppedOutputEventCount()`, and `reset()`
discards them.

Automation is **stepped**, not interpolated: the host resolves a parameter
slot once on the control thread (`YdspAudioGraph::getParameterSlot("node.param")`),
then delivers `YdspAutomationEvent { slot, sampleOffset, value }` triples
to the audio-thread `process()`. De-zippering is the patch's job: use
`smooth (param, tau)` or `[[ smoothing: tau ]]` on the endpoint (see
[2.9](#29-delay-and-smoothing-primitives)).

## 3. Graphs (signal flow)

A `graph` declares audio inputs/outputs and parameters, instantiates
processors as nodes, and wires them together. The body must be written in
**one of two equivalent forms** - a `connection` block, or a Faust-style
`process = ...` algebra expression. Both compile to the same internal
connection graph.

A program may declare several graphs. One of them is the **entry point**: the
one annotated `graph Name [[ main ]] { ... }`, or, when the program declares
just one graph of its own, that graph. Every other graph is a **subgraph**,
usable as a node inside another graph (see [3.3](#33-subgraphs)).

### 3.1 Graph declarations

```ydsp
graph MyPatch {
    input  stream dry;                  // patch audio input
    input  stream side;                 // sidechain input
    output stream wet;                  // patch audio output
    input  parameter float master = 0.8;    // patch-level parameter

    node sat = Saturator (drive = 1.5); // instantiate with overrides
    node dly = Delay   (time = 0.25);

    connection {
        dry -> sat.in;                  // audio edge
        side -> sat.side;               // sidechain edge
        sat.out -> dly.in;
        dly.out -> wet;
        master -> sat.drive;            // parameter aliasing
    }
}
```

- `node name = Processor (param = value, ...);` instantiates a kernel. The
  override list sets initial parameter values (optional).
- A `connection` block wires endpoints: `src -> dst;` where `src`/`dst` are
  `node.endpoint`, a graph input stream, a graph output stream, or a graph
  parameter. Audio edges must connect stream-to-stream; parameter edges must
  connect value-to-value. A parameter edge *aliases* the parameter memory, so
  writing the graph parameter updates the node parameter directly (no copies,
  no per-block smoothing needed).
- Every graph input/output stream and every node stream endpoint must be
  connected **at least once**. Beyond that the graph is an arbitrary DAG:
  - a **source** may fan out to any number of destinations
    (`x -> a.in; x -> b.in;`), which costs nothing - the consumers read the
    same buffer, and generated code never writes through its inputs;
  - a **destination** fed by more than one source **sums** them
    (`a.out -> y; b.out -> y;`), with no mixer node needed. Implicit summing
    requires a `float32` or `float64` stream; fan-out has no type restriction.

  Summation order is the order the edges appear after analysis. It is
  deterministic for a given patch - and nothing more: subgraph inlining and
  kernel fusion both rebuild the edge list, so it is not "the order you wrote
  them in". Since float addition does not associate, do not depend on it.
- A graph parameter may drive any number of node parameters, but a node
  parameter takes at most one writer. Unconnected node parameters keep their
  defaults. A node meter may feed several graph meters, and each graph meter
  is connected exactly once.
- A stream connection may carry an inline delay, written `src -> [N] -> dst;`.
  The delay line is float32-only, and its samples go to the destination alone:
  the source buffer is never modified. A delay on a parameter or meter
  connection is an error.
- An optional `input event <name>;` (several are allowed, each a separate
  host-facing MIDI port) declares that the patch consumes MIDI. Like a stream
  or value graph input, it must be wired explicitly - `<name> -> node.event;`
  in a `connection { }` block - to reach a node's own `input event`; there is
  no broadcast by matching endpoint names (see [2.11](#211-events)). An
  optional `output event <name>;` is the reverse: a node's `output event`
  connected to it delivers emitted events back to the host as MIDI.
- A graph is classified purely by which endpoint kinds it declares, not by a
  keyword: one with only stream endpoints is audio-only, one with only event
  endpoints is MIDI-only (`inputs`/`outputs` are empty spans at the host call
  site), and a graph mixing both is a hybrid - all three are the same `graph`
  construct.

#### Exposing node ports

Use `input node.port;` or `output node.port;` to declare a graph endpoint
and connect it to a processor or subgraph in one statement. The public name
defaults to the port name. Use `as` to choose a different name.

```ydsp
graph Drive {
    node fx = Saturator (drive = 1.5);
    input fx.in as dry;
    input fx.side;
    input fx.drive as amount;
    output fx.out as wet;
}
```

`amount` inherits the parameter's type, host annotations and initial value
of `1.5`. Smoothing stays inside `Saturator`. An exposed parameter can also
drive other nodes via `connection { amount -> other.drive; }`.

Streams, parameters, meters and event ports keep their original direction.
Exposing `input channels.in;` on an array of mono processors creates a bus
in instance order. Select one instance with `input channels[1].gain as right;`
or one subgraph channel with `output pair.out[0] as left;`. The usual
connection rules apply: a parameter can drive an entire array, but a meter
must have exactly one source.

Declarations may precede the nodes they reference. Exposed ports count as
connections, so the `connection` block is optional and `process =` cannot
be used in the same graph.

#### Multichannel stream buses

In a graph or subgraph, put a channel count on a stream to group 2 to 256
channels. The count is a compile-time integer expression. For example, this
effect runs one mono processor per channel, defaulting to stereo:

```ydsp
graph Effect (Channels: int = 2) {
    input stream dry[Channels];
    output stream wet[Channels];
    node fx[Channels] = Gain;
    connection { dry -> fx.in; fx.out -> wet; }
}
```

Whole buses connect channel by channel to equally sized buses or node
arrays. A mono source broadcasts to a bus; a bus feeding a mono destination
uses the normal fan-in rules. Select a channel with a zero-based index,
as in `dry[1] -> fx[0].in;` or `pair.wet[0] -> wet[1];`. For an array of
subgraphs, select a node or a channel before connecting the other dimension.

The host sees consecutive mono buffers in declaration order, then channel
order: `output stream mix, wet[2];` exposes `mix`, `wet[0]`, `wet[1]`.
An omitted count or `[1]` keeps the original mono name.

#### Node arrays

Put a size on the **instance name** to replicate a processor or subgraph at
compile time. Each element has its own state and parameters, initialized with
the same overrides. This is distinct from `node v = Voice[8];`, which puts
the size on the **target** and creates a runtime voice bank.

```ydsp
graph Parallel {
    input stream x;
    output stream first, mix;
    node taps[4] = Delay (time = 0.25);
    node gains[4] = Gain;
    connection {
        x -> taps.in;               // feed every tap
        taps.out -> gains.in;       // pair matching indices
        gains[0].out -> first;      // select one element
        gains.out -> mix;           // sum all four outputs
    }
}
```

Sizes accept the same expressions as stream channel counts. Both
must be 1 to 256 after graph specialization. In a `connection` block, two whole arrays must have the
same size. A single endpoint on either side fans out or receives all elements
in index order, subject to the usual endpoint and summing rules. An inline
delay applies separately to each expanded wire. Host parameter paths use the
same indices, for example `gains[2].gain`. Expansion, including subgraph
inlining, is limited to 4096 nodes and 65536 connections per graph.

Node and channel indices in connections, exposed ports and graph algebra use
the same expressions as widths. Combine integer literals, integer program
constants (including qualified names such as `fx.Right`) and compile-time
graph parameters with parentheses, unary `-`, `+`, `-`, `*`, `/` and `%`.
Division truncates toward zero. Runtime inputs, non-integer operands, int32
overflow and division or remainder by zero are compile errors. Each index
must be zero or greater and less than the corresponding size after specialization.

```ydsp
graph Stereo (First: int = 0) {
    node gains[2] = Gain;
    input gains[First].in as left;
    input gains[1 - First].in as right;
    output stream wet[2];
    connection { gains[First].out -> wet[0]; gains[1 - First].out -> wet[1]; }
}
```

#### Feedback

Every cycle needs at least one positive `float32` stream delay. For example,
this graph produces `y[n] = x[n] + 0.5 * y[n-3]`:

```ydsp
processor Echo {
    input stream dry, previous;
    output stream wet;
    process { wet = dry + 0.5 * previous; }
}
graph G {
    input stream x;
    output stream y;
    node e = Echo;
    connection { x -> e.dry; e.wet -> [3] -> e.previous; e.wet -> y; }
}
```

History starts at zero, persists across blocks, and clears on reset. Every
delayed return reads history before publishing the new frame. A `[0]` wire,
processor state, conversion latency or declared latency cannot break a cycle.

Use delays of 1 to 65536 **graph-rate samples** and per-sample processors
without declared latency. A `* 2` processor executes two ticks per frame;
a `/ 2` processor executes on the second frame of each pair. The return
stores the converted stream, so `[3]` still delays it by three host frames.
Converter filters keep their normal latency. Automatic alignment follows
the feed-forward paths only; it never lengthens a delayed return.

Feedback may cross subgraph boundaries. The compiler checks cycles after
inlining, so a delay inside a child counts even when the parent wire has
no delay. For example, move two samples of the three-sample return above
inside a reusable stage:

```ydsp
graph Stage {
    node echo = Echo;
    input echo.dry;
    output echo.wet;
    input stream previous;
    connection { previous -> [2] -> echo.previous; }
}
graph Main [[ main ]] {
    node stage = Stage;
    input stage.dry as x;
    output stage.wet as y;
    connection { stage.wet -> [1] -> stage.previous; }
}
```

The return still takes three samples. A loop must pass through a processor;
wire-only loops are not supported. Ordinary feed-forward edges still run in
blocks. A loop that cannot be [fused](#35-automatic-kernel-fusion) into one
kernel runs one frame at a time.

Inside a voice bank, each voice keeps its own feedback history. For example,
given a `Note` processor that turns MIDI into a stream and the `Echo` above:

```ydsp
graph Voice {
    node note = Note;
    node echo = Echo;
    input note.midi;
    output echo.wet;
    connection { note.out -> echo.dry; echo.wet -> [1] -> echo.previous; }
}
```

With `node voices = Voice[4];`, each of the four echoes processes only its
own note. To send one shared return to all four voices, reduce `Echo`'s
gain from `0.5` to `0.125` to account for summing four voices. Replace
`Voice`'s `connection` with `input echo.previous; connection { note.out -> echo.dry; }`
and wire the delayed sum at the parent level:

```ydsp
graph Main [[ main ]] {
    node voices = Voice[4];
    input voices.midi;
    output voices.wet;
    connection { voices.wet -> [3] -> voices.previous; }
}
```

A connection between banks likewise sends the **sum**, not a matching
voice index. A bank output wired back to an independent input of the same
bank also carries the complete sum, even when there is no cycle or delay. In a
nested bank that is the sum of the whole pool.
Private and shared returns can coexist. Event handlers may drive these
processors, but an event connection cannot form part of the feedback loop.

### 3.2 The Faust-style algebra

```ydsp
graph Chain {
    input stream dry, side; output stream wet;
    node sat = Saturator (drive = 1.5);
    node dly = Delay (time = 0.25);
    process = (dry, side) : sat : dly : wet;     // sequential composition
}
```

Every graph expression has an arity `(inArity, outArity)`:

| Operator | Meaning | Arity rule |
|----------|---------|------------|
| `a : b` | sequential | `a.outArity == b.inArity` → `(a.in, b.out)` |
| `a , b` | parallel | → `(a.in + b.in, a.out + b.out)` |
| `a <: b` | split | `a.outArity` **divides** `b.inArity` → `(a.in, b.out)` |
| `a :> b` | merge | `b.inArity` **divides** `a.outArity` → `(a.in, b.out)` |
| `a ~ b` | feedback | `a` has at least one input and output; `b` is `(1, 1)` → `(a.in - 1, a.out)` |
| `_` | identity | `(n, n)` for any `n` |
| graph input/output idents | leaf | `(n, n)` for `n` channels, with ports on one side only |
| node name / instance | leaf | the node's arity |
| node array | parallel | concatenate each instance's ports in index order |

Use a whole bus or array by name, or select a single channel or instance
with a [zero-based index](#node-arrays), for example `dry[Right]` or
`fx[First]`. For `dry[2]`, `fx[2]` and `wet[2]` in
the stereo example, replace the connection block with one of:

```ydsp
process = dry : fx : wet;                    // same stereo routing
process = (dry[1], dry[0]) : fx : wet;       // swap inputs
process = dry : (fx[1], fx[0]) : wet;        // swap processor assignments
```

Unlike a `connection` block, `:` requires equal widths. Use `<:` for
broadcast and `:>` for summing.

`<:` **widens** and `:>` **narrows**: a split assigns `b`'s input *j* to `a`'s
output *j % a.outArity*, so each source channel is reused cyclically; a merge
sends `a`'s output *i* to `b`'s input *i % b.inArity*, and the outputs that
collide on one input are **summed**. Sequential composition is the case where
the two arities are equal, so all three share one rule.

```ydsp
process = dry <: (Distort , Chorus) :> wet;   // parallel dry/wet, summed
```

In parallel, `_` passes one channel through unchanged. For a dry path
alongside an effect, `process = dry <: (_, Chorus) :> wet;` sums the input
with the effect output. `process = stereo : (Gain, _) : out;` processes
only the first channel. Both sides of a pass-through must be connected.
Each path counts: `(_ <: (_, _)) :> _` adds two copies of the input,
even when used alongside another processor.

Neither operator inserts a relay node. A standalone `_` carries no ports of its own, so
`_ <: (a , b)` and `(a , b) :> _` emit no wires at all - they regroup which
channel goes where, and the fan becomes real edges when the value meets an
actual leaf. An unconstrained `_` takes arity **1** on the side the operator
governs (left of `<:`, right of `:>`, i.e. the maximum fan) and the known side's
arity otherwise.

Nothing can be sequenced *past* a graph output identifier or *into* a graph
input one: those leaves have only one real side, so
`dry : wet : Gain` and `Gain : dry` are compile errors.

The `process = expr;` form must match the graph's declared inputs/outputs:
`expr.inArity == number of graph input streams` and
`expr.outArity == number of graph output streams`. The example above is
exactly equivalent to the `connection` version in [3.1](#31-graph-declarations)
(without the `master` parameter), and produces identical generated code.
In `process = _;` the output must have the type of the input. Set the
parameters of a declared node in its declaration: overrides on it, or on a
stream, are errors in the expression.

`a ~ b` sends the first output of `a` through `b`, then delays the result
by **one sample** before returning it to the last input of `a`. All outputs
of `a` remain available. Use `_` for a direct return: `process = x : Echo ~ _ : y;`
is the [feedback example](#feedback) with `[1]` instead of `[3]`, and no
explicit `node` declaration. Use a `connection` block for other routings.

This `~` is unrelated to the unary `~` (bitwise not) inside an expression
(see [2.7](#27-expressions)): the two are parsed by separate grammars - this
one only inside graph algebra, the other only inside a processor's expression
syntax - with different arities, so there is no ambiguity between them despite
the shared symbol.

### 3.3 Subgraphs

A `node` may instantiate a **graph** instead of a processor, which is how a
reusable chunk of signal flow - an effects chain, a voice architecture - gets a
name and a parameter surface of its own:

```ydsp
import fx.Compressor as comp;
import fx.Reverb     as verb;

graph MasterBus {                            // a subgraph: no [[ main ]]
    input  stream in;
    output stream out;
    input  parameter float threshold = -18.0;
    input  parameter float reverbMix = 0.25;

    node compressor = comp.Compressor (attack = 0.005);
    node reverb     = verb.Reverb;

    connection {
        in -> compressor.in;
        compressor.out -> reverb.in;
        reverb.out -> out;

        threshold -> compressor.threshold;   // forwarded parameters
        reverbMix -> reverb.mix;
    }
}

graph Patch [[ main ]] {
    input event midi;
    output stream y;

    node voices = Voice[8];
    node master = MasterBus (threshold = -24.0);   // a subgraph node

    connection { midi -> voices.midi; voices.out -> master.in; master.out -> y; }
}
```

A subgraph is **compiled away**: the semantic analyzer splices its contents
into the graph that uses it, so the optimizer, all three backends and the
runtime only ever see one flat graph of processors. That has a few visible
consequences:

- Inner node names are prefixed with the instance path, so the compressor above
  is addressable as `master.compressor` and its parameter as
  `master.compressor.threshold` (see [6](#6-public-api-c)).
- A subgraph's `input parameter` forwards to every node parameter it drives: the
  node's override list (`MasterBus (threshold = -24.0)`) sets those parameters'
  initial values, and a parameter edge onto the subgraph node
  (`master -> bus.threshold`) aliases straight through to them. An
  `output parameter` forwards outwards the same way.
- Inline delays add up across the boundary: `x -> [2] -> sub.in` outside plus
  `in -> [3] -> a.in` inside is one edge with a 5-sample delay.
- A boundary port may be fanned on either side, or on both. Two sources feeding
  `sub.in` are summed inside it; `sub.out` read from two places feeds both. When
  both sides fan, each internal edge becomes the cross product - a pass-through
  subgraph with two feeders and two consumers splices into four wires - and each
  resulting wire carries its own sum of the delays on the path it stands for.
- A subgraph may instantiate further subgraphs. A graph that reaches itself,
  directly or transitively, is a compile error naming the loop.

#### Compile-time graph parameters

Give a graph an integer setting to configure its children without adding a
host parameter. For example, using `Echo` from section 2:

```ydsp
graph Tap (N: int = 4) {
    node echo = Echo (N = N);
    input echo.in as x;
    output echo.out as y;
}
graph Pair [[ main ]] {
    node early = Tap;
    node late = Tap (N = 64);
    input stream x;
    output early.y as first;
    output late.y as second;
    connection { x -> early.x; x -> late.x; }
}
```

`early` uses the four-sample default. In `Echo (N = N)`, the left `N` names
the processor setting and the right `N` comes from `Tap`. You can also
forward a setting to another graph or an inline processor. An entry graph
uses its defaults.

Each `int` or `int32` setting needs a non-negative int32 literal default.
Override it on a `node` with a literal, an integer
program constant or an enclosing graph parameter. Use the setting directly
in `node p[N]` or `input stream x[N]`; voice counts still require literals.

A graph can also declare one `type` parameter with a primitive default
(`float32`, `float64`, `int32`, `int64` or `bool`; `float` and `int` are
32-bit aliases). Use it as a stream type or pass it to another graph or
processor. For example, this two-sample moving average has independent
history for each channel:

```ydsp
processor Filter (Sample: type = float) {
    input stream Sample x;
    output stream Sample y;
    state Sample previous;
    process { y = (x + previous) * Sample (0.5); previous = x; }
}
graph Bank (T: type = float, N: int = 1) {
    input stream T x[N];
    output stream T y[N];
    node f[N] = Filter (Sample = T);
    connection { x -> f.x; f.y -> y; }
}
graph Effect (Scalar: type = float, Channels: int = 1) {
    node bank = Bank (T = Scalar, N = Channels);
    input bank.x;
    output bank.y;
}
graph Main [[ main ]] {
    node mono = Effect;
    node stereo = Effect (Channels = 2, Scalar = float64);
    input mono.x as dry;
    output mono.y as wet;
    input stereo.x as dry64;
    output stereo.y as wet64;
}
```

`dry` and `wet` are mono `float32` streams. `dry64` and `wet64` are stereo
`float64` buses. Width and precision are independent. Type overrides must
name a primitive or the enclosing graph's type parameter, not a value.
Stream types must still match after specialization.

Equal settings reuse a graph definition, not state. The program may add up
to 64 graph variants beyond the first configuration of each graph, separate
from the processor limit. Changing arguments cannot make recursive
instantiation legal.

#### Subgraph restrictions

Because the mechanism is inlining rather than runtime nesting, the runtime
mechanisms that remain unsupported on a subgraph node are rejected, each with
an explicit diagnostic:

| Rejected | Why |
|----------|-----|
| `node v = Chain[8];` where `Chain` has no `input event` | a banked graph must be event-driven: a bank replicates state per voice, and only events create voices |
| `node v = Chain[8];` where `Chain` declares no output stream, or one that is not float32 | the group's per-voice summing path sums float32 outputs |
| `node v = Chain[8];` where no member declares an event handler | nothing in the chain would ever respond to a note |
| `node v = Chain[8];` with `[[ mode: mono ]]` | mono needs exactly one voice; use a single-voice processor instead |
| `node v = Outer[8];` where `Outer` mixes separate banks or a bank and shared processors | nested banks must flatten to a single voice pool |
| a member of a banked graph that is MIDI-only or declares a non-float32 stream | the group runs one kernel per member under one shared slot table |
| `node g = Sub * 4;` | over/undersampling is a per-processor rate change |
| `node g = Sub;` where `Sub` routes a graph input event to an unbanked processor | event inputs of a plain subgraph must target banks |

A subgraph parameter that drives no node inside it produces a warning: setting
it from outside would silently do nothing.

### 3.4 Graph grammar

```ebnf
graph_definition = "graph" identifier
    [ "(" graph_parameter { "," graph_parameter } ")" ] [ annotations ] "{"
    { endpoint_declaration | node_declaration | exposed_port | connection_block }
    [ process_definition ] "}" ;

graph_parameter = processor_parameter ;
graph_width = graph_index ;
graph_index = routing_term { ("+" | "-") routing_term } ;
routing_term = routing_factor { ("*" | "/" | "%") routing_factor } ;
routing_factor = integer | identifier { "." identifier } | "-" routing_factor | "(" graph_index ")" ;

exposed_port = ("input" | "output") identifier [ "[" graph_index "]" ] "."
    identifier [ "[" graph_index "]" ] [ "as" identifier ] ";" ;

endpoint_declaration = ("input" | "output") "stream" [ type ]
    stream_item { "," stream_item } ";"
    | "input" "parameter" type parameter_item { "," parameter_item } ";"
    | "output" "parameter" type meter_item { "," meter_item } ";"
    | ("input" | "output") "event" identifier ";" ;

stream_item    = identifier [ "[" graph_width "]" ] [ annotations ] ;
parameter_item = identifier [ "=" expression ] [ annotations ] ;
meter_item     = identifier [ annotations ] ;

node_declaration = "node" identifier [ "[" graph_width "]" ] "=" target_name
    [ "[" integer "]" ] [ "(" assignment_list ")" ]
    [ ("*" | "/") integer ] [ annotations ] ";" ;

target_name      = identifier { "." identifier } ;   (* a processor or a graph *)

connection_block = "connection" "{" { connection } "}" ;

connection_path = identifier [ "[" graph_index "]" ] [ "." identifier [ "[" graph_index "]" ] ] ;
connection      = connection_path
    "->" [ "[" integer "]" "->" ]                  (* optional inline delay *)
    connection_path ";" ;

process_definition = "process" "=" algebra_expression ";" ;

algebra_expression = algebra_term { ( ":" | "," | "<:" | ":>" | "~" ) algebra_term } ;
algebra_term      = algebra_primary { ( ":" | "," | "<:" | ":>" | "~" ) algebra_primary } ;
algebra_primary   = "_" | target_name [ "[" graph_index "]" | "(" assignment_list ")" ] | "(" algebra_expression ")" ;
```

The optional `[N]` after the processor name declares a **voice bank** (see
[2.11](#211-events)): the runtime runs `N` independent copies and sums their
outputs at the graph rate. The trailing `[[ ... ]]` block carries the node's voice-mode
annotations (`mode`, `stealing`, `priority`).

A rate change (`*N` or `/N`) requires every stream of the node's processor to be
`float32`: the runtime resamples through `Oversampler<float, ...>`, so a wider
element type would be addressed at the wrong stride. Both directions support a
factor of 2, 4 or 8.

`sampleRate` inside a rate-changed kernel reports the rate that kernel is
actually running at - `* 4` sees four times the graph's rate and `/ 4` a quarter
of it - so a processor written rate-agnostically against it keeps its time
constants in seconds wherever it is deployed, and the rate change stays a
graph-level decision rather than a rewrite.

`/N` runs the node at 1/N of the graph's rate through a real windowed-sinc
decimator - its inputs are band-limited and decimated, the kernel runs at the
lower rate, and its outputs are interpolated back up. It is a CPU optimization
for work that does not need full bandwidth (an envelope follower, a slow
modulator), and it costs bandwidth: anything above the node's own Nyquist is
filtered away and does not come back.

Because only whole groups of N input samples can be consumed, a block size that
is not a multiple of N leaves a remainder; the runtime carries it across blocks
so any block size works, at the price of N - 1 samples of latency on top of the
resampler's own. The compiler compensates for the conversion stages the node
actually uses. A generator, for example, only filters its output.

| Stream conversion | `*N` latency (graph frames) | `/N` latency (graph frames) |
|---|---|---|
| Both input and output | 16 | `16 * N + (N - 1)` |
| Input or output only | 8 | `8 * N + (N - 1)` |
| No streams | 0 | 0 |

### 3.5 Automatic kernel fusion

For benchmark assembly listings, set `YUP_DUMP_KERNEL=1` (or `*`) when running
`YdspBenchmarkTests`. To limit listings, use comma-separated kernel labels such
as `YUP_DUMP_KERNEL=reverb,compressor`. An unset, empty or `0` value disables
printing. Listings and instruction histograms are printed outside timed runs.


Connected nodes are compiled into a **single kernel** where possible.
`x : Osc : Filter : Gain : y` - or the same wiring written as a `connection`
block - would otherwise be three kernel calls per block; fused, it is one call that keeps both
intermediates in registers. Measured at **2.05x** on a three-stage chain
(`YdspBenchmarkTests`).

Even without fusion, an intermediate buffer can serve as both input and
output when a single consumer reads the matching channel before overwriting
it. Fan-out, feedback and delayed connections keep separate storage.
Check `streamScratchBytes` in the prepared execution report for the actual size.

Like vectorization this is an optimization, not a language feature: nothing in
the patch selects it, and a chain that does not qualify simply keeps its
separate kernels. It runs after subgraph inlining, so a chain assembled out of a
subgraph's nodes fuses exactly like a hand-written one.

Two nodes are fused when:

- one feeds the other, both read the same stream, or both are summed into the
  same `float` or `float64` input or output. Their signals may feed other nodes
  and graph outputs too;
- no connection between them carries an inline delay (`[N]`), which only the
  runtime's delay buffer can provide;
- both are per-sample (`process { }`, not `process block { }`), with any number
  of streams, and use the streams that join them outside local functions;
- neither is oversampled/undersampled, handles or sends events, has a
  `voiceActivity` flag or `persistent` state, or is a voice bank by itself.
  Nodes of one graph used as a voice bank fuse with each other;
- no path between them goes through a node left out, and their
  [latencies](#36-latency-and-delay-compensation) line up.

The nodes of a [feedback loop](#feedback) fuse with each other only, delayed
return included.

**The host-visible surface is unchanged.** Parameters and meters keep the names
the patch gave them - `first.gain` stays `first.gain` and `first.level` stays
`first.level`, even though the node they belonged to no longer exists on its own
- a graph parameter aliased onto a fused member's parameter still drives it, and
a member's meter wired to a graph `output parameter` still reports through it. State,
`'`, `@` and `smooth` slots are private per member, so two fused stages may use
the same names for their state, locals and functions without interfering.

The members themselves are dropped once absorbed: their kernels are never
compiled and do not appear in `getExecutionReport()`. A processor still
instantiated somewhere else in the graph is of course kept.

With `fastMath` off, fusion is bit-exact: a feed-forward chain computes each
stage's sample *n* before any stage's sample *n + 1*, which is the same order
separate kernels produce, and the intermediate keeps the type it had in the
scratch buffer. The one exception is a stage that multiplies by a constant
zero: a sum in the next stage can [leave it
out](optimization.md#what-the-compiler-does-on-its-own).

### 3.6 Latency and delay compensation

Once paths can reconverge, misalignment matters: an oversampled branch summed
against a dry one is comb-filtered rather than merely late. The compiler
therefore equalizes the branches automatically and reports what is left to the
host via `YdspAudioGraph::getLatencySamples()`.

The rule is a principle, not a list of syntax. Latency is an **artifact** when
the sample count is a leaked consequence of an implementation choice the author
did not make; it is **intentional** when the count *is* the semantics, because
the author typed the number.

| Written | Latency | Why |
|---|---|---|
| `x -> [400] -> y`, `x @ 400` | **intentional** | the author typed 400, and 400 is the meaning |
| `node d = Dist * 4;` | **artifact** (16 samples) | the author typed 4, meaning "run hotter"; the 16 is a property of the resampler's sinc radius and would change if the filter did, with the patch untouched |
| `processor P [[ latency: N ]]` | **artifact** | a leak only the processor's author can know about |

Only artifact latency is compensated, and only at the point where paths
reconverge - never hoisted upstream. A branch with one incoming edge always gets
zero, so a plain chain is untouched. A processor used inline in `process =`
counts its declared latency like a declared node.

The decisive case is a **dry/wet delay effect**: the wet path's `@` is
intentional, so both branches have artifact latency 0, nothing is inserted, and
the dry stays dry. A naive "total group delay" model would instead delay the dry
branch - destroying the effect - and tell the host that a 500 ms echo is 500 ms
of plugin latency.

**Separate graph outputs are equalized against each other too.** That is forced,
not chosen: every plugin format reports one scalar (CLAP
`clap_plugin_latency_t::get`, VST3 `getLatencySamples()`, AUv3 `latency`, AAX
`SetSignalLatency(int)`, one LV2 port). A per-output latency vector is
unrepresentable, so a patch whose left is 16 samples later than its right would
be permanently skewed in every host with no diagnostic - and the point where the
two reconverge is often outside the patch (a mono fold, a correlation meter). A
*wanted* skew is written `-> [16] ->`, which compensation never touches.

```ydsp
processor Lookahead [[ latency: 64 ]] {   // declared in this processor's OWN
    input stream in;                      // sample domain
    output stream out;
    // ...
}
```

`[[ latency: N ]]` is in the processor's own sample domain, so an instance
running at `* 4` divides it by 4 - and a factor that does not divide it is a
compile error naming both numbers, because rounding would leave a sub-sample
residual inside the one feature whose job is phase alignment.

**The reported value is a compile-time constant.** A YDSP graph has fixed routing:
no parameter can reroute it or change an oversampling factor, so latency cannot
vary while a compiled patch runs and a host never has to be told it changed. A
plugin that offers an oversampling *selector* implements it by recompiling the
patch on the control thread and calling `setLatencySamples()` again - which is
also the only thing the plugin formats support, since changing latency requires a
restart request (`clap_host::request_restart`,
`restartComponent (kLatencyChanged)`) rather than a realtime notification.

Compensation uses the same float32 delay ring as `-> [N] ->`, so a compensated
non-float32 stream is a compile error in this version (only reachable by putting
`[[ latency ]]` on a float64 processor).

## 4. Type system

- Primitive types: `float32` (f32), `float64` (f64), `int32` (i32), `int64`
  (i64), `bool` (stored as i32). The bare keywords `float` and `int` are
  aliases for `float32` and `int32` respectively.
- Array types: `float32[n]`, `float64[n]`, `int32[n]`, `int64[n]` -
  compile-time constant sizes only.
- Stream types: per-sample scalar in sample mode, array of `blockSize`
  elements in block mode. The element type follows the declared keyword
  (`float32` default).
- Endpoint kinds: `input stream` / `output stream` / `input parameter` /
  `output parameter`; value endpoints may be any primitive type.
- **Strict typing**: implicit conversions are not allowed. Operands of
  binary/ternary/`select` expressions must have the same type; the only
  implicit adaptation is *contextual literals* - an integer literal may bind
  to `int32`/`int64` or any float width, a float literal to `float32`/
  `float64` (never to int). Function arguments and
  [results](#results-and-hidden-state) can also widen or go from integer to
  float.
- Explicit conversions: `int32(x)`/`int(x)`, `int64(x)`, `float32(x)`/
  `float(x)`, `float64(x)` - narrowing and widening both require them.
- `if`, `&&`, `||`, `!` and `select()` conditions require `bool` (no implicit
  `int -> bool`).
- Result type of `a op b` is the common operand type (`float32 + float64`
  requires a cast); comparisons and `&& || !` produce `bool`.
  When either floating-point operand is NaN, `!=` is true and `==`, `<`,
  `<=`, `>` and `>=` are false.
- Indexing and `for` loop bounds require an `int32` index; `int64` indices
  need an explicit `int32(...)` cast. The delay primitives (`'`, `@`, `mem`)
  require `float32` operands in v1.
- Assignment type-checks exactly (after contextual literal adaptation).

The type system rejects, at compile time: unknown symbols, arity mismatches on
graph composition, wrong endpoint kinds in connections, writes to `input
parameter` endpoints in sample mode, unbounded loops, non-constant state/buffer
sizes, negative `@` delays, and any use of recursion or dynamic allocation.

### Tracing scalar values

Use `trace("env={env}, note={note}");` inside a process, init, event handler,
or function body. Each `{name}` captures a scalar variable at that statement;
integers retain all 64 bits, and booleans print as `1` or `0`. Up to eight
placeholders are allowed. Use `{{` and `}}` for literal braces. Expressions,
field/index access and format specifiers inside placeholders are not supported;
assign their value to a local variable first. Invalid strings and unresolved
names produce compile errors even when tracing is disabled.

Tracing is disabled by default. Set `YdspCompileOptions::enableTracing` (or
`YdspBundleCompileOptions::enableTracing`) before compiling to retain it. When
disabled, no trace recording instructions or queue storage are generated.

```cpp
yup::YdspCompileOptions options;
options.enableTracing = true;
auto result = compiler.compile (source, options);
// Check result, prepare the graph, then start audio as usual.

// From a control-thread timer, never the audio callback:
graph.printTraceMessages();
// Alternatively, drainTraceMessages() returns strings for a UI or custom logger.

// Pause/resume recording without recompilation:
graph.setTracingEnabled (false);
```

Enabled kernels only copy scalar values into a preallocated queue. Formatting,
string allocation and console I/O happen when the host drains it. There is no
background printing thread: the host must call the drain/print API periodically.
The queue holds 256 complete messages; overflow drops new messages and increments
`getDroppedTraceCount()`. Messages from init, event handlers and processing share
execution order. `prepare()` clears the queue and drop count; pausing recording
keeps queued messages available. Instrumented kernels may run slower and traced
loops stay scalar, so disable tracing for performance measurements.

Use one processing producer and one draining consumer. Stop both before
preparing, resetting, moving or destroying the graph. Never call
`drainTraceMessages()` or `printTraceMessages()` on the audio thread.

## 5. Realtime contract

Compilation and code generation happen on the **control thread**
(`YdspCompiler::compile`, `YdspAudioGraph::prepare`). The audio callback only
calls `YdspAudioGraph::process`, which:

1. never allocates, locks, or throws;
2. walks the compiled nodes in topological order;
3. calls each generated kernel with pre-arranged pointers;
4. reads parameters sampled once per block (host writes land between blocks -
   writes are performed with atomic stores by the host API);
5. for event-driven nodes, splits the block at each event/automation sample
   offset and interleaves kernel sub-blocks with compiled event-handler
   calls (see [2.12](#212-sample-accurate-dispatch-and-automation)).

To measure `process()` latency separately from batch throughput, run:

```sh
GTEST_ALSO_RUN_DISABLED_TESTS=1 just test Release 'YdspBenchmarkTests.DISABLED_AllPatchesAcrossBlockSizes' yup_dsp_jit
```

The sweep includes streaming `STFT64` and runs each patch with fixed
32, 128, 512 and 2048-frame blocks, then a repeating 127, 255, 113 and
17-frame sequence. Irregular callbacks share one continuous stream but
are grouped by size for timing and deadline checks.

Each `YDSP_CALLBACK` row reports the call count, nearest-rank p99 and p99.9,
worst time (all timings in microseconds), and deadline misses for one patch
and block size. The sweep measures at least 1,000 calls per row, excluding
reset, request setup and output checks. Only calls longer than the block
duration at 48 kHz count as misses. These observations do not predict driver
scheduling or bound future latency.

The generated kernel ABI is fixed for every node:

```c
struct YdspKernelContext {
    void* const* inputs;     // input stream pointers (graph order)
    void* const* outputs;    // output stream pointers (graph order)
    void*        params;     // input parameter endpoint values (sampled once per block)
    void*        paramOut;   // output parameter endpoint values
    void*        state;      // scalar segment: every scalar slot
    void*        stateArrays;// array segment: every array (delay lines, rings)
    float        sampleRate; // processor sample rate
    int32_t      numSamples; // samples in this block
    void*        outputEvents;
    void*        traceQueue;
    YdspKernelTransport transport;
    int32_t      voiceIndex; // slot of this voice in its bank
    int32_t      sampleCount;
    const YdspKernelSample* samples; // prepared samples
    void*        transforms; // for fft and ifft, as is transform
    void (*transform) (void* transforms, void* stateArrays, int32_t planIndex, int32_t inverse);
};
void kernel (YdspKernelContext* ctx);   // the generated function
```

The pointers are `void*` because a stream, parameter or meter may be `float32`,
`float64`, `int32` or `int64`: the element type is declared per endpoint
(`inputTypes`/`outputTypes`/`paramTypes`/`paramOutTypes` on the IR function) and
drives the generated addressing.

Persistent state is one preallocated buffer segmented as
`[scalar segment][array segment]`: every scalar slot (including the ring
write-pointers of the `@` delay primitives) lives in the head, and every array
(delay lines, delay rings) after it. The runtime hands both base pointers
through the ABI (`stateArrays = state + scalar segment size`), so scalar
accesses always use small offsets and array state can grow arbitrarily (e.g.
multi-second delay lines) without displacing them. `YdspAsmJitCodegen::stateSize`
reports the total and `stateScalarSize` the scalar segment; the runtime
allocates and zeroes the whole buffer.

Event handlers use a separate ABI:

```c
struct YdspEventContext {
    float*  state;       // this voice's scalar segment
    float*  stateArrays; // this voice's array segment
    float*  params;      // the node's param block (shared across voices)
    float   sampleRate;

    float   pitch;       // MIDI note scale
    float   velocity;    // 0..1
    float   pressure;    // 0..1
    float   slide;       // 0..1
    float   bend;        // semitones, signed
    float   value;       // control value, 0..1
    int32_t index;       // noteId, CC number or program number, depending on shape
    int32_t flags;       // bit 0 = this noteOn continues a mono legato phrase
    int32_t channel;     // zero-based MIDI channel
    int32_t sampleOffset;
    void*   outputEvents;
    void*   traceQueue;
    YdspKernelTransport transport;
    int32_t voiceIndex;  // slot of this voice in its bank
    int32_t sampleCount;
    const YdspKernelSample* samples; // prepared samples
};
void eventHandler (YdspEventContext* ctx);   // the generated function
```

Every shape shares this one payload block. Custom shapes reuse the existing
float and integer slots; only the fields of the selected shape are meaningful
(see [2.11](#211-events)). The IR addresses the payload by byte offset.
A handler has full read/write access to its
voice's scalar *and* array state, and read access to the node's parameters.

Because loops are statically bounded, recursion is absent, and every buffer is
preallocated, worst-case execution time is **provable at compile time**. The
[execution report](#7-realtime-safety-and-the-execution-report) covers kernels
and, separately, event handlers.

## 6. Public API (C++)

```cpp
#include <yup_dsp_jit/yup_dsp_jit.h>

yup::YdspCompiler compiler;
auto result = compiler.compile (sourceString);   // control thread
if (result.wasOk())
{
    auto graph = std::move (result).getValue();  // std::unique_ptr<YdspAudioGraph>
    graph->prepare (44100.0, 512);               // preallocates everything
    graph->setParameter ("sat.drive", 1.5f);     // host write between blocks
    graph->process (yup::YdspProcessRequest { inputs, outputs, 512 });
    auto level = graph->getOutputValue ("sat.level");
}
```

- `YdspCompiler::compile(source, importBasePath = {}, threadPool = nullptr)
  -> ResultValue<std::unique_ptr<YdspAudioGraph>>` plus `YdspDiagnostics`
  (line/column/message/severity) on failure. A graph is not copied or moved:
  it lives in the `std::unique_ptr` it is returned in, and one that exists is
  always ready to prepare. `importBasePath` anchors the
  top-level imports (see [1.3](#13-imports)). When `threadPool` is non-null,
  reading, lexing and parsing the imported files runs in parallel on that
  pool - the merge into the program stays single-threaded, the results are
  identical to the sequential path, and the pool remains caller-owned (the
  compiler never removes jobs it did not add).
- `YdspCompiler::compile(source, options, importBasePath = {}, threadPool =
  nullptr)` selects native-code policy for one compilation. The default
  `YdspOptimizationTier::automatic` uses the host target; use
  `YdspTargetPolicy::baseline` with `baselineTarget` for deterministic
  portability checks. `fastMath` defaults to true on every target,
  WebAssembly included. The compiler then contracts `a * b + c` where the
  target has a fused multiply-add, and computes the common `float32`
  transcendentals (`sin`, `cos`, `tan`, `atan`, `atan2`, `tanh`, `exp`, `log`,
  `log10`, `pow`) inline, in scalar and widened code.
  The others call SLEEF in widened native code and `libm` in scalar code. Set
  it to false for strict 1-ULP behavior: no contraction, `libm` in scalar code
  and SLEEF `u10` in widened code (see
  [fast math](optimization.md#fast-math)). Set `emitOptimizationReport` to
  inspect the selected ISA, lane width, rejected transforms, generated code size
  and compile time with `YdspCompiler::getOptimizationReport()`.
- `YdspAudioGraph::prepare(sampleRate, maxBlockSize, maxEventsPerVoicePerBlock =
  64, maxAutomationPerNodePerBlock = 32, maxOutputEventsPerBlock = 32,
  maxScheduledEvents = 128)`
  returns `Result` and preallocates state, buffers and parameter storage.
  It must succeed before `process`. Sample rates must be finite, positive and
  representable as float at every node's rate; block sizes and capacities must
  be positive and buffer-size arithmetic must fit. Validation failures preserve
  the previous preparation. Each distinct event
  offset costs one extra kernel invocation per voice, so the per-voice
  capacity bounds the worst-case dispatch cost of a block.
- `YdspAudioGraph::setLegacyMidiMode(pitchbendRangeSemitones = 2)` /
  `YdspAudioGraph::setMpeZoneLayout(layout)` - choose how incoming MIDI is
  decoded (see [2.11](#211-events)). Legacy (plain MIDI) is the default; both
  are control-thread calls that discard every playing note (voice *state* is
  left alone, so pair them with `reset()` when switching mid-playback).
- `YdspAudioGraph::process(const YdspProcessRequest&)` is the only processing
  entry point. The request contains typed input/output spans, a sample count,
  a span of MIDI-buffer pointers in event-input declaration order, an automation
  span, optional MIDI output and an optional `AudioPlayHead::PositionInfo`
  snapshot. Set `request.transport = &position;` and keep it alive through
  `process()`. If splitting a callback yourself, reuse its position and set
  `request.transportSampleOffset` to each chunk's non-negative host sample
  offset, or supply a fresh position for each chunk and leave the offset zero.
  To change position within a call, pass `YdspTransportChange` entries in
  `request.transportChanges`. Each is a complete replacement at a sample
  relative to this call, independent of `transportSampleOffset`. Keep the
  snapshots alive until return. Null positions, duplicate or decreasing
  offsets and offsets outside `[0, numSamples)` return `invalidArgument`
  before processing. Offset zero overrides the initial snapshot.

  ```cpp
  AudioPlayHead::PositionInfo seek;
  seek.setIsPlaying (true);
  seek.setBpm (90.0);
  seek.setPpqPosition (8.0);
  seek.setTimeInSamples (256000);
  const YdspTransportChange changes[] { { 32, &seek } };
  request.transportChanges = changes; // request.numSamples > 32
  auto result = graph.process (request);
  ```

  Missing transport defaults to 120 BPM and stopped, not the previous block.
  A tempo that is not finite and positive as a `float32` falls back to 120 BPM
  without changing the playing flag. A shorter event-input span or a null entry
  carries no events for that input. Each input is routed only to its explicitly
  connected nodes. Stream type/count mismatches return a `YdspProcessResult`
  error without processing. Output spans may be the input spans (in-place
  processing) or overlap them. A graph that is a single one-voice node writing
  every output itself runs straight on the host buffers, in sample order, except
  when an output is given the buffer of a different input stream, or of the
  same-numbered input while a per-sample `process` reads that input after
  writing the output. Those blocks, and the overlapping blocks of any other
  graph, go through internal buffers: every node reads the input the host
  supplied, at the cost of one copy in and one copy out per output stream. A
  `process block` body that runs straight on the host buffers does see its own
  writes when an input shares the buffer of the same-numbered output.
- `YdspAudioGraph::getEventInputCount()` / `getEventInputName(index)` - enumerate
  the graph's event inputs (declaration order), so a host can build the
  request's `eventInputs` span.
- Between calls on the processing thread, `graph->scheduleEvent (0, message, 512)`
  copies a MIDI channel message for input 0, due 512 host samples from the next
  block's start. `graph->scheduleEvent (note, 512)` copies a `YdspNoteEvent`,
  replacing its `sampleOffset`. Delays are non-negative `int64` sample counts,
  not transport positions: stopping or seeking does not move them. With two
  256-frame blocks the event lands at frame zero of the third block. Rejected
  requests and empty blocks do not advance time.
  The graph merges inputs chronologically **before** allocating voices. At
  equal offsets it takes scheduled events in insertion order, then request
  MIDI in input declaration and buffer order, then `noteEvents`, then
  `umpEvents`, each in span order.
- Save the nonzero scheduling ID to call `graph->cancelScheduledEvent (id)`
  before delivery. `clearScheduledEvents()` removes all future inputs without
  silencing active voices. `reset()` and successful `prepare()` also clear
  the queue. Scheduling returns zero for invalid input, an unprepared graph,
  or a full graph-wide queue. Overflow rejects the new event and increments
  `getDroppedEventCount()`; delivery still uses the ordinary per-voice limits.
  Scheduling and cancellation use prepared storage, not a cross-thread queue.
- `YdspAudioGraph::getParameterSlot("node.param")` - resolves a parameter's integer
  slot once on the control thread for use in `YdspAutomationEvent`;
  returns -1 for unknown names.
- `YdspAudioGraph::getParameterCount()` / `YdspAudioGraph::getParameterInfo(slot)` - build a
  host UI from the patch: one `YdspParameterInfo` per parameter (in slot
  order), carrying the qualified name, the annotation style `[[ name: ... ]]`
  display name, the type, the declared default value and the `[[ min: ... ]]`
  / `[[ max: ... ]]` bounds (falling back to `0`/`1` when unannotated).
- `YdspAudioGraph::getInputStreamCount()` / `getOutputStreamCount()` - stream
  counts (0 for a MIDI-only synth patch).
- `YdspAudioGraph::getDroppedEventCount()` - how many MIDI/automation events were
  dropped because a fixed-capacity queue overflowed (never
  allocated on the audio thread).
- `YdspAudioGraph::getParameter(name)` / `setParameter(name, value)` - typed
  parameter access, with double/int variants. Setters share a bounded
  single-producer queue: use one control thread or serialize producers.
  Only `process()` consumes updates, taking a fixed queue-head snapshot per block.
  Overflow drops the new update and increments `getDroppedEventCount()`.
- Parameter getters and `getOutputValue(name)` meter getters read independent,
  atomic values published at the end of a processed block. They may run
  concurrently with `process()`; reading several slots is not a coherent
  whole-graph snapshot. Before processing, parameters expose compiled defaults.
  A setter followed immediately by a getter does **not** flush the update.
  Zero-length processing does not flush updates either.
- Resolve `getParameterSlot(name)` / `getOutputValueSlot(name)` once and use the
  typed slot-based setters/getters to avoid name lookup and allocation. Lifecycle
  operations (`prepare()`, `reset()`, moving or destroying the graph) must not
  overlap processing or control access.
- `YdspAudioGraph::getExecutionReport()` - structural work and prepared resources
  (see below).

The processing API is `process(const YdspProcessRequest&)`. The
request groups input/output spans, sample count, per-input MIDI spans, an
automation span and optional MIDI output. Positional overloads have been removed.
All validation happens before consuming parameters or modifying state, queues,
counters or outputs. In particular:

- Negative sample counts and null storage for non-empty spans are rejected.
- Invalid automation slots, non-float32 targets and offsets outside
  `[0, numSamples)` reject the whole block instead of being clamped or dropped.
- MIDI timestamps must also lie inside the block; MIDI output cannot alias an
  input MIDI buffer.
- Zero-length calls still require preparation and correctly typed stream
  entries, with no MIDI/automation events. Valid zero-length calls do nothing.
- Capacity exhaustion during a valid block retains the existing drop-and-count
  behavior; it is not a request-validation error.

Slot access uses explicit names such as `setParameterBySlot(slot, value)`,
`getDoubleParameterBySlot(slot)` and `getOutputValueBySlot(slot)`. Named
parameter methods continue accepting string literals, `String` and `StringRef`
without integer-overload ambiguity. `setIntParameter` and `getIntParameter`
handle `int`, `int64` and `bool`, as do their slot-based equivalents. Writes
to `int` saturate at the signed 32-bit limits. For `bool`, any nonzero value
sets true and snapshots return `0` or `1`. `getIntOutputValue` reads meters of
the same three types.

## 7. Realtime safety and the execution report

After optimization the compiler emits, per kernel:

- the number of IR instructions after optimization;
- every loop's bound provenance (`constant` or `blockSize`-derived);
- a structural count of innermost constant iterations. Two loops of lengths
  5 and 3 inside a loop of length 7 contribute `7 * (5 + 3)`, not `7 * 5 * 3`.
    A kernel without constant loops contributes one unit;
  - `iterationExpression`, which also includes block-dependent loop endpoints,
    for example `blockSize * (5 + 3)`. This describes nesting, not exact trip
    counts or the number of times a host invokes the kernel;
- whether any loop was vectorized, and at what lane count (1 when none was, and
  always 1 on a wasm build compiled without `-msimd128` - see
  [2.6](#automatic-vectorization));
- a `provenRealtimeSafe` flag for constant-only counts. An unrepresentable
  count or total returns zero and makes the corresponding check fail.

Read `graph.getExecutionReport()` on the control thread. `getKernels()` and
`getTotalBoundedIterations()` describe process and one-shot `isInit` kernels
once each, not once per instance. `getEventHandlers()` reports each handler
separately, per call, with its local `eventInput`. The structural safety
check also checks handlers. It is **not** a callback deadline guarantee.

`getNodes()` lists scheduled instances after fusion and inlining. Each
`node.maxVoiceFrames(B)` counts at most
`voiceCount * ceil(B * rateMultiplier / rateDivider)` process samples,
rounding **before** multiplying by voices to allow for carried samples.
A non-negative `feedbackRegion` schedules the node one host frame at a time.
For example, two voices at quarter rate in feedback visit ten voice slots
over five host frames but process at most four kernel samples.

`getPrepared()` is empty until `prepare()` succeeds. It then reports:

- The sample rate, maximum host block size, requested queue limits and actual
  aggregate slots. Per-voice handlers and per-node automation can retain
  larger capacities after re-preparation. Output and carry slots are shared
  by a node's voices. `scheduledSlots` is zero without event inputs.
  `midiOutputBytes` is the host reservation for one block. Preparation
  rejects an output reservation too large for `MidiBuffer`.
- `maxVoiceFrames` and `feedbackVoiceFrames` summed over node instances at
  maximum block size. An empty frame count means overflow, not zero work.
- State, shared stream scratch (after reuse), output isolation, voice and
  batch scratch, delays and converter sample buffers in bytes. These are
  live buffer sizes, not a heap total or a bound on memory consumption.

`getUnknownCosts()` names omissions, including resampler or FFT internals
where applicable. Queue sizes do not bound host input traffic. Skipping,
batching and splits for events, automation and transport change invocation
counts. Measure the prepared graph with the actual host workload.

## 8. Known limitations (v1)

- Nesting stops at 250 levels, past which the compiler reports `nested too
  deeply` instead of risking its stack. Blocks, parentheses and calls count,
  and so does every link of an operator chain: `a + b + c` nests twice, like
  `(a + b) + c`. The same limit holds for graphs instantiated in graphs and
  for imports of imports.
- A compile keeps its first 256 errors. Source lines longer than 1024 bytes
  are left out of the excerpts below a diagnostic.
- Processor streams are mono. Graph stream buses expand to mono connections
  at compile time. An event-driven processor with at least
  one audio stream must declare at least one output stream, and its output
  streams must be float32 (the runtime's per-voice summing path); a processor
  with no streams at all (MIDI-only) is exempt.
- A plain subgraph must route its event inputs to voice banks. A bank must
  expose the event input, float32 output streams (at least one) and at least
  one event-handler member.
- Nested voice banks must share one pool and stealing policy, with at most
  256 voices after multiplying capacities.
- Nodes inside a graph used as a voice bank cannot send events to each other:
  such a connection is a compile error. Events sent out of the bank are
  delivered after all its nodes have rendered.
- By default, voices share each meter slot and the last write wins. To
  combine voices, declare a processor meter such as
  `output parameter float level [[ aggregate: peak ]];`. `peak` takes the
  greatest absolute value and `sum` adds signed values. Each rendered voice
  starts that meter at zero and contributes its final value once per block,
  including when events split processing. An idle bank reports zero. These
  policies apply to `float` and `float64` meters on multi-voice nodes only;
  `last` preserves the default. This is not a peak over time.
- An event endpoint's declared name is a channel identifier, not a shape: it
  need not equal a shape name, and one channel may carry any
  number of different shapes over its lifetime (see [2.11](#211-events)).
  MIDI clock and transport are not decoded. SysEx and UMP arrive as
  [raw packets](#sysex-and-universal-midi-packets).
- Under MPE, the number of concurrently sounding notes is capped by the
  zone's member-channel count (≤ 15) regardless of `Voice[N]`: a `Voice[16]`
  patch cannot reach 16 notes from an MPE controller.
- Two same-pitch notes cannot coexist on one MIDI channel; the second note-on
  retriggers (releases) the first. They can coexist on separate MPE member
  channels.
- Expression events (`pitchBend`, `pressure`, `slide`) for a note that has no
  allocated voice are discarded and counted in `getDroppedEventCount()`.
- `mode: mono` cannot produce release tails: one voice means one tail.
- Rate-changed processors always run, even with a `voiceActivity` flag, to
  maintain clock and filter history. Budget converter memory and work per voice.
- Idle voices are only skipped when the processor opts in with a
  `[[ role: voiceActivity ]]` state; without it every voice of a bank runs
  every block. Skipping applies to *released* voices only - a held voice always
  runs - and is decided per block for the whole kernel, never per sample. In a
  banked chain the skipped unit is the whole voice and only when *every*
  member opts in (a flag is allowed on effect processors too); fused effect
  members cannot carry a flag, so their voices always run.
- Parameter automation is stepped (exact-sample value changes), not
  interpolated; opt in per endpoint with `smooth()` or `[[ smoothing ]]`.
- `[[ smoothing ]]` rewrites the per-sample body only: event handlers and
  `func` bodies that read the parameter directly still see the stepped value.
- Stateful primitives (`'`, `mem`, `@`, `smooth`), and the functions that use
  them, are per-sample-only.
- Inlined function calls are limited to 65536 instructions in each `process`,
  `init` or handler body. Nodes [fused](#35-automatic-kernel-fusion) into one
  kernel share the limit.
- Some transcendentals still call `libm`, which is not cycle-bounded.
  See [fast math](optimization.md#fast-math) for inline alternatives.
- The wasm backend (emscripten/browser) emits a self-contained wasm module
  per kernel: it imports the host's shared linear memory as `env.memory`, so
  generated kernels address host buffers directly (no marshalling), and libm
  intrinsics are imported from `env` as the C library functions linked into
  the host, the same that generated C11 calls. Kernels are instantiated per JS
  realm (the main thread and the audio-worklet thread each get their own
  copy). `prepare()` installs kernels in its realm. Before rendering in
  another realm, call `prewarmKernels()` there and check the returned `Result`.
  Missing kernels return `notPrepared` without compiling during processing.
  A trap returns `kernelFailed`; discard the block and reprepare the graph.
- A rate change (`*N` or `/N`) is `float32`-only, on every stream of the node,
  and supports a factor of 2, 4 or 8 only.
- `/N` is lossy by construction: it band-limits to the node's own Nyquist, so it
  suits control-rate work rather than anything that must stay full-bandwidth.
- [Graph feedback](#feedback) requires a positive stream delay on every
  cycle; `~` supplies one sample on a single return path.
- Latency compensation reuses the `float32` inline-delay ring, so a compensated
  non-`float32` stream is a compile error (only reachable by declaring
  `[[ latency ]]` on a `float64` processor).
- The reported latency is a compile-time constant. A graph has fixed wiring with no
  conditional routing, so it cannot change while a patch runs; a plugin offering
  an oversampling *selector* recompiles the patch and reports again.
- A graph input or output identifier used as an algebra leaf carries a port on
  one side only, so nothing can be sequenced *past* a graph output
  (`dry : wet : Gain`) or *into* a graph input (`Gain : dry`); both are compile
  errors.
- A subgraph is inlined, not instantiated at runtime, so a subgraph node cannot
  be over/undersampled. Set the rate on the processors inside it instead (see
  [3.3](#33-subgraphs)).
- Nodes that cannot be [fused](#35-automatic-kernel-fusion) cost one call per
  node per block, which is a fixed, small overhead.


## Compiler diagnostics

Diagnostics print `path:line:column: severity: message`, followed by two source
lines before the issue and two after it. The error is the third source line
when that context exists; excerpts are shortened at file boundaries. A caret
marks the offending column and tildes underline the rest of its source range.
Tabs are preserved so the marker aligns with the source.

Pass the source file path as the compiler's `importBasePath` argument to identify
the root file. Sources compiled with only a directory or no path are named
`<memory>`. Imported files retain their own paths and source excerpts.

Diagnostic consumers should use `YdspDiagnostic::range`, whose positions are
one-based and whose end is exclusive. The range also carries the source identity.
The bare `line` and `column` fields and positional diagnostic overloads remain
deprecated compatibility APIs. Use `YdspDiagnostics::setSource(text, path)` and
`registerSource(path, text)` when collecting diagnostics directly.


## Project manifests and reusable libraries

A `.ydsp-project` file describes a patch using YAML. It stores patch metadata,
the list of source files, and the default main processor or graph:

```yaml
formatVersion: 1
id: org.example.gain
name: Reusable Gain
version: "1.0"
description: Gain processor using a reusable math library.
manufacturer: Example
isInstrument: false
main: Gain
sources:
  - Main.ydsp
  - lib/Math.ydsp
```

`formatVersion`, `main` and `sources` are required. Format version 1 accepts
a nonempty list of explicit `.ydsp` paths. Paths resolve relative to the
manifest's directory; duplicate paths and missing files are errors. Wildcards
are not expanded. List every imported file, but not `std.*` modules.
A manifest or a source larger than 16 MiB is rejected.

Optional metadata fields `id`, `name`, `version`, `description`,
`manufacturer`, `author`, `license` and `category` must be strings;
quote versions such as `"1.0"` so YAML does not interpret them as numbers.
`isInstrument` must be a boolean. YUP's YAML parser also accepts unquoted
`yes`/`no`; quoted `"yes"`/`"no"` are strings and are rejected for this field.
Unknown properties are errors.
Hosts can inspect these fields through `YdspProject::getMetadata()`.

Use the optional `samples` list to associate sample-bank slots with files:

```yaml
samples:
  - slot: 0
    path: audio/room.wav
  - slot: 1
    path: audio/table.raw
```

Slots must be unique and consecutive from zero. Use manifest-relative paths
with forward slashes and no empty, `.` or `..` components. `YdspProject::getSamples()`
returns bindings in slot order. After `compileProject()`, use
`compiler.getProjectSamples()` to get the same bindings without rereading the
manifest. Each has a `slot`, the original `path` and a resolved `file`.

The compiler validates declarations, not file contents or availability.
Decode each file on the control thread and call `graph.bindSample` in slot
order before `prepare`. Treat missing files and decoder or binding failures
as preparation errors. Generated C leaves packaging to the host. Project
bundles include the original encoded bytes in `bundle.getSamples()` and
verify them on load. Both CLI depfiles include the declared paths.

Each source file has its own scope. **Listing a file does not import its
definitions.** Use the existing import syntax to reuse constants, functions,
processors and graphs. For example, `lib/Math.ydsp`:

```ydsp
func twice (x: float) : float { return x * 2.0; }
```

And `Main.ydsp`:

```ydsp
import lib.Math as math;

processor Gain
{
    input stream in;
    output stream out;
    process { out = math.twice (in); }
}
```

Imports resolve relative to the file containing the import, including nested
library imports. Diagnostics preserve that file's path and source range.
All listed sources are syntax-checked; semantic analysis and code generation
use the selected entry file and its import closure.

`main` names a processor or graph declared in exactly one listed file. Missing
or ambiguous names are errors. For a processor, the compiler generates a graph
that exposes its streams, parameters, meters and event endpoints, with the
processor instance named `main`. Parameter defaults and annotations are
preserved; smoothing remains on the processor. For a graph, its existing
interface is used. The project selection takes precedence over `[[ main ]]`
annotations in source files.

Compile on the control thread:

```cpp
yup::YdspCompiler compiler;
auto graph = compiler.compileProject (projectFile);

// Select an alternate entry point without editing the manifest:
auto alternate = compiler.compileProject (projectFile, {}, "AlternateMain");
```

The second argument accepts the usual `YdspCompileOptions`; the optional fourth
argument is a `ThreadPool*` for explicit import parsing. Project loading does
not change the optimizer, vectorizer or audio-thread execution path.

`validateProject()` takes the same file and options. It reports the errors
`compileProject()` finds in the sources, without generating code. Give it
unsaved files, the manifest included, in `YdspCompileOptions::sourceOverrides`.

To inspect metadata without compiling:

```cpp
yup::YdspDiagnostics diagnostics;
auto project = yup::YdspProject::load (projectFile, diagnostics);
if (project.wasOk())
    auto name = project.getReference().getMetadata()["name"].toString();
```

Project manifests are source-level entry points to `compileProject()`.
The existing `compile()` and `compileBundle()` APIs continue to take YDSP
source text.

Use `compileProjectBundle()` to package a selected project entry point. See the
[command-line compiler and player](command-line.md) for bundle commands,
audio/MIDI device selection, hot reload, and the VS Code playback workflow.
