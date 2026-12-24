#include "BatchMode.hpp"
#include "Files.hpp"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <set>
#include <thread>

namespace Astra
{
namespace
{
using Path = std::filesystem::path;

// Planning the output files

std::string ComparablePath(const Path &File)
{
    std::string Text = std::filesystem::weakly_canonical(File).generic_string();
#ifdef _WIN32
    for (char &Character : Text)
        if (Character >= 'A' && Character <= 'Z')
            Character = char(Character - 'A' + 'a');
#endif
    return Text;
}

bool IsInput(const Path &File, const std::vector<std::string> &Inputs)
{
    return std::any_of(Inputs.begin(), Inputs.end(),
                       [&](const std::string &Input)
                       {
                           std::error_code Ignored;
                           return std::filesystem::equivalent(Input, File, Ignored);
                       });
}

std::vector<Path> PlanOutputs(const std::vector<std::string> &Inputs, const Path &OutputFolder, bool Overwrite)
{
    std::vector<Path> Outputs;
    std::set<std::string> UsedPaths;
    for (const auto &Input : Inputs)
    {
        Path Output = OutputFolder / Path(Input).stem();
        Output += ".luau";
        if (!UsedPaths.insert(ComparablePath(Output)).second)
            throw Error("Batch output filename collision: " + Output.string());
        if (IsInput(Output, Inputs))
            throw Error("Batch output would overwrite an input: " + Output.string());
        if (std::filesystem::exists(Output) && (!Overwrite || !std::filesystem::is_regular_file(Output)))
            throw Error("Batch output already exists: " + Output.string());
        Outputs.push_back(std::move(Output));
    }
    return Outputs;
}

// Decompiling

unsigned DecompileGroup(const std::vector<std::string> &Inputs, const std::vector<Path> &Outputs, std::size_t First,
                        std::size_t Count, const Options &Settings)
{
    std::vector<std::string> Bytecode(Count);
    std::vector<std::string> Failures(Count);
    for (std::size_t Index = 0; Index < Count; ++Index)
    {
        try
        {
            Bytecode[Index] = ReadFile(Inputs[First + Index], Settings.MaxInputBytes);
        }
        catch (const std::exception &Failure)
        {
            Failures[Index] = Failure.what();
        }
    }

    std::vector<std::string_view> Views(Bytecode.begin(), Bytecode.end());
    std::vector<BatchResult> Results = DecompileBatch(Views, Settings, unsigned(Count));

    unsigned Failed = 0;
    for (std::size_t Index = 0; Index < Count; ++Index)
    {
        const std::string &Input = Inputs[First + Index];
        std::string &Failure = Failures[Index];
        const BatchResult &Current = Results[Index];
        try
        {
            if (Failure.empty())
                Failure = Current.Failure;
            if (Failure.empty())
                WriteFile(Outputs[First + Index], Current.Output.Source);
        }
        catch (const std::exception &WriteFailure)
        {
            Failure = WriteFailure.what();
        }

        for (const auto &Diagnostic : Current.Output.Diagnostics)
            std::cerr << Input << ": " << Diagnostic << '\n';
        if (!Failure.empty())
        {
            std::cerr << Input << ": " << Failure << '\n';
            ++Failed;
        }
    }
    return Failed;
}
}

int DecompileFiles(const std::vector<std::string> &Inputs, const std::string &OutputFolder, const Options &Settings,
                   unsigned Jobs, bool Overwrite)
{
    const std::vector<Path> Outputs = PlanOutputs(Inputs, OutputFolder, Overwrite);
    std::filesystem::create_directories(OutputFolder);

    std::size_t GroupSize = Jobs != 0 ? Jobs : std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    std::size_t Failed = 0;
    for (std::size_t First = 0; First < Inputs.size(); First += GroupSize)
    {
        std::size_t Count = std::min(GroupSize, Inputs.size() - First);
        Failed += DecompileGroup(Inputs, Outputs, First, Count, Settings);
    }
    std::cerr << "astra: " << Inputs.size() - Failed << " succeeded, " << Failed << " failed\n";
    return Failed == 0 ? 0 : 1;
}
}
