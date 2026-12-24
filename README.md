<img src="Site/Assets/astra.svg" width="128" height="128" alt="Astra logo">

# Astra

**[Download](https://github.com/taze292/astra/releases/latest)** · [Documentation](https://taze292.github.io/astra/docs.html) · [Join Discord](https://discord.gg/taze)

A fast C++20 decompiler for Luau bytecode. Use Astra from a Roblox executor, on the command line, or as a C++ library. It recovers names, methods, shared variables, and compact tables, and you choose the comments and spacing.

[![Watch the Astra trailer on YouTube](Documentation/Images/Trailer.jpg)](https://www.youtube.com/watch?v=TUXZj_723Mo)

*The trailer has flashing lights.*

## Set up

1. Download the **Windows x64 ZIP** from the [latest release](https://github.com/taze292/astra/releases/latest) and extract it.
2. Run `Start.bat` and leave the server open. Minimize it to keep it in the notification area.
3. Execute the included `Decompile.luau` in your Roblox executor. To skip steps 2 and 3 in future, run `Tools.bat` to install the bridge into your executor's autoexec folder and start Astra at sign-in.
4. Call `decompile`:

```luau
local Source = decompile(SomeScript)
```

No build tools are needed. Your executor needs `getscriptbytecode`, and either `WebSocket.connect` or `request`. See [installation and troubleshooting](Documentation/GettingStarted.md).

## Customize

Change settings at any time:

```luau
getgenv().AstraOptions = {
    Casing = "Pascal",
    Naming = "Inferred",
    IncludeGcLocators = true,
    CompactArrays = true,
    IndentWidth = 4,
}

local Source = decompile(SomeScript, {
    Casing = "Snake",
    IncludeHeader = false,
})
```

Settings that you leave out keep their defaults, and settings of a single call are more important than the global table. [Customize names, comments, and spacing →](Documentation/Customization.md)

## Command line

```powershell
.\astra.exe Input.luac -o Output.luau
.\astra.exe --batch --jobs 4 --output-dir Output A.luac B.luac
```

Input is raw, decompressed Luau bytecode. Original comments, formatting, and removed names cannot be recovered. See [command line, batches, and C++](Documentation/CommandLine.md), [all options](Documentation/Options.md), and [compatibility](Documentation/CommandLine.md#compatibility).

## What is in this repository

| Folder | Contents |
| --- | --- |
| [Source](Source) | The decompiler, the server, and the command line, in C++ |
| [Roblox Scripts](<Roblox Scripts>) | What runs in the executor, and the setup menu |
| [Tests](Tests) | Everything that `./Build.ps1 -Test` checks |
| [Developer Tools](<Developer Tools/README.md>) | Programs for testing, measuring, and releasing Astra |
| [Documentation](Documentation/Introduction.md) | The guides, which are also on the website |
| [Site](Site/README.md) | The website |
| [Examples](Examples) | Small Luau scripts to try things with |

To change Astra, [build it from source](Documentation/Building.md) and read [how it works](Documentation/HowItWorks.md). Licenses of others are in the [third-party notices](Documentation/ThirdPartyNotices.md).
