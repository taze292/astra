import { FloatsPerGlyph, GlowGlyph, StarGlyph } from "./GlyphField.js?v=19df94ee";

export const SpaceCode = 32;
export const MonoWidth = 0.6;
const SmallestLabeledRing = 34;

// Colors

const ColorNames = [
    "text", "muted", "faint", "line", "accent",
    "token-keyword", "token-string", "token-number", "token-comment", "token-function",
];

export function ReadColors() {
    const Styles = getComputedStyle(document.documentElement);
    const Context = document.createElement("canvas").getContext("2d");
    const Colors = {};
    for (const Name of ColorNames) {
        Context.fillStyle = Styles.getPropertyValue(`--${Name}`).trim();
        const Value = parseInt(Context.fillStyle.slice(1), 16);
        Colors[Name] = [(Value >> 16 & 255) / 255, (Value >> 8 & 255) / 255, (Value & 255) / 255];
    }
    return Colors;
}

export function MixColors(First, Second, Amount) {
    return First.map((Value, Index) => Value + (Second[Index] - Value) * Amount);
}

export function Pause() {
    return new Promise((Continue) => setTimeout(Continue));
}

export function CreateBreather(Milliseconds = 4) {
    let Start = performance.now();
    return async () => {
        if (performance.now() - Start < Milliseconds) return;
        await Pause();
        Start = performance.now();
    };
}

export function CreateRandom(Seed) {
    let State = Seed;
    return () => {
        State = State + 0x6D2B79F5 | 0;
        let Value = Math.imul(State ^ State >>> 15, 1 | State);
        Value = Value + Math.imul(Value ^ Value >>> 7, 61 | Value) ^ Value;
        return ((Value ^ Value >>> 14) >>> 0) / 4294967296;
    };
}

// Turning a list of characters into numbers for the graphics card

function WriteGlyph(Data, Index, Glyph, Alpha) {
    const [Red, Green, Blue] = Glyph.Color;
    Data.set([Glyph.X, Glyph.Y, Glyph.Scale, Glyph.Code, Red, Green, Blue, Alpha], Index * FloatsPerGlyph);
}

export function Spread(Glyphs, Count) {
    const Data = new Float32Array(Count * FloatsPerGlyph);
    let Previous = -1;
    for (let Index = 0; Index < Count; ++Index) {
        const Source = Math.min(Glyphs.length - 1, Math.floor(Index * Glyphs.length / Count));
        const Glyph = Glyphs[Source];
        WriteGlyph(Data, Index, Glyph, Source === Previous ? 0 : Glyph.Alpha);
        Previous = Source;
    }
    return Data;
}

// The sky

export function MakeSky(Count, Width, Height, Colors, Seed = 7) {
    const Random = CreateRandom(Seed);
    const Glyphs = [];
    for (let Index = 0; Index < Count; ++Index) {
        const Brightness = Random();
        Glyphs.push({
            X: Random() * Width, Y: Random() * Height, Code: StarGlyph,
            Scale: 0.05 + 0.11 * Brightness ** 4, Alpha: 0.15 + 0.6 * Brightness ** 2,
            Color: Random() < 0.25 ? Colors.accent : Colors.text,
        });
    }
    return Glyphs;
}

// Bytes in a table

function FindReadableBytes(Bytes) {
    const IsReadable = new Uint8Array(Bytes.length);
    let Start = 0;
    for (let Index = 0; Index <= Bytes.length; ++Index) {
        const IsLetter = Index < Bytes.length && Bytes[Index] >= 48 && Bytes[Index] <= 122;
        if (IsLetter) continue;
        if (Index - Start >= 4) IsReadable.fill(1, Start, Index);
        Start = Index + 1;
    }
    return IsReadable;
}

export function MakeHexTable(Bytes, Area, FontSize, Colors) {
    const IsReadable = FindReadableBytes(Bytes);
    const CellWidth = FontSize * MonoWidth * 3;
    const CellHeight = FontSize * 1.55;
    const Rows = Math.floor(Area.Height / CellHeight);
    const FittingColumns = Math.floor(Area.Width / CellWidth);
    const Columns = Math.min(FittingColumns, Math.max(16, Math.ceil(Bytes.length / Rows / 4) * 4));
    const Glyphs = [];
    const Letters = [];
    const Words = [];
    Bytes.forEach((Byte, Index) => {
        const Row = Math.floor(Index / Columns);
        const Column = Index % Columns;
        const Text = Byte.toString(16).padStart(2, "0");
        const Place = { X: Area.Left + Column * CellWidth, Y: Area.Top + (Row + 0.5) * CellHeight, Scale: 1 };
        for (const Digit of [0, 1]) {
            Glyphs.push({
                ...Place, X: Place.X + (Digit + 0.5) * FontSize * MonoWidth, Code: Text.charCodeAt(Digit),
                Color: IsReadable[Index] ? Colors["token-string"] : Colors.muted,
                Alpha: Row < Rows ? (IsReadable[Index] ? 1 : 0.62) : 0,
            });
        }
        if (!IsReadable[Index] || Row >= Rows) return;
        Letters.push({ ...Place, X: Place.X + FontSize * MonoWidth, Code: Byte, Color: Colors.text, Alpha: 1 });
        if (Column > 0 && IsReadable[Index - 1]) Words.at(-1).End += 1;
        else Words.push({ Row, Start: Column, End: Column + 1 });
    });
    const Sheet = {
        Left: Area.Left, Top: Area.Top, CellWidth, CellHeight, Columns, Rows, Words, Reach: CellHeight * 1.3,
    };
    return { Glyphs, Letters, Sheet };
}

// Instructions

export function ReadInstructions(Disassembly) {
    const Instructions = [];
    const Functions = [];
    for (const Line of Disassembly.split("\n")) {
        const Header = Line.match(/^Function \d+ "(.*)" \(line (\d+)\)/);
        if (Header) {
            Functions.push({ Name: Header[1], Line: Number(Header[2]), Start: Instructions.length });
            continue;
        }
        const Match = Line.match(/^\s+(\d+)\s\s([A-Z][A-Z0-9]*)\s+A=(-?\d+) B=(-?\d+) C=(-?\d+).*?(?:-> (\d+))?$/);
        if (!Match || !Functions.length) continue;
        Instructions.push({
            Function: Functions.length - 1, Address: Number(Match[1]), Name: Match[2],
            Values: Match.slice(3, 6), Target: Match[6] === undefined ? null : Number(Match[6]),
        });
    }
    for (const Instruction of Instructions) {
        if (Instruction.Target === null) continue;
        Instruction.TargetIndex = Instructions.findIndex((Other) =>
            Other.Function === Instruction.Function && Other.Address === Instruction.Target);
    }
    return { Instructions, Functions };
}

function ColorOfInstruction(Name) {
    if (/^(JUMP|FOR)/.test(Name)) return "token-keyword";
    if (/CALL|RETURN|CLOSURE/.test(Name)) return "token-function";
    if (/^(LOAD|NEWTABLE|DUPTABLE)/.test(Name)) return "token-number";
    if (/TABLE|IMPORT|UPVAL/.test(Name)) return "token-string";
    return "text";
}

export function MakeInstructionList({ Instructions }, Area, FontSize, Colors) {
    const LineLength = 27;
    const ColumnWidth = (LineLength + 4) * FontSize * MonoWidth;
    const Columns = Math.max(1, Math.floor((Area.Width + 4 * FontSize * MonoWidth) / ColumnWidth));
    const FittingRows = Math.floor(Area.Height / (FontSize * 1.55));
    const Rows = Math.min(FittingRows, Math.max(Math.ceil(Instructions.length / Columns), Math.min(24, FittingRows)));
    const RowHeight = Math.min(FontSize * 2, Area.Height / Rows);
    const Glyphs = [];
    Instructions.forEach((Instruction, Index) => {
        const Column = Math.floor(Index / Rows);
        const Target = Instruction.Target === null ? "" : `> ${Instruction.Target}`;
        const Operands = Target || Instruction.Values.join(" ");
        const Line = `${String(Instruction.Address).padStart(3)}  ${Instruction.Name.padEnd(12)} ${Operands}`;
        [...Line.slice(0, LineLength)].forEach((Character, Position) => {
            if (Character === " ") return;
            const Part = Position < 5 ? "faint" : Position < 17 ? ColorOfInstruction(Instruction.Name) : "muted";
            Glyphs.push({
                X: Area.Left + Column * ColumnWidth + (Position + 0.5) * FontSize * MonoWidth,
                Y: Area.Top + (Index % Rows + 0.5) * RowHeight,
                Scale: 1, Code: Character.charCodeAt(0), Color: Colors[Part],
                Alpha: Column < Columns ? 1 : 0, Instruction: Index,
            });
        });
    });
    return Glyphs;
}

// The shape of a script

export function FindEdges({ Instructions }) {
    const Edges = [];
    Instructions.forEach((Instruction, Index) => {
        const Next = Instructions[Index + 1];
        const IsEnd = Instruction.Name === "RETURN" || Instruction.Name === "JUMP" || Instruction.Name === "JUMPBACK";
        if (Next && Next.Function === Instruction.Function && !IsEnd) {
            Edges.push({ From: Index, To: Index + 1, Kind: "next" });
        }
        if (Instruction.TargetIndex >= 0) {
            const Kind = Instruction.TargetIndex <= Index ? "loop" : "jump";
            Edges.push({ From: Index, To: Instruction.TargetIndex, Kind });
        }
    });
    return Edges;
}

export async function ArrangeStars({ Instructions }, Edges, Ratio) {
    const Random = CreateRandom(11);
    const Stars = Instructions.map((Instruction, Index) => {
        const Turn = Instruction.Function * 2.1 + Index * 0.09;
        const Radius = 6 + Index * 0.12;
        return {
            X: Math.cos(Turn) * Radius * Ratio + Random(), Y: Math.sin(Turn) * Radius + Random(),
            MoveX: 0, MoveY: 0, Function: Instruction.Function,
        };
    });
    const Rounds = 700;
    const Breathe = CreateBreather();
    for (let Round = 0; Round < Rounds; ++Round) {
        await Breathe();
        const Heat = 1 - Round / Rounds;
        for (const Star of Stars) {
            Star.MoveX = -Star.X * 0.012 / Ratio;
            Star.MoveY = -Star.Y * 0.012 * Ratio;
        }
        for (let First = 0; First < Stars.length; ++First) {
            for (let Second = First + 1; Second < Stars.length; ++Second) {
                const X = Stars[First].X - Stars[Second].X;
                const Y = Stars[First].Y - Stars[Second].Y;
                const Push = 1.6 / (X * X + Y * Y + 0.05);
                Stars[First].MoveX += X * Push;
                Stars[First].MoveY += Y * Push;
                Stars[Second].MoveX -= X * Push;
                Stars[Second].MoveY -= Y * Push;
            }
        }
        for (const Edge of Edges) {
            const From = Stars[Edge.From];
            const To = Stars[Edge.To];
            const X = To.X - From.X;
            const Y = To.Y - From.Y;
            const Length = Math.hypot(X, Y) || 0.01;
            const Pull = (Length - 1) / Length * 0.45;
            From.MoveX += X * Pull;
            From.MoveY += Y * Pull;
            To.MoveX -= X * Pull;
            To.MoveY -= Y * Pull;
        }
        const Limit = 0.15 + 1.2 * Heat;
        for (const Star of Stars) {
            const Length = Math.hypot(Star.MoveX, Star.MoveY) || 1;
            const Step = Math.min(Length, Limit) / Length;
            Star.X += Star.MoveX * Step;
            Star.Y += Star.MoveY * Step;
        }
    }
    return Stars;
}

function FitStars(Stars, Area) {
    const Left = Math.min(...Stars.map((Star) => Star.X));
    const Right = Math.max(...Stars.map((Star) => Star.X));
    const Top = Math.min(...Stars.map((Star) => Star.Y));
    const Bottom = Math.max(...Stars.map((Star) => Star.Y));
    const Scale = Math.min(Area.Width / (Right - Left), Area.Height / (Bottom - Top));
    return Stars.map((Star) => ({
        X: Area.Left + Area.Width / 2 + (Star.X - (Left + Right) / 2) * Scale,
        Y: Area.Top + Area.Height / 2 + (Star.Y - (Top + Bottom) / 2) * Scale,
    }));
}

function MakeLabels({ Instructions, Functions }, Edges, Stars) {
    const Labels = Functions.map((Owner, Index) => ({
        ...Stars[Owner.Start],
        Text: Owner.Name || (Index === Functions.length - 1 ? "the script starts here" : `function on line ${Owner.Line}`),
    }));
    const Loops = Edges.filter(({ Kind }) => Kind === "loop");
    for (const Edge of Loops) {
        const IsInside = (Index, Loop) => Index >= Loop.To && Index <= Loop.From;
        const InnerLoops = Loops.filter((Other) => Other !== Edge && IsInside(Other.From, Edge) && IsInside(Other.To, Edge));
        const Ring = Stars.filter((_, Index) =>
            IsInside(Index, Edge) && !InnerLoops.some((Inner) => IsInside(Index, Inner)));
        const X = Ring.reduce((Total, Star) => Total + Star.X, 0) / Ring.length;
        const Y = Ring.reduce((Total, Star) => Total + Star.Y, 0) / Ring.length;
        const Radius = Ring.reduce((Total, Star) => Total + Math.hypot(Star.X - X, Star.Y - Y), 0) / Ring.length;
        const IsRoomInside = Radius > SmallestLabeledRing;
        Labels.push({
            X: IsRoomInside ? X : Math.min(...Ring.map((Star) => Star.X)) - 22, Y,
            Text: Instructions[Edge.From].Name.startsWith("FOR") ? "for" : "loop", IsLoop: true,
        });
    }
    return Labels;
}

export function MakeConstellation(Program, Edges, Arrangement, ListGlyphs, Area, FontSize, Colors) {
    const Stars = FitStars(Arrangement, Area);
    const Random = CreateRandom(5);
    const SeenInstructions = new Set();
    const Glyphs = ListGlyphs.map(({ Instruction }) => {
        const Star = Stars[Instruction];
        const Color = Colors[ColorOfInstruction(Program.Instructions[Instruction].Name)];
        if (!SeenInstructions.has(Instruction)) {
            SeenInstructions.add(Instruction);
            return { ...Star, Scale: 9 / (FontSize * 1.5), Code: StarGlyph, Color, Alpha: 1 };
        }
        if (Random() < 0.35) return { ...Star, Scale: 40 / (FontSize * 1.5), Code: GlowGlyph, Color, Alpha: 0.09 };
        const Turn = Random() * Math.PI * 2;
        const Distance = 8 + 60 * Random() ** 2;
        return {
            X: Star.X + Math.cos(Turn) * Distance, Y: Star.Y + Math.sin(Turn) * Distance,
            Scale: 0.09, Code: StarGlyph, Color, Alpha: 0.4 * Random(),
        };
    });

    const LineStyles = { next: [Colors.muted, 0.45], jump: [Colors["token-function"], 0.75], loop: [Colors.accent, 1] };
    const Lines = new Float32Array(Edges.flatMap((Edge) => {
        const [Color, Alpha] = LineStyles[Edge.Kind];
        return [Stars[Edge.From].X, Stars[Edge.From].Y, Stars[Edge.To].X, Stars[Edge.To].Y, ...Color, Alpha];
    }));
    return { Glyphs, Lines, Labels: MakeLabels(Program, Edges, Stars) };
}

// Text that is already on the page

export function MakeSourceText(Element, Origin, Colors) {
    const Frame = Element.parentElement.getBoundingClientRect();
    const Start = Element.getBoundingClientRect();
    const Styles = getComputedStyle(Element);
    const FontSize = parseFloat(Styles.fontSize);
    const LineHeight = parseFloat(Styles.lineHeight);
    const Glyphs = [];
    let Row = 0;
    let Column = 0;
    for (const Part of Element.childNodes) {
        const Kind = Part.className ?? "";
        const Color = Colors[Kind] ?? Colors.text;
        for (const Character of Part.textContent) {
            if (Character === "\n") {
                ++Row;
                Column = 0;
                continue;
            }
            const X = Start.left + (Column + 0.5) * FontSize * MonoWidth;
            const Y = Start.top + (Row + 0.5) * LineHeight;
            ++Column;
            if (Y > Math.min(Frame.bottom, window.innerHeight)) return Glyphs;
            if (Character.charCodeAt(0) <= SpaceCode || X > Frame.right || Y < Frame.top) continue;
            const Code = Character.charCodeAt(0);
            Glyphs.push({
                X: X - Origin.left, Y: Y - Origin.top, Scale: 1, Color, Alpha: 1, Code: Code < StarGlyph ? Code : 63,
            });
        }
    }
    return Glyphs;
}
