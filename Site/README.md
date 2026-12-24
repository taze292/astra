# Website

The website has a landing page that takes a script apart as you scroll, a page that decompiles files, and the guides from the `Documentation` folder. The first two run Astra itself in the browser, compiled to WebAssembly.

## Try it on your computer

You need Python 3.11 or newer, and [Emscripten](https://emscripten.org/docs/getting_started/downloads.html) for WebAssembly.

```powershell
python Site/BuildWebAssembly.py --emsdk C:/Path/To/emsdk
python Site/BuildSite.py
python -m http.server 8000 --directory Artifacts/Site
```

Then open `http://localhost:8000`. Run `BuildWebAssembly.py` again after changing the C++ code, and `BuildSite.py` after changing a guide or anything in this folder. `BuildSite.py` also checks that no link leads nowhere, and gives changed files a new address, so nobody sees an old one from their browser's cache.

The font Satoshi may not be in this repository, so visitors load it from Fontshare. Without it, the pages use a font from the visitor's computer.

## Files

| File | Contents |
| --- | --- |
| `BuildSite.py` | Puts the website together. The list of guides is at the top |
| `Markdown.py` | Turns the guides into HTML |
| `BuildWebAssembly.py`, `WebAssembly/Bindings.cpp` | Astra for the browser |
| `Pages` | The HTML. Things like `@@VERSION@@` are filled in by `BuildSite.py` |
| `Scripts/App.js` | Colors for code, copy buttons, and the menu on phones. Every page uses it |
| `Scripts/GlyphField.js` | Draws thousands of characters with WebGL2 and moves them from one place to another |
| `Scripts/Formations.js` | Decides where the characters go: bytes, instructions, stars, or source |
| `Scripts/Word.js` | The big word made of bytes, and the source code hidden behind it |
| `Scripts/CodeTrail.js` | Decides which words of that code are visible, by following the mouse |
| `Scripts/Landing.js` | The landing page: follows the scroll position |
| `Scripts/Replay.js` | The recorded benchmark on the landing page |
| `Scripts/Astra.js` | Loads Astra, and passes a dropped file to the decompiler page |
| `Scripts/Decompile.js` | The page that decompiles files |
| `Styles/Base.css` | Colors for light and dark mode, buttons, the top bar, and code. The other files in `Styles` each belong to one page |
| `Assets/Data` | The sample script and the recorded benchmark |
| `Assets` | Logo, icons, and fonts |

## Data on the landing page

`Galaxy.luau` is the script that the landing page takes apart. After changing it, compile it again with `AstraCompile` from the `Developer Tools` folder. `1 1` leaves out the names of local variables, like Roblox does:

```powershell
AstraCompile Site/Assets/Data/Galaxy.luau Site/Assets/Data/Galaxy.luac 1 1
```

`Benchmark.json` is a recording of one run with 1,307 scripts. Every line has the number of instructions in a script, and after how many milliseconds it was done.

## Publish

GitHub Pages shows the `docs` folder of the `main` branch. GitHub requires that name, which is why it is lowercase. Don't change anything in there by hand, because the next build replaces it.

1. Build the website into that folder:

```powershell
python Site/BuildSite.py --output docs
```

2. Commit and push. GitHub updates the website a minute or two later.
