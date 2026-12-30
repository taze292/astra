#include "Astra/Decompiler.hpp"
#include "Bytecode.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

#include <vector>

namespace Astra::Tests
{
namespace
{
// Writing bytecode

void AddNumber(std::string &Out, unsigned Value)
{
    do
    {
        const unsigned Bits = Value & 127;
        Value >>= 7;
        Out += char(Bits | (Value ? 128 : 0));
    } while (Value != 0);
}

void AddWord(std::string &Out, std::uint32_t Value)
{
    for (unsigned Shift = 0; Shift < 32; Shift += 8)
        Out += char(Value >> Shift);
}

std::uint32_t MakeAbc(Opcode Op, unsigned A = 0, unsigned B = 0, unsigned C = 0)
{
    return unsigned(Op) | (A << 8) | (B << 16) | (C << 24);
}

std::uint32_t MakeAd(Opcode Op, unsigned A, int D)
{
    return unsigned(Op) | (A << 8) | (std::uint32_t(std::uint16_t(D)) << 16);
}

std::string MakeConstant(ConstantKind Kind)
{
    return std::string(1, char(Kind));
}

std::string MakeConstant(ConstantKind Kind, unsigned Value)
{
    std::string Constant = MakeConstant(Kind);
    AddNumber(Constant, Value);
    return Constant;
}

std::string MakeImport(std::uint32_t Path)
{
    std::string Constant = MakeConstant(ConstantKind::Import);
    AddWord(Constant, Path);
    return Constant;
}

constexpr std::uint32_t OneNameImport(unsigned Constant)
{
    return (1u << 30) | (Constant << 20);
}

const std::uint32_t ReturnNothing = MakeAbc(Opcode::Return, 0, 1);

struct HandmadeFunction
{
    std::vector<std::uint32_t> Code{ReturnNothing};
    std::vector<std::string> Constants = {};
    unsigned UpvalueCount = 0;
    unsigned StackSize = 2;
};

const std::string Strings[] = {"Class", "Member", "tonumber"};
constexpr unsigned ClassString = 1, MemberString = 2, ToNumberString = 3;

std::string MakeFunction(const HandmadeFunction &Function, bool IsEncoded, unsigned Version)
{
    std::string Out;
    Out += char(Function.StackSize);
    Out += '\0';
    Out += char(Function.UpvalueCount);
    Out += '\0';
    if (Version >= 4)
    {
        Out += '\0';
        AddNumber(Out, 0);
    }

    AddNumber(Out, unsigned(Function.Code.size()));
    for (std::size_t Pc = 0; Pc < Function.Code.size();)
    {
        const std::uint32_t Word = Function.Code[Pc];
        const unsigned Op = Word & 255;
        AddWord(Out, IsEncoded ? (Word & ~255u) | (Op * 227 & 255) : Word);
        for (unsigned Extra = 1; Extra < InstructionWords(Opcode(Op)); ++Extra)
            AddWord(Out, Function.Code[Pc + Extra]);
        Pc += InstructionWords(Opcode(Op));
    }

    AddNumber(Out, unsigned(Function.Constants.size()));
    for (const auto &Constant : Function.Constants)
        Out += Constant;
    AddNumber(Out, 0);
    AddNumber(Out, 0);
    AddNumber(Out, 0);
    Out += '\0';
    Out += '\0';
    if (Version >= 11)
        AddNumber(Out, 0);
    return Out;
}

std::string MakeBytecode(const std::vector<HandmadeFunction> &Functions, bool IsEncoded, unsigned Version = 3)
{
    std::string Out(1, char(Version));
    if (Version >= 4)
        Out += '\1';
    AddNumber(Out, unsigned(std::size(Strings)));
    for (const auto &Text : Strings)
    {
        AddNumber(Out, unsigned(Text.size()));
        Out += Text;
    }
    AddNumber(Out, unsigned(Functions.size()));
    for (const auto &Function : Functions)
    {
        const std::string Bytes = MakeFunction(Function, IsEncoded, Version);
        if (Version >= 12)
            AddNumber(Out, unsigned(Bytes.size()));
        Out += Bytes;
    }
    AddNumber(Out, unsigned(Functions.size() - 1));
    return Out;
}

void CheckRefused(const std::vector<HandmadeFunction> &Functions, const std::string &Message)
{
    for (bool IsEncoded : {false, true})
    {
        Options Settings;
        Settings.StrictChecks = false;
        Settings.Encoding = IsEncoded ? OpcodeEncoding::Roblox : OpcodeEncoding::Plain;
        CheckFails([&]() { ReadBytecode(MakeBytecode(Functions, IsEncoded), Settings); }, Message);
    }
}

// The tests

void TestJumps()
{
    const std::string Message = "Jump target is outside code";
    for (auto Op : {Opcode::Jump, Opcode::JumpBack, Opcode::JumpIf, Opcode::JumpIfNot})
        CheckRefused({{.Code = {MakeAd(Op, 0, -2), ReturnNothing}}}, Message);
    const std::uint32_t LongJump = unsigned(Opcode::JumpExtended) | (std::uint32_t(-2) << 8);
    CheckRefused({{.Code = {LongJump, ReturnNothing}}}, Message);
}

void TestRegisters()
{
    const std::string Message = "Register index out of range";
    const std::uint32_t Call = MakeAbc(Opcode::Call, 0, 1, 1);
    const unsigned MathAbs = unsigned(Builtin::MathAbs);
    const std::vector<std::string> Nil = {MakeConstant(ConstantKind::Nil)};

    CheckRefused({{.Code = {MakeAbc(Opcode::FastCall1, MathAbs, 255, 0), Call, ReturnNothing}}}, Message);
    for (auto Op : {Opcode::FastCall2, Opcode::FastCall2Constant, Opcode::FastCall3})
        CheckRefused({{.Code = {MakeAbc(Op, MathAbs, 255, 1), 0, Call, ReturnNothing}, .Constants = Nil}}, Message);
    CheckRefused({{.Code = {MakeAbc(Opcode::FastCall2, MathAbs, 0, 1), 255, Call, ReturnNothing}}}, Message);
    CheckRefused({{.Code = {MakeAbc(Opcode::FastCall3, MathAbs, 0, 1), 255u << 8, Call, ReturnNothing}}}, Message);
    CheckRefused({{.Code = {MakeAd(Opcode::ComparePrototype, 255, 0), 1, ReturnNothing}}}, Message);
}

void TestConstants()
{
    const std::vector<std::string> Nil = {MakeConstant(ConstantKind::Nil)};
    CheckRefused({{.Code = {MakeAbc(Opcode::FastCall2Constant, unsigned(Builtin::MathAbs), 0, 1), 7,
                            MakeAbc(Opcode::Call, 0, 1, 1), ReturnNothing}}},
                 "Constant index out of range");
    CheckRefused({{.Code = {MakeAd(Opcode::DuplicateTable, 0, 0), ReturnNothing}, .Constants = Nil}},
                 "DUPTABLE needs a table template");
    CheckRefused({{.Code = {MakeAd(Opcode::GetImport, 0, 0), OneNameImport(0), ReturnNothing}, .Constants = Nil}},
                 "GETIMPORT needs an import constant");

    const std::string Text = MakeConstant(ConstantKind::String, ClassString);
    CheckRefused({{.Constants = {Text, MakeImport(OneNameImport(9))}}}, "invalid import constant path");
    CheckRefused({{.Constants = {Text, MakeImport(0)}}}, "empty import constant path");
}

void TestLaterImport(unsigned Version)
{
    const HandmadeFunction Function = {
        .Code = {MakeAd(Opcode::GetImport, 0, 0), OneNameImport(1), MakeAd(Opcode::LoadNumber, 1, 27),
                 MakeAbc(Opcode::Call, 0, 2, 2), MakeAbc(Opcode::Return, 0, 2)},
        .Constants = {MakeImport(OneNameImport(1)), MakeConstant(ConstantKind::String, ToNumberString)},
    };
    Check(RunBytecode(MakeBytecode({Function}, false, Version)) == "3:2:27;", "The test case itself is wrong");
    Options Settings;
    Settings.StrictChecks = false;
    for (bool IsEncoded : {false, true})
    {
        const std::string Output = Decompile(MakeBytecode({Function}, IsEncoded, Version), Settings).Source;
        Check(RunSource(Output) == "3:2:27;", "Does something else:\n" + Output);
    }
}

void TestClosures()
{
    const HandmadeFunction Child = {.UpvalueCount = 1};
    const HandmadeFunction Parent = {
        .Code = {MakeAd(Opcode::DuplicateClosure, 0, 0), MakeAbc(Opcode::Capture, unsigned(CaptureKind::Reference), 1),
                 ReturnNothing},
        .Constants = {MakeConstant(ConstantKind::Closure, 0)},
    };
    CheckRefused({Child, Parent}, "DUPCLOSURE cannot capture a reference");
}

void TestImpossibleClasses()
{
    const std::string ClassName = MakeConstant(ConstantKind::String, ClassString);
    const std::string MemberName = MakeConstant(ConstantKind::String, MemberString);
    auto MakeShape = [](unsigned Name, unsigned FieldCount, unsigned MethodCount)
    {
        std::string Shape = MakeConstant(ConstantKind::ClassShape, Name);
        AddNumber(Shape, FieldCount);
        AddNumber(Shape, MethodCount);
        return Shape;
    };
    auto MakeClass = [](unsigned Register, unsigned Shape)
    {
        return std::vector<std::uint32_t>{MakeAbc(Opcode::NewClass, 0, Register), Shape, ReturnNothing};
    };

    CheckRefused({{.Code = {MakeAbc(Opcode::NewClassMember, 0, 0, 255), 0, ReturnNothing}, .Constants = {MemberName}}},
                 "Register index out of range");
    CheckRefused({{.Code = MakeClass(255, 0), .Constants = {MemberName}}}, "NEWCLASS needs a class shape");
    CheckRefused({{.Code = MakeClass(254, 1), .Constants = {ClassName, MakeShape(0, 0, 0)}}},
                 "Register index out of range");
    CheckRefused({{.Code = MakeClass(254, 1), .Constants = {ClassName, MakeShape(7, 0, 0)}}},
                 "invalid class name constant");
    std::string UnknownMember = MakeShape(0, 1, 0);
    AddNumber(UnknownMember, 7);
    CheckRefused({{.Code = MakeClass(254, 1), .Constants = {ClassName, UnknownMember}}},
                 "invalid class member name constant");
}

void TestClassFormats()
{
    const std::string ClassName = MakeConstant(ConstantKind::String, ClassString);
    const std::string MemberName = MakeConstant(ConstantKind::String, MemberString);
    const std::vector<unsigned> OldShape = {1, 0, 1};
    const std::vector<unsigned> NewShape = {0, 0, 1, 0, 1};
    const std::vector<unsigned> PrivateShape = {1, 1, 2, 1, 1};
    const std::vector<unsigned> OldEmptyShape = {0, 0};
    const std::vector<unsigned> NewEmptyShape = {0, 0, 0, 0};
    for (const auto &Numbers : {OldShape, NewShape, PrivateShape, OldEmptyShape, NewEmptyShape})
    {
        std::string Shape = MakeConstant(ConstantKind::ClassShape, 0);
        for (unsigned Number : Numbers)
            AddNumber(Shape, Number);
        const HandmadeFunction Function = {
            .Code = {MakeAbc(Opcode::NewClass, 0, 255), 2, ReturnNothing},
            .Constants = {ClassName, MemberName, Shape},
        };
        Options Settings;
        Settings.StrictChecks = false;
        const Chunk Parsed = ReadBytecode(MakeBytecode({Function}, false, 100), Settings);
        const auto &Constants = Parsed.Prototypes[0].Constants;
        Check(Constants.size() == 3 && Constants[2].Index == 0, "The class has a wrong name");
        const std::size_t MemberCount = Numbers.size() == 5 || Numbers.size() == 3 ? 1 : 0;
        Check(Constants[2].Entries.size() == MemberCount, "The class has a wrong number of members");
    }
}

void TestManyLocals(int Optimization)
{
    std::string Source = "local total = 0\n";
    for (unsigned Index = 1; Index <= 2048; ++Index)
        Source += "do local value = " + std::to_string(Index) + "; total += value end\n";
    Source += "for key, value in ipairs({3, 7, 9}) do total += key * value end\nreturn total";
    const std::string Bytecode = CompileLuau(Source, Optimization, 2);

    for (bool UseNativeCaptures : {false, true})
    {
        Options Settings;
        Settings.NativeCaptures = UseNativeCaptures;
        if (Optimization == 0 && !UseNativeCaptures)
            Settings.OptimizationPasses = 0;
        Check(RunSource(Decompile(Bytecode, Settings).Source) == RunBytecode(Bytecode), "A variable has a wrong value");
    }
}
}

void TestBytecodeChecks()
{
    RunTest("Impossible jumps", TestJumps);
    RunTest("Impossible registers", TestRegisters);
    RunTest("Impossible constants", TestConstants);
    RunTest("Impossible closures", TestClosures);
    RunTest("Impossible classes", TestImpossibleClasses);
    RunTest("Class formats", TestClassFormats);
    for (unsigned Version = 3; Version <= 14; ++Version)
        RunTest("Later import (version " + std::to_string(Version) + ")", [&]() { TestLaterImport(Version); });
    for (int Optimization : {0, 1, 2})
        RunTest("Many locals", [&]() { TestManyLocals(Optimization); });
}
}
