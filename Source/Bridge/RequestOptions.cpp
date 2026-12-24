#include "RequestOptions.hpp"

#include <algorithm>
#include <set>
#include <string>

namespace Astra
{
namespace
{
bool IsDigit(char Character)
{
    return Character >= '0' && Character <= '9';
}

bool IsWordCharacter(char Character)
{
    return IsDigit(Character) || (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z') ||
           Character == '-' || Character == '_';
}

class OptionSetter
{
public:
    explicit OptionSetter(Options &Settings) : Settings(Settings) {}

    void Set(std::string_view Name, std::string_view Value)
    {
        std::string Key(CanonicalOptionKey(Name));
        bool IsReserved = Key == "module-path" || Key == "filter-line";
        if (IsReserved || !UsedKeys.insert(Key).second)
            throw Error("Duplicate or reserved bridge option");
        ApplyOption(Settings, Key, Value);
    }

private:
    Options &Settings;
    std::set<std::string> UsedKeys;
};

// Reading options from JSON

class JsonReader
{
public:
    explicit JsonReader(std::string_view Text) : Text(Text) {}

    void ReadOptions(OptionSetter &Setter)
    {
        Expect('{');
        if (Peek() != '}')
        {
            ReadOption(Setter);
            while (Peek() == ',')
            {
                ++Position;
                ReadOption(Setter);
            }
        }
        Expect('}');
        if (Peek() != EndOfText)
            throw Error("Trailing JSON option data");
    }

private:
    static constexpr char EndOfText = '\0';

    void ReadOption(OptionSetter &Setter)
    {
        Expect('"');
        std::string_view Name = ReadWord(false);
        ExpectNext('"');
        Expect(':');
        std::string_view Value = Peek() == '"' ? ReadText() : ReadScalar();
        Setter.Set(Name, Value);
    }

    std::string_view ReadText()
    {
        Expect('"');
        std::string_view Value = ReadWord(true);
        ExpectNext('"');
        return Value;
    }

    std::string_view ReadScalar()
    {
        std::string_view Value = ReadWord(false);
        bool IsNumber = std::all_of(Value.begin(), Value.end(), IsDigit) && (Value.size() == 1 || Value.front() != '0');
        if (Value != "true" && Value != "false" && !IsNumber)
            throw Error("Invalid JSON scalar");
        return Value;
    }

    std::string_view ReadWord(bool AllowDots)
    {
        std::size_t Start = Position;
        while (Position < Text.size() && (IsWordCharacter(Text[Position]) || (AllowDots && Text[Position] == '.')))
            ++Position;
        if (Position == Start)
            throw Error("Invalid JSON option value");
        return Text.substr(Start, Position - Start);
    }

    char Peek()
    {
        while (Position < Text.size() && (Text[Position] == ' ' || Text[Position] == '\t'))
            ++Position;
        return Position < Text.size() ? Text[Position] : EndOfText;
    }

    void Expect(char Character)
    {
        Peek();
        ExpectNext(Character);
    }

    void ExpectNext(char Character)
    {
        if (Position >= Text.size() || Text[Position] != Character)
            throw Error("Invalid JSON option object");
        ++Position;
    }

    std::string_view Text;
    std::size_t Position = 0;
};

void CheckSize(std::string_view Text)
{
    if (Text.size() > MaxOptionTextSize)
        throw Error("Option block exceeds " + std::to_string(MaxOptionTextSize) + " bytes");
}
}

// The two formats of options

void ApplyJsonOptions(Options &Settings, std::string_view Text)
{
    CheckSize(Text);
    OptionSetter Setter(Settings);
    JsonReader(Text).ReadOptions(Setter);
}

void ApplyOptionList(Options &Settings, std::string_view Text)
{
    CheckSize(Text);
    OptionSetter Setter(Settings);
    while (!Text.empty())
    {
        std::size_t End = Text.find(';');
        std::string_view Entry = Text.substr(0, End);
        std::size_t Equals = Entry.find('=');
        if (Equals == std::string_view::npos || Equals == 0 || Equals + 1 == Entry.size())
            throw Error("Invalid bridge option entry");
        Setter.Set(Entry.substr(0, Equals), Entry.substr(Equals + 1));

        if (End == std::string_view::npos)
            return;
        Text.remove_prefix(End + 1);
        if (Text.empty())
            throw Error("Empty trailing bridge option");
    }
}
}
