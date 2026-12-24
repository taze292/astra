#pragma once

#include <memory>
#include <string>

namespace Astra
{
class TrayWindow;

class TrayIcon
{
public:
    explicit TrayIcon(const std::string &Tooltip);
    ~TrayIcon();
    TrayIcon(const TrayIcon &) = delete;
    TrayIcon &operator=(const TrayIcon &) = delete;

    std::string Hint() const;

private:
    std::unique_ptr<TrayWindow> Window;
};
}
