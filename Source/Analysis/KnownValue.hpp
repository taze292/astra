#pragma once

#include "Bytecode.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Astra
{
struct KnownValue
{
    enum class Content : std::uint64_t
    {
        NotReached,

        // The exact value is known
        Nil,
        Boolean,
        Number,
        String,

        // Only the type is known
        AnyBoolean,
        AnyNumber,
        AnyString,
        EmptyTable,
        OwnTable,
        Table,
        Function,

        // Only the result of a test is known
        Truthy,
        Falsy,
        NotNil,
        NotBoolean,
        NotNumber,
        NotString,
        Unknown
    };

    Content Kind = Content::NotReached;

    union
    {
        double Number = 0;
        const std::string *Text;
    };

    KnownValue(Content Kind = Content::NotReached, double Number = 0) : Kind(Kind), Number(Number) {}

    explicit KnownValue(const std::string &Text) : Kind(Content::String), Text(&Text) {}

    static KnownValue FromConstant(const Constant &Value);

    static KnownValue FromBoolean(bool IsTrue)
    {
        return {Content::Boolean, IsTrue ? 1.0 : 0.0};
    }

    bool operator==(const KnownValue &Other) const;
    bool IsEqualTo(const KnownValue &Other) const;

    bool IsKnown() const
    {
        return Kind >= Content::Nil && Kind <= Content::String;
    }

    bool IsNumber() const
    {
        return Kind == Content::Number || Kind == Content::AnyNumber;
    }

    bool IsText() const
    {
        return Kind == Content::String || Kind == Content::AnyString;
    }

    // Tables that only one register holds, so nothing else can change them

    bool IsOwnTable() const
    {
        return Kind == Content::EmptyTable || Kind == Content::OwnTable;
    }

    std::optional<bool> Truth() const;
    KnownValue AfterTest(bool IsTrue) const;
    KnownValue Opposite() const;
};

using ValueList = std::vector<KnownValue>;

KnownValue Join(const KnownValue &Left, const KnownValue &Right);
std::optional<bool> AreEqual(const KnownValue &Left, const KnownValue &Right);
std::optional<bool> IsLess(const KnownValue &Left, const KnownValue &Right, bool OrEqual);
KnownValue Calculate(Opcode Op, const KnownValue &Left, const KnownValue &Right);
}
