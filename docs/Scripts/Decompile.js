import { LoadAstra, TakeFile } from "./Astra.js?v=2c80dac6";
import { CodeTrail } from "./CodeTrail.js?v=2c80dac6";
import { MakeSky, MakeSourceText, ReadColors, Spread } from "./Formations.js?v=2c80dac6";
import { GlyphField, Heat } from "./GlyphField.js?v=2c80dac6";
import { LoadTitleFont, MakeWord } from "./Word.js?v=2c80dac6";

const MaxFileBytes = 64 * 1024 * 1024;
const MaxColoredLength = 400000;
const ArrivalSeconds = 1.1;

const Find = (Id) => document.getElementById(Id);
const Page = Find("content");
const Word = Find("word");
const Status = Find("status");
const Output = Find("output");
const Stats = Find("stats");
const FileInput = Find("file");
const CopyButton = Find("copy");
const SaveButton = Find("save");
const Views = { Source: Find("view-source"), Instructions: Find("view-instructions") };
const OptionInputs = [Find("encoding"), Find("naming"), Find("casing"), Find("metadata")];
const WantsLessMotion = matchMedia("(prefers-reduced-motion: reduce)");

let Astra = null;
let Bytecode = null;
let FileName = "output.luac";
let View = "Source";

// Decompiling

function ReadOptions() {
    const Options = {};
    for (const Input of OptionInputs) {
        Options[Input.id] = Input.type === "checkbox" ? String(Input.checked) : Input.value;
    }
    return Options;
}

function Describe(Result, Milliseconds) {
    if (!Result.Succeeded) return `Astra could not read this file: ${Result.Error}`;
    const Time = `${Milliseconds.toFixed(Milliseconds < 10 ? 1 : 0)} ms`;
    if (View === "Instructions") return `${Bytecode.length.toLocaleString("en-US")} bytes, listed in ${Time}`;
    const Functions = `${Result.FunctionCount} function${Result.FunctionCount === 1 ? "" : "s"}`;
    return `${Functions} in ${Time}, bytecode version ${Result.BytecodeVersion}, ${Result.Encoding} encoding`;
}

function ShowResult() {
    const Start = performance.now();
    const Result = View === "Source" ? Astra.Decompile(Bytecode, ReadOptions()) : Astra.Disassemble(Bytecode, ReadOptions());
    const Milliseconds = Result.Milliseconds ?? performance.now() - Start;
    const Text = Result.Succeeded ? Result.Source.trimEnd() : "";
    Output.textContent = Text;
    if (View === "Source" && Text.length < MaxColoredLength) window.HighlightLuau(Output);
    Find("numbers").textContent = Array.from({ length: Text.split("\n").length }, (_, Index) => Index + 1).join("\n");
    Stats.textContent = Describe(Result, Milliseconds);
    Stats.classList.toggle("error", !Result.Succeeded);
    CopyButton.disabled = SaveButton.disabled = !Text;
}

// The word that turns into the source

let Field = null;
let Sheet = null;
const Hidden = { Bytes: null, Source: "" };
const PullCenter = { X: 0, Y: 0 };
const Trail = new CodeTrail(Page);
let GlyphCount = 0;
let ArrivalStart = null;
let Pull = 0;
let PreviousTime = 0;
let IsDrawing = false;

function ArrangeWord() {
    if (!Field || !Hidden.Bytes || Find("opener").hidden) return;
    const Colors = ReadColors();
    Field.Resize();
    Field.SetFont(14);
    const WordShape = MakeWord(Word, Page.getBoundingClientRect(), Field, Hidden, Colors);
    Sheet = WordShape.Sheet;
    GlyphCount = Math.max(WordShape.Glyphs.length, 2600);
    Field.SetFormation("Code", Spread(WordShape.Code, WordShape.Code.length));
    Field.SetFormation("Sky", Spread(MakeSky(200, Field.Width, Field.Height, Colors), 200));
    Field.SetFormation("Word", Spread(WordShape.Glyphs, GlyphCount));
}

function DrawFrame(Now) {
    const Step = Math.min(0.1, (Now - PreviousTime) / 1000);
    const Seconds = Now / 1000;
    PreviousTime = Now;
    const Progress = ArrivalStart === null ? 0 : Math.max(0, Now - ArrivalStart) / 1000 / ArrivalSeconds;
    Field.Clear();
    if (Progress >= 1) {
        Page.classList.remove("arriving");
        IsDrawing = false;
        return;
    }
    const Follow = Math.min(1, Step * 10);
    const IsDragging = Page.classList.contains("dragging");
    Pull += ((IsDragging ? 0.5 : 0) - Pull) * Follow;
    const IsWaiting = Progress === 0;
    Trail.SetSheet(IsWaiting ? Sheet : null);
    Trail.Move(Seconds, ArrivalStart === null && !WantsLessMotion.matches);
    const HeatStrength = IsWaiting && Trail.IsVisible ? 1 : 0;
    if (HeatStrength > 0) Field.SetHeat(Trail.Values, Sheet);
    if (IsWaiting) Field.Draw("Sky", "Sky", { Seconds, Twinkle: WantsLessMotion.matches ? 0 : 0.6 });
    Field.Draw("Word", ArrivalStart === null ? "Word" : "Source", {
        Progress, Seconds, Pull, PullCenter, Swirl: 0.3, MaskBefore: 1,
        HeatStrength, HeatUse: HeatStrength > 0 ? Heat.HidesGlyphs : Heat.Ignored,
    });
    if (HeatStrength > 0) Field.Draw("Code", "Code", { HeatStrength, HeatUse: Heat.ShowsGlyphs, MaskBefore: 1 });
    requestAnimationFrame(DrawFrame);
}

function StartDrawing() {
    if (IsDrawing || !Field) return;
    IsDrawing = true;
    requestAnimationFrame(DrawFrame);
}

function FlyIntoSource() {
    if (!Field || WantsLessMotion.matches || !Output.textContent) return;
    const Source = MakeSourceText(Output, Page.getBoundingClientRect(), ReadColors());
    if (!Source.length) return;
    Field.SetFormation("Source", Spread(Source, GlyphCount));
    Page.classList.add("arriving");
    ArrivalStart = performance.now();
    StartDrawing();
}

// Opening a file

function OpenBytes(Bytes, Name) {
    const IsFirst = !Find("opener").hidden;
    Bytecode = Bytes;
    FileName = Name;
    if (!Astra) {
        Status.textContent = `${Name} opens as soon as the decompiler has loaded.`;
        return;
    }
    if (IsFirst) {
        if (Bytes.length) Hidden.Bytes = Bytes;
        ArrangeWord();
    }
    Find("file-name").textContent = Name;
    Find("opener").hidden = true;
    Find("workspace").hidden = false;
    ShowResult();
    Find("sheet").scrollTo(0, 0);
    if (IsFirst) FlyIntoSource();
    if (!Page.classList.contains("arriving")) ArrivalStart = 0;
}

async function OpenFile(File) {
    if (!File) return;
    if (File.size > MaxFileBytes) {
        const Message = `${File.name} is larger than the 64 MB limit.`;
        Status.textContent = Message;
        Stats.textContent = Message;
        return;
    }
    OpenBytes(new Uint8Array(await File.arrayBuffer()), File.name);
}

for (const Id of ["choose", "another"]) Find(Id).addEventListener("click", () => FileInput.click());
FileInput.addEventListener("change", () => {
    OpenFile(FileInput.files[0]);
    FileInput.value = "";
});
Find("sample").addEventListener("click", async () => {
    const Response = await fetch("Assets/Data/Galaxy.luac?v=2c80dac6");
    OpenBytes(new Uint8Array(await Response.arrayBuffer()), "Galaxy.luac");
});

let DragDepth = 0;
function SetDragging(Change) {
    DragDepth = Change === 0 ? 0 : Math.max(0, DragDepth + Change);
    Page.classList.toggle("dragging", DragDepth > 0);
}
addEventListener("dragenter", (Event) => {
    Event.preventDefault();
    SetDragging(1);
});
addEventListener("dragleave", () => SetDragging(-1));
addEventListener("dragover", (Event) => {
    Event.preventDefault();
    const Bounds = Page.getBoundingClientRect();
    [PullCenter.X, PullCenter.Y] = [Event.clientX - Bounds.left, Event.clientY - Bounds.top];
});
addEventListener("drop", (Event) => {
    Event.preventDefault();
    SetDragging(0);
    OpenFile(Event.dataTransfer.files[0]);
});

// Buttons and options

for (const [Name, Button] of Object.entries(Views)) {
    Button.addEventListener("click", () => {
        View = Name;
        for (const Other of Object.values(Views)) Other.setAttribute("aria-pressed", String(Other === Button));
        ShowResult();
    });
}
for (const Input of OptionInputs) Input.addEventListener("change", ShowResult);

CopyButton.addEventListener("click", () => window.CopyText(CopyButton, Output.textContent));
SaveButton.addEventListener("click", () => {
    const Link = document.createElement("a");
    Link.href = URL.createObjectURL(new Blob([Output.textContent], { type: "text/plain" }));
    Link.download = `${FileName.replace(/\.[^.]+$/, "") || "output"}.${View === "Source" ? "luau" : "txt"}`;
    Link.click();
    setTimeout(() => URL.revokeObjectURL(Link.href), 1000);
});

// Starting

async function StartField() {
    const [Bytes, Source] = await Promise.all([
        fetch("Assets/Data/Galaxy.luac?v=2c80dac6").then((Response) => Response.arrayBuffer()),
        fetch("Assets/Data/Galaxy.luau?v=2c80dac6").then((Response) => Response.text()),
        LoadTitleFont("Drop a file"),
        document.fonts.load('400 14px "JetBrains Mono"', "0123"),
        document.fonts.load('500 14px "JetBrains Mono"', "0123"),
    ]);
    Hidden.Bytes = new Uint8Array(Bytes);
    Hidden.Source = Source;
    Field = new GlyphField(Find("field"));
    ArrangeWord();
    StartDrawing();
    addEventListener("resize", ArrangeWord);
    matchMedia("(prefers-color-scheme: dark)").addEventListener("change", ArrangeWord);
}

try {
    await StartField();
} catch {
    document.documentElement.classList.remove("live");
}
try {
    Astra = await LoadAstra();
    Status.textContent = "Runs entirely in your browser. Files never leave your device.";
    if (Bytecode) OpenBytes(Bytecode, FileName);
    else await OpenFile(await TakeFile());
} catch {
    Status.textContent = "The decompiler could not load in this browser. It needs WebAssembly exception support"
        + " (current Chrome, Edge, Firefox, or Safari).";
}
