#include "Bytecode.hpp"

#include <algorithm>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

using namespace Astra;

namespace
{
using NameList = std::optional<std::vector<std::string>>;

struct Layout
{
    const char *Id;
    const char *FirstRelease;
    const char *LastRelease;
    unsigned HighestVersion;
    NameList Opcodes;
    NameList Constants;
    NameList TwoWordOpcodes;
    NameList JumpOpcodes;
    NameList FastCallOpcodes;
};

const Layout Layouts[] = {
#include "Cases/Data/LuauLayouts.inc"
};

const char *const ConstantNames[] = {
    "NIL",     "BOOLEAN",     "NUMBER",  "STRING", "IMPORT", "TABLE", "CLOSURE", "VECTOR", "TABLE_WITH_CONSTANTS",
    "INTEGER", "CLASS_SHAPE", "VECTORD",
};
static_assert(std::size(ConstantNames) == ConstantKindCount);

unsigned Failures = 0;

void Fail(const Layout &Release, const std::string &Message)
{
    ++Failures;
    std::cerr << "FAILED: Luau " << Release.FirstRelease << " to " << Release.LastRelease << ": " << Message << '\n';
}

bool Contains(const NameList &List, const std::string &Name)
{
    return std::find(List->begin(), List->end(), Name) != List->end();
}

bool IsTranslated(const Layout &Release, unsigned Number, const std::string &Name)
{
    if (Number == LegacyOpcode::NewClass && Name == "LOP_NEWCLASS")
        return Release.FirstRelease == std::string("0.732");
    if (Release.HighestVersion > 3)
        return false;
    return (Number == LegacyOpcode::GenericForLoopInext && Name == "LOP_FORGLOOP_INEXT") ||
           (Number == LegacyOpcode::GenericForLoopNext && Name == "LOP_FORGLOOP_NEXT") ||
           (Number == LegacyOpcode::JumpIfEqualConstant && Name == "LOP_JUMPIFEQK") ||
           (Number == LegacyOpcode::JumpIfNotEqualConstant && Name == "LOP_JUMPIFNOTEQK");
}

void CheckOpcode(const Layout &Release, unsigned Number, const std::string &Name)
{
    if (Name.starts_with("LOP_DEP_") || IsTranslated(Release, Number, Name))
        return;

    const Opcode Op = Opcode(Number);
    if ("LOP_" + OpcodeName(Op) != Name)
        Fail(Release, "opcode " + std::to_string(Number) + " is " + Name + ", but Astra has " + OpcodeName(Op));
    else if (Release.TwoWordOpcodes && (InstructionWords(Op) == 2) != Contains(Release.TwoWordOpcodes, Name))
        Fail(Release, Name + " has a different length");
    else if (Release.JumpOpcodes && HasJumpOffset(Op) != Contains(Release.JumpOpcodes, Name))
        Fail(Release, Name + " is a jump in only one of the two");
    else if (Release.FastCallOpcodes && IsFastCall(Op) != Contains(Release.FastCallOpcodes, Name))
        Fail(Release, Name + " is a fast call in only one of the two");
}

void CheckConstant(const Layout &Release, unsigned Number, std::string Name)
{
    if (Name == "LBC_CONSTANT_INTEGER_DEPRECATED")
        Name = "LBC_CONSTANT_INTEGER";
    if (Number >= ConstantKindCount || Name != std::string("LBC_CONSTANT_") + ConstantNames[Number])
        Fail(Release, "constant kind " + std::to_string(Number) + " is " + Name);
}
}

int main()
{
    for (const auto &Release : Layouts)
    {
        if (!Release.Opcodes || Release.Opcodes->size() > OpcodeCount)
        {
            Fail(Release, "there are no opcodes, or more than Astra knows");
            continue;
        }
        for (unsigned Number = 0; Number < Release.Opcodes->size(); ++Number)
            CheckOpcode(Release, Number, (*Release.Opcodes)[Number]);
        if (Release.Constants)
            for (unsigned Number = 0; Number < Release.Constants->size(); ++Number)
                CheckConstant(Release, Number, (*Release.Constants)[Number]);
    }
    std::cout << std::size(Layouts) << " Luau versions checked, " << Failures << " differences\n";
    return Failures == 0 ? 0 : 1;
}
