#!/usr/bin/env python3
from __future__ import annotations

import argparse
from itertools import product
from pathlib import Path
import re
import string
import sys

Keywords = {
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "if", "in",
    "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while",
}
ReservedWords = Keywords | {"self", "continue", "type", "export", "typeof"}
Operators = sorted([
    "...", "..=", "//=", "..", "==", "~=", "<=", ">=", "//", "::", "->", "+=", "-=", "*=", "/=", "%=", "^=",
    "+", "-", "*", "/", "%", "^", "#", "&", "~", "|", "<", ">", "=", "(", ")", "{", "}", "[", "]", ";", ":",
    ",", ".", "?", "@",
], key=len, reverse=True)
Compound = {"+=", "-=", "*=", "/=", "//=", "%=", "^=", "..="}
Unary = {"-", "not", "#"}
Binary = {"+", "-", "*", "/", "//", "%", "^", "..", "==", "~=", "<", "<=", ">", ">=", "and", "or"}
PooledGlobals = {
    "type", "typeof", "pcall", "tostring", "tonumber", "error", "select", "table", "math", "string",
    "coroutine", "task", "os", "game", "setmetatable", "getmetatable", "rawget", "rawequal",
}
Number = re.compile(r"0[xX][0-9a-fA-F_]+|0[bB][01_]+|(?:\d[\d_]*(?:\.[\d_]*)?|\.\d[\d_]*)(?:[eE][+-]?\d+)?")
LongOpen = re.compile(r"\[(=*)\[")
MaxPooled = 60


class Unsupported(Exception):
    pass


# Splitting the script into tokens

class LuauToken:
    __slots__ = ("Kind", "Text", "Variable", "IsGlobal", "Poolable")

    def __init__(self, Kind: str, Text: str):
        self.Kind, self.Text = Kind, Text
        self.Variable = None
        self.IsGlobal = False
        self.Poolable = Kind == "string"


class LocalVariable:
    __slots__ = ("Name", "StartIndex", "EndIndex", "Uses", "Fixed", "Renamed")

    def __init__(self, Name: str, StartIndex: int, Fixed: bool = False):
        self.Name, self.StartIndex, self.EndIndex, self.Uses, self.Fixed = Name, StartIndex, StartIndex, 0, Fixed
        self.Renamed = Name


def Tokenize(Source: str) -> list[LuauToken]:
    Tokens, Position, Length = [], 0, len(Source)
    while Position < Length:
        Character = Source[Position]
        if Character in " \t\r\n\f\v":
            Position += 1
        elif Source.startswith("--", Position):
            LongBracket = LongOpen.match(Source, Position + 2)
            if LongBracket:
                Close = Source.find("]" + LongBracket[1] + "]", LongBracket.end())
                if Close < 0:
                    raise Unsupported("unterminated long comment")
                Position = Close + len(LongBracket[1]) + 2
            else:
                Newline = Source.find("\n", Position)
                Position = Length if Newline < 0 else Newline
        elif Character == "[" and LongOpen.match(Source, Position):
            LongBracket = LongOpen.match(Source, Position)
            Close = Source.find("]" + LongBracket[1] + "]", LongBracket.end())
            if Close < 0:
                raise Unsupported("unterminated long string")
            EndIndex = Close + len(LongBracket[1]) + 2
            Tokens.append(LuauToken("string", Source[Position:EndIndex]))
            Position = EndIndex
        elif Character in "\"'":
            End = Position + 1
            while True:
                if End >= Length or Source[End] == "\n":
                    raise Unsupported("unterminated string")
                if Source[End] == "\\":
                    End += 2
                    continue
                End += 1
                if Source[End - 1] == Character:
                    break
            Tokens.append(LuauToken("string", Source[Position:End]))
            Position = End
        elif Character == "`":
            raise Unsupported("interpolated strings")
        elif Character.isdigit() or (Character == "." and Position + 1 < Length and Source[Position + 1].isdigit()):
            Match = Number.match(Source, Position)
            Tokens.append(LuauToken("number", Match[0]))
            Position = Match.end()
        elif Character.isalpha() or Character == "_":
            End = Position
            while End < Length and (Source[End].isalnum() or Source[End] == "_"):
                End += 1
            Word = Source[Position:End]
            Tokens.append(LuauToken("keyword" if Word in Keywords else "name", Word))
            Position = End
        else:
            for Operator in Operators:
                if Source.startswith(Operator, Position):
                    Tokens.append(LuauToken("op", Operator))
                    Position += len(Operator)
                    break
            else:
                raise Unsupported(f"unexpected character {Character!r}")
    Tokens.append(LuauToken("eof", ""))
    return Tokens


# Finding the variable of each name

class NameScope:
    def __init__(self, Parent: "Scope | None"):
        self.Parent, self.Names, self.Variables = Parent, {}, []


class LuauParser:
    def __init__(self, Tokens: list[LuauToken]):
        self.Tokens, self.Position = Tokens, 0
        self.Inner = NameScope(None)
        self.Variables: list[LocalVariable] = []
        self.StatementStarts: set[int] = set()

    def Peek(self, Offset: int = 0) -> LuauToken:
        return self.Tokens[min(self.Position + Offset, len(self.Tokens) - 1)]

    def Check(self, Text: str, Offset: int = 0) -> bool:
        Current = self.Peek(Offset)
        return Current.Kind in ("op", "keyword") and Current.Text == Text

    def Accept(self, Text: str) -> bool:
        if self.Check(Text):
            self.Position += 1
            return True
        return False

    def Expect(self, Text: str) -> None:
        if not self.Accept(Text):
            raise Unsupported(f"expected {Text!r} near token {self.Position} ({self.Peek().Text!r})")

    def Name(self) -> int:
        if self.Peek().Kind != "name":
            raise Unsupported(f"expected a name near token {self.Position} ({self.Peek().Text!r})")
        self.Position += 1
        return self.Position - 1

    def RejectAnnotation(self) -> None:
        if self.Check(":") or self.Check("::") or self.Check("<"):
            raise Unsupported(f"type syntax near token {self.Position}")

    def Open(self) -> None:
        self.Inner = NameScope(self.Inner)

    def Close(self) -> None:
        for Variable in self.Inner.Variables:
            Variable.EndIndex = self.Position
        self.Inner = self.Inner.Parent

    def Declare(self, Index: int) -> None:
        Current = self.Tokens[Index]
        Variable = LocalVariable(Current.Text, Index)
        Variable.Uses = 1
        Current.Variable = Variable
        self.Inner.Names[Current.Text] = Variable
        self.Inner.Variables.append(Variable)
        self.Variables.append(Variable)

    def Reference(self, Index: int) -> None:
        Current, Inner = self.Tokens[Index], self.Inner
        while Inner:
            Variable = Inner.Names.get(Current.Text)
            if Variable:
                Variable.Uses += 1
                Current.Variable = Variable
                return
            Inner = Inner.Parent
        Current.IsGlobal = True

    def Chunk(self) -> None:
        self.Block()
        if self.Peek().Kind != "eof":
            raise Unsupported(f"unexpected {self.Peek().Text!r} at token {self.Position}")
        self.Close()

    def Block(self) -> None:
        while True:
            Current = self.Peek()
            if Current.Kind == "eof" or (Current.Kind == "keyword" and Current.Text in ("end", "else", "elseif", "until")):
                return
            if self.Check("return"):
                self.StatementStarts.add(self.Position)
                self.Position += 1
                if not (self.Peek().Kind == "eof" or self.Check(";") or any(self.Check(Word) for Word in ("end", "else", "elseif", "until"))):
                    self.Expressions()
                self.Accept(";")
                return
            self.Statement()

    def ScopedBlock(self) -> None:
        self.Open()
        self.Block()
        self.Close()

    def Statement(self) -> None:
        self.StatementStarts.add(self.Position)
        Current = self.Peek()
        if self.Accept(";") or self.Accept("break"):
            return
        if self.Accept("if"):
            self.Expression()
            self.Expect("then")
            self.ScopedBlock()
            while self.Accept("elseif"):
                self.Expression()
                self.Expect("then")
                self.ScopedBlock()
            if self.Accept("else"):
                self.ScopedBlock()
            self.Expect("end")
        elif self.Accept("while"):
            self.Expression()
            self.Expect("do")
            self.ScopedBlock()
            self.Expect("end")
        elif self.Accept("do"):
            self.ScopedBlock()
            self.Expect("end")
        elif self.Accept("for"):
            Names = [self.Name()]
            self.RejectAnnotation()
            if self.Accept("="):
                self.Expression()
                self.Expect(",")
                self.Expression()
                if self.Accept(","):
                    self.Expression()
            else:
                while self.Accept(","):
                    Names.append(self.Name())
                    self.RejectAnnotation()
                self.Expect("in")
                self.Expressions()
            self.Expect("do")
            self.Open()
            for Index in Names:
                self.Declare(Index)
            self.Block()
            self.Close()
            self.Expect("end")
        elif self.Accept("repeat"):
            self.Open()
            self.Block()
            self.Expect("until")
            self.Expression()
            self.Close()
        elif self.Accept("function"):
            self.Reference(self.Name())
            Method = False
            while self.Check(".") or self.Check(":"):
                Method = self.Check(":")
                self.Position += 1
                self.Name()
                if Method:
                    break
            self.FunctionBody(Method)
        elif self.Accept("local"):
            if self.Accept("function"):
                Index = self.Name()
                self.Declare(Index)
                self.FunctionBody(False)
            else:
                Names = [self.Name()]
                self.RejectAnnotation()
                while self.Accept(","):
                    Names.append(self.Name())
                    self.RejectAnnotation()
                if self.Accept("="):
                    self.Expressions()
                for Index in Names:
                    self.Declare(Index)
        elif Current.Kind == "name" and Current.Text == "continue" and self.Peek(1).Kind in ("keyword", "eof"):
            self.Position += 1
        elif Current.Kind == "name" and Current.Text in ("type", "export") and self.Peek(1).Kind == "name":
            raise Unsupported("type declarations")
        else:
            self.Suffixed()
            if self.Check("=") or self.Check(","):
                while self.Accept(","):
                    self.Suffixed()
                self.Expect("=")
                self.Expressions()
            elif self.Peek().Kind == "op" and self.Peek().Text in Compound:
                self.Position += 1
                self.Expression()

    def FunctionBody(self, Method: bool) -> None:
        self.Expect("(")
        self.Open()
        if Method:
            Variable = LocalVariable("self", self.Position, Fixed=True)
            self.Inner.Names["self"] = Variable
            self.Inner.Variables.append(Variable)
        if not self.Check(")"):
            while True:
                if self.Accept("..."):
                    self.RejectAnnotation()
                    break
                self.Declare(self.Name())
                self.RejectAnnotation()
                if not self.Accept(","):
                    break
        self.Expect(")")
        self.RejectAnnotation()
        self.Block()
        self.Close()
        self.Expect("end")

    def Expressions(self) -> None:
        self.Expression()
        while self.Accept(","):
            self.Expression()

    def Expression(self) -> None:
        while True:
            while any(self.Check(Symbol) for Symbol in Unary):
                self.Position += 1
            self.Simple()
            Current = self.Peek()
            if Current.Kind in ("op", "keyword") and Current.Text in Binary:
                self.Position += 1
                continue
            return

    def Simple(self) -> None:
        Current = self.Peek()
        if Current.Kind in ("number", "string") or (Current.Kind == "keyword" and Current.Text in ("nil", "true", "false")) or self.Check("..."):
            self.Position += 1
        elif self.Accept("function"):
            self.FunctionBody(False)
        elif self.Check("{"):
            self.Table()
        elif self.Accept("if"):
            self.Expression()
            self.Expect("then")
            self.Expression()
            while self.Accept("elseif"):
                self.Expression()
                self.Expect("then")
                self.Expression()
            self.Expect("else")
            self.Expression()
        else:
            self.Suffixed()
        if self.Check("::"):
            raise Unsupported("type assertions")

    def Suffixed(self) -> None:
        if self.Peek().Kind == "name":
            self.Reference(self.Name())
        elif self.Accept("("):
            self.Expression()
            self.Expect(")")
        else:
            raise Unsupported(f"unexpected {self.Peek().Text!r} at token {self.Position}")
        while True:
            if self.Accept("."):
                self.Name()
            elif self.Accept("["):
                self.Expression()
                self.Expect("]")
            elif self.Accept(":"):
                self.Name()
                self.Arguments()
            elif self.Check("(") or self.Check("{") or self.Peek().Kind == "string":
                self.Arguments()
            else:
                return

    def Arguments(self) -> None:
        if self.Accept("("):
            if not self.Check(")"):
                self.Expressions()
            self.Expect(")")
        elif self.Check("{"):
            self.Table()
        elif self.Peek().Kind == "string":
            self.Peek().Poolable = False
            self.Position += 1
        else:
            raise Unsupported(f"expected call arguments at token {self.Position}")

    def Table(self) -> None:
        self.Expect("{")
        while not self.Check("}"):
            if self.Accept("["):
                self.Expression()
                self.Expect("]")
                self.Expect("=")
                self.Expression()
            elif self.Peek().Kind == "name" and self.Check("=", 1):
                self.Position += 2
                self.Expression()
            else:
                self.Expression()
            if not (self.Accept(",") or self.Accept(";")):
                break
        self.Expect("}")


# Writing the small version

def ShortNames():
    First = string.ascii_letters + "_"
    Rest = First + string.digits
    yield from First
    for TailLength in range(1, 4):
        for Tail in product(Rest, repeat=TailLength):
            for Head in First:
                yield Head + "".join(Tail)


def NeedsSpace(Previous: LuauToken | None, Text: str) -> bool:
    if Previous is None or not Text:
        return False
    Last, Next = Previous.Text[-1], Text[0]
    Word = lambda Letter: Letter.isalnum() or Letter == "_"
    if Word(Last) and Word(Next):
        return True
    if Previous.Kind == "number" and (Word(Next) or Next == "."):
        return True
    return (Last == "-" and Next == "-") or (Last == "." and (Next == "." or Next.isdigit())) or (Last == "[" and Next in "[=")


def Minify(Source: str) -> str:
    Tokens = Tokenize(Source)
    Parsed = LuauParser(Tokens)
    Parsed.Chunk()
    GlobalsUsed = {Current.Text for Current in Tokens if Current.IsGlobal}
    Forbidden = ReservedWords | GlobalsUsed

    Counts: dict[tuple[str, str], int] = {}
    for Current in Tokens:
        if (Current.Kind == "string" and Current.Poolable) or (Current.IsGlobal and Current.Text in PooledGlobals):
            Key = ("string" if Current.Kind == "string" else "global", Current.Text)
            Counts[Key] = Counts.get(Key, 0) + 1
    Savings = {Key: Count * (len(Key[1]) - 2) - (len(Key[1]) + 4) for Key, Count in Counts.items()}
    Pooled = sorted((Key for Key in Counts if Savings[Key] > 0), key=lambda Key: -Savings[Key])[:MaxPooled]
    Pool: dict[tuple[str, str], LocalVariable] = {}
    for Key in Pooled:
        Variable = LocalVariable(Key[1], -1)
        Variable.EndIndex, Variable.Uses = len(Tokens) + 1, Counts[Key] + 1
        Pool[Key] = Variable

    Candidates = [Variable for Variable in Parsed.Variables if not Variable.Fixed] + list(Pool.values())
    Candidates.sort(key=lambda Variable: -Variable.Uses)
    Taken: dict[str, list[LocalVariable]] = {}
    for Variable in Candidates:
        for Name in ShortNames():
            if Name in Forbidden:
                continue
            if all(Other.EndIndex < Variable.StartIndex or Variable.EndIndex < Other.StartIndex for Other in Taken.get(Name, ())):
                Variable.Renamed = Name
                Taken.setdefault(Name, []).append(Variable)
                break

    Output: list[str] = []
    Previous: LuauToken | None = None

    def Emit(Current: LuauToken, Text: str) -> None:
        nonlocal Previous
        if NeedsSpace(Previous, Text):
            Output.append(" ")
        Output.append(Text)
        Previous = LuauToken(Current.Kind, Text)

    if Pool:
        Emit(LuauToken("keyword", "local"), "local")
        for Order, Variable in enumerate(Pool.values()):
            if Order:
                Emit(LuauToken("op", ","), ",")
            Emit(LuauToken("name", Variable.Renamed), Variable.Renamed)
        Emit(LuauToken("op", "="), "=")
        for Order, (Kind, Text) in enumerate(Pool):
            if Order:
                Emit(LuauToken("op", ","), ",")
            Emit(LuauToken("string" if Kind == "string" else "name", Text), Text)

    for Index, Current in enumerate(Tokens[:-1]):
        Text = Current.Text
        if Current.Variable is not None:
            Text = Current.Variable.Renamed
        elif Current.IsGlobal and ("global", Text) in Pool:
            Text = Pool[("global", Text)].Renamed
        elif Current.Kind == "string" and Current.Poolable and ("string", Text) in Pool:
            Text = Pool[("string", Text)].Renamed
        if Index in Parsed.StatementStarts and Text == "(" and Previous is not None:
            Emit(LuauToken("op", ";"), ";")
        Emit(Current, Text)
    return "".join(Output) + "\n"


def Main() -> None:
    Parsed = argparse.ArgumentParser(description="Makes a Luau script as small as possible, for releases.")
    Parsed.add_argument("input", type=Path)
    Parsed.add_argument("-o", "--output", type=Path, required=True)
    Arguments = Parsed.parse_args()
    Source = Arguments.input.read_text(encoding="utf-8-sig")
    try:
        Result = Minify(Source)
    except Unsupported as Error:
        sys.exit(f"{Arguments.input}: cannot minify safely: {Error}")
    Arguments.output.parent.mkdir(parents=True, exist_ok=True)
    Arguments.output.write_text(Result, encoding="utf-8", newline="\n")
    print(f"{Arguments.input.name}: {len(Source.encode()):,} -> {len(Result.encode()):,} bytes")


if __name__ == "__main__":
    Main()
