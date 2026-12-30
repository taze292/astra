#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Astra::Damage
{
enum class Field : unsigned char
{
    Version,
    Strings,
    StringText,
    TypeNames,
    FunctionCount,
    FunctionSize,
    StackSize,
    Header,
    TypeInfo,
    CodeSize,
    Opcode,
    OperandA,
    OperandB,
    OperandC,
    Aux,
    ConstantKind,
    ConstantValue,
    ConstantReference,
    Children,
    LineDefined,
    FunctionName,
    Lines,
    Locals,
    UpvalueNames,
    Feedback,
    Cost,
    MainFunction,
    Trailer,
    Count,
};

const char *FieldName(Field Kind);

std::vector<Field> MapFields(std::string_view Bytecode);
}
