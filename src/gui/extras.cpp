// FizzNib - the main window's lesser commands: lists to choose from, files that the user makes for the program to use, and what's done outside it
// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph_view.hpp"
#include "main_window.hpp"

#include <fizznib/core/package.hpp>

#include <neogfx/app/file_dialog.hpp>
#include <neogfx/app/i_clipboard.hpp>
#include <neogfx/gui/dialog/color_dialog.hpp>
#include <neogfx/gui/dialog/dialog.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/gui/window/context_menu.hpp>

#include <algorithm>
#include <ctime>
#include <set>

namespace fizznib
{
    namespace
    {
        std::string plain_name(std::string const& aCommand) // without the & and ...
        {
            std::string r;
            for (char c : aCommand) if (c != '&') r += c;
            if (r.ends_with("...")) r.resize(r.size() - 3);
            return r;
        }

        // a mistake in the Markdown (or in the grammar, which LanguageTool describes in its own words), in the user's language
        std::string shown_problem(std::string const& aMessage)
        {
            for (std::string const start : { "There is no footnote ", "There is already a footnote ", "This document's other lists use " })
                if (aMessage.starts_with(start)) return say(start + "{1}", { aMessage.substr(start.size()) });
            static std::string const heading = "This heading is ", below = " levels below the one before";
            if (aMessage.starts_with(heading) && aMessage.ends_with(below))
                return say(heading + "{1}" + below, { aMessage.substr(heading.size(), aMessage.size() - heading.size() - below.size()) });
            return say(aMessage);
        }

        std::string shown_name(std::string const& aCommand) // likewise, in the user's language (where & may be in brackets after it: "(&F)")
        {
            auto r = tr(aCommand).to_std_string();
            if (auto const at = r.find("(&"); at != std::string::npos && r.find(')', at) == at + 3) r.erase(at, 4);
            return plain_name(r);
        }

        int minutes_now()
        {
            auto const now = std::time(nullptr);
            std::tm t{};
#ifdef _WIN32
            ::localtime_s(&t, &now);
#else
            ::localtime_r(&now, &t);
#endif
            return t.tm_hour * 60 + t.tm_min;
        }

        struct asset_kind { char const* title; char const* folder; char const* extension; char const* what; char const* starter; };
        constexpr asset_kind Templates{ "Templates", "templates", ".md", "template",
            "---\ntitle: ${1:Title}\ndate: $CURRENT_YEAR-$CURRENT_MONTH-$CURRENT_DATE\nid: $ZKN_ID\n---\n\n# ${2:Heading}\n\n$0\n" };
        constexpr asset_kind Snippets{ "Snippets", "snippets", ".txt", "snippet", "${1:First} and ${2:second}: Tab goes from one to the next.$0\n" };
        constexpr asset_kind Profiles{ "Export Profiles", "profiles", ".yaml", "export profile",
            "# A Pandoc defaults file: https://pandoc.org/MANUAL.html#defaults-files\nto: html\nstandalone: true\ntable-of-contents: true\nnumber-sections: true\n" };
        constexpr asset_kind Commands{ "Commands", "commands", ".txt", "command", "pandoc \"{file}\" -o \"{folder}/{name}.html\"\n" };
        constexpr asset_kind Kinds[]{ Templates, Snippets, Profiles, Commands };

        std::vector<fs::path> assets(fs::path const& aFolder)
        {
            std::vector<fs::path> result;
            std::error_code ec;
            for (fs::directory_iterator i{ aFolder, ec }, end; !ec && i != end; i.increment(ec))
                if (std::error_code ignored; i->is_regular_file(ignored)) result.push_back(i->path());
            std::sort(result.begin(), result.end());
            return result;
        }
    }

    // --- choosing

    std::optional<std::size_t> main_window::choose(std::string const& aTitle, std::vector<std::string> const& aItems, std::string const& aHint)
    {
        if (aItems.empty()) return {};
        std::optional<std::size_t> chosen;
        ng::dialog dialog{ top(), tr(aTitle), ng::window_style::DefaultDialog | ng::window_style::Modal | ng::window_style::Resize };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 12.0_dip });
        dialog.set_minimum_size(ng::size{ 560.0_dip, 380.0_dip });
        ng::vertical_layout layout{ dialog.client_layout() };
        layout.set_size_policy(ng::size_constraint::Expanding);
        std::optional<ng::label> hint;
        if (!aHint.empty())
        {
            auto text = tr(aHint).to_std_string();
            for (auto at = text.find(". "); at != std::string::npos; at = text.find(". ", at + 1)) text[at + 1] = '\n'; // (a sentence on each line)
            hint.emplace(layout, ng::string{ text });
        }
        ng::line_edit filter{ layout };
        list_panel list{ layout };
        std::optional<std::size_t> first;
        auto const fill = [&]
        {
            auto const wanted = to_lower(trim(filter.text().to_std_string()));
            std::vector<list_entry> entries;
            first.reset();
            for (std::size_t i = 0; i < aItems.size(); ++i)
                if (to_lower(aItems[i]).find(wanted) != std::string::npos)
                {
                    if (!first) first = i;
                    entries.push_back({ aItems[i], [&chosen, &dialog, i] { chosen = i; dialog.accept(); }, {} });
                }
            if (entries.empty()) entries.push_back({ tr("Nothing like that").to_std_string(), {}, {} });
            list.set_entries(std::move(entries));
        };
        fill();
        ng::sink events;
        events += filter.TextChanged([&] { fill(); });
        filter.set_focus_policy(filter.focus_policy() | ng::focus_policy::ConsumeReturnKey);
        events += filter.CanAcceptText([](ng::i_string const&, bool& aCan) { aCan = true; });
        events += filter.AcceptText([&](ng::i_string const&) { if (first) { chosen = first; dialog.accept(); } });
        dialog.button_box().add_button(ng::standard_button::Cancel);
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        filter.set_focus();
        return dialog.exec() == ng::dialog_result::Accepted ? chosen : std::nullopt;
    }

    void main_window::show_text(std::string const& aTitle, std::string const& aText)
    {
        ng::dialog dialog{ top(), tr(aTitle), ng::window_style::DefaultDialog | ng::window_style::Modal | ng::window_style::Resize };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 12.0_dip });
        dialog.set_minimum_size(ng::size{ 640.0_dip, 420.0_dip });
        ng::vertical_layout layout{ dialog.client_layout() };
        layout.set_size_policy(ng::size_constraint::Expanding);
        ng::text_edit text{ layout };
        text.set_size_policy(ng::size_constraint::Expanding);
        text.set_text(aText);
        text.set_read_only();
        dialog.button_box().add_button(ng::standard_button::Close);
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        dialog.exec();
    }

    void main_window::show_menu(ng::point const& aWhere, std::vector<std::pair<std::string, std::function<void()>>> const& aItems)
    {
        std::function<void()> chosen;
        ng::context_menu menu{ *this, aWhere };
        std::vector<std::unique_ptr<ng::action>> actions;
        for (auto const& [text, f] : aItems)
        {
            if (text.empty()) { menu.menu().add_separator(); continue; }
            actions.push_back(std::make_unique<ng::action>(tr(text)));
            actions.back()->Triggered([&chosen, &f] { chosen = f; });
            menu.menu().add_action(*actions.back());
        }
        menu.exec();
        if (chosen) later(chosen);
    }

    // --- what has happened

    void main_window::tell(std::string const& aText)
    {
        iStatus.set_message(tr(aText));
        note(say(aText));
    }

    void main_window::note(std::string const& aText)
    {
        auto const id = make_id();
        iSession.happened.push_back(id.substr(0, 4) + "-" + id.substr(4, 2) + "-" + id.substr(6, 2) + " " + id.substr(8, 2) + ":" + id.substr(10, 2) + ":" + id.substr(12, 2) + "  " + aText);
        if (iSession.happened.size() > 2000) iSession.happened.erase(iSession.happened.begin(), iSession.happened.begin() + 500);
    }

    void main_window::show_log()
    {
        std::string text;
        for (auto const& line : iSession.happened) text += line + "\n";
        show_text("Log", text.empty() ? tr("Nothing has happened yet.").to_std_string() : text);
    }

    // --- commands and their shortcuts

    std::string main_window::shortcut(std::string const& aCommand, std::string const& aStandard) const
    {
        for (auto const& s : iSettings.get_all("shortcut"))
            if (auto const bar = s.find('|'); bar != std::string::npos && s.substr(0, bar) == plain_name(aCommand)) return s.substr(bar + 1);
        return aStandard;
    }

    void main_window::run_a_command()
    {
        std::vector<std::string> names, keys;
        for (auto const& c : iCommands)
        {
            if (!c.second.action->is_enabled()) continue;
            names.push_back(c.first);
            auto const now = shortcut(c.first, c.second.standard);
            keys.push_back(shown_name(c.first) + (now.empty() ? "" : "    " + now));
        }
        if (auto const i = choose("Commands", keys)) later(iCommands.at(names[*i]).function);
    }

    void main_window::change_shortcuts()
    {
        for (;;)
        {
            std::vector<std::string> names, lines;
            for (auto const& c : iCommands)
            {
                names.push_back(c.first);
                auto const now = shortcut(c.first, c.second.standard);
                lines.push_back(shown_name(c.first) + "    " + (now.empty() ? say("(none)") : now) + (now == c.second.standard ? "" : "    " + say("changed")));
            }
            auto const i = choose("Shortcuts", lines, "Choose a command to change its shortcut");
            if (!i) return;
            auto const& name = names[*i];
            auto const& standard = iCommands.at(name).standard;
            auto const old = shortcut(name, standard);
            auto const typed = ask("Shortcut", shown_name(name) + "\n\n" + say("The keys, such as Ctrl+Shift+K or F9; \"none\" for no shortcut, or \"standard\" for {1}", { standard.empty() ? "none" : standard }), old.empty() ? "none" : old);
            if (!typed) continue;
            auto const now = *typed == "none" ? std::string{} : *typed == "standard" ? standard : *typed;
            if (now == old) continue;
            try { if (!now.empty()) (void)ng::key_sequence{ ng::string{ now } }; }
            catch (std::exception const&) { error(say("There are no such keys as {1}", { now })); continue; }
            auto const taken = std::find_if(iCommands.begin(), iCommands.end(), [&](auto const& c) { return !now.empty() && c.first != name && to_lower(shortcut(c.first, c.second.standard)) == to_lower(now); });
            if (taken != iCommands.end() && ng::message_box::question(top(), tr("Shortcut"), ng::string{ say("{1} is for {2}. Use it for {3} instead?", { now, shown_name(taken->first), shown_name(name) }) }) != ng::standard_button::Yes) continue;
            auto all = iSettings.get_all("shortcut");
            auto const change = [&](std::string const& aName, std::string const& aKeys, std::string const& aStandard)
            {
                std::erase_if(all, [&](std::string const& s) { return s.starts_with(plain_name(aName) + "|"); });
                if (aKeys != aStandard) all.push_back(plain_name(aName) + "|" + aKeys);
            };
            change(name, now, standard);
            if (taken != iCommands.end()) change(taken->first, {}, taken->second.standard);
            iSettings.set_all("shortcut", all);
            remember();
            for (auto const& w : iSession.windows)
                for (auto& c : w->iCommands)
                    if (auto const keys = w->shortcut(c.first, c.second.standard); keys.empty()) c.second.action->set_shortcut(ng::optional_key_sequence{});
                    else c.second.action->set_shortcut(ng::string{ keys });
        }
    }

    // --- documents

    void main_window::remember_recent(fs::path const& aPath)
    {
        auto recent = iSettings.get_all("recent");
        auto const path = path_to_utf8(aPath);
        if (!recent.empty() && recent.front() == path) return;
        std::erase(recent, path);
        recent.insert(recent.begin(), path);
        if (recent.size() > 50) recent.resize(50);
        iSettings.set_all("recent", recent);
    }

    void main_window::open_recent()
    {
        std::vector<std::string> paths, names;
        std::error_code ec;
        for (auto const& p : iSettings.get_all("recent"))
            if (auto const path = path_from_utf8(p); fs::exists(path, ec)) { paths.push_back(p); names.push_back(path_to_utf8(path.filename()) + "    " + path_to_utf8(path.parent_path())); }
        if (paths.empty()) { tell("No documents have been opened yet"); return; }
        names.push_back(say("(Forget all of these)"));
        auto const i = choose("Recent Documents", names);
        if (!i) return;
        if (*i == paths.size()) { iSettings.set_all("recent", {}); remember(); }
        else open(path_from_utf8(paths[*i]));
    }

    fs::path main_window::current_folder()
    {
        if (auto const d = current()) return d->view.path().parent_path();
        return iWorkspace.folders().empty() ? fs::path{} : iWorkspace.folders().front();
    }

    void main_window::new_from_template()
    {
        auto const folder = current_folder();
        if (folder.empty()) { error("Open a workspace first, for the note to go in."); return; }
        auto const files = assets(settings_folder() / Templates.folder);
        if (files.empty())
        {
            if (ng::message_box::question(top(), tr("Templates"), tr("There are no templates yet. Make one?")) == ng::standard_button::Yes) edit_assets();
            return;
        }
        std::vector<std::string> names;
        for (auto const& f : files) names.push_back(path_to_utf8(f.stem()));
        auto const i = choose("New Note from Template", names);
        if (!i) return;
        auto const text = read_file(files[*i]);
        if (!text) { error(say("Could not read {1}", { path_to_utf8(files[*i]) })); return; }
        auto const path = unused_path(folder / path_from_utf8(expand_file_name(iPreferences.text("general.files.new_name"), names[*i]) + ".md"));
        try
        {
            write_file(path, {});
            iWorkspace.refresh();
            show_files();
            if (auto const d = open(path)) d->view.insert_snippet(*text, 0);
        }
        catch (std::exception const& e) { error(e.what()); }
    }

    void main_window::edit_assets()
    {
        std::vector<std::string> kinds;
        for (auto const& k : Kinds) kinds.push_back(tr(k.title).to_std_string());
        auto const which = choose("Templates, Snippets, Profiles and Commands", kinds);
        if (!which) return;
        auto const& kind = Kinds[*which];
        auto const folder = settings_folder() / kind.folder;
        ng::dialog dialog{ top(), ng::string{ kind.title }, ng::window_style::DefaultDialog | ng::window_style::Modal | ng::window_style::Resize };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 12.0_dip });
        dialog.set_minimum_size(ng::size{ 760.0_dip, 480.0_dip });
        ng::horizontal_layout layout{ dialog.client_layout() };
        layout.set_size_policy(ng::size_constraint::Expanding);
        ng::vertical_layout left{ layout };
        list_panel list{ left };
        ng::horizontal_layout buttons{ left };
        ng::push_button add{ buttons, tr("New...") }, remove{ buttons, tr("Delete") };
        ng::text_edit text{ layout };
        text.set_size_policy(ng::size_constraint::Expanding);
        list.set_weight(ng::size{ 30.0, 1.0 });
        text.set_weight(ng::size{ 70.0, 1.0 });
        std::optional<fs::path> shown;
        std::string saved;
        auto const keep = [&]
        {
            if (!shown || text.text().to_std_string() == saved) return;
            saved = text.text().to_std_string();
            try { write_file(*shown, saved); } catch (std::exception const& e) { error(e.what()); }
        };
        std::function<void()> fill;
        auto const show = [&](std::optional<fs::path> const& aPath)
        {
            keep();
            shown = aPath;
            saved = aPath ? read_file(*aPath).value_or("") : std::string{};
            text.set_text(saved);
            text.set_read_only(!aPath);
            text.cursor().set_position(0);
        };
        fill = [&]
        {
            std::vector<list_entry> entries;
            for (auto const& f : assets(folder)) entries.push_back({ path_to_utf8(f.stem()), [&show, f] { show(f); }, {} });
            if (entries.empty()) entries.push_back({ say("(none)"), {}, {} });
            list.set_entries(std::move(entries));
        };
        fill();
        if (auto const files = assets(folder); !files.empty()) show(files.front()); else show({});
        add.Clicked([&]
            {
                auto const name = ask("New", "What is it called?");
                if (!name) return;
                if (!valid_file_name(*name)) { error(say("It can't be called {1}", { *name })); return; }
                auto const file = folder / path_from_utf8(*name + kind.extension);
                std::error_code ec;
                if (fs::exists(file, ec)) { show(file); return; }
                try { fs::create_directories(folder); write_file(file, kind.starter); } catch (std::exception const& e) { error(e.what()); return; }
                fill();
                show(file);
            });
        remove.Clicked([&]
            {
                if (!shown || ng::message_box::question(top(), tr("Delete"), ng::string{ say("Delete {1}?", { path_to_utf8(shown->stem()) }) }) != ng::standard_button::Yes) return;
                std::error_code ec;
                saved = text.text().to_std_string(); // (so that it isn't written again)
                fs::remove(*shown, ec);
                shown.reset();
                fill();
                show({});
            });
        dialog.button_box().add_button(ng::standard_button::Close);
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        dialog.exec();
        keep();
        load_snippets();
    }

    void main_window::load_snippets()
    {
        std::map<std::string, std::string> all;
        for (auto const& f : assets(settings_folder() / Snippets.folder))
            if (auto const text = read_file(f)) all[path_to_utf8(f.stem())] = *text;
        for (auto const& w : iSession.windows) w->iSnippets = all;
        iSnippets = std::move(all); // (this window isn't in the list yet when it's being made)
    }

    void main_window::add_image(ng::image const& aImage)
    {
        auto const d = current();
        if (!d) return;
        auto const extents = aImage.extents();
        auto const width = static_cast<std::size_t>(extents.cx), height = static_cast<std::size_t>(extents.cy);
        if (width == 0 || height == 0) return;
        auto const name = ask("Paste Image", "What is the picture called?", "image-" + make_id());
        if (!name) return;
        if (!valid_file_name(*name)) { error(say("A file can't be called {1}", { *name })); return; }
        try
        {
            ng::scoped_mouse_cursor const waiting{ *this, ng::mouse_system_cursor::Wait };
            std::vector<std::uint8_t> pixels(width * height * 4);
            for (std::size_t y = 0; y < height; ++y)
                for (std::size_t x = 0; x < width; ++x)
                {
                    auto const c = aImage.get_pixel(ng::point{ static_cast<double>(x), static_cast<double>(y) });
                    auto* p = &pixels[(y * width + x) * 4];
                    p[0] = c.red<std::uint8_t>(); p[1] = c.green<std::uint8_t>(); p[2] = c.blue<std::uint8_t>(); p[3] = c.alpha<std::uint8_t>();
                }
            auto const folder = d->view.path().parent_path() / path_from_utf8(iPreferences.text("general.files.images_folder"));
            fs::create_directories(folder);
            auto const file = unused_path(folder / path_from_utf8(*name + ".png"));
            write_file(file, make_png(width, height, pixels));
            insert_image(file);
        }
        catch (std::exception const& e) { error(e.what()); }
    }

    void main_window::insert_image(fs::path const& aFile)
    {
        auto const d = current();
        if (!d) return;
        auto target = path_to_utf8(aFile.lexically_relative(d->view.path().parent_path()).generic_u8string());
        if (target.empty() || target.starts_with("..")) target = path_to_utf8(aFile.generic_u8string());
        if (target.find_first_of(" ()") != std::string::npos) target = "<" + target + ">";
        auto const text = U"![" + to_utf32(path_to_utf8(aFile.stem())) + U"](" + to_utf32(target) + U")";
        format([&](std::u32string_view, selection s) { return edit{ s.first, s.last, text, { s.first + text.size(), s.first + text.size() } }; });
    }

    void main_window::insert_image_file()
    {
        auto const d = current();
        if (!d) return;
        auto const paths = ng::open_file_dialog(*this, ng::file_dialog_spec{ say("Insert Image"), {}, { "*.png", "*.jpg", "*.jpeg", "*.gif", "*.svg", "*.webp", "*.bmp" }, say("Images") });
        if (paths && !paths->empty()) add_image_file(path_from_utf8(paths->front()));
    }

    void main_window::add_image_file(fs::path file)
    {
        auto const d = current();
        if (!d) return;
        // (one from elsewhere is copied, so that the document and its images can be moved together)
        auto const beside = file.lexically_relative(d->view.path().parent_path());
        if (beside.empty() || *beside.begin() == "..")
            try
            {
                auto const folder = d->view.path().parent_path() / path_from_utf8(iPreferences.text("general.files.images_folder"));
                fs::create_directories(folder);
                auto const copy = unused_path(folder / file.filename());
                fs::copy_file(file, copy);
                file = copy;
            }
            catch (std::exception const& e) { error(e.what()); return; }
        insert_image(file);
    }

    // --- the lists' menus

    void main_window::file_menu(std::string const& aPlace, ng::point const& aWhere)
    {
        auto const path = path_from_utf8(aPlace);
        std::error_code ec;
        auto const with = [this, path](void (main_window::*f)()) { return [this, path, f] { if (open(path)) (this->*f)(); }; };
        if (!fs::is_directory(path, ec))
        {
            show_menu(aWhere, { { "Open", [this, path] { open(path); } }, { "Open in New Window", [this, path] { if (auto const x = find(path); x && !save(*x, true)) return; else if (x) close_tab(*x); iSession.new_window().open(path); } }, {},
                { "Rename...", with(&main_window::rename_document) }, { "Move to Folder...", with(&main_window::move_document) }, { "Duplicate", with(&main_window::duplicate_document) }, { "Move to Trash", with(&main_window::delete_document) }, {},
                { "Copy Link", [this, path] { if (iWorkspace.documents().contains(path)) { auto const& d = iWorkspace.documents().at(path); ng::service<ng::i_clipboard>().set_text(ng::string{ "[[" + (d.id.empty() ? d.name() : d.id) + "]]" }); } } },
                { "Show in File Manager", [path] { open_externally(path_to_utf8(path.parent_path())); } } });
            return;
        }
        bool const root = std::find(iWorkspace.folders().begin(), iWorkspace.folders().end(), path) != iWorkspace.folders().end();
        std::vector<std::pair<std::string, std::function<void()>>> items{
            { "New Note Here", [this, path] { new_document_in(path); } }, { "New Folder Here...", [this, path] { new_folder_in(path); } }, {},
            { "Search in This Folder", [this, path] { iSearchIn = path; show_left(1); iQuery.set_focus(); show_search(); } }, {},
            { "Icon...", [this, path] { change_folder_look(path, 0); } }, { "Colour...", [this, path] { change_folder_look(path, 1); } }, { "Sort by...", [this, path] { change_folder_look(path, 2); } }, {},
            { "Show in File Manager", [path] { open_externally(path_to_utf8(path)); } } };
        if (root) items.push_back({ "Close Workspace", [this, path] { iSession.change_folders(*this, [&] { iWorkspace.close(path); }); show_files(); show_sidebar(); } });
        show_menu(aWhere, items);
    }

    void main_window::change_folder_look(fs::path const& aFolder, int aWhat)
    {
        auto look = load_folder_look(aFolder);
        if (aWhat == 0)
        {
            std::vector<std::string> names{ "(none)" };
            for (auto const& [name, c] : emoji()) names.push_back(to_utf8(std::u32string(1, c)) + "  " + name);
            auto const i = choose("Icon", names);
            if (!i) return;
            look.icon = *i == 0 ? std::string{} : to_utf8(std::u32string(1, emoji()[*i - 1].second));
        }
        else if (aWhat == 1) { if (!ask_color(look.color)) return; }
        else
        {
            static char const* const orders[]{ "", "name", "title", "newest", "oldest" };
            auto const i = choose("Sort by", tr(std::vector<std::string>{ "As the other folders are", "File name", "Title", "Newest first", "Oldest first" }));
            if (!i) return;
            look.sort = orders[*i];
        }
        try { save_folder_look(aFolder, look); } catch (std::exception const& e) { error(e.what()); }
        show_files();
    }

    bool main_window::ask_color(std::string& aColor)
    {
        auto const i = choose("Colour", tr(std::vector<std::string>{ "Choose a colour...", "No colour" }));
        if (!i) return false;
        if (*i == 1) { aColor.clear(); return true; }
        ng::color_dialog dialog{ top(), to_color(aColor).value_or(ng::color{ 116, 178, 250 }) };
        if (dialog.exec() != ng::dialog_result::Accepted) return false;
        auto const c = dialog.selected_color();
        static char const* const hex = "0123456789ABCDEF";
        aColor = "#";
        for (auto const v : { c.red<std::uint8_t>(), c.green<std::uint8_t>(), c.blue<std::uint8_t>() }) { aColor += hex[v >> 4]; aColor += hex[v & 15]; }
        return true;
    }

    std::map<std::string, std::string> main_window::tag_colors() const
    {
        std::map<std::string, std::string> result;
        for (auto const& s : iSettings.get_all("tag-color")) if (s.size() > 8 && s[7] == ' ') result[s.substr(8)] = s.substr(0, 7);
        return result;
    }

    void main_window::tag_menu(std::string const& aTag, ng::point const& aWhere)
    {
        show_menu(aWhere, { { "Find Documents", [this, aTag] { search_for_tag(aTag); } }, {}, { "Rename...", [this, aTag] { rename_a_tag(aTag); } },
            { "Colour...", [this, aTag]
                {
                    auto colors = tag_colors();
                    if (!ask_color(colors[aTag])) return;
                    std::vector<std::string> all;
                    for (auto const& [tag, c] : colors) if (!c.empty()) all.push_back(c + " " + tag);
                    iSettings.set_all("tag-color", all);
                    remember();
                    show_files();
                } } });
    }

    void main_window::search_for_tag(std::string const& aTag)
    {
        iSearchIn.clear();
        iQuery.set_text(aTag.find(' ') == std::string::npos ? "#" + aTag : "\"#" + aTag + "\"");
        show_left(1);
        show_search();
    }

    void main_window::replace_in_results()
    {
        auto const query = trim(iQuery.text().to_std_string());
        if (query.empty()) { show_left(1); iQuery.set_focus(); tell("Search for what to replace first"); return; }
        auto const with = ask("Replace in Results", say("Replace everything that \"{1}\" finds with (\"nothing\" to delete it):", { query }));
        if (!with) return;
        save_all();
        auto const terms = parse_query(query);
        std::vector<session::replaced_file> changes;
        std::size_t places = 0;
        for (auto const& r : search(iWorkspace, query, iSearchIn))
            if (auto const contents = read_file(r.path); contents && !r.hits.empty())
                if (auto changed = replace_found(iWorkspace.documents().at(r.path), *contents, terms, *with == "nothing" ? std::string{} : *with))
                {
                    changes.push_back({ r.path, *contents, std::move(*changed) });
                    places += r.hits.size();
                }
        if (changes.empty()) { tell("Nothing to replace"); return; }
        if (ng::message_box::question(top(), tr("Replace in Results"), ng::string{ say("Places to replace: {1}, in documents: {2}. Replace them?", { std::to_string(places), std::to_string(changes.size()) }) }, tr("Go > Undo Replace in Results can undo this until FizzNib is closed.")) != ng::standard_button::Yes) return;
        iSession.replaced.clear();
        try { for (auto& c : changes) { write_file(c.path, c.after); iSession.replaced.push_back(std::move(c)); } tell(say("Places replaced: {1}, in documents: {2}", { std::to_string(places), std::to_string(changes.size()) })); }
        catch (std::exception const& e) { error(e.what()); }
        check_disk();
        show_search();
    }

    void main_window::undo_replace_in_results()
    {
        save_all();
        std::size_t back = 0;
        std::string changed; // since, and that's not to be lost
        std::vector<session::replaced_file> left;
        for (auto& r : iSession.replaced)
            try
            {
                auto const now = read_file(r.path);
                if (now == r.after) { write_file(r.path, r.before); ++back; }
                else if (now != r.before) changed += "\n" + path_to_utf8(r.path);
            }
            catch (std::exception const& e) { error(e.what()); left.push_back(std::move(r)); }
        iSession.replaced = std::move(left);
        tell(say("Documents put back as they were: {1}", { std::to_string(back) }));
        check_disk();
        show_search();
        if (!changed.empty()) error(say("Not put back, as they have been changed since:") + "\n" + changed);
    }

    void main_window::show_graph()
    {
        auto graph = make_graph(iWorkspace, true);
        if (graph.nodes.empty()) { tell("There are no documents to show"); return; }
        {
            ng::scoped_mouse_cursor const waiting{ *this, ng::mouse_system_cursor::Wait };
            lay_out(graph, graph.nodes.size() > 2000 ? 40 : 150);
        }
        ng::dialog dialog{ top(), tr("Links between Documents"), ng::window_style::DefaultDialog | ng::window_style::Modal | ng::window_style::Resize };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 12.0_dip });
        dialog.set_minimum_size(ng::size{ 900.0_dip, 620.0_dip });
        ng::vertical_layout layout{ dialog.client_layout() };
        layout.set_size_policy(ng::size_constraint::Expanding);
        auto const d = current();
        graph_view view{ layout, std::move(graph), d ? std::optional{ d->view.path() } : std::nullopt };
        view.on_open = [&](fs::path const& p) { later([this, p] { open(p); }); dialog.accept(); };
        ng::label const help{ layout, tr("Click a document to open it. Drag to move, and use the wheel to zoom.") };
        dialog.button_box().add_button(ng::standard_button::Close);
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        dialog.exec();
    }

    void main_window::show_problems()
    {
        auto const d = current();
        if (!d) return;
        d->view.settle();
        auto const found = lint(d->view.contents(), d->view.content());
        if (found.empty()) { tell("No mistakes found in the Markdown"); return; }
        std::vector<std::string> lines;
        for (auto const& p : found) lines.push_back(std::to_string(p.line + 1) + ": " + shown_problem(p.message));
        if (auto const i = choose("Problems", lines)) d->view.go_to(found[*i].first, found[*i].last - found[*i].first);
    }

    // --- other programs

    void main_window::run_program(std::string const& aTitle, std::vector<std::string> aCommand, fs::path const& aFolder)
    {
        if (iProgram.valid()) { tell("A command is still running"); return; }
        iProgramTitle = aTitle;
        iStatus.set_message(ng::string{ say(aTitle) + "..." });
        iProgram = std::async(std::launch::async, [aCommand, aFolder]() -> process_result
            {
                try { return run_process(aCommand.front(), { aCommand.begin() + 1, aCommand.end() }, aFolder); }
                catch (std::exception const& e) { return { -1, e.what() }; }
            });
    }

    void main_window::program_ended()
    {
        auto const r = iProgram.get();
        tell(say(r.exitCode == 0 ? "{1}: finished" : "{1}: failed", { say(iProgramTitle) }));
        if (r.exitCode != 0) note(r.output);
        check_disk();
        if (r.exitCode != 0) error(say("{1}: failed", { say(iProgramTitle) }) + "\n\n" + (r.output.size() > 2000 ? r.output.substr(0, 2000) : r.output));
        else if (!trim(r.output).empty()) show_text(iProgramTitle, r.output);
    }

    void main_window::run_custom_command()
    {
        auto const d = current();
        if (!d || !save(*d, true)) return;
        auto const files = assets(settings_folder() / Commands.folder);
        if (files.empty())
        {
            if (ng::message_box::question(top(), tr("Commands"), tr("There are no commands of yours yet. Make one?")) == ng::standard_button::Yes) edit_assets();
            return;
        }
        std::vector<std::string> names;
        for (auto const& f : files) names.push_back(path_to_utf8(f.stem()) + "    " + trim(read_file(f).value_or("")));
        auto const i = choose("Run a Command on This Document", names);
        if (!i) return;
        auto const command = split_command(read_file(files[*i]).value_or(""), d->view.path());
        if (command.empty()) { error("There's nothing in that command."); return; }
        run_program(path_to_utf8(files[*i].stem()), command, d->view.path().parent_path());
    }

    void main_window::export_with_profile()
    {
        auto const d = current();
        if (!d || !save(*d, true)) return;
        auto const files = assets(settings_folder() / Profiles.folder);
        if (files.empty())
        {
            if (ng::message_box::question(top(), tr("Export Profiles"), tr("There are no export profiles yet. Make one?")) == ng::standard_button::Yes) edit_assets();
            return;
        }
        std::vector<std::string> names;
        for (auto const& f : files) names.push_back(path_to_utf8(f.stem()));
        auto const i = choose("Export with Profile", names);
        if (!i) return;
        // the kind of file that it makes
        std::string extension = ".html";
        auto const text = read_file(files[*i]).value_or("");
        for (std::size_t at = 0; at < text.size();)
        {
            auto const end = std::min(text.find('\n', at), text.size());
            auto const line = text.substr(at, end - at);
            for (std::string const key : { "to:", "writer:" })
                if (line.starts_with(key))
                    for (auto const& f : export_formats())
                        if (auto const writer = trim(line.substr(key.size())); !f.writer.empty() && (writer == f.writer || (f.writer == "html" && writer.starts_with("html")))) extension = f.extension;
            if (line.starts_with("output-file:")) extension = path_to_utf8(path_from_utf8(trim(line.substr(12))).extension());
            at = end + 1;
        }
        auto suggested = d->view.path();
        suggested.replace_extension(extension);
        auto const chosen = ng::save_file_dialog(*this, ng::file_dialog_spec{ say("Export"), path_to_utf8(suggested), { "*" + extension }, names[*i] });
        if (!chosen) return;
        auto target = path_from_utf8(*chosen);
        if (target.extension().empty()) target += extension;
        if (target == d->view.path()) { error("A document can't be exported over itself."); return; }
        if (iExport.valid()) { tell("An export is still running"); return; }
        start_export([profile = files[*i], source = d->view.path(), target, options = export_options()]
            {
                std::vector<std::string> a{ "--defaults=" + path_to_utf8(profile), "--output=" + path_to_utf8(target), "--resource-path=" + path_to_utf8(source.parent_path()) };
                a.insert(a.end(), options.begin(), options.end());
                a.insert(a.end(), { "--", path_to_utf8(source) });
                return a;
            }, target, d->view.path().parent_path());
    }

    void main_window::export_bundle(bool aPacked)
    {
        auto const d = current();
        if (!d) return;
        auto suggested = d->view.path();
        std::string const extension = aPacked ? ".textpack" : ".textbundle";
        suggested.replace_extension(extension);
        auto const chosen = ng::save_file_dialog(*this, ng::file_dialog_spec{ say("Export"), path_to_utf8(suggested), { "*" + extension }, aPacked ? "Textpack" : "Textbundle" });
        if (!chosen) return;
        auto target = path_from_utf8(*chosen);
        if (target.extension() != extension) target += extension;
        try { export_textbundle(d->view.path(), to_utf8(d->view.contents()), target); tell(say("Exported {1}", { path_to_utf8(target) })); }
        catch (std::exception const& e) { error(e.what()); }
    }

    void main_window::import_bundle()
    {
        auto const folder = current_folder();
        if (folder.empty()) { error("Open a workspace first, for the imported files to go in."); return; }
        auto const kind = choose("Import", tr(std::vector<std::string>{ "A .textpack file...", "A .textbundle folder..." }));
        if (!kind) return;
        std::optional<fs::path> source;
        if (*kind == 0)
        {
            if (auto const paths = ng::open_file_dialog(*this, ng::file_dialog_spec{ say("Import"), {}, { "*.textpack" }, "Textpacks" }); paths && !paths->empty()) source = path_from_utf8(paths->front());
        }
        else if (auto const chosen = ng::select_folder_dialog(*this, tr("Import a Textbundle"))) source = path_from_utf8(*chosen);
        if (!source) return;
        try
        {
            auto const document = import_textbundle(*source, folder);
            check_disk();
            open(document);
        }
        catch (std::exception const& e) { error(e.what()); }
    }

    void main_window::format_references()
    {
        auto const d = current();
        if (!d) return;
        d->view.settle();
        auto const& cited = d->view.content().citations;
        if (cited.empty()) { tell("This document cites nothing"); return; }
        if (!iBibliographyPath) { error("Choose a bibliography first: File > Open Bibliography."); return; }
        if (std::none_of(cited.begin(), cited.end(), [&](auto const& key) { return iBibliography.contains(key); })) { tell("None of this document's citations are in the bibliography"); return; }
        // (each is asked for by name, in a document of its own that has nothing else in it)
        std::string text = "---\nnocite: |\n  ";
        for (auto const& key : cited) text += (text.ends_with(' ') ? "@" : ", @") + key;
        auto const file = unused_path(fs::temp_directory_path() / ("fizznib-references-" + make_id() + ".md"));
        try { write_file(file, text + "\n---\n"); } catch (std::exception const& e) { error(e.what()); return; }
        iProgramFile = file;
        std::vector<std::string> command{ path_to_utf8(iPreferences.path("export.programs.pandoc")), "--from=markdown", "--to=plain", "--wrap=none", "--citeproc", "--bibliography=" + path_to_utf8(*iBibliographyPath) };
        if (auto const csl = iPreferences.path("export.programs.csl"); !csl.empty()) command.push_back("--csl=" + path_to_utf8(csl));
        command.insert(command.end(), { "--", path_to_utf8(file) });
        run_program("References", command, d->view.path().parent_path());
    }

    // --- how it looks

    void main_window::zoom(int aBy)
    {
        if (auto const p = current_pdf()) { p->panel.view.zoom(aBy); return; }
        auto& z = iSession.zoom;
        z = aBy == 0 ? 1.0 : std::clamp(z * (aBy > 0 ? 1.1 : 1.0 / 1.1), 0.5, 4.0);
        if (std::abs(z - 1.0) < 0.02) z = 1.0;
        iSettings.set("zoom", std::to_string(z));
        iStatus.set_message(ng::string{ std::to_string(static_cast<int>(std::lround(z * 100.0))) + "%" });
    }

    void main_window::set_text_size(document& aDocument)
    {
        auto font = iPreferences.font();
        font.set_size(font.size() * iSession.zoom);
        aDocument.view.set_text_font(font);
        if (iSession.zoom == 1.0) aDocument.rendered.set_font(ng::optional_font{});
        else
        {
            auto const& base = iApp.current_style().font_info();
            aDocument.rendered.set_font(ng::font{ base.family_name(), ng::font_style::Normal, base.size() * iSession.zoom });
        }
        aDocument.renderPending = true;
        aDocument.zoom = iSession.zoom;
    }

    void main_window::check_dark_mode()
    {
        auto const when = iPreferences.choice<dark_mode>("general.appearance.dark_when");
        if (when == dark_mode::Manual) { iSession.darkWanted.reset(); return; }
        std::optional<bool> wanted;
        if (when == dark_mode::Schedule)
        {
            auto const from = parse_time(iPreferences.text("general.appearance.dark_from")), until = parse_time(iPreferences.text("general.appearance.dark_until"));
            if (from && until) wanted = in_schedule(minutes_now(), *from, *until);
        }
        else
        {
            auto& asked = iSession.systemDark;
            if (asked.valid() && asked.wait_for(std::chrono::seconds{ 0 }) == std::future_status::ready) wanted = asked.get();
            if (!asked.valid() && std::chrono::steady_clock::now() >= iSession.nextSystemDark)
            {
                iSession.nextSystemDark = std::chrono::steady_clock::now() + std::chrono::seconds{ 10 };
                asked = std::async(std::launch::async, [] { return system_is_dark(); });
            }
        }
        // (only when it changes: it can still be changed by hand until then)
        if (wanted && wanted != iSession.darkWanted)
        {
            iSession.darkWanted = wanted;
            if (*wanted != iDark) set_dark(*wanted);
        }
    }

    void main_window::apply_theme()
    {
        auto const chosen = iPreferences.choice<theme>("general.appearance.theme");
        auto const name = std::to_string(static_cast<std::uint32_t>(chosen));
        if (iSettings.get("theme", "0") != name)
        {
            auto const colors = theme_colors(chosen);
            iPreferences.use_colors(colors.dark, true);
            iPreferences.use_colors(colors.light, false);
            iSettings.set("theme", name);
        }
    }

    editor_options main_window::writing_options() const
    {
        editor_options o;
        o.typewriter = iPreferences.flag("editor.text.typewriter");
        o.whitespace = iPreferences.flag("editor.text.whitespace");
        o.brackets = iPreferences.flag("editor.writing.brackets");
        o.problems = iPreferences.flag("editor.writing.problems");
        o.previews = iPreferences.flag("editor.text.previews");
        o.tools = iPreferences.flag("editor.text.tools");
        o.keys = static_cast<int>(iPreferences.choice<key_style>("editor.text.keys"));
        if (iPreferences.flag("editor.writing.readability")) o.readability = static_cast<readability_formula>(iPreferences.choice<reading_formula>("editor.writing.readability_formula"));
        return o;
    }

    void main_window::toggle(std::string const& aSetting, std::string const& aName)
    {
        bool const on = !iPreferences.flag(aSetting);
        iPreferences.change(aSetting, on);
        iSession.preferencesChanged = true;
        tell(say(on ? "{1}: on" : "{1}: off", { say(aName) }));
    }

    std::optional<std::string> main_window::preview(document& aDocument, std::size_t aPosition) const
    {
        auto const& a = aDocument.view.content();
        auto const& t = aDocument.view.contents();
        auto const shorten = [](std::string const& s) { auto const u = to_utf32(s); return u.size() > 400 ? to_utf8(u.substr(0, 400)) + "\xE2\x80\xA6" : s; };
        for (auto const& l : a.wikiLinks)
            if (aPosition >= l.first && aPosition < l.last)
            {
                auto const path = iWorkspace.resolve(l.target);
                if (!path) return say("There is no document called {1}", { l.target });
                auto text = read_file(*path).value_or("");
                if (text.starts_with("---")) if (auto const end = text.find("\n---", 3); end != std::string::npos) text.erase(0, std::min(text.find('\n', end + 1), text.size() - 1) + 1);
                std::erase(text, '\r');
                auto const& d = iWorkspace.documents().at(*path);
                return d.display_name() + "\n" + say("Words: {1}", { std::to_string(d.content.stats.words) }) + "\n\n" + shorten(trim(text));
            }
        for (auto const& s : a.spans)
        {
            if (aPosition < s.first || aPosition >= s.last) continue;
            auto const text = to_utf8(std::u32string_view{ t }.substr(s.first, s.last - s.first));
            if (s.kind == span_kind::Footnote)
            {
                auto const name = text.substr(0, text.find(']') + 1);
                auto const at = t.find(U"\n" + to_utf32(name) + U":");
                if (at == std::u32string::npos || at + 1 == s.first) return {};
                auto const from = at + 2 + to_utf32(name).size();
                auto end = t.find(U"\n\n", from);
                if (end == std::u32string::npos) end = t.size();
                return shorten(trim(to_utf8(std::u32string_view{ t }.substr(from, end - from))));
            }
            if (s.kind == span_kind::Citation)
            {
                std::string found;
                for (auto const& [key, b] : iBibliography)
                    if (auto const at = text.find("@" + key); at != std::string::npos)
                        if (auto const after = at + key.size() + 1; after == text.size() || !(std::isalnum(static_cast<unsigned char>(text[after])) || text[after] == '_')) found += (found.empty() ? "" : "\n") + b.summary();
                if (!found.empty()) return found;
            }
        }
        for (auto const& l : a.links)
            if (aPosition >= l.first && aPosition < l.last) return l.target;
        for (auto const& p : aDocument.view.problems())
            if (aPosition >= p.first && aPosition < p.last) return shown_problem(p.message);
        return {};
    }
}
