#include "Astra/Decompiler.hpp"
#include "Bytecode.hpp"
#include "Damager.hpp"
#include "ToolSupport.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace Astra;
using namespace Astra::Damage;
using namespace Astra::Tools;

namespace
{
const char *const Usage = "Usage: AstraDamage [options] VALID BYTECODE FILE OR FOLDER...\n"
                          "  --samples NUMBER       damaged files to make (normally 100000)\n"
                          "  --seed NUMBER          makes other damage (normally 1)\n"
                          "  --jobs NUMBER          threads (normally one for each processor core)\n"
                          "  --max-size NUMBER      only damage files up to this many bytes (normally 6000)\n"
                          "  --show NUMBER          list this many accepted files for each field\n"
                          "  --only NUMBER          make a single damaged file, for looking at a problem\n"
                          "  --out FOLDER           save the listed files\n"
                          "  --check-valid          only check that the valid files are accepted\n";

struct Arguments
{
    std::vector<std::filesystem::path> Inputs;
    std::filesystem::path OutputFolder;
    unsigned Samples = 100000;
    unsigned Seed = 1;
    unsigned Threads = DefaultThreadCount();
    unsigned MaxSize = 6000;
    unsigned Shown = 0;
    std::optional<unsigned> Only;
    bool ChecksValid = false;
};

enum class Outcome : unsigned
{
    Refused,
    FailedLater,
    SameOutput,
    OtherOutput,
    Unchanged,
    Count,
};

struct Sample
{
    DamagedFile File;
    const ValidFile *Original = nullptr;
    DamageKind Kind = DamageKind::Count;
    Outcome Result = Outcome::Refused;
    std::string Message;
    double Milliseconds = 0;
};

// Arguments

void AddInput(Arguments &Parsed, const std::filesystem::path &Path)
{
    if (!std::filesystem::is_directory(Path))
    {
        Parsed.Inputs.push_back(Path);
        return;
    }
    for (const auto &Entry : std::filesystem::recursive_directory_iterator(Path))
        if (Entry.is_regular_file() && Entry.path().extension() == ".luac")
            Parsed.Inputs.push_back(Entry.path());
}

Arguments ParseArguments(const std::vector<std::string> &Values)
{
    Arguments Parsed;
    for (std::size_t Index = 0; Index < Values.size(); ++Index)
    {
        const std::string &Name = Values[Index];
        auto NextValue = [&]() -> const std::string &
        {
            if (Index + 1 == Values.size())
                throw std::runtime_error(Name + " needs a value");
            return Values[++Index];
        };

        if (Name == "--samples")
            Parsed.Samples = ParseNumber(NextValue(), 1, 100000000);
        else if (Name == "--seed")
            Parsed.Seed = ParseNumber(NextValue(), 0, 100000000);
        else if (Name == "--jobs")
            Parsed.Threads = ParseNumber(NextValue(), 1, 256);
        else if (Name == "--max-size")
            Parsed.MaxSize = ParseNumber(NextValue(), 1, 100000000);
        else if (Name == "--show")
            Parsed.Shown = ParseNumber(NextValue(), 0, 100000);
        else if (Name == "--only")
            Parsed.Only = ParseNumber(NextValue(), 0, 100000000);
        else if (Name == "--out")
            Parsed.OutputFolder = NextValue();
        else if (Name == "--check-valid")
            Parsed.ChecksValid = true;
        else
            AddInput(Parsed, Name);
    }
    if (Parsed.Inputs.empty())
        throw std::runtime_error("There is nothing to damage\n" + std::string(Usage));
    std::sort(Parsed.Inputs.begin(), Parsed.Inputs.end());
    return Parsed;
}

Options TestOptions()
{
    Options Settings;
    Settings.IncludeHeader = false;
    return Settings;
}

// Crashes

thread_local unsigned CurrentSample = 0;

void ReportCrashes()
{
#ifdef _WIN32
    SetUnhandledExceptionFilter(
        [](EXCEPTION_POINTERS *Details) -> LONG
        {
            std::fprintf(stderr, "CRASHED: sample %u, exception %08lx (use --only %u --out FOLDER)\n", CurrentSample,
                         Details->ExceptionRecord->ExceptionCode, CurrentSample);
            return EXCEPTION_EXECUTE_HANDLER;
        });
#endif
}

// Valid files

int CheckValidFiles(const Arguments &Parsed)
{
    std::vector<std::string> Failures(Parsed.Inputs.size());
    std::atomic<std::size_t> Skipped = 0;
    RunInParallel(Parsed.Inputs.size(), Parsed.Threads,
                  [&](std::size_t Index)
                  {
                      try
                      {
                          const std::string Bytes = ReadFile(Parsed.Inputs[Index]);
                          if (Bytes.empty() || Bytes.front() == 0)
                              ++Skipped;
                          else
                              ReadBytecode(Bytes, {});
                      }
                      catch (const Error &Failure)
                      {
                          Failures[Index] = Failure.what();
                      }
                  });

    std::size_t Refused = 0;
    for (std::size_t Index = 0; Index < Failures.size(); ++Index)
        if (!Failures[Index].empty() && ++Refused <= 40)
            std::cout << "REFUSED " << Parsed.Inputs[Index].string() << ": " << Failures[Index] << '\n';
    std::cout << Failures.size() - Skipped << " valid files, " << Refused << " refused\n";
    if (Skipped)
        std::cout << Skipped << " files are empty or only hold a compiler error\n";
    return Refused ? 1 : 0;
}

std::vector<ValidFile> LoadValidFiles(const Arguments &Parsed)
{
    std::vector<std::optional<ValidFile>> Loaded(Parsed.Inputs.size());
    RunInParallel(Loaded.size(), Parsed.Threads,
                  [&](std::size_t Index)
                  {
                      try
                      {
                          ValidFile File{Parsed.Inputs[Index].string(), ReadFile(Parsed.Inputs[Index]), {}};
                          if (File.Bytes.size() > Parsed.MaxSize)
                              return;
                          File.Fields = MapFields(File.Bytes);
                          Decompile(File.Bytes, TestOptions());
                          Loaded[Index] = std::move(File);
                      }
                      catch (const Error &)
                      {
                      }
                  });

    std::vector<ValidFile> Files;
    for (auto &File : Loaded)
        if (File)
            Files.push_back(std::move(*File));
    if (Files.empty())
        throw std::runtime_error("None of the files can be decompiled");
    return Files;
}

// Damaged files

Sample TestSample(unsigned Index, unsigned Seed, const std::vector<ValidFile> &Files)
{
    CurrentSample = Index;
    std::seed_seq Sequence{Seed, Index};
    std::mt19937_64 Random(Sequence);

    Sample Result;
    Result.Kind = DamageKind(Index % unsigned(DamageKind::Count));
    Result.Original = &Files[Random() % Files.size()];
    Result.File = MakeDamage(Result.Kind, *Result.Original, Files[Random() % Files.size()], Random);
    const std::string &Bytes = Result.File.Bytes;
    if (Bytes == Result.Original->Bytes)
    {
        Result.Result = Outcome::Unchanged;
        return Result;
    }

    Result.Milliseconds = MeasureTime(
        [&]()
        {
            try
            {
                ReadBytecode(Bytes, {});
                Result.Result = Outcome::FailedLater;
                const std::string Source = Decompile(Bytes, TestOptions()).Source;
                const bool IsSame = Source == Decompile(Result.Original->Bytes, TestOptions()).Source;
                Result.Result = IsSame ? Outcome::SameOutput : Outcome::OtherOutput;
            }
            catch (const std::exception &Failure)
            {
                Result.Message = Failure.what();
            }
        });
    return Result;
}

using Counts = std::array<std::size_t, std::size_t(Outcome::Count)>;

void PrintCounts(const char *Name, const Counts &Row)
{
    const std::size_t Total = Row[0] + Row[1] + Row[2] + Row[3];
    const std::size_t Accepted = Row[2] + Row[3];
    std::printf("%-22s %9zu %9zu %9zu %9zu %9zu %8.2f%%\n", Name, Total, Row[0], Row[1], Row[2], Row[3],
                Total ? 100.0 * double(Accepted) / double(Total) : 0.0);
}

void PrintHeader(const char *Name)
{
    std::printf("\n%-22s %9s %9s %9s %9s %9s %9s\n", Name, "damaged", "refused", "failed", "same", "different",
                "accepted");
}

void TestDamage(const Arguments &Parsed)
{
    const std::vector<ValidFile> Files = LoadValidFiles(Parsed);
    std::cout << Files.size() << " valid files\n" << std::flush;

    std::array<Counts, std::size_t(DamageKind::Count)> ByKind{};
    std::array<Counts, std::size_t(Field::Count)> ByField{};
    std::array<unsigned, std::size_t(Field::Count)> Shown{};
    std::map<std::string, std::size_t> LateFailures;
    Counts Total{};
    double Slowest = 0;
    unsigned SlowestSample = 0;
    std::mutex Lock;

    auto AddSample = [&](unsigned Index)
    {
        const Sample Result = TestSample(Index, Parsed.Seed, Files);
        const std::lock_guard Guard(Lock);
        const auto Column = unsigned(Result.Result);
        const auto FieldIndex = unsigned(Result.File.FirstField);
        ++Total[Column];
        ++ByKind[unsigned(Result.Kind)][Column];
        if (Result.Kind != DamageKind::NotBytecode && Result.Result != Outcome::Unchanged)
            ++ByField[FieldIndex][Column];
        if (Result.Milliseconds > Slowest)
        {
            Slowest = Result.Milliseconds;
            SlowestSample = Index;
        }

        const bool IsAccepted = Result.Result == Outcome::SameOutput || Result.Result == Outcome::OtherOutput;
        const bool IsShown = Parsed.Only || (Result.Result != Outcome::Refused && Result.Result != Outcome::Unchanged &&
                                             Shown[FieldIndex] < Parsed.Shown);
        if (Result.Result == Outcome::FailedLater)
            ++LateFailures[Result.Message.substr(0, 90)];
        if (!IsShown)
            return;
        ++Shown[FieldIndex];
        std::printf("%s %u: %s, %s at byte %zu of %s%s%s\n", IsAccepted ? "ACCEPTED" : "FAILED", Index,
                    DamageName(Result.Kind), FieldName(Result.File.FirstField), Result.File.FirstByte,
                    Result.Original->Name.c_str(), Result.Message.empty() ? "" : ": ", Result.Message.c_str());
        if (!Parsed.OutputFolder.empty())
        {
            WriteFile(Parsed.OutputFolder / (std::to_string(Index) + ".luac"), Result.File.Bytes);
            WriteFile(Parsed.OutputFolder / (std::to_string(Index) + ".original.luac"), Result.Original->Bytes);
        }
    };

    if (Parsed.Only)
    {
        AddSample(*Parsed.Only);
        return;
    }
    RunInParallel(Parsed.Samples, Parsed.Threads, [&](std::size_t Index) { AddSample(unsigned(Index)); });

    PrintHeader("Damage");
    for (std::size_t Kind = 0; Kind < ByKind.size(); ++Kind)
        PrintCounts(DamageName(DamageKind(Kind)), ByKind[Kind]);
    PrintCounts("all", Total);
    PrintHeader("First damaged field");
    for (std::size_t Kind = 0; Kind < ByField.size(); ++Kind)
        PrintCounts(FieldName(Field(Kind)), ByField[Kind]);

    std::printf("\nFailed after the checks:\n");
    std::vector<std::pair<std::size_t, std::string>> Reasons;
    for (const auto &[Message, Count] : LateFailures)
        Reasons.emplace_back(Count, Message);
    std::sort(Reasons.rbegin(), Reasons.rend());
    for (std::size_t Index = 0; Index < std::min<std::size_t>(Reasons.size(), 15); ++Index)
        std::printf("%9zu  %s\n", Reasons[Index].first, Reasons[Index].second.c_str());
    std::printf("\nSlowest: %.1f ms (sample %u)\n", Slowest, SlowestSample);
}
}

int main(int ArgumentCount, char **ArgumentValues)
{
    try
    {
        ReportCrashes();
        const Arguments Parsed = ParseArguments({ArgumentValues + 1, ArgumentValues + ArgumentCount});
        if (Parsed.ChecksValid)
            return CheckValidFiles(Parsed);
        TestDamage(Parsed);
        return 0;
    }
    catch (const std::exception &Failure)
    {
        std::cerr << Failure.what() << '\n';
        return 2;
    }
}
