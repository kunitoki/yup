# Expressions

The `yup_expression` module contains a small, statically typed expression language. Programs are
compiled once into a compact instruction list and evaluated many times without
allocating - one row at a time or in batches of rows. It is designed for
data-driven code where values are computed from runtime data: computed layouts,
user formulas, and [data-driven drawing](../graphics/expressions.md).

Include `<yup_expression/yup_expression.h>`. It depends only on `yup_core`, and
`yup_graphics` depends on it.

The pieces are:

| Class | Role |
|---|---|
| `Expression` | Immutable syntax tree of a program, with parser and builders. |
| `ExpressionContext` | Types, inputs, arrays, constants, sub-expressions and functions a program may use. |
| `CompiledExpression` | Type-checked, immutable program. Cheap to copy and independent from its context. |
| `ExpressionState` | Per-thread evaluation state holding input values and outputs. |

## Quick start

```cpp
ExpressionContext context;
auto width = context.addInput<float> ("width");
auto values = context.addArray<float> ("values");
auto index = context.addInput<int> ("i");

auto program = CompiledExpression::compile (R"(
    let w = width / len (values);
    x = i * w;
    height = values[i] > 0.5 ? values[i] * 100 : 0;
)", context);

if (program.failed())
    return; // program.getErrorMessage() is like "2:13: Unknown symbol 'widht'"

auto height = program.getReference().getOutput<float> ("height").getValue();

ExpressionState state (program.getReference());
state.set (width, 400.0f);
state.bindArray (values, data.data(), (int) data.size());

for (int row = 0; row < (int) data.size(); ++row)
{
    state.set (index, row);
    state.evaluate();
    use (state.get (height));
}
```

`getOutput<T>` fails with a message when the output is missing or of another
type. For the outputs a program may or may not assign, `findTypedOutput<T>`
returns a handle that `isValid()` tells apart, without building a message.

## Compile once, evaluate many times

Compiling parses, resolves symbols and overloads, folds constants and allocates
registers. Do it once, keep the `CompiledExpression`, and evaluate it as often
as needed through an `ExpressionState`:

- `ExpressionState::evaluate (row)` evaluates one row.
- `ExpressionState::evaluateBlock (startRow, numRows)` evaluates up to
  `getBlockSize()` rows at once; the outputs of row `startRow + i` are in lane `i`.
  `getLanes (output)` returns them all as a `Span`.
- `ExpressionState::evaluateRows (numRows)` evaluates all the rows, writing the
  outputs to columns bound with `bindOutputColumn`.

Evaluation is `noexcept`, never fails and does not allocate unless the program
uses strings (`CompiledExpression::isAllocationFree()`).

Values that only depend on inputs set with `set` (not on bound columns or the
row index) are computed once and reused until one of those inputs is set again,
so `let scaleX = width / len (values);` costs nothing per row. Arrays given as
inputs are read again on every evaluation, so their elements can be changed in
place, and functions added as not pure always run once per row.

Setting an input to the value it already has does nothing, and a computed value
that comes out the same as before doesn't trigger the values that depend on it,
so unchanged inputs don't re-run their dependent functions. After an evaluation,
`hasChanged (output)` (or `hasChanged()` for any output) tells whether an output
may differ from the previous evaluation. Use it to skip work like relayouts.
Outputs computed per row always report a change:

```cpp
state.set (width, newWidth);
state.evaluate();

if (state.hasChanged (layout))
    applyLayout (state.get (layout));
```

`hasChanged` tells of the last evaluation alone. When a state is evaluated more
than once between two looks at an output, as a state shared by several readers
is, `getOutputVersion (output)` tells what all of them did: a number that only
grows, and is another one once the output may have another value. Keep it with
what is made of the output, and make that again when it is another:

```cpp
if (const auto version = state.getOutputVersion (layout); version != appliedVersion)
{
    applyLayout (state.get (layout));
    appliedVersion = version;
}
```

An output computed per row has another version once something it is computed
from changed, and at every evaluation when it reads a bound column, an array
per row or a function that is not pure.

A `CompiledExpression`
is immutable and can be shared between threads; use one `ExpressionState` per
thread.

When the same texts are compiled again and again (for example expressions read
from a document), `ExpressionCache` compiles each distinct text once and returns
the shared program afterwards. Errors are cached too. It compiles against its own
copy of the context, is thread safe, and `removeUnused()` drops the programs
nobody references any more:

```cpp
ExpressionCache cache (context);
auto program = cache.compile ("width * 0.5"); // compiled
auto again = cache.compile ("width * 0.5");   // the same program, not compiled again
```

`Expression::evaluate()` is a convenience that compiles and evaluates in one
call - avoid it in hot paths.

## Batch evaluation

Per-row data can be read straight from memory, so tables are evaluated in
blocks where every instruction processes many rows:

```cpp
struct Sample { float time; float value; };
std::vector<Sample> samples = ...;
std::vector<float> heights (samples.size());

state.bindColumn (value, &samples[0].value, sizeof (Sample)); // array of structures
state.bindRowIndex (index);                                    // int input = row index
state.bindOutputColumn (height, heights.data());
state.evaluateRows ((int) samples.size());
```

You can bind several inputs to the row index. Calling `set` on one input
removes only its binding and gives it the same value for all rows.

A state keeps a value per row of a block for everything its program computes.
Told which inputs are read per row, it keeps a single one for what does not
depend on them, which saves most of its memory when a long program is
evaluated over many rows for a few values of each:

```cpp
const int perRow[] { index.index };
ExpressionState state (program, 64, perRow);
state.bindRowIndex (index);
```

The results are the same. An input bound per row that was not told is still
read per row: the state then allocates again at its next evaluation, which a
state made without the list never does.

## Language

```
let w = width / 4;            // immutable local
area = w * height;            // output named 'area'
visible = area > 10 && w > 1; // another output
area * 2                      // trailing expression: output named 'result'
```

- **Types**: `bool`, `int` (32 bit), `float`, `double`, `string`, plus custom types
  registered in the context.
- **Literals**: `42`, `0xFF`, `1.5`, `1e-3`, `2.5f`, `true`, `false`, `"text"`.
  An unsuffixed `1.5` adopts the precision of the value it is combined with, so
  `w * 0.5` stays `float` when `w` is a `float`.
  The minimum `int` is written `0x80000000`.
- **Member access**: `p.x` looks for a symbol named `p.x` first. Write `(p).x`
  to read the member `x` of `p` even when that dotted symbol exists.
- **Units**: numbers accept `px`, `s` and `rad` (unchanged), `deg` (converted to
  radians), `ms` (converted to seconds) and `%` (divided by 100), so `90deg`,
  `250ms` and `50%` are `pi / 2`, `0.25` and `0.5`. A `%` directly followed by
  an operand (`10%3`, `10 % (x)`) is the modulo operator instead.
- **Color literals**: `#rgb`, `#rgba`, `#rrggbb` and `#rrggbbaa` call the
  `color` constructor with the ARGB value, so they need a `color` type in the
  context (registered by `yup_graphics`).
- **Operators** (lowest to highest precedence): `?:`, `||`, `&&`, `== !=`,
  `< <= > >=`, `+ -`, `* / %`, unary `- + !`, `^` (power, so `-2 ^ 2 == -4`),
  then calls, members `a.b`, indexing `a[i]` and swizzles.
- **Conversions**: `bool -> int -> float -> double` widen implicitly. Use
  `int (x)`, `float (x)`, `double (x)`, `bool (x)` and `string (x)` to convert
  explicitly. Numbers never convert to `bool` implicitly: write `x != 0`.
- **Arrays**: `values[i]` clamps the index to the array bounds (an empty array
  yields a default value), `len (values)` returns the size. Where a value
  starts, `[a, b, ...]` is an array too, of the same type as one given as an
  input: a `float[]` when its values are numbers, else the array of their one
  type, when the context has it. It costs what is read of it: constant values
  make a constant, `len` and an index known when compiling read the values it
  was written with, and only an array read otherwise copies its values, when
  one of them changed. A type named around a value none of its constructors
  take converts it, so `rect ([x, y, w, h])` is `rect (x, y, w, h)` where the
  context converts arrays to a `rect`.
- **Arrays of numbers** (`float[]`, `int[]`) are also read a range at a time,
  which is how many values become the few a drawing has room for:
  `sample (values, t)` is the value at `t`, from 0 at the first one to 1 at
  the last, interpolated between the two around it. An exact sample reads
  just that element, even if its neighbor is `nan`. `min (values, from, to)`
  and `max (values, from, to)` are the extremes of the values from the index
  `from` up to `to`, which is left out: a range holds at least the value it
  starts at, so one narrower than a value still reads it. Positions and
  indices outside the array read its ends, and an empty array gives 0.
  `sum (values)` adds them up, in their type, and `mean (values)` is their
  average, a `float`.
- **Searching and joining arrays**: `indexOf (values, value)` is the index of
  the first value equal to one, -1 when there is none, and
  `contains (values, value)` tells whether there is one, for the arrays whose
  values compare. `join (values, ", ")` is the text of the values of an array
  of numbers or of strings, with a text between them.
- **Texts**: `len (text)`, `upper (text)`, `lower (text)`, `trim (text)`,
  `contains (text, part)`, `startsWith (text, part)`, `endsWith (text, part)`,
  `indexOf (text, part)`, -1 when the part is not there, and
  `replace (text, from, to)`, which replaces every `from`.
- **Safety**: integer division or modulo by zero yields 0 and integer overflow
  wraps. `?:`, `&&` and `||` evaluate both sides, so functions should be pure.
- **Built-in functions**: `sin cos tan asin acos atan atan2 sqrt pow exp log log2
  log10 abs floor ceil round trunc sign fmod min max clamp lerp mix map smoothstep
  hypot deg rad len`. Euler's number is `exp (1)`.
- **Reserved constants**: `pi`, `tau`, `inf` (infinity), `nan` (not a number) and their
  `float` versions `inff` and `nanf` cannot be overridden. Qualified names
  such as `model.inf` still refer to data.
- **Formatting**: `format ("%s: %.1f dB", name, gain)` formats up to three
  values, numbers and texts, with a printf subset (flags `-+ #0`, width,
  precision and `d i e E f F g G` for a number, `s` for a text); `%%` prints a
  percent sign. `%s` pads a text to its width and cuts it to its precision. A
  number where a text is asked is written as it is, a whole number in full and
  any other with six digits, and a text where a number is asked is the number
  it starts with.

### Expressions embedded in text

`Expression::parseExpression` parses a single expression starting at an offset
inside a larger document, and moves the offset past it (and past any trailing
whitespace or comments), so a host format can read expressions inline:

```cpp
int offset = text.indexOf ("{") + 1;
auto expression = Expression::parseExpression (text, offset); // stops at '}'
```

On error the offset points at the failing character, and the message reports
the line and column within the whole text.

### Programs built from code

A program doesn't have to go through a text. `Expression` values combine with
the arithmetic operators, `Expression::text`, `symbol`, `call` and `ternary`
make the other nodes, and `Expression::let`, `output` and `block` make the
statements of a program:

```cpp
auto program = Expression::block ({
    Expression::let ("w", Expression::symbol ("width") / Expression (2)),
    Expression::output ("rect", Expression::call ("rect", { Expression (0), Expression (0), Expression::symbol ("w"), Expression (10) })),
    Expression::output ("fill", Expression::ternary (Expression::symbol ("active"), Expression::symbol ("accent"), Expression::symbol ("muted")))
});

// Same as: let w = width / 2; rect = rect (0, 0, w, 10); fill = active ? accent : muted
```

Parsed and built nodes mix freely, so a tool reading expressions from a document
can parse each one with `Expression::parseExpression` and assemble them into one
program, instead of writing a text only to parse it again. `toString()` prints
any of them back as source.

Nodes built from code have no line and column, so the errors of compiling them
carry no position. The `compile` overload taking a `failedStatement` tells
which top-level statement failed instead, which is enough to point at where
that statement comes from:

```cpp
int failedStatement = -1;
auto compiled = CompiledExpression::compile (program, context, failedStatement);

if (compiled.failed() && failedStatement >= 0)
    report (origins[failedStatement], compiled.getErrorMessage());
```

### One program from many statements

`ExpressionProgramBuilder` takes the statements one at a time, when the code
making the program does not know them all at once: each `add` fails with its
own error and leaves the builder as it was, and returns the index of the
output the statement assigns.

A scope lets the same statements be added again and again into the one
program, as for each element of a document assigning `width` and `fill`: what
is declared and assigned between `beginScope()` and `endScope()` is out of
reach once the scope ends. Outputs of one name are then told apart by their
index, and what several scopes compute alike is computed once.

```cpp
ExpressionProgramBuilder builder (context);
builder.add (Expression::parse ("let half = x / 2").getValue());

std::vector<ExpressionOutput<float>> widths;

for (const auto& element : elements)
{
    builder.beginScope();

    if (const auto added = builder.add (element.widthStatement); added.wasOk())
        widths.push_back ({ added.getValue() });
    else
        report (element, added.getErrorMessage());

    builder.endScope();
}

auto program = builder.build();     // one program, one ExpressionState for all the elements
```

Call `endScope()` or `discardScope()` before `build()`. Building with an
open scope returns an error and leaves the builder available for further edits.
`discardScope()` ends a scope and takes back what it assigned: it is how
statements are compiled only for the problems they have, or for the type of
an output, read from `getProgram()` while the scope is open.
`getConstantOutput()` tells the value of an output that was folded to a
constant, and `ExpressionState::hasChangedInputs()` whether a state evaluated
once for everything reading it was given something else since.

## The context

```cpp
ExpressionContext context;

auto gain = context.addInput<float> ("gain");
context.addConstant ("limit", 0.8f);
context.addExpression ("boosted", "gain * 2");           // inlined where used
context.addFunction ("square", [] (float x) { return x * x; });
context.addFunction ("noise", [&random] { return random.nextFloat(); }, false); // not pure
context.declareOutput<float> ("level");                  // converts 'level' to float
```

Names may contain dots (`row.value`) to group inputs. Context names shadow the
built-ins.

When the available symbols are only known while compiling (for example names
bound by a document), set a resolver. It is asked for each unknown name, longest
dotted prefix first, and returns the type of a new input or `nullptr`:

```cpp
context.setSymbolResolver ([&] (const String& name) -> const ExpressionType*
{
    return model.hasProperty (name) ? context.getType<float>() : nullptr;
});

auto program = CompiledExpression::compile ("knob.value * 2", context);
auto value = program.getReference().getInput<float> ("knob.value"); // set it on the state
```

The returned type must be a built-in or registered in the context. Resolved
inputs belong to the program only, after the context's inputs.

Copying a context is cheap: copies share the constants, functions and other
declarations until one of them declares more. Register a library of types once
in a prototype, then copy it for each program that needs its own outputs or
resolver:

```cpp
static const ExpressionContext prototype = []
{
    ExpressionContext context;
    addGraphicsExpressionTypes (context);
    return context;
}();

ExpressionContext context (prototype);
context.declareOutput<Color> ("fill");
```

## Custom types

Any copyable C++ type can be registered and used in programs:

```cpp
struct Vec { float x, y; };

context.addType<Vec> ("vec")
    .constructor ([] (float x, float y) { return Vec { x, y }; })
    .member ("x", [] (const Vec& v) { return v.x; })
    .member ("y", [] (const Vec& v) { return v.y; })
    .member ("length", [] (const Vec& v) { return std::hypot (v.x, v.y); })
    .method ("scaled", [] (const Vec& v, float f) { return Vec { v.x * f, v.y * f }; })
    .operation (ExpressionOperator::add, [] (const Vec& a, const Vec& b) { return Vec { a.x + b.x, a.y + b.y }; })
    .components ({ "x", "y" });                              // swizzles: v.yx is vec (v.y, v.x)
```

Members can be read as `v.length` or `v.length()`. Use `equality()` to add `==`
and `!=` for types with `operator==`. A constructor named after the type is
called as `vec (3, 4)`; qualified constructors like
`constructor ("vec.unit", ...)` are called as `vec.unit (...)`.

`addArray<Vec>` registers the array type it needs. When a symbol resolver
returns an array type instead, register it ahead of the compilation with
`addArrayType<Vec>()`, since a program only sees the types the context held
when it started compiling.

```
let v = vec (3, 4);
v.length + v.scaled (2).x + v.yx.x
```

Enumerations are registered with their values, written qualified (`cap.round`)
or bare (`round`) when the name isn't used by another symbol, by the symbol
resolver or by another enumeration. A
bare value shared by several enumerations is resolved to the type of the declared
output it is assigned to:

```cpp
enum class Cap { butt, round, square };

context.addEnum<Cap> ("cap", { { "butt", Cap::butt }, { "round", Cap::round }, { "square", Cap::square } });
context.declareOutput<Cap> ("strokeCap");   // strokeCap = hovered ? round : cap.butt;
```

Register all the types before the functions that use them. `yup_graphics`
registers `point`, `size`, `rect`, `line`, `color`, `transform`, `path` and `font` with
`addGraphicsExpressionTypes` - see [Graphics expressions](../graphics/expressions.md).

## Performance

Besides folding constants, sharing repeated sub-expressions and removing unused
code, the compiler fuses common pairs of instructions: `a * b + c` (and
`c - a * b`, `a * b - c`) on `float` and `double` becomes a single instruction,
as does a ternary whose condition is a numeric comparison used only there
(`x > 0 ? a : b`). Products and comparisons that are used more than once, or
assigned to an output, are kept separate.

A benchmark comparing the compiled expressions with `JavascriptEngine` and with
native C++ is part of the core tests, disabled by default:

```bash
GTEST_ALSO_RUN_DISABLED_TESTS=1 just test Release "*ExpressionBenchmark*" yup_expression
```
