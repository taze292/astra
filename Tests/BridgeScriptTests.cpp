#include "TestGroups.hpp"
#include "TestSupport.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>

namespace Astra::Tests
{
namespace
{
std::string ReadProjectFile(const std::string &Name)
{
    std::ifstream File(ASTRA_SOURCE_DIR "/" + Name, std::ios::binary);
    if (!File)
        throw std::runtime_error("Cannot open " + Name);
    return std::string(std::istreambuf_iterator<char>(File), {});
}

void TestScript()
{
    std::string Test = ReadProjectFile("Tests/BridgeScriptTests.luau");
    const std::string Marker = "--!BRIDGE_SOURCE!";
    const std::size_t Position = Test.find(Marker);
    Check(Position != std::string::npos, "BridgeScriptTests.luau has no place for the script");
    Test.replace(Position, Marker.size(), ReadProjectFile("Roblox Scripts/Decompile.luau"));
    Check(RunSource(Test) == RunSource("return 6"), "Not every kind of executor works");
}
}

void TestBridgeScript()
{
    RunTest("Bridge script", TestScript);
}
}
