#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import html
from html.parser import HTMLParser
from pathlib import Path
import re
import shutil
from urllib.parse import unquote, urlsplit

from Markdown import MarkdownRenderer, ProjectFolder


SiteFolder = ProjectFolder / "Site"
WebAssemblyFolder = ProjectFolder / "Artifacts" / "WebAssembly"

Guides = (
    ("Introduction.md", "docs.html", "Introduction"),
    ("GettingStarted.md", "getting-started.html", "Installation"),
    ("Customization.md", "customization.html", "Customization"),
    ("CommandLine.md", "setups.html", "CLI and integrations"),
    ("Options.md", "options.html", "All options"),
    ("Building.md", "building.html", "Build from source"),
)
DiscordUrl = "https://discord.gg/taze"
TitleFontUrl = "https://cdn.fontshare.com/wf/NWBQYJIM7GCZ5XWD7D26ARB3VDY55ZRT/K63EV2KZIGKLE7RANQ2U42S6SVHU5RJ7/X6XYTKIVDUW7GZTZPZNN4EUM5KH54KHF.woff2"


def ReadText(FilePath: Path) -> str:
    return FilePath.read_text(encoding="utf-8-sig")


def WriteText(FilePath: Path, Text: str) -> None:
    FilePath.parent.mkdir(parents=True, exist_ok=True)
    FilePath.write_text(Text, encoding="utf-8", newline="\n")


def ReadVersion() -> str:
    Match = re.search(r"project\(AstraDecompiler VERSION ([\d.]+)", ReadText(ProjectFolder / "CMakeLists.txt"))
    if not Match:
        raise ValueError("CMakeLists.txt does not contain the version")
    return Match[1]


# Files that are copied

def EmptyFolder(Folder: Path) -> None:
    if not Folder.exists():
        return
    if any(Folder.iterdir()) and not (Folder / ".nojekyll").is_file():
        raise SystemExit(f"{Folder} contains something else than an older build of the website.")
    for Entry in Folder.iterdir():
        if Entry.name == ".git":
            continue
        if Entry.is_dir():
            shutil.rmtree(Entry)
        else:
            Entry.unlink()


def CopyFiles(Output: Path) -> None:
    for Name in ("astra.js", "astra.wasm"):
        if not (WebAssemblyFolder / Name).is_file():
            raise SystemExit(f"{WebAssemblyFolder / Name} is missing. Run Site/BuildWebAssembly.py first.")

    EmptyFolder(Output)
    WriteText(Output / ".nojekyll", "")
    shutil.copytree(SiteFolder / "Assets", Output / "Assets")
    shutil.copytree(SiteFolder / "Styles", Output / "Styles")
    shutil.copytree(SiteFolder / "Scripts", Output / "Scripts")
    (Output / "WebAssembly").mkdir()
    for Name in ("astra.js", "astra.wasm"):
        shutil.copyfile(WebAssemblyFolder / Name, Output / "WebAssembly" / Name)
    shutil.copyfile(ProjectFolder / "Documentation" / "Licenses" / "Luau.txt", Output / "luau-license.txt")


# Pages

def FillTemplate(Template: Path, Values: dict[str, str]) -> str:
    def FindValue(Match: re.Match[str]) -> str:
        if Match[1] not in Values:
            raise ValueError(f"{Template.name} uses the unknown value {Match[0]}")
        return Values[Match[1]]
    return re.sub(r"@@([A-Z_]+)@@", FindValue, ReadText(Template))


def OpenInNewTab(Page: str) -> str:
    return re.sub(r'<a\b(?=[^>]*\bhref="https?:)[^>]*(?=>)', r'\g<0> target="_blank" rel="noopener noreferrer"', Page)


def MarkCurrent(IsCurrent: bool) -> str:
    return ' aria-current="page"' if IsCurrent else ""


def MakeTitleFont() -> str:
    return (f'<link rel="preload" href="{TitleFontUrl}" as="font" type="font/woff2" crossorigin>'
            f'<style>@font-face {{ font-family: "Satoshi"; src: url("{TitleFontUrl}") format("woff2"); font-weight: 300 900; font-display: swap; }}</style>')


def MakeIconLink(Address: str, Icon: str, Label: str) -> str:
    return (f'<a class="icon-link" href="{Address}" aria-label="{Label}" title="{Label}">'
            f'<svg viewBox="0 0 24 24" aria-hidden="true"><use href="Assets/icons.svg#{Icon}"/></svg></a>')


def MakeTopbar(CurrentPage: str, RepositoryUrl: str, HasMenu: bool = False) -> str:
    Links = "".join(f'<a href="{Page}"{MarkCurrent(Page == CurrentPage)}>{Label}</a>'
                    for Page, Label in (("docs.html", "Docs"), ("decompile.html", "Decompile")))
    Links += f'<a class="hide-small" href="{RepositoryUrl}/releases/latest">Download</a>'
    Links += MakeIconLink(RepositoryUrl, "github", "Astra on GitHub")
    Links += MakeIconLink(DiscordUrl, "discord", "Join the Astra Discord")
    Menu = '<button type="button" class="menu-toggle" aria-controls="docs-nav" aria-expanded="false">Menu</button>' if HasMenu else ""
    return ('<header class="topbar"><a class="brand" href="index.html" aria-label="Astra home">Astra</a>'
            f'<nav aria-label="Site">{Links}</nav>{Menu}</header>')


def MakeSectionList(Headings: list[tuple[int, str, str]]) -> str:
    Items = "".join(f'<li class="toc-level-{Level}"><a href="#{Id}">{html.escape(Title)}</a></li>'
                    for Level, Title, Id in Headings if Level in (2, 3))
    if not Items:
        return '<aside class="toc" aria-hidden="true"></aside>'
    return f'<aside class="toc" aria-label="On this page"><p>On this page</p><ul>{Items}</ul></aside>'


def MakePager(Position: int) -> str:
    Pager = ""
    if Position > 0:
        _, Page, Label = Guides[Position - 1]
        Pager += f'<a class="previous" href="{Page}"><span>Previous</span>{Label}</a>'
    if Position + 1 < len(Guides):
        _, Page, Label = Guides[Position + 1]
        Pager += f'<a class="next" href="{Page}"><span>Next</span>{Label}</a>'
    return Pager


def BuildGuide(Position: int, Shared: dict[str, str], RepositoryUrl: str, Branch: str) -> str:
    FileName, CurrentPage, _ = Guides[Position]
    Source = ProjectFolder / "Documentation" / FileName
    Routes = {(ProjectFolder / "Documentation" / Name).resolve(): Page for Name, Page, _ in Guides}
    Renderer = MarkdownRenderer(Source, Routes, RepositoryUrl, Branch)
    Article = Renderer.Render(ReadText(Source))
    if Position == 0:
        Article = Article.replace("<ul>", '<ul class="doc-cards">', 1)
    Menu = "".join(f'<li><a href="{Page}"{MarkCurrent(Page == CurrentPage)}>{Label}</a></li>' for _, Page, Label in Guides)
    return FillTemplate(SiteFolder / "Pages" / "Guide.html", {
        **Shared,
        "TITLE": html.escape(Renderer.Headings[0][1]),
        "TOPBAR": MakeTopbar("docs.html", RepositoryUrl, HasMenu=True),
        "GUIDES": Menu,
        "ARTICLE": Article,
        "PAGER": MakePager(Position),
        "SECTIONS": MakeSectionList(Renderer.Headings),
        "SOURCE_URL": html.escape(Renderer.SourceUrl(Source), quote=True),
    })


def BuildPages(Output: Path, Version: str, RepositoryUrl: str, Branch: str) -> None:
    ReleaseUrl = RepositoryUrl + "/releases/latest"
    Shared = {"VERSION": Version, "RELEASE_URL": ReleaseUrl, "DISCORD_URL": DiscordUrl, "REPOSITORY_URL": RepositoryUrl,
              "TITLE_FONT": MakeTitleFont()}
    for Name in ("code", "download", "upload"):
        Shared["ICON_" + Name.upper()] = f'<svg class="icon" aria-hidden="true"><use href="Assets/icons.svg#{Name}"/></svg>'

    Pages = {
        "index.html": FillTemplate(SiteFolder / "Pages" / "Landing.html",
                                   {**Shared, "TOPBAR": MakeTopbar("index.html", RepositoryUrl)}),
        "decompile.html": FillTemplate(SiteFolder / "Pages" / "Decompile.html",
                                       {**Shared, "TOPBAR": MakeTopbar("decompile.html", RepositoryUrl)}),
    }
    for Position, (_, Page, _) in enumerate(Guides):
        Pages[Page] = BuildGuide(Position, Shared, RepositoryUrl, Branch)
    for Name, Text in Pages.items():
        WriteText(Output / Name, OpenInNewTab(Text))


# New addresses for changed files

def AddBuildId(Output: Path) -> None:
    Hash = hashlib.sha256()
    for Folder in ("Assets", "Scripts", "Styles", "WebAssembly"):
        for FilePath in sorted((Output / Folder).rglob("*.*")):
            Hash.update(FilePath.read_bytes())
    BuildId = Hash.hexdigest()[:8]
    for Page in Output.glob("*.html"):
        Addresses = r'((?:href|src)="(?!Assets/Fonts/)(?:Assets|Scripts|Styles|WebAssembly)/[^"?#]+)'
        WriteText(Page, re.sub(Addresses, rf"\1?v={BuildId}", ReadText(Page)))
    for Script in (Output / "Scripts").glob("*.js"):
        WriteText(Script, re.sub(r'("(?:\.{1,2}|Assets)/[^"?#]+\.\w+)"', rf'\1?v={BuildId}"', ReadText(Script)))


# Checking the result

class LinkCollector(HTMLParser):
    def __init__(self):
        super().__init__()
        self.Links: list[str] = []
        self.Ids: set[str] = set()

    def handle_starttag(self, Tag, Attributes):
        for Name, Value in Attributes:
            if Name == "id":
                if Value in self.Ids:
                    raise ValueError(f"Two elements have the id {Value}")
                self.Ids.add(Value)
            elif Name in ("href", "src") and Value:
                self.Links.append(Value)


def CheckLinks(Output: Path) -> int:
    Collected = {}
    for Page in [*Output.glob("*.html"), *(Output / "Assets").rglob("*.svg")]:
        Collected[Page.resolve()] = Collector = LinkCollector()
        Collector.feed(ReadText(Page))
    Count = 0
    for Page, Collector in Collected.items():
        for Link in Collector.Links:
            Parts = urlsplit(Link)
            if Parts.scheme or Parts.netloc:
                continue
            Target = (Page.parent / unquote(Parts.path)).resolve() if Parts.path else Page
            if Parts.path.startswith("/") or not Target.is_file():
                raise ValueError(f"A link in {Page.name} leads nowhere: {Link}")
            if Parts.fragment and Target in Collected and unquote(Parts.fragment) not in Collected[Target].Ids:
                raise ValueError(f"A link in {Page.name} leads to a missing heading: {Link}")
            Count += 1
    return Count


def Main() -> None:
    Parser = argparse.ArgumentParser(description="Builds the website into Artifacts/Site. Run BuildWebAssembly.py first.")
    Parser.add_argument("--output", type=Path, default=ProjectFolder / "Artifacts" / "Site")
    Parser.add_argument("--repository", default="taze292/astra", help="for links to files on GitHub")
    Parser.add_argument("--branch", default="main", help="for links to files on GitHub")
    Arguments = Parser.parse_args()
    if not re.fullmatch(r"[\w.-]+/[\w.-]+", Arguments.repository):
        Parser.error("--repository has to look like owner/name")

    Output = Arguments.output.resolve()
    Version = ReadVersion()
    CopyFiles(Output)
    BuildPages(Output, Version, f"https://github.com/{Arguments.repository}", Arguments.branch)
    AddBuildId(Output)
    print(f"Built {len(Guides) + 2} pages in {Output} and checked {CheckLinks(Output)} links.")


if __name__ == "__main__":
    Main()
