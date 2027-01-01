// FizzNib - the preferences: neoGFX's settings (settings.xml in the settings folder) and its dialog for them
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "colors.hpp"

#include <fizznib/core/settings.hpp>
#include <fizznib/core/workspace.hpp>

#include <neogfx/app/settings.hpp>

namespace fizznib
{
    enum class dark_mode : std::uint32_t { Manual, System, Schedule };
    enum class key_style : std::uint32_t { Standard, Vim, Emacs };
    enum class sort_order : std::uint32_t { Name, Title, Newest, Oldest };
    enum class reading_formula : std::uint32_t { Fog, ColemanLiau, Automated, Flesch }; // as readability_formula
    inline constexpr char const* timer_sound = ":/fizznib/timer.wav"; // (resources)
    inline constexpr char const* target_sound = ":/fizznib/target.wav";

    class preferences : public neogfx::settings
    {
    public:
        // the first time, those that earlier versions kept with the rest of what's remembered are moved here
        preferences(fs::path const& aFolder, fizznib::settings& aEarlier);
        bool flag(std::string const& aKey) const;
        std::uint32_t number(std::string const& aKey) const;
        std::string text(std::string const& aKey) const;
        template <typename T>
        T choice(std::string const& aKey) const { return setting(neogfx::string{ aKey }).template value<T>(); }
        fs::path path(std::string const& aKey) const;
        neogfx::font_info font() const;
        editor_colors colors(bool aDark) const;
        template <typename T>
        void change(std::string const& aKey, T const& aValue)
        {
            auto& existing = setting(neogfx::string{ aKey });
            if (existing.value() == neolib::setting_value<T>{ aValue }) return;
            static_cast<neolib::i_settings&>(*this).change_setting(existing, aValue);
        }
        void use_colors(editor_colors const& aColors, bool aDark);
        void show(neogfx::i_widget& aParent);
        bool closing() const { return iClosing; } // (what the dialog changed can't be applied until it has gone: its widgets have no window)
        void apply_association(neogfx::i_widget& aParent); // of .md files
    private:
        bool iClosing = false;
    };
}

begin_declare_enum(fizznib::dark_mode)
declare_enum_string_explicit(fizznib::dark_mode, Manual, When I choose)
declare_enum_string_explicit(fizznib::dark_mode, System, With the system)
declare_enum_string_explicit(fizznib::dark_mode, Schedule, At these times)
end_declare_enum(fizznib::dark_mode)

begin_declare_enum(fizznib::key_style)
declare_enum_string(fizznib::key_style, Standard)
declare_enum_string(fizznib::key_style, Vim)
declare_enum_string(fizznib::key_style, Emacs)
end_declare_enum(fizznib::key_style)

begin_declare_enum(fizznib::sort_order)
declare_enum_string_explicit(fizznib::sort_order, Name, File name)
declare_enum_string(fizznib::sort_order, Title)
declare_enum_string_explicit(fizznib::sort_order, Newest, Newest first)
declare_enum_string_explicit(fizznib::sort_order, Oldest, Oldest first)
end_declare_enum(fizznib::sort_order)

begin_declare_enum(fizznib::reading_formula)
declare_enum_string_explicit(fizznib::reading_formula, Fog, Gunning fog)
declare_enum_string_explicit(fizznib::reading_formula, ColemanLiau, Coleman-Liau)
declare_enum_string_explicit(fizznib::reading_formula, Automated, Automated readability index)
declare_enum_string_explicit(fizznib::reading_formula, Flesch, Flesch reading ease)
end_declare_enum(fizznib::reading_formula)
