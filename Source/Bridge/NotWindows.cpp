#include "BridgeServer.hpp"
#include "ConsoleWindow.hpp"
#include "SavedSettings.hpp"
#include "TrayIcon.hpp"

namespace Astra
{
int RunBridge(unsigned, const Options &, std::string_view)
{
    throw Error("The bridge currently requires Windows");
}

class TrayWindow
{
};

TrayIcon::TrayIcon(const std::string &) {}

TrayIcon::~TrayIcon() = default;

std::string TrayIcon::Hint() const
{
    return {};
}

bool LoadLowMemory()
{
    return false;
}

bool ConsoleCanHide()
{
    return false;
}

bool OpenInClassicConsole(const std::vector<std::string> &)
{
    return false;
}

bool IsClassicConsoleCopy()
{
    return false;
}
}
