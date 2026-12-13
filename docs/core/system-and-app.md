# System & Application

`yup_core` exposes platform information, unique identifiers, command-line
application scaffolding, runtime permissions, and the cross-platform macros that
keep the rest of the framework portable.

## SystemStats

`SystemStats` is a collection of static queries about the host machine, OS, and
process.

```cpp
String os      = SystemStats::getOperatingSystemName();
String osVer   = SystemStats::getOperatingSystemVersionString();
bool   is64    = SystemStats::isOperatingSystem64Bit();

int    cpus    = SystemStats::getNumCpus();
int    physical= SystemStats::getNumPhysicalCpus();
int    mhz     = SystemStats::getCpuSpeedInMegahertz();

String user    = SystemStats::getLogonName();
String machine = SystemStats::getComputerName();
String device  = SystemStats::getDeviceDescription();
String yup     = SystemStats::getYUPVersion();

String path    = SystemStats::getEnvironmentVariable ("PATH", {});
```

`isOperatingSystem64Bit()` reports the bitness of the OS, not of the build, so a
32-bit binary on a 64-bit OS returns true. On WebAssembly it is a best-effort guess
about the host.

`getUniqueDeviceID()` returns a stable per-device identifier, and the
language/region getters (`getUserLanguage`, `getUserRegion`, `getDisplayLanguage`)
support localization.

## Uuid

`Uuid` generates and parses RFC-4122 universally-unique identifiers.

```cpp
Uuid id;                              // random UUID
String s      = id.toString();        // 32 hex chars
String dashed = id.toDashedString();  // 8-4-4-4-12
bool   empty  = id.isNull();

Uuid parsed ("550e8400e29b41d4a716446655440000");
```

## Hashing

`SHA256` calculates the SHA-256 hash of a block of data, a stream or a file, and
gives it as 32 raw bytes or as a 64-digit hex string.

```cpp
SHA256 fromText (String ("hello").toUTF8());
SHA256 fromData (data, numBytes);
SHA256 fromFile (File ("/path/to/archive.zip"));   // all zeros if it can't be opened

String hex = fromFile.toHexString();
Span<const uint8> raw = fromFile.getRawData();
```

`SHA1` has the same interface. Keep it for formats and identifiers that require
it, such as version 5 `Uuid`s (`Uuid::fromSHA1`), and use `SHA256` to verify
that data is what it should be.

## ConsoleApplication

`ConsoleApplication` builds command-line tools with sub-commands, help, and
version output - the same scaffolding the YUP command-line examples use.

```cpp
int main (int argc, char* argv[])
{
    ConsoleApplication app;
    app.addHelpCommand ("--help|-h", "Usage:", true);
    app.addVersionCommand ("--version|-v", "MyTool 1.0");

    app.addCommand ({ "--convert",
                      "--convert <in> <out>",
                      "Convert a file",
                      "Longer help text",
                      [] (const ArgumentList& args) { /* ... */ } });

    return app.findAndRunCommand (argc, argv);
}
```

The `ArgumentList` passed to each command finds options and their values. A
value is assigned (`--out=a.wav`) or follows the option (`--out a.wav`), and an
option can take several (`--inputs a.wav b.wav`) or be repeated. Values run
until the next option, negative numbers count as values, and a lone `--` ends
the options. Short options match exactly and are never grouped: `-i` matches
`-i`, not `-abi` or `-I/include/path`.

```cpp
[] (const ArgumentList& args)
{
    auto inputs = args.getValuesForOption ("--inputs|-i");   // StringArray
    auto name = args.getValueForOption ("--name");          // std::optional<String>
    auto gain = args.getDoubleValueForOption ("--gain", 0.0);
    auto verbose = args.getBoolValueForOption ("--verbose", false);

    auto output = args.tryGetFileForOption ("--out");        // ResultValue<File>
    if (output.failed())
        ConsoleApplication::fail (output.getErrorMessage());
}
```

The `get...FileForOption` variants without `try` call `ConsoleApplication::fail`
themselves.

```{seealso}
For GUI applications, use `YUPApplication` and `START_YUP_APPLICATION` from
`yup_events`/`yup_gui` instead - see [Getting Started](../getting-started/index.md).
```

## RuntimePermissions

On mobile platforms, gate access to protected resources (microphone, storage,
etc.) behind `RuntimePermissions`.

```cpp
if (RuntimePermissions::isRequired (RuntimePermissions::recordAudio)
    && ! RuntimePermissions::isGranted (RuntimePermissions::recordAudio))
{
    RuntimePermissions::request (RuntimePermissions::recordAudio,
                                 [] (bool granted) { if (granted) startRecording(); });
}
```

On desktop platforms permissions are generally not required, so `isRequired`
returns false.

## Platform detection

`yup_core` defines a consistent set of preprocessor macros for conditional
compilation. Prefer these over ad-hoc checks:

```cpp
#if YUP_WINDOWS
#elif YUP_MAC
#elif YUP_IOS
#elif YUP_LINUX
#elif YUP_ANDROID
#elif YUP_WASM
#endif

#if YUP_DESKTOP   // Windows / macOS / Linux
#if YUP_MOBILE    // Android / iOS
```

These live in `system/yup_TargetPlatform.h`, alongside `yup_CompilerSupport.h`
(feature detection) and `yup_PlatformDefs.h` (`jassert`, `YUP_DBG`, and other core
macros).

## Other utilities

- **`ScopeGuard`** - run a lambda on scope exit (RAII cleanup without a custom
  class).
- **`Uuid`**, **`WindowsRegistry`** (Windows-only registry access).
- **`FlagSet`** / **`EnumHelpers`** - type-safe bitmask flags over enums.
- **`Functional`** / **`MetaProgramming`** - small function and template helpers.

```cpp
auto guard = ScopeGuard { [&] { cleanup(); } };   // runs at scope exit
```

## See also

- [Results & error handling](results-and-errors.md) - `Result` and assertions.
- [Getting Started](../getting-started/index.md) - GUI application entry points.
- [Build System](../build-system/index.md) - platform build configuration.
