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

    // likewise, with values in place of {1}, {2}...
    inline std::string say(std::string const& aText, std::vector<std::string> const& aValues = {})
    {
        auto const text = tr(aText).to_std_string();
        std::string result;
        for (std::size_t i = 0; i < text.size(); ++i)
            if (text[i] == '{' && i + 2 < text.size() && text[i + 2] == '}' && text[i + 1] > '0' && static_cast<std::size_t>(text[i + 1] - '0') <= aValues.size())
            {
                result += aValues[static_cast<std::size_t>(text[i + 1] - '1')];
                i += 2;
            }
            else
                result += text[i];
        return result;
    }

    inline std::vector<std::string> tr(std::vector<std::string> aTexts)
    {
        for (auto& t : aTexts) t = tr(t).to_std_string();
        return aTexts;
    }
}
