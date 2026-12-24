#include "Astra/Decompiler.hpp"
#include "CanonicalForm.hpp"
#include "LuauText.hpp"
#include "ToolSupport.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

using namespace Astra::Tools;
namespace FileSystem = std::filesystem;

namespace Astra::Parity
{
namespace
{
const char *const Usage = "Usage: AstraParity --compiler CompileList.exe --corpus FOLDER --out FOLDER\n"
                          "                   [--tag NAME] [--levels \"0,0;1,2\"] [--jobs NUMBER]\n";

struct Level
{
    unsigned Optimization = 0;
    unsigned Debug = 0;

    std::string Name() const
    {
        return "O" + std::to_string(Optimization) + "D" + std::to_string(Debug);
    }
};

struct Arguments
{
    FileSystem::path Compiler;
    FileSystem::path Corpus;
    FileSystem::path OutputFolder;
    std::string Tag = "unknown";
    std::vector<Level> Levels;
    unsigned Threads = DefaultThreadCount();
};

struct Script
{
    FileSystem::path Name;
    FileSystem::path Source;
    FileSystem::path Bytecode;
    FileSystem::path Decompiled;
    FileSystem::path Recompiled;

    std::string Status;
    std::string Detail;
    bool HasComment = false;
    bool HasSameText = false;
};

// Arguments

std::vector<Level> ParseLevels(const std::string &Text)
{
    std::vector<Level> Levels;
    std::istringstream List(Text);
    std::string Pair;
    while (std::getline(List, Pair, ';'))
    {
        const std::size_t Comma = Pair.find(',');
        if (Comma == std::string::npos)
            throw std::runtime_error("--levels needs pairs such as 0,0;1,2");
        Levels.push_back({ParseNumber(Pair.substr(0, Comma), 0, 2), ParseNumber(Pair.substr(Comma + 1), 0, 2)});
    }
    return Levels;
}

Arguments ParseArguments(const std::vector<std::string> &Values)
{
    Arguments Parsed;
    for (std::size_t Index = 0; Index < Values.size(); Index += 2)
    {
        const std::string &Name = Values[Index];
        if (Index + 1 == Values.size())
            throw std::runtime_error(Name + " needs a value\n" + Usage);
        const std::string &Value = Values[Index + 1];
        if (Name == "--compiler")
            Parsed.Compiler = Value;
        else if (Name == "--corpus")
            Parsed.Corpus = Value;
        else if (Name == "--out")
            Parsed.OutputFolder = Value;
        else if (Name == "--tag")
            Parsed.Tag = Value;
        else if (Name == "--levels")
            Parsed.Levels = ParseLevels(Value);
        else if (Name == "--jobs")
            Parsed.Threads = ParseNumber(Value, 1, 256);
        else
            throw std::runtime_error("Unknown argument " + Name + "\n" + Usage);
    }
    if (Parsed.Compiler.empty() || Parsed.Corpus.empty() || Parsed.OutputFolder.empty())
        throw std::runtime_error(Usage);
    if (Parsed.Levels.empty())
        for (unsigned Optimization : {0, 1, 2})
            for (unsigned Debug : {0, 1, 2})
                Parsed.Levels.push_back({Optimization, Debug});
    return Parsed;
}

std::vector<Script> FindScripts(const Arguments &Parsed, const Level &Used)
{
    std::vector<FileSystem::path> Sources;
    for (const auto &Entry : FileSystem::recursive_directory_iterator(Parsed.Corpus))
        if (Entry.is_regular_file() && (Entry.path().extension() == ".luau" || Entry.path().extension() == ".lua"))
            Sources.push_back(Entry.path());
    std::sort(Sources.begin(), Sources.end());

    const FileSystem::path Folder = FileSystem::absolute(Parsed.OutputFolder / Used.Name());
    std::vector<Script> Scripts;
    for (const auto &Source : Sources)
    {
        Script Added;
        Added.Name = FileSystem::relative(Source, Parsed.Corpus);
        Added.Source = FileSystem::absolute(Source);
        Added.Bytecode = (Folder / "Original" / Added.Name).replace_extension(".luac");
        Added.Decompiled = (Folder / "Decompiled" / Added.Name).replace_extension(".luau");
        Added.Recompiled = (Folder / "Recompiled" / Added.Name).replace_extension(".luac");
        Scripts.push_back(Added);
    }
    return Scripts;
}

// The three steps

using FilePair = std::pair<FileSystem::path, FileSystem::path>;

void CompileAll(const Arguments &Parsed, const Level &Used, const std::vector<FilePair> &Files, const std::string &Name)
{
    std::string List;
    for (const auto &[Input, Output] : Files)
    {
        FileSystem::create_directories(Output.parent_path());
        List += Input.string() + '\t' + Output.string() + '\n';
    }
    const std::string ListFile = FileSystem::absolute(Parsed.OutputFolder / Used.Name() / (Name + ".list")).string();
    WriteFile(ListFile, List);

    std::string Command = '"' + Parsed.Compiler.string() + "\" " + std::to_string(Used.Optimization) + ' ' +
                          std::to_string(Used.Debug) + " \"" + ListFile + "\" > \"" + ListFile + ".log\" 2>&1";
#ifdef _WIN32
    Command = '"' + Command + '"';
#endif
    static_cast<void>(std::system(Command.c_str()));
}

bool IsBytecode(const std::string &Bytes)
{
    return !Bytes.empty() && Bytes.front() != 0;
}

std::string ReadIfExists(const FileSystem::path &Path)
{
    return FileSystem::exists(Path) ? ReadFile(Path) : "";
}

void SetFailure(Script &Current, const std::string &Status, const std::string &Detail)
{
    Current.Status = Status;
    Current.Detail = Detail.empty() ? "no output" : Detail.substr(0, 200);
}

Options ParityOptions()
{
    Options Settings;
    ApplyOption(Settings, "parity", "true");
    Settings.Naming = VariableNaming::Debug;
    Settings.Casing = VariableCase::Preserve;
    return Settings;
}

void DecompileScript(Script &Current)
{
    const std::string Bytecode = ReadIfExists(Current.Bytecode);
    if (!IsBytecode(Bytecode))
        return SetFailure(Current, "not-compilable", Bytecode.empty() ? "" : Bytecode.substr(1));
    try
    {
        const std::string Output = Decompile(Bytecode, ParityOptions()).Source;
        Current.HasComment = HasComment(Output);
        Current.HasSameText = RemoveLayout(Output) == RemoveLayout(ReadFile(Current.Source));
        WriteFile(Current.Decompiled, Output);
    }
    catch (const std::exception &Failure)
    {
        SetFailure(Current, "decompile-error", Failure.what());
    }
}

void CompareScript(Script &Current)
{
    const std::string Recompiled = ReadIfExists(Current.Recompiled);
    if (!IsBytecode(Recompiled))
        return SetFailure(Current, "recompile-error", Recompiled.empty() ? "" : Recompiled.substr(1));
    try
    {
        Current.Detail = FindDifference(Canonicalize(ReadFile(Current.Bytecode)), Canonicalize(Recompiled));
        Current.Status = Current.Detail.empty() ? "pass" : "mismatch";
    }
    catch (const std::exception &Failure)
    {
        SetFailure(Current, "compare-error", Failure.what());
    }
}

std::vector<Script> TestLevel(const Arguments &Parsed, const Level &Used)
{
    std::vector<Script> Scripts = FindScripts(Parsed, Used);
    std::vector<FilePair> Files;
    for (const auto &Current : Scripts)
        Files.emplace_back(Current.Source, Current.Bytecode);
    CompileAll(Parsed, Used, Files, "Original");

    RunInParallel(Scripts.size(), Parsed.Threads, [&](std::size_t Index) { DecompileScript(Scripts[Index]); });

    Files.clear();
    for (const auto &Current : Scripts)
        if (Current.Status.empty())
            Files.emplace_back(Current.Decompiled, Current.Recompiled);
    CompileAll(Parsed, Used, Files, "Recompiled");
    for (auto &Current : Scripts)
        if (Current.Status.empty())
            CompareScript(Current);
    return Scripts;
}

// The report

std::string QuoteJson(const std::string &Text)
{
    std::string Out = "\"";
    for (const char Letter : Text)
    {
        if (Letter == '"' || Letter == '\\')
            Out += '\\';
        if (static_cast<unsigned char>(Letter) >= 32)
            Out += Letter;
    }
    return Out + '"';
}

struct LevelSummary
{
    std::map<std::string, std::size_t> Counts;
    std::size_t WithComments = 0;
    std::size_t WithSameText = 0;

    std::size_t Count(const std::string &Status) const
    {
        const auto Found = Counts.find(Status);
        return Found == Counts.end() ? 0 : Found->second;
    }
};

LevelSummary Summarize(const std::vector<Script> &Scripts, const Level &Used, std::string &FailureTable)
{
    LevelSummary Summary;
    for (const auto &Current : Scripts)
    {
        ++Summary.Counts[Current.Status];
        if (Current.Status == "pass" || Current.Status == "mismatch")
        {
            Summary.WithComments += Current.HasComment;
            Summary.WithSameText += Current.HasSameText;
        }
        if (Current.Status != "pass" || Current.HasComment)
            FailureTable += Used.Name() + '\t' + Current.Name.generic_string() + '\t' + Current.Status +
                            (Current.HasComment ? "+comments" : "") + '\t' + Current.Detail + '\n';
    }
    return Summary;
}

bool Run(const Arguments &Parsed)
{
    std::string FailureTable = "level\tfile\tstatus\tdetail\n";
    std::string LevelsJson;
    std::size_t Passed = 0, Tested = 0;
    for (const auto &Used : Parsed.Levels)
    {
        const std::vector<Script> Scripts = TestLevel(Parsed, Used);
        const LevelSummary Summary = Summarize(Scripts, Used, FailureTable);
        Passed += Summary.Count("pass");
        Tested += Scripts.size() - Summary.Count("not-compilable");

        LevelsJson += (LevelsJson.empty() ? "" : ",") + std::string("{\"optimization\":") +
                      std::to_string(Used.Optimization) + ",\"debug\":" + std::to_string(Used.Debug);
        std::cout << Parsed.Tag << ' ' << Used.Name();
        for (const auto &[Status, Count] : Summary.Counts)
        {
            LevelsJson += ',' + QuoteJson(Status) + ':' + std::to_string(Count);
            std::cout << ' ' << Status << '=' << Count;
        }
        LevelsJson += ",\"comments\":" + std::to_string(Summary.WithComments) +
                      ",\"same-text\":" + std::to_string(Summary.WithSameText) + '}';
        std::cout << " comments=" << Summary.WithComments << " same-text=" << Summary.WithSameText << std::endl;
    }
    WriteFile(Parsed.OutputFolder / "Failures.tsv", FailureTable);
    WriteFile(Parsed.OutputFolder / "Summary.json", "{\"tag\":" + QuoteJson(Parsed.Tag) + ",\"levels\":[" + LevelsJson +
                                                        "],\"passed\":" + std::to_string(Passed) +
                                                        ",\"tested\":" + std::to_string(Tested) + "}\n");
    return Passed == Tested;
}
}
}

int main(int ArgumentCount, char **ArgumentValues)
{
    try
    {
        return Astra::Parity::Run(Astra::Parity::ParseArguments({ArgumentValues + 1, ArgumentValues + ArgumentCount}))
                   ? 0
                   : 1;
    }
    catch (const std::exception &Failure)
    {
        std::cerr << Failure.what() << '\n';
        return 2;
    }
}
