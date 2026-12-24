# Introduction

Astra turns Luau bytecode into readable source. Use it through the Windows bridge, the command line, or the C++ library.

## Start here

- [Install Astra](GettingStarted.md) Download the release, start the server, and connect your executor.
- [Customize output](Customization.md) Choose names, comments, arrays, and spacing.
- [CLI and integrations](CommandLine.md) Work with bytecode files, batches, or the C++ library.
- [Options reference](Options.md) Find every setting, default, and processing limit.
- [Build from source](Building.md) Compile Astra or embed it in your own tools.
- [Troubleshooting](GettingStarted.md#troubleshooting) Fix connection errors, timeouts, and failed requests.

## Your first decompilation

After [installing the bridge](GettingStarted.md#install-the-bridge), pass a script with accessible bytecode:

```luau
local Source = decompile(SomeScript)
```

Change one request without changing your defaults:

```luau
local Source = decompile(SomeScript, {
    Casing = "Snake",
    IncludeHeader = false,
})
```

Astra reads bytecode; it does not execute the recovered source. Original comments, formatting, and stripped names cannot be recovered exactly.

## Need a hand?

Read the [troubleshooting guide](GettingStarted.md#troubleshooting), or [join Discord](https://discord.gg/taze).
