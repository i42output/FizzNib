// FizzNib - what's shown in the user's language: see res/translations
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <neogfx/neogfx.hpp>
#include <neogfx/app/i18n.hpp>

#include <string>
#include <vector>

namespace fizznib
{
    // the English text, or its translation if there is one: widgets and actions that are given it follow changes of language
    inline neogfx::translatable_string tr(std::string const& aText) { return neogfx::translate(neogfx::string{ aText }); }

    inline std::vector<std::string> tr(std::vector<std::string> aTexts)
    {
        for (auto& t : aTexts) t = tr(t).to_std_string();
        return aTexts;
    }
}
