# How Astra works

This page explains the source code of Astra. Read it before you change something for the first time.

## The way of a script

Luau does not run your source code. It first compiles it to **bytecode**: a list of simple instructions for a machine that has numbered **registers** instead of variables. This function:

```luau
local function Double(Amount)
    if Amount > 100 then
        return 100
    end
    return Amount * 2
end
```

becomes this. (`astra.exe --disassemble` shows it for any file; this is a shorter version.)

```text
0  LOADN        R1 = 100
1  JUMPIFNOTLT  if not (R1 < R0), continue at 5
3  LOADN        R1 = 100
4  RETURN       R1
5  MULK         R1 = R0 * 2
6  RETURN       R1
```

The names of the variables, the `if`, and the line breaks are gone. Astra has to find out what they were. It does that in steps, and **each step has its own folder in `Source`**:

| Step | Folder | What happens |
| --- | --- | --- |
| 1 | `Bytecode` | Reads the bytes of the file, turns them into lists of instructions and constants, and refuses everything that Luau's compiler could not have written (the files ending in `Checks.cpp`). |
| 2 | `Analysis` | Puts shuffled instructions back in a normal order, and finds out which one can run after which other one (the *control flow*). |
| 3 | `Optimizations` | Finds functions and loops that the compiler copied to make the script faster, and turns the copies back into calls and loops. |
| 4 | `Reconstruction` | Turns registers into variables, instructions into statements, and jumps into `if`, `while`, and `for`. |
| 5 | `Cleanup` | Makes the statements look like a person wrote them. For example, `local A = 2; return A` becomes `return 2`. |
| 6 | `Output` | Chooses the names of the variables and writes the source with comments and indentation. |

The other folders support these steps:

| Folder | What is in it |
| --- | --- |
| `Public` | The header file for other programs that use Astra. |
| `Interface` | The functions of that header: `Decompile`, `DecompileBatch`, and the options. **Start reading in `Interface/Decompile.cpp`**; it is short and shows all of the steps. |
| `Luau Text` | Everything about the Luau language as text: quoting strings, simplifying `not (A == B)`, formatting tables. |
| `Bridge` | The server that executors connect to. |
| `Command Line` | `astra.exe`: arguments, files, and `--help`. |
| `Memory` | Where `astra.exe` gets its memory from: the fast way, or the one that needs less. |

`docs`, next to `Source`, is the finished website. A script makes it, so never change it by hand; `Site` is where the website is written.

`Third Party/Mimalloc` is not part of Astra. It is the memory manager by Microsoft that makes the fast way fast.

## How jumps become loops

Luau has no `goto`, so every jump must become an `if`, a loop, a `break`, or a `continue`. Astra tries this in order:

1. **`Analysis/CodeLayout.cpp`** looks for functions with an order that the Luau compiler never writes, for example because an obfuscator moved the instructions. It removes branches that can never run (`KnownBranches.cpp`), puts equal blocks together (`SameBlocks.cpp`), and sorts the rest. Normal functions are not touched. Such files usually need `--no-strict-checks`, because Astra refuses them otherwise.
2. **`Analysis/ControlFlowSimplifier.cpp`** only runs with the `SimplifyControlFlow` option. It follows known values (`KnownValues.cpp`) to remove branches that can never run, and removes values that nothing reads (`UnreadValues.cpp`). `FlattenedLoops.cpp` replaces the jumps through a loop with numbered steps by jumps to the next step.
3. **`Reconstruction/RegionBuilder.cpp`** reads the instructions from top to bottom. This works for everything that the compiler writes, and gives the nicest source.
4. **`Reconstruction/GraphBuilder.cpp`** only runs when step 3 gives up. It ignores the order of the instructions and only looks at which block can run after which. Where a jump does not fit, it adds a variable such as `ShouldSkip` or `ShouldContinue`. A loop that can be entered in several places gets a variable called `NextStep`. A `for` loop that other code jumps into becomes a `while` loop, which first runs an empty `for` with the same values so that wrong values still raise the same errors.

A jump that never happens can still mislead these steps, so a loop only ends where code that runs says so. In functions with an unusual order, Astra also uses what a test tells about a value: after `if not A then return end`, a second test of `A` has only one answer. Normal functions keep such tests, because a person wrote them.

If all of them give up, the result is an error, or a state machine with the `AllowFallback` option.

## How copied code becomes calls and loops

With the setting `-O2`, which Roblox uses for some scripts, the compiler writes short local functions right where they are called (*inlining*), and repeats the body of short loops (*unrolling*). `Source/Optimizations` undoes this in the list of instructions, so the later steps never see it:

1. **`InlinedCalls.cpp`** looks for places that could be a copy of a local function. **`FunctionMatcher.cpp`** then runs the function and the copy side by side, with symbols instead of real values. Both must do the same operations, with the same values, in the same order, and leave the same results behind. If anything is different or unclear, the code stays as it is.
2. **`UnrolledLoops.cpp`** looks for a piece of code that repeats, where only numbers change, and always by the same amount.
3. Both run again, because a loop can contain a call and a function can contain a loop.

The line numbers of the copies help: the compiler keeps the ones of the original function.

## Words that are used a lot

- **Prototype** (`Proto` in variable names): one function, as it is stored in the bytecode. Every script has at least one, its main function.
- **Node**: the number of an instruction in the list `Proto.Instructions`.
- **Pc** ("program counter"): the position of an instruction in the bytecode. Some instructions are longer than others, so this is not the same as the node.
- **Upvalue** and **capture**: a variable of an outer function that an inner function uses.
- **Placeholder**: names are chosen at the very end, so until then the source contains special marks instead of them. `Placeholders.hpp` explains what they look like.
- **State machine**: a loop with one `if` for each block of instructions. It is ugly, but works for any jumps at all. Astra only uses it with the `AllowFallback` option.

## Where to look

| You want to... | Look at |
| --- | --- |
| fix a wrong operator, or missing or useless parentheses | `Luau Text/ExpressionText.cpp`, `Luau Text/ExpressionSimplifier.cpp` |
| fix one kind of instruction | `Reconstruction/InstructionTranslator.cpp` |
| fix an `if` or a loop with the wrong shape | `Reconstruction/RegionBuilder.cpp`, `Reconstruction/ConditionBuilder.cpp` |
| fix a function with unusual jumps | `Analysis/CodeLayout.cpp`, `Reconstruction/GraphBuilder.cpp` |
| fix dead code or a flattened loop | `Analysis/ControlFlowSimplifier.cpp`, `Analysis/KnownValues.cpp`, `Analysis/UnreadValues.cpp`, `Analysis/FlattenedLoops.cpp`, `Cleanup/UnusedCode.cpp` |
| fix a call or a loop that the compiler copied | `Optimizations/FunctionMatcher.cpp`, `Optimizations/UnrolledLoops.cpp` |
| fix an `and`, an `or`, or an `if` expression | `Reconstruction/ValueBuilder.cpp`, `Reconstruction/DecisionGraph.cpp` |
| fix a `class` or its members | `Reconstruction/ClassTranslator.cpp`; `Reconstruction/ClassMembers.cpp` finds the methods and names private members |
| fix the items of a table | `Cleanup/TableFolder.cpp` |
| fix a variable that is declared in the wrong place | `Cleanup/VariableScopes.cpp`, `Output/Declarations.cpp` |
| change what happens to functions with too many variables | `Cleanup/LocalLimiter.cpp` |
| get better variable names | `Reconstruction/NameHints.cpp` and `Reconstruction/NameCollector.cpp` find ideas, `Reconstruction/NameEvidence.cpp` picks the best one, `Output/NameAssigner.cpp` makes sure that it is free |
| name what a Roblox event passes to its function | `Reconstruction/KnownNames.cpp` |
| move or remove blank lines | `Output/StatementSpacing.cpp` |
| break long lines in other places | `Output/StatementWriter.cpp`, `Luau Text/TableLayout.cpp` |
| change the comments above functions | `Reconstruction/ClosureTranslator.cpp` |
| support a new opcode of Luau | `Bytecode/Opcodes.hpp`, and then follow the errors of the opcode tests |
| add an option | [Add an option](#add-an-option) below |

## Fix a bug, step by step

1. Write the smallest Luau script that shows the bug, for example `Bug.luau`.
2. Compile it, and look at the instructions and at the result:

```powershell
./Build/Release/AstraCompile.exe Bug.luau Bug.luac
./Build/Release/astra.exe Bug.luac --disassemble
./Build/Release/astra.exe Bug.luac
```

3. Add the script as a test in `Tests/RegressionTests.cpp`. It should fail now.
4. Fix the bug. In Visual Studio, set a breakpoint and start `AstraTests` with the argument `Regressions`.
5. Run every test with `./Build.ps1 -Test`. A fix often changes more than you expect.

`--optimization-passes 0` turns the cleanup off. If the bug is still there, it comes from one of the earlier steps.

## Add an option

1. Add a field to `Options` in `Public/Astra/Decompiler.hpp`.
2. Add a row to `OptionTable` in `Interface/Options.cpp`, and a check to `ValidateOptions` if not every value is allowed.
3. Add it to `Command Line/HelpText.cpp`. If it is true or false, also to `OnOffOptions` in `Command Line/Arguments.cpp`.
4. Add it to `DefaultOptions` in `Roblox Scripts/Decompile.luau`.
5. Describe it in `Documentation/Options.md`.

## Style

- Names use PascalCase and whole words: `ParameterCount`, not `nparams`.
- Names that answer a yes-or-no question start with `Is`, `Has`, or `Use`.
- The only comments are headings such as `// Loops`. They separate the parts of a file that do different things.
- Files that are not code, such as icons and data, are in a folder of their own, for example `Command Line/Resources`.
- `.clang-format` has the rules for spaces and line breaks. Visual Studio uses it when you press **Ctrl+K, Ctrl+D**.
