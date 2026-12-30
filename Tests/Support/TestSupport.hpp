#pragma once

#include "Cases/TestCase.hpp"

#include <functional>
#include <string>
#include <string_view>

struct lua_State;

namespace Astra::Tests
{
void Check(bool Condition, const std::string &Message);

void CheckFails(const std::function<void()> &Action, std::string_view Message = {});

void RunTest(const std::string &Name, const std::function<void()> &Test);

bool Contains(std::string_view Text, std::string_view Part);

std::string CompileLuau(const std::string &Source, int Optimization = 1, int Debug = 1);

std::string RunBytecode(const std::string &Bytecode, void (*Prepare)(lua_State *) = nullptr);
std::string RunSource(const std::string &Source);

void TestAllLevels(const SourceCase &Case);
}
