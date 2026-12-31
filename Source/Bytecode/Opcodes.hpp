#pragma once

#include <cstdint>
#include <string>

namespace Astra
{
// Opcodes

enum class Opcode : std::uint8_t
{
    Nop = 0,
    Break = 1,
    LoadNil = 2,
    LoadBoolean = 3,
    LoadNumber = 4,
    LoadConstant = 5,
    Move = 6,
    GetGlobal = 7,
    SetGlobal = 8,
    GetUpvalue = 9,
    SetUpvalue = 10,
    CloseUpvalues = 11,
    GetImport = 12,
    GetTable = 13,
    SetTable = 14,
    GetTableString = 15,
    SetTableString = 16,
    GetTableNumber = 17,
    SetTableNumber = 18,
    NewClosure = 19,
    NameCall = 20,
    Call = 21,
    Return = 22,
    Jump = 23,
    JumpBack = 24,
    JumpIf = 25,
    JumpIfNot = 26,
    JumpIfEqual = 27,
    JumpIfLessEqual = 28,
    JumpIfLess = 29,
    JumpIfNotEqual = 30,
    JumpIfNotLessEqual = 31,
    JumpIfNotLess = 32,
    Add = 33,
    Subtract = 34,
    Multiply = 35,
    Divide = 36,
    Modulo = 37,
    Power = 38,
    AddConstant = 39,
    SubtractConstant = 40,
    MultiplyConstant = 41,
    DivideConstant = 42,
    ModuloConstant = 43,
    PowerConstant = 44,
    And = 45,
    Or = 46,
    AndConstant = 47,
    OrConstant = 48,
    Concat = 49,
    Not = 50,
    Negate = 51,
    Length = 52,
    NewTable = 53,
    DuplicateTable = 54,
    SetList = 55,
    NumericForPrepare = 56,
    NumericForLoop = 57,
    GenericForLoop = 58,
    GenericForPrepareInext = 59,
    FastCall3 = 60,
    GenericForPrepareNext = 61,
    NativeCall = 62,
    GetVarargs = 63,
    DuplicateClosure = 64,
    PrepareVarargs = 65,
    LoadConstantExtended = 66,
    JumpExtended = 67,
    FastCall = 68,
    Coverage = 69,
    Capture = 70,
    ConstantSubtract = 71,
    ConstantDivide = 72,
    FastCall1 = 73,
    FastCall2 = 74,
    FastCall2Constant = 75,
    GenericForPrepare = 76,
    JumpCompareNil = 77,
    JumpCompareBoolean = 78,
    JumpCompareNumber = 79,
    JumpCompareString = 80,
    FloorDivide = 81,
    FloorDivideConstant = 82,
    GetUserdataString = 83,
    SetUserdataString = 84,
    NameCallUserdata = 85,
    NewClassMember = 86,
    CallFeedback = 87,
    ComparePrototype = 88,
    FastProtectedCall = 89,
    NewClass = 90,
    Construct = 91,
    FinishConstruct = 92,
    GetPrivateField = 93,
    SetPrivateField = 94,
};

inline constexpr unsigned OpcodeCount = 95;

namespace LegacyOpcode
{
inline constexpr unsigned GenericForLoopInext = 60;
inline constexpr unsigned GenericForLoopNext = 62;
inline constexpr unsigned JumpIfEqualConstant = 71;
inline constexpr unsigned JumpIfNotEqualConstant = 72;

inline constexpr unsigned NewClass = 89;
}

std::string OpcodeName(Opcode Op);

unsigned InstructionWords(Opcode Op);

// The bits that Luau reads. Roblox can leave anything in the others.
std::uint32_t UsedOperandBits(Opcode Op);
std::uint32_t UsedAuxBits(Opcode Op);
std::uint32_t UsedImportBits(std::uint32_t Path);

unsigned FirstVersion(Opcode Op);

bool WritesRegisterA(Opcode Op);

bool HasJumpOffset(Opcode Op);

bool IsFastCall(Opcode Op);

bool IsJump(Opcode Op);
bool IsConditionalJump(Opcode Op);
bool IsCall(Opcode Op);
bool IsGenericForPrepare(Opcode Op);
bool IsLoopInstruction(Opcode Op);
bool FallsThrough(Opcode Op);

// Constants and captures

enum class ConstantKind : std::uint8_t
{
    Nil = 0,
    Boolean = 1,
    Number = 2,
    String = 3,
    Import = 4,
    Table = 5,
    Closure = 6,
    Vector = 7,
    TableWithConstants = 8,
    Integer = 9,
    ClassShape = 10,
    DoubleVector = 11,
};

inline constexpr unsigned ConstantKindCount = 12;

enum class CaptureKind : unsigned
{
    Value = 0,
    Reference = 1,
    Upvalue = 2,
};

enum class FeedbackKind : unsigned
{
    CallTarget = 0,
    Construct = 1,
};

// Flags of a function

namespace PrototypeFlag
{
inline constexpr unsigned NativeModule = 1 << 0;
inline constexpr unsigned NativeCold = 1 << 1;
inline constexpr unsigned NativeFunction = 1 << 2;
inline constexpr unsigned Inlinable = 1 << 3;
inline constexpr unsigned UsesExport = 1 << 4;

inline constexpr unsigned All = (1 << 5) - 1;
}

// Built-in functions

enum class Builtin : unsigned
{
    None = 0,
    Assert = 1,
    MathAbs = 2,
    MathFrexp = 14,
    MathModf = 20,
    StringByte = 41,
    TableInsert = 52,
    TableUnpack = 53,
    SelectVararg = 57,
    BitExtractConstant = 59,
    BufferWriteU8 = 67,
    BufferWriteU16 = 70,
    BufferWriteU32 = 73,
    BufferWriteF32 = 75,
    BufferWriteF64 = 77,

    StableCount = 94,
};
}
