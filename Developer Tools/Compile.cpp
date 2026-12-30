#include "Luau/Compiler.h"
#include "LuauFlags.hpp"
#include "ToolSupport.hpp"

#include <iostream>
#include <stdexcept>

using namespace Astra::Tools;

int main(int ArgumentCount, char **ArgumentValues)
{
    if (ArgumentCount < 3 || ArgumentCount > 5)
    {
        std::cerr << "Usage: AstraCompile INPUT.luau OUTPUT.luac [optimization 0-2] [debug 0-2]\n";
        return 1;
    }
    try
    {
        Luau::CompileOptions Options;
        Options.optimizationLevel = ArgumentCount > 3 ? int(ParseNumber(ArgumentValues[3], 0, 2)) : 1;
        Options.debugLevel = ArgumentCount > 4 ? int(ParseNumber(ArgumentValues[4], 0, 2)) : 2;
        const std::string Source = ReadFile(ArgumentValues[1]);
        std::string Bytecode = Luau::compile(Source, Options);
        if (!Bytecode.empty() && Bytecode.front() == 0)
        {
            const ClassFlags WithClasses;
            Bytecode = Luau::compile(Source, Options);
        }
        if (Bytecode.empty() || Bytecode.front() == 0)
            throw std::runtime_error("The script has a mistake" + Bytecode.substr(Bytecode.empty() ? 0 : 1));
        WriteFile(ArgumentValues[2], Bytecode);
    }
    catch (const std::exception &Failure)
    {
        std::cerr << Failure.what() << '\n';
        return 1;
    }
    return 0;
}
