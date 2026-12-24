# Parity

The original text of a script cannot be recovered: comments, line breaks, and often names are not in the bytecode. But there is a strict test for everything else. If the output of Astra is compiled again, the result should be **the same bytecode**:

1. Compile a script.
2. Decompile it with the `parity` option, which keeps the output as close to the bytecode as possible.
3. Compile that, and compare the two files.

This is much harder than being correct. `local A = B; return A` and `return B` do the same, but use different registers. So a difference is not always a bug, but often a hint to one.

## Run it

Every release of Luau has its own compiler, so these are built first. That takes about a minute for each one, but only once:

```powershell
& "./Developer Tools/Parity/BuildCompilers.ps1" -Tags 0.747
& "./Developer Tools/Parity/RunParity.ps1" -Tags 0.747
```

`-Tags` can also be a list such as `0.735,0.747`, or `tier1` for the releases in which something changed, or `all`. The scripts are Luau's own tests; `-Corpus` adds folders with others. The results go to `Artifacts/Parity`:

- `Results.csv` has a row for each release and level.
- `Failures.tsv` in each folder has a line for each script that is different, with the first difference.

## What is compared

`CanonicalForm.cpp` leaves out two things, because they depend on the text of the script and not on what it does: line numbers, and the order of the string table. Everything else has to be the same: instructions, constants and their order, functions, parameters, upvalues, and names if there are any.

## Files

| File | Contents |
| --- | --- |
| `Parity.cpp` | The program `AstraParity`, which tests one release |
| `CanonicalForm.cpp` | Turns bytecode into the form that is compared |
| `LuauText.cpp` | Finds comments in the output; there should not be any |
| `CompileList.cpp` | The small program that is built with every release of Luau |
| `Data/LuauVersions.json` | Every release, with its opcodes and bytecode versions |
| `ListLuauVersions.ps1` | Updates that list. Run it after a new release of Luau |
| `BuildCompilers.ps1`, `RunParity.ps1` | See above |

## State

Whole scripts rarely pass, because a single different register anywhere is enough to fail. For Luau 0.747 and its own tests, 2 of 53 scripts pass at optimization 0 without names, 3 of 53 at the normal level, and 2 of 53 at the highest. The most common reasons, largest first:

1. **Names of functions.** `{ __eq = function() end }` becomes `function Table:__eq()`, which gives the function another name.
2. **Registers without debug names.** `A, B = B, A` is not recognized without them, and `A == 1 and B == 2` gets a variable of its own.
3. **Unusual loops.** Some scripts have loops with several exits that Astra cannot write without a state machine. These give an error.
4. **Vectors with four numbers.** No Luau constructor exists for them.
