// FizzNib - the preferences
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fizz.hpp"
#include "i18n.hpp"
#include "preferences.hpp"

#include <fizznib/core/open_with.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/gui/dialog/settings_dialog.hpp>

namespace fizznib
{
    namespace ng = neogfx;
    using namespace neolib::string_literals;

    namespace
    {
        ng::string long_text(std::string const& aLabel) { return ng::string{ tr(aLabel).to_std_string() + "\n%?" + std::string(40, 'n') + "%" }; }

        std::string color_key(std::size_t aHue, bool aDark) { return std::string{ aDark ? "colors.dark." : "colors.light." } + hues()[aHue].setting; }

        ng::font_info standard_font()
        {
            return ng::font_info{ ng::string{ ng::service<ng::i_app>().current_style().font_info().family_name() }, ng::font_style::Normal, 12.0 };
        }
    }

    preferences::preferences(fs::path const& aFolder, fizznib::settings& aEarlier) :
        ng::settings{ "settings.xml" }
    {
        std::error_code ec;
        bool const first = !fs::exists(aFolder / "settings.xml", ec);

        register_category("general"_s, tr("General"));
        register_group("general.appearance"_s, tr("Appearance"));
        register_setting<bool>("general.appearance.dark"_s, true, tr("Dark mode: %?%"));
        register_setting<dark_mode>("general.appearance.dark_when"_s, dark_mode::Manual, tr("Change to and from dark mode: %?%"));
        register_setting<ng::string>("general.appearance.dark_from"_s, "20:00"_s, tr("Dark from: %?nnnnnnn%  until: %general.appearance.dark_until:?nnnnnnn%"));
        register_setting<ng::string>("general.appearance.dark_until"_s, "07:00"_s);
        register_setting<theme>("general.appearance.theme"_s, theme::Standard, tr("Theme (choosing one changes all of the colours): %?%"));
        register_setting<bool>("general.appearance.toolbar"_s, true, tr("Toolbar: %?%"));
        register_setting<ng::string>("general.appearance.toolbar_without"_s, ""_s, long_text("Toolbar buttons to leave out (such as: footnote, table):"));
        register_setting<bool>("general.appearance.line_numbers"_s, false, tr("Line numbers: %?%"));
        register_group("general.files"_s, tr("Files"));
        register_setting<bool>("general.files.autosave"_s, true, tr("Save changes automatically: %?% after %general.files.autosave_delay:?% seconds without an edit"));
        register_setting<std::uint32_t>("general.files.autosave_delay"_s, 10u, ng::setting_constraints<std::uint32_t>{ false, false, 1u, 600u, 1u });
        register_setting<sort_order>("general.files.sort"_s, sort_order::Name, tr("Sort files by: %?%   folders among them: %general.files.mix_folders:?%"));
        register_setting<bool>("general.files.mix_folders"_s, false);
        register_setting<bool>("general.files.show_titles"_s, true, tr("Show documents' titles rather than their file names: %?%"));
        register_setting<ng::string>("general.files.images_folder"_s, "assets"_s, long_text("Folder for pasted images (empty: the document's own):"));
        register_setting<ng::string>("general.files.new_name"_s, "%id"_s, long_text("New files' names (%%id %%title %%Y %%M %%D %%h %%m %%s):"));
        register_setting<bool>("general.files.external_pdfs"_s, false, tr("Open PDFs with an external viewer: %?%"));
#ifdef _WIN32
        register_setting<bool>("general.files.open_markdown"_s, false, tr("Open .md files with FizzNib: %?%"));
        register_setting<bool>("general.files.tray"_s, false, tr("Keep running, with an icon in the notification area, when the last window is closed: %?%"));
#endif
        register_group("general.updates"_s, tr("New Versions"));
        register_setting<bool>("general.updates.look"_s, false, tr("Look for new versions once a day (this asks GitHub): %?%"));

        register_category("editor"_s, tr("Editor"));
        register_group("editor.text"_s, tr("Text"));
        register_setting<ng::font_info>("editor.text.font"_s, standard_font(), tr("Font: %?%"));
        register_setting<bool>("editor.text.whitespace"_s, false, tr("Show spaces and tabs: %?%"));
        register_setting<bool>("editor.text.typewriter"_s, false, tr("Keep the line that you're typing on in the middle: %?%"));
        register_setting<bool>("editor.text.previews"_s, true, tr("Show images, math and links in the text as they'll read, except where you're typing: %?%"));
        register_setting<bool>("editor.text.tools"_s, false, tr("Show a formatting toolbar beside what you select with the mouse: %?%"));
        register_setting<key_style>("editor.text.keys"_s, key_style::Standard, tr("Keys: %?%"));
        register_group("editor.writing"_s, tr("Writing"));
        register_setting<bool>("editor.writing.brackets"_s, true, tr("Close brackets and quotes as you type them: %?%"));
        register_setting<bool>("editor.writing.problems"_s, false, tr("Look for mistakes in the Markdown and front matter: %?%"));
        register_setting<bool>("editor.writing.readability"_s, false, tr("Show how hard each sentence is to read: %?%  by %editor.writing.readability_formula:?%"));
        register_setting<reading_formula>("editor.writing.readability_formula"_s, reading_formula::Fog);
        register_setting<bool>("editor.writing.autocorrect"_s, true, tr("Correct arrows, dashes and ellipses as you type: %?%"));
        register_setting<ng::string>("editor.writing.quotes"_s, "\xE2\x80\x9C\xE2\x80\x9D\xE2\x80\x98\xE2\x80\x99"_s,
            tr("Quotation marks (four: double, then single; empty: straight): %?nnnnnnnn%"));
        register_setting<fs::path>("editor.writing.dictionary"_s, fs::path{}, long_text("Dictionary (a Hunspell .dic file):"));
        register_setting<ng::string>("editor.writing.grammar_server"_s, ""_s, long_text("LanguageTool server, which is sent what you check the grammar of:"));
        register_setting<ng::string>("editor.writing.grammar_language"_s, "auto"_s, tr("Its language (auto, en-GB, de-DE...): %?nnnnnnnn%"));

        register_group("editor.timer"_s, tr("Timer"));
        register_setting<std::uint32_t>("editor.timer.work"_s, 25u, ng::setting_constraints<std::uint32_t>{ false, false, 1u, 600u, 1u }, tr("Work for %?% minutes"));
        register_setting<std::uint32_t>("editor.timer.short_break"_s, 5u, ng::setting_constraints<std::uint32_t>{ false, false, 1u, 600u, 1u }, tr("Then take a break of %?% minutes"));
        register_setting<std::uint32_t>("editor.timer.long_break"_s, 20u, ng::setting_constraints<std::uint32_t>{ false, false, 1u, 600u, 1u }, tr("Every fourth break lasts %?% minutes"));
        register_setting<bool>("editor.timer.sound"_s, false, tr("Beep like an alarm clock when the timer reaches zero: %?%"));
        register_setting<fs::path>("editor.timer.sound_file"_s, fs::path{ timer_sound }, long_text("The timer's sound (a .wav, .mp3 or .flac file):"));
        register_setting<bool>("editor.timer.pop"_s, false, tr("Pop like a bottle being opened when a target is reached: %?%"));
        register_setting<fs::path>("editor.timer.pop_file"_s, fs::path{ target_sound }, long_text("The target's sound (a .wav, .mp3 or .flac file):"));
        register_setting<bool>("editor.timer.fizz"_s, true, tr("Fizz while I'm typing, if the timer is running or there's a target: %?%"));
        register_setting<ng::color>("editor.timer.fizz_color"_s, accent_color(), tr("Colour of the bubbles: %?%"));

        register_category("colors"_s, tr("Colours"));
        register_group("colors.dark"_s, tr("Dark Mode"));
        register_group("colors.light"_s, tr("Light Mode"));
        for (bool dark : { true, false })
            for (std::size_t i = 0; i < hues().size(); ++i)
                register_setting<ng::color>(ng::string{ color_key(i, dark) }, dark ? hues()[i].dark : hues()[i].light, ng::string{ tr(hues()[i].label).to_std_string() + ": %?%" });

        register_category("export"_s, tr("Export"));
        register_group("export.documents"_s, tr("Documents"));
        register_setting<bool>("export.documents.strip_tags"_s, false, tr("Leave tags out: %?%"));
        register_setting<bool>("export.documents.strip_links"_s, false, tr("Turn [[links]] into plain text: %?%"));
        register_setting<bool>("export.documents.open"_s, true, tr("Open files once they are exported: %?%"));
        register_group("export.programs"_s, tr("Pandoc and References"));
        register_setting<fs::path>("export.programs.pandoc"_s, fs::path{ "pandoc" }, long_text("Pandoc:"));
        register_setting<fs::path>("export.programs.bibliography"_s, fs::path{}, long_text("Bibliography (.bib or CSL .json):"));
        register_setting<fs::path>("export.programs.csl"_s, fs::path{}, long_text("Citation style (.csl):"));

        if (!first) return;
        for (auto const& [earlier, key] : std::initializer_list<std::pair<char const*, char const*>>{
            { "dark", "general.appearance.dark" }, { "line-numbers", "general.appearance.line_numbers" }, { "autosave", "general.files.autosave" },
            { "autocorrect", "editor.writing.autocorrect" }, { "strip-tags", "export.documents.strip_tags" },
            { "strip-links", "export.documents.strip_links" }, { "open-exports", "export.documents.open" } })
            if (auto const v = aEarlier.get(earlier); !v.empty()) change(key, v == "true");
        for (auto const& [earlier, key] : std::initializer_list<std::pair<char const*, char const*>>{
            { "dictionary", "editor.writing.dictionary" }, { "pandoc", "export.programs.pandoc" }, { "bibliography", "export.programs.bibliography" }, { "csl", "export.programs.csl" } })
            if (auto const v = aEarlier.get(earlier); !v.empty()) change(key, path_from_utf8(v));
        if (auto const v = aEarlier.get("new-name"); !v.empty()) change("general.files.new_name", ng::string{ v });
        if (!aEarlier.get_all("quotes").empty()) change("editor.writing.quotes", ng::string{ aEarlier.get("quotes") });
        auto chosen = standard_font();
        if (auto const family = aEarlier.get("font"); !family.empty()) chosen = ng::font_info{ ng::string{ family }, ng::font_style::Normal, chosen.size() };
        try { if (auto const size = std::stod(aEarlier.get("font-size")); size >= 6.0 && size <= 96.0) chosen.set_size(size); } catch (std::exception const&) {}
        change("editor.text.font", chosen);
        for (bool dark : { true, false })
            for (std::size_t i = 0; i < hues().size(); ++i)
                if (auto const c = to_color(aEarlier.get(std::string{ dark ? "color-dark-" : "color-light-" } + hues()[i].setting))) change(color_key(i, dark), *c);
        save();
    }

    bool preferences::flag(std::string const& aKey) const { return setting(ng::string{ aKey }).value<bool>(); }

    std::uint32_t preferences::number(std::string const& aKey) const { return setting(ng::string{ aKey }).value<std::uint32_t>(); }

    std::string preferences::text(std::string const& aKey) const { return setting(ng::string{ aKey }).value<ng::string>().to_std_string(); }

    fs::path preferences::path(std::string const& aKey) const { return setting(ng::string{ aKey }).value<fs::path>(); }

    ng::font_info preferences::font() const { return setting("editor.text.font"_s).value<ng::font_info>(); }

    editor_colors preferences::colors(bool aDark) const
    {
        editor_colors result;
        for (std::size_t i = 0; i < result.size(); ++i) result[i] = setting(ng::string{ color_key(i, aDark) }).value<ng::color>();
        return result;
    }

    void preferences::use_colors(editor_colors const& aColors, bool aDark)
    {
        for (std::size_t i = 0; i < aColors.size(); ++i) change(color_key(i, aDark), aColors[i]);
    }

    void preferences::show(ng::i_widget& aParent)
    {
#ifdef _WIN32
        change("general.files.open_markdown", opens_markdown()); // (it may have been changed in Windows' settings)
#endif
        {
            ng::settings_dialog dialog{ aParent, *this, {}, {}, { "colors.dark", "colors.light" } };
            dialog.set_title_text(tr("Preferences"));
            dialog.button_box().add_button(ng::standard_button::Reset, ng::button_role::Action, tr("Standard Colours"));
            ng::sink events;
            events += dialog.button_box().Clicked([this](ng::standard_button aButton)
                {
                    if (aButton != ng::standard_button::Reset) return;
                    // (the theme's)
                    auto const colors = theme_colors(setting("general.appearance.theme"_s).value<theme>(true));
                    for (bool dark : { true, false })
                        for (std::size_t i = 0; i < hues().size(); ++i)
                            setting(ng::string{ color_key(i, dark) }).set_value((dark ? colors.dark : colors.light)[i]);
                });
            events += dialog.HaveResult([this](ng::dialog_result) { iClosing = true; });
            dialog.exec();
        }
        iClosing = false;
    }

    void preferences::apply_association([[maybe_unused]] ng::i_widget& aParent)
    {
#ifdef _WIN32
        bool const wanted = flag("general.files.open_markdown");
        if (wanted == opens_markdown()) return;
        try
        {
            open_markdown(wanted);
            if (opens_markdown() == wanted) return;
            change("general.files.open_markdown", !wanted);
            ng::message_box::information(aParent, tr("Open .md files"), tr(wanted ?
                "Windows only lets you change this. In the settings that open next, choose FizzNib for .md files." :
                "Windows only lets you change this. In the settings that open next, choose another app for .md files."));
            ask_windows();
        }
        catch (std::exception const& e) { ng::message_box::error(aParent, "FizzNib", ng::string{ e.what() }); }
#endif
    }
}
