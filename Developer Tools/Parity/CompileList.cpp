#include "Luau/Compiler.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace
{
std::string CompileFile(const std::string &Path, const Luau::CompileOptions &Options)
{
    std::ifstream File(Path, std::ios::binary);
    if (!File)
        return std::string(1, '\0') + "cannot open " + Path;
    const std::string Source((std::istreambuf_iterator<char>(File)), {});
    try
    {
        return Luau::compile(Source, Options);
    }
    catch (const std::exception &Failure)
    {
        return std::string(1, '\0') + Failure.what();
    }
}
}

int main(int ArgumentCount, char **ArgumentValues)
{
    if (ArgumentCount != 4)
    {
        std::cerr << "Usage: CompileList OPTIMIZATION DEBUG LIST\n";
        return 2;
    }
    Luau::CompileOptions Options;
    Options.optimizationLevel = std::atoi(ArgumentValues[1]);
    Options.debugLevel = std::atoi(ArgumentValues[2]);
    std::ifstream List(ArgumentValues[3], std::ios::binary);
    if (!List)
    {
        std::cerr << "Cannot open " << ArgumentValues[3] << '\n';
        return 2;
    }

    bool HasFailure = false;
    std::string Line;
    while (std::getline(List, Line))
    {
        const std::size_t Tab = Line.find('\t');
        if (Tab == std::string::npos)
            continue;
        const std::string Bytecode = CompileFile(Line.substr(0, Tab), Options);
        const std::string Output = Line.substr(Tab + 1);
        std::ofstream(Output, std::ios::binary) << Bytecode;
        const bool IsGood = !Bytecode.empty() && Bytecode.front() != 0;
        std::cout << (IsGood ? "ok " : "error ") << Output << '\n';
        HasFailure = HasFailure || !IsGood;
    }
    return HasFailure ? 1 : 0;
}
