#include "TrayIcon.hpp"
#include "ConsoleWindow.hpp"
#include "Memory.hpp"
#include "Resources.h"
#include "SavedSettings.hpp"
#include "WideText.hpp"

#include <windows.h>

#include <shellapi.h>

#include <atomic>
#include <future>
#include <thread>

namespace Astra
{
namespace
{
constexpr UINT IconId = 1;
constexpr UINT IconMessage = WM_APP + 1;
constexpr UINT_PTR MinimizeTimer = 1;
constexpr UINT MinimizeTimerInterval = 200;
constexpr UINT ToggleCommand = 1;
constexpr UINT QuitCommand = 2;
constexpr UINT LowMemoryCommand = 3;

// The icon

NOTIFYICONDATAW DescribeIcon(HWND Window)
{
    NOTIFYICONDATAW Icon{};
    Icon.cbSize = sizeof(Icon);
    Icon.hWnd = Window;
    Icon.uID = IconId;
    return Icon;
}

std::atomic<HWND> WindowWithIcon{nullptr};

void RemoveIcon()
{
    HWND Window = WindowWithIcon.exchange(nullptr);
    if (!Window)
        return;
    NOTIFYICONDATAW Icon = DescribeIcon(Window);
    Shell_NotifyIconW(NIM_DELETE, &Icon);
}

BOOL WINAPI RemoveIconOnExit(DWORD)
{
    RemoveIcon();
    return FALSE;
}
}

// The hidden window and its menu

class TrayWindow
{
public:
    explicit TrayWindow(const std::string &Tooltip) : Tooltip(ToWideText(Tooltip)) {}

    ~TrayWindow()
    {
        if (!Thread.joinable())
            return;
        PostMessageW(Window, WM_CLOSE, 0, 0);
        Thread.join();
        if (HasHiddenConsole && IsConsoleHidden())
            ShowConsole();
    }

    bool Start()
    {
        std::promise<bool> Started;
        std::future<bool> HasStarted = Started.get_future();
        Thread = std::thread([this, Started = std::move(Started)]() mutable { Run(Started); });
        if (HasStarted.get())
            return true;
        Thread.join();
        return false;
    }

private:
    void Run(std::promise<bool> &Started)
    {
        HINSTANCE Program = GetModuleHandleW(nullptr);
        Image = static_cast<HICON>(LoadImageW(Program, MAKEINTRESOURCEW(ASTRA_ICON), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                              LR_DEFAULTCOLOR));

        WNDCLASSEXW Class{};
        Class.cbSize = sizeof(Class);
        Class.lpfnWndProc = ReceiveMessage;
        Class.hInstance = Program;
        Class.lpszClassName = L"AstraTrayWindow";
        RegisterClassExW(&Class);
        CreateWindowExW(0, Class.lpszClassName, L"Astra", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, Program, this);
        if (!Window)
        {
            Started.set_value(false);
            return;
        }

        AddIcon();
        SetTimer(Window, MinimizeTimer, MinimizeTimerInterval, nullptr);
        Started.set_value(true);

        MSG Message;
        while (GetMessageW(&Message, nullptr, 0, 0) > 0)
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        DestroyIcon(Image);
    }

    static LRESULT CALLBACK ReceiveMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
    {
        if (Message == WM_NCCREATE)
        {
            auto *Self = static_cast<TrayWindow *>(reinterpret_cast<CREATESTRUCTW *>(LParam)->lpCreateParams);
            Self->Window = Window;
            SetWindowLongPtrW(Window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(Self));
        }
        auto *Self = reinterpret_cast<TrayWindow *>(GetWindowLongPtrW(Window, GWLP_USERDATA));
        if (Self && Self->HandleMessage(Message, WParam, LParam))
            return 0;
        return DefWindowProcW(Window, Message, WParam, LParam);
    }

    bool HandleMessage(UINT Message, WPARAM WParam, LPARAM LParam)
    {
        if (Message == TaskbarCreated && TaskbarCreated)
        {
            AddIcon();
            return true;
        }

        switch (Message)
        {
        case WM_TIMER:
            if (IsConsoleMinimized())
                HideConsoleInTray();
            return true;
        case IconMessage:
            if (LParam == WM_LBUTTONUP)
                ToggleConsole();
            else if (LParam == WM_RBUTTONUP || LParam == WM_CONTEXTMENU)
                ShowMenu();
            return true;
        case WM_COMMAND:
            if (LOWORD(WParam) == ToggleCommand)
                ToggleConsole();
            else if (LOWORD(WParam) == LowMemoryCommand)
                ToggleLowMemory();
            else if (LOWORD(WParam) == QuitCommand)
                Quit();
            return true;
        case WM_CLOSE:
            DestroyWindow(Window);
            return true;
        case WM_DESTROY:
            KillTimer(Window, MinimizeTimer);
            RemoveIcon();
            PostQuitMessage(0);
            return true;
        default:
            return false;
        }
    }

    void AddIcon()
    {
        NOTIFYICONDATAW Icon = DescribeIcon(Window);
        Icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        Icon.uCallbackMessage = IconMessage;
        Icon.hIcon = Image;
        wcsncpy_s(Icon.szTip, Tooltip.c_str(), _TRUNCATE);
        Shell_NotifyIconW(NIM_ADD, &Icon);
        WindowWithIcon = Window;
    }

    void ToggleConsole()
    {
        if (IsConsoleHidden())
        {
            ShowConsole();
            HasHiddenConsole = false;
        }
        else if (ConsoleCanHide())
            HideConsoleInTray();
    }

    void HideConsoleInTray()
    {
        HideConsole();
        HasHiddenConsole = true;
    }

    void ToggleLowMemory()
    {
        const bool IsWanted = !UsesLowMemory();
        UseLowMemory(IsWanted);
        SaveLowMemory(IsWanted);
    }

    void ShowMenu()
    {
        bool CanHide = ConsoleCanHide();
        bool IsShown = CanHide && !IsConsoleHidden();
        HMENU Menu = CreatePopupMenu();
        AppendMenuW(Menu, MF_STRING | (CanHide ? 0 : MF_GRAYED), ToggleCommand,
                    IsShown ? L"Hide to tray" : L"Show window");
        AppendMenuW(Menu, MF_STRING | (UsesLowMemory() ? MF_CHECKED : 0), LowMemoryCommand, L"Low memory mode");
        AppendMenuW(Menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(Menu, MF_STRING, QuitCommand, L"Quit Astra");
        SetMenuDefaultItem(Menu, ToggleCommand, FALSE);

        POINT Cursor{};
        GetCursorPos(&Cursor);
        SetForegroundWindow(Window);
        TrackPopupMenu(Menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, Cursor.x, Cursor.y, 0, Window, nullptr);
        PostMessageW(Window, WM_NULL, 0, 0);
        DestroyMenu(Menu);
    }

    void Quit()
    {
        if (IsConsoleHidden())
            ShowConsole();
        RemoveIcon();
        ExitProcess(0);
    }

    std::wstring Tooltip;
    std::thread Thread;
    HWND Window = nullptr;
    HICON Image = nullptr;
    const UINT TaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    bool HasHiddenConsole = false;
};

// Starting and stopping

TrayIcon::TrayIcon(const std::string &Tooltip) : Window(std::make_unique<TrayWindow>(Tooltip))
{
    if (Window->Start())
        SetConsoleCtrlHandler(RemoveIconOnExit, TRUE);
    else
        Window.reset();
}

TrayIcon::~TrayIcon()
{
    if (Window)
        SetConsoleCtrlHandler(RemoveIconOnExit, FALSE);
}

std::string TrayIcon::Hint() const
{
    if (!Window)
        return {};
    return ConsoleCanHide() ? "Minimize this window to keep Astra running in the notification area."
                            : "Astra is in the notification area; use its icon to quit.";
}
}
