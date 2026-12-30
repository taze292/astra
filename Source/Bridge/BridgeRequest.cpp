#include "BridgeRequest.hpp"
#include "RequestOptions.hpp"

#include <algorithm>
#include <iostream>
#include <syncstream>

namespace Astra
{
namespace
{
constexpr std::size_t MaxIdLength = 16;
constexpr std::size_t MaxModulePathSize = 8192;
constexpr std::size_t MaxMetadataSize = 32768;

constexpr std::string_view ConnectionTest = "ASTRATEST";

// Reading a request

enum class Format
{
    Bare = 1,
    WithPath = 2,
    WithOptionList = 3,
    WithJsonOptions = 4,
    RawBytecode = 5,
    Base64Bytecode = 6
};

std::string_view RequestBody(std::string_view Request)
{
    return Request.substr(Request.find('\n') + 1);
}

Format FindFormat(std::string_view Body)
{
    for (Format Candidate : {Format::WithPath, Format::WithOptionList, Format::WithJsonOptions, Format::RawBytecode,
                             Format::Base64Bytecode})
        if (Body.starts_with("ASTRA" + std::to_string(int(Candidate)) + "\n"))
            return Candidate;
    return Format::Bare;
}

unsigned HexDigitValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return unsigned(Digit - '0');
    if (Digit >= 'a' && Digit <= 'f')
        return unsigned(Digit - 'a' + 10);
    if (Digit >= 'A' && Digit <= 'F')
        return unsigned(Digit - 'A' + 10);
    throw Error("Bytecode must be hex encoded");
}

std::string DecodeHex(std::string_view Hex, std::size_t MaxSize)
{
    if (Hex.size() % 2 != 0 || Hex.size() / 2 > MaxSize)
        throw Error("Invalid hex payload length");
    std::string Bytes(Hex.size() / 2, '\0');
    for (std::size_t Index = 0; Index < Bytes.size(); ++Index)
        Bytes[Index] = char(HexDigitValue(Hex[Index * 2]) << 4 | HexDigitValue(Hex[Index * 2 + 1]));
    return Bytes;
}

unsigned Base64DigitValue(char Digit)
{
    if (Digit >= 'A' && Digit <= 'Z')
        return unsigned(Digit - 'A');
    if (Digit >= 'a' && Digit <= 'z')
        return unsigned(Digit - 'a' + 26);
    if (Digit >= '0' && Digit <= '9')
        return unsigned(Digit - '0' + 52);
    if (Digit == '+')
        return 62;
    if (Digit == '/')
        return 63;
    throw Error("Bytecode must be base64 encoded");
}

std::string DecodeBase64(std::string_view Text)
{
    std::string Bytes;
    Bytes.reserve(Text.size() / 4 * 3);
    unsigned Bits = 0;
    unsigned BitCount = 0;
    std::size_t DigitCount = 0;
    std::size_t PaddingCount = 0;
    for (char Digit : Text)
    {
        if (Digit == '\r' || Digit == '\n')
            continue;
        if (Digit == '=')
        {
            ++PaddingCount;
            continue;
        }
        if (PaddingCount)
            throw Error("Base64 bytecode continues after its end");
        ++DigitCount;
        Bits = Bits << 6 | Base64DigitValue(Digit);
        BitCount += 6;
        if (BitCount >= 8)
        {
            BitCount -= 8;
            Bytes += char(Bits >> BitCount & 0xFF);
        }
    }

    const bool HasWrongPadding = PaddingCount && (PaddingCount > 2 || (DigitCount + PaddingCount) % 4 != 0);
    const bool HasUnusedBits = Bits & ((1u << BitCount) - 1);
    if (DigitCount % 4 == 1 || HasWrongPadding || HasUnusedBits)
        throw Error("Base64 bytecode is incomplete or damaged");
    return Bytes;
}

std::string DecodeBytecode(Format Used, std::string_view Body, std::size_t MaxSize)
{
    if (Used == Format::RawBytecode)
        return std::string(Body);
    if (Used == Format::Base64Bytecode)
        return DecodeBase64(Body);
    return DecodeHex(Body, MaxSize);
}

std::string_view TakeLine(std::string_view &Text)
{
    std::size_t End = Text.find('\n');
    if (End == std::string_view::npos)
        throw Error("Incomplete bridge metadata");
    std::string_view Line = Text.substr(0, End);
    Text.remove_prefix(End + 1);
    return Line;
}

void CheckLimits(const Options &Request, const Options &Server)
{
    if (Request.MaxInputBytes > Server.MaxInputBytes || Request.MaxOutputBytes > Server.MaxOutputBytes ||
        Request.MaxAnalysisCells > Server.MaxAnalysisCells || Request.MaxAnalysisWork > Server.MaxAnalysisWork ||
        Request.MaxNesting > Server.MaxNesting)
        throw Error("Request options exceed server resource limits");
}

std::string DecompileRequest(const std::string &Id, std::string_view Body, const Options &ServerSettings)
{
    Options Settings = ServerSettings;
    const Format Used = FindFormat(Body);
    if (Used != Format::Bare)
    {
        TakeLine(Body);
        Settings.FilterLineField = std::string(TakeLine(Body));
        Settings.ModulePath = DecodeHex(TakeLine(Body), MaxModulePathSize);
    }
    if (Used == Format::WithOptionList)
        ApplyOptionList(Settings, DecodeHex(TakeLine(Body), MaxOptionTextSize));
    else if (Used == Format::WithJsonOptions || Used == Format::RawBytecode || Used == Format::Base64Bytecode)
        ApplyJsonOptions(Settings, TakeLine(Body));
    CheckLimits(Settings, ServerSettings);
    ValidateOptions(Settings);

    if (Body.empty())
        throw Error("Empty bytecode payload");
    const std::string Bytecode = DecodeBytecode(Used, Body, Settings.MaxInputBytes);
    if (Bytecode.size() > Settings.MaxInputBytes)
        throw Error("Bytecode exceeds input byte limit");

    Result Output = Decompile(Bytecode, Settings);
    std::osyncstream(std::cout) << "Request " << Id << ": " << Bytecode.size() << " bytecode bytes -> "
                                << Output.Source.size() << " source bytes, " << Output.StateMachineFunctions
                                << " fallback functions\n";
    return std::move(Output.Source);
}
}

std::uint64_t MaxRequestSize(const Options &Settings)
{
    return std::uint64_t(Settings.MaxInputBytes) * 2 + MaxMetadataSize;
}

std::string ReadRequestId(std::string_view Request)
{
    std::string_view Id = Request.substr(0, Request.find('\n'));
    bool IsNumber = std::all_of(Id.begin(), Id.end(), [](char Digit) { return Digit >= '0' && Digit <= '9'; });
    if (Id.empty() || Id.size() > MaxIdLength || Id.size() == Request.size() || !IsNumber)
        throw Error("Expected numeric request ID followed by bytecode");
    return std::string(Id);
}

bool HasRawBytecode(std::string_view Request)
{
    return FindFormat(RequestBody(Request)) == Format::RawBytecode;
}

// Answering a request

std::string AnswerRequest(std::string_view Request, const Options &Settings)
{
    const std::string Id = ReadRequestId(Request);
    const std::string_view Body = RequestBody(Request);
    if (Body == ConnectionTest)
        return Id + "\nok\nready";
    try
    {
        return Id + "\nok\n" + DecompileRequest(Id, Body, Settings);
    }
    catch (const std::exception &Failure)
    {
        return MakeErrorReply(Id, Failure.what());
    }
}

std::string MakeErrorReply(const std::string &Id, std::string_view Message)
{
    return Id + "\nerror\n" + std::string(Message);
}
}
