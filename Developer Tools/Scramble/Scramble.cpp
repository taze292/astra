#include "Astra/Decompiler.hpp"
#include "BehaviorTrace.hpp"
#include "CodeScrambler.hpp"
#include "RandomScript.hpp"
#include "TestSupport.hpp"
#include "ToolSupport.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>

using namespace Astra;
using namespace Astra::Tests;
using namespace Astra::Tools;

namespace
{
const char *const Usage = "Usage: AstraScramble [options] [SCRIPT.luau]...\n"
                          "Rearranges the jumps of compiled scripts and checks that the decompiled result still does "
                          "the same. Without scripts it makes random ones.\n"
                          "  --samples NUMBER    scrambled files to make (normally 20000)\n"
                          "  --seed NUMBER       the first sample (normally 1)\n"
                          "  --kind NAME         use only one kind of change, such as entries\n"
                          "  --size NUMBER       statements of a random script (normally 12)\n"
                          "  --seconds NUMBER    stop after this time (normally 45)\n"
                          "  --jobs NUMBER       threads (normally one for each processor core)\n"
                          "  --out FOLDER        save the smallest sample of every problem\n"
                          "  --only NUMBER       show everything about one sample\n";

struct Kind
{
    std::string Name;
    ScrambleSettings Settings;
};

std::vector<Kind> MakeKinds()
{
    std::vector<Kind> Kinds(10);
    Kinds[0] = {"moved", {.MoveBlocks = true, .ExtraJumps = 30, .SplitBlocks = 15, .InvertedTests = 50}};
    Kinds[1] = {"entries", {.MoveBlocks = false, .CopiedBlocks = 25}};
    Kinds[2] = {"loops", {.MoveBlocks = true, .SplitBlocks = 10, .CopiedBlocks = 20, .CopiedLoopTests = 30}};
    Kinds[3] = {"dead", {.MoveBlocks = false, .DeadJumps = 30}};
    Kinds[4] = {"unreachable", {.MoveBlocks = false, .DeadJumps = 25, .SplitBlocks = 10, .UnreachableBlocks = 90}};
    Kinds[5] = {"repeated", {.MoveBlocks = false, .RepeatedTests = 60}};
    Kinds[6] = {"unused", {.MoveBlocks = false, .UnusedValues = 40}};
    Kinds[7] = {"light", {.MoveBlocks = true, .ExtraJumps = 10, .DeadJumps = 8, .SplitBlocks = 5, .UnreachableBlocks = 50}};
    Kinds[8] = {"everything",
                {.MoveBlocks = true, .ExtraJumps = 20, .DeadJumps = 20, .SplitBlocks = 15, .InvertedTests = 50,
                 .UnreachableBlocks = 60, .RepeatedTests = 20, .CopiedBlocks = 12, .CopiedLoopTests = 10,
                 .UnusedValues = 10}};
    Kinds[9] = {"plain", {}};
    return Kinds;
}

struct Arguments
{
    std::vector<std::string> Scripts;
    std::vector<Kind> Kinds = MakeKinds();
    std::filesystem::path OutputFolder;
    unsigned Samples = 20000;
    unsigned Seed = 1;
    unsigned Size = 12;
    unsigned Seconds = 45;
    unsigned Threads = DefaultThreadCount();
    std::optional<unsigned> Only;
};

Arguments ReadArguments(int Count, char **Values)
{
    Arguments Parsed;
    for (int Index = 1; Index < Count; ++Index)
    {
        const std::string Name = Values[Index];
        if (!Name.starts_with("--"))
        {
            Parsed.Scripts.push_back(ReadFile(Name));
            continue;
        }
        if (++Index == Count)
            throw std::runtime_error(Name + " needs a value");
        const std::string Value = Values[Index];
        auto Number = [&]() { return ParseNumber(Value, 0, 999999999); };
        if (Name == "--samples")
            Parsed.Samples = Number();
        else if (Name == "--seed")
            Parsed.Seed = Number();
        else if (Name == "--size")
            Parsed.Size = Number();
        else if (Name == "--seconds")
            Parsed.Seconds = Number();
        else if (Name == "--jobs")
            Parsed.Threads = std::max(1u, Number());
        else if (Name == "--only")
            Parsed.Only = Number();
        else if (Name == "--out")
            Parsed.OutputFolder = Value;
        else if (Name == "--kind")
            std::erase_if(Parsed.Kinds, [&](const Kind &Current) { return Current.Name != Value; });
        else
            throw std::runtime_error("Unknown option " + Name);
    }
    if (Parsed.Kinds.empty())
        throw std::runtime_error("There is no such kind of change");
    return Parsed;
}

// Settings of the decompiler that have to work

// More than for the original, so only output that never ends is stopped too early
constexpr unsigned MaxOutputSteps = 1000000;

struct Mode
{
    const char *Name;
    bool Simplifies;
    unsigned Passes;
};

const Mode Modes[] = {{"normal", true, 5}, {"not simplified", false, 5}, {"no cleanup", true, 0}};

// Samples that take too long

using Clock = std::chrono::steady_clock;

class SlowSampleWatcher
{
public:
    SlowSampleWatcher() : Watcher([this](std::stop_token Stop) { Watch(Stop); }) {}

    void Start(unsigned Number, const std::string &Step)
    {
        const std::lock_guard Lock(Mutex);
        Running[Number] = {Clock::now(), Step};
    }

    void Finish(unsigned Number)
    {
        const std::lock_guard Lock(Mutex);
        Running.erase(Number);
    }

private:
    static constexpr std::chrono::seconds Longest{10};

    std::mutex Mutex;
    std::map<unsigned, std::pair<Clock::time_point, std::string>> Running;
    std::jthread Watcher;

    void Watch(const std::stop_token &Stop)
    {
        while (!Stop.stop_requested())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const std::lock_guard Lock(Mutex);
            for (const auto &[Number, Step] : Running)
                if (Clock::now() - Step.first > Longest)
                {
                    std::cout << "Sample " << Number << " does not end while " << Step.second << std::endl;
                    std::_Exit(3);
                }
        }
    }
};

// One sample

struct Problem
{
    std::string Name;
    std::string Details;
};

struct Sample
{
    unsigned Number = 0;
    std::string KindName;
    std::string Script;
    std::string Bytecode;
    std::string PlainOutput;
    std::vector<std::string> Outputs;
    std::vector<Problem> Problems;
    double Milliseconds = 0;
};

std::string WithoutNumbers(const std::string &Text)
{
    std::string Result;
    for (char Letter : Text.substr(0, Text.find('\n')))
    {
        const bool IsDigit = Letter >= '0' && Letter <= '9';
        if (!IsDigit)
            Result += Letter;
        else if (Result.empty() || Result.back() != '#')
            Result += '#';
    }
    return Result.substr(0, 150);
}

bool HasAddedNumber(const std::string &Source, unsigned First)
{
    for (std::size_t Start = 0; Start < Source.size(); ++Start)
    {
        if (Source[Start] < '0' || Source[Start] > '9')
            continue;
        std::size_t End = Start;
        while (End < Source.size() && Source[End] >= '0' && Source[End] <= '9')
            ++End;
        if (End - Start == 5)
        {
            const unsigned Number = unsigned(std::stoul(Source.substr(Start, 5)));
            if (Number >= First && Number < First + AddedNumbers::Count + 101)
                return true;
        }
        Start = End;
    }
    return false;
}

std::string DecompileWith(const std::string &Bytecode, const Mode &Used)
{
    Options Settings;
    ApplyOption(Settings, "metadata", "false");
    Settings.StrictChecks = false;
    Settings.SimplifyControlFlow = Used.Simplifies;
    Settings.OptimizationPasses = Used.Passes;
    return Decompile(Bytecode, Settings).Source;
}

void CheckMode(SlowSampleWatcher &Watcher, Sample &Current, const Mode &Used, const BehaviorTrace &Expected)
{
    const std::string Suffix = std::string(" (") + Used.Name + ")";
    Watcher.Start(Current.Number, "decompiling" + Suffix);
    std::string Source;
    try
    {
        Current.Milliseconds += MeasureTime([&]() { Source = DecompileWith(Current.Bytecode, Used); });
    }
    catch (const std::exception &Failure)
    {
        Current.Outputs.push_back(Failure.what());
        Current.Problems.push_back({"no output: " + WithoutNumbers(Failure.what()) + Suffix, Failure.what()});
        return;
    }
    Current.Outputs.push_back(Source);

    std::string Compiled;
    Watcher.Start(Current.Number, "running the output" + Suffix);
    try
    {
        Compiled = CompileLuau(Source, 1, 0);
    }
    catch (const std::exception &Failure)
    {
        const std::string Message = Failure.what();
        Current.Problems.push_back({"invalid output: " + WithoutNumbers(Message) + Suffix, Message});
        return;
    }
    const BehaviorTrace Actual = TraceBehavior(Compiled, MaxOutputSteps);
    if (!Actual.IsSameAs(Expected))
        Current.Problems.push_back({std::string("other behavior") + (Actual.IsStopped ? ", never ends" : "") + Suffix,
                                    "Expected:\n" + Expected.Events + "\nbut got:\n" + Actual.Events});
    if (!Used.Simplifies || Used.Passes == 0)
        return;
    if (HasAddedNumber(Source, AddedNumbers::Test))
        Current.Problems.push_back({"kept a known test", ""});
    if (HasAddedNumber(Source, AddedNumbers::Unreachable))
        Current.Problems.push_back({"kept unreachable code", ""});
    if (HasAddedNumber(Source, AddedNumbers::UnusedValue))
        Current.Problems.push_back({"kept an unused value", ""});
}

Sample TrySample(SlowSampleWatcher &Watcher, const Arguments &Parsed, unsigned Number)
{
    Sample Current;
    Current.Number = Number;
    const auto &Used = Parsed.Kinds[Number % Parsed.Kinds.size()];
    Current.KindName = Used.Name;
    const unsigned Round = Number / unsigned(Parsed.Kinds.size());
    ScriptSettings Script;
    Script.Statements = Parsed.Size / 3 + Round % (Parsed.Size + 1);
    Script.UsesFunctions = Round % 3 != 0;
    Script.UsesObjects = Round % 2 != 0;
    Current.Script = Parsed.Scripts.empty() ? MakeRandomScript(Round, Script) : Parsed.Scripts[Round % Parsed.Scripts.size()];
    Watcher.Start(Number, "running the original");
    try
    {
        const std::string Plain = CompileLuau(Current.Script, int(Round % 5 % 3), 0);
        Current.Bytecode = Used.Name == "plain" ? Plain : ScrambleBytecode(Plain, Number, Used.Settings);
        const BehaviorTrace Expected = TraceBehavior(Plain);
        Watcher.Start(Number, "running the scrambled code");
        if (!TraceBehavior(Current.Bytecode, MaxOutputSteps).IsSameAs(Expected))
        {
            Current.Problems.push_back({"the scrambled code itself is wrong", ""});
            return Current;
        }
        Watcher.Start(Number, "decompiling the original");
        Current.PlainOutput = DecompileWith(Plain, Modes[0]);
        for (const auto &Mode : Modes)
            CheckMode(Watcher, Current, Mode, Expected);
    }
    catch (const std::exception &Failure)
    {
        Current.Problems.push_back({"the sample failed: " + WithoutNumbers(Failure.what()), Failure.what()});
    }
    return Current;
}

std::string DescribeSample(const Sample &Current)
{
    Options Settings;
    Settings.StrictChecks = false;
    std::string Text = "Sample " + std::to_string(Current.Number) + " (" + Current.KindName + ")\n";
    for (const auto &Found : Current.Problems)
        Text += "\n=== " + Found.Name + "\n" + Found.Details + "\n";
    Text += "\n=== Script\n" + Current.Script + "\n=== Output without scrambling\n" + Current.PlainOutput;
    for (std::size_t Index = 0; Index < Current.Outputs.size(); ++Index)
        Text += "\n=== Output (" + std::string(Modes[Index].Name) + ")\n" + Current.Outputs[Index] + "\n";
    if (!Current.Bytecode.empty())
        Text += "\n=== Instructions\n" + Disassemble(Current.Bytecode, Settings);
    return Text;
}

// All samples

struct KindTotals
{
    std::size_t Samples = 0;
    std::size_t WithProblems = 0;
    std::size_t PlainBytes = 0;
    std::size_t OutputBytes = 0;
};

struct Group
{
    std::size_t Count = 0;
    Sample Smallest;
};

void SaveGroups(const Arguments &Parsed, const std::map<std::string, Group> &Groups)
{
    unsigned Number = 0;
    for (const auto &[Name, Found] : Groups)
    {
        const std::string Start = std::to_string(++Number);
        WriteFile(Parsed.OutputFolder / (Start + ".txt"), DescribeSample(Found.Smallest));
        WriteFile(Parsed.OutputFolder / (Start + ".luac"), Found.Smallest.Bytecode);
    }
}

int Run(const Arguments &Parsed)
{
    std::map<std::string, Group> Groups;
    std::map<std::string, KindTotals> Totals;
    double Milliseconds = 0;
    std::mutex Mutex;
    SlowSampleWatcher Watcher;
    const auto End = Clock::now() + std::chrono::seconds(Parsed.Seconds);
    RunInParallel(Parsed.Samples, Parsed.Threads,
                  [&](std::size_t Index)
                  {
                      if (Clock::now() > End)
                          return;
                      const unsigned SampleNumber = Parsed.Seed + unsigned(Index);
                      const Sample Current = TrySample(Watcher, Parsed, SampleNumber);
                      Watcher.Finish(SampleNumber);
                      const std::lock_guard Lock(Mutex);
                      auto &Total = Totals[Current.KindName];
                      ++Total.Samples;
                      Total.WithProblems += !Current.Problems.empty();
                      Total.PlainBytes += Current.PlainOutput.size();
                      Total.OutputBytes += Current.Outputs.empty() ? 0 : Current.Outputs.front().size();
                      Milliseconds += Current.Milliseconds;
                      for (const auto &Found : Current.Problems)
                      {
                          auto &Same = Groups[Found.Name];
                          const auto Size = Current.Bytecode.size();
                          const auto Best = Same.Smallest.Bytecode.size();
                          if (++Same.Count == 1 || Size < Best ||
                              (Size == Best && Current.Number < Same.Smallest.Number))
                              Same.Smallest = Current;
                      }
                  });

    for (const auto &[Name, Total] : Totals)
        std::cout << Name << ": " << Total.WithProblems << " of " << Total.Samples << " samples have a problem, output is "
                  << double(Total.OutputBytes * 100 / std::max<std::size_t>(1, Total.PlainBytes)) / 100
                  << " times as long as without scrambling\n";
    std::cout << "Decompiling took " << unsigned(Milliseconds) << " ms\n\n";
    unsigned Number = 0;
    for (const auto &[Name, Found] : Groups)
        std::cout << ++Number << ". " << Found.Count << "x " << Name << " [sample " << Found.Smallest.Number << "]\n";
    if (!Parsed.OutputFolder.empty())
        SaveGroups(Parsed, Groups);
    return Groups.empty() ? 0 : 1;
}
}

int main(int ArgumentCount, char **ArgumentValues)
{
    try
    {
        const Arguments Parsed = ReadArguments(ArgumentCount, ArgumentValues);
        if (!Parsed.Only)
            return Run(Parsed);
        SlowSampleWatcher Watcher;
        std::cout << DescribeSample(TrySample(Watcher, Parsed, *Parsed.Only));
        return 0;
    }
    catch (const std::exception &Failure)
    {
        std::cerr << Failure.what() << "\n\n" << Usage;
        return 2;
    }
}
