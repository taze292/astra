#include "NameHints.hpp"

#include "Identifiers.hpp"
#include "KnownNames.hpp"
#include "Placeholders.hpp"
#include "RegisterUse.hpp"
#include "Words.hpp"

#include <algorithm>
#include <map>

namespace Astra
{
namespace
{
constexpr std::size_t MaxNameLength = 40;

bool IsLowercase(char Character)
{
    return Character >= 'a' && Character <= 'z';
}

bool ReturnsSomething(const std::string &Name)
{
    return !Name.ends_with("Signal") && !Name.ends_with("Event") && Name != "GetService";
}

bool IsQuestion(const std::string &Name)
{
    for (const std::string Start : {"Is", "Has", "Can", "Should", "Was", "Are", "Does"})
        if (Name.starts_with(Start) && Name.size() > Start.size() && !IsLowercase(Name[Start.size()]))
            return true;
    for (const char *Start : {"is_", "has_", "can_", "should_", "was_", "are_", "does_"})
        if (Name.starts_with(Start))
            return true;
    return false;
}

std::string NameForType(const std::string &Type)
{
    static const std::map<std::string, std::string> Names = {
        {"Vector3", "Vector"},       {"Vector2", "Vector"},       {"Color3", "Color"},
        {"UDim2", "Dimensions"},     {"UDim", "Dimension"},       {"TweenInfo", "Info"},
        {"RaycastParams", "Params"}, {"OverlapParams", "Params"}, {"Random", "Generator"},
    };
    auto Found = Names.find(Type);
    return Found == Names.end() ? Type : Found->second;
}

std::string LastPart(const std::string &Path)
{
    const std::size_t Dot = Path.rfind('.');
    const std::string Last = Dot == std::string::npos ? Path : Path.substr(Dot + 1);
    return Last == "Parent" ? "ParentModule" : Last;
}

bool LooksLikeName(const std::string &Text)
{
    if (Text.empty() || Text.size() > MaxNameLength || !IsLetterOrDigit(Text[0]) || IsDigit(Text[0]))
        return false;
    return std::all_of(Text.begin(), Text.end(),
                       [](char Character) { return IsNameCharacter(Character) || Character == ' '; });
}
}

// Remembering names

std::string NameHints::Get(unsigned SymbolId) const
{
    auto Found = Hints.find(SymbolId);
    return Found == Hints.end() ? std::string() : Found->second;
}

void NameHints::Set(unsigned SymbolId, std::string Hint)
{
    Hints[SymbolId] = std::move(Hint);
}

void NameHints::SetLastArgument(std::string Hint)
{
    LastArgumentHint = std::move(Hint);
}

// Names from instructions

void NameHints::NameResult(const Instruction &Instr, const std::string &Name, bool MustKeep, bool IsAllowed)
{
    unsigned SymbolId = Function.WrittenSymbol(Instr.A, Instr.Pc);
    Set(SymbolId, Name);
    if (IsGuard(Instr))
        return;
    if (IsAllowed && !Name.empty())
        Function.Program.Evidence.Suggest(SymbolId, Name,
                                          Name == "Clone"      ? NameSource::Returned
                                          : IsNameOfType(Name) ? NameSource::TypeOfValue
                                                               : NameSource::Definition);
    const auto &Variable = Function.Program.Symbols[SymbolId];
    const bool HasOtherName = !MustKeep && !HasNoName(Variable) && Variable.OriginalName != Name;
    if (!IsAllowed || Name.empty() || Variable.MustKeep || HasOtherName)
        return;
    Function.Program.SetName(SymbolId, Name);
    Function.Program.Symbols[SymbolId].MustKeep = MustKeep;
}

bool NameHints::IsGuard(const Instruction &Instr) const
{
    const auto &Code = Function.Proto.Instructions;
    const unsigned Node = Function.NodeAt(Instr.Pc);
    if (Node + 1 >= Code.size() || Code[Node + 1].Op != Opcode::JumpIfNot || Code[Node + 1].A != Instr.A)
        return false;
    const int Target = Code[Node + 1].JumpTarget();
    if (Target <= int(Code[Node + 1].Pc))
        return false;
    const unsigned Join = Function.NodeAt(unsigned(Target));
    if (Join <= Node + 2)
        return false;
    const auto &Last = Code[Join - 1];
    const bool IsPlain = Last.Op == Opcode::LoadNil || Last.Op == Opcode::LoadBoolean;
    const auto Written = WrittenRegisters(Last, Function.Proto);
    return !IsPlain && std::ranges::find(Written, unsigned(Instr.A)) != Written.end() &&
           Function.WrittenSymbol(Instr.A, Last.Pc) == Function.WrittenSymbol(Instr.A, Instr.Pc);
}

void NameHints::NameUpvalue(const Instruction &Instr)
{
    const auto SymbolId = AsSymbol(Function.Upvalues.at(Instr.B).Value);
    if (!SymbolId)
        return;
    const auto &Variable = Function.Program.Symbols[*SymbolId];
    if (!HasNoName(Variable) && !Variable.IsParameter)
        Set(Function.WrittenSymbol(Instr.A, Instr.Pc), Variable.OriginalName);
}

void NameHints::NameOperation(const Instruction &Instr)
{
    const unsigned Target = Function.WrittenSymbol(Instr.A, Instr.Pc);
    if (Instr.Op == Opcode::Subtract)
        Differences.insert(Target);
    const bool IsScaled = Instr.Op == Opcode::Multiply || Instr.Op == Opcode::MultiplyConstant;
    if (IsScaled && Get(Function.ReadSymbol(Instr.B, Instr.Pc)) == "Direction" && Function.Settings.InferMemberNames)
        Function.Program.Evidence.Suggest(Target, "Direction", NameSource::Definition);
}

void NameHints::NameMember(const Instruction &Instr, const std::string &FieldName)
{
    std::string Name = FieldName;
    const bool IsOfDifference = Differences.contains(Function.ReadSymbol(Instr.B, Instr.Pc));
    if (IsOfDifference && FieldName == "Magnitude")
        Name = "Distance";
    if (IsOfDifference && FieldName == "Unit")
        Name = "Direction";
    if (FieldName == "new")
        Name = Get(Function.ReadSymbol(Instr.B, Instr.Pc)) + ".new";
    NameResult(Instr, Name, false, Function.Settings.InferMemberNames);
}

std::string NameHints::NameCallResult(const Instruction &Call, const std::string &MethodName)
{
    std::string Name = FindWellKnownName(Call, MethodName);
    if (Name.empty() && Function.Settings.InferCallNames)
        Name = FindGetterName(Call, MethodName);

    if (!Name.empty())
    {
        std::string Callee = Get(Function.ReadSymbol(Call.A, Call.Pc));
        bool IsImport = MethodName == "GetService" || (MethodName.empty() && Callee == "require");
        NameResult(Call, Name, IsImport && Call.C == 2, Function.Settings.InferCallNames);
    }
    if (Function.Settings.InferCallNames && MethodName.empty())
        NameNewObject(Call);
    if (Name == "Success" && Call.C == 3)
        NameSecondResult(Call);
    return Name;
}

void NameHints::NameNewObject(const Instruction &Call)
{
    bool IsConstructor =
        Function.Depth > 0 && Call.B == 3 && Call.C == 2 && Get(Function.ReadSymbol(Call.A, Call.Pc)) == "setmetatable";
    if (!IsConstructor)
        return;
    unsigned SymbolId = Function.WrittenSymbol(Call.A, Call.Pc);
    const auto &Object = Function.Program.Symbols[SymbolId];
    if (Object.MustKeep || Object.IsDebugName)
        return;
    Function.Program.SetName(SymbolId, "self", true);
    Set(SymbolId, "self");
}

void NameHints::NameSecondResult(const Instruction &Call)
{
    Instruction Second = Call;
    ++Second.A;
    NameResult(Second, "Result", false, Function.Settings.InferCallNames);
}

// Names from functions of Roblox

std::string NameHints::FindWellKnownName(const Instruction &Call, const std::string &MethodName) const
{
    auto Argument = [&](unsigned Position)
    {
        return Get(Function.ReadSymbol(Call.A + Position, Call.Pc));
    };

    if (!MethodName.empty())
    {
        bool TakesName = MethodName == "GetService" || MethodName == "WaitForChild" || MethodName == "FindFirstChild";
        if (TakesName && Call.B > 2)
            return Argument(2);
        if (MethodName == "Connect" || MethodName == "Once")
            return "Connection";
        if (MethodName == "Raycast" || MethodName == "Blockcast" || MethodName == "Spherecast")
            return "RaycastResult";
        if (MethodName == "Create" && Argument(0) == "TweenService")
            return "Tween";
        if (MethodName == "JSONDecode")
            return "Decoded";
        if (MethodName == "JSONEncode")
            return "Encoded";
        if (MethodName == "GenerateGUID")
            return "Guid";
        if (MethodName == "LoadAnimation")
            return "AnimationTrack";
        if (MethodName == "Clone")
            return Argument(0).empty() || Argument(0).ends_with("Parent") ? "Clone" : LastPart(Argument(0));
        if (MethodName == "GetChildren" && !SingularName(LastPart(Argument(0))).empty())
            return LastPart(Argument(0));
        if (MethodName == "RequestAsync" || MethodName == "InvokeServer" || MethodName == "InvokeClient")
            return "Response";
        return {};
    }

    std::string Callee = Argument(0);
    if (Callee == "require")
    {
        if (Call.B == 0)
            return LastPart(LastArgumentHint);
        return Call.B > 1 ? LastPart(Argument(1)) : std::string();
    }
    if (Callee == "Instance.new" && Call.B > 1 && !Argument(1).empty())
        return Argument(1);
    if (Callee == "pcall" || Callee == "xpcall")
        return "Success";
    if (IsClock(Callee))
        return "Now";
    if (Callee == "type" || Callee == "typeof")
        return "Type";
    if (Callee == "table.find")
        return "Index";
    if (Callee == "getmetatable")
        return "Metatable";
    if (Callee.starts_with("Color3."))
        return "Color";
    if (Callee.ends_with(".new"))
        return NameForType(Callee.substr(0, Callee.size() - 4));
    return {};
}

std::string NameHints::FindGetterName(const Instruction &Call, const std::string &MethodName) const
{
    bool IsMethod = !MethodName.empty();
    bool HasOneArgument = Call.B == (IsMethod ? 3u : 2u);
    if (Call.C != 2)
        return {};

    std::string Callee = IsMethod ? MethodName : Get(Function.ReadSymbol(Call.A, Call.Pc));
    if (auto Dot = Callee.rfind('.'); Dot != std::string::npos)
        Callee.erase(0, Dot + 1);
    std::string Text = HasOneArgument ? FindStringArgument(Call, Call.A + (IsMethod ? 2 : 1)) : std::string();
    if (Callee == "IsA")
        return LooksLikeName(Text) ? "Is" + Text : std::string();
    if (IsQuestion(Callee))
        return Callee;
    if (!ReturnsSomething(Callee))
        return {};
    const bool IsLookup = Callee.starts_with("Get") || Callee.starts_with("get") || Callee.starts_with("Find") ||
                          Callee.starts_with("find");
    return IsLookup && LooksLikeName(Text) ? Text : ProductName(Callee);
}

std::string NameHints::FindStringArgument(const Instruction &Call, unsigned Register) const
{
    for (unsigned Node = Function.NodeAt(Call.Pc); Node-- > 0;)
    {
        const auto &Load = Function.Proto.Instructions[Node];
        if (IsMethodLookup(Load) || IsFastCall(Load.Op))
            continue;
        if (Load.Op != Opcode::LoadConstant || Load.A != Register)
            return {};
        const auto &Value = Function.Proto.Constants[unsigned(Load.D)];
        return Value.Kind == ConstantKind::String ? Value.Text : std::string();
    }
    return {};
}
}
