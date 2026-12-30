// FizzNib - the editor's colours
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <neogfx/neogfx.hpp>
#include <neogfx/gfx/color.hpp>
#include <neolib/core/i_enum.hpp>

#include <array>
#include <optional>
#include <string>

namespace fizznib
{
    enum class hue : std::uint32_t { Text, Heading, ListMarker, Muted, Link, Tag, Citation, Code, Quote, Highlight, Shade, Count };

    struct hue_info
    {
        char const* setting; // colors.dark.<this> and colors.light.<this>
        char const* label;
        neogfx::color dark;
        neogfx::color light;
    };
    std::array<hue_info, static_cast<std::size_t>(hue::Count)> const& hues(); // with the standard colours

    using editor_colors = std::array<neogfx::color, static_cast<std::size_t>(hue::Count)>;

    enum class theme : std::uint32_t { Standard, Slate, Moss, Plum, Paper, Contrast };
    struct theme_info
    {
        editor_colors dark;
        editor_colors light;
        std::optional<neogfx::color> darkWindow; // the user interface's (none: neoGFX's)
        std::optional<neogfx::color> lightWindow;
    };
    theme_info theme_colors(theme aTheme);

    std::optional<neogfx::color> to_color(std::string const& aText); // #RRGGBB
}

begin_declare_enum(fizznib::theme)
declare_enum_string(fizznib::theme, Standard)
declare_enum_string(fizznib::theme, Slate)
declare_enum_string(fizznib::theme, Moss)
declare_enum_string(fizznib::theme, Plum)
declare_enum_string(fizznib::theme, Paper)
declare_enum_string_explicit(fizznib::theme, Contrast, High Contrast)
end_declare_enum(fizznib::theme)
