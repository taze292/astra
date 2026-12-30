#include "KnownNames.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace Astra
{
namespace
{
using NameTable = std::map<std::string_view, std::vector<std::string_view>>;

// What events pass to their functions

const NameTable Events = {
    {"PlayerAdded", {"Player"}},
    {"PlayerRemoving", {"Player"}},
    {"CharacterAdded", {"Character"}},
    {"CharacterRemoving", {"Character"}},
    {"CharacterAppearanceLoaded", {"Character"}},
    {"Chatted", {"Message"}},
    {"Touched", {"Hit"}},
    {"TouchEnded", {"Hit"}},
    {"InputBegan", {"Input", "GameProcessed"}},
    {"InputChanged", {"Input", "GameProcessed"}},
    {"InputEnded", {"Input", "GameProcessed"}},
    {"Heartbeat", {"DeltaTime"}},
    {"RenderStepped", {"DeltaTime"}},
    {"PreRender", {"DeltaTime"}},
    {"PreAnimation", {"DeltaTime"}},
    {"PreSimulation", {"DeltaTime"}},
    {"PostSimulation", {"DeltaTime"}},
    {"Stepped", {"Time", "DeltaTime"}},
    {"ChildAdded", {"Child"}},
    {"ChildRemoved", {"Child"}},
    {"DescendantAdded", {"Descendant"}},
    {"DescendantRemoving", {"Descendant"}},
    {"AncestryChanged", {"Child", "Parent"}},
    {"AttributeChanged", {"AttributeName"}},
    {"HealthChanged", {"Health"}},
    {"StateChanged", {"OldState", "NewState"}},
    {"MoveToFinished", {"HasReached"}},
    {"FocusLost", {"EnterPressed", "Input"}},
    {"OnServerEvent", {"Player"}},
    {"MouseClick", {"Player"}},
    {"MouseHoverEnter", {"Player"}},
    {"MouseHoverLeave", {"Player"}},
    {"Triggered", {"Player"}},
    {"TriggerEnded", {"Player"}},
    {"PromptButtonHoldBegan", {"Player"}},
    {"PromptButtonHoldEnded", {"Player"}},
    {"PromptTriggered", {"Prompt", "Player"}},
    {"PromptGamePassPurchaseFinished", {"Player", "GamePassId", "WasPurchased"}},
    {"PromptProductPurchaseFinished", {"UserId", "ProductId", "WasPurchased"}},
    {"KeyframeReached", {"KeyframeName"}},
};

const NameTable CallbackFields = {
    {"OnServerInvoke", {"Player"}},
    {"ProcessReceipt", {"ReceiptInfo"}},
    {"OnClientInvoke", {}},
    {"OnInvoke", {}},
};

const std::vector<std::string_view> DeltaTimeParameters = {"DeltaTime"};
const std::vector<std::string_view> ActionParameters = {"ActionName", "InputState", "Input"};
const std::vector<std::string_view> SortParameters = {"A", "B"};
const std::vector<std::string_view> UpdateParameters = {"OldValue"};
const std::vector<std::string_view> ErrorParameters = {"ErrorMessage"};

// Members that only one kind of object has

struct TypeMember
{
    std::string_view Type;
    std::string_view Member;
    unsigned Score;
};

constexpr TypeMember TypeMembers[] = {
    {"Player", "CharacterAdded", 3},
    {"Player", "CharacterRemoving", 3},
    {"Player", "LoadCharacter", 3},
    {"Player", "PlayerGui", 3},
    {"Player", "GetRankInGroup", 3},
    {"Player", "GetRoleInGroup", 3},
    {"Player", "IsInGroup", 3},
    {"Player", "UserId", 2},
    {"Player", "leaderstats", 2},
    {"Player", "Kick", 1},
    {"Player", "Character", 1},
    {"Player", "Backpack", 2},
    {"Player", "DisplayName", 1},
    {"Player", "Team", 1},
    {"Character", "Humanoid", 2},
    {"Character", "HumanoidRootPart", 2},
    {"Character", "PrimaryPart", 1},
    {"Humanoid", "SetStateEnabled", 3},
    {"Humanoid", "ChangeState", 2},
    {"Humanoid", "MoveDirection", 2},
    {"Humanoid", "WalkSpeed", 1},
    {"Humanoid", "JumpPower", 1},
    {"Humanoid", "Health", 1},
    {"Humanoid", "MaxHealth", 1},
    {"Humanoid", "TakeDamage", 1},
    {"Humanoid", "Died", 1},
    {"Input", "UserInputType", 3},
    {"Input", "UserInputState", 2},
    {"Input", "KeyCode", 1},
    {"Tool", "Equipped", 3},
    {"Tool", "Unequipped", 3},
    {"Tool", "Activated", 1},
    {"Camera", "CameraSubject", 2},
    {"Camera", "WorldToViewportPoint", 3},
    {"Camera", "WorldToScreenPoint", 3},
    {"Camera", "ViewportPointToRay", 3},
    {"Camera", "FieldOfView", 1},
    {"Camera", "CameraType", 1},
    {"Sound", "SoundId", 2},
    {"Sound", "PlaybackSpeed", 1},
    {"Sound", "Volume", 1},
    {"Remote", "FireServer", 2},
    {"Remote", "InvokeServer", 2},
    {"Remote", "FireClient", 2},
    {"Remote", "FireAllClients", 2},
    {"Remote", "OnServerEvent", 2},
    {"Remote", "OnClientEvent", 2},
};

NameList Find(const NameTable &Table, std::string_view Name)
{
    auto Found = Table.find(Name);
    return Found == Table.end() ? NameList() : NameList(Found->second);
}
}

NameList EventParameters(std::string_view Event)
{
    return Find(Events, Event);
}

NameList CallbackFieldParameters(std::string_view Field)
{
    return Find(CallbackFields, Field);
}

CallbackArgument FindCallbackArgument(std::string_view Function, bool IsMethod)
{
    if (IsMethod && Function == "BindToRenderStep")
        return {3, DeltaTimeParameters};
    if (IsMethod && Function == "BindAction")
        return {2, ActionParameters};
    if (IsMethod && Function == "UpdateAsync")
        return {2, UpdateParameters};
    if (!IsMethod && Function == "table.sort")
        return {2, SortParameters};
    if (!IsMethod && Function == "xpcall")
        return {2, ErrorParameters};
    return {};
}

RobloxType FindTypeByMembers(const MemberTest &HasMember)
{
    std::map<std::string_view, unsigned> Scores;
    for (const auto &Known : TypeMembers)
        if (HasMember(Known.Member))
            Scores[Known.Type] += Known.Score;

    RobloxType Best;
    bool IsTie = false;
    for (const auto &[Type, Score] : Scores)
    {
        IsTie = Score == Best.Score || (IsTie && Score < Best.Score);
        if (Score > Best.Score)
            Best = {Type, Score};
    }
    return IsTie ? RobloxType() : Best;
}

// Names that say little

bool IsNameOfType(std::string_view Name)
{
    static const std::set<std::string_view> Names = {
        "Vector", "Dimensions", "Dimension", "Color", "Clone", "CFrame", "Generator", "Parent",
    };
    return Names.contains(Name);
}

bool IsVagueName(std::string_view Name)
{
    static const std::set<std::string_view> Names = {
        "Value",  "Key",   "Index",  "Now",   "Success", "Result", "Type",      "Count",    "Total",
        "Module", "Class", "Object", "Self",  "self",    "Item",   "Metatable", "Response", "Data",
        "value",  "key",   "index",  "count", "total",   "type",   "item",      "data",     "result",
    };
    return Names.contains(Name) || IsNameOfType(Name);
}

bool TakesStoreKey(std::string_view Method)
{
    return Method == "GetAsync" || Method == "SetAsync" || Method == "UpdateAsync" || Method == "RemoveAsync" ||
           Method == "IncrementAsync";
}

bool IsClock(std::string_view Function)
{
    return Function == "tick" || Function == "time" || Function == "os.clock" || Function == "os.time";
}

bool IsCommonProperty(std::string_view Name)
{
    static const std::set<std::string_view> Names = {
        "Character", "Humanoid", "HumanoidRootPart", "PrimaryPart", "UserId", "DisplayName", "Position", "CFrame",
        "Size",      "Color",    "Health",           "KeyCode",     "Player", "Team",
    };
    return Names.contains(Name);
}

bool IsRelationName(std::string_view Name)
{
    static const std::set<std::string_view> Names = {
        "Parent",      "Adornee",     "PrimaryPart",   "Part0", "Part1",
        "Attachment0", "Attachment1", "CameraSubject", "Name",  "Text",
    };
    return Names.contains(Name);
}
}
