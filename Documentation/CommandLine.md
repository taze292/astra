# CLI and integrations

Run these commands from the extracted release folder. If you built Astra yourself, use your build's executable path instead.

## Another local port

To use a different local port:

```powershell
.\astra.exe --serve --port 9000
```

Before installing the bridge:

```luau
getgenv().AstraConfig = {
    Url = "ws://127.0.0.1:9000/decompile",
}
```

## Individual bytecode files

```powershell
.\astra.exe input.luac -o output.luau
.\astra.exe input.luac --casing snake --no-header -o output.luau
.\astra.exe input.luac --stats -o output.luau
.\astra.exe input.luac --disassemble -o instructions.asm
.\astra.exe --help
```

Input must be raw, decompressed serialized Luau bytecode. Source files, hex/base64 text, encrypted assets, and machine code are not accepted. Automatic decoding validates the instruction stream; `--encoding plain` and `--encoding roblox` select an encoding explicitly.

CLI options use kebab-case names. Boolean settings take `true` or `false`; `--no-key` disables them. The [reference](Options.md) maps every CLI option to its PascalCase Luau/C++ field.

## Batches

```powershell
.\astra.exe --batch --jobs 4 --output-dir output a.luac b.luac
```

Batch workers process independent files concurrently. Results retain input order, and one failed file does not discard successful results. Existing outputs require `--overwrite`; filename collisions are rejected. `--jobs 0` selects up to eight hardware threads; explicit worker counts are capped at 32.

## C++ library

Link `AstraDecompiler` and include its public header:

```cpp
#include <Astra/Decompiler.hpp>

Astra::Options Settings;
Settings.Casing = Astra::VariableCase::Snake;
Settings.IncludeHeader = false;

auto Result = Astra::Decompile(Bytecode, Settings);
auto Source = Result.Source;
```

`Bytecode` is a `std::string_view` containing serialized bytes. Invalid input or settings throw `Astra::Error`. `DecompileBatch` returns ordered results with individual failures; input storage must remain alive until it returns. See the [API reference and batch details](Options.md#cli-and-batch-controls).

## Compatibility

Astra reads serialized Luau versions 1–14, type metadata 1–3, and the experimental version-100 envelope. That is the output of every Luau release from 0.501 through 0.751 (the newest release as of 2026-12-23) and `master`; [LuauVersions.json](<../Developer Tools/Parity/Data/LuauVersions.json>) lists each release with its bytecode range. Version-100 bytecode from Luau 0.732–0.734 needs `legacy-class-opcodes=true`. Bytecode v1–2 legacy opcodes (`FORGLOOP_NEXT`, `FORGLOOP_INEXT`, `JUMPIFEQK`, `JUMPIFNOTEQK`) are translated to their current forms.

Luau's experimental classes come back as `class` blocks with their fields, methods, constructors, inheritance and private members. Bytecode does not store the names of private fields, so Astra picks them from getters, setters and constructors, or writes `_Field1`. Compiling the result needs a Luau that has classes turned on.

For byte-parity testing, `parity=true` (`--parity`) writes output with no header, comments, or locators, meant to recompile to the original bytecode. The [parity check](<../Developer Tools/Parity/README.md>) compares the two, and ignores line numbers and the order of the string table.

Original comments, formatting, stripped identifiers, and source types are not recoverable exactly. Unsupported bytecode, invalid metadata, and exceeded processing limits are reported as errors. `AllowFallback=false` is the default: a reconstruction failure returns an error instead of an inserted state machine. Developers can explicitly enable fallback for diagnosis. `--stats` reports the number of fallback functions.

Astra refuses bytecode that Luau's compiler could not have written. This finds most damaged files, but not all: a changed number or a changed letter in a text is still valid bytecode. `--no-strict-checks` turns these checks off for bytecode that was made by hand or by another program, such as an obfuscator that shuffled the instructions.

Debug-stack inspection, closure identity, environment manipulation, and undefined table-order/length behavior are outside the equivalence guarantee. Review recovered code before relying on its behavior.
