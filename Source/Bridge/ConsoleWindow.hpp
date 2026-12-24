#pragma once

#include <string>
#include <vector>

namespace Astra
{
bool ConsoleCanHide();

bool IsConsoleHidden();
bool IsConsoleMinimized();
void HideConsole();
void ShowConsole();

bool OpenInClassicConsole(const std::vector<std::string> &Arguments);

bool IsClassicConsoleCopy();
}
