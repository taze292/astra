#include "CodeChecks.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace Astra
{
namespace
{
// A table that is being filled with lists of values

struct OpenTable
{
    const Instruction *Creation = nullptr;
    unsigned NextIndex = 1;
};

class TableChecker
{
public:
    TableChecker(const Chunk &Parsed, const Prototype &Proto) : Parsed(Parsed), Proto(Proto) {}

    void Check()
    {
        CountFields();
        for (const Instruction &Instr : Proto.Instructions)
        {
            if (Instr.Op == Opcode::SetList)
            {
                AddList(Instr);
                continue;
            }
            const bool HasOpenResults = (IsCall(Instr.Op) && !Instr.C) || (Instr.Op == Opcode::GetVarargs && !Instr.B);
            if (!HasOpenResults)
                for (unsigned Register : WrittenRegisters(Instr, Proto))
                    Finish(Tables[Register]);
            if (Instr.Op == Opcode::NewTable)
                Tables[Instr.A].Creation = &Instr;
        }
        for (OpenTable &Table : Tables)
            Finish(Table);
    }

private:
    static constexpr unsigned LargestList = 16;

    const Chunk &Parsed;
    const Prototype &Proto;
    std::array<OpenTable, 256> Tables;
    unsigned FieldCount = 0;
    unsigned NumberFieldCount = 0;

    [[noreturn]] static void Fail(const Instruction &Instr, const char *Message)
    {
        throw Error(OpcodeName(Instr.Op) + " at PC " + std::to_string(Instr.Pc) + ": " + Message);
    }

    static bool SetsField(const Instruction &Instr)
    {
        return Instr.Op == Opcode::SetTableNumber || Instr.Op == Opcode::SetTable || Instr.Op == Opcode::SetTableString ||
               Instr.Op == Opcode::SetUserdataString;
    }

    void CountFields()
    {
        for (const Instruction &Instr : Proto.Instructions)
        {
            const bool IsNumber = Instr.Op == Opcode::SetTableNumber || Instr.Op == Opcode::SetTable;
            NumberFieldCount += IsNumber;
            FieldCount += SetsField(Instr);
        }
    }

    // Inner functions can also fill a table of this function

    unsigned CountInnerFields() const
    {
        std::vector<bool> IsSeen(Parsed.Prototypes.size());
        std::vector<const Prototype *> Pending{&Proto};
        unsigned Count = 0;
        while (!Pending.empty())
        {
            const Prototype &Current = *Pending.back();
            Pending.pop_back();
            Count += unsigned(std::ranges::count_if(Current.Instructions, SetsField));
            for (unsigned Child : Current.Children)
                if (!IsSeen[Child])
                {
                    IsSeen[Child] = true;
                    Pending.push_back(&Parsed.Prototypes[Child]);
                }
        }
        return Count;
    }

    void AddList(const Instruction &List)
    {
        OpenTable &Table = Tables[List.A];
        if (!Table.Creation)
            Fail(List, "the table is not created");
        if (List.Aux != Table.NextIndex || List.C > LargestList + 1)
            Fail(List, "wrong position in the table");
        if (List.C)
        {
            Table.NextIndex += List.C - 1;
            return;
        }

        const unsigned KnownCount = Table.NextIndex - 1;
        const unsigned Size = Table.Creation->Aux;
        if (Size < KnownCount || Size > KnownCount + LargestList)
            Fail(*Table.Creation, "wrong list size");
        Table = {};
    }

    void Finish(OpenTable &Table) const
    {
        if (!Table.Creation)
            return;
        const Instruction &Creation = *Table.Creation;
        const unsigned Count = Table.NextIndex - 1;
        if (Count ? Creation.Aux != Count : Creation.Aux > NumberFieldCount + LargestList)
            Fail(Creation, "wrong list size");

        constexpr unsigned SmallTable = 4;
        const std::uint64_t FieldSize = Creation.B ? std::uint64_t(1) << (Creation.B - 1) : 0;
        if (FieldSize > std::uint64_t(FieldCount) * 2 + SmallTable &&
            FieldSize > std::uint64_t(CountInnerFields()) * 2 + SmallTable)
            Fail(Creation, "wrong number of fields");
        Table = {};
    }
};
}

void CheckTables(const Chunk &Parsed, const Prototype &Proto)
{
    TableChecker(Parsed, Proto).Check();
}
}
