# Third-party notices

## Luau

Astra's list of opcodes and bytecode constants follows the definitions in [luau-lang/luau](https://github.com/luau-lang/luau), and its reader was written by studying Luau's serializer and VM. The tests and some developer tools link Luau's libraries, from a separate copy of its source code that is not part of this repository. The decompiler itself contains no code of Luau.

Luau is distributed under the MIT license. Its license notice is retained in [Licenses/Luau.txt](Licenses/Luau.txt). Astra's parser, dataflow analysis, source reconstruction, CLI, and test harness are implemented in this repository.

## mimalloc

`astra.exe` contains [mimalloc](https://github.com/microsoft/mimalloc) 3.6.1, a memory manager by Microsoft. Its source code is in `Third Party/Mimalloc`. The copy comes from Emscripten, which made a few small changes for WebAssembly, and the files that only WebAssembly needs were left out.

mimalloc is distributed under the MIT license. Its license notice is retained in `Third Party/Mimalloc/LICENSE`, and every release contains it.

## Website fonts

The website uses Satoshi by Indian Type Foundry. Browsers load it directly from Fontshare, and its font files are not distributed in this repository. The package license is retained in `Site/Assets/Fonts/Fontshare-LICENSE.txt`; source URLs are recorded in `Site/Assets/Fonts/SOURCES.txt`.

JetBrains Mono is bundled for code text from the [official JetBrains repository](https://github.com/JetBrains/JetBrainsMono). Its OFL-1.1 notice is retained in `Site/Assets/Fonts/JetBrainsMono-OFL.txt`.

## Website icons

The GitHub and Discord icons on the website are from [Simple Icons](https://simpleicons.org), which are available under CC0.
