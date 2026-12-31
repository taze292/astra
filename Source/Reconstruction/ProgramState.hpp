#pragma once

#include "AnalysisBudget.hpp"
#include "BlockList.hpp"
#include "Bytecode.hpp"
#include "ClassMembers.hpp"
#include "ExportGraph.hpp"
#include "NameEvidence.hpp"

#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Astra
{
inline constexpr unsigned None = std::numeric_limits<unsigned>::max();

struct SymbolTraits
{
    bool MustKeep = false;
    bool IsParameter = false;
    bool IsBoxed = false;
    bool KeepSpelling = false;
    bool IsDebugName = false;
};

struct Symbol : SymbolTraits
{
    bool IsShared = false;
    bool IsCaptured = false;
    bool IsSelf = false;
    bool IsUnused = false;
    bool IsClass = false;
    unsigned Table = None;
    unsigned Owner = 0;

    std::string Name;
    std::string OriginalName;
    std::string_view TypeName;
};

struct ClassInfo
{
    std::string Name;
    unsigned Outer = None;
    PrivateNames Private;
};

bool HasNoName(const Symbol &Variable);

class ProgramState
{
public:
    const Chunk &Bytecode;
    const Options &Settings;
    AnalysisBudget Budget;
    Result Output;

    BlockList<Symbol> Symbols;
    std::vector<ClassInfo> Classes;
    std::set<std::string> GlobalNames;
    std::set<std::string> MethodNames;
    std::map<unsigned, std::set<unsigned>> ParentFunctions;
    std::map<unsigned, std::set<unsigned>> CapturedSymbols;
    std::map<unsigned, std::string> Locators;

    ExportGraph Exports;
    NameEvidence Evidence;
    unsigned MainExportFrame = None;

    ProgramState(const Chunk &Bytecode, const Options &Settings);

    unsigned AddSymbol(std::string Name, unsigned Owner, const SymbolTraits &Traits = {});
    void SetName(unsigned SymbolId, std::string Name, bool KeepSpelling = false);
    void CopyName(unsigned TargetId, unsigned SourceId);

    bool UseSelf(unsigned SymbolId, const std::string &FunctionText);

    std::size_t LengthWithNames(const std::string &Text) const;

    bool ShouldFindExports() const;

    void SpendOutput(std::size_t Characters);

private:
    std::size_t GeneratedCharacters = 0;
    unsigned NumberedValues = 0;
};
}
