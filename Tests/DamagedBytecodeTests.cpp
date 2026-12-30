#include "Astra/Decompiler.hpp"
#include "Bytecode.hpp"
#include "Luau/BytecodeBuilder.h"
#include "LuauCompatibility.hpp"
#include "LuauFlags.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

#include <functional>

namespace Astra::Tests
{
namespace
{
const std::string Script = R"(
local total, names = 0, {"one", "two", "three"}
local settings = {speed = 16, jump = 50}
local function add(amount, ...)
    total += amount * 2
    return math.max(total, amount), ...
end
for index = 1, 10 do
    if index % 3 == 0 then
        add(index, "third")
    end
end
for key, value in pairs(settings) do
    names[key] = string.format("%s = %d", key, value)
end
return total > 5, names, settings.speed
)";

bool IsAccepted(const std::string &Bytecode, bool UseStrictChecks = true)
{
    Options Settings;
    Settings.StrictChecks = UseStrictChecks;
    try
    {
        ReadBytecode(Bytecode, Settings);
        return true;
    }
    catch (const Error &)
    {
        return false;
    }
}

// Changing one instruction

using ChangeWord = std::function<std::uint32_t(std::uint32_t)>;

ChangeWord Add(std::uint32_t Value)
{
    return [Value](std::uint32_t Word)
    {
        return Word + Value;
    };
}

constexpr std::uint32_t OneA = 1u << 8, OneB = 1u << 16, OneC = 1u << 24;

std::string ChangeInstruction(std::string Bytecode, Opcode Op, const ChangeWord &Change, unsigned Word = 0)
{
    const Chunk Parsed = ReadBytecode(Bytecode, {});
    for (const Prototype &Proto : Parsed.Prototypes)
        for (const Instruction &Instr : Proto.Instructions)
        {
            if (Instr.Op != Op)
                continue;
            const std::uint32_t Value = Change(Proto.Code[Instr.Pc + Word]);
            for (unsigned Byte = 0; Byte < 4; ++Byte)
                Bytecode[Proto.CodeOffset + (Instr.Pc + Word) * 4 + Byte] = char(Value >> (Byte * 8));
            return Bytecode;
        }
    throw std::runtime_error("The script has no " + OpcodeName(Op));
}

struct Change
{
    std::string Source;
    Opcode Op;
    std::uint32_t Difference;
    std::string Message;
    unsigned Word = 0;
};

const Change Changes[] = {
    {"print(1)", Opcode::Return, OneA, "RETURN has an invalid operand"},
    {"x = 1", Opcode::SetGlobal, OneC, "The hash of a name is wrong"},
    {"local a, b = ... return b, a", Opcode::Move, OneB * 2, "has no value"},
    {"local a = x return a == 'b', 'c'", Opcode::LoadConstant, 0u - OneB, "is not used"},
    {"return {x, y}", Opcode::SetList, 1, "wrong position in the table", 1},
    {"return {x, y}", Opcode::NewTable, 1, "wrong list size", 1},
    {"return {x, y}", Opcode::NewTable, OneB * 9, "wrong number of fields"},
    {"return math.max(x, y)", Opcode::FastCall2, OneA, "it does not belong to the called function"},
    {"local a, b = ... return math.max(a, b)", Opcode::FastCall2, OneB, "its call uses other arguments"},
    {"local a = ... for i = 1, a do a = -i end", Opcode::NumericForLoop, OneB, "the loop does not return to its start"},
    {"for i = 1, x do print(i) end", Opcode::NumericForPrepare, 0u - OneB, "the loop does not continue after its end"},
    {"for k in x do print(k) end", Opcode::GenericForLoop, OneA, "the loop"},
    {"return x > 1", Opcode::LoadBoolean, OneC, "LOADB has an invalid operand"},
    {"return x(...)", Opcode::Call, OneB, "an open list of values is not used"},
    {"return x:y()", Opcode::NameCall, OneA, ""},
    {"local a = 1 return function() a += 1 end", Opcode::CloseUpvalues, OneA, "a captured variable is not closed"},
};

void TestChange(const Change &Case)
{
    const std::string Bytecode = CompileLuau(Case.Source, 1, 0);
    CheckFails([&]() { ReadBytecode(ChangeInstruction(Bytecode, Case.Op, Add(Case.Difference), Case.Word), {}); },
               Case.Message);
}

void TestOption()
{
    const std::string Changed = ChangeInstruction(CompileLuau("print(1)"), Opcode::Return, Add(OneA));
    Check(!IsAccepted(Changed), "An impossible RETURN is accepted");
    Check(IsAccepted(Changed, false), "The option strict-checks does nothing");
}

// Luau ignores some bits, and Roblox can leave anything in them

void TestCaptures()
{
    const std::string Bytecode = CompileLuau("local a = 1 return function() a += 1 end");
    const Chunk Parsed = ReadBytecode(Bytecode, {});
    const Prototype &Main = Parsed.Prototypes.back();
    for (const Instruction &Instr : Main.Instructions)
    {
        if (Instr.Captures.empty())
            continue;
        for (unsigned Marker : {0u, 1u, 254u, 255u})
        {
            std::string Changed = Bytecode;
            Changed[Main.CodeOffset + (Instr.Pc + 1) * 4 + 3] = char(Marker);
            Check(IsAccepted(Changed), "Refuses the marker " + std::to_string(Marker));
        }
        return;
    }
    Check(false, "There is no closure");
}

void TestIgnoredBits(int Optimization, std::uint32_t Noise)
{
    Options Settings;
    Settings.IncludeHeader = false;
    const std::string Bytecode = CompileLuau(Script, Optimization, 1);
    std::string Changed = Bytecode;
    auto AddNoise = [&](std::size_t Offset, std::uint32_t UsedBits)
    {
        for (unsigned Byte = 0; Byte < 4; ++Byte)
            Changed[Offset + Byte] = char(Changed[Offset + Byte] | ((Noise & ~UsedBits) >> (Byte * 8) & 255));
    };
    for (const Prototype &Proto : ReadBytecode(Bytecode, {}).Prototypes)
        for (const Instruction &Instr : Proto.Instructions)
        {
            const std::size_t Offset = Proto.CodeOffset + Instr.Pc * 4;
            AddNoise(Offset, UsedOperandBits(Instr.Op));
            if (InstructionWords(Instr.Op) == 2)
                AddNoise(Offset + 4,
                         UsedAuxBits(Instr.Op) & (Instr.Op == Opcode::GetImport ? UsedImportBits(Instr.Aux) : ~0u));
        }
    Check(Changed != Bytecode, "Nothing was changed");
    Check(Decompile(Changed, Settings).Source == Decompile(Bytecode, Settings).Source,
          "Ignored bits change the result");
}

void TestLineGroups()
{
    std::string Bytecode = CompileLuau("print(1)\n\nprint(2)", 1, 1);
    const std::size_t Position = Bytecode.rfind(std::string("\x01\x18\0", 3));
    Check(Position != std::string::npos, "There are no line numbers");
    for (char Shift : {5, 9, 17})
    {
        Bytecode[Position + 1] = Shift;
        Check(IsAccepted(Bytecode), "Refuses line groups of size " + std::to_string(Shift));
    }
}

void TestInlinedClosures()
{
    const std::string Bytecode = CompileLuau(R"(
local function wrap(run)
    return function()
        return run()
    end
end
local first = wrap(function()
    return 1
end)
local value = ...
value += 1
local second = function()
    value += 1
end
return first, second, wrap(value)
)",
                                             2, 1);
    Check(IsAccepted(Bytecode), "Refuses a function that was inlined with DUPCLOSURE and with NEWCLOSURE");
}

// The order of constants

const std::string ClassWithConstants = R"(
local function Make(Kind, Sound)
    local class Animal
        public Name
        function GetKind(self) return Kind end
        function GetSound(self) return Sound end
        function Speak(self) return self.Name .. Kind end
    end
    return Animal
end
local Dog = Make("dog", "bark")
return Dog({ Name = "Rex" }):Speak(), "dog"
)";

const std::string ValidOrders[] = {
    ClassWithConstants,
    "local class Box public Value end return Box({ Value = f('early'), Value = 'late' }), 'end'",
    "local class Box public Value end return Box({ Value = 'late', Value = f('early') }), Box({ Value = 'x', Value = "
    "'y' })",
    "return { a = f('early'), a = 'late' }, { a = 'late', a = f('early') }, { a = 'unused', a = 'used' }",
    "local one, two = { a = 'y' }, { a = 'unused', a = 'y' } return one, two, { a = f('b'), a = 'c' }, 'end'",
};

void TestValidOrder(const std::string &Source)
{
    const Tools::ClassFlags WithClasses;
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 2})
        {
            const std::string Bytecode = CompileLuau(Source, Optimization, Debug);
            ReadBytecode(Bytecode, {});
            ReadBytecode(EncodeForRoblox(Bytecode), {});
        }
}

void TestManyTemplates()
{
    std::string Source = "local list = {}\n";
    for (int Index = 0; Index < 33000; ++Index)
        Source += "list['a" + std::to_string(Index) + "']=1 ";
    ReadBytecode(CompileLuau(Source + "return { x = f('y'), z = 'w' }, function() end, a1.a2", 1, 0), {});
}

const Change WrongOrders[] = {
    {"return 'a', 'b', 'b', 'a'", Opcode::LoadConstant, OneB, "The constants are not in order"},
    {"local class A end return 'a', 'b', 'b', 'a'", Opcode::LoadConstant, OneB, "The constants are not in order"},
    {ClassWithConstants, Opcode::LoadConstant, OneB * 2, "The constants are not in order"},
    {"local class A end local class B end", Opcode::NewClass, 2, "The constants are not in order", 1},
    {"return { a = 'x', b = f() }, 'c', 'd', 'd', 'c'", Opcode::LoadConstant, OneB, "The constants are not in order"},
};

void TestWrongOrder(const Change &Case)
{
    const Tools::ClassFlags WithClasses;
    const std::string Bytecode = CompileLuau(Case.Source, 2, 0);
    CheckFails([&]() { ReadBytecode(ChangeInstruction(Bytecode, Case.Op, Add(Case.Difference), Case.Word), {}); },
               Case.Message);
}

// Damage in every place

void TestEveryPlace(int Optimization, int Debug, bool IsEncoded)
{
    std::string Bytecode = CompileLuau(Script, Optimization, Debug);
    if (IsEncoded)
        Bytecode = EncodeForRoblox(Bytecode);
    Check(IsAccepted(Bytecode), "The undamaged script is refused");

    for (std::size_t Size = 0; Size < Bytecode.size(); ++Size)
        Check(!IsAccepted(Bytecode.substr(0, Size)), "Accepts only " + std::to_string(Size) + " bytes");
    for (std::size_t Extra : {1, 2, 23, 25, 100})
        Check(!IsAccepted(Bytecode + std::string(Extra, '\0')), "Accepts extra bytes");

    std::size_t AcceptedCount = 0;
    for (std::size_t Bit = 0; Bit < Bytecode.size() * 8; ++Bit)
    {
        std::string Damaged = Bytecode;
        Damaged[Bit / 8] = char(Damaged[Bit / 8] ^ (1 << (Bit % 8)));
        AcceptedCount += IsAccepted(Damaged);
    }
    const double Percent = 100.0 * double(AcceptedCount) / double(Bytecode.size() * 8);
    Check(Percent < 40, "Accepts " + std::to_string(Percent) + "% of all flipped bits");
}

// Unusual sizes

void TestLongJumps()
{
    std::string Source = "local a = ...\nwhile a do\nif a then\n";
    for (unsigned Index = 0; Index < 9000; ++Index)
        Source += "a = f(a, g)\n";
    Source += "else\nbreak\nend\nend\nreturn a";
    Check(IsAccepted(CompileLuau(Source)), "A script with long jumps is refused");
}

void TestManyJumps()
{
    constexpr int JumpCount = 30000;
    Luau::BytecodeBuilder Builder;
    const unsigned Main = Builder.beginFunction(0, true);
    Builder.emitABC(LOP_PREPVARARGS, 0, 0, 0);
    Builder.emitAD(LOP_JUMP, 0, JumpCount);
    Builder.emitABC(LOP_RETURN, 0, 1, 0);
    for (int Index = 0; Index < JumpCount; ++Index)
        Builder.emitAD(LOP_JUMPBACK, 0, -2);
    Builder.emitABC(LOP_RETURN, 0, 1, 0);
    Builder.setDebugFunctionLineDefined(1);
    Builder.endFunction(0, 0);
    Builder.setMainFunction(Main);
    Builder.finalize();
    Check(IsAccepted(Builder.getBytecode()), "Many jumps are refused");
}
}

void TestDamagedBytecode()
{
    for (const Change &Case : Changes)
        RunTest("Changed " + OpcodeName(Case.Op) + " in " + Case.Source, [&]() { TestChange(Case); });
    RunTest("Option strict-checks", TestOption);
    RunTest("Marked captures", TestCaptures);
    for (int Optimization : {0, 1, 2})
        for (std::uint32_t Noise : {~0u, 0x5a5a5a5au})
            RunTest("Ignored bits", [&]() { TestIgnoredBits(Optimization, Noise); });
    RunTest("Line groups", TestLineGroups);
    RunTest("Inlined closures", TestInlinedClosures);
    if (Tools::ClassFlags::AreAvailable())
    {
        for (const std::string &Source : ValidOrders)
            RunTest("Order of constants in " + Source, [&]() { TestValidOrder(Source); });
        for (const Change &Case : WrongOrders)
            RunTest("Wrong order of constants in " + Case.Source, [&]() { TestWrongOrder(Case); });
    }
    RunTest("Many templates", TestManyTemplates);
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 2})
            for (bool IsEncoded : {false, true})
                RunTest("Damage in every place", [&]() { TestEveryPlace(Optimization, Debug, IsEncoded); });
    RunTest("Long jumps", TestLongJumps);
    RunTest("Many jumps", TestManyJumps);
}
}
