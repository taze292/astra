import { MixColors, MonoWidth, SpaceCode } from "./Formations.js?v=19df94ee";

const CoverageDetail = 4;
const SmallestCoverage = 0.02;
const ByteOpacity = 0.84;
const LongestFontWait = 3000;

// The font of the word

export function LoadTitleFont(Text) {
    return Promise.race([
        document.fonts.load('900 100px "Satoshi"', Text).catch(() => []),
        new Promise((Finish) => setTimeout(Finish, LongestFontWait)),
    ]);
}

// A grid of characters that fits the pixels of the screen

function ChooseGrid({ Width, Height, PixelRatio }, LetterSize) {
    const WantedWidth = Math.min(10, Math.max(3, Math.sqrt(LetterSize) * 0.34));
    const CellWidth = Math.round(WantedWidth * PixelRatio) / PixelRatio;
    const FontSize = CellWidth / MonoWidth;
    const CellHeight = Math.round(FontSize * PixelRatio) / PixelRatio;
    return {
        FontSize, CellWidth, CellHeight, Columns: Math.ceil(Width / CellWidth), Rows: Math.ceil(Height / CellHeight),
    };
}

// The outline of the letters

function DrawLetters(Element, Origin, Field) {
    const Drawing = document.createElement("canvas");
    Drawing.width = Field.Canvas.width;
    Drawing.height = Field.Canvas.height;
    const Context = Drawing.getContext("2d");
    const Styles = getComputedStyle(Element);
    Context.scale(Field.PixelRatio, Field.PixelRatio);
    Context.font = `${Styles.fontWeight} ${Styles.fontSize} ${Styles.fontFamily}`;
    const Ascent = Context.measureText("A").fontBoundingBoxAscent;

    const Letters = document.createTreeWalker(Element, NodeFilter.SHOW_TEXT);
    const Selection = document.createRange();
    while (Letters.nextNode()) {
        for (let Index = 0; Index < Letters.currentNode.length; ++Index) {
            Selection.setStart(Letters.currentNode, Index);
            Selection.setEnd(Letters.currentNode, Index + 1);
            const Letter = Selection.getBoundingClientRect();
            Context.fillText(Selection.toString(), Letter.left - Origin.left, Letter.top - Origin.top + Ascent);
        }
    }
    return Drawing;
}

function ReadCoverage(Letters, Grid, PixelRatio) {
    const Drawing = document.createElement("canvas");
    Drawing.width = Grid.Columns * CoverageDetail;
    Drawing.height = Grid.Rows * CoverageDetail;
    const Context = Drawing.getContext("2d", { willReadFrequently: true });
    const Scale = CoverageDetail / PixelRatio;
    Context.scale(Scale / Grid.CellWidth, Scale / Grid.CellHeight);
    Context.drawImage(Letters, 0, 0);

    const Pixels = Context.getImageData(0, 0, Drawing.width, Drawing.height).data;
    const Coverage = new Float32Array(Grid.Columns * Grid.Rows);
    for (let Y = 0; Y < Drawing.height; ++Y) {
        const Start = Math.floor(Y / CoverageDetail) * Grid.Columns;
        for (let X = 0; X < Drawing.width; ++X) {
            Coverage[Start + Math.floor(X / CoverageDetail)] +=
                Pixels[(Y * Drawing.width + X) * 4 + 3] / 255 / CoverageDetail ** 2;
        }
    }
    return Coverage;
}

function FindFocus(Coverage, Grid) {
    const Inside = { Left: Grid.Columns, Right: 0, Top: Grid.Rows, Bottom: 0 };
    Coverage.forEach((Value, Index) => {
        if (Value < 0.3) return;
        const Column = Index % Grid.Columns;
        const Row = Math.floor(Index / Grid.Columns);
        Inside.Left = Math.min(Inside.Left, Column);
        Inside.Right = Math.max(Inside.Right, Column + 1);
        Inside.Top = Math.min(Inside.Top, Row);
        Inside.Bottom = Math.max(Inside.Bottom, Row + 1);
    });
    return {
        Left: Inside.Left * Grid.CellWidth, Top: Inside.Top * Grid.CellHeight,
        Width: (Inside.Right - Inside.Left) * Grid.CellWidth, Height: (Inside.Bottom - Inside.Top) * Grid.CellHeight,
    };
}

// The source code behind the letters

function ReadPieces(Source, Colors) {
    const Element = document.createElement("code");
    Element.textContent = `${Source}\n`;
    window.HighlightLuau(Element);
    return [...Element.childNodes].flatMap((Part) =>
        (Part.textContent.match(/\s+|\w+|[^\s\w]+/g) ?? []).map((Text) => ({
            Text, Color: Colors[Part.className] ?? Colors.text,
        })));
}

function LayOutCode(Source, Grid, Colors) {
    const Pieces = ReadPieces(Source, Colors);
    const Words = [];
    let Row = 0;
    let Column = 0;
    for (let Index = 0; Row < Grid.Rows; Index = (Index + 1) % Pieces.length) {
        const { Text, Color } = Pieces[Index];
        if (Text.trim() === "") {
            if (Column === 0 || Column === Grid.Columns) continue;
            Words.at(-1).End += 1;
            Column += 1;
            continue;
        }
        if (Column + Text.length > Grid.Columns) {
            if (Column > 0) Words.at(-1).End = Grid.Columns;
            Row += 1;
            Column = 0;
            if (Row === Grid.Rows) break;
        }
        Words.push({ Row, Start: Column, End: Column + Text.length, Text, Color });
        Column += Text.length;
    }
    return Words;
}

function MakeCode(Source, Coverage, Grid, Scale, Colors) {
    const Glyphs = [];
    const Words = LayOutCode(Source, Grid, Colors).filter((Word) => {
        const FirstGlyph = Glyphs.length;
        [...Word.Text].forEach((Character, Offset) => {
            const Column = Word.Start + Offset;
            if (Coverage[Word.Row * Grid.Columns + Column] < SmallestCoverage) return;
            Glyphs.push({
                X: (Column + 0.5) * Grid.CellWidth, Y: (Word.Row + 0.5) * Grid.CellHeight, Scale,
                Code: Character.charCodeAt(0), Color: Word.Color, Alpha: 1,
            });
        });
        return Glyphs.length > FirstGlyph;
    });
    return { Glyphs, Words };
}

// A word made of bytes

function MakeBytes(Bytes, Coverage, Grid, Focus, Scale, Colors) {
    const Glyphs = [];
    Coverage.forEach((Value, Index) => {
        if (Value < SmallestCoverage) return;
        const Row = Math.floor(Index / Grid.Columns);
        const Digit = Glyphs.length % (Bytes.length * 2);
        const Height = ((Row + 0.5) * Grid.CellHeight - Focus.Top) / Focus.Height;
        Glyphs.push({
            X: (Index % Grid.Columns + 0.5) * Grid.CellWidth, Y: (Row + 0.5) * Grid.CellHeight, Scale,
            Code: Bytes[Digit >> 1].toString(16).padStart(2, "0").charCodeAt(Digit & 1),
            Color: MixColors(Colors.text, Colors.accent, Math.min(1, Math.max(0, Height * 1.5 - 0.3))), Alpha: ByteOpacity,
        });
    });
    return Glyphs;
}

export function MakeWord(Element, Origin, Field, { Bytes, Source }, Colors) {
    const Grid = ChooseGrid(Field, parseFloat(getComputedStyle(Element).fontSize));
    const Scale = Grid.FontSize / Field.FontSize;
    const Letters = DrawLetters(Element, Origin, Field);
    const Coverage = ReadCoverage(Letters, Grid, Field.PixelRatio);
    const Focus = FindFocus(Coverage, Grid);
    const Code = MakeCode(Source, Coverage, Grid, Scale, Colors);
    Field.SetWordFont(Grid.FontSize);
    Field.SetMask(Letters);
    return {
        Glyphs: MakeBytes(Bytes, Coverage, Grid, Focus, Scale, Colors),
        Code: Code.Glyphs.length ? Code.Glyphs : [{ X: 0, Y: 0, Scale, Code: SpaceCode, Color: Colors.text, Alpha: 0 }],
        Sheet: { ...Grid, Left: 0, Top: 0, Reach: Grid.CellHeight * 3.4, Words: Code.Words, Focus },
    };
}
