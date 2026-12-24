# Build from source

Most users can use the [prebuilt Windows release](https://github.com/taze292/astra/releases/latest). Build Astra yourself to change it, to use its C++ library, or to use the command line on another platform.

## Windows

1. Install [Visual Studio](https://visualstudio.microsoft.com/) 2022 or newer. In its installer, choose **Desktop development with C++**, and on the right also **C++ Clang tools for Windows**.
2. Get the source:

```powershell
git clone https://github.com/taze292/astra.git
cd astra
```

3. Build it:

```powershell
./Build.ps1
```

The program is `Build/Release/astra.exe`. Start it with `--serve`, and run [Decompile.luau](<../Roblox Scripts/Decompile.luau>) in your executor. The [installation guide](GettingStarted.md#install-the-bridge) explains how to use it.

You can also open the folder in Visual Studio, which understands `CMakeLists.txt` by itself.

## Tests

Most tests compile Luau code, decompile it, and check that the result still does the same. For that they need the [official Luau source code](https://github.com/luau-lang/luau) in a folder called `Luau`:

```powershell
git clone https://github.com/luau-lang/luau.git Luau
```

After that, this builds Astra and runs every test:

```powershell
./Build.ps1 -Test
```

If you have Luau's source code somewhere else already:

```powershell
./Build.ps1 -Test -LuauFolder C:/Path/To/Luau
```

Without it, only the opcode tests are built. The decompiler itself never needs it.

## Linux and macOS

Use CMake 3.25 or newer and a C++20 compiler:

```sh
cmake -S . -B Build -DCMAKE_BUILD_TYPE=Release
cmake --build Build --parallel
ctest --test-dir Build --output-on-failure
./Build/astra Input.luac -o Output.luau
```

The command line and the library work everywhere; the server for executors is only available on Windows. Add `-DASTRA_BUILD_TESTS=OFF` to the first command to leave out the tests and developer tools.

## When a build fails

- **The folder was made for a project in another place.** CMake remembers where it was used first. Delete the `Build` folder and try again.
- **ClangCL was not found.** Add *C++ Clang tools for Windows* in the Visual Studio Installer.
- **There are many errors.** Look at the first one. The others are often only a consequence of it.

## C++ integration

Link the `AstraDecompiler` target and include `<Astra/Decompiler.hpp>`. See [CLI and integrations](CommandLine.md#c-library) for a small example and the [options reference](Options.md) for settings.

## Change Astra

[How Astra works](HowItWorks.md) explains the source code, folder by folder, and where to look for a bug. The [developer tools](<../Developer Tools/README.md>) help to test, measure, and release it.
