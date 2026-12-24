#include "Arguments.hpp"
#include "BatchMode.hpp"
#include "BridgeServer.hpp"
#include "ConsoleWindow.hpp"
#include "Files.hpp"
#include "Memory.hpp"
#include "SavedSettings.hpp"
#include "TrayIcon.hpp"

#include <filesystem>
#include <iostream>
#include <optional>

using namespace Astra;

namespace
{
// Commands

void PrintStatistics(const Result &Output)
{
    std::cerr << "astra: decode_ms=" << Output.Stats.DecodeMilliseconds
              << " reconstruct_ms=" << Output.Stats.ReconstructionMilliseconds
              << " finalize_ms=" << Output.Stats.FinalizationMilliseconds
              << " instructions=" << Output.Stats.InstructionCount << " symbols=" << Output.Stats.SymbolCount
              << " analysis_work=" << Output.Stats.AnalysisWork << " fallbacks=" << Output.StateMachineFunctions
              << '\n';
}

void DecompileFile(const Arguments &Parsed)
{
    const std::string &Input = Parsed.Inputs.front();
    const std::string Bytecode = ReadFile(Input, Parsed.Settings.MaxInputBytes);

    std::string Text;
    if (Parsed.Action == Mode::Disassemble)
        Text = Disassemble(Bytecode, Parsed.Settings);
    else
    {
        Result Output = Decompile(Bytecode, Parsed.Settings);
        if (Parsed.ShowStatistics)
            PrintStatistics(Output);
        for (const auto &Diagnostic : Output.Diagnostics)
            std::cerr << "astra: " << Diagnostic << '\n';
        Text = std::move(Output.Source);
    }

    std::error_code Ignored;
    if (Parsed.Output.empty())
        WriteToConsole(Text);
    else if (std::filesystem::equivalent(Input, Parsed.Output, Ignored))
        throw Error("Input and output must be different files");
    else
        WriteFile(Parsed.Output, Text);
}

int StartBridge(const Arguments &Parsed, const std::vector<std::string> &Words)
{
    bool NeedsOwnWindow = Parsed.UseOwnWindow && Parsed.UseTray && !ConsoleCanHide() && !IsClassicConsoleCopy();
    if (NeedsOwnWindow && OpenInClassicConsole(Words))
    {
        std::cout << "Astra opened in its own window, which can minimize to the notification area.\n";
        return 0;
    }

    if (LoadLowMemory())
        UseLowMemory(true);

    std::optional<TrayIcon> Tray;
    if (Parsed.UseTray)
        Tray.emplace("Astra bridge - ws://127.0.0.1:" + std::to_string(Parsed.Port) + "/decompile");
    return RunBridge(Parsed.Port, Parsed.Settings, Tray ? Tray->Hint() : std::string());
}

// Starting the program

int Run(const std::vector<std::string> &Words)
{
    const Arguments Parsed = ParseArguments(Words);
    UseLowMemory(Parsed.UseLowMemory);
    switch (Parsed.Action)
    {
    case Mode::Help:
        std::cout << HelpText;
        return 0;
    case Mode::Version:
        std::cout << "astra " ASTRA_VERSION "\n";
        return 0;
    case Mode::Batch:
        return DecompileFiles(Parsed.Inputs, Parsed.OutputFolder, Parsed.Settings, Parsed.Jobs, Parsed.Overwrite);
    case Mode::Bridge:
        return StartBridge(Parsed, Words);
    case Mode::Decompile:
    case Mode::Disassemble:
        break;
    }
    DecompileFile(Parsed);
    return 0;
}
}

int main(int ArgumentCount, char **ArgumentValues)
{
    try
    {
        return Run({ArgumentValues + 1, ArgumentValues + ArgumentCount});
    }
    catch (const std::exception &Failure)
    {
        std::cerr << "astra: " << Failure.what() << '\n';
        if (IsClassicConsoleCopy())
        {
            std::cerr << "Press Enter to close this window.";
            std::cin.get();
        }
        return 1;
    }
}
