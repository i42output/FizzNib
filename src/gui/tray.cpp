// FizzNib - an icon in Windows' notification area
// SPDX-License-Identifier: GPL-3.0-or-later
#include "tray.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <stdexcept>

namespace fizznib
{
    struct tray::native
    {
        static constexpr UINT Message = WM_APP + 1;
        static constexpr UINT_PTR Open = 1, Exit = 2;

        tray& owner;
        HWND window = nullptr; // never shown: it's told what's done to the icon
        NOTIFYICONDATAW icon{};
        std::wstring open, exit;
        UINT restarted = ::RegisterWindowMessageW(L"TaskbarCreated"); // Explorer has been started again, and has forgotten the icon

        static std::wstring wide(std::string const& aText)
        {
            std::wstring r(static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), nullptr, 0)), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, aText.data(), static_cast<int>(aText.size()), r.data(), static_cast<int>(r.size()));
            return r;
        }

        native(tray& aOwner, std::string const& aName, std::string const& aOpen, std::string const& aExit) : owner{ aOwner }, open{ wide(aOpen) }, exit{ wide(aExit) }
        {
            auto const module = ::GetModuleHandleW(nullptr);
            WNDCLASSW c{};
            c.lpfnWndProc = &native::procedure;
            c.hInstance = module;
            c.lpszClassName = L"FizzNib.Tray";
            ::RegisterClassW(&c); // (it may have been already)
            // (not a message-only window, which isn't told of Explorer's restart)
            window = ::CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"FizzNib", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, module, nullptr);
            if (window == nullptr) throw std::runtime_error{ "The notification area's icon couldn't be made" };
            ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            icon.cbSize = sizeof icon;
            icon.hWnd = window;
            icon.uID = 1;
            icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
            icon.uCallbackMessage = Message;
            icon.hIcon = static_cast<HICON>(::LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_SHARED));
            auto const name = wide(aName);
            std::copy_n(name.begin(), std::min(name.size(), std::size(icon.szTip) - 1), icon.szTip);
            ::Shell_NotifyIconW(NIM_ADD, &icon);
        }

        ~native()
        {
            ::Shell_NotifyIconW(NIM_DELETE, &icon);
            ::DestroyWindow(window);
        }

        static LRESULT CALLBACK procedure(HWND aWindow, UINT aMessage, WPARAM aWord, LPARAM aLong)
        {
            auto const self = reinterpret_cast<native*>(::GetWindowLongPtrW(aWindow, GWLP_USERDATA));
            if (self != nullptr)
            {
                if (aMessage == self->restarted) ::Shell_NotifyIconW(NIM_ADD, &self->icon);
                else if (aMessage == Message)
                {
                    if (LOWORD(aLong) == WM_LBUTTONUP) { if (self->owner.on_open) self->owner.on_open(); }
                    else if (LOWORD(aLong) == WM_RBUTTONUP) self->menu();
                    return 0;
                }
            }
            return ::DefWindowProcW(aWindow, aMessage, aWord, aLong);
        }

        void menu()
        {
            auto const items = ::CreatePopupMenu();
            ::AppendMenuW(items, MF_STRING, Open, open.c_str());
            ::AppendMenuW(items, MF_SEPARATOR, 0, nullptr);
            ::AppendMenuW(items, MF_STRING, Exit, exit.c_str());
            ::SetMenuDefaultItem(items, static_cast<UINT>(Open), FALSE);
            POINT at{};
            ::GetCursorPos(&at);
            ::SetForegroundWindow(window); // (or the menu wouldn't go away when something else is clicked)
            auto const chosen = ::TrackPopupMenu(items, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, 0, window, nullptr);
            ::DestroyMenu(items);
            // (a copy: it may be the end of this)
            if (auto const f = chosen == static_cast<int>(Open) ? owner.on_open : chosen == static_cast<int>(Exit) ? owner.on_exit : std::function<void()>{}) f();
        }
    };

    bool tray::available() { return true; }
    tray::tray(std::string const& aName, std::string const& aOpen, std::string const& aExit) : iNative{ new native{ *this, aName, aOpen, aExit } } {}
    tray::~tray() { delete iNative; }
}
#else
namespace fizznib
{
    struct tray::native {};
    bool tray::available() { return false; }
    tray::tray(std::string const&, std::string const&, std::string const&) {}
    tray::~tray() = default;
}
#endif
