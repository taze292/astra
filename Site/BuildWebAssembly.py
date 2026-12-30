#!/usr/bin/env python3
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import sys


ProjectFolder = Path(__file__).resolve().parent.parent
SourceFolders = ("Public", "Interface", "Bytecode", "Analysis", "Optimizations", "Luau Text", "Reconstruction", "Cleanup", "Output")
CompilerFlags = ("-std=c++20", "-O2", "-fwasm-exceptions", "-DNDEBUG")
LinkerFlags = (
    "-lembind", "-sMODULARIZE=1", "-sEXPORT_ES6=1", "-sEXPORT_NAME=createAstra", "-sENVIRONMENT=web",
    "-sALLOW_MEMORY_GROWTH=1", "-sSTACK_SIZE=8MB",
)


def FindCompiler(Emsdk: Path | None) -> str:
    os.environ.setdefault("EMSDK_PYTHON", sys.executable)
    if Emsdk:
        os.environ.setdefault("EM_CONFIG", str(Emsdk / ".emscripten"))
        for Name in ("em++.exe", "em++.bat", "em++"):
            Candidate = Emsdk / "upstream" / "emscripten" / Name
            if Candidate.is_file():
                return str(Candidate)
    Found = shutil.which("em++")
    if not Found:
        sys.exit("em++ was not found. Install Emscripten, or use --emsdk.")
    return Found


def Main() -> None:
    Parser = argparse.ArgumentParser(description="Compiles Astra to WebAssembly with Emscripten, for the website.")
    Parser.add_argument("--emsdk", type=Path, help="the folder of Emscripten")
    Parser.add_argument("--output", type=Path, default=ProjectFolder / "Artifacts" / "WebAssembly")
    Arguments = Parser.parse_args()
    Compiler = FindCompiler(Arguments.emsdk)
    Output = Arguments.output.resolve()
    ObjectFolder = Output / "Objects"
    ObjectFolder.mkdir(parents=True, exist_ok=True)

    Folders = [ProjectFolder / "Source" / Name for Name in SourceFolders]
    Sources = [File for Folder in Folders for File in sorted(Folder.glob("*.cpp"))]
    Sources.append(ProjectFolder / "Site" / "WebAssembly" / "Bindings.cpp")
    Includes = [f"-I{Folder}" for Folder in Folders]

    def Compile(Source: Path) -> str:
        Object = str(ObjectFolder / f"{Source.stem}.o")
        subprocess.run([Compiler, "-c", str(Source), "-o", Object, *CompilerFlags, *Includes], check=True)
        return Object

    with ThreadPoolExecutor(max_workers=os.cpu_count()) as Workers:
        Objects = list(Workers.map(Compile, Sources))
    subprocess.run([Compiler, *Objects, *CompilerFlags, *LinkerFlags, "-o", str(Output / "astra.js")], check=True)
    for Name in ("astra.js", "astra.wasm"):
        print(f"{Name}: {(Output / Name).stat().st_size:,} bytes")


if __name__ == "__main__":
    Main()
