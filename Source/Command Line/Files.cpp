#include "Files.hpp"
#include "Astra/Decompiler.hpp"

#include <fstream>
#include <iostream>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

namespace Astra
{
std::string ReadFile(const std::filesystem::path &Path, std::size_t MaxSize)
{
    std::error_code Problem;
    const std::uintmax_t Size = std::filesystem::file_size(Path, Problem);
    std::ifstream File(Path, std::ios::binary);
    if (Problem || !File)
        throw Error("Cannot open input: " + Path.string());
    if (Size > MaxSize)
        throw Error("Input is " + std::to_string(Size) + " bytes, over the " + std::to_string(MaxSize) +
                    "-byte limit; raise it with --max-input-bytes");

    std::string Text(std::size_t(Size), '\0');
    if (!File.read(Text.data(), std::streamsize(Text.size())))
        throw Error("Cannot read input: " + Path.string());
    return Text;
}

void WriteFile(const std::filesystem::path &Path, const std::string &Text)
{
    std::ofstream File(Path, std::ios::binary);
    File << Text;
    File.close();
    if (!File)
        throw Error("Cannot write output: " + Path.string());
}

void WriteToConsole(const std::string &Text)
{
#ifdef _WIN32
    std::cout << std::flush;
    _setmode(_fileno(stdout), _O_BINARY);
    const UINT CodePageBefore = GetConsoleOutputCP();
    if (_isatty(_fileno(stdout)))
        SetConsoleOutputCP(CP_UTF8);
#endif
    std::cout << Text << std::flush;
#ifdef _WIN32
    if (_isatty(_fileno(stdout)))
        SetConsoleOutputCP(CodePageBefore);
#endif
    if (!std::cout)
        throw Error("Cannot write output to the console");
}
}
