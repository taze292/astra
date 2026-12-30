#include "ClosureSites.hpp"

#include "Operation.hpp"
#include "RegisterUse.hpp"

namespace Astra
{
ClosureSites::ClosureSites(const Chunk &Parsed, FlowOf Flow)
    : Parsed(Parsed), Flow(std::move(Flow)), Sites(Parsed.Prototypes.size())
{
    for (unsigned Creator = 0; Creator < Parsed.Prototypes.size(); ++Creator)
    {
        const auto &Proto = Parsed.Prototypes[Creator];
        for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
        {
            if (!CreatesFunction(Proto.Instructions[Node].Op))
                continue;
            auto &Site = Sites[CreatedPrototype(Proto.Instructions[Node], Proto)];
            Site = {Creator, Node, Site.Count + 1};
        }
    }
}

std::vector<unsigned> ClosureSites::AncestorsOf(unsigned Prototype) const
{
    std::vector<unsigned> Ancestors{Prototype};
    while (Prototype != Parsed.MainPrototype && Sites[Prototype].Count == 1 &&
           Ancestors.size() <= Parsed.Prototypes.size())
    {
        Prototype = Sites[Prototype].Creator;
        Ancestors.push_back(Prototype);
    }
    return Ancestors;
}

bool ClosureSites::IsVisible(unsigned Helper, unsigned Creator, unsigned Node) const
{
    const unsigned Start = Sites[Helper].Node;
    const unsigned Register = Parsed.Prototypes[Creator].Instructions[Start].A;
    return KeepsVariable({Creator, true, Register, false}, Start, Node);
}

bool ClosureSites::KeepsVariable(const Variable &Captured, unsigned Start, unsigned Node) const
{
    if (!Captured.IsRegister)
        return true;
    auto [Found, IsNew] = ChangedNodes.try_emplace({Captured.Prototype, Start, Captured.Index, Captured.CanChange});
    if (IsNew)
        Found->second = FindChangedNodes(Captured, Start);
    return Start != Node && !Found->second[Node] && Flow(Captured.Prototype).Dominates(Start, Node);
}

std::vector<bool> ClosureSites::FindChangedNodes(const Variable &Captured, unsigned Start) const
{
    const auto &Proto = Parsed.Prototypes[Captured.Prototype];
    const auto &Edges = Flow(Captured.Prototype);
    std::vector<bool> IsChanged(Edges.Successors.size(), false);
    std::vector<unsigned> Pending;
    auto AddNext = [&](unsigned Node)
    {
        for (unsigned Next : Edges.Successors[Node])
        {
            if (Next == Start || IsChanged[Next])
                continue;
            IsChanged[Next] = true;
            Pending.push_back(Next);
        }
    };
    for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
    {
        const auto &Instr = Proto.Instructions[Node];
        const bool Changes = Captured.CanChange ? Instr.Op == Opcode::CloseUpvalues && Instr.A <= Captured.Index
                                                : Overwrites(Instr, Proto, Captured.Index);
        if (Changes && Node != Start && Edges.IsReachable(Node))
            AddNext(Node);
    }
    while (!Pending.empty())
    {
        const unsigned Node = Pending.back();
        Pending.pop_back();
        AddNext(Node);
    }
    return IsChanged;
}

// Where a captured variable comes from

Variable ClosureSites::OriginOf(unsigned Prototype, unsigned Upvalue, unsigned Creator) const
{
    Variable Origin{Prototype, false, Upvalue, true};
    while (Origin.Prototype != Creator && !Origin.IsRegister)
    {
        const auto &Site = Sites[Origin.Prototype];
        const auto &Captured = Parsed.Prototypes[Site.Creator].Instructions[Site.Node].Captures[Origin.Index];
        Origin = {Site.Creator, Captured.Kind != CaptureKind::Upvalue, Captured.Index,
                  Captured.Kind != CaptureKind::Value};
    }
    return Origin;
}

std::vector<UpvalueSource> ClosureSites::FindUpvalues(unsigned Helper, unsigned Caller, unsigned Node) const
{
    using Place = UpvalueSource::Place;
    const auto &Site = Sites[Helper];
    const auto Ancestors = AncestorsOf(Caller);
    unsigned Reached = Node;
    for (unsigned Ancestor : Ancestors)
    {
        if (Ancestor == Site.Creator)
            break;
        Reached = Sites[Ancestor].Node;
    }

    std::vector<UpvalueSource> Sources;
    for (const auto &Captured : Parsed.Prototypes[Site.Creator].Instructions[Site.Node].Captures)
    {
        const Variable Wanted{Site.Creator, Captured.Kind != CaptureKind::Upvalue, Captured.Index,
                              Captured.Kind != CaptureKind::Value};
        UpvalueSource Source;
        Source.CanChange = Wanted.CanChange;
        if (KeepsVariable(Wanted, Site.Node, Reached))
        {
            if (Caller == Site.Creator)
            {
                Source.Where = Wanted.IsRegister ? Place::Register : Place::Upvalue;
                Source.Index = Wanted.Index;
            }
            for (unsigned Upvalue = 0; Caller != Site.Creator && Upvalue < Parsed.Prototypes[Caller].UpvalueCount;
                 ++Upvalue)
            {
                const auto Origin = OriginOf(Caller, Upvalue, Site.Creator);
                if (Origin.Prototype != Wanted.Prototype || Origin.IsRegister != Wanted.IsRegister ||
                    Origin.Index != Wanted.Index || Origin.CanChange != Wanted.CanChange)
                    continue;
                Source.Where = Place::Upvalue;
                Source.Index = Upvalue;
                break;
            }
        }
        Sources.push_back(Source);
    }
    return Sources;
}

bool CreatesFunction(Opcode Op)
{
    return Op == Opcode::NewClosure || Op == Opcode::DuplicateClosure;
}

RegisterSet SharedRegisters(const Prototype &Proto)
{
    RegisterSet Shared;
    for (const auto &Instr : Proto.Instructions)
        for (const auto &Captured : Instr.Captures)
            if (Captured.Kind == CaptureKind::Reference)
                Shared.set(Captured.Index);
    return Shared;
}

bool Overwrites(const Instruction &Instr, const Prototype &Proto, unsigned Register)
{
    if (Instr.Op == Opcode::Call || Instr.Op == Opcode::CallFeedback)
        return Register >= Instr.A;
    const auto Written = WrittenRegisters(Instr, Proto);
    return !Written.empty() && Register >= Written.front() && Register <= Written.back();
}
}
