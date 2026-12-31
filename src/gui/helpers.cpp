// FizzNib - the main window's helpers: the first time, new versions, grammar, projects, files dropped on it, and keeping it running
// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"

#include <neogfx/app/file_dialog.hpp>
#include <neogfx/gui/dialog/dialog.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/gui/widget/check_box.hpp>

#include <algorithm>
#include <set>

namespace fizznib
{
    namespace
    {
        constexpr char const* Repository = "i42output/FizzNib";
        constexpr char const* PublicGrammarServer = "https://api.languagetool.org/v2/check";

        bool is_image(fs::path const& aPath)
        {
            static std::set<std::string> const images{ ".png", ".jpg", ".jpeg", ".gif", ".svg", ".webp", ".bmp" };
            return images.contains(to_lower(path_to_utf8(aPath.extension())));
        }

        fs::path documents_folder()
        {
            std::error_code ec;
#ifdef _WIN32
            auto const home = fs::path{ ::_wgetenv(L"USERPROFILE") != nullptr ? ::_wgetenv(L"USERPROFILE") : L"" };
#else
            auto const home = fs::path{ std::getenv("HOME") != nullptr ? std::getenv("HOME") : "" };
#endif
            if (auto const documents = home / "Documents"; fs::is_directory(documents, ec)) return documents;
            return home;
        }

        // an example workspace, which says how to use this
        struct example { char const* name; char const* text; };
        constexpr example Examples[]{
            { "Start here.md", "# Start here\n\nThis is a note: a file of plain text, with **Markdown** in it. Click on something bold and you'll see the marks that make it so.\n\n"
                "Notes are saved as you write. They're yours, in an ordinary folder, and any other program can read them.\n\n"
                "Some things to try:\n\n- [ ] Press **Ctrl+N** to make a note\n- [ ] Hold **Ctrl** and click this link: [[Linking notes]]\n- [ ] Press **Ctrl+Alt+P** to see this note as it reads\n- [ ] Press **Ctrl+Shift+P** to find any of the program's commands by name\n\n"
                "Then see [[Writing with sources]].\n\n#example\n" },
            { "Linking notes.md", "# Linking notes\n\nTwo square brackets make a link to another note, by its name: [[Start here]]. If there's no such note yet, following the link offers to make it.\n\n"
                "The panel on the right lists the notes that link to this one, and **Go > Links between Documents** draws them all.\n\nA word with a # before it is a tag. The Tags panel lists them: #example\n" },
            { "Writing with sources.md", "---\ntitle: Writing with sources\nkeywords: [example]\n---\n\n# Writing with sources\n\nChoose a bibliography (BibTeX or CSL JSON) with **File > Open Bibliography**, and then cite what's in it: [@somebody2026].\n\n"
                "Footnotes[^1] and mathematics work too: $e^{i\\pi} + 1 = 0$.\n\nWhen it's done, **File > Export** makes it into a web page, a Word document or a PDF. That's done by Pandoc (<https://pandoc.org>), which has to be installed.\n\n[^1]: Like this one.\n" } };
    }

    // --- the first time

    void main_window::welcome()
    {
        iSettings.set("welcomed", "true");
        ng::dialog dialog{ top(), tr("Welcome to FizzNib"), ng::window_style::DefaultDialog | ng::window_style::Modal };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 16.0_dip });
        dialog.set_minimum_size(ng::size{ 640.0_dip, 380.0_dip });
        ng::vertical_layout layout{ dialog.client_layout() };
        layout.set_size_policy(ng::size_constraint::Expanding);
        layout.set_spacing(ng::size{ 8.0_dip, 10.0_dip });
        auto const lines = [](std::string const& aText) // a sentence on each
        {
            auto t = tr(aText).to_std_string();
            for (auto at = t.find(". "); at != std::string::npos; at = t.find(". ", at + 1)) t[at + 1] = '\n';
            return ng::string{ t };
        };
        ng::label const about{ layout, lines("FizzNib works on folders of Markdown files. Open one that you have, or start with an example that shows you around.") };
        ng::horizontal_layout buttons{ layout };
        ng::push_button folder{ buttons, tr("Open a Folder...") }, sample{ buttons, tr("Make an Example Folder") };
        ng::check_box dark{ layout, tr("Dark mode") }, autosave{ layout, tr("Save changes automatically") }, previews{ layout, tr("Show images, math and links in the text as they'll read") },
            tools{ layout, tr("Show a formatting toolbar beside what I select") }, updates{ layout, tr("Look for new versions once a day (this asks GitHub)") };
        dark.set_checked(iDark);
        autosave.set_checked(iAutoSave);
        previews.set_checked(iPreferences.flag("editor.text.previews"));
        tools.set_checked(iPreferences.flag("editor.text.tools"));
        updates.set_checked(iPreferences.flag("general.updates.look"));
        ng::label const more{ layout, lines("All of these, and a lot more, are in Tools > Preferences. This is in the Help menu.") };
        ng::vertical_spacer space{ layout };
        std::function<void()> next;
        ng::sink events;
        events += folder.Clicked([&] { next = [this] { if (auto const f = ng::select_folder_dialog(*this, tr("Open Workspace"))) open_folder(path_from_utf8(*f)); }; dialog.accept(); });
        events += sample.Clicked([&] { next = [this] { make_example(); }; dialog.accept(); });
        dialog.button_box().add_button(ng::standard_button::Ok);
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        if (dialog.exec() == ng::dialog_result::Accepted)
        {
            iPreferences.change("general.appearance.dark", dark.is_checked());
            iPreferences.change("general.files.autosave", autosave.is_checked());
            iPreferences.change("editor.text.previews", previews.is_checked());
            iPreferences.change("editor.text.tools", tools.is_checked());
            iPreferences.change("general.updates.look", updates.is_checked());
            iPreferences.save();
            iSession.preferencesChanged = true;
        }
        if (next) later(next);
        remember();
    }

    void main_window::about()
    {
        ng::dialog dialog{ top(), tr("About FizzNib"), ng::window_style::Dialog | ng::window_style::Modal | ng::window_style::TitleBar | ng::window_style::Close };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 24.0_dip, 20.0_dip });
        ng::vertical_layout layout{ dialog.client_layout(), ng::alignment::Centre };
        layout.set_spacing(ng::size{ 8.0_dip, 12.0_dip });
        auto const width = std::ceil(320.0_dip);
        ng::image_widget picture{ layout, logo(width) };
        picture.set_fixed_size(ng::size{ width, std::ceil(width * 256.0 / 1016.0) });
        auto const text = [&](ng::label& aLabel) { aLabel.text_widget().set_alignment(ng::alignment::Centre); };
        ng::label version{ layout, ng::string{ say("Version {1}", { FIZZNIB_VERSION }) } },
            what{ layout, ng::string{ say("A Markdown workbench, inspired by Zettlr (zettlr.com).") + "\n" + say("FizzNib is not made or endorsed by Zettlr's authors.") } },
            who{ layout, ng::string{ "Copyright (C) 2026 Leigh Johnston (i42 Software)\n" + say("Free software: GNU GPL version 3 or later.") } };
        version.text_widget().set_font(font().with_style(ng::font_style::Bold));
        for (auto* l : { &version, &what, &who }) text(*l);
        dialog.button_box().add_button(ng::standard_button::Ok);
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        dialog.exec();
    }

    void main_window::make_example()
    {
        auto const folder = documents_folder() / "FizzNib Example";
        try
        {
            fs::create_directories(folder);
            for (auto const& e : Examples)
                if (!fs::exists(folder / e.name)) write_file(folder / e.name, e.text);
            open_folder(folder);
            open(folder / Examples[0].name);
        }
        catch (std::exception const& e) { error(e.what()); }
    }

    // --- new versions

    void main_window::look_for_update(bool aAsked)
    {
        if (iSession.update.valid()) { iSession.updateAsked = iSession.updateAsked || aAsked; return; }
        iSession.updateAsked = aAsked;
        iSettings.set("update-looked", make_id().substr(0, 8));
        if (aAsked) tell("Looking for a new version...");
        iSession.update = std::async(std::launch::async, []() -> update_answer
            {
                try { return { latest_release(Repository), {} }; }
                catch (std::exception const& e) { return { {}, e.what() }; }
            });
    }

    void main_window::check_update()
    {
        if (!iSession.update.valid())
        {
            if (iPreferences.flag("general.updates.look") && iSettings.get("update-looked") != make_id().substr(0, 8)) look_for_update(false);
            return;
        }
        if (!iDialogs.empty() || !is_active() || iSession.update.wait_for(std::chrono::seconds{ 0 }) != std::future_status::ready) return;
        auto const found = iSession.update.get();
        if (!found.error.empty())
        {
            if (iSession.updateAsked) error(say("Couldn't find out whether there's a new version.") + "\n\n" + found.error);
            else note(say("Couldn't find out whether there's a new version.") + " " + found.error);
        }
        else if (found.latest && newer_version(found.latest->version, FIZZNIB_VERSION))
        {
            if (!iSession.updateAsked && iSettings.get("update-skipped") == found.latest->version) return;
            iStatus.clear_message();
            auto const notes = trim(found.latest->notes);
            if (ng::message_box::question(top(), tr("New Version"), ng::string{ say("FizzNib {1} is available. You have {2}.", { found.latest->version, FIZZNIB_VERSION }) + "\n\n" + (notes.size() > 600 ? to_utf8(to_utf32(notes).substr(0, 600)) + "\xE2\x80\xA6" : notes) }, tr("Open its page?")) == ng::standard_button::Yes) open_externally(found.latest->address);
            else iSettings.set("update-skipped", found.latest->version); // (it isn't asked about again unless you ask)
        }
        else if (iSession.updateAsked) ng::message_box::information(top(), "FizzNib", tr(found.latest ? "This is the latest version." : "No version has been released yet."));
    }

    // --- grammar, by LanguageTool

    void main_window::check_grammar_here()
    {
        auto const d = current();
        if (!d) return;
        if (iGrammar.valid()) { tell("The grammar is still being checked"); return; }
        auto server = trim(iPreferences.text("editor.writing.grammar_server"));
        if (server.empty())
        {
            auto const i = choose("Check Grammar", tr(std::vector<std::string>{ "Use LanguageTool's public server: what you check is sent to languagetool.org", "Use a server on this computer: http://localhost:8081", "Use another server..." }),
                "FizzNib's grammar checking is done by a LanguageTool server. It's sent the whole document.");
            if (!i) return;
            if (*i == 2)
            {
                auto const typed = ask("Check Grammar", "The server's address", "https://");
                if (!typed) return;
                server = *typed;
            }
            else server = *i == 0 ? PublicGrammarServer : "http://localhost:8081";
            iPreferences.change("editor.writing.grammar_server", ng::string{ server });
            iPreferences.save();
        }
        if (server.find("/check") == std::string::npos) server += server.ends_with('/') ? "v2/check" : "/v2/check";
        d->view.settle();
        iGrammarPath = d->view.path();
        iGrammarText = d->view.contents();
        iStatus.set_message(tr("Checking the grammar..."));
        iGrammar = std::async(std::launch::async, [server, language = trim(iPreferences.text("editor.writing.grammar_language")), text = iGrammarText, content = d->view.content()]() -> grammar_answer
            {
                try { return { check_grammar(server, language, text, content), {} }; }
                catch (std::exception const& e) { return { {}, e.what() }; }
            });
    }

    void main_window::grammar_checked()
    {
        auto const found = iGrammar.get();
        iStatus.clear_message();
        if (!found.error.empty()) { error(say("The grammar couldn't be checked.") + "\n\n" + found.error); return; }
        auto const d = find(iGrammarPath);
        if (!d) return;
        if (d->view.contents() != iGrammarText) { tell("The document has changed since: check its grammar again"); return; }
        std::vector<problem> problems;
        for (auto const& p : found.problems)
        {
            std::string message = p.message;
            for (std::size_t i = 0; i < p.suggestions.size(); ++i) message += (i == 0 ? "\n\xE2\x86\x92 " : ", ") + p.suggestions[i];
            problems.push_back({ static_cast<std::size_t>(std::count(iGrammarText.begin(), iGrammarText.begin() + static_cast<std::ptrdiff_t>(p.first), U'\n')), p.first, p.last, message });
        }
        d->view.set_grammar(problems);
        if (problems.empty()) { tell("LanguageTool found nothing wrong"); return; }
        // each can be put right from the list, which then shows what's left
        auto left = found.problems;
        while (!left.empty())
        {
            std::vector<std::string> lines;
            auto const text = d->view.contents();
            for (auto const& p : left)
                lines.push_back(std::to_string(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(p.first), U'\n') + 1) + ": \"" + to_utf8(text.substr(p.first, p.last - p.first)) + "\"  " + p.message);
            auto const i = choose("Grammar", lines, "Choose one to go to it and see what's suggested");
            if (!i || find(iGrammarPath) != d) return;
            auto const p = left[*i];
            d->view.go_to(p.first, p.last - p.first);
            if (p.suggestions.empty()) return;
            auto options = p.suggestions;
            options.push_back(tr("(Leave it as it is)").to_std_string());
            auto const s = choose("Grammar", options, p.message);
            if (!s) return;
            left.erase(left.begin() + static_cast<std::ptrdiff_t>(*i));
            if (*s == p.suggestions.size()) continue;
            auto const with = to_utf32(p.suggestions[*s]);
            d->view.apply({ p.first, p.last, with, { p.first, p.first + with.size() } });
            std::erase_if(left, [&](grammar_problem const& x) { return x.first < p.last && x.last > p.first; });
            for (auto& x : left) if (x.first >= p.last) { x.first = x.first - (p.last - p.first) + with.size(); x.last = x.last - (p.last - p.first) + with.size(); }
        }
    }

    // --- projects

    void main_window::edit_project()
    {
        auto const d = current();
        auto folder = current_folder();
        if (folder.empty()) { error("Open a document in the folder first."); return; }
        // the project that the document is in already, if it's in one
        for (auto f = folder; f.has_relative_path(); f = f.parent_path()) if (load_project(f)) { folder = f; break; }
        auto const existing = load_project(folder);
        auto p = existing.value_or(project{ path_to_utf8(folder.filename()), {}, { "HTML" }, {} });
        std::vector<std::string> all;
        for (auto const& [path, x] : iWorkspace.documents())
            if (auto const r = path.lexically_relative(folder); !r.empty() && *r.begin() != "..") all.push_back(path_to_utf8(r.generic_string()));
        if (all.empty()) // (it isn't in the workspace)
        {
            std::error_code ec;
            for (fs::directory_iterator i{ folder, ec }, end; !ec && i != end; i.increment(ec))
                if (is_document(i->path())) all.push_back(path_to_utf8(i->path().filename()));
            std::sort(all.begin(), all.end());
        }
        if (!existing) p.files = all;
        if (p.formats.empty()) p.formats.push_back(export_formats().front().name);

        ng::dialog dialog{ top(), tr("Project"), ng::window_style::DefaultDialog | ng::window_style::Modal | ng::window_style::Resize };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 12.0_dip });
        dialog.set_minimum_size(ng::size{ 620.0_dip, 460.0_dip });
        ng::vertical_layout layout{ dialog.client_layout() };
        layout.set_size_policy(ng::size_constraint::Expanding);
        ng::label const where{ layout, ng::string{ path_to_utf8(folder) } };
        ng::horizontal_layout first{ layout };
        ng::label const name{ first, tr("Title") };
        ng::line_edit title{ first };
        title.set_text(p.title);
        ng::push_button format{ first, ng::string{ p.formats.front() + "..." } };
        ng::label const order{ layout, tr("Its documents, in the order that they're put together:") };
        ng::horizontal_layout second{ layout };
        second.set_size_policy(ng::size_constraint::Expanding);
        list_panel list{ second };
        ng::vertical_layout buttons{ second };
        ng::push_button up{ buttons, tr("Up") }, down{ buttons, tr("Down") }, add{ buttons, tr("Add...") }, remove{ buttons, tr("Leave Out") };
        ng::vertical_spacer space{ buttons };
        list.set_size_policy(ng::size_constraint::Expanding);
        for (auto* b : { &up, &down, &add, &remove, &format }) b->set_size_policy(ng::size_constraint::Minimum);
        title.set_size_policy(ng::size_policy{ ng::size_constraint::Expanding, ng::size_constraint::Minimum });
        list.set_weight(ng::size{ 80.0, 1.0 });
        buttons.set_weight(ng::size{ 20.0, 1.0 });
        std::size_t chosen = 0;
        std::function<void()> const fill = [&]
        {
            std::vector<list_entry> entries;
            chosen = p.files.empty() ? 0 : std::min(chosen, p.files.size() - 1);
            for (std::size_t i = 0; i < p.files.size(); ++i)
                entries.push_back({ (i == chosen ? "\xE2\x96\xB6 " : "    ") + std::to_string(i + 1) + ".  " + p.files[i] + (std::find(all.begin(), all.end(), p.files[i]) == all.end() ? "  " + tr("(missing)").to_std_string() : std::string{}), [&, i] { chosen = i; fill(); }, {} });
            if (entries.empty()) entries.push_back({ tr("(none)").to_std_string(), {}, {} });
            list.set_entries(std::move(entries));
        };
        fill();
        ng::sink events;
        auto const move = [&](bool aUp)
        {
            if (p.files.empty() || (aUp ? chosen == 0 : chosen + 1 >= p.files.size())) return;
            auto const to = aUp ? chosen - 1 : chosen + 1;
            std::swap(p.files[chosen], p.files[to]);
            chosen = to;
            fill();
        };
        events += up.Clicked([&] { move(true); });
        events += down.Clicked([&] { move(false); });
        events += remove.Clicked([&] { if (!p.files.empty()) { p.files.erase(p.files.begin() + static_cast<std::ptrdiff_t>(chosen)); fill(); } });
        events += add.Clicked([&]
            {
                std::vector<std::string> others;
                for (auto const& f : all) if (std::find(p.files.begin(), p.files.end(), f) == p.files.end()) others.push_back(f);
                if (others.empty()) { ng::message_box::information(top(), tr("Project"), tr("All of the folder's documents are in the project.")); return; }
                if (auto const i = choose("Project", others))
                {
                    chosen = p.files.empty() ? 0 : chosen + 1;
                    p.files.insert(p.files.begin() + static_cast<std::ptrdiff_t>(chosen), others[*i]);
                    fill();
                }
            });
        events += format.Clicked([&]
            {
                std::vector<std::string> names;
                for (auto const& f : export_formats()) names.push_back(f.name);
                if (auto const i = choose("Export Project As", names)) { p.formats = { names[*i] }; format.set_text(ng::string{ names[*i] + "..." }); }
            });
        if (existing) dialog.button_box().add_button(ng::standard_button::Discard, ng::button_role::Destructive, std::string{ tr("Not a Project").to_std_string() });
        dialog.button_box().add_button(ng::standard_button::Ok);
        dialog.button_box().add_button(ng::standard_button::Cancel);
        bool drop = false;
        events += dialog.button_box().Clicked([&](ng::standard_button aButton) { if (aButton == ng::standard_button::Discard) { drop = true; dialog.reject(); } });
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        auto const result = dialog.exec();
        try
        {
            if (drop) { remove_project(folder); tell("It's no longer a project. Its documents are as they were."); }
            else if (result == ng::dialog_result::Accepted)
            {
                if (auto const t = trim(title.text().to_std_string()); !t.empty()) p.title = t;
                save_project(folder, p);
                tell(p.title + ": " + say("Documents: {1}", { std::to_string(p.files.size()) }));
            }
        }
        catch (std::exception const& e) { error(e.what()); }
        (void)d;
    }

    // --- files dropped from other programs

    bool main_window::is_shown_in_tab(fs::path const& aPath) const
    {
        std::error_code ec;
        return !fs::is_directory(aPath, ec) && (is_document(aPath) || (is_pdf(aPath) && pdf_document::available() && !iPreferences.flag("general.files.external_pdfs")));
    }

    // shows where they'd go, as for a tab
    void main_window::files_dragged(ng::i_drag_drop_file_list const& aFiles, ng::point const& aWhere)
    {
        if (!iDrag || !iDrag->files)
        {
            iDrag.emplace();
            iDrag->files = true;
            for (auto const& f : aFiles.file_paths())
                if (auto const path = path_from_utf8(f.to_std_string()); is_shown_in_tab(path))
                {
                    std::error_code ec;
                    iDrag->path = fs::canonical(path, ec);
                    iDrag->active = !ec;
                    break;
                }
            iFilesDragged = aFiles.source().dragging_cancelled([this](ng::i_drag_drop_object const&)
                {
                    if (iDrag && iDrag->files) iDrag.reset();
                    update();
                });
        }
        if (!iDrag->active) return;
        iDrag->at = to_window_coordinates(aWhere);
        auto const place = place_at(iDrag->at, iDrag->path);
        auto const& was = iDrag->place;
        bool const same = place.has_value() == was.has_value() && (!place || (place->in == was->in && place->where == was->where && place->index == was->index));
        iDrag->place = place;
        if (!same) update();
    }

    void main_window::files_dropped(std::vector<fs::path> const& aFiles, std::optional<ng::point> const& aWhere)
    {
        std::error_code ec;
        document* onto = nullptr;
        if (aWhere)
            for (auto const& d : iDocuments)
                if (d->in->tabs->is_tab_selected() && &d->in->tabs->selected_tab() == &d->page->tab() && ng::rect{ d->view.to_window_coordinates(ng::point{}), d->view.extents() }.contains(to_window_coordinates(*aWhere))) onto = d.get();
        std::optional<drop_place> place; // for the first that goes in a tab: the others go after it
        bool placed = false;
        for (auto const& f : aFiles)
            if (fs::is_directory(f, ec)) open_folder(f);
            else if (is_shown_in_tab(f))
            {
                auto path = fs::canonical(f, ec);
                if (ec) path = f;
                if (!std::exchange(placed, true) && aWhere) place = place_at(to_window_coordinates(*aWhere), path);
                if (place) drop(path, *place);
                else open(path);
                auto const d = where(path);
                if (!d) continue; // (it couldn't be opened, or it's open in another window)
                d->second->tab().select();
                iActive = d->first;
                if (place) place = drop_place{ d->first, side::Centre, place->index ? std::optional{ d->first->tabs->index_of(d->second->tab()) + 1 } : std::nullopt, {} };
            }
            else if (is_image(f))
            {
                auto const d = onto != nullptr ? onto : current();
                if (d == nullptr) { show_image(f); continue; }
                iActive = d->in;
                if (onto != nullptr)
                {
                    auto const at = d->view.document_hit_test(d->view.to_client_coordinates(to_window_coordinates(*aWhere)));
                    d->view.go_to(static_cast<std::size_t>(std::max<ng::text_edit::position_type>(at, 0)));
                    onto = nullptr; // (the next goes after this one)
                }
                add_image_file(f);
            }
            else if (is_document(f) || is_pdf(f)) open(f);
            else tell(say("FizzNib can't open {1}", { path_to_utf8(f.filename()) }));
    }

    // --- keeping it running

    void main_window::keep_in_tray()
    {
        bool const wanted = tray::available() && iPreferences.flag("general.files.tray");
        if (!wanted) { iSession.icon.reset(); return; }
        if (iSession.icon) return;
        try
        {
            iSession.icon = std::make_unique<tray>("FizzNib", tr("Open FizzNib").to_std_string(), tr("Exit").to_std_string());
            auto const with = [this](std::function<void(main_window&)> f)
            {
                return [&session = iSession, f] { for (auto const& w : session.windows) if (!w->iClosing) { w->later([&w = *w, f] { f(w); }); return; } };
            };
            iSession.icon->on_open = with([](main_window& w) { w.come_back(); });
            iSession.icon->on_exit = with([](main_window& w) { w.iSession.exit(); });
        }
        catch (std::exception const& e) { note(e.what()); }
    }

    void main_window::come_back()
    {
        if (hidden()) show();
        activate();
    }
}
