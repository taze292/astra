#include "Arguments.hpp"

#include <charconv>
#include <set>
#include <string_view>

namespace Astra
{
namespace
{
const std::set<std::string_view> OnOffOptions = {
    "compact-arrays",
    "compact-upvalues",
    "fallback",
    "gc-locators",
    "group-spacing",
    "header",
    "infer-calls",
    "infer-members",
    "legacy-class-opcodes",
    "lines",
    "locators",
    "metadata",
    "method-syntax",
    "native-captures",
    "preserve-function-names",
    "preserve-registers",
    "require-locators",
    "simplify-control-flow",
    "space-inside-table-braces",
    "state-machine",
    "strict-checks",
    "type-names",
    "undo-optimizations",
    "upvalue-indexes",
    "upvalues",
    "use-tabs",
};

unsigned ParseNumber(std::string_view Text, unsigned Minimum, unsigned Maximum, const std::string &Name)
{
    unsigned Value = 0;
    const char *TextEnd = Text.data() + Text.size();
    auto [ParsedEnd, Problem] = std::from_chars(Text.data(), TextEnd, Value);
    if (Problem != std::errc{} || ParsedEnd != TextEnd || Value < Minimum || Value > Maximum)
        throw Error(Name + " must be " + std::to_string(Minimum) + ".." + std::to_string(Maximum));
    return Value;
}

class ArgumentParser
{
public:
    explicit ArgumentParser(const std::vector<std::string> &Words) : Words(Words) {}

    Arguments Parse()
    {
        while (Position < Words.size())
            ReadArgument(Words[Position++]);

        if (Parsed.Action == Mode::Help || Parsed.Action == Mode::Version)
            return Parsed;
        ValidateOptions(Parsed.Settings);
        CheckCombination();
        return Parsed;
    }

private:
    void ReadArgument(const std::string &Word)
    {
        if (!Word.starts_with('-'))
            Parsed.Inputs.push_back(Word);
        else if (!ReadCommand(Word) && !ReadSetting(Word))
            throw Error("Unknown option " + Word + "; see --help");
    }

    bool ReadCommand(const std::string &Word)
    {
        if (Word == "--help" || Word == "-h")
            Parsed.Action = Mode::Help;
        else if (Word == "--version" || Word == "-v")
            Parsed.Action = Mode::Version;
        else if (Word == "--low-memory")
            Parsed.UseLowMemory = true;
        else if (Word == "--disassemble")
            SetMode(Mode::Disassemble, Word);
        else if (Word == "--batch")
            SetMode(Mode::Batch, Word);
        else if (Word == "--serve")
            SetMode(Mode::Bridge, Word);
        else if (Word == "--output" || Word == "-o")
            Parsed.Output = NextWord(Word);
        else if (Word == "--stats")
            Parsed.ShowStatistics = true;
        else if (Word == "--output-dir")
            Parsed.OutputFolder = NextWord(Word);
        else if (Word == "--jobs")
            Parsed.Jobs = ParseNumber(NextWord(Word), 0, 32, "Jobs");
        else if (Word == "--overwrite")
            Parsed.Overwrite = true;
        else if (Word == "--port")
            Parsed.Port = ParseNumber(NextWord(Word), 1, 65535, "Port");
        else if (Word == "--no-tray")
            Parsed.UseTray = false;
        else if (Word == "--own-window")
            Parsed.UseOwnWindow = true;
        else
            return false;
        return true;
    }

    bool ReadSetting(const std::string &Word)
    {
        Options &Settings = Parsed.Settings;
        if (Word == "--parity")
            ApplyOption(Settings, "parity", NextIsBoolean() ? NextWord(Word) : "true");
        else if (Word == "--state-machine")
        {
            ApplyOption(Settings, "state-machine", NextIsBoolean() ? NextWord(Word) : "true");
            if (Settings.ForceStateMachine)
                Settings.AllowFallback = true;
        }
        else if (Word == "--no-filtergc")
            ApplyOption(Settings, "locators", "false");
        else if (Word.starts_with("--no-"))
        {
            std::string_view Name = std::string_view(Word).substr(5);
            if (!OnOffOptions.contains(Name))
                return false;
            ApplyOption(Settings, Name, "false");
        }
        else if (Word.starts_with("--"))
        {
            std::string_view Name = CanonicalOptionKey(std::string_view(Word).substr(2));
            ApplyOption(Settings, Name, NextWord(Word));
        }
        else
            return false;
        return true;
    }

    void SetMode(Mode Action, const std::string &Word)
    {
        if (Parsed.Action == Mode::Help || Parsed.Action == Mode::Version)
            return;
        if (Parsed.Action != Mode::Decompile && Parsed.Action != Action)
            throw Error(Word + " cannot be combined with " + ModeWord);
        Parsed.Action = Action;
        ModeWord = Word;
    }

    std::string NextWord(const std::string &Word)
    {
        if (Position == Words.size())
            throw Error("Missing value for " + Word);
        return Words[Position++];
    }

    bool NextIsBoolean() const
    {
        return Position < Words.size() && (Words[Position] == "true" || Words[Position] == "false");
    }

    void CheckCombination() const
    {
        bool IsBatch = Parsed.Action == Mode::Batch;
        bool IsBridge = Parsed.Action == Mode::Bridge;
        if (!IsBatch && (!Parsed.OutputFolder.empty() || Parsed.Overwrite || Parsed.Jobs != 1))
            throw Error("--output-dir, --overwrite, and --jobs require --batch");
        if (!IsBridge && (!Parsed.UseTray || Parsed.UseOwnWindow || Parsed.Port != DefaultBridgePort))
            throw Error("--port, --no-tray, and --own-window require --serve");
        if ((IsBatch || IsBridge) && (!Parsed.Output.empty() || Parsed.ShowStatistics))
            throw Error("-o and --stats cannot be combined with " + ModeWord);

        if (IsBridge && !Parsed.Inputs.empty())
            throw Error("--serve does not take input files");
        if (IsBatch && (Parsed.Inputs.empty() || Parsed.OutputFolder.empty()))
            throw Error("--batch needs inputs and --output-dir");
        if (!IsBatch && !IsBridge && Parsed.Inputs.empty())
            throw Error("Usage: astra INPUT.luac [-o OUTPUT.luau]; see --help");
        if (!IsBatch && Parsed.Inputs.size() > 1)
            throw Error("Multiple inputs require --batch");
    }

    const std::vector<std::string> &Words;
    std::size_t Position = 0;
    Arguments Parsed;
    std::string ModeWord;
};
}

Arguments ParseArguments(const std::vector<std::string> &Words)
{
    return ArgumentParser(Words).Parse();
}
}
