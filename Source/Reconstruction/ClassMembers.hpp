#pragma once

#include "Bytecode.hpp"

#include <string>
#include <vector>

namespace Astra
{
struct ClassMethod
{
    unsigned PrototypeId = 0;
    std::string Name;
    bool IsPrivate = false;
    unsigned PrivateIndex = 0;
    int ClassUpvalue = -1;
};

struct PrivateNames
{
    std::vector<std::string> Fields;
    std::vector<std::string> Methods;
};

const Instruction *FindNewMember(const Instruction &Closure, const Prototype &Proto);

std::vector<ClassMethod> FindClassMethods(const Instruction &NewClass, const Prototype &Proto);

PrivateNames ChoosePrivateNames(const Chunk &Bytecode, const Constant &Shape, const std::vector<ClassMethod> &Methods,
                                const std::vector<PrivateNames> &OuterClasses, const Options &Settings);

bool LooksPrivate(const std::string &Name);
}
