// FizzNib - an icon in Windows' notification area
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <string>

namespace fizznib
{
    class tray
    {
    public:
        static bool available(); // (not on Linux yet)
        tray(std::string const& aName, std::string const& aOpen, std::string const& aExit); // the menu's two commands
        ~tray();
        tray(tray const&) = delete;
        tray& operator=(tray const&) = delete;
    public:
        std::function<void()> on_open, on_exit;
    private:
        struct native;
        native* iNative = nullptr;
    };
}
