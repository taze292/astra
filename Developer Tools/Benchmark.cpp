#include "Astra/Decompiler.hpp"
#include "ToolSupport.hpp"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <vector>

using namespace Astra::Tools;

namespace
{
Astra::Options BenchmarkOptions()
{
    Astra::Options Settings;
    Settings.IncludeHeader = false;
    return Settings;
}

void CheckSame(const Astra::Result &Actual, const Astra::Result &Expected)
{
    if (Actual.Source != Expected.Source || Actual.Diagnostics != Expected.Diagnostics)
        throw Astra::Error("The same file gave two different results");
}

void MeasureSingle(const std::string &Bytecode, unsigned Runs)
{
    const Astra::Options Settings = BenchmarkOptions();
    const Astra::Result Expected = Astra::Decompile(Bytecode, Settings);
    for (unsigned WarmUp = 0; WarmUp < 5; ++WarmUp)
        Astra::Decompile(Bytecode, Settings);

    std::vector<double> Times;
    for (unsigned Run = 0; Run < Runs; ++Run)
    {
        Astra::Result Actual;
        Times.push_back(MeasureTime([&]() { Actual = Astra::Decompile(Bytecode, Settings); }));
        CheckSame(Actual, Expected);
    }
    std::sort(Times.begin(), Times.end());
    const double Median = Times[Times.size() / 2];
    const double Slowest5Percent = Times[(Times.size() * 95 + 99) / 100 - 1];
    std::cout << "input_bytes,output_bytes,functions,fallbacks,samples,median_ms,p95_ms,inputs_per_second\n"
              << Bytecode.size() << ',' << Expected.Source.size() << ',' << Expected.FunctionCount << ','
              << Expected.StateMachineFunctions << ',' << Runs << ',' << std::fixed << std::setprecision(4) << Median
              << ',' << Slowest5Percent << ',' << 1000.0 / Median << '\n';
}

void MeasureBatch(const std::string &Bytecode)
{
    constexpr std::size_t InputCount = 64;
    constexpr std::size_t RunCount = 7;
    const Astra::Options Settings = BenchmarkOptions();
    const Astra::Result Expected = Astra::Decompile(Bytecode, Settings);
    const std::vector<std::string_view> Inputs(InputCount, Bytecode);

    std::cout << "workers,inputs,samples,median_ms,inputs_per_second\n";
    for (unsigned Workers : {1u, 2u, 4u, 8u})
    {
        Astra::DecompileBatch(Inputs, Settings, Workers);
        std::vector<double> Times;
        for (std::size_t Run = 0; Run < RunCount; ++Run)
        {
            std::vector<Astra::BatchResult> Results;
            Times.push_back(MeasureTime([&]() { Results = Astra::DecompileBatch(Inputs, Settings, Workers); }));
            for (const auto &Result : Results)
                CheckSame(Result.Output, Expected);
        }
        std::sort(Times.begin(), Times.end());
        const double Median = Times[RunCount / 2];
        std::cout << Workers << ',' << InputCount << ',' << RunCount << ',' << Median << ','
                  << 1000.0 * InputCount / Median << '\n';
    }
}
}

int main(int ArgumentCount, char **ArgumentValues)
{
    if (ArgumentCount < 2 || ArgumentCount > 3)
    {
        std::cerr << "Usage: AstraBenchmark INPUT.luac [runs, normally 100 | --batch]\n";
        return 1;
    }
    try
    {
        const std::string Bytecode = ReadFile(ArgumentValues[1]);
        const std::string Mode = ArgumentCount > 2 ? ArgumentValues[2] : "100";
        if (Mode == "--batch")
            MeasureBatch(Bytecode);
        else
            MeasureSingle(Bytecode, ParseNumber(Mode, 5, 100000));
    }
    catch (const std::exception &Failure)
    {
        std::cerr << Failure.what() << '\n';
        return 1;
    }
    return 0;
}
