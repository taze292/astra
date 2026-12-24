from __future__ import annotations

import html
from pathlib import Path
import re
from urllib.parse import quote, unquote, urlsplit, urlunsplit


ProjectFolder = Path(__file__).resolve().parent.parent
HeadingPattern = re.compile(r"^(#{1,6})\s+(.+?)(?:\s+#+)?$")
ListPattern = re.compile(r"^(\s*)([-+*]|\d+[.)])\s+(.+)$")
CodePattern = re.compile(r"^\s*(`{3,}|~{3,})([^`~]*)$")
LinePattern = re.compile(r"\s*(?:-{3,}|\*{3,}|_{3,})\s*")


# Small helpers

def SplitRow(Line: str) -> list[str]:
    Line = Line.strip().removeprefix("|").removesuffix("|")
    Cells, Cell, OpenTicks = [], "", 0
    for Piece in re.findall(r"\\.|`+|[^\\`]|\\", Line):
        if Piece[0] == "`":
            if OpenTicks == 0:
                OpenTicks = len(Piece)
            elif OpenTicks == len(Piece):
                OpenTicks = 0
        if Piece == "|" and OpenTicks == 0:
            Cells.append(Cell.strip())
            Cell = ""
        else:
            Cell += Piece
    return Cells + [Cell.strip()]


def IsTableStart(Lines: list[str], Index: int) -> bool:
    if Index + 1 >= len(Lines) or "|" not in Lines[Index + 1]:
        return False
    return all(re.fullmatch(r":?-{3,}:?", Cell) for Cell in SplitRow(Lines[Index + 1]))


def RemoveMarkup(Text: str) -> str:
    Text = re.sub(r"!?\[([^\]]+)\]\([^)]*\)", r"\1", Text)
    return re.sub(r"[`*_]", "", Text)


def AddEmphasis(Text: str) -> str:
    Text = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", Text)
    return re.sub(r"(?<!\*)\*([^*]+)\*(?!\*)", r"<em>\1</em>", Text)


class MarkdownRenderer:

    def __init__(self, Source: Path, Routes: dict[Path, str], RepositoryUrl: str, Branch: str):
        self.Source = Source
        self.Routes = Routes
        self.RepositoryUrl = RepositoryUrl
        self.Branch = Branch
        self.Headings: list[tuple[int, str, str]] = []
        self.UsedIds: dict[str, int] = {}


    # Links and text

    def SourceUrl(self, FilePath: Path) -> str:
        Relative = FilePath.relative_to(ProjectFolder).as_posix()
        return f"{self.RepositoryUrl}/blob/{quote(self.Branch, safe='')}/{quote(Relative, safe='/')}"

    def ResolveLink(self, Target: str) -> str:
        Target = Target.strip().removeprefix("<").removesuffix(">")
        Parts = urlsplit(Target)
        if Parts.scheme:
            return Target if Parts.scheme.lower() in {"https", "http", "mailto"} else "#"
        if Parts.netloc:
            return "#"
        if not Parts.path:
            return Target
        FilePath = (self.Source.parent / unquote(Parts.path)).resolve()
        if not FilePath.is_relative_to(ProjectFolder):
            raise ValueError(f"A link leaves the project in {self.Source.name}: {Target}")
        if FilePath in self.Routes:
            return urlunsplit(("", "", self.Routes[FilePath], Parts.query, Parts.fragment))
        if not FilePath.exists():
            raise ValueError(f"A link in {self.Source.name} leads nowhere: {Target}")
        return self.SourceUrl(FilePath) + (f"#{Parts.fragment}" if Parts.fragment else "")


    def RenderInline(self, Text: str) -> str:
        Finished: list[str] = []

        def Protect(Value: str) -> str:
            Finished.append(Value)
            return f"\x00{len(Finished) - 1}\x00"

        def RenderLink(Match: re.Match[str]) -> str:
            IsImage, Label, Target = Match[1], Match[2], Match[3]
            Url = html.escape(self.ResolveLink(Target), quote=True)
            if IsImage:
                return Protect(f'<img src="{Url}" alt="{html.escape(RemoveMarkup(Label), quote=True)}" loading="lazy">')
            return Protect(f'<a href="{Url}">{AddEmphasis(html.escape(Label))}</a>')

        Text = re.sub(r"(`+)(.+?)\1", lambda Match: Protect(f"<code>{html.escape(Match[2])}</code>"), Text)
        Text = re.sub(r"(!?)\[([^\]]+)\]\((<[^>]+>|[^\s)]+)\)", RenderLink, Text)
        Text = AddEmphasis(html.escape(Text))
        Text = re.sub(r"\\([\\`*_{}\[\]()#+\-.!|>])", r"\1", Text)
        while "\x00" in Text:
            Text = re.sub(r"\x00(\d+)\x00", lambda Match: Finished[int(Match[1])], Text)
        return Text


    # Blocks

    def Render(self, Text: str) -> str:
        Lines = Text.splitlines()
        Output: list[str] = []
        Index = 0
        while Index < len(Lines):
            if not Lines[Index].strip():
                Index += 1
                continue
            Block, Index = self.ChooseBlock(Lines, Index)(Lines, Index)
            Output.append(Block)
        return "\n".join(Output)

    def ChooseBlock(self, Lines: list[str], Index: int):
        Line = Lines[Index]
        if CodePattern.match(Line):
            return self.RenderCode
        if HeadingPattern.match(Line):
            return self.RenderHeading
        if LinePattern.fullmatch(Line):
            return lambda Lines, Index: ("<hr>", Index + 1)
        if IsTableStart(Lines, Index):
            return self.RenderTable
        if ListPattern.match(Line):
            return self.RenderList
        if Line.startswith(">"):
            return self.RenderQuote
        return self.RenderParagraph

    def RenderCode(self, Lines: list[str], Index: int) -> tuple[str, int]:
        Fence = CodePattern.match(Lines[Index])
        Marker, Language = Fence[1], Fence[2].strip().split(" ", 1)[0]
        EndPattern = re.compile(r"\s*" + re.escape(Marker[0]) + "{" + str(len(Marker)) + r",}\s*")
        End = Index + 1
        while End < len(Lines) and not EndPattern.fullmatch(Lines[End]):
            End += 1
        if End == len(Lines):
            raise ValueError(f"Code without an end in {self.Source.name}")
        Code = html.escape("\n".join(Lines[Index + 1:End]))
        Label = html.escape(Language or "text", quote=True)
        Class = f' class="language-{Label}"' if Language else ""
        Block = f'<div class="code-block"><span class="code-label">{Label}</span><pre><code{Class}>{Code}\n</code></pre></div>'
        return Block, End + 1

    def RenderHeading(self, Lines: list[str], Index: int) -> tuple[str, int]:
        Match = HeadingPattern.match(Lines[Index])
        Level, Title = len(Match[1]), Match[2]
        Id = re.sub(r"[^\w\- ]", "", RemoveMarkup(Title).lower()).replace(" ", "-") or "section"
        Count = self.UsedIds.get(Id, 0)
        self.UsedIds[Id] = Count + 1
        if Count > 0:
            Id = f"{Id}-{Count}"
        self.Headings.append((Level, RemoveMarkup(Title), Id))
        return f'<h{Level} id="{Id}">{self.RenderInline(Title)}</h{Level}>', Index + 1

    def RenderTable(self, Lines: list[str], Index: int) -> tuple[str, int]:
        Headers = SplitRow(Lines[Index])
        Rows = []
        Index += 2
        while Index < len(Lines) and Lines[Index].strip() and "|" in Lines[Index]:
            Rows.append(SplitRow(Lines[Index]))
            Index += 1
        for Row in Rows:
            if len(Row) != len(Headers):
                raise ValueError(f"A table row in {self.Source.name} has the wrong number of cells: {Row}")
        HeaderCells = "".join(f'<th scope="col">{self.RenderInline(Cell)}</th>' for Cell in Headers)
        Body = "\n".join("<tr>" + "".join(f"<td>{self.RenderInline(Cell)}</td>" for Cell in Row) + "</tr>" for Row in Rows)
        Block = ('<div class="table-scroll" tabindex="0" role="region" aria-label="Scrollable table"><table>\n'
                 f"<thead><tr>{HeaderCells}</tr></thead>\n<tbody>\n{Body}\n</tbody></table></div>")
        return Block, Index

    def RenderList(self, Lines: list[str], Index: int) -> tuple[str, int]:
        First = ListPattern.match(Lines[Index])
        Indent, IsNumbered = len(First[1]), First[2][0].isdigit()
        Items = []
        while Index < len(Lines):
            Match = ListPattern.match(Lines[Index])
            if not Match or len(Match[1]) != Indent or Match[2][0].isdigit() != IsNumbered:
                break
            Body = [Match[3]]
            Index += 1
            while Index < len(Lines):
                Line = Lines[Index]
                Spaces = len(Line) - len(Line.lstrip())
                if not Line or Spaces <= Indent:
                    break
                Body.append(Line[min(Match.start(3), Spaces):])
                Index += 1
            Items.append("<li>" + self.Render("\n".join(Body)) + "</li>")
            if Index + 1 < len(Lines) and not Lines[Index].strip() and ListPattern.match(Lines[Index + 1]):
                Index += 1
        Tag = "ol" if IsNumbered else "ul"
        return f"<{Tag}>\n" + "\n".join(Items) + f"\n</{Tag}>", Index

    def RenderQuote(self, Lines: list[str], Index: int) -> tuple[str, int]:
        Body = []
        while Index < len(Lines) and Lines[Index].startswith(">"):
            Body.append(Lines[Index].removeprefix(">").removeprefix(" "))
            Index += 1
        return "<blockquote>" + self.Render("\n".join(Body)) + "</blockquote>", Index

    def RenderParagraph(self, Lines: list[str], Index: int) -> tuple[str, int]:
        Body = [Lines[Index].strip()]
        Index += 1
        while Index < len(Lines) and Lines[Index].strip() and self.ChooseBlock(Lines, Index) == self.RenderParagraph:
            Body.append(Lines[Index].strip())
            Index += 1
        return "<p>" + self.RenderInline(" ".join(Body)) + "</p>", Index
