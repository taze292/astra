#include "Arguments.hpp"

namespace Astra
{
const char *const HelpText = "Astra Luau decompiler " ASTRA_VERSION R"(
Usage: astra INPUT.luac [-o OUTPUT.luau] [options]
       astra --batch --output-dir FOLDER INPUT... [--jobs N] [options]
       astra --serve [--port N] [options]

One file
  -o, --output FILE              Write to a file instead of the console
  --disassemble                  List the bytecode instructions instead
  --stats                        Print timings and counts to stderr

Many files (--batch)
  --output-dir FOLDER            Where the results go
  --jobs N                       Files at the same time (0..32; 0 = automatic; default 1)
  --overwrite                    Replace results that already exist

Bridge for Roblox executors (--serve, Windows only)
  --port N                       Port to listen on (default 8877)
  --no-tray                      No notification-area icon or minimize-to-tray
  --own-window                   Reopen in a classic console window when this one cannot
                                 hide to the tray (Windows Terminal)

Names
  --casing pascal|camel|snake|preserve
  --naming inferred|debug|generic
  --no-type-names                Use ValueN for unnamed locals, not TableN or NumberN
  --no-preserve-function-names   Apply the casing to function names too
  --no-infer-members             Do not name locals after the members they hold
  --no-infer-calls               Do not name locals after services, modules, and constructors
  --local-prefix NAME            Prefix of unnamed locals (default Value)
  --argument-prefix NAME         Prefix of unnamed parameters (default Argument)

Comments
  --no-metadata                  No header, comments, or locators
  --no-header                    No header
  --no-lines                     No line comments above functions
  --no-upvalues                  No upvalue comments
  --no-upvalue-indexes           No numbers in upvalue comments
  --compact-upvalues true        Upvalue comments on one line
  --no-locators                  No filtergc or require lookups (also --no-filtergc)
  --no-gc-locators               No filtergc lookups
  --no-require-locators          No require lookups
  --filter-line Line|StartLine   Name of the line field in filtergc lookups
  --module-path EXPR             The module's Instance, used in require lookups

Layout
  --indent N                     Spaces per level (1..16; default 4)
  --use-tabs true                Indent with tabs
  --no-group-spacing             No blank lines between groups of statements
  --blank-lines-between-groups N Number of those blank lines (0..3; default 1)
  --no-space-inside-table-braces Write {Value}, not { Value }
  --no-compact-arrays            Write array keys such as [1] =

Reconstruction
  --encoding auto|plain|roblox   How opcodes are stored (default auto)
  --parity                       Output that compiles back to the same bytes; no comments
  --no-method-syntax             Write function Table.Name(self), not Table:Name()
  --no-undo-optimizations        Keep functions and loops that the compiler copied
  --no-native-captures           Use tables for upvalues that change
  --vector-constructor PATH      Function that makes vectors (default Vector3.new)
  --no-simplify-control-flow     Keep dead code and flattened control flow as in the bytecode
  --optimization-passes N        Cleanup passes (0..8; default 5)
  --fallback true                Allow a state machine when control flow cannot be recovered
  --state-machine                Always write state machines, for diagnosing problems
  --legacy-class-opcodes true    Read version 100 bytecode from Luau 0.732 to 0.734
  --no-strict-checks             Accept bytecode that Luau's compiler would not write

Limits
  --max-input-bytes N            Input size (1..268435456)
  --max-output-bytes N           Output size (1..268435456)
  --max-analysis-cells N         Work per function (1..64000000)
  --max-analysis-work N          Work per file (1..256000000; default 128000000)
  --max-nesting N                Functions inside functions (1..128)

  --low-memory                   Use less memory, but run a bit slower
  -h, --help                     Print this text
  -v, --version                  Print the version

On/off options also accept true or false, as in --header false.
Documentation/Options.md explains every option.
)";
}
