"use strict";

// Colors for Luau code

const Keywords = [
    "and", "break", "continue", "do", "else", "elseif", "end", "export", "false", "for", "function", "if", "in",
    "local", "nil", "not", "or", "repeat", "return", "then", "true", "type", "until", "while",
];

const TokenPatterns = {
    comment: String.raw`--\[(?<CommentLevel>=*)\[[\s\S]*?\]\k<CommentLevel>\](?:--)?|--[^\n]*`,
    string: String.raw`\[(?<StringLevel>=*)\[[\s\S]*?\]\k<StringLevel>\]`
        + String.raw`|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'` + "|`(?:\\\\.|[^`\\\\])*`",
    keyword: String.raw`\b(?:${Keywords.join("|")})\b`,
    number: String.raw`\b0x[\da-fA-F_]+\b|\b\d+(?:\.\d+)?(?:e[+-]?\d+)?\b`,
    function: String.raw`\b[A-Za-z_]\w*(?=\s*\()`,
};
const TokenPattern = new RegExp(
    Object.entries(TokenPatterns).map(([Kind, Pattern]) => `(?<${Kind}>${Pattern})`).join("|"), "g");

window.HighlightLuau = function (Code) {
    const Text = Code.textContent;
    const Colored = document.createDocumentFragment();
    let End = 0;
    for (const Match of Text.matchAll(TokenPattern)) {
        const Kind = Object.keys(TokenPatterns).find((Name) => Match.groups[Name] !== undefined);
        const Token = document.createElement("span");
        Token.className = `token-${Kind}`;
        Token.textContent = Match[0];
        Colored.append(Text.slice(End, Match.index), Token);
        End = Match.index + Match[0].length;
    }
    Colored.append(Text.slice(End));
    Code.replaceChildren(Colored);
};

for (const Code of document.querySelectorAll("pre code.language-luau")) {
    window.HighlightLuau(Code);
}

// Copy buttons

window.CopyText = async function (Button, Text) {
    await navigator.clipboard.writeText(Text);
    Button.textContent = "Copied";
    setTimeout(() => { Button.textContent = "Copy"; }, 1400);
};

for (const Block of document.querySelectorAll(".code-block")) {
    const Button = document.createElement("button");
    Button.type = "button";
    Button.className = "copy";
    Button.textContent = "Copy";
    Button.addEventListener("click", () => window.CopyText(Button, Block.querySelector("pre").textContent));
    Block.append(Button);
}

// Menu on phones

const MenuButton = document.querySelector(".menu-toggle");

function SetMenuOpen(IsOpen) {
    document.body.classList.toggle("menu-open", IsOpen);
    MenuButton.setAttribute("aria-expanded", String(IsOpen));
}

if (MenuButton) {
    MenuButton.addEventListener("click", () => SetMenuOpen(!document.body.classList.contains("menu-open")));
    document.addEventListener("keydown", (Event) => {
        if (Event.key === "Escape") SetMenuOpen(false);
    });
    for (const Link of document.querySelectorAll(".sidebar a")) {
        Link.addEventListener("click", () => SetMenuOpen(false));
    }
}

// The "On this page" list

const SectionLinks = new Map();
for (const Link of document.querySelectorAll(".toc a")) {
    SectionLinks.set(decodeURIComponent(Link.hash.slice(1)), Link);
}

const VisibleSections = new Set();
const SectionObserver = new IntersectionObserver((Entries) => {
    for (const Entry of Entries) {
        if (Entry.isIntersecting) VisibleSections.add(Entry.target.id);
        else VisibleSections.delete(Entry.target.id);
    }
    const CurrentId = [...SectionLinks.keys()].find((Id) => VisibleSections.has(Id));
    if (!CurrentId) return;
    for (const [Id, Link] of SectionLinks) Link.classList.toggle("active", Id === CurrentId);
}, { rootMargin: "-70px 0px -65% 0px" });

for (const Id of SectionLinks.keys()) {
    SectionObserver.observe(document.getElementById(Id));
}
