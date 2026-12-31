# Developer tools

Programs and scripts that help with working on Astra. None of them are needed to use it. `./Build.ps1` builds the programs together with everything else; they are in `Build/Release`. What the tools write goes to the `Artifacts` folder, which Git ignores.

## Try something

`AstraCompile` turns a Luau script into bytecode, with an optimization level and a debug level from 0 to 2:

```powershell
./Build/Release/AstraCompile.exe Examples/CaptureLifetimes.luau Test.luac 1 2
./Build/Release/astra.exe Test.luac
./Build/Release/astra.exe Test.luac --disassemble
```

`Examples/Classes.luau` shows Luau's new classes, and `Examples/Metatables.luau` the classic way with metatables. `AstraCompile` turns the new classes on by itself when a script needs them.

## Check many files

`AstraCorpus` decompiles every file of a folder, compiles the results again, and compares them with the originals. It also counts things that make code hard to read, such as `Value12`:

```powershell
./Build/Release/AstraCorpus.exe MyBytecodeFolder --out Artifacts/Corpus
```

## Try damaged files

`AstraDamage` damages valid bytecode in many different ways and counts how often Astra refuses it. The table shows which kind of damage is not noticed:

```powershell
./Build/Release/AstraDamage.exe MyBytecodeFolder --samples 100000
./Build/Release/AstraDamage.exe MyBytecodeFolder --check-valid
```

After changing a check in `Source/Bytecode`, run it with `--check-valid` first. No valid file may be refused, and scripts from Roblox differ a little from what `AstraCompile` writes, so use both.

## Try unusual jumps

`AstraScramble` makes random scripts, compiles them, and rearranges their jumps without changing what they do: moved blocks, extra jumps, tests that always give the same answer, code that never runs, and loops with several entries. It then decompiles the result, runs both versions, and compares every call, metamethod, result, and error:

```powershell
./Build/Release/AstraScramble.exe --samples 5000 --size 40 --out Artifacts/Scramble
./Build/Release/AstraScramble.exe --only 1234 --size 40
```

It also reports added code that is still in the output, and how much longer the output got. `--only` shows everything about one sample; use the same `--size` that found it.

## Measure

`AstraBenchmark` measures how long a file takes. `CompareBuilds.ps1` compares two versions of Astra: is the output the same, which one is faster, and how much memory do they use?

```powershell
./Build/Release/AstraBenchmark.exe Test.luac 100
./Build/Release/AstraBenchmark.exe Test.luac --batch
& "./Developer Tools/CompareBuilds.ps1" -OldBuild C:/OldAstra/Build/Release -Inputs Test.luac
```

## Compare with the original bytecode

The [Parity](Parity/README.md) folder checks, for every release of Luau, how often the output compiles back to exactly the same bytecode.

## Check inside of Roblox

Start Astra and run `Decompile.luau` before using these in an executor. None of them run the scripts of the game.

| File in `Roblox Checks` | What it does |
| --- | --- |
| `AuditScripts.luau` | Decompiles every client script of a game and checks that the results compile |
| `TestOptions.luau` | Tries many different options on a few scripts |
| `ExportCameraModule.luau` | Saves the bytecode of a long script to test with |
| `PrepareRobloxTest.ps1` | Makes `Artifacts/RobloxTest.luau`, which compares an example with its decompiled version |

## Make a release

1. Change the version in `CMakeLists.txt`.
2. Run `./Build.ps1 -Test`.
3. Run the packaging script. It needs Python for making `Decompile.luau` smaller:

```powershell
& "./Developer Tools/Packaging/PackageRelease.ps1"
```

The ZIP file is `Artifacts/Releases/v<version>/Astra-v<version>.zip`. It contains `astra.exe`, `Start.bat`, `Tools.bat`, `AstraTools.ps1`, and `Decompile.luau`.

If you change the logo in `Site/Assets/astra.svg`, run `Packaging/MakeIcon.ps1` to update the icon of the program.
