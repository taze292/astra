import { KeepFile, LoadAstra } from "./Astra.js?v=2c80dac6";
import { CodeTrail } from "./CodeTrail.js?v=2c80dac6";
import {
    ArrangeStars, CreateBreather, FindEdges, MakeConstellation, MakeHexTable, MakeInstructionList, MakeSky, MakeSourceText,
    Pause, ReadColors, ReadInstructions, Spread,
} from "./Formations.js?v=2c80dac6";
import { GlyphField, Heat } from "./GlyphField.js?v=2c80dac6";
import { StartReplay } from "./Replay.js?v=2c80dac6";
import { LoadTitleFont, MakeWord } from "./Word.js?v=2c80dac6";

const StageNames = ["Word", "Bytes", "Instructions", "Shape", "Source"];
const LastStage = StageNames.length - 1;
const ScrollLength = LastStage + 0.35;
const IntroSeconds = 1.4;

const Find = (Id) => document.getElementById(Id);
const Show = Find("show");
const Stage = Find("stage");
const Frame = Find("frame");
const Word = Find("word");
const Code = Find("source");
const Labels = Find("labels");
const HeroFoot = Find("hero-foot");
const CompareButton = Find("compare");
const Steps = [...document.querySelectorAll(".steps li")];
const WantsLessMotion = matchMedia("(prefers-reduced-motion: reduce)");

const Clamp = (Value) => Math.min(1, Math.max(0, Value));

// Everything about the sample script

const Sample = { Bytes: null, Program: null, Edges: [], Stars: [], Source: "", Original: "", IsOriginalShown: false };

async function LoadSample() {
    const [Bytecode, Original] = await Promise.all([
        fetch("Assets/Data/Galaxy.luac?v=2c80dac6").then((Response) => Response.arrayBuffer()),
        fetch("Assets/Data/Galaxy.luau?v=2c80dac6").then((Response) => Response.text()),
    ]);
    Sample.Bytes = new Uint8Array(Bytecode);
    Sample.Original = Original.trimEnd();
}

function Fill(Name, Text) {
    for (const Element of document.querySelectorAll(`[data-fill="${Name}"]`)) Element.textContent = Text;
}

async function DecompileSample() {
    const Astra = await LoadAstra();
    const Options = { metadata: "false" };
    const Runs = 60;
    const Breathe = CreateBreather();
    const Times = [];
    let Result = null;
    for (let Run = 0; Run < Runs; ++Run) {
        await Breathe();
        const Start = performance.now();
        Result = Astra.Decompile(Sample.Bytes, Options);
        Times.push(performance.now() - Start);
        if (!Result.Succeeded) throw new Error(Result.Error);
    }
    const Milliseconds = Times.sort((First, Second) => First - Second)[Runs >> 1];

    Sample.Source = Result.Source.trimEnd();
    await Pause();
    const Program = ReadInstructions(Astra.Disassemble(Sample.Bytes, {}).Source);
    const Ratio = Math.sqrt(Frame.clientWidth / Frame.clientHeight);
    Sample.Edges = FindEdges(Program);
    Sample.Stars = await ArrangeStars(Program, Sample.Edges, Ratio);
    Sample.Program = Program;
    Fill("time", `${Milliseconds < 0.1 ? Milliseconds.toFixed(2) : Milliseconds.toFixed(1)} ms`);
    Fill("instructions", String(Sample.Program.Instructions.length));
    ShowCode(Sample.Source);
}

function ShowCode(Text) {
    const Lines = Text.split("\n");
    Code.textContent = Text;
    window.HighlightLuau(Code);
    Frame.style.setProperty("--rows", Lines.length);
    Frame.style.setProperty("--columns", Math.max(...Lines.map((Line) => Line.length)));
}

// Working out where every character goes

function CreateField() {
    try {
        return new GlyphField(Find("field"));
    } catch {
        return null;
    }
}

const Field = CreateField();
let GlyphCount = 0;
let IsReady = false;
let Colors = null;
let Layout = null;
const Sheets = { Word: null, Bytes: null };

function Arrange() {
    Colors = ReadColors();
    Field.Resize();
    const FontSize = parseFloat(getComputedStyle(Code).fontSize);
    Field.SetFont(FontSize);
    const Origin = Stage.getBoundingClientRect();
    const Bounds = Frame.getBoundingClientRect();
    const Area = {
        Left: Bounds.left - Origin.left, Top: Bounds.top - Origin.top, Width: Bounds.width, Height: Bounds.height,
    };

    const WordShape = MakeWord(Word, Origin, Field, { Bytes: Sample.Bytes, Source: Sample.Original }, Colors);
    GlyphCount = Math.max(WordShape.Glyphs.length, 3200);
    const SetStage = (Name, Glyphs) => Field.SetFormation(Name, Spread(Glyphs, GlyphCount));
    const Table = MakeHexTable(Sample.Bytes, Area, FontSize, Colors);
    Field.SetFormation("Sky", Spread(MakeSky(260, Field.Width, Field.Height, Colors), 260));
    SetStage("Start", MakeSky(GlyphCount, Field.Width, Field.Height, Colors, 21));
    SetStage("Word", WordShape.Glyphs);
    SetStage("Bytes", Table.Glyphs);
    Field.SetFormation("Code", Spread(WordShape.Code, WordShape.Code.length));
    Field.SetFormation("Letters", Spread(Table.Letters, Table.Letters.length));
    Sheets.Word = WordShape.Sheet;
    Sheets.Bytes = Table.Sheet;
    for (const Name of ["Instructions", "Shape", "Source"]) SetStage(Name, Table.Glyphs);
    Layout = { Area, Origin, FontSize };
    if (Sample.Program) ArrangeProgram();
}

function ArrangeProgram() {
    const { Area, Origin, FontSize } = Layout;
    const SetStage = (Name, Glyphs) => Field.SetFormation(Name, Spread(Glyphs, GlyphCount));
    const List = MakeInstructionList(Sample.Program, Area, FontSize, Colors);
    const Margin = Math.min(36, Area.Width * 0.06);
    const StarArea = {
        Left: Area.Left + Margin, Top: Area.Top + Margin, Width: Area.Width - 2 * Margin, Height: Area.Height - 2 * Margin,
    };
    const Constellation = MakeConstellation(Sample.Program, Sample.Edges, Sample.Stars, List, StarArea, FontSize, Colors);
    SetStage("Instructions", List);
    SetStage("Shape", Constellation.Glyphs);
    SetStage("Source", MakeSourceText(Code, Origin, Colors));
    Field.SetLines("Shape", Constellation.Lines);
    ShowLabels(Constellation.Labels);
}

function ShowLabels(Items) {
    Labels.replaceChildren(...Items.map((Item) => {
        const Label = document.createElement("span");
        Label.textContent = Item.Text;
        Label.className = Item.IsLoop ? "label loop" : "label";
        Label.style.translate = `${Item.X}px ${Item.Y}px`;
        return Label;
    }));
    for (const Label of Labels.children) {
        Label.classList.toggle("left", Label.getBoundingClientRect().right > window.innerWidth - 8);
    }
}

// Following the scroll position

let Position = 0;
let ShownStep = -2;
let ShownPosition = -1;
let Comparison = 1;

function ReadPosition() {
    const Travel = Show.offsetHeight - window.innerHeight;
    const Raw = Clamp((window.scrollY - Show.offsetTop) / Travel) * ScrollLength;
    const Leg = Math.min(LastStage - 1, Math.floor(Raw));
    const Wanted = Leg + Clamp((Raw - Leg - 0.12) / 0.66);
    return WantsLessMotion.matches ? Math.round(Wanted) : Wanted;
}

function ScrollToStep(Index) {
    const Travel = Show.offsetHeight - window.innerHeight;
    window.scrollTo({ top: Show.offsetTop + Travel * (Index + 1) / ScrollLength, behavior: "smooth" });
}

function UpdatePage() {
    const PinnedUntil = Show.offsetTop + Show.offsetHeight - window.innerHeight;
    document.body.classList.toggle("past-show", window.scrollY > PinnedUntil + 2);
    const Step = Math.round(Position) - 1;
    if (Position !== ShownPosition) {
        HeroFoot.style.opacity = Clamp(1 - Position * 3.2).toFixed(3);
        Word.style.opacity = Clamp(1 - Position * 6).toFixed(3);
        Labels.style.opacity = Clamp(1 - Math.abs(Position - 3) * 9).toFixed(3);
        ShownPosition = Position;
    }
    const IsSourceShown = Position > LastStage - 0.004 && Comparison >= 1 && Sample.Program;
    Stage.classList.toggle("source-shown", Boolean(IsSourceShown));
    if (Step === ShownStep) return;
    ShownStep = Step;
    Stage.classList.toggle("in-hero", Step < 0);
    document.body.classList.toggle("past-hero", Step >= 0);
    Steps.forEach((Item, Index) => {
        Item.classList.toggle("active", Index === Step);
        Item.classList.toggle("done", Index < Step);
        Item.querySelector("button").setAttribute("aria-current", Index === Step ? "step" : "false");
    });
}

Steps.forEach((Item, Index) => Item.querySelector("button").addEventListener("click", () => ScrollToStep(Index)));

// Drawing

let IsStageVisible = true;
let IsRunning = false;
let StartTime = null;
let PreviousTime = 0;
let Pull = 0;
let FrameNumber = 0;
const PullCenter = { X: 0, Y: 0 };
const Trail = new CodeTrail(Stage);

function DrawFrame(Now) {
    if (!IsStageVisible) {
        IsRunning = false;
        return;
    }
    requestAnimationFrame(DrawFrame);
    StartTime ??= Now;
    const Seconds = (Now - StartTime) / 1000;
    const Step = Math.min(0.1, (Now - PreviousTime) / 1000);
    PreviousTime = Now;

    const Wanted = ReadPosition();
    Position += (Wanted - Position) * (WantsLessMotion.matches ? 1 : 1 - Math.exp(-Step * 18));
    if (Math.abs(Wanted - Position) < 0.002) Position = Wanted;
    Comparison = Math.min(1, Comparison + Step / 0.7);
    Pull += ((document.body.classList.contains("dragging") ? 0.55 : 0) - Pull) * Clamp(Step * 7);
    UpdatePage();

    const Intro = WantsLessMotion.matches || Position > 0.03 ? 1 : Clamp(Seconds / IntroSeconds);
    const Time = Now / 1000;
    const Nearest = Math.round(Position);
    const Sheet = [Sheets.Word, Sheets.Bytes][Nearest] ?? null;
    Trail.SetSheet(Sheet);
    Trail.Move(Time, Intro === 1 && Position === 0 && !WantsLessMotion.matches);
    const IsBusy = Position !== Wanted || Intro < 1 || Comparison < 1 || Pull > 0.01 || Trail.IsVisible;
    FrameNumber += 1;
    if (!IsBusy && FrameNumber % 3) return;

    const Motion = { Seconds, Swirl: WantsLessMotion.matches ? 0 : 0.35, Pull, PullCenter };
    Field.Clear();
    const SkyOpacity = Math.max(0.12, Clamp(1 - Position * 1.5), Clamp(1 - Math.abs(Position - 3) * 1.8));
    Field.Draw("Sky", "Sky", { Seconds, Twinkle: WantsLessMotion.matches ? 0 : 0.6, Opacity: SkyOpacity });
    Field.DrawLines("Shape", Clamp(1 - Math.abs(Position - 3) / 0.12), 1.25);

    const HeatStrength = Trail.IsVisible ? Clamp(1 - Math.abs(Position - Nearest) * 8) : 0;
    const Warmth = HeatStrength > 0 ? { HeatStrength, HeatUse: Heat.HidesGlyphs } : {};
    if (HeatStrength > 0) Field.SetHeat(Trail.Values, Sheet);

    if (Intro < 1) {
        Field.Draw("Start", "Word", { ...Motion, ...Warmth, Swirl: 0.12, Progress: Intro, MaskAfter: 1 });
    } else if (Comparison < 1) {
        Field.Draw("Before", "Source", { ...Motion, Swirl: 0.1, Progress: Comparison });
    } else if (!Stage.classList.contains("source-shown")) {
        const Leg = Math.min(LastStage - 1, Math.floor(Position));
        Field.Draw(StageNames[Leg], StageNames[Leg + 1], {
            ...Motion, ...Warmth, Progress: Position - Leg, MaskBefore: Leg === 0 ? 1 : 0,
        });
    }
    if (HeatStrength > 0) {
        const Layer = Nearest === 0 ? "Code" : "Letters";
        Field.Draw(Layer, Layer, { HeatStrength, HeatUse: Heat.ShowsGlyphs, MaskBefore: Nearest === 0 ? 1 : 0 });
    }
}

function StartDrawing() {
    if (IsRunning || !IsReady) return;
    IsRunning = true;
    requestAnimationFrame(DrawFrame);
}

new IntersectionObserver(([Entry]) => {
    IsStageVisible = Entry.isIntersecting;
    if (!IsStageVisible) document.body.classList.add("past-show");
    StartDrawing();
}).observe(Show);

// Comparing with the original script

CompareButton.addEventListener("click", () => {
    const Origin = Stage.getBoundingClientRect();
    const Before = MakeSourceText(Code, Origin, ReadColors());
    Sample.IsOriginalShown = !Sample.IsOriginalShown;
    const Rows = Frame.style.getPropertyValue("--rows");
    const Columns = Frame.style.getPropertyValue("--columns");
    ShowCode(Sample.IsOriginalShown ? Sample.Original : Sample.Source);
    Frame.style.setProperty("--rows", Rows);
    Frame.style.setProperty("--columns", Columns);
    Fill("shown", Sample.IsOriginalShown ? "What was written before compiling" : "What Astra got back");
    CompareButton.textContent = Sample.IsOriginalShown ? "Show Astra's version" : "Show the original";
    Field.SetFormation("Before", Spread(Before, GlyphCount));
    Field.SetFormation("Source", Spread(MakeSourceText(Code, Origin, ReadColors()), GlyphCount));
    Comparison = WantsLessMotion.matches ? 1 : 0;
});

// Dropping a file anywhere

async function OpenInDecompiler(File) {
    if (!File) return;
    await KeepFile(File);
    location.href = "decompile.html";
}

let DragDepth = 0;
function SetDragging(Change) {
    DragDepth = Change === 0 ? 0 : Math.max(0, DragDepth + Change);
    document.body.classList.toggle("dragging", DragDepth > 0);
}
addEventListener("dragenter", (Event) => {
    Event.preventDefault();
    SetDragging(1);
});
addEventListener("dragleave", () => SetDragging(-1));
addEventListener("dragover", (Event) => {
    Event.preventDefault();
    const Origin = Stage.getBoundingClientRect();
    [PullCenter.X, PullCenter.Y] = [Event.clientX - Origin.left, Event.clientY - Origin.top];
});
addEventListener("drop", (Event) => {
    Event.preventDefault();
    SetDragging(0);
    OpenInDecompiler(Event.dataTransfer.files[0]);
});
Find("file").addEventListener("change", (Event) => OpenInDecompiler(Event.target.files[0]));

// Starting

let ArrangeTimer = 0;
function ArrangeSoon() {
    clearTimeout(ArrangeTimer);
    ArrangeTimer = setTimeout(Arrange, 120);
}

async function StartShow() {
    await Promise.all([
        LoadSample(),
        LoadTitleFont("Astra"),
        document.fonts.load('400 13px "JetBrains Mono"', "Astra 0123"),
        document.fonts.load('500 13px "JetBrains Mono"', "Astra 0123"),
    ]);
    Fill("bytes", Sample.Bytes.length.toLocaleString("en-US"));
    Arrange();
    IsReady = true;
    StartDrawing();
    addEventListener("resize", ArrangeSoon);
    matchMedia("(prefers-color-scheme: dark)").addEventListener("change", ArrangeSoon);

    await new Promise((Continue) => setTimeout(Continue, IntroSeconds * 1000));
    await DecompileSample();
    await Pause();
    if (parseFloat(getComputedStyle(Code).fontSize) === Layout.FontSize) ArrangeProgram();
    else Arrange();
}

try {
    if (Field) await StartShow();
} catch {
    document.documentElement.classList.remove("live");
}
await StartReplay();
