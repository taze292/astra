#include "Words.hpp"

#include "Identifiers.hpp"

#include <algorithm>
#include <cctype>

namespace Astra
{
namespace
{
struct WordEnding
{
    std::string_view Plural;
    std::string_view Singular;
    bool IsPlural = true;
};

constexpr WordEnding WordEndings[] = {
    {"hildren", "hild"}, {"ss", "", false},   {"us", "", false}, {"is", "", false}, {"eries", "", false},
    {"News", "", false}, {"news", "", false}, {"ies", "y"},      {"sses", "ss"},    {"xes", "x"},
    {"ches", "ch"},      {"shes", "sh"},      {"s", ""},
};

constexpr std::string_view MakerVerbs[] = {
    "waitfor", "get",       "create",   "make", "build", "load", "fetch",
    "compute", "calculate", "generate", "find", "parse", "read",
};

bool IsLower(char Character)
{
    return std::islower(static_cast<unsigned char>(Character)) != 0;
}

bool IsUpper(char Character)
{
    return std::isupper(static_cast<unsigned char>(Character)) != 0;
}

bool StartsWithVerb(std::string_view Name, std::string_view Verb)
{
    return std::equal(Verb.begin(), Verb.end(), Name.begin(), [](char Left, char Right)
                      { return Left == char(std::tolower(static_cast<unsigned char>(Right))); });
}
}

bool StartsNewWord(std::string_view Text, std::size_t Position)
{
    if (Position == 0 || Position >= Text.size())
        return true;
    return Text[Position] == '_' || (IsUpper(Text[Position]) && !IsUpper(Text[Position - 1]));
}

// One and many

std::string SingularName(const std::string &Name)
{
    if (Name.ends_with("List") && Name.size() > 4)
        return Name.substr(0, Name.size() - 4);
    for (const auto &Ending : WordEndings)
    {
        if (!Name.ends_with(Ending.Plural))
            continue;
        if (!Ending.IsPlural || Name.size() < 4)
            return {};
        return Name.substr(0, Name.size() - Ending.Plural.size()) + std::string(Ending.Singular);
    }
    return {};
}

std::string PluralName(const std::string &Name)
{
    if (Name.size() < 3 || !IsLower(Name.back()) || !SingularName(Name).empty())
        return {};
    if (Name.ends_with("Child") || Name == "child")
        return Name + "ren";
    if (Name.ends_with('y') && std::string_view("aeiou").find(Name[Name.size() - 2]) == std::string_view::npos)
        return Name.substr(0, Name.size() - 1) + "ies";
    for (const std::string_view Ending : {"s", "x", "ch", "sh"})
        if (Name.ends_with(Ending))
            return Name + "es";
    return Name + "s";
}

// Parts of names

std::string CommonEnding(const std::string &Left, const std::string &Right)
{
    std::size_t Best = 0;
    for (std::size_t Length = 1; Length <= std::min(Left.size(), Right.size()); ++Length)
    {
        if (Left[Left.size() - Length] != Right[Right.size() - Length])
            break;
        if (StartsNewWord(Left, Left.size() - Length) && StartsNewWord(Right, Right.size() - Length))
            Best = Length;
    }
    return Best < 3 ? std::string() : Left.substr(Left.size() - Best);
}

std::string SetterTarget(std::string_view FunctionName)
{
    while (FunctionName.starts_with('_'))
        FunctionName.remove_prefix(1);
    if (!FunctionName.starts_with("Set") && !FunctionName.starts_with("set"))
        return {};
    FunctionName.remove_prefix(3);
    if (FunctionName.size() < 3 || IsLower(FunctionName[0]))
        return {};
    return std::string(FunctionName.substr(FunctionName[0] == '_' ? 1 : 0));
}

std::string ProductName(std::string_view FunctionName)
{
    while (FunctionName.starts_with('_'))
        FunctionName.remove_prefix(1);
    for (const std::string_view Verb : MakerVerbs)
    {
        if (FunctionName.size() <= Verb.size() + 1 || !StartsWithVerb(FunctionName, Verb))
            continue;
        if (IsLower(FunctionName[Verb.size()]))
            continue;
        std::string Rest(FunctionName.substr(Verb.size()));
        for (const std::string_view Detail : {"From", "By", "For", "Async", "With", "At", "In", "Of", "To"})
        {
            const std::size_t Start = Rest.find(Detail);
            if (Start == std::string::npos)
                continue;
            const std::size_t End = Start + Detail.size();
            if (End == Rest.size() || !IsLower(Rest[End]))
                Rest.erase(Start);
        }
        if (Rest.starts_with("First") || Rest.starts_with("Or"))
            return {};
        return Rest.size() < 2 ? std::string() : Rest;
    }
    return {};
}
}
