# Scripting

Python bindings that expose YUP to scripts and tooling.

**Modules covered:** `yup_python`.

```{warning}
**Work in progress.** This area is still being written. Setup instructions and
API-surface documentation for the Python bindings are still to come.
```

## Topics

- **Bindings** - the pybind11-based bridge to YUP core and graphics types.
- **Embedding** - driving YUP from a Python host.
- [**GPU rendering from Python**](python-rhi.md) - what differs between the
  `yup_rhi` C++ API and its Python bindings.
- [**`.yui` interfaces from Python**](python-yui.md) - loading documents,
  actions, models written in Python and what differs from the C++ API.

## Running Python from C++

`ScriptEngine::runScript(codeOrFile, locals, globals)` looks up names in
`locals` first. Assignments go there unless declared `global`. The engine
imports configured modules into `globals`. Omit both dictionaries to share
definitions across runs, or pass the same dictionary twice for an isolated
namespace where functions can see top-level assignments.

Check `prepareScriptingHome()` for `nullptr` before constructing an engine.
Passing a null configuration selects the default interpreter. A forced install
stages the archive before replacing the library, so a failed extraction leaves
the previous runtime in place.

Properties backed by `yup::var` accept signed 64-bit integers and raise
`OverflowError` outside that range. Lists and tuples come back as lists,
including empty ones. `None` stays distinct from an empty list.

```{toctree}
:hidden:
:maxdepth: 2

python-rhi
python-yui
```
