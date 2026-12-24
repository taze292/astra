#include "Astra/Decompiler.hpp"

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <chrono>
#include <string>

using emscripten::val;

namespace
{
Astra::Options ReadOptions(const val &Object)
{
    Astra::Options Settings;
    const val Names = val::global("Object").call<val>("keys", Object);
    const unsigned Count = Names["length"].as<unsigned>();
    for (unsigned Index = 0; Index < Count; ++Index)
    {
        const std::string Name = Names[Index].as<std::string>();
        Astra::ApplyOption(Settings, Name, Object[Name].as<std::string>());
    }
    return Settings;
}

val MakeFailure(const std::string &Message)
{
    val Answer = val::object();
    Answer.set("Succeeded", false);
    Answer.set("Error", Message);
    return Answer;
}

val Decompile(const std::string &Bytecode, const val &OptionObject)
{
    try
    {
        const Astra::Options Settings = ReadOptions(OptionObject);
        const auto Start = std::chrono::steady_clock::now();
        const Astra::Result Output = Astra::Decompile(Bytecode, Settings);
        const std::chrono::duration<double, std::milli> Time = std::chrono::steady_clock::now() - Start;

        val Answer = val::object();
        Answer.set("Succeeded", true);
        Answer.set("Source", Output.Source);
        Answer.set("BytecodeVersion", Output.BytecodeVersion);
        Answer.set("FunctionCount", unsigned(Output.FunctionCount));
        Answer.set("Encoding", std::string(Output.Encoding == Astra::OpcodeEncoding::Roblox ? "Roblox" : "plain"));
        Answer.set("Milliseconds", Time.count());
        return Answer;
    }
    catch (const std::exception &Failure)
    {
        return MakeFailure(Failure.what());
    }
}

val Disassemble(const std::string &Bytecode, const val &OptionObject)
{
    try
    {
        val Answer = val::object();
        Answer.set("Succeeded", true);
        Answer.set("Source", Astra::Disassemble(Bytecode, ReadOptions(OptionObject)));
        return Answer;
    }
    catch (const std::exception &Failure)
    {
        return MakeFailure(Failure.what());
    }
}
}

EMSCRIPTEN_BINDINGS(Astra)
{
    emscripten::function("Decompile", &Decompile);
    emscripten::function("Disassemble", &Disassemble);
}
