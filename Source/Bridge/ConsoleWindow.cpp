#include "ConsoleWindow.hpp"
#include "WideText.hpp"

#include <windows.h>

namespace Astra
{
namespace
{
constexpr const wchar_t *CopyMarker = L"ASTRA_CLASSIC_CONSOLE";

// Finding programs

HWND FindClassicConsole()
{
    HWND Console = GetConsoleWindow();
    wchar_t ClassName[64]{};
    if (!Console || !GetClassNameW(Console, ClassName, int(std::size(ClassName))))
        return nullptr;
    return std::wstring_view(ClassName) == L"ConsoleWindowClass" ? Console : nullptr;
}

std::wstring FindOwnPath()
{
    std::wstring Path(MAX_PATH, L'\0');
    while (true)
    {
        DWORD Length = GetModuleFileNameW(nullptr, Path.data(), DWORD(Path.size()));
        if (Length < Path.size())
        {
            Path.resize(Length);
            return Path;
        }
        Path.resize(Path.size() * 2);
    }
}

std::wstring FindSystemFolder()
{
    std::wstring Path(MAX_PATH, L'\0');
    UINT Length = GetSystemDirectoryW(Path.data(), UINT(Path.size()));
    Path.resize(Length < Path.size() ? Length : 0);
    return Path;
}

std::wstring QuoteArgument(const std::wstring &Argument)
{
    if (!Argument.empty() && Argument.find_first_of(L" \t\"") == std::wstring::npos)
        return Argument;

    std::wstring Quoted = L"\"";
    std::size_t Backslashes = 0;
    for (wchar_t Character : Argument)
    {
        if (Character == L'"')
            Quoted.append(Backslashes + 1, L'\\');
        Backslashes = Character == L'\\' ? Backslashes + 1 : 0;
        Quoted += Character;
    }
    Quoted.append(Backslashes, L'\\');
    return Quoted + L"\"";
}
}

// Hiding and showing the window

bool ConsoleCanHide()
{
    return FindClassicConsole() != nullptr;
}

bool IsConsoleHidden()
{
    HWND Console = FindClassicConsole();
    return Console && !IsWindowVisible(Console);
}

bool IsConsoleMinimized()
{
    HWND Console = FindClassicConsole();
    return Console && IsWindowVisible(Console) && IsIconic(Console);
}

void HideConsole()
{
    if (HWND Console = FindClassicConsole())
        ShowWindow(Console, SW_HIDE);
}

void ShowConsole()
{
    HWND Console = FindClassicConsole();
    if (!Console)
        return;
    ShowWindow(Console, SW_SHOW);
    ShowWindow(Console, SW_RESTORE);
    SetForegroundWindow(Console);
}

// Moving to the classic console

bool OpenInClassicConsole(const std::vector<std::string> &Arguments)
{
    const std::wstring OwnPath = FindOwnPath();
    const std::wstring SystemFolder = FindSystemFolder();
    if (OwnPath.empty() || SystemFolder.empty())
        return false;

    const std::wstring ConsoleHost = SystemFolder + L"\\conhost.exe";
    std::wstring CommandLine = QuoteArgument(ConsoleHost) + L" " + QuoteArgument(OwnPath);
    for (const auto &Argument : Arguments)
        CommandLine += L" " + QuoteArgument(ToWideText(Argument));

    STARTUPINFOW Startup{};
    Startup.cb = sizeof(Startup);
    PROCESS_INFORMATION Process{};
    SetEnvironmentVariableW(CopyMarker, L"1");
    BOOL HasStarted = CreateProcessW(ConsoleHost.c_str(), CommandLine.data(), nullptr, nullptr, FALSE,
                                     CREATE_NEW_CONSOLE, nullptr, nullptr, &Startup, &Process);
    SetEnvironmentVariableW(CopyMarker, nullptr);
    if (!HasStarted)
        return false;
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return true;
}

bool IsClassicConsoleCopy()
{
    return GetEnvironmentVariableW(CopyMarker, nullptr, 0) != 0;
}
}
