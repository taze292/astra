#include "Astra/Decompiler.hpp"
#include "Bytecode.hpp"
#include "Literals.hpp"
#include "Luau/Compiler.h"
#include "LuauFlags.hpp"
#include "ToolSupport.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

using namespace Astra;
using namespace Astra::Tools;

namespace
{
const char *const Usage = "Usage: AstraCorpus [options] BYTECODE FILE OR FOLDER...\n"
                          "  --out FOLDER           save the decompiled files\n"
                          "  --jobs NUMBER          threads (normally one for each processor core)\n"
                          "  --optimization 0-2     for compiling the results again (normally 1)\n"
                          "  --option NAME=VALUE    set a decompiler option\n"
                          "  --verbose              list every difference, not only the first\n";

struct Arguments
{
    std::vector<std::filesystem::path> Inputs;
    std::filesystem::path OutputFolder;
    unsigned Threads = DefaultThreadCount();
    int Optimization = 1;
    bool IsVerbose = false;
    Options Settings;
};

struct FileReport
{
    std::string Name;
    std::string Failure;
    std::vector<std::string> Differences;
    double Milliseconds = 0;

    std::size_t Lines = 0;
    std::size_t NumberedNames = 0;
    std::size_t NumberedClosures = 0;
    std::size_t DoubleParentheses = 0;

    std::size_t StateMachines = 0;
    std::size_t OriginalInstructions = 0;
    std::size_t NewInstructions = 0;
};

// Arguments

void AddInput(Arguments &Parsed, const std::filesystem::path &Path)
{
    if (!std::filesystem::is_directory(Path))
    {
        Parsed.Inputs.push_back(Path);
        return;
    }
    for (const auto &Entry : std::filesystem::directory_iterator(Path))
        if (Entry.is_regular_file())
            Parsed.Inputs.push_back(Entry.path());
}

Arguments ParseArguments(const std::vector<std::string> &Values)
{
    Arguments Parsed;
    Parsed.Settings.IncludeHeader = false;
    for (std::size_t Index = 0; Index < Values.size(); ++Index)
    {
        const std::string &Name = Values[Index];
        auto NextValue = [&]() -> const std::string &
        {
            if (Index + 1 == Values.size())
                throw std::runtime_error(Name + " needs a value");
            return Values[++Index];
        };

        if (Name == "--out")
            Parsed.OutputFolder = NextValue();
        else if (Name == "--jobs")
            Parsed.Threads = ParseNumber(NextValue(), 1, 256);
        else if (Name == "--optimization")
            Parsed.Optimization = int(ParseNumber(NextValue(), 0, 2));
        else if (Name == "--verbose")
            Parsed.IsVerbose = true;
        else if (Name == "--option")
        {
            const std::string &Option = NextValue();
            const std::size_t Equals = Option.find('=');
            if (Equals == std::string::npos)
                throw std::runtime_error("--option needs NAME=VALUE");
            ApplyOption(Parsed.Settings, Option.substr(0, Equals), Option.substr(Equals + 1));
        }
        else
            AddInput(Parsed, Name);
    }
    if (Parsed.Inputs.empty())
        throw std::runtime_error("There is nothing to decompile\n" + std::string(Usage));
    std::sort(Parsed.Inputs.begin(), Parsed.Inputs.end());
    return Parsed;
}

// How readable the source is

bool StartsWithNumberedName(std::string_view Text)
{
    for (std::string_view Prefix : {"Value", "Table", "Number", "String", "Boolean", "Function", "Vector", "Integer"})
        if (Text.starts_with(Prefix) && Text.size() > Prefix.size() &&
            std::isdigit(static_cast<unsigned char>(Text[Prefix.size()])))
            return true;
    return false;
}

void MeasureReadability(const std::string &Source, FileReport &Report)
{
    std::istringstream Stream(Source);
    std::string Line;
    while (std::getline(Stream, Line))
    {
        const std::size_t Start = Line.find_first_not_of(" \t");
        if (Start == std::string::npos || Line.compare(Start, 2, "--") == 0)
            continue;
        ++Report.Lines;

        std::string_view Text = std::string_view(Line).substr(Start);
        const std::string_view LocalFunction = "local function ", Local = "local ";
        if (Text.starts_with(LocalFunction) && StartsWithNumberedName(Text.substr(LocalFunction.size())))
        {
            ++Report.NumberedNames;
            ++Report.NumberedClosures;
        }
        else if (Text.starts_with(Local) && StartsWithNumberedName(Text.substr(Local.size())))
            ++Report.NumberedNames;

        for (std::size_t Position = Line.find("(("); Position != std::string::npos;
             Position = Line.find("((", Position + 2))
            ++Report.DoubleParentheses;
    }
}

// Comparing with the original

void AddConstant(std::set<std::string> &Out, const Prototype &Proto, const Constant &Value)
{
    switch (Value.Kind)
    {
    case ConstantKind::String:
        Out.insert("string " + Value.Text);
        break;
    case ConstantKind::Number:
        Out.insert("number " + FormatNumber(Value.Number));
        break;
    case ConstantKind::Boolean:
        Out.insert(Value.Index ? "true" : "false");
        break;
    case ConstantKind::Vector:
    case ConstantKind::DoubleVector:
        Out.insert("vector " + FormatNumber(Value.Vector[0]) + ", " + FormatNumber(Value.Vector[1]) + ", " +
                   FormatNumber(Value.Vector[2]));
        break;
    case ConstantKind::Import:
        for (unsigned Part = 0; Part < Value.Index >> 30; ++Part)
            Out.insert("string " + Proto.Constants[(Value.Index >> (20 - 10 * Part)) & 1023].Text);
        break;
    default:
        break;
    }
}

std::set<std::string> CollectConstants(const Prototype &Proto)
{
    std::set<std::string> Constants;
    for (const auto &Value : Proto.Constants)
        AddConstant(Constants, Proto, Value);
    return Constants;
}

std::string ListMissing(const std::set<std::string> &Left, const std::set<std::string> &Right,
                        const std::string &Prefix)
{
    std::vector<std::string> Missing;
    std::set_difference(Left.begin(), Left.end(), Right.begin(), Right.end(), std::back_inserter(Missing));
    std::string Text;
    for (std::size_t Index = 0; Index < std::min<std::size_t>(Missing.size(), 4); ++Index)
        Text += Prefix + Missing[Index];
    return Text;
}

std::string FromTo(std::size_t From, std::size_t To)
{
    return std::to_string(From) + " -> " + std::to_string(To);
}

std::size_t CountInstructions(const Chunk &Parsed)
{
    std::size_t Count = 0;
    for (const auto &Proto : Parsed.Prototypes)
        Count += Proto.Instructions.size();
    return Count;
}

void Compare(const std::string &Original, const std::string &Recompiled, FileReport &Report)
{
    const Chunk Before = ReadBytecode(Original, {});
    const Chunk After = ReadBytecode(Recompiled, {});
    Report.OriginalInstructions = CountInstructions(Before);
    Report.NewInstructions = CountInstructions(After);
    if (Before.Prototypes.size() != After.Prototypes.size())
    {
        Report.Differences.push_back("functions " + FromTo(Before.Prototypes.size(), After.Prototypes.size()));
        return;
    }

    for (std::size_t Id = 0; Id < Before.Prototypes.size(); ++Id)
    {
        const Prototype &Old = Before.Prototypes[Id];
        const Prototype &New = After.Prototypes[Id];
        const std::string Where = "function " + std::to_string(Id) + (Old.Name.empty() ? "" : " " + Old.Name) + ": ";
        if (Old.ParameterCount != New.ParameterCount || Old.IsVararg != New.IsVararg)
            Report.Differences.push_back(Where + "parameters");
        if (Old.UpvalueCount != New.UpvalueCount)
            Report.Differences.push_back(Where + "upvalues " + FromTo(Old.UpvalueCount, New.UpvalueCount));

        const auto OldConstants = CollectConstants(Old), NewConstants = CollectConstants(New);
        const std::string Changes =
            ListMissing(OldConstants, NewConstants, " -") + ListMissing(NewConstants, OldConstants, " +");
        if (!Changes.empty())
            Report.Differences.push_back(Where + "constants" + Changes);
    }
}

// Running

bool HasClassBytecode(const std::filesystem::path &Path)
{
    constexpr char ClassVersion = 100;
    std::ifstream File(Path, std::ios::binary);
    return File.get() == ClassVersion;
}

std::string Recompile(const std::string &Source, int Optimization)
{
    Luau::CompileOptions CompilerSettings;
    CompilerSettings.optimizationLevel = Optimization;
    CompilerSettings.vectorLib = "Vector3";
    CompilerSettings.vectorCtor = "new";
    CompilerSettings.vectorType = "Vector3";
    const std::string Bytecode = Luau::compile(Source, CompilerSettings);
    if (Bytecode.empty() || Bytecode.front() == 0)
        throw std::runtime_error("the result does not compile" + Bytecode.substr(Bytecode.empty() ? 0 : 1));
    return Bytecode;
}

FileReport TestFile(const std::filesystem::path &Path, const Arguments &Parsed)
{
    FileReport Report;
    Report.Name = Path.filename().string();
    try
    {
        const std::string Bytecode = ReadFile(Path);
        Result Output;
        Report.Milliseconds = MeasureTime([&]() { Output = Decompile(Bytecode, Parsed.Settings); });
        Report.StateMachines = Output.StateMachineFunctions;
        MeasureReadability(Output.Source, Report);
        if (!Parsed.OutputFolder.empty())
            WriteFile(Parsed.OutputFolder / Path.filename().replace_extension(".luau"), Output.Source);
        Compare(Bytecode, Recompile(Output.Source, Parsed.Optimization), Report);
    }
    catch (const std::exception &Failure)
    {
        Report.Failure = Failure.what();
    }
    return Report;
}

void PrintReport(const FileReport &Report, bool IsVerbose)
{
    if (!Report.Failure.empty())
    {
        std::cout << "FAILED " << Report.Name << ": " << Report.Failure.substr(0, 300) << '\n';
        return;
    }
    const std::size_t Shown =
        IsVerbose ? Report.Differences.size() : std::min<std::size_t>(Report.Differences.size(), 1);
    for (std::size_t Index = 0; Index < Shown; ++Index)
        std::cout << "DIFFERENT " << Report.Name << ": " << Report.Differences[Index] << '\n';
    if (Shown < Report.Differences.size())
        std::cout << "    and " << Report.Differences.size() - Shown << " more (--verbose shows them)\n";
}

bool PrintSummary(const std::vector<FileReport> &Reports)
{
    FileReport Total;
    const FileReport *Slowest = &Reports.front();
    std::size_t Failed = 0, Different = 0;
    for (const auto &Report : Reports)
    {
        Failed += !Report.Failure.empty();
        Different += !Report.Differences.empty();
        Total.Milliseconds += Report.Milliseconds;
        Total.Lines += Report.Lines;
        Total.NumberedNames += Report.NumberedNames;
        Total.NumberedClosures += Report.NumberedClosures;
        Total.DoubleParentheses += Report.DoubleParentheses;
        Total.StateMachines += Report.StateMachines;
        Total.OriginalInstructions += Report.OriginalInstructions;
        Total.NewInstructions += Report.NewInstructions;
        if (Report.Milliseconds > Slowest->Milliseconds)
            Slowest = &Report;
    }
    std::printf("\nFiles: %zu, failed: %zu, different: %zu, state machines: %zu\n", Reports.size(), Failed, Different,
                Total.StateMachines);
    std::printf("Lines: %zu, numbered names: %zu (functions: %zu), double parentheses: %zu\n", Total.Lines,
                Total.NumberedNames, Total.NumberedClosures, Total.DoubleParentheses);
    std::printf("Instructions: %zu before, %zu after compiling the results\n", Total.OriginalInstructions,
                Total.NewInstructions);
    std::printf("Time: %.1f ms, slowest: %.1f ms (%s)\n", Total.Milliseconds, Slowest->Milliseconds,
                Slowest->Name.c_str());
    return Failed == 0;
}
}

int main(int ArgumentCount, char **ArgumentValues)
{
    try
    {
        const Arguments Parsed = ParseArguments({ArgumentValues + 1, ArgumentValues + ArgumentCount});
        std::vector<FileReport> Reports(Parsed.Inputs.size());
        std::optional<ClassFlags> WithClasses;
        if (std::any_of(Parsed.Inputs.begin(), Parsed.Inputs.end(), HasClassBytecode))
            WithClasses.emplace();
        RunInParallel(Reports.size(), Parsed.Threads,
                      [&](std::size_t Index) { Reports[Index] = TestFile(Parsed.Inputs[Index], Parsed); });
        for (const auto &Report : Reports)
            PrintReport(Report, Parsed.IsVerbose);
        return PrintSummary(Reports) ? 0 : 1;
    }
    catch (const std::exception &Failure)
    {
        std::cerr << Failure.what() << '\n';
        return 2;
    }
}
