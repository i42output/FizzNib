// FizzNib - split panes, dragging tabs and files between them, and what windows share
// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"

#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_mouse.hpp>

#include <algorithm>
#include <sstream>
#include <utility>

namespace fizznib
{
    // --- what the windows share

    session::session(ng::app& aApp, instance const& aPrograms) :
        app{ aApp },
        options{ path_from_utf8(aApp.info().settings_folder().to_std_string()) / "FizzNib.conf" },
        chosen{ path_from_utf8(aApp.info().settings_folder().to_std_string()), options },
        log{ path_from_utf8(aApp.info().settings_folder().to_std_string()) / "statistics.conf" },
        autocorrect{ chosen.flag("editor.writing.autocorrect") },
        autoSave{ chosen.flag("general.files.autosave") },
        dark{ chosen.flag("general.appearance.dark") },
        lineNumbers{ chosen.flag("general.appearance.line_numbers") },
        programs{ aPrograms }
    {
        // (toggles were called something else before they had ticks)
        auto shortcuts = options.get_all("shortcut");
        for (auto& s : shortcuts)
            for (auto const& [old, now] : { std::pair<std::string, std::string>{ " On/Off|", "|" }, { "Pomodoro Start/Stop|", "Pomodoro Timer|" } })
                if (auto const at = s.find(old); at != std::string::npos) s.replace(at, old.size(), now);
        options.set_all("shortcut", shortcuts);
        try { zoom = std::clamp(std::stod(options.get("zoom", "1")), 0.5, 4.0); } catch (std::exception const&) {}
        for (auto const& line : options.get_all("place"))
            if (auto const sep = line.find('|'); sep != std::string::npos)
            {
                std::istringstream in{ line.substr(0, sep) };
                in.imbue(std::locale::classic());
                reading_place p;
                if (in >> p.caret >> p.text.top >> p.text.offset >> p.rendered.top >> p.rendered.offset >> p.pdf) places.emplace_back(line.substr(sep + 1), p);
            }
        placesSaved = places;
        stylesheet = read_file(path_from_utf8(aApp.info().settings_folder().to_std_string()) / "custom.css").value_or("");
        events += chosen.settings_changed([this](ng::i_string const&) { preferencesChanged = true; });
        for (auto const& folder : options.get_all("folder"))
            try { files.open(path_from_utf8(folder)); } catch (std::exception const&) {} // (e.g. on a drive that isn't there now)
        if (auto const b = chosen.path("export.programs.bibliography"); !b.empty())
            try { referencesPath = b; references = load_bibliography(*referencesPath); } catch (std::exception const&) {}
        font = chosen.font();
        if (auto const d = chosen.path("editor.writing.dictionary"); !d.empty())
            try
            {
                wordsPath = d;
                auto aff = d;
                words.load(aff.replace_extension(".aff"), d);
                spelling = true;
                for (auto const& word : options.get_all("word")) words.add(word);
            }
            catch (std::exception const&) {}
    }

    session::~session() = default;

    namespace
    {
        // layouts are kept as lines: "folders <how many>", those, then each window's ("window" and what describe() makes), the most recent first
        struct layout_entry { std::vector<std::string> folders, lines; };
        constexpr std::size_t MaxLayouts = 50;

        std::vector<layout_entry> load_layouts(settings const& aSettings)
        {
            std::vector<layout_entry> result;
            auto const lines = aSettings.get_all("layout");
            for (std::size_t i = 0; i < lines.size(); ++i)
                if (lines[i].starts_with("folders "))
                {
                    result.emplace_back();
                    while (i + 1 < lines.size() && lines[i + 1].starts_with("in ")) result.back().folders.push_back(lines[++i].substr(3));
                }
                else if (!result.empty()) result.back().lines.push_back(lines[i]);
            return result;
        }
    }

    std::vector<std::string> session::folders() const
    {
        std::vector<std::string> result;
        for (auto const& f : files.folders()) result.push_back(path_to_utf8(f));
        std::sort(result.begin(), result.end()); // (whichever was opened first)
        return result;
    }

    std::vector<std::vector<std::string>> session::remembered() const
    {
        std::vector<std::vector<std::string>> result;
        for (auto const& l : load_layouts(options))
            if (l.folders == folders())
                for (auto const& line : l.lines)
                    if (line == "window") result.emplace_back();
                    else if (!result.empty()) result.back().push_back(line);
        return result;
    }

    void session::open_windows()
    {
        auto contents = remembered();
        if (contents.empty())
        {
            // (as versions without layouts left it)
            contents.push_back({ "pane 0 1" });
            for (auto const& file : options.get_all("document")) contents.back().push_back("file " + file);
        }
        for (auto const& c : contents) new_window(c);
    }

    void session::change_folders(main_window& aWindow, std::function<void()> const& aChange)
    {
        try { remember(); } catch (std::exception const&) {}
        auto const before = folders();
        aChange();
        auto const contents = remembered();
        if (folders() == before || contents.empty()) { aWindow.remember(); return; } // (what's open stays, if these haven't been open before)
        bool saved = true;
        aWindow.each([&](main_window::document& d) { for (auto const& w : windows) if (w->find(d.view.path()) == &d && d.view.dirty() && !w->save(d, true)) saved = false; });
        if (!saved) return; // (likewise)
        std::vector<main_window*> open{ &aWindow };
        for (auto const& w : windows) if (!w->iClosing && w.get() != &aWindow) open.push_back(w.get());
        for (auto* w : open) w->replace_contents({});
        for (std::size_t i = 0; i < contents.size(); ++i)
            if (i < open.size()) open[i]->replace_contents(contents[i]);
            else new_window(contents[i]);
        exiting = true;
        for (std::size_t i = contents.size(); i < open.size(); ++i) open[i]->close();
        exiting = false;
        aWindow.activate();
    }

    main_window& session::new_window(std::vector<std::string> const& aContents)
    {
        std::size_t number = 1;
        while (std::any_of(windows.begin(), windows.end(), [&](auto const& w) { return w->iNumber == number; })) ++number;
        auto window = std::make_unique<main_window>(*this, number, aContents);
        windows.push_back(std::move(window));
        return *windows.back();
    }

    void session::remember(main_window const* aClosing)
    {
        std::vector<std::string> opened;
        for (auto const& f : files.folders()) opened.push_back(path_to_utf8(f));
        layout_entry now{ folders(), {} };
        for (auto const& w : windows)
            if (!w->iClosing && w.get() != aClosing)
            {
                now.lines.push_back("window");
                w->describe(*w->iRootPane, now.lines);
            }
        auto layouts = load_layouts(options);
        std::erase_if(layouts, [&](auto const& l) { return l.folders == now.folders; });
        layouts.insert(layouts.begin(), now);
        if (layouts.size() > MaxLayouts) layouts.resize(MaxLayouts);
        std::vector<std::string> lines;
        for (auto const& l : layouts)
        {
            lines.push_back("folders " + std::to_string(l.folders.size()));
            for (auto const& f : l.folders) lines.push_back("in " + f);
            lines.insert(lines.end(), l.lines.begin(), l.lines.end());
        }
        layoutSaved = now.lines;
        note_places();
        std::vector<std::string> kept;
        for (auto const& [path, p] : places)
        {
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << p.caret << ' ' << p.text.top << ' ' << p.text.offset << ' ' << p.rendered.top << ' ' << p.rendered.offset << ' ' << p.pdf << '|' << path;
            kept.push_back(line.str());
        }
        options.set_all("place", kept);
        placesSaved = places;
        saved = std::chrono::steady_clock::now();
        options.set_all("folder", opened);
        options.set_all("document", {});
        options.set_all("layout", lines);
        options.save();
        log.save();
    }

    void session::remember_changes()
    {
        std::vector<std::string> lines;
        for (auto const& w : windows)
            if (!w->iClosing)
            {
                lines.push_back("window");
                w->describe(*w->iRootPane, lines);
            }
        note_places();
        // (the caret moves all the time, so only every so often)
        bool const moved = places != placesSaved && std::chrono::steady_clock::now() - saved >= std::chrono::seconds{ 10 };
        if (lines != layoutSaved || moved) try { remember(); } catch (std::exception const&) { layoutSaved = lines; }
    }

    void session::note_places()
    {
        for (auto const& w : windows)
            if (!w->iClosing)
            {
                for (auto const& d : w->iDocuments) note_place(d->view.path(), d->place());
                for (auto const& p : w->iPdfs) note_place(p->panel.view.path(), { .pdf = p->panel.view.scrolled() });
            }
    }

    void session::note_place(fs::path const& aDocument, reading_place const& aPlace)
    {
        constexpr std::size_t MaxPlaces = 500;
        auto const name = path_to_utf8(aDocument);
        auto const known = std::find_if(places.begin(), places.end(), [&](auto const& p) { return p.first == name; });
        if (known != places.end())
        {
            if (known->second == aPlace) return;
            places.erase(known);
        }
        places.emplace(places.begin(), name, aPlace);
        if (places.size() > MaxPlaces) places.resize(MaxPlaces);
    }

    reading_place session::place(fs::path const& aDocument) const
    {
        auto const name = path_to_utf8(aDocument);
        auto const known = std::find_if(places.begin(), places.end(), [&](auto const& p) { return p.first == name; });
        return known == places.end() ? reading_place{} : known->second;
    }

    void session::moved(fs::path const& aFrom, fs::path const& aTo)
    {
        note_place(aTo, place(aFrom));
        if (auto const target = log.target(aFrom))
        {
            log.set_target(aTo, *target);
            log.set_target(aFrom, {});
        }
    }

    void session::apply_preferences()
    {
        if (chosen.closing() || !std::exchange(preferencesChanged, false)) return;
        for (auto const& w : windows)
            if (!w->iClosing) { w->apply_settings(); break; } // (to them all)
    }

    void session::open_requests()
    {
        auto const now = std::chrono::steady_clock::now();
        if (busy != 0 || now - asked < std::chrono::milliseconds{ 250 }) return;
        asked = now;
        auto const requested = programs.received();
        if (!requested) return;
        main_window* window = nullptr;
        for (auto const& w : windows)
            if (!w->iClosing && (window == nullptr || w->is_active())) window = w.get();
        if (window == nullptr) return;
        if (window->hidden()) window->come_back();
        for (auto const& file : *requested)
            if (file == NewWindow) window = &new_window();
            else if (std::error_code ec; fs::is_directory(file, ec)) window->open_folder(file);
            else window->open(file);
        window->activate();
    }

    void session::exit()
    {
        try { remember(); } catch (std::exception const&) {}
        exiting = true;
        for (std::size_t i = 0; i < windows.size(); ++i) // (one that can't save its documents stays open)
            windows[i]->close();
        exiting = false;
    }

    void main_window::each(std::function<void(document&)> const& aFunction)
    {
        // (a question may be asked meanwhile, and another window may be closed while it is: windows aren't destroyed until this is done)
        ++iSession.busy;
        for (std::size_t w = 0; w < iSession.windows.size(); ++w)
            for (std::size_t d = 0; !iSession.windows[w]->iClosing && d < iSession.windows[w]->iDocuments.size(); ++d)
                aFunction(*iSession.windows[w]->iDocuments[d]);
        --iSession.busy;
    }

    // --- panes

    std::unique_ptr<main_window::pane> main_window::make_pane()
    {
        auto p = std::make_unique<pane>();
        p->tabs = std::make_unique<ng::tab_page_container<>>(true);
        p->tabs->set_size_policy(ng::size_constraint::Expanding);
        p->tabs->set_weight(ng::size{ 1.0, 1.0 });
        // (the tabs scroll when there isn't room for them all)
        p->tabs->set_minimum_size(ng::size{ 120.0_dip, 80.0_dip });
        p->events += p->tabs->TabPageRemoved([this](ng::i_tab_page& aPage) { page_removed(aPage); });
        p->events += p->tabs->Painting([this, tabs = p->tabs.get()](ng::i_graphics_context& aGc) { if (!tabs->has_tabs()) paint_logo(aGc, tabs->client_rect()); });
        return p;
    }

    namespace { constexpr double LogoWidth = 1016.0; }

    bool main_window::on_dark() const { return iApp.current_style().palette().color(ng::color_role::Theme).dark(); }

    // (drawn at the size it's shown at, so that it's sharp)
    ng::image main_window::logo(double aWidth) const
    {
        return ng::image{ on_dark() ? ":/fizznib/fizznib-logo-dark.svg" : ":/fizznib/fizznib-logo.svg", aWidth / LogoWidth };
    }

    // where the documents go, when there are none
    void main_window::paint_logo(ng::i_graphics_context& aGc, ng::rect const& aArea)
    {
        ng::size const drawn{ LogoWidth, 256.0 }; // (the logo's own size)
        auto const width = std::ceil(320.0_dip);
        bool const onDark = on_dark();
        if (!iLogo || iLogoSize != width || iLogoOnDark != onDark)
        {
            iLogo.emplace(logo(width));
            iLogoSize = width;
            iLogoOnDark = onDark;
        }
        // (smaller if there isn't room for it)
        auto const scale = std::min({ width, aArea.cx * 0.8, aArea.cy * 0.8 * drawn.cx / drawn.cy }) / drawn.cx;
        auto const extents = ng::size{ drawn.cx * scale, drawn.cy * scale }.ceil();
        aGc.draw_texture(ng::rect{ (aArea.center() - ng::point{ extents.cx / 2.0, extents.cy / 2.0 }).floor(), extents }, *iLogo);
    }

    void main_window::list_panes(pane& aPane, std::vector<pane*>& aPanes)
    {
        if (!aPane.splitter) aPanes.push_back(&aPane);
        for (auto const& p : aPane.parts) list_panes(*p, aPanes);
    }

    std::vector<main_window::pane*> main_window::panes()
    {
        std::vector<pane*> result;
        list_panes(*iRootPane, result);
        return result;
    }

    // where a pane is: the layout that its widget is in, its place there, and what owns it
    std::pair<ng::i_layout*, std::unique_ptr<main_window::pane>*> main_window::slot(pane& aPane, std::uint32_t& aIndex)
    {
        aIndex = 0;
        if (aPane.parent == nullptr) return { &iCentreLayout, &iRootPane };
        auto& parts = aPane.parent->parts;
        while (parts[aIndex].get() != &aPane) ++aIndex;
        return { &aPane.parent->splitter->layout(), &parts[aIndex] };
    }

    main_window::pane& main_window::split(pane& aPane, side aSide)
    {
        bool const horizontal = aSide == side::Left || aSide == side::Right;
        bool const before = aSide == side::Left || aSide == side::Top;
        auto fresh = make_pane();
        auto& result = *fresh;
        if (aPane.parent == nullptr || aPane.parent->horizontal != horizontal)
        {
            // a splitter takes its place, and it goes in that
            std::uint32_t index = 0;
            auto const [layout, owner] = slot(aPane, index);
            auto holder = std::make_unique<pane>();
            holder->parent = aPane.parent;
            holder->horizontal = horizontal;
            holder->splitter = std::make_unique<ng::splitter>(horizontal ? ng::splitter_style::Horizontal : ng::splitter_style::Vertical);
            holder->splitter->set_size_policy(ng::size_constraint::Expanding);
            holder->splitter->layout().set_spacing(ng::size{});
            holder->splitter->set_weight(aPane.widget().has_weight() ? aPane.widget().weight() : ng::size{ 1.0, 1.0 });
            layout->add_at(index, *holder->splitter);
            holder->splitter->layout().add(aPane.widget());
            aPane.widget().set_weight(ng::size{ 2.0, 2.0 });
            aPane.parent = holder.get();
            holder->parts.push_back(std::exchange(*owner, nullptr));
            *owner = std::move(holder);
        }
        // half of the pane is the new one's
        auto& parent = *aPane.parent;
        auto const weight = aPane.widget().has_weight() ? aPane.widget().weight() / 2.0 : ng::size{ 1.0, 1.0 };
        aPane.widget().set_weight(weight);
        fresh->tabs->set_weight(weight);
        fresh->parent = &parent;
        std::uint32_t index = 0;
        slot(aPane, index);
        if (!before) ++index;
        parent.splitter->layout().add_at(index, *fresh->tabs);
        parent.parts.insert(parent.parts.begin() + index, std::move(fresh));
        return result;
    }

    void main_window::remove_pane(pane& aPane)
    {
        if (aPane.parent == nullptr) return;
        auto& parent = *aPane.parent;
        std::uint32_t index = 0;
        slot(aPane, index);
        auto const weight = aPane.widget().has_weight() ? aPane.widget().weight() : ng::size{};
        bool const wasActive = iActive == &aPane;
        parent.parts.erase(parent.parts.begin() + index);
        auto& neighbour = *parent.parts[index == 0 ? 0 : index - 1];
        if (neighbour.widget().has_weight()) neighbour.widget().set_weight(neighbour.widget().weight() + weight);
        if (wasActive)
        {
            std::vector<pane*> next;
            list_panes(neighbour, next);
            iActive = next.front();
        }
        if (parent.parts.size() == 1)
        {
            // nothing to split: what's left takes the splitter's place
            std::uint32_t at = 0;
            auto const [layout, owner] = slot(parent, at);
            auto last = std::move(parent.parts.front());
            parent.parts.clear();
            last->parent = parent.parent;
            last->widget().set_weight(parent.widget().has_weight() ? parent.widget().weight() : ng::size{ 1.0, 1.0 });
            layout->add_at(at, last->widget());
            auto const old = std::exchange(*owner, std::move(last));
        }
    }

    // a pane closes with its last document (the only pane stays)
    void main_window::remove_empty_panes()
    {
        for (bool again = true; again;)
        {
            again = false;
            for (auto* p : panes())
                if (!p->tabs->has_tabs() && p->parent != nullptr)
                {
                    remove_pane(*p);
                    again = true;
                    break;
                }
        }
    }

    void main_window::replace_contents(std::vector<std::string> const& aContents)
    {
        while (!iDocuments.empty()) close_tab(*iDocuments.back());
        while (!iPdfs.empty()) close_tab(*iPdfs.back());
        remove_empty_panes();
        iActive = panes().front();
        std::size_t line = 0;
        restore(*iRootPane, aContents, line);
        remove_empty_panes();
        iActive = panes().front();
        iShown = nullptr;
        show_sidebar();
        show_status();
    }

    void main_window::check_panes()
    {
        for (auto const& d : iDocuments)
            if (d->view.has_focus() || d->rendered.has_focus()) iActive = d->in;
        for (auto const& p : iPdfs)
            if (p->panel.view.has_focus()) iActive = p->in;
        remove_empty_panes();
        if (iNothingOpen != nothing_open()) show_panels();
        // another document, however it came to be the one that's shown
        auto const d = current();
        auto const p = current_pdf();
        if (auto const page = d ? d->page : p ? p->page : nullptr; page != iShown)
        {
            iShown = page;
            show_sidebar();
            show_status();
            if (d) d->view.set_focus();
            else if (p) p->panel.view.set_focus();
        }
        enable_commands();
    }

    bool main_window::available(needs aNeeds)
    {
        auto const d = current();
        auto const p = current_pdf();
        auto const in = d ? d->in : p ? p->in : nullptr;
        switch (aNeeds)
        {
        case needs::Document: return d != nullptr;
        case needs::Tab: return in != nullptr;
        case needs::Tabs: return in != nullptr && in->tabs->tab_count() > 1;
        case needs::OtherPane: return in != nullptr && (in->tabs->tab_count() > 1 || panes().size() > 1);
        case needs::Folder: return !current_folder().empty();
        case needs::Workspace: return !iWorkspace.folders().empty();
        case needs::Table:
            {
                if (!d) return false;
                auto const at = d->view.selected().last;
                auto const size = d->view.contents().size();
                if (iInTable.in != d || iInTable.at != at || iInTable.size != size) iInTable = { d, at, size, table_at(d->view.contents(), at).has_value() };
                return iInTable.result;
            }
        case needs::Dictionary: return d != nullptr && !iDictionary.empty();
        case needs::Replaced: return !iSession.replaced.empty();
        default: return true;
        }
    }

    void main_window::enable_commands()
    {
        // (those with an icon are shown with that instead of a tick)
        for (auto& c : iCommands)
            if (c.second.on && c.second.action->image().is_empty()) c.second.action->set_checked(c.second.on());
        std::array<bool, static_cast<std::size_t>(needs::Count)> now;
        for (std::size_t i = 0; i < now.size(); ++i) now[i] = available(static_cast<needs>(i));
        if (iAvailable == now) return;
        iAvailable = now;
        for (auto& c : iCommands) c.second.action->set_enabled(now[static_cast<std::size_t>(c.second.what)]);
    }

    // what's in the tab itself moves (so a document's undo history, folding and place stay as they are): only its tab is another
    void main_window::move_page(pane*& aIn, ng::i_tab_page*& aPage, std::unique_ptr<ng::vertical_layout>& aLayout, std::initializer_list<ng::i_widget*> aContents, pane& aPane, std::optional<std::uint32_t> aIndex, std::function<void()> const& aMoved)
    {
        auto& from = *aIn;
        auto& oldPage = *aPage;
        auto const count = aPane.tabs->tab_count();
        auto const index = std::min(aIndex.value_or(count), count);
        auto& page = aPane.tabs->insert_tab_page(index, oldPage.tab().text());
        // (insert_tab puts the tab in the right place in its list, but shows it last)
        auto& bar = aPane.tabs->tab_bar().as_widget().layout();
        bar.remove(page.tab().as_widget());
        bar.add_at(index, page.tab().as_widget());
        auto layout = std::make_unique<ng::vertical_layout>(page.as_widget());
        layout->set_padding(ng::padding{ 0.0 });
        layout->set_spacing(ng::size{});
        for (auto* w : aContents) layout->add(*w);
        aLayout = std::move(layout);
        aPage = &page;
        aIn = &aPane;
        aMoved();
        from.tabs->remove_tab(from.tabs->index_of(oldPage.tab()));
        iActive = &aPane;
        page.tab().select();
        iShown = nullptr; // (so that it gets the keyboard)
    }

    void main_window::move(document& d, pane& aPane, std::optional<std::uint32_t> aIndex)
    {
        move_page(d.in, d.page, d.layout, { &d.find, &d.panes }, aPane, aIndex, [&] { set_paper(d); watch_tab(d); });
    }

    void main_window::move(pdf_tab& p, pane& aPane, std::optional<std::uint32_t> aIndex)
    {
        move_page(p.in, p.page, p.layout, { &p.panel.bar, &p.panel.view }, aPane, aIndex, [&] { watch_tab(p); });
    }

    void main_window::move_to_new_pane(side aSide)
    {
        auto const d = current();
        auto const p = current_pdf();
        if (!d && !p) return;
        auto& in = *(d ? d->in : p->in);
        if (in.tabs->tab_count() < 2) { iStatus.set_message(tr("This is the pane's only document")); return; }
        if (d) move(*d, split(in, aSide));
        else move(*p, split(in, aSide));
    }

    void main_window::move_to_next_pane()
    {
        auto const d = current();
        auto const p = current_pdf();
        if (!d && !p) return;
        auto const all = panes();
        if (all.size() == 1) { move_to_new_pane(side::Right); return; }
        auto const at = static_cast<std::size_t>(std::find(all.begin(), all.end(), d ? d->in : p->in) - all.begin());
        auto& next = *all[(at + 1) % all.size()];
        if (d) move(*d, next);
        else move(*p, next);
    }

    void main_window::move_to_new_window()
    {
        if (auto const p = current_pdf())
        {
            auto const path = p->panel.view.path();
            close_tab(*p);
            iSession.new_window({ "pane 0 1", "file " + path_to_utf8(path) });
            return;
        }
        auto const d = current();
        if (!d || !save(*d, true)) return; // (it's opened again there, so what is here must be in its file)
        auto const path = d->view.path();
        auto const at = d->view.selected();
        close_tab(*d);
        iSession.new_window({ "pane 0 1", "file " + path_to_utf8(path) }).open(path, at.first, at.last - at.first);
    }

    void main_window::describe(pane& aPane, std::vector<std::string>& aContents)
    {
        auto const weight = aPane.widget().has_weight() ? aPane.widget().weight() : ng::size{ 1.0, 1.0 };
        auto const width = [](ng::i_widget const& aWidget) { return aWidget.has_weight() ? aWidget.weight().cx : 1.0; };
        std::ostringstream line;
        line.imbue(std::locale::classic());
        if (aPane.parent == nullptr)
        {
            // the panels either side of the panes, and the panes; and whether the rendered view is shown
            line << "panels " << width(iLeft) << ' ' << width(iCentre) << ' ' << width(iRight) << ' ' << iRendered;
            aContents.push_back(line.str());
            line.str({});
        }
        if (aPane.splitter) line << "split " << (aPane.horizontal ? "horizontal " : "vertical ") << aPane.parts.size();
        else line << "pane " << (aPane.tabs->is_tab_selected() ? aPane.tabs->index_of(aPane.tabs->selected_tab()) : 0u);
        line << ' ' << (aPane.parent == nullptr ? 1.0 : aPane.parent->horizontal ? weight.cx : weight.cy);
        aContents.push_back(line.str());
        for (auto const& p : aPane.parts) describe(*p, aContents);
        if (!aPane.splitter)
            for (std::uint32_t i = 0; i < aPane.tabs->tab_count(); ++i)
            {
                for (auto const& p : iPdfs)
                    if (p->page == &aPane.tabs->tab_page(i)) aContents.push_back("file " + path_to_utf8(p->panel.view.path()));
                for (auto const& d : iDocuments)
                    if (d->page == &aPane.tabs->tab_page(i))
                    {
                        aContents.push_back("file " + path_to_utf8(d->view.path()));
                        if (!d->view.has_weight()) continue; // (the views' widths haven't been changed)
                        line.str({});
                        line << "views " << width(d->view) << ' ' << width(d->rendered);
                        aContents.push_back(line.str());
                    }
            }
    }

    void main_window::restore(pane& aPane, std::vector<std::string> const& aContents, std::size_t& aLine)
    {
        if (aLine >= aContents.size()) return;
        std::istringstream line{ aContents[aLine++] };
        line.imbue(std::locale::classic());
        std::string kind;
        double weight = 1.0;
        line >> kind;
        auto const set_widths = [](std::istringstream& aLine, std::initializer_list<ng::i_widget*> aWidgets)
        {
            std::vector<double> widths(aWidgets.size());
            for (auto& w : widths) aLine >> w;
            if (!aLine || std::any_of(widths.begin(), widths.end(), [](double w) { return !(w > 0.0); })) return;
            auto next = widths.begin();
            for (auto* w : aWidgets) w->set_weight(ng::size{ *next++, 1.0 });
        };
        if (kind == "panels")
        {
            set_widths(line, { &iLeft, &iCentre, &iRight });
            if (bool rendered; line >> rendered) iRendered = rendered; // (before the documents are opened)
            restore(aPane, aContents, aLine);
            return;
        }
        auto* made = &aPane;
        if (kind == "split")
        {
            std::string way;
            std::size_t count = 0;
            line >> way >> count >> weight;
            count = std::min<std::size_t>(count, 32);
            std::vector<pane*> parts{ &aPane };
            while (parts.size() < count) parts.push_back(&split(*parts.back(), way == "vertical" ? side::Bottom : side::Right));
            if (parts.size() > 1) made = aPane.parent;
            for (auto* p : parts) restore(*p, aContents, aLine);
        }
        else
        {
            std::uint32_t selected = 0;
            line >> selected >> weight;
            for (; aLine < aContents.size() && aContents[aLine].starts_with("file "); ++aLine)
            {
                iActive = &aPane;
                auto const path = path_from_utf8(aContents[aLine].substr(5));
                document* opened = nullptr;
                // (a PDF only if it's to be shown here)
                if (std::error_code ec; fs::exists(path, ec) && (!is_pdf(path) || (pdf_document::available() && !iPreferences.flag("general.files.external_pdfs")))) opened = open(path);
                if (aLine + 1 < aContents.size() && aContents[aLine + 1].starts_with("views "))
                {
                    std::istringstream views{ aContents[++aLine].substr(6) };
                    views.imbue(std::locale::classic());
                    if (opened != nullptr) set_widths(views, { &opened->view, &opened->rendered });
                }
            }
            if (selected < aPane.tabs->tab_count()) aPane.tabs->tab(selected).select();
        }
        if (made->parent != nullptr && weight > 0.0) made->widget().set_weight(ng::size{ weight, weight });
    }

    // --- dragging

    void main_window::watch_tab(document& aDocument)
    {
        aDocument.tabEvents = aDocument.page->tab().as_widget().mouse_event()([this, d = &aDocument](ng::mouse_event const& aEvent)
            {
                if (aEvent.type() == ng::mouse_event_type::ButtonClicked) iActive = d->in;
                drag(aEvent, [d] { return std::optional{ d->view.path() }; });
            });
    }

    void main_window::watch_tab(pdf_tab& aPdf)
    {
        aPdf.tabEvents = aPdf.page->tab().as_widget().mouse_event()([this, p = &aPdf](ng::mouse_event const& aEvent)
            {
                if (aEvent.type() == ng::mouse_event_type::ButtonClicked) iActive = p->in;
                drag(aEvent, [p] { return std::optional{ p->panel.view.path() }; });
            });
    }

    std::optional<std::pair<main_window::pane*, ng::i_tab_page*>> main_window::where(fs::path const& aPath)
    {
        if (auto const d = find(aPath)) return std::pair{ d->in, d->page };
        if (auto const p = find_pdf(aPath)) return std::pair{ p->in, p->page };
        return {};
    }

    void main_window::drag(ng::mouse_event const& aEvent, std::function<std::optional<fs::path>()> const& aPath)
    {
        switch (aEvent.type())
        {
        case ng::mouse_event_type::ButtonClicked:
            iDrag.reset();
            if (aEvent.is_left_button()) iDrag.emplace(drag_state{ {}, aEvent.position(), aEvent.position() });
            break;
        case ng::mouse_event_type::Moved:
            if (!iDrag) break;
            iDrag->at = aEvent.position();
            if (!iDrag->active && (iDrag->at - iDrag->from).to_vec2().magnitude() >= 8.0_dip)
            {
                auto const path = aPath();
                if (!path || path->empty()) { iDrag.reset(); break; }
                iDrag->path = *path;
                iDrag->active = true;
            }
            if (iDrag->active)
            {
                iDrag->place = place_at(iDrag->at, iDrag->path);
                update();
            }
            break;
        case ng::mouse_event_type::ButtonReleased:
            if (auto const done = std::exchange(iDrag, std::nullopt); done && done->active)
            {
                if (aEvent.is_left_button() && done->place) later([this, path = done->path, place = *done->place] { drop(path, place); });
                update();
            }
            break;
        default:
            break;
        }
    }

    std::optional<main_window::drop_place> main_window::place_at(ng::point const& aPosition, fs::path const& aPath)
    {
        auto const d = where(aPath);
        for (auto* p : panes())
        {
            auto page = p->tabs->non_client_rect();
            if (!page.contains(aPosition)) continue;
            bool const own = d && d->first == p;
            auto const count = p->tabs->tab_count();
            if (count != 0)
            {
                auto const bar = p->tabs->tab_bar().as_widget().non_client_rect();
                if (aPosition.y < bar.bottom())
                {
                    // before the first tab that has its middle to the right of the mouse
                    std::uint32_t index = 0;
                    ng::rect line;
                    for (; index < count; ++index)
                    {
                        auto const tab = p->tabs->tab(index).as_widget().non_client_rect();
                        bool const before = aPosition.y < tab.bottom() && aPosition.x < tab.center().x;
                        line = ng::rect{ ng::point{ (before ? tab.left() : tab.right()) - 1.0_dip, tab.top() }, ng::size{ 2.0_dip, tab.height() } };
                        if (before) break;
                    }
                    if (own)
                        if (auto const old = p->tabs->index_of(d->second->tab()); index == old || index == old + 1) return {};
                    return drop_place{ p, side::Centre, index, line };
                }
                page.cy = page.bottom() - bar.bottom();
                page.y = bar.bottom();
            }
            if (own && count == 1) return {}; // (it's all that is there)
            if (count != 0)
            {
                // a quarter of the way in from the nearest side splits the pane
                auto const x = (aPosition.x - page.x) / page.cx, y = (aPosition.y - page.y) / page.cy;
                auto const nearest = std::min({ x, 1.0 - x, y, 1.0 - y });
                if (nearest < 0.25)
                {
                    auto const where = nearest == x ? side::Left : nearest == 1.0 - x ? side::Right : nearest == y ? side::Top : side::Bottom;
                    auto shown = page;
                    if (where == side::Left || where == side::Right) shown.cx /= 2.0;
                    else shown.cy /= 2.0;
                    if (where == side::Right) shown.x += shown.cx;
                    if (where == side::Bottom) shown.y += shown.cy;
                    return drop_place{ p, where, {}, shown };
                }
            }
            if (own) return {};
            return drop_place{ p, side::Centre, {}, page };
        }
        return {};
    }

    void main_window::drop(fs::path const& aPath, drop_place const& aPlace)
    {
        auto const all = panes();
        if (std::find(all.begin(), all.end(), aPlace.in) == all.end()) return;
        auto* target = aPlace.where == side::Centre ? aPlace.in : &split(*aPlace.in, aPlace.where);
        auto d = where(aPath);
        if (!d)
        {
            iActive = target;
            open(aPath);
            if (!(d = where(aPath))) return; // (it may be open in another window)
        }
        auto index = aPlace.index;
        if (d->first == target)
        {
            if (!index) return;
            if (auto const old = target->tabs->index_of(d->second->tab()); *index == old || *index == old + 1) return;
        }
        if (auto const x = find(aPath)) move(*x, *target, index);
        else if (auto const p = find_pdf(aPath)) move(*p, *target, index);
    }

    void main_window::paint_drag(ng::i_graphics_context& aGc)
    {
        if (!iDrag || !iDrag->active) return;
        auto const& palette = iApp.current_style().palette();
        // (only over what is being painted again: it's translucent, so it would get darker anywhere else)
        ng::scoped_scissor const scissor{ aGc, update_rect() };
        auto const accent = palette.color(ng::color_role::Selection);
        if (auto const& place = iDrag->place)
            aGc.fill_rect(place->shown, place->index ? accent : accent.with_alpha(0.35));
        if (iDrag->files) return; // (the other program shows what's being dragged)
        ng::string const name{ path_to_utf8(iDrag->path.filename()) };
        auto const extents = aGc.text_extent(name, font());
        ng::rect const label{ iDrag->at + ng::point{ 12.0_dip, 12.0_dip }, extents + ng::size{ 12.0_dip, 6.0_dip } };
        aGc.fill_rect(label, palette.color(ng::color_role::Base));
        aGc.draw_rect(label, ng::pen{ accent, 1.0 });
        aGc.draw_text(label.top_left() + ng::point{ 6.0_dip, 3.0_dip }, name, font(), ng::text_format{ palette.color(ng::color_role::Text) });
    }

    // between the colour that lists and so on are written on, and the window's
    void main_window::set_paper(document& aDocument)
    {
        auto const& palette = iApp.current_style().palette();
        auto const paper = palette.color(ng::color_role::Base).mid(palette.color(ng::color_role::Theme));
        aDocument.page->as_widget().set_background_color(paper); // (its tab too, when it's selected; the text has no colour of its own behind it)
    }
}
