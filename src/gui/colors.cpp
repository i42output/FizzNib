// FizzNib - the editor's colours
// SPDX-License-Identifier: GPL-3.0-or-later
#include "colors.hpp"

#include <algorithm>

namespace fizznib
{
    std::optional<neogfx::color> to_color(std::string const& t)
    {
        if (t.size() != 7 || t[0] != '#' || t.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return {};
        auto const part = [&](std::size_t i) { return static_cast<std::uint8_t>(std::stoul(t.substr(i, 2), nullptr, 16)); };
        return neogfx::color{ part(1), part(3), part(5) };
    }

    std::array<hue_info, static_cast<std::size_t>(hue::Count)> const& hues()
    {
        using c = neogfx::color;
        static std::array<hue_info, static_cast<std::size_t>(hue::Count)> const all{ {
            { "text", "Text", c{ 224, 226, 232 }, c{ 34, 36, 42 } },
            { "heading", "Headings", c{ 242, 178, 102 }, c{ 156, 77, 16 } },
            { "list", "List markers", c{ 242, 178, 102 }, c{ 156, 77, 16 } },
            { "muted", "Markup and comments", c{ 128, 134, 146 }, c{ 128, 128, 136 } },
            { "link", "Links", c{ 116, 178, 250 }, c{ 20, 92, 184 } },
            { "tag", "Tags", c{ 134, 214, 164 }, c{ 24, 118, 70 } },
            { "citation", "Citations, footnotes and math", c{ 212, 158, 240 }, c{ 124, 48, 158 } },
            { "code", "Inline code", c{ 240, 150, 150 }, c{ 168, 36, 52 } },
            { "quote", "Quotes", c{ 168, 184, 204 }, c{ 82, 98, 120 } },
            { "highlight", "Highlight (behind the text)", c{ 98, 84, 24 }, c{ 255, 238, 140 } },
            { "shade", "Code (behind the text)", c{ 46, 49, 58 }, c{ 238, 239, 243 } } } };
        return all;
    }

    theme_info theme_colors(theme aTheme)
    {
        using c = neogfx::color;
        theme_info result;
        for (std::size_t i = 0; i < result.dark.size(); ++i) { result.dark[i] = hues()[i].dark; result.light[i] = hues()[i].light; }
        auto const set = [](editor_colors& aColors, std::initializer_list<c> aNew) { std::copy(aNew.begin(), aNew.end(), aColors.begin()); }; // in hue's order
        switch (aTheme)
        {
        case theme::Standard:
            break;
        case theme::Slate:
            set(result.dark, { c{ 216, 224, 236 }, c{ 120, 190, 250 }, c{ 120, 190, 250 }, c{ 116, 130, 150 }, c{ 96, 208, 224 }, c{ 150, 206, 180 }, c{ 186, 170, 246 }, c{ 244, 170, 140 }, c{ 158, 178, 206 }, c{ 60, 84, 120 }, c{ 40, 50, 66 } });
            set(result.light, { c{ 30, 40, 56 }, c{ 24, 88, 160 }, c{ 24, 88, 160 }, c{ 116, 126, 142 }, c{ 0, 112, 136 }, c{ 30, 114, 84 }, c{ 96, 70, 176 }, c{ 170, 70, 30 }, c{ 74, 94, 124 }, c{ 196, 222, 255 }, c{ 232, 238, 246 } });
            result.darkWindow = c{ 38, 46, 60 };
            result.lightWindow = c{ 222, 230, 240 };
            break;
        case theme::Moss:
            set(result.dark, { c{ 220, 228, 214 }, c{ 162, 210, 116 }, c{ 162, 210, 116 }, c{ 124, 138, 118 }, c{ 110, 202, 178 }, c{ 224, 200, 110 }, c{ 200, 170, 220 }, c{ 236, 160, 120 }, c{ 168, 190, 160 }, c{ 86, 96, 36 }, c{ 44, 54, 42 } });
            set(result.light, { c{ 34, 44, 32 }, c{ 60, 108, 24 }, c{ 60, 108, 24 }, c{ 118, 130, 112 }, c{ 10, 112, 92 }, c{ 134, 100, 10 }, c{ 118, 62, 146 }, c{ 166, 70, 24 }, c{ 82, 106, 76 }, c{ 226, 240, 150 }, c{ 234, 241, 230 } });
            result.darkWindow = c{ 42, 52, 42 };
            result.lightWindow = c{ 224, 234, 218 };
            break;
        case theme::Plum:
            set(result.dark, { c{ 232, 222, 236 }, c{ 240, 150, 200 }, c{ 240, 150, 200 }, c{ 146, 128, 150 }, c{ 160, 180, 255 }, c{ 150, 214, 170 }, c{ 240, 196, 120 }, c{ 250, 160, 150 }, c{ 194, 174, 206 }, c{ 104, 60, 100 }, c{ 58, 46, 62 } });
            set(result.light, { c{ 50, 32, 54 }, c{ 150, 32, 108 }, c{ 150, 32, 108 }, c{ 136, 120, 140 }, c{ 60, 76, 190 }, c{ 24, 118, 70 }, c{ 140, 90, 0 }, c{ 176, 40, 40 }, c{ 108, 84, 120 }, c{ 252, 216, 244 }, c{ 243, 235, 245 } });
            result.darkWindow = c{ 54, 42, 58 };
            result.lightWindow = c{ 238, 226, 240 };
            break;
        case theme::Paper:
            set(result.dark, { c{ 230, 218, 196 }, c{ 226, 170, 100 }, c{ 226, 170, 100 }, c{ 148, 134, 112 }, c{ 140, 190, 210 }, c{ 176, 196, 120 }, c{ 214, 160, 190 }, c{ 230, 150, 120 }, c{ 196, 180, 150 }, c{ 100, 78, 30 }, c{ 60, 52, 42 } });
            set(result.light, { c{ 62, 48, 34 }, c{ 140, 62, 20 }, c{ 140, 62, 20 }, c{ 146, 130, 110 }, c{ 30, 94, 124 }, c{ 92, 110, 30 }, c{ 126, 50, 98 }, c{ 160, 50, 30 }, c{ 112, 92, 66 }, c{ 255, 228, 140 }, c{ 236, 225, 203 } });
            result.darkWindow = c{ 56, 48, 38 };
            result.lightWindow = c{ 240, 230, 210 };
            break;
        case theme::Contrast:
            set(result.dark, { c{ 255, 255, 255 }, c{ 255, 224, 64 }, c{ 255, 224, 64 }, c{ 190, 190, 190 }, c{ 100, 210, 255 }, c{ 120, 255, 140 }, c{ 255, 170, 255 }, c{ 255, 170, 130 }, c{ 220, 230, 255 }, c{ 110, 90, 0 }, c{ 40, 40, 40 } });
            set(result.light, { c{ 0, 0, 0 }, c{ 120, 40, 0 }, c{ 120, 40, 0 }, c{ 80, 80, 80 }, c{ 0, 50, 160 }, c{ 0, 80, 30 }, c{ 100, 0, 130 }, c{ 150, 0, 20 }, c{ 40, 50, 80 }, c{ 255, 240, 90 }, c{ 235, 235, 235 } });
            result.darkWindow = c{ 0, 0, 0 };
            result.lightWindow = c{ 255, 255, 255 };
            break;
        }
        return result;
    }
}
