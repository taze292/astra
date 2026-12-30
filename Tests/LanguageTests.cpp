#include "Astra/Decompiler.hpp"
#include "Cases/LanguageCases.hpp"
#include "Luau/BytecodeUtils.h"
#include "Luau/Common.h"
#include "Luau/Compiler.h"
#include "LuauCompatibility.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

#include <algorithm>

namespace Astra::Tests
{
namespace
{
void TestAllLevels(const SourceCase &Case)
{
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 2})
            for (bool UseStateMachine : {false, true})
            {
                const std::string Level = " (optimization " + std::to_string(Optimization) + ", debug " +
                                          std::to_string(Debug) + (UseStateMachine ? ", state machine)" : ")");
                RunTest(Case.Name + Level,
                        [&]()
                        {
                            const std::string Bytecode = CompileLuau(Case.Source, Optimization, Debug);
                            Options Settings;
                            Settings.ForceStateMachine = UseStateMachine;
                            Settings.AllowFallback = UseStateMachine;
                            const Result Output = Decompile(Bytecode, Settings);

                            Check(!Contains(Output.Source, ";"), "Has a semicolon:\n" + Output.Source);
                            Check(!Contains(Output.Source, "end)("),
                                  "Calls a function right where it is written:\n" + Output.Source);
                            if (!UseStateMachine && Case.Name.starts_with("cf_"))
                                Check(Output.StateMachineFunctions == 0, "Needs a state machine:\n" + Output.Source);

                            const std::string Recompiled = CompileLuau(Output.Source, Optimization, Debug);
                            Check(RunBytecode(Recompiled) == RunBytecode(Bytecode),
                                  "Does something else:\n" + Output.Source);
                        });
            }
}

// Bytecode versions

Luau::FValue<bool> *FindFlag(std::string_view Name)
{
    for (auto *Flag = Luau::FValue<bool>::list; Flag; Flag = Flag->next)
        if (Name == Flag->name)
            return Flag;
    return nullptr;
}

class FlagScope
{
public:
    FlagScope(Luau::FValue<bool> *Flag, bool Value) : Flag(Flag), OldValue(Flag && Flag->value)
    {
        if (Flag)
            Flag->value = Value;
    }

    ~FlagScope()
    {
        if (Flag)
            Flag->value = OldValue;
    }

    FlagScope(const FlagScope &) = delete;
    FlagScope &operator=(const FlagScope &) = delete;

private:
    Luau::FValue<bool> *Flag;
    bool OldValue;
};

unsigned CompiledVersion()
{
    return static_cast<unsigned char>(CompileLuau("return 1").front());
}

#if LUAU_HAS_ENCODER
class RobloxEncoder : public Luau::BytecodeEncoder
{
public:
    void encode(std::uint32_t *Words, std::size_t Count) override
    {
        for (std::size_t Pc = 0; Pc < Count;)
        {
            auto Opcode = LuauOpcode(Words[Pc] & 255);
            Words[Pc] = (Words[Pc] & ~255u) | (unsigned(Opcode) * 227 & 255);
            Pc += Luau::getOpLength(Opcode);
        }
    }
};
#endif

void TestVersion(const SourceCase &Case, unsigned Version)
{
    const std::string Plain = CompileLuau(Case.Source, 1, 2);
    const std::string Encoded = EncodeForRoblox(Plain);
#if LUAU_HAS_ENCODER
    RobloxEncoder Encoder;
    Luau::CompileOptions CompilerSettings;
    CompilerSettings.debugLevel = 2;
    Check(Luau::compile(Case.Source, CompilerSettings, {}, &Encoder) == Encoded, "EncodeForRoblox is wrong");
#endif

    const std::string Expected = RunBytecode(Plain);
    for (const auto &Bytecode : {Plain, Encoded})
    {
        const Result Output = Decompile(Bytecode);
        Check(Output.BytecodeVersion == Version, "Found the wrong bytecode version");
        Check(Output.Encoding == (Bytecode == Encoded ? OpcodeEncoding::Roblox : OpcodeEncoding::Plain),
              "Found the wrong opcode encoding");
        Check(RunBytecode(CompileLuau(Output.Source, 1, 2)) == Expected, "Does something else:\n" + Output.Source);
    }

    Options Settings;
    Settings.IncludeHeader = false;
    Check(Decompile(Encoded + std::string(24, '\0'), Settings).Source == Decompile(Encoded, Settings).Source,
          "The bytes Roblox adds at the end change the result");
}

void TestVersions()
{
    std::vector<unsigned> TestedVersions;
    for (const char *FlagName :
         {"", "LuauEmitCallFeedback", "LuauBytecodeCostModel", "LuauCompileEmitVectorDouble", "LuauCompileFastpcall"})
    {
        FlagScope Scope(FindFlag(FlagName), true);
        unsigned Version = CompiledVersion();
        if (std::find(TestedVersions.begin(), TestedVersions.end(), Version) != TestedVersions.end())
            continue;
        TestedVersions.push_back(Version);
        for (const auto &Case : LanguageCases)
            RunTest(Case.Name + " (version " + std::to_string(Version) + ")", [&]() { TestVersion(Case, Version); });
    }
}

void TestExactVectors()
{
    const std::string Source = "return vector.create(1, 1/2^32, 1/2^256)";
    Luau::CompileOptions CompilerSettings;
    CompilerSettings.optimizationLevel = 2;
    CompilerSettings.vectorPrecision = 1;
    Options Settings;
    Settings.VectorConstructor = "vector.create";

    auto *CostModel = FindFlag("LuauBytecodeCostModel");
    auto *ExactVectors = FindFlag("LuauCompileEmitVectorDouble");
    FlagScope CostModelScope(CostModel, true);
    if (CostModel && ExactVectors)
    {
        FlagScope ExactVectorScope(ExactVectors, false);
        const Result Output = Decompile(Luau::compile(Source, CompilerSettings), Settings);
        Check(Output.BytecodeVersion == 12, "Expected version 12");
        Check(Contains(Output.Source, "vector.create("), "Lost a version 12 vector:\n" + Output.Source);
    }

    FlagScope ExactVectorScope(ExactVectors, true);
    std::string Bytecode = Luau::compile(Source, CompilerSettings);
    const Result Output = Decompile(Bytecode, Settings);
    Check(Output.BytecodeVersion >= 13, "Expected version 13");
    Check(Contains(Output.Source, "8.636"), "Lost precision:\n" + Output.Source);
    CompileLuau(Output.Source);

    Bytecode[0] = 12;
    CheckFails([&]() { Decompile(Bytecode); });
}

// Special bytecode

void TestClosedCapture(bool CaptureAgain)
{
    Luau::BytecodeBuilder Builder;
    unsigned Increment = Builder.beginFunction(0);
    Builder.emitABC(LOP_GETUPVAL, 0, 0, 0);
    Builder.emitAD(LOP_LOADN, 1, 1);
    Builder.emitABC(LOP_ADD, 0, 0, 1);
    Builder.emitABC(LOP_SETUPVAL, 0, 0, 0);
    Builder.emitABC(LOP_RETURN, 0, 2, 0);
    Builder.endFunction(2, 1);

    unsigned Main = Builder.beginFunction(0);
    std::int16_t Child = Builder.addChildFunction(Increment);
    Builder.emitAD(LOP_LOADN, 0, 5);
    Builder.emitAD(LOP_NEWCLOSURE, 1, Child);
    Builder.emitABC(LOP_CAPTURE, LCT_REF, 0, 0);
    Builder.emitABC(LOP_CLOSEUPVALS, 0, 0, 0);
    if (CaptureAgain)
    {
        Builder.emitAD(LOP_NEWCLOSURE, 2, Child);
        Builder.emitABC(LOP_CAPTURE, LCT_REF, 0, 0);
    }
    Builder.emitABC(LOP_MOVE, 3, 1, 0);
    Builder.emitABC(LOP_CALL, 3, 1, 1);
    if (CaptureAgain)
        Builder.emitABC(LOP_CALL, 2, 1, 1);
    Builder.emitABC(LOP_RETURN, 0, 2, 0);
    Builder.endFunction(4, 0);
    FinishBytecode(Builder, Main);

    const std::string &Bytecode = Builder.getBytecode();
    for (bool UseNativeCaptures : {false, true})
        for (bool UseStateMachine : {false, true})
        {
            Options Settings;
            Settings.StrictChecks = false;
            Settings.NativeCaptures = UseNativeCaptures;
            Settings.ForceStateMachine = UseStateMachine;
            Settings.AllowFallback = UseStateMachine;
            const std::string Source = Decompile(Bytecode, Settings).Source;
            Check(RunSource(Source) == RunBytecode(Bytecode), "The closed variable changed:\n" + Source);
        }
}

void TestDamagedFiles()
{
    const std::string Bytecode = CompileLuau("return 123");
    for (std::size_t Size = 0; Size < Bytecode.size(); ++Size)
        CheckFails([&]() { Decompile(std::string_view(Bytecode).substr(0, Size)); });
    CheckFails([&]() { Decompile(Bytecode + "extra"); });
    CheckFails([]() { Decompile("\xff"); });
    CheckFails([]() { Decompile("\x09\x03\xff\xff\xff\xff\xff"); });
}
}

void TestLanguage()
{
    for (const auto &Case : LanguageCases)
        TestAllLevels(Case);
    TestVersions();
    RunTest("Exact vectors", TestExactVectors);
    RunTest("Closed capture", []() { TestClosedCapture(false); });
    RunTest("Closed capture, captured again", []() { TestClosedCapture(true); });
    RunTest("Damaged files", TestDamagedFiles);
}
}
