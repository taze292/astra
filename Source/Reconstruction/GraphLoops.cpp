#include "GraphLoops.hpp"

#include <algorithm>
#include <map>
#include <tuple>

namespace Astra
{
GraphLoops::GraphLoops(const JumpGraph &Graph, AnalysisBudget &Budget)
    : Edges(Graph.FindEdges()), Sources(ReverseEdges(Edges)), Order(Edges.size(), None),
      Dominators(FindDominators(Edges, Sources, 0, Budget)), Children(Edges.size()), HeaderOf(Edges.size(), None),
      Graph(Graph), Budget(Budget), LoopOf(Edges.size(), None), ForwardSources(Edges.size()), IsMoved(Edges.size()),
      MovedAfter(Edges.size(), None), Enter(Edges.size()), Leave(Edges.size())
{
    unsigned Position = 0;
    for (unsigned Block : ReversePostorder(Edges, 0, Budget))
    {
        Order[Block] = Position++;
        if (Block != 0)
            Children[unsigned(Dominators[Block])].push_back(Block);
    }
    for (unsigned Block = 0; Block < Edges.size(); ++Block)
        for (unsigned Next : Edges[Block])
            ForwardSources[Next] += !IsBackward(Block, Next);
    NumberDominated();
    FindLoops();
}

void GraphLoops::NumberDominated()
{
    unsigned Clock = 1;
    std::vector<std::pair<unsigned, std::size_t>> Stack{{0, 0}};
    while (!Stack.empty())
    {
        auto &[Block, NextChild] = Stack.back();
        if (NextChild < Children[Block].size())
        {
            const unsigned Child = Children[Block][NextChild++];
            Enter[Child] = Clock++;
            Stack.emplace_back(Child, 0);
            continue;
        }
        Leave[Block] = Clock;
        Stack.pop_back();
    }
}

// Finding the loops

void GraphLoops::FindLoops()
{
    std::vector<unsigned> Headers;
    for (unsigned Block = 0; Block < Edges.size(); ++Block)
    {
        if (Order[Block] == None)
            continue;
        const bool IsRepeated =
            std::ranges::any_of(Sources[Block], [&](unsigned Source) { return IsBackward(Source, Block); });
        if (IsRepeated || Graph.Blocks[Block].StartsLoopBody)
            Headers.push_back(Block);
    }
    std::ranges::sort(Headers, std::ranges::greater(), [&](unsigned Block) { return Order[Block]; });
    for (unsigned Header : Headers)
        AddLoop(Header);

    EdgeList InnerLoops(Loops.size());
    for (unsigned Block = 0; Block < Edges.size(); ++Block)
        if (LoopOf[Block] != None)
            Loops[LoopOf[Block]].Blocks.push_back(Block);
    for (unsigned Loop = 0; Loop < Loops.size(); ++Loop)
        if (Loops[Loop].Parent != None)
            InnerLoops[Loops[Loop].Parent].push_back(Loop);

    for (unsigned Block = 0; Block < Edges.size(); ++Block)
        if (Graph.Blocks[Block].End == BlockEnd::ForLoop && Order[Block] != None)
            Loops[HeaderOf[Graph.Blocks[Block].Target]].Next = Graph.Blocks[Block].Next;
    for (std::size_t Loop = Loops.size(); Loop-- > 0;)
        if (!Loops[Loop].IsForLoop)
            ChooseNext(unsigned(Loop), InnerLoops);
    PlaceCodeAfterLoops();
}

unsigned GraphLoops::OutermostLoop(unsigned Block) const
{
    unsigned Loop = LoopOf[Block];
    while (Loop != None && Loops[Loop].Parent != None)
        Loop = Loops[Loop].Parent;
    return Loop;
}

void GraphLoops::AddLoop(unsigned Header)
{
    const auto Id = unsigned(Loops.size());
    GraphLoop Added;
    Added.Header = Header;
    Added.IsForLoop = Graph.Blocks[Header].StartsLoopBody;
    Loops.push_back(std::move(Added));
    HeaderOf[Header] = Id;
    LoopOf[Header] = Id;

    std::vector<unsigned> Pending;
    if (Graph.Blocks[Header].End == BlockEnd::ForLoop)
        Pending.push_back(Graph.Blocks[Header].Target);
    for (unsigned Source : Sources[Header])
        if (IsBackward(Source, Header))
        {
            if (!IsDominatedBy(Header, Source))
                throw StructureError("a loop has more than one entry");
            Pending.push_back(Source);
        }
    while (!Pending.empty())
    {
        const unsigned Block = Pending.back();
        Pending.pop_back();
        Budget.Spend();
        const unsigned Known = OutermostLoop(Block);
        if (Known == Id)
            continue;
        unsigned First = Block;
        if (Known == None)
            LoopOf[Block] = Id;
        else
        {
            Loops[Known].Parent = Id;
            First = Loops[Known].Header;
        }
        Pending.insert(Pending.end(), Sources[First].begin(), Sources[First].end());
        if (Graph.Blocks[First].End == BlockEnd::ForLoop)
            Pending.push_back(Graph.Blocks[First].Target);
    }
}

bool GraphLoops::IsInLoop(unsigned Loop, unsigned Block) const
{
    unsigned Current = LoopOf[Block];
    while (Current != None && Current != Loop)
        Current = Loops[Current].Parent;
    return Current == Loop;
}

bool GraphLoops::IsDominatedBy(unsigned Header, unsigned Block) const
{
    return Enter[Header] <= Enter[Block] && Leave[Block] <= Leave[Header];
}

// The code after a loop

std::vector<unsigned> GraphLoops::FindMembers(unsigned Loop, const EdgeList &InnerLoops) const
{
    std::vector<unsigned> Members;
    std::vector<unsigned> Pending{Loop};
    while (!Pending.empty())
    {
        const unsigned Current = Pending.back();
        Pending.pop_back();
        Members.insert(Members.end(), Loops[Current].Blocks.begin(), Loops[Current].Blocks.end());
        Pending.insert(Pending.end(), InnerLoops[Current].begin(), InnerLoops[Current].end());
    }
    return Members;
}

bool GraphLoops::CanMoveAfter(unsigned Loop, unsigned Block) const
{
    const auto Source = unsigned(Dominators[Block]);
    if (!IsInLoop(Loop, Source))
        return false;
    const unsigned Outer = Loops[Loop].Parent;
    return Outer == None || IsInLoop(Outer, Block);
}

void GraphLoops::ChooseNext(unsigned Loop, const EdgeList &InnerLoops)
{
    const unsigned Header = Loops[Loop].Header;
    std::map<unsigned, unsigned> Counts;
    auto Pending = FindMembers(Loop, InnerLoops);
    while (!Pending.empty())
    {
        const unsigned Block = Pending.back();
        Pending.pop_back();
        Budget.Spend(1 + Edges[Block].size());
        for (unsigned Next : Edges[Block])
            if (!IsInLoop(Loop, Next) && ++Counts[Next] == 1 && IsDominatedBy(Header, Next) &&
                Sources[Next].size() == 1)
                Pending.push_back(Next);
    }

    std::tuple<unsigned, unsigned, bool, unsigned> Best{};
    for (auto [Block, Count] : Counts)
    {
        const bool IsInside = IsDominatedBy(Header, Block);
        const bool NeedsMove = IsInside && HasOneSource(Block) && !IsMoved[Block];
        if ((NeedsMove && !CanMoveAfter(Loop, Block)) || (IsInside && !IsInLoop(Loop, unsigned(Dominators[Block]))))
            continue;
        const bool IsFromHeader = std::ranges::find(Edges[Header], Block) != Edges[Header].end();
        std::tuple Score{Count, IsInside ? CountDominated(Block) : None, IsFromHeader,
                         Graph.Blocks[Block].FirstNodes.empty() ? 0 : Graph.Blocks[Block].FirstNodes.front() + 1};
        if (Loops[Loop].Next != None && Score <= Best)
            continue;
        Best = Score;
        Loops[Loop].Next = Block;
    }
    const unsigned Next = Loops[Loop].Next;
    if (Next != None && IsDominatedBy(Header, Next) && !IsMoved[Next])
    {
        IsMoved[Next] = true;
        MovedAfter[Next] = Loop;
    }
}

void GraphLoops::PlaceCodeAfterLoops()
{
    std::vector<unsigned> Blocks;
    for (unsigned Block = 1; Block < Edges.size(); ++Block)
        if (Order[Block] != None && (IsMoved[Block] || !HasOneSource(Block)))
            Blocks.push_back(Block);
    std::ranges::sort(Blocks, {}, [&](unsigned Block) { return Order[Block]; });

    for (unsigned Block : Blocks)
    {
        auto IsReachedAfter = [&](unsigned Loop)
        {
            const auto &After = Loops[Loop].After;
            Budget.Spend(1 + After.size() * Sources[Block].size());
            return std::ranges::any_of(After,
                                       [&](unsigned Start)
                                       {
                                           return std::ranges::any_of(Sources[Block], [&](unsigned Source)
                                                                      { return IsDominatedBy(Start, Source); });
                                       });
        };
        unsigned Outermost = None;
        for (unsigned Loop = LoopOf[unsigned(Dominators[Block])]; Loop != None && !IsInLoop(Loop, Block);
             Loop = Loops[Loop].Parent)
            if (Loop == MovedAfter[Block] || IsReachedAfter(Loop))
                Outermost = Loop;
        if (Outermost == None)
            continue;
        IsMoved[Block] = true;
        Loops[Outermost].After.push_back(Block);
    }
}
}
