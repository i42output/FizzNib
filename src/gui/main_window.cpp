// FizzNib - the main window
// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"

#include <neogfx/app/file_dialog.hpp>
#include <neogfx/app/i_resource_manager.hpp>
#include <neogfx/gui/dialog/dialog.hpp>
#include <neogfx/hid/i_surface_manager.hpp>
#include <neogfx/gui/dialog/message_box.hpp>
#include <neogfx/hid/i_keyboard.hpp>
#include <neogfx/hid/i_mouse.hpp>
#include <neogfx/gui/dialog/print_dialog.hpp>
#include <neogfx/gui/widget/text_edit_printable.hpp>
#include <neogfx/gfx/image.hpp>
#include <neogfx/gui/widget/image_widget.hpp>
#include <neogfx/gui/window/context_menu.hpp>
#include <neogfx/gui/window/i_native_window.hpp>

#include <algorithm>
#include <charconv>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace fizznib
{
    namespace
    {
    }

    namespace
    {
        autocorrect_options correction_options(preferences const& aPreferences)
        {
            autocorrect_options o;
            o.quotes = to_utf32(aPreferences.text("editor.writing.quotes"));
            return o;
        }
    }

    namespace
    {
        // three quarters of the screen, the first time: after that the window is as it was left (see remember_geometry)
        ng::size default_size()
        {
            return (ng::service<ng::i_surface_manager>().display().rect().extents() * 0.75).ceil();
        }
    }

    main_window::main_window(session& aSession, std::size_t aNumber, std::vector<std::string> const& aContents) :
        ng::drag_drop_target<ng::window>{ default_size(), ng::string{ "FizzNib" } },
        iSession{ aSession },
        iNumber{ aNumber },
        iApp{ aSession.app },
        iSettings{ aSession.options },
        iPreferences{ aSession.chosen },
        iWorkspace{ aSession.files },
        iBibliography{ aSession.references },
        iDictionary{ aSession.words },
        iSpelling{ aSession.spelling },
        iAutocorrect{ aSession.autocorrect },
        iLog{ aSession.log },
        iBibliographyPath{ aSession.referencesPath },
        iDark{ aSession.dark },
        iAutoSave{ aSession.autoSave },
        iLineNumbers{ aSession.lineNumbers },
        iMenus{ menu_layout() },
        iToolbar{ toolbar_layout() },
        iStatus{ *this, ng::status_bar::style::DisplayMessage | ng::status_bar::style::DisplaySizeGrip },
        iStatusLayout{ iStatus.permanent_layout() },
        iLoading{ iStatusLayout },
        iTimerText{ iStatusLayout },
        iTargetBar{ iStatusLayout, ng::size{ 64.0_dip, 8.0_dip } },
        iCountsArea{ iStatusLayout },
        iCountsLayout{ iCountsArea },
        iCounts{ iCountsLayout },
        iPanes{ client_layout() },
        iLeft{ iPanes.layout() },
        iFilesLayout{ iLeft.add_tab_page(tr("Files")).as_widget() },
        iFilter{ iFilesLayout },
        iFiles{ iFilesLayout },
        iSearchLayout{ iLeft.add_tab_page(tr("Search")).as_widget() },
        iQuery{ iSearchLayout },
        iResults{ iSearchLayout },
        iTagsLayout{ iLeft.add_tab_page(tr("Tags")).as_widget() },
        iTags{ iTagsLayout },
        iCentre{ iPanes.layout() },
        iCentreLayout{ iCentre },
        iRight{ iPanes.layout() },
        iOutlineLayout{ iRight.add_tab_page(tr("Contents")).as_widget() },
        iOutline{ iOutlineLayout },
        iRelatedLayout{ iRight.add_tab_page(tr("Links")).as_widget() },
        iRelated{ iRelatedLayout },
        iReferencesLayout{ iRight.add_tab_page(tr("References")).as_widget() },
        iReferences{ iReferencesLayout },
        iTimer{ *this, [this](ng::widget_timer& aTimer) { aTimer.again(); tick(); }, std::chrono::milliseconds{ 50 } },
        iFizzTimer{ *this, [this](ng::widget_timer& aTimer) { show_fizz(aTimer); }, std::chrono::milliseconds{ 33 } }
    {
        // (a horizontal splitter is only as tall as it must be unless it's told otherwise)
        iLoading.set_size_policy(ng::size_constraint::Minimum);
        iLoading.text_label().set_font_role(ng::font_role::StatusBar);
        iTimerText.set_font_role(ng::font_role::StatusBar);
        iTimerText.set_ignore_mouse_events(false);
        iCounts.set_font_role(ng::font_role::StatusBar);
        iEvents += title_bar().painting()([this](ng::i_graphics_context& aGc) { iFizz.paint(aGc, title_bar().client_rect()); });
        iStatusLayout.set_spacing(ng::size{ 12.0_dip, 0.0 });
        for (auto* w : std::initializer_list<ng::i_widget*>{ &iTimerText, &iTargetBar, &iCountsArea })
            iEvents += w->mouse_event()([this](ng::mouse_event const& aEvent)
                {
                    if (aEvent.type() == ng::mouse_event_type::ButtonDoubleClicked && aEvent.is_left_button()) later([this] { show_statistics(false); });
                });
        iCountsArea.set_size_policy(ng::size_constraint::Minimum);
        iCountsArea.set_padding(ng::padding{});
        iCountsLayout.set_padding(ng::padding{});
        for (auto* w : std::initializer_list<ng::i_widget*>{ &iTimerText, &iTargetBar }) w->hide();
        iLoading.set_padding(ng::padding{});
        iLoading.layout().set_padding(ng::padding{});
        iStatusLayout.set_padding(ng::padding{});
        iTimerText.set_padding(ng::padding{});
        iTimerText.text_widget().set_font(iTimerText.text_widget().font().with_style(ng::font_style::Bold).with_outline({ target_outline() }));
        iLoading.hide();
        iPanes.set_size_policy(ng::size_constraint::Expanding);
        iLeft.set_size_policy(ng::size_constraint::Expanding);
        iRight.set_size_policy(ng::size_constraint::Expanding);
        for (auto* tabs : { &iLeft, &iRight })
            tabs->set_minimum_size(ng::size{ 80.0_dip, 80.0_dip });
        iCentre.set_size_policy(ng::size_constraint::Expanding);
        iRootPane = make_pane();
        iActive = iRootPane.get();
        iCentreLayout.add_at(0, *iRootPane->tabs);
        iEvents += PaintOverlay([this](ng::i_graphics_context& aGc) { paint_drag(aGc); });
        iEvents += ng::service<ng::i_keyboard>().key_pressed()([this](ng::scan_code_e aScanCode, ng::key_code_e, ng::key_modifier)
            {
                if (iDrag && aScanCode == ng::ScanCode_ESCAPE) { iDrag.reset(); update(); }
                else if (auto const d = aScanCode == ng::ScanCode_ESCAPE ? current() : nullptr; d && d->find.visible() && d->find.has_keyboard())
                    later([this, path = d->view.path()] { if (auto const x = find(path)) find_command(*x, find_bar::command::Close); });
            });
        iEvents += iFiles.Mouse([this](ng::mouse_event const& aEvent)
            {
                drag(aEvent, [this]() -> std::optional<fs::path> { if (auto const f = iFiles.pressed_file(); !f.empty()) return path_from_utf8(f); return {}; });
            });
        iLeft.set_weight(ng::size{ 22.0, 1.0 });
        iCentre.set_weight(ng::size{ 56.0, 1.0 });
        iRight.set_weight(ng::size{ 22.0, 1.0 });
        iCentreLayout.set_padding(ng::padding{ 0.0 });

        make_menus();
        make_toolbar();
        set_dark(iDark);

        iEvents += iFilter.TextChanged([this]() { later([this] { list_files(); }); });
        // (without this Enter is for the window's default button, and never gets to a single line's text)
        iQuery.set_focus_policy(iQuery.focus_policy() | ng::focus_policy::ConsumeReturnKey);
        iEvents += iQuery.CanAcceptText([](ng::i_string const&, bool& aCan) { aCan = true; });
        iEvents += iQuery.AcceptText([this](ng::i_string const&) { later([this] { show_search(); }); });
        // snippets: files in the settings folder's snippets folder, named after them
        load_snippets();
        iFiles.on_menu = [this](std::string const& aPlace, ng::point const& aWhere) { file_menu(aPlace, iFiles.to_window_coordinates(aWhere) + window_position()); };
        iTags.on_menu = [this](std::string const& aPlace, ng::point const& aWhere) { tag_menu(aPlace, iTags.to_window_coordinates(aWhere) + window_position()); };
        iToolbar.show(iPreferences.flag("general.appearance.toolbar"));
        list_files();
        std::size_t line = 0;
        restore(*iRootPane, aContents, line);
        show_panels();
        iActive = panes().front();
        show_sidebar();
        show_status();
        center(false);
        auto const name = aNumber == 1 ? std::string{ "window" } : "window-" + std::to_string(aNumber);
        // (a new window isn't exactly on top of the others)
        if (std::error_code ec; aNumber > 1 && !fs::exists(settings_folder() / name, ec) && is_surface())
            surface().move_surface(surface().surface_position() + ng::point{ 32.0_dip * (aNumber - 1), 32.0_dip * (aNumber - 1) });
        remember_geometry(name);
        iEvents += ObjectAcceptable([this](ng::i_drag_drop_object const& aObject, ng::optional_point const& aWhere, ng::drop_operation& aHow)
            {
                // (not while a dialog is open)
                if (aObject.ddo_type() != ng::i_drag_drop_file_list::otid() || !has_native_window() || !native_window().enabled()) return;
                aHow = ng::drop_operation::Copy;
                if (aWhere) files_dragged(static_cast<ng::i_drag_drop_file_list const&>(aObject), *aWhere);
            });
        iEvents += ObjectDropped([this](ng::i_drag_drop_object const& aObject, ng::optional_point const& aWhere)
            {
                if (aObject.ddo_type() != ng::i_drag_drop_file_list::otid()) return;
                iDrag.reset();
                update();
                std::vector<fs::path> files;
                for (auto const& f : static_cast<ng::i_drag_drop_file_list const&>(aObject).file_paths()) files.push_back(path_from_utf8(f.to_std_string()));
                later([this, files, where = aWhere ? std::optional<ng::point>{ *aWhere } : std::nullopt] { activate(); files_dropped(files, where); });
            });
        try { enable_drag_drop_target(); } catch (std::exception const& e) { note(e.what()); }
        keep_in_tray();
#ifdef _WIN32
        // the title bar is neoGFX's: this is for the taskbar and Alt+Tab (see fizznib.rc)
        if (is_surface())
        {
            auto const handle = static_cast<HWND>(surface().as_surface_window().native_window().native_handle());
            for (auto const& [kind, width, height] : { std::tuple{ ICON_BIG, SM_CXICON, SM_CYICON }, std::tuple{ ICON_SMALL, SM_CXSMICON, SM_CYSMICON } })
                if (auto const icon = ::LoadImageW(::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, ::GetSystemMetrics(width), ::GetSystemMetrics(height), LR_SHARED))
                    ::SendMessageW(handle, WM_SETICON, static_cast<WPARAM>(kind), reinterpret_cast<LPARAM>(icon));
        }
#endif
    }

    main_window::~main_window()
    {
        iClosing = true;
        iTimer.cancel();
        iFizzTimer.cancel();
        // (or their shortcuts would still be found; what shows them has them until it goes too)
        for (auto const& c : iCommands) iApp.remove_action(*c.second.action);
    }

    void main_window::close()
    {
        if (!is_closed() && !iClosing)
        {
            // the last window to close is what the next session starts with, or all of them if they're closed together
            bool const last = std::none_of(iSession.windows.begin(), iSession.windows.end(), [this](auto const& w) { return w.get() != this && !w->iClosing; });
            if (!iSession.exiting)
                try { iSession.remember(last ? nullptr : this); } catch (std::exception const&) {}
            for (auto const& d : iDocuments)
                if (d->view.dirty() && !save(*d, true))
                    return; // (still open, with its text)
            if (last && !iSession.exiting && iSession.icon && !hidden()) { hide(); if (iStatistics) iStatistics->hide(); return; } // (until it's wanted again: see come_back)
            iClosing = true;
        }
        iWaiting.reset();
        iStatistics.reset();
        ng::window::close();
    }

    void main_window::error(std::string const& aText) { note(aText); ng::message_box::error(top(), "FizzNib", tr(aText)); }

    void main_window::show_progress()
    {
        // the document that can be seen's, otherwise any other's
        std::optional<double> progress;
        if (auto const d = current()) progress = d->view.progress();
        for (auto d = iDocuments.begin(); !progress && d != iDocuments.end(); ++d) progress = (*d)->view.progress();
        if (progress) iLoading.set_value(*progress * 100.0);
        if (iLoading.visible() != progress.has_value())
        {
            // (no higher than the text beside it, so that the status bar's height stays the same)
            auto const height = iCounts.minimum_size().cy;
            iLoading.bar_widget().set_minimum_size(ng::size{ 100.0_dip, std::min(height, static_cast<double>(12.0_dip)) });
            iLoading.set_minimum_size(ng::size{ 160.0_dip, height });
            iLoading.set_maximum_size(ng::size{ 160.0_dip, height });
            iLoading.show(progress.has_value());
        }
        if (!progress) iWaiting.reset();
        else if (!iWaiting) iWaiting.emplace(*this, ng::mouse_system_cursor::Wait);
    }

    void main_window::later(std::function<void()> aFunction) { iLater.push_back(std::move(aFunction)); }

    void main_window::tick()
    {
        if (iClosing) return;
        for (auto const& f : std::exchange(iLater, {}))
        {
            f();
            if (iClosing) return;
        }
        if (iSession.busy == 0) std::erase_if(iSession.windows, [this](auto const& w) { return w.get() != this && w->iClosing && w->is_closed(); });
        // (the mouse button may have been let go of where this isn't told of it)
        if (iDrag && !iDrag->files && (ng::service<ng::i_mouse>().button_state() & ng::mouse_button::Left) == ng::mouse_button::None)
        {
            iDrag.reset();
            update();
        }
        show_progress();
        if (!iFizzTimerRuns && fizzing()) { iFizzTimerRuns = true; iFizzTimer.again(); }
        check_panes();
        iSession.apply_preferences();
        iSession.open_requests();
        if (iClosing) return;
        if (iExport.valid() && iExport.wait_for(std::chrono::seconds{ 0 }) == std::future_status::ready)
        {
            auto const problem = iExport.get();
            if (!iExportCopy.empty()) { std::error_code ec; fs::remove(std::exchange(iExportCopy, {}), ec); }
            if (problem.empty())
            {
                tell(say("Exported {1}", { path_to_utf8(iExportTarget) }));
                if (iPreferences.flag("export.documents.open")) try { open_externally(path_to_utf8(iExportTarget)); } catch (std::exception const&) {}
            }
            else { iStatus.clear_message(); error(say("The export failed.") + "\n\n" + problem); }
        }
        if (iProgram.valid() && iProgram.wait_for(std::chrono::seconds{ 0 }) == std::future_status::ready)
        {
            if (!iProgramFile.empty()) { std::error_code ec; fs::remove(std::exchange(iProgramFile, {}), ec); }
            program_ended();
            if (iClosing) return;
        }
        if (iGrammar.valid() && iGrammar.wait_for(std::chrono::seconds{ 0 }) == std::future_status::ready)
        {
            grammar_checked();
            if (iClosing) return;
        }
        for (auto const& d : iDocuments) // (those that can be seen: the tab selected in each pane)
        {
            if (!d->in->tabs->is_tab_selected() || &d->in->tabs->selected_tab() != &d->page->tab()) continue;
            if (std::exchange(d->colorsPending, false)) d->view.set_colors(iPreferences.colors(iDark));
            if (d->zoom != iSession.zoom) set_text_size(*d);
            if (iRendered && !d->renderPending && d->renderedScroll)
            {
                auto const& bar = d->rendered.vertical_scrollbar();
                auto const& was = d->renderedAt;
                // (if that's all that's different then it's been scrolled by hand)
                if (was[1] != 0.0 && bar.position() != was[0] && bar.maximum() == was[1] && bar.page() == was[2]) d->renderedScroll.reset();
                else
                {
                    scroll_view_to(d->rendered, *d->renderedScroll);
                    d->renderedAt = { bar.position(), bar.maximum(), bar.page() };
                }
            }
            if (iRendered && d->renderPending && d->view.settled()) { render(*d); break; }
        }
        auto const now = std::chrono::steady_clock::now();
        if (now >= iNextCheck)
        {
            iNextCheck = now + std::chrono::seconds{ 3 };
            check_disk();
            check_dark_mode();
            if (iApp.in_exec() && iDialogs.empty() && is_active() && !iSettings.get_bool("welcomed", false)) welcome();
            if (iClosing) return;
            check_update();
            if (iClosing) return;
        }
        if (now >= iNextSecond)
        {
            iNextSecond = now + std::chrono::milliseconds{ 500 };
            bool const next = iPomodoro.update(now);
            show_timer();
            check_target();
            refresh_statistics();
            iSounds.rest();
            if (next)
            {
                if (iPreferences.flag("editor.timer.sound")) play_sound("editor.timer.sound_file", timer_sound, 2.0);
                ng::message_box::information(top(), tr("Timer"), tr(iPomodoro.current() == pomodoro::phase::Work ? "Back to work." : "Time for a break."));
                if (iClosing) return;
            }
        }
        if (iAutoSave && now >= iNextSave)
        {
            iNextSave = now + std::chrono::milliseconds{ 500 };
            std::chrono::seconds const delay{ iPreferences.number("general.files.autosave_delay") };
            for (auto const& d : iDocuments)
                if (d->view.idle() >= delay && d->view.dirty() && !d->conflict) save(*d, false);
        }
    }

    ng::i_action& main_window::command(ng::i_menu& aMenu, std::string const& aText, std::string const& aShortcut, std::function<void()> aFunction, std::function<bool()> aOn)
    {
        ng::ref_ptr<ng::i_action> const action = ng::make_ref<ng::action>(tr(aText));
        iApp.add_action(action);
        if (auto const keys = shortcut(aText, aShortcut); !keys.empty())
            try { action->set_shortcut(ng::string{ keys }); } catch (std::exception const&) {}
        // (each window has the same commands, and the first with a shortcut gets it whichever is active: so it's passed on to that one)
        action->triggered([this, aText]()
            {
                // (or to none, if it's a dialog that's active: shortcuts still work then)
                main_window* window = nullptr;
                for (auto const& w : iSession.windows) if (!w->iClosing && w->is_active()) window = w.get();
                if (window == nullptr || !window->iDialogs.empty()) return;
                // (unless it's one of Vim's or Emacs' keys, and those are wanted)
                if (auto const d = window->current(); d && d->view.wants(window->shortcut(aText, window->iCommands.at(aText).standard))) return;
                if (window->iCommands.at(aText).action->is_enabled()) window->later(window->iCommands.at(aText).function);
            });
        aMenu.add_action(*action);
        iCommands[aText] = { action, aFunction, aShortcut, iNeeds, aOn };
        return *action;
    }

    void main_window::make_menus()
    {
        // neoGFX's own file actions have some of the shortcuts used here, and would be found first
        for (auto* action : { &iApp.action_file_new(), &iApp.action_file_open(), &iApp.action_file_close(), &iApp.action_file_close_all(),
            &iApp.action_file_save(), &iApp.action_file_save_all(), &iApp.action_file_exit() })
            action->disable();

        // (what those that follow need: the others are disabled until it's there)
        auto const need = [this](needs aNeeds) { iNeeds = aNeeds; };
        auto& file = iMenus.add_sub_menu(tr("&File"));
        command(file, "&New Note", "Ctrl+N", [this] { new_document(); });
        command(file, "&Open File...", "Ctrl+O", [this]
            {
                if (auto const paths = ng::open_file_dialog(*this, ng::file_dialog_spec{ say("Open File"), {}, { "*.md", "*.markdown", "*.txt", "*.qmd", "*.rmd" }, say("Markdown Files") }))
                    for (auto const& p : *paths) open(path_from_utf8(p));
            });
        need(needs::Folder);
        command(file, "New Note from Tem&plate...", "Ctrl+Alt+N", [this] { new_from_template(); });
        need(needs::Nothing);
        command(file, "Open &Recent...", "Ctrl+R", [this] { open_recent(); });
        command(file, "Open &Workspace...", "Ctrl+Shift+O", [this]
            {
                if (auto const folder = ng::select_folder_dialog(*this, tr("Open Workspace"))) open_folder(path_from_utf8(*folder));
            });
        need(needs::Workspace);
        command(file, "Close Wor&kspace", "", [this] { close_folder(); });
        file.add_separator();
        need(needs::Document);
        command(file, "&Save", "Ctrl+S", [this] { if (auto const d = current()) save(*d, true); });
        command(file, "Save A&ll", "Ctrl+Shift+S", [this] { save_all(); });
        need(needs::Tab);
        command(file, "&Close Tab", "Ctrl+W", [this] { if (auto const d = current()) close_tab(*d); else if (auto const p = current_pdf()) close_tab(*p); });
        file.add_separator();
        need(needs::Document);
        auto& exports = file.add_sub_menu(tr("&Export"));
        for (auto const& f : export_formats())
            command(exports, f.name + "...", "", [this, f] { export_document(f); });
        exports.add_separator();
        command(exports, "Textbundle...", "", [this] { export_bundle(false); });
        command(exports, "Textpack...", "", [this] { export_bundle(true); });
        exports.add_separator();
        command(exports, "With Profile...", "", [this] { export_with_profile(); });
        need(needs::Folder);
        command(file, "&Import...", "", [this] { import_document(); });
        command(file, "Import Te&xtbundle...", "", [this] { import_bundle(); });
        need(needs::Document);
        command(file, "&Print...", "Ctrl+Alt+Shift+P", [this] { print_document(); });
        need(needs::Nothing);
        command(file, "Open &Bibliography...", "", [this]
            {
                auto const paths = ng::open_file_dialog(*this, ng::file_dialog_spec{ say("Open Bibliography"), {}, { "*.bib", "*.json" }, say("BibTeX and CSL JSON Files") });
                if (paths && !paths->empty()) open_bibliography(path_from_utf8(paths->front()));
            });
        file.add_separator();
        need(needs::Document);
        command(file, "Rena&me...", "F2", [this] { rename_document(); });
        command(file, "Mo&ve to Folder...", "", [this] { move_document(); });
        command(file, "D&uplicate", "", [this] { duplicate_document(); });
        command(file, "Move to T&rash", "", [this] { delete_document(); });
        need(needs::Folder);
        command(file, "New &Folder...", "", [this] { new_folder(); });
        file.add_separator();
        auto& projects = file.add_sub_menu(tr("Pro&ject"));
        command(projects, "Edit Project...", "", [this] { edit_project(); });
        need(needs::Document);
        command(projects, "Export Project...", "", [this] { export_project(); });
        file.add_separator();
        need(needs::Nothing);
        command(file, "Ne&w Window", "Ctrl+Shift+N", [this] { iSession.new_window(); });
        command(file, "Close W&indow", "Alt+F4", [this] { close(); });
        command(file, "E&xit", "Ctrl+Q", [this] { iSession.exit(); });

        iApp.add_standard_menu(iMenus, ng::standard_menu::Edit);

        auto& go = iMenus.add_sub_menu(tr("&Go"));
        need(needs::Tab);
        command(go, "&Find in Document", "Ctrl+F", [this] { toggle_find(); });
        command(go, "Find &Next", "F3", [this] { find_text(true); });
        command(go, "Find &Previous", "Shift+F3", [this] { find_text(false); });
        need(needs::Workspace);
        command(go, "Search &Workspace", "Ctrl+Shift+F", [this] { iSearchIn.clear(); show_left(1); iQuery.set_focus(); iQuery.select_all(); });
        need(needs::Folder);
        command(go, "Search This &Folder", "", [this] { iSearchIn = current_folder(); show_left(1); iQuery.set_focus(); iQuery.select_all(); });
        need(needs::Workspace);
        command(go, "&Replace in Results...", "Ctrl+Shift+R", [this] { replace_in_results(); });
        auto const needed = std::exchange(iNeeds, needs::Replaced);
        command(go, "&Undo Replace in Results", "", [this] { undo_replace_in_results(); });
        iNeeds = needed;
        command(go, "F&ilter Files", "Ctrl+P", [this] { show_left(0); iFilter.set_focus(); iFilter.select_all(); });
        go.add_separator();
        command(go, "&Links between Documents...", "Ctrl+Alt+G", [this] { show_graph(); });
        need(needs::Nothing);
        command(go, "&Command...", "Ctrl+Shift+P", [this] { run_a_command(); });
        go.add_separator();
        need(needs::Tabs);
        command(go, "Next Tab", "Ctrl+Tab", [this] { if (iActive->tabs->has_tabs()) iActive->tabs->select_next_tab(); });
        command(go, "Previous Tab", "Ctrl+Shift+Tab", [this] { if (iActive->tabs->has_tabs()) iActive->tabs->select_previous_tab(); });

        need(needs::Document);
        auto& form = iMenus.add_sub_menu(tr("F&ormat"));
        auto const mark = [&](std::string const& aText, std::string const& aShortcut, std::u32string const& aMark)
            { command(form, aText, aShortcut, [this, aMark] { format([&](std::u32string_view t, selection s) { return toggle_inline(t, s, aMark); }); }); };
        auto const prefix = [&](std::string const& aText, std::string const& aShortcut, std::u32string const& aPrefix)
            { command(form, aText, aShortcut, [this, aPrefix] { format([&](std::u32string_view t, selection s) { return toggle_line_prefix(t, s, aPrefix); }); }); };
        mark("&Bold", "Ctrl+B", U"**");
        mark("&Italic", "Ctrl+I", U"*");
        mark("&Code", "Ctrl+Shift+C", U"`");
        mark("&Highlight", "Ctrl+Shift+H", U"==");
        mark("&Strikethrough", "", U"~~");
        form.add_separator();
        auto& headings = form.add_sub_menu(tr("H&eading"));
        for (int level = 0; level <= 6; ++level)
            command(headings, level == 0 ? std::string{ "None" } : "Heading " + std::to_string(level), "Ctrl+" + std::to_string(level),
                [this, level] { format([&](std::u32string_view t, selection s) { return set_heading(t, s, level); }); });
        prefix("Bulleted &List", "Ctrl+Shift+L", U"- ");
        prefix("&Task List", "Ctrl+T", U"- [ ] ");
        prefix("Block &Quote", "Ctrl+Shift+Q", U"> ");
        form.add_separator();
        command(form, "Lin&k", "Ctrl+K", [this] { format([](std::u32string_view t, selection s) { return insert_link(t, s); }); });
        command(form, "Ima&ge...", "Ctrl+Shift+I", [this] { insert_image_file(); });
        command(form, "Foot&note", "Ctrl+Alt+F", [this] { format([](std::u32string_view t, selection s) { return insert_footnote(t, s.last); }); });
        command(form, "Insert I&D", "", [this]
            {
                auto const id = to_utf32(make_id());
                format([&](std::u32string_view, selection s) { return edit{ s.first, s.last, id, { s.first + id.size(), s.first + id.size() } }; });
            });
        auto const section = [this](bool aUp)
        {
            auto const d = current();
            if (!d) return;
            auto const text = d->view.contents();
            auto const headings = analyse(text).headings;
            auto const at = d->view.selected().first;
            std::size_t h = headings.size();
            for (std::size_t i = 0; i < headings.size() && headings[i].position <= at; ++i) h = i;
            if (h == headings.size()) return;
            auto const level = headings[h].level;
            // before the previous heading of the same level, or after the next one's section, within the same parent
            std::size_t before = headings.size();
            if (aUp)
            {
                auto i = h;
                while (i-- > 0 && headings[i].level >= level) if (headings[i].level == level) { before = i; break; }
                if (before == headings.size()) return;
            }
            else
            {
                auto next = h + 1;
                while (next < headings.size() && headings[next].level > level) ++next;
                if (next == headings.size() || headings[next].level < level) return;
                before = next + 1;
                while (before < headings.size() && headings[before].level > level) ++before;
            }
            d->view.replace_all_text(move_section(text, headings, h, before));
        };
        form.add_separator();
        command(form, "Move Section &Up", "Ctrl+Alt+Up", [section] { section(true); });
        command(form, "Move Section &Down", "Ctrl+Alt+Down", [section] { section(false); });

        auto& tableMenu = iMenus.add_sub_menu(tr("&Table"));
        auto const change = [this](std::function<void(table&, std::size_t, std::size_t)> f) { return [this, f] { if (auto const d = current()) d->view.edit_table(f); }; };
        command(tableMenu, "&Insert Table", "Ctrl+Alt+T", [this] { format([](std::u32string_view t, selection s)
            {
                auto const text = (s.first > 0 && t[s.first - 1] != U'\n' ? std::u32string{ U"\n\n" } : std::u32string{}) + format_table(make_table(3, 3)) + U"\n";
                auto const caret = s.first + text.find(U'|') + 2;
                return edit{ s.first, s.last, text, { caret, caret } };
            }); });
        need(needs::Table);
        command(tableMenu, "&Tidy", "", change([](table&, std::size_t, std::size_t) {}));
        tableMenu.add_separator();
        command(tableMenu, "Insert Row &Above", "", change([](table& t, std::size_t r, std::size_t) { insert_row(t, r); }));
        command(tableMenu, "Insert Row &Below", "", change([](table& t, std::size_t r, std::size_t) { insert_row(t, r + 1); }));
        command(tableMenu, "&Delete Row", "", change([](table& t, std::size_t r, std::size_t) { remove_row(t, r); }));
        command(tableMenu, "Insert Column to the &Left", "", change([](table& t, std::size_t, std::size_t c) { insert_column(t, c); }));
        command(tableMenu, "Insert Column to the &Right", "", change([](table& t, std::size_t, std::size_t c) { insert_column(t, c + 1); }));
        command(tableMenu, "Delete &Column", "", change([](table& t, std::size_t, std::size_t c) { remove_column(t, c); }));
        tableMenu.add_separator();
        command(tableMenu, "Align Left", "", change([](table& t, std::size_t, std::size_t c) { t.alignments[c] = column_alignment::Left; }));
        command(tableMenu, "Align Centre", "", change([](table& t, std::size_t, std::size_t c) { t.alignments[c] = column_alignment::Centre; }));
        command(tableMenu, "Align Right", "", change([](table& t, std::size_t, std::size_t c) { t.alignments[c] = column_alignment::Right; }));

        auto& tools = iMenus.add_sub_menu(tr("T&ools"));
        need(needs::Document);
        auto& changes = tools.add_sub_menu(tr("&Transform"));
        for (auto const& t : transforms())
            command(changes, t.name, "", [this, which = t.which] { if (auto const d = current()) d->view.transform_selection(which); });
        need(needs::Nothing);
        command(tools, "Pre&ferences...", "Ctrl+Alt+S", [this] { iPreferences.show(*this); });
        command(tools, "Shortc&uts...", "", [this] { change_shortcuts(); });
        command(tools, "Te&mplates, Snippets, Profiles and Commands...", "", [this] { edit_assets(); });
        need(needs::Document);
        command(tools, "R&un a Command on This Document...", "", [this] { run_custom_command(); });
        command(tools, "Formatted &References", "", [this] { format_references(); });
        tools.add_separator();
        command(tools, "&Complete", "", [this] { complete_here(); });
        need(needs::Workspace);
        command(tools, "Rename Ta&g...", "", [this] { rename_a_tag(); });
        tools.add_separator();
        need(needs::Nothing);
        command(tools, "Open &Dictionary...", "", [this] { open_dictionary(); });
        command(tools, "Check &Spelling", "F7", [this]
            {
                if (iDictionary.empty()) { open_dictionary(); return; }
                iSpelling = !iSpelling;
                each([this](document& d) { d.view.check_spelling(iSpelling ? &iDictionary : nullptr); });
            }, [this] { return iSpelling; });
        need(needs::Dictionary);
        command(tools, "&Add Word to Dictionary", "", [this]
            {
                auto const d = current();
                if (!d) return;
                auto const at = d->view.selected().first;
                d->view.settle();
                for (auto const& [first, last] : misspelt(d->view.contents(), d->view.content(), iDictionary))
                    if (at >= first && at <= last)
                    {
                        auto const word = to_utf8(d->view.contents().substr(first, last - first));
                        iDictionary.add(word);
                        auto words = iSettings.get_all("word");
                        words.push_back(word);
                        iSettings.set_all("word", words);
                        each([this](document& x) { x.view.check_spelling(iSpelling ? &iDictionary : nullptr); });
                        return;
                    }
            });
        need(needs::Document);
        command(tools, "&Look for Problems...", "F8", [this] { show_problems(); });
        command(tools, "Check Gramma&r...", "Shift+F7", [this] { check_grammar_here(); });
        need(needs::Nothing);
        command(tools, "Show &Problems", "", [this] { toggle("editor.writing.problems", "Problems"); }, [this] { return iPreferences.flag("editor.writing.problems"); });
        command(tools, "Readabilit&y", "", [this] { toggle("editor.writing.readability", "Readability"); }, [this] { return iPreferences.flag("editor.writing.readability"); });
        command(tools, "Auto&correct", "", [this]
            {
                iAutocorrect = !iAutocorrect;
                iPreferences.change("editor.writing.autocorrect", iAutocorrect);
                each([this](document& d) { d.view.set_autocorrect(iAutocorrect ? std::optional{ correction_options(iPreferences) } : std::nullopt); });
                tell(say(iAutocorrect ? "{1}: on" : "{1}: off", { say("Autocorrect") }));
            }, [this] { return iAutocorrect; });
        tools.add_separator();
        need(needs::Document);
        command(tools, "Writing Tar&get...", "", [this] { show_statistics(true); });
        need(needs::Nothing);
        command(tools, "S&tatistics", "", [this] { show_statistics(false); });
        command(tools, "&Pomodoro Timer", "", [this] { toggle_timer(); }, [this] { return iPomodoro.current() != pomodoro::phase::Stopped; });

        auto& view = iMenus.add_sub_menu(tr("&View"));
        need(needs::Document);
        command(view, "&Rendered View", "Ctrl+Alt+P", [this]
            {
                iRendered = !iRendered;
                for (auto const& d : iDocuments) { d->rendered.show(iRendered); d->renderPending = true; }
            }, [this] { return iRendered; });
        need(needs::Nothing);
        command(view, "Rendered View St&yle...", "", [this] { edit_stylesheet(); });
        auto& splits = view.add_sub_menu(tr("&Split"));
        need(needs::Tabs);
        command(splits, "Move Tab to New Pane on the &Right", "Ctrl+Alt+Right", [this] { move_to_new_pane(side::Right); });
        command(splits, "Move Tab to New Pane &Below", "", [this] { move_to_new_pane(side::Bottom); });
        need(needs::OtherPane);
        command(splits, "Move Tab to Ne&xt Pane", "Ctrl+Alt+O", [this] { move_to_next_pane(); });
        need(needs::Tab);
        command(splits, "Move Tab to New &Window", "", [this] { move_to_new_window(); });
        need(needs::Document);
        command(view, "Fold &Section", "Ctrl+Shift+[", [this] { if (auto const d = current()) d->view.fold(true); });
        command(view, "U&nfold Section", "Ctrl+Shift+]", [this] { if (auto const d = current()) d->view.fold(false); });
        command(view, "Fold &All Sections", "", [this] { if (auto const d = current()) d->view.fold_all(true); });
        command(view, "Unfold All Sec&tions", "", [this] { if (auto const d = current()) d->view.fold_all(false); });
        need(needs::Tab);
        command(view, "&Zoom In", "Ctrl+=", [this] { zoom(1); });
        command(view, "Zoom &Out", "Ctrl+-", [this] { zoom(-1); });
        command(view, "Act&ual Size", "", [this] { zoom(0); });
        need(needs::Nothing);
        command(view, "&Dark Mode", "Ctrl+Alt+L", [this] { set_dark(!iDark); }, [this] { return iDark; });
        need(needs::Nothing);
        command(view, "&Line Numbers", "", [this]
            {
                iLineNumbers = !iLineNumbers;
                iPreferences.change("general.appearance.line_numbers", iLineNumbers);
                each([this](document& d) { d.view.set_line_numbers(iLineNumbers); });
            }, [this] { return iLineNumbers; });
        command(view, "Fo&cus on Paragraph", "", [this] { iFocusMode = !iFocusMode; for (auto const& d : iDocuments) d->view.set_focus_mode(iFocusMode); }, [this] { return iFocusMode; });
        command(view, "T&ypewriter Mode", "", [this] { toggle("editor.text.typewriter", "Typewriter mode"); }, [this] { return iPreferences.flag("editor.text.typewriter"); });
        command(view, "Spaces and Ta&bs", "", [this] { toggle("editor.text.whitespace", "Spaces and tabs"); }, [this] { return iPreferences.flag("editor.text.whitespace"); });
        command(view, "Previe&ws in the Text", "", [this] { toggle("editor.text.previews", "Previews in the text"); }, [this] { return iPreferences.flag("editor.text.previews"); });
        command(view, "Formatting Toolbar for Selections", "", [this] { toggle("editor.text.tools", "Formatting toolbar"); }, [this] { return iPreferences.flag("editor.text.tools"); });
        command(view, "Tool&bar", "", [this] { toggle("general.appearance.toolbar", "Toolbar"); }, [this] { return iPreferences.flag("general.appearance.toolbar"); });
        command(view, "Distraction-&Free", "F11", [this] { set_quiet(!iQuiet); }, [this] { return iQuiet; });
        command(view, "&Files Panel", "Ctrl+Alt+1", [this] { show_panel(iLeft, iLeft.hidden()); }, [this] { return !iLeft.hidden(); });
        command(view, "&Document Panel", "Ctrl+Alt+2", [this] { show_panel(iRight, iRight.hidden()); }, [this] { return !iRight.hidden(); });
        command(view, "&Autosave", "", [this]
            {
                iAutoSave = !iAutoSave;
                iPreferences.change("general.files.autosave", iAutoSave);
                tell(say(iAutoSave ? "{1}: on" : "{1}: off", { say("Autosave") }));
            }, [this] { return iAutoSave; });

        auto& help = iMenus.add_sub_menu(tr("&Help"));
        command(help, "&Welcome...", "", [this] { welcome(); });
        command(help, "Look for a &New Version...", "", [this] { look_for_update(true); });
        command(help, "La&nguage...", "", [this]
            {
                // (each by its own name for itself)
                std::vector<std::string> codes{ "" }, all{ "English" };
                for (auto const& l : iApp.languages())
                    if (!l.to_std_string().starts_with("en")) { codes.push_back(l.to_std_string()); all.push_back(ng::native_language_name(l).to_std_string()); }
                auto const i = choose("Language", all);
                if (!i) return;
                iApp.set_language(codes[*i]);
                iApp.save_language();
                tell("Preferences will be in this language once FizzNib is started again");
                for (auto const& w : iSession.windows) if (!w->iClosing) { w->show_sidebar(); w->show_status(); }
            });
        command(help, "&Log...", "", [this] { show_log(); });
        command(help, "&About FizzNib", "", [this] { about(); });
    }

    void main_window::make_toolbar()
    {
        iToolbar.set_button_image_extents(ng::size{ 16.0_dip, 16.0_dip });
        // every icon is rasterized at the size that it's shown at, so that none is scaled when it's drawn: those drawn here are 16 pixels
        // wide before the DPI's scaling, and neoGFX's 32
        auto const scale = dpi_scale_factor();
        // icons that neoGFX hasn't got: their lines are as wide as its own icons' (1 in 20, so 1.2 in 24), and
        // straight ones are at multiples of 1.5, which with the 0.75 added are the middles of a 16 pixel icon's pixels
        auto const drawn = [](std::string const& aName, std::string const& aShapes)
        {
            auto const svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="#90CAF9" stroke-width="1.2" stroke-linecap="round" stroke-linejoin="round"><g transform='translate(0.75 0.75)'>)" + aShapes + "</g></svg>";
            auto const uri = ":/fizznib/icons/" + aName + ".svg";
            ng::service<ng::i_resource_manager>().add_resource(uri, svg.data(), svg.size());
            return uri + "?themable=true";
        };
        auto const own = [](std::string const& aName) { return ":/neogfx/resources/icons/" + aName + ".svg?themable=true"; };
        // (those that aren't wanted are found by any part of their names)
        std::vector<std::string> without;
        for (std::istringstream in{ to_lower(iPreferences.text("general.appearance.toolbar_without")) }; in;)
            if (std::string word; std::getline(in, word, ',') && !trim(word).empty()) without.push_back(trim(word));
        auto const add = [&](std::string const& aCommand, std::string const& aIcon)
        {
            std::string name = to_lower(aCommand);
            std::erase(name, '&');
            if (std::any_of(without.begin(), without.end(), [&](auto const& w) { return name.find(w) != std::string::npos; })) return;
            auto& action = *iCommands.at(aCommand).action;
            action.set_image(aIcon, aIcon.starts_with(":/neogfx/") ? scale / 2.0 : scale);
            iToolbar.add_action(action);
        };
        add("&Files Panel", drawn("files-panel", R"(<rect x="1.5" y="3" width="19.5" height="16.5" rx="2"/><line x1="9" y1="3" x2="9" y2="19.5"/><line x1="4" y1="7.5" x2="6.5" y2="7.5"/><line x1="4" y1="10.5" x2="6.5" y2="10.5"/><line x1="4" y1="13.5" x2="6.5" y2="13.5"/>)"));
        add("&Document Panel", drawn("document-panel", R"(<rect x="1.5" y="3" width="19.5" height="16.5" rx="2"/><line x1="13.5" y1="3" x2="13.5" y2="19.5"/><line x1="16" y1="7.5" x2="18.5" y2="7.5"/><line x1="16" y1="10.5" x2="18.5" y2="10.5"/><line x1="16" y1="13.5" x2="18.5" y2="13.5"/>)"));
        iToolbar.add_separator();
        add("&New Note", own("new"));
        add("&Open File...", own("open"));
        add("Open &Workspace...", drawn("workspace", R"(<rect x="1.5" y="3" width="9" height="4.5"/><rect x="13.5" y="9" width="7.5" height="4.5"/><rect x="13.5" y="16.5" width="7.5" height="4.5"/><polyline points="6,7.5 6,18 13.5,18"/><line x1="6" y1="10.5" x2="13.5" y2="10.5"/>)"));
        add("&Save", own("save"));
        iToolbar.add_separator();
        iApp.action_undo().set_image(own("undo"), scale / 2.0);
        iApp.action_redo().set_image(own("redo"), scale / 2.0);
        iToolbar.add_action(iApp.action_undo());
        iToolbar.add_action(iApp.action_redo());
        iToolbar.add_separator();
        add("&Bold", own("bold"));
        add("&Italic", own("italic"));
        add("&Code", drawn("code", R"(<polyline points="6.5,6.5 1,12 6.5,17.5"/><line x1="13" y1="4.5" x2="9.5" y2="19.5"/><polyline points="16,6.5 21.5,12 16,17.5"/>)"));
        iToolbar.add_separator();
        add("Bulleted &List", drawn("list", R"(<line x1="7.5" y1="4.5" x2="21" y2="4.5"/><line x1="7.5" y1="10.5" x2="21" y2="10.5"/><line x1="7.5" y1="16.5" x2="21" y2="16.5"/><circle cx="3" cy="4.5" r="0.8"/><circle cx="3" cy="10.5" r="0.8"/><circle cx="3" cy="16.5" r="0.8"/>)"));
        add("&Task List", drawn("task", R"(<rect x="3" y="3" width="16.5" height="16.5" rx="2"/><polyline points="7,11.5 10,14.5 15.5,8"/>)"));
        add("Block &Quote", drawn("quote", R"(<line x1="3" y1="3" x2="3" y2="19.5"/><line x1="7.5" y1="7.5" x2="21" y2="7.5"/><line x1="7.5" y1="15" x2="16.5" y2="15"/>)"));
        add("Lin&k", drawn("link", R"(<rect x="1.5" y="7.5" width="10.5" height="7.5" rx="3.75"/><rect x="10.5" y="7.5" width="10.5" height="7.5" rx="3.75"/>)"));
        add("Foot&note", drawn("footnote", R"(<line x1="1.5" y1="10.5" x2="12" y2="10.5"/><line x1="1.5" y1="16.5" x2="16.5" y2="16.5"/><polyline points="16.5,4.5 19.5,3 19.5,10.5"/>)"));
        if (iCommands.contains("&Insert Table"))
            add("&Insert Table", drawn("table", R"(<rect x="3" y="3" width="16.5" height="16.5" rx="1.5"/><line x1="3" y1="9" x2="19.5" y2="9"/><line x1="10.5" y1="3" x2="10.5" y2="19.5"/>)"));
        iToolbar.add_separator();
        add("Writing Tar&get...", drawn("target", R"(<circle cx="11.25" cy="11.25" r="9"/><circle cx="11.25" cy="11.25" r="5"/><circle cx="11.25" cy="11.25" r="1"/>)"));
        add("Search &Workspace", own("search"));
        if (iCommands.contains("&Rendered View")) add("&Rendered View", own("eye-outline"));
        if (iCommands.contains("Pre&ferences...")) add("Pre&ferences...", own("settings"));
    }

    main_window::document* main_window::current()
    {
        if (!iActive->tabs->has_tabs() || !iActive->tabs->is_tab_selected()) return nullptr;
        auto const page = &iActive->tabs->selected_tab_page();
        for (auto const& d : iDocuments) if (d->page == page) return d.get();
        return nullptr;
    }

    main_window::document* main_window::find(fs::path const& aPath)
    {
        for (auto const& d : iDocuments) if (d->view.path() == aPath) return d.get();
        return nullptr;
    }

    main_window::document* main_window::open(fs::path const& aPath, std::size_t aPosition, std::size_t aLength)
    {
        std::error_code ec;
        auto path = fs::canonical(aPath, ec);
        if (ec) path = aPath;
        if (is_pdf(path)) { open_pdf(path); return nullptr; }
        // (a document is only open once, so that there's only one text of it)
        for (auto const& w : iSession.windows)
            if (w.get() != this && !w->iClosing && w->find(path) != nullptr)
            {
                w->activate();
                return w->open(path, aPosition, aLength);
            }
        auto d = find(path);
        bool const opened = d == nullptr;
        if (opened)
        {
            auto& page = iActive->tabs->add_tab_page(ng::string{ path_to_utf8(path.filename()) });
            iDocuments.push_back(std::make_unique<document>(*iActive, page, path, iPreferences.colors(iDark)));
            d = iDocuments.back().get();
            set_paper(*d);
            watch_tab(*d);
            // (before there's any text to lay out again)
            set_text_size(*d);
            d->view.set_line_numbers(iLineNumbers);
            d->view.set_options(writing_options());
            d->find.on_command = [this, d](find_bar::command aCommand) { later([this, path = d->view.path(), aCommand] { if (auto const x = find(path)) find_command(*x, aCommand); }); };
            d->view.on_paste_image = [this](ng::image const& aImage) { later([this, aImage] { add_image(aImage); }); };
            d->view.on_key_action = [this](key_action aAction) { later([this, aAction] { do_key_action(aAction); }); };
            d->view.on_tool = [this](int aTool)
                {
                    static std::u32string const marks[]{ U"**", U"*", U"~~", U"`", U"==" };
                    later([this, aTool] { format([&](std::u32string_view t, selection s) { return aTool < 5 ? toggle_inline(t, s, marks[aTool]) : insert_link(t, s); }); });
                };
            d->view.on_zoom = [this](int aBy) { later([this, aBy] { zoom(aBy); }); };
            d->view.on_hover = [this, d](std::size_t aPosition) { return !iDialogs.empty() || !is_active() ? std::nullopt : preview(*d, aPosition); };
            d->view.set_focus_mode(iFocusMode);
            if (iAutocorrect) d->view.set_autocorrect(correction_options(iPreferences));
            if (iSpelling) d->view.check_spelling(&iDictionary);
            bool loaded;
            {
                ng::scoped_mouse_cursor const waiting{ *this, ng::mouse_system_cursor::Wait };
                loaded = d->view.load();
                if (loaded) show_progress();
            }
            if (!loaded)
            {
                close_tab(*d);
                error(say("Could not read {1}", { path_to_utf8(path) }));
                return nullptr;
            }
            d->view.on_complete = [this] { later([this] { complete_here(); }); };
            iLog.count(path, d->view.content().stats.words);
            d->view.on_changed = [this, d] { iLog.count(d->view.path(), d->view.content().stats.words); iWorkspace.update(d->view.path(), to_utf8(d->view.contents()), d->view.content()); d->renderPending = true; later([this] { show_sidebar(); show_status(); }); };
            d->view.on_moved = [this] { later([this] { show_status(); }); };
            d->view.on_citation = [this](std::string const& aKey) { later([this, aKey] { open_source(aKey); }); };
            d->view.on_follow = [this](std::string const& aTarget, bool aWiki) { later([this, aTarget, aWiki] { follow(aTarget, aWiki); }); };
        }
        remember_recent(path);
        d->rendered.show(iRendered);
        iActive = d->in;
        d->page->tab().select();
        if (aPosition != 0 || aLength != 0) d->view.go_to(aPosition, aLength);
        else if (opened)
        {
            // (as it was when it was last open)
            auto const place = iSession.place(path);
            d->view.set_place(place.caret, place.text);
            d->renderedScroll = place.rendered;
        }
        return d;
    }

    void main_window::open_pdf(fs::path const& aPath)
    {
        if (iPreferences.flag("general.files.external_pdfs") || !pdf_document::available())
        {
            try { open_externally(path_to_utf8(aPath)); } catch (std::exception const& e) { error(e.what()); }
            return;
        }
        auto p = find_pdf(aPath);
        for (std::string password; p == nullptr;)
        {
            auto& page = iActive->tabs->add_tab_page(ng::string{ path_to_utf8(aPath.filename()) });
            auto const abandon = [&] { iActive->tabs->remove_tab(iActive->tabs->index_of(page.tab())); };
            try
            {
                ng::scoped_mouse_cursor const waiting{ *this, ng::mouse_system_cursor::Wait };
                iPdfs.push_back(std::make_unique<pdf_tab>(*iActive, page, aPath, password));
                p = iPdfs.back().get();
                p->panel.view.set_scrolled(iSession.place(aPath).pdf);
            }
            catch (pdf_needs_password const& e)
            {
                abandon();
                auto const typed = ask("PDF", e.what());
                if (!typed) return;
                password = *typed;
            }
            catch (std::exception const& e) { abandon(); error(e.what()); return; }
        }
        p->panel.view.on_address = [this](std::string const& aAddress)
            { if (aAddress.starts_with("https://") || aAddress.starts_with("http://") || aAddress.starts_with("mailto:")) open_externally(aAddress); else tell(say("Not opened: {1}", { aAddress })); };
        p->panel.on_tell = [this](std::string const& aText) { tell(aText); };
        watch_tab(*p);
        remember_recent(aPath);
        iActive = p->in;
        p->page->tab().select();
    }

    main_window::pdf_tab* main_window::current_pdf()
    {
        if (!iActive->tabs->has_tabs() || !iActive->tabs->is_tab_selected()) return nullptr;
        auto const page = &iActive->tabs->selected_tab_page();
        for (auto const& p : iPdfs) if (p->page == page) return p.get();
        return nullptr;
    }

    main_window::pdf_tab* main_window::find_pdf(fs::path const& aPath)
    {
        for (auto const& p : iPdfs) if (p->panel.view.path() == aPath) return p.get();
        return nullptr;
    }

    void main_window::close_tab(pdf_tab& aPdf)
    {
        aPdf.in->tabs->remove_tab(aPdf.in->tabs->index_of(aPdf.page->tab()));
    }

    bool main_window::save(document& aDocument, bool aAsked)
    {
        auto const name = path_to_utf8(aDocument.view.path().filename());
        try
        {
            if (aDocument.view.dirty() && aDocument.view.changed_on_disk())
            {
                aDocument.conflict = true;
                if (!aAsked)
                {
                    tell(say("{1} was changed by another program: not autosaved", { name }));
                    return false;
                }
                if (ng::message_box::question(top(), tr("Save"), ng::string{ say("{1} has been changed by another program since it was opened here.", { name }) },
                    tr("Replace the other program's changes with yours?")) != ng::standard_button::Yes)
                    return false;
            }
            if (aDocument.view.dirty()) aDocument.view.save();
            aDocument.conflict = false;
            show_status();
            return true;
        }
        catch (std::exception const& e)
        {
            if (aAsked) error(e.what());
            else tell(say("Not saved: {1}", { e.what() }));
            return false;
        }
    }

    void main_window::save_all() { each([this](document& d) { save(d, true); }); }

    void main_window::close_tab(document& aDocument)
    {
        aDocument.in->tabs->remove_tab(aDocument.in->tabs->index_of(aDocument.page->tab()));
    }

    void main_window::page_removed(ng::i_tab_page& aPage)
    {
        if (iClosing) return; // (the window is going, and the documents have been saved; they may have gone already)
        auto const i = std::find_if(iDocuments.begin(), iDocuments.end(), [&](auto const& d) { return d->page == &aPage; });
        if (i == iDocuments.end()) { for (auto const& p : iPdfs) if (p->page == &aPage) iSession.note_place(p->panel.view.path(), { .pdf = p->panel.view.scrolled() }); std::erase_if(iPdfs, [&](auto const& p) { return p->page == &aPage; }); return; }
        // the tab has gone already, so its text must go somewhere: its file or, if it can't, a file beside it
        if ((**i).view.dirty())
        {
            auto& d = **i;
            try
            {
                if (d.view.changed_on_disk()) throw std::runtime_error{ say("it was changed by another program") };
                d.view.save();
            }
            catch (std::exception const& e)
            {
                std::string const why = e.what();
                auto copy = d.view.path().parent_path() / d.view.path().stem();
                copy += "-recovered-" + make_id() + ".md";
                try
                {
                    d.view.save_copy(copy);
                    later([this, copy, why] { error(say("The document could not be saved ({1}).", { why }) + "\n\n" + say("Your text is in {1}", { path_to_utf8(copy) })); });
                }
                catch (std::exception const&)
                {
                    copy = fs::temp_directory_path() / copy.filename();
                    try { d.view.save_copy(copy); } catch (std::exception const&) {}
                    later([this, copy, why] { error(say("The document could not be saved ({1}).", { why }) + "\n\n" + say("Your text should be in {1}", { path_to_utf8(copy) })); });
                }
            }
        }
        // the document's widgets are the page's, which goes as soon as this returns: so they must go now, before it
        iSession.note_place((**i).view.path(), (**i).place());
        auto gone = std::move(*i);
        iDocuments.erase(i);
        gone.reset();
        later([this] { show_sidebar(); show_status(); });
    }

    void main_window::new_document()
    {
        fs::path folder;
        if (auto const d = current()) folder = d->view.path().parent_path();
        else if (!iWorkspace.folders().empty()) folder = iWorkspace.folders().front();
        else if (auto const chosen = ng::select_folder_dialog(*this, tr("Folder for the New Note"))) folder = path_from_utf8(*chosen);
        else return;
        new_document_in(folder);
    }

    void main_window::new_document_in(fs::path const& folder)
    {
        auto const path = unused_path(folder / path_from_utf8(expand_file_name(iPreferences.text("general.files.new_name"), "Untitled") + ".md"));
        try
        {
            write_file(path, "# \n");
            iWorkspace.refresh();
            show_files();
            open(path, 2);
        }
        catch (std::exception const& e) { error(e.what()); }
    }

    void main_window::follow(std::string const& aTarget, bool aWiki)
    {
        if (!aWiki && (aTarget.starts_with("https://") || aTarget.starts_with("http://") || aTarget.starts_with("mailto:")))
        {
            open_externally(aTarget);
            return;
        }
        if (aWiki)
        {
            if (auto const path = iWorkspace.resolve(aTarget)) { open(*path); return; }
            auto const d = current();
            if (!d) return;
            auto const name = trim(aTarget.substr(0, aTarget.find('#')));
            if (!valid_file_name(name)) { tell(say("There is no document called {1}", { aTarget })); return; }
            if (ng::message_box::question(top(), tr("New Note"), ng::string{ say("There is no document called {1}. Create it?", { name }) }) != ng::standard_button::Yes) return;
            auto const path = d->view.path().parent_path() / path_from_utf8(name + ".md");
            try
            {
                if (fs::exists(path)) throw std::runtime_error{ say("{1} already exists", { path_to_utf8(path) }) };
                write_file(path, "# " + name + "\n\n");
                check_disk();
                open(path, to_utf32(name).size() + 4);
            }
            catch (std::exception const& e) { error(e.what()); }
            return;
        }
        auto const d = current();
        if (!d) return;
        auto const file = aTarget.substr(0, aTarget.find('#'));
        auto const path = (d->view.path().parent_path() / path_from_utf8(file)).lexically_normal();
        std::error_code ec;
        if (is_pdf(path) && fs::is_regular_file(path, ec)) { open_pdf(path); return; }
        // (only documents: a link in someone else's text mustn't be able to run a program)
        if (!file.empty() && fs::is_regular_file(path, ec) && is_document(path)) open(path);
        else if (static std::set<std::string> const images{ ".png", ".jpg", ".jpeg", ".svg" }; !file.empty() && fs::is_regular_file(path, ec) && images.contains(to_lower(path_to_utf8(path.extension())))) show_image(path);
        // (likewise only what other programs show, not what runs)
        else if (static std::set<std::string> const shown{ ".docx", ".odt", ".rtf", ".xlsx", ".ods", ".csv", ".pptx", ".odp", ".epub", ".gif", ".webp", ".bmp", ".tif", ".tiff", ".mp3", ".ogg", ".wav", ".flac", ".mp4", ".webm", ".mkv" }; !file.empty() && fs::is_regular_file(path, ec) && shown.contains(to_lower(path_to_utf8(path.extension())))) open_externally(path_to_utf8(path));
        else tell(say("Not a document: {1}", { aTarget }));
    }

    void main_window::open_source(std::string const& aKey)
    {
        auto const entry = iBibliography.find(aKey);
        if (entry == iBibliography.end() || !iBibliographyPath) { tell(say("Not in the bibliography: {1}", { aKey })); return; }
        auto const files = attachments(entry->second, *iBibliographyPath);
        if (files.empty()) { tell(say("The bibliography has no PDF of {1}", { entry->second.summary() })); return; }
        std::vector<std::string> names;
        for (auto const& f : files) names.push_back(path_to_utf8(f.filename()));
        if (auto const i = files.size() == 1 ? std::optional<std::size_t>{ 0 } : choose("Open", names))
        {
            if (is_pdf(files[*i])) open_pdf(files[*i]);
            else open_externally(path_to_utf8(files[*i]));
        }
    }

    void main_window::check_disk()
    {
        for (auto const& d : iDocuments)
            if (d->view.changed_on_disk())
            {
                if (!d->view.dirty()) d->view.reload();
                else d->conflict = true;
            }
        if (iWorkspace.refresh())
        {
            show_files();
            for (auto const& w : iSession.windows) if (!w->iClosing) w->show_sidebar();
        }
        iSession.remember_changes();
    }

    void main_window::open_folder(fs::path const& aFolder)
    {
        iSession.change_folders(*this, [&] { try { iWorkspace.open(aFolder); } catch (std::exception const& e) { error(e.what()); } });
        show_files();
        show_sidebar();
    }

    void main_window::close_folder()
    {
        if (iWorkspace.folders().empty()) return;
        // the current document's, else the last one opened
        auto folder = iWorkspace.folders().back();
        if (auto const d = current())
            for (auto const& f : iWorkspace.folders())
                if (auto const r = d->view.path().lexically_relative(f); !r.empty() && *r.begin() != "..") folder = f;
        iSession.change_folders(*this, [&] { iWorkspace.close(folder); });
        show_files();
        show_sidebar();
    }

    void main_window::show_files()
    {
        for (auto const& w : iSession.windows) if (!w->iClosing) w->list_files();
    }

    void main_window::list_files()
    {
        auto const filter = to_lower(trim(iFilter.text().to_std_string()));
        std::vector<list_entry> entries;
        bool const titles = iPreferences.flag("general.files.show_titles"), mixed = iPreferences.flag("general.files.mix_folders");
        auto const name = [&](fs::path const& p) { return titles && iWorkspace.documents().contains(p) ? iWorkspace.documents().at(p).display_name() : path_to_utf8(p.filename()); };
        auto const document_entry = [&](fs::path const& p) { return list_entry{ name(p), [this, p] { open(p); }, {}, true, path_to_utf8(p), path_to_utf8(p) }; };
        if (!filter.empty())
        {
            for (auto const& [path, d] : iWorkspace.documents())
                if (to_lower(path_to_utf8(path.filename())).find(filter) != std::string::npos || to_lower(d.content.title).find(filter) != std::string::npos)
                    entries.push_back(document_entry(path));
        }
        else
        {
            auto const convert = [&](auto const& self, tree_node const& n, bool aRoot) -> list_entry
            {
                if (!n.directory) return document_entry(n.path);
                auto const look = load_folder_look(n.path);
                list_entry e{ (look.icon.empty() ? "" : look.icon + " ") + path_to_utf8(n.path.filename()), {}, {}, aRoot, {}, path_to_utf8(n.path), to_color(look.color) };
                auto order = iPreferences.choice<sort_order>("general.files.sort");
                if (look.sort == "name") order = sort_order::Name;
                else if (look.sort == "title") order = sort_order::Title;
                else if (look.sort == "newest") order = sort_order::Newest;
                else if (look.sort == "oldest") order = sort_order::Oldest;
                std::vector<tree_node const*> children;
                for (auto const& c : n.children) children.push_back(&c);
                auto const changed = [&](tree_node const& x) { auto const d = iWorkspace.documents().find(x.path); return d == iWorkspace.documents().end() ? fs::file_time_type::min() : d->second.modified; };
                if (order != sort_order::Name || mixed) // (they're by name already, after the folders)
                    std::stable_sort(children.begin(), children.end(), [&](tree_node const* a, tree_node const* b)
                        {
                            if (!mixed && a->directory != b->directory) return a->directory;
                            if ((order == sort_order::Newest || order == sort_order::Oldest) && a->directory == b->directory && !a->directory)
                                return order == sort_order::Newest ? changed(*a) > changed(*b) : changed(*a) < changed(*b);
                            if (order == sort_order::Newest || order == sort_order::Oldest) return a->directory && !b->directory;
                            return order == sort_order::Title ? to_lower(name(a->path)) < to_lower(name(b->path)) : to_lower(path_to_utf8(a->path.filename())) < to_lower(path_to_utf8(b->path.filename()));
                        });
                for (auto const* c : children) e.children.push_back(self(self, *c, false));
                return e;
            };
            for (auto const& root : iWorkspace.tree()) entries.push_back(convert(convert, root, true));
        }
        if (entries.empty()) entries.push_back({ tr(iWorkspace.folders().empty() ? "Open a workspace: Ctrl+Shift+O" : "No documents").to_std_string(), {}, {} });
        iFiles.set_entries(std::move(entries));

        std::vector<std::pair<std::string, std::size_t>> tags;
        for (auto const& t : iWorkspace.tags()) tags.push_back(t);
        std::stable_sort(tags.begin(), tags.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
        std::vector<list_entry> list;
        auto const colors = tag_colors();
        for (auto const& [tag, count] : tags)
            list.push_back({ "#" + tag + "  (" + std::to_string(count) + ")", [this, tag] { search_for_tag(tag); }, {}, true, {}, tag, colors.contains(tag) ? to_color(colors.at(tag)) : std::nullopt });
        iTags.set_entries(std::move(list));
    }

    void main_window::show_search()
    {
        std::vector<list_entry> entries;
        auto const query = trim(iQuery.text().to_std_string());
        auto recent = iSettings.get_all("search");
        if (query.empty())
        {
            for (auto const& q : recent) entries.push_back({ q, [this, q] { iQuery.set_text(q); show_search(); }, {} });
            iResults.set_entries({ { say(recent.empty() ? "Search for words, \"phrases\" or #tags" : "Searched for before"), {}, std::move(entries) } });
            return;
        }
        if (recent.empty() || recent.front() != query)
        {
            std::erase(recent, query);
            recent.insert(recent.begin(), query);
            if (recent.size() > 20) recent.resize(20);
            iSettings.set_all("search", recent);
        }
        if (!iSearchIn.empty()) entries.push_back({ say("Only in {1} (click to search everywhere)", { path_to_utf8(iSearchIn.filename()) }), [this] { iSearchIn.clear(); show_search(); }, {} });
        save_all(); // (it's the files that are searched)
        std::size_t shown = 0;
        for (auto const& r : search(iWorkspace, query, iSearchIn))
        {
            if (++shown > 200) { entries.push_back({ say("More documents match: narrow the search"), {}, {} }); break; }
            auto const path = r.path;
            list_entry e{ iWorkspace.documents().at(path).display_name(), [this, path] { open(path); }, {}, shown <= 20 };
            for (std::size_t i = 0; i < std::min<std::size_t>(r.hits.size(), 20); ++i)
            {
                auto const& h = r.hits[i];
                auto text = to_utf32(h.text);
                if (text.size() > 80) text = text.substr(0, 80) + U"\u2026";
                e.children.push_back({ std::to_string(h.line + 1) + ": " + to_utf8(text), [this, path, h] { open(path, h.position, h.length); }, {} });
            }
            entries.push_back(std::move(e));
        }
        if (shown == 0) entries.push_back({ tr("Nothing found").to_std_string(), {}, {} });
        iResults.set_entries(std::move(entries));
    }

    void main_window::show_sidebar()
    {
        std::vector<list_entry> outline, related, references;
        if (auto const d = current())
        {
            auto const& content = d->view.content();
            auto const path = d->view.path();
            auto const go = [this, path](std::size_t aPosition) { return [this, path, aPosition] { if (auto const x = find(path)) x->view.go_to(aPosition); }; };
            for (auto const& h : content.headings)
            {
                // under the last heading of a higher level
                auto* list = &outline;
                for (int level = 1; level < h.level && !list->empty(); ++level) list = &list->back().children;
                list->push_back({ h.text.empty() ? say("(untitled)") : h.text, go(h.position), {} });
            }
            auto const document_entry = [&](fs::path const& p) { return list_entry{ iWorkspace.documents().at(p).display_name(), [this, p] { open(p); }, {} }; };
            list_entry to{ say("Links to"), {}, {} }, from{ say("Linked from"), {}, {} }, tagged{ say("Shares tags with"), {}, {} };
            for (auto const& l : content.wikiLinks)
                if (auto const p = iWorkspace.resolve(l.target)) to.children.push_back(document_entry(*p));
                else to.children.push_back({ say("{1} (not found)", { l.target }), go(l.first), {} });
            for (auto const& p : iWorkspace.backlinks(path)) from.children.push_back(document_entry(p));
            for (auto const& [p, count] : iWorkspace.related(path)) tagged.children.push_back(document_entry(p));
            list_entry others{ say("Other files in the folder"), {}, {}, false };
            for (auto const& f : other_files(path.parent_path()))
                if (others.children.size() < 200) others.children.push_back({ path_to_utf8(f.filename()), [this, f] { if (is_pdf(f)) open_pdf(f); else open_externally(path_to_utf8(f)); }, {}, true, {}, path_to_utf8(f) });
            for (auto* e : { &to, &from, &tagged, &others }) if (!e->children.empty()) related.push_back(std::move(*e));
            for (auto const& key : content.citations)
                if (auto const b = iBibliography.find(key); b != iBibliography.end()) references.push_back({ b->second.summary(), {}, {} });
                else references.push_back({ iBibliography.empty() ? "@" + key : say("{1} (not in the bibliography)", { "@" + key }), {}, {} });
        }
        else if (auto const p = current_pdf())
            for (auto const& c : p->panel.view.content().contents())
            {
                auto* list = &outline;
                for (int depth = 0; depth < c.depth && !list->empty(); ++depth) list = &list->back().children;
                list->push_back({ c.title.empty() ? say("(untitled)") : c.title, c.page ? std::function<void()>{ [this, path = p->panel.view.path(), page = *c.page] { if (auto const x = find_pdf(path)) x->panel.view.go_to(page); } } : std::function<void()>{}, {}, c.depth < 1 });
            }
        if (outline.empty()) outline.push_back({ tr("No headings").to_std_string(), {}, {} });
        if (related.empty()) related.push_back({ tr("No links").to_std_string(), {}, {} });
        if (references.empty()) references.push_back({ tr("No citations").to_std_string(), {}, {} });
        if (!iBibliography.empty())
        {
            list_entry all{ say("Insert a citation"), {}, {}, false };
            for (auto const& [key, b] : iBibliography)
                all.children.push_back({ b.summary(), [this, key]
                    {
                        auto const text = U"[@" + to_utf32(key) + U"]";
                        format([&](std::u32string_view, selection s) { return edit{ s.last, s.last, text, { s.last + text.size(), s.last + text.size() } }; });
                    }, {} });
            references.push_back(std::move(all));
        }
        iOutline.set_entries(std::move(outline));
        iRelated.set_entries(std::move(related));
        iReferences.set_entries(std::move(references));
    }

    void main_window::show_status()
    {
        std::string text;
        std::vector<text_line::part> parts; // of it, but for its end
        auto const strong = iCounts.font().with_style(ng::font_style::Bold).with_outline({ target_outline() });
        for (auto const& d : iDocuments)
            if (d->titleDirty != d->view.dirty())
            {
                d->titleDirty = d->view.dirty();
                d->page->tab().set_text(ng::string{ path_to_utf8(d->view.path().filename()) + (d->titleDirty ? " *" : "") });
            }
        if (auto const d = current())
        {
            auto const s = d->view.selected();
            auto const& t = d->view.contents();
            auto const upTo = t.begin() + static_cast<std::ptrdiff_t>(s.last);
            auto const line = std::count(t.begin(), upTo, U'\n') + 1;
            auto const before = s.last == 0 ? std::u32string::npos : t.rfind(U'\n', s.last - 1);
            auto const column = s.last - (before == std::u32string::npos ? 0 : before + 1) + 1;
            auto const& stats = d->view.content().stats;
            text = tr("Ln").to_std_string() + " " + std::to_string(line) + ", " + tr("Col").to_std_string() + " " + std::to_string(column) + "    ";
            if (s.first != s.last) text += std::to_string(analyse(std::u32string_view{ t }.substr(s.first, s.last - s.first)).stats.words) + " " + tr("selected of").to_std_string() + " ";
            auto const target = iLog.target(d->view.path());
            auto const add = [&](std::size_t aCount, bool aCharacters)
                {
                    auto const unit = " " + tr(aCharacters ? "characters" : "words").to_std_string();
                    if (!target || target->characters != aCharacters) { text += std::to_string(aCount) + unit; return; }
                    // (this one has a colour of its own)
                    parts.push_back({ std::exchange(text, {}) });
                    parts.push_back({ std::to_string(aCount), target_color(target_progress(*target, stats)), strong });
                    parts.push_back({ "/" + std::to_string(target->count) + unit, ng::color::White, strong });
                };
            add(stats.words, false);
            text += "    ";
            add(stats.characters, true);
            set_title_text(ng::string{ path_to_utf8(d->view.path().filename()) + " - FizzNib" });
        }
        else if (auto const p = current_pdf()) set_title_text(ng::string{ path_to_utf8(p->panel.view.path().filename()) + " - FizzNib" });
        else
            set_title_text(ng::string{ "FizzNib" });
        if (auto const d = current(); d && !d->view.keys_status().empty())
        {
            auto& first = parts.empty() ? text : parts.front().text;
            first = d->view.keys_status() + "    " + first;
        }
        if (!text.empty()) parts.push_back({ text });
        iCounts.show_parts(parts, strong);
        // the writing target
        auto const d = current();
        auto const target = d ? iLog.target(d->view.path()) : std::nullopt;
        if (target)
        {
            auto const progress = target_progress(*target, d->view.content().stats);
            iTargetBar.set_value(progress);
            iTargetBar.set_color(target_color(progress));
        }
        if (iTargetBar.visible() != target.has_value()) iTargetBar.show(target.has_value());
    }

    void main_window::show_timer()
    {
        bool const running = iPomodoro.current() != pomodoro::phase::Stopped;
        if (running) show_count(iTimerText, timer_text(iPomodoro), ng::color::White);
        if (iTimerText.visible() != running) iTimerText.show(running);
    }

    void main_window::play_sound(std::string const& aSetting, std::string const& aStandard, double aLeastSeconds)
    {
        auto const wanted = iPreferences.path(aSetting);
        if (!wanted.empty() && iSounds.play(wanted, aLeastSeconds)) return;
        if (!wanted.empty()) note(say("Could not play {1}", { path_to_utf8(wanted) }));
        iSounds.play(aStandard, aLeastSeconds);
    }

    void main_window::check_target()
    {
        auto const d = current();
        if (!d) return;
        auto const target = iLog.target(d->view.path());
        bool const reached = target && target_progress(*target, d->view.content().stats) >= 100.0;
        // (by typing rather than by changing the target, and once for each)
        if (reached && d->short_of == target && d->view.idle() < std::chrono::seconds{ 3 })
        {
            iFizz.pop();
            if (iPreferences.flag("editor.timer.pop")) play_sound("editor.timer.pop_file", target_sound);
        }
        d->short_of = reached ? std::nullopt : target;
    }

    bool main_window::fizzing()
    {
        auto const d = current();
        return d && (d->view.idle() < std::chrono::seconds{ 2 } || iFizz.popping()) && (iPomodoro.current() != pomodoro::phase::Stopped || iLog.target(d->view.path())) && iPreferences.flag("editor.timer.fizz");
    }

    void main_window::show_fizz(ng::widget_timer& aTimer)
    {
        if (iClosing) return;
        iFizz.step(fizzing(), iPreferences.choice<ng::color>("editor.timer.fizz_color"));
        // (only these are drawn again, and once more when it has gone)
        title_bar().update();
        if (iStatistics && !iStatistics->hidden()) iStatistics->update();
        iFizzTimerRuns = !iFizz.flat();
        if (iFizzTimerRuns) aTimer.again();
    }

    void main_window::toggle_timer()
    {
        auto const minutes = [this](char const* aSetting) { return std::chrono::minutes{ iPreferences.number(aSetting) }; };
        if (iPomodoro.current() != pomodoro::phase::Stopped) iPomodoro.stop();
        else iPomodoro.start({ minutes("editor.timer.work"), minutes("editor.timer.short_break"), minutes("editor.timer.long_break") }, pomodoro::clock::now());
        show_timer();
        refresh_statistics();
    }

    void main_window::set_dark(bool aDark)
    {
        iDark = aDark;
        iPreferences.change("general.appearance.dark", aDark);
        auto const name = aDark ? "Dark" : "Light";
        auto const colors = theme_colors(iPreferences.choice<theme>("general.appearance.theme"));
        iApp.change_style(name);
        iPreferences.setting(ng::string{ "editor.timer.fizz_color" }).set_default_value(accent_color());
        static std::map<std::string, ng::color> own; // neoGFX's, before any theme's
        own.try_emplace(name, iApp.current_style().palette().color(ng::color_role::Theme));
        auto const wanted = (aDark ? colors.darkWindow : colors.lightWindow).value_or(own.at(name));
        if (iApp.current_style().palette().color(ng::color_role::Theme) != wanted)
        {
            iApp.current_style().palette().set_color(ng::color_role::Theme, wanted);
            ng::service<ng::i_surface_manager>().invalidate_surfaces();
        }
        each([&](document& d) { d.colorsPending = true; set_paper(d); d.renderPending = true; });
    }

    void main_window::render(document& aDocument)
    {
        aDocument.renderPending = false;
        aDocument.renderedAt = {};
        auto text = aDocument.view.contents();
        // (its front matter isn't to be read)
        for (auto const& s : aDocument.view.content().spans)
            if (s.kind == span_kind::FrontMatter && s.first == 0) { text.erase(0, std::min(s.last + 1, text.size())); break; }
        // images are found from the document's folder
        auto const links = analyse(text).links;
        for (auto l = links.rbegin(); l != links.rend(); ++l)
            if (text[l->first] == U'!' && l->target.find("://") == std::string::npos && !l->target.starts_with("data:"))
            {
                auto const from = to_utf32(l->target);
                auto const link = text.substr(l->first, l->last - l->first);
                auto const uri = image_address(aDocument.view.path().parent_path(), l->target);
                if (auto const at = link.rfind(from); at != std::u32string::npos && uri)
                {
                    bool const bracketed = at != 0 && link[at - 1] == U'<';
                    text.replace(l->first + at, from.size(), to_utf32(bracketed ? *uri : "<" + *uri + ">"));
                }
            }
        // (it stays where it was scrolled to, rather than going to the end of the new text)
        auto const scrolled = aDocument.rendered.vertical_scrollbar().position();
        auto style = iSession.stylesheet;
        for (std::size_t at = 0; (at = style.find("</", at)) != std::string::npos;) style.erase(at, 1); // (it can't end the element that it's in)
        aDocument.rendered.set_rich_text(ng::string{ (style.empty() ? style : "<style>\n" + style + "\n</style>\n\n") + to_utf8(text) }, ng::rich_text_format::Markdown);
        aDocument.rendered.cursor().set_position(0);
        later([this, path = aDocument.view.path(), scrolled] { if (auto const d = find(path)) d->rendered.vertical_scrollbar().set_position(scrolled); });
    }

    void main_window::apply_settings()
    {
        apply_theme();
        iAutoSave = iPreferences.flag("general.files.autosave");
        iAutocorrect = iPreferences.flag("editor.writing.autocorrect");
        iLineNumbers = iPreferences.flag("general.appearance.line_numbers");
        set_dark(iPreferences.flag("general.appearance.dark"));
        iSession.darkWanted.reset();
        check_dark_mode();
        for (auto const& w : iSession.windows)
            if (!w->iClosing)
            {
                w->iToolbar.show(iPreferences.flag("general.appearance.toolbar"));
                w->keep_in_tray();
                w->list_files();
            }
        auto const options = writing_options();
        bool const newFont = std::exchange(iSession.font, iPreferences.font()) != iPreferences.font();
        each([&](document& d)
            {
                d.view.set_line_numbers(iLineNumbers);
                d.view.set_options(options);
                if (newFont) d.zoom = 0.0;
                d.view.set_autocorrect(iAutocorrect ? std::optional{ correction_options(iPreferences) } : std::nullopt);
            });
        try
        {
            if (auto const b = iPreferences.path("export.programs.bibliography"); !b.empty()) { iBibliography = load_bibliography(b); iBibliographyPath = b; }
            else { iBibliography.clear(); iBibliographyPath.reset(); }
            if (auto const f = iPreferences.path("editor.writing.dictionary"); !f.empty() && f != iSession.wordsPath)
            {
                dictionary fresh;
                fresh.load(fs::path{ f }.replace_extension(".aff"), f);
                for (auto const& word : iSettings.get_all("word")) fresh.add(word);
                iDictionary = std::move(fresh);
                iSession.wordsPath = f;
                each([this](document& d) { d.view.check_spelling(iSpelling ? &iDictionary : nullptr); });
            }
        }
        catch (std::exception const& e) { error(e.what()); }
        show_sidebar();
        later([this] { iPreferences.apply_association(*this); });
    }

    void main_window::format(std::function<edit(std::u32string_view, selection)> aCommand)
    {
        if (auto const d = current())
        {
            d->view.apply(aCommand(d->view.contents(), d->view.selected()));
            d->view.set_focus();
        }
    }

    void main_window::do_key_action(key_action aAction)
    {
        auto const d = current();
        if (!d) return;
        switch (aAction)
        {
        case key_action::Save: save(*d, true); break;
        case key_action::Close: close_tab(*d); break;
        case key_action::Find: toggle_find(); break;
        case key_action::FindNext: find_text(true); break;
        case key_action::FindPrevious: find_text(false); break;
        case key_action::Command:
            if (auto const typed = ask("Vim", ":w  :q  :wq  :12  :s/what/with/g  :%s/what/with/g"))
                try
                {
                    auto const r = vim_keys::command(*typed, d->view.contents(), d->view.selected().last);
                    if (r.change) d->view.apply(*r.change);
                    if (r.select) d->view.go_to(r.select->last);
                    if (*typed == "wq" || *typed == "x") if (!save(*d, true)) break;
                    if (r.action != key_action::None) do_key_action(r.action);
                }
                catch (std::exception const& e) { error(e.what()); }
            break;
        default: break;
        }
    }

    void main_window::toggle_find()
    {
        if (auto const p = current_pdf()) { p->panel.edit_find(); return; }
        auto const d = current();
        if (!d) return;
        if (d->find.visible()) { find_command(*d, find_bar::command::Close); return; }
        auto query = iSession.finding;
        if (auto const s = d->view.selected(); s.last > s.first && s.last - s.first < 100)
            if (auto const text = d->view.contents().substr(s.first, s.last - s.first); text.find(U'\n') == std::u32string::npos) query.what = to_utf8(text);
        d->find.set_query(query);
        d->find.show(true);
        d->find.edit();
    }

    void main_window::find_text(bool aForward)
    {
        if (auto const p = current_pdf()) { p->panel.find(aForward); return; }
        if (auto const d = current()) find_command(*d, aForward ? find_bar::command::Next : find_bar::command::Previous);
    }

    void main_window::find_command(document& aDocument, find_bar::command aCommand)
    {
        auto& view = aDocument.view;
        if (aCommand == find_bar::command::Close)
        {
            view.mark_all({});
            aDocument.find.show(false);
            view.set_focus();
            return;
        }
        if (aDocument.find.visible()) iSession.finding = aDocument.find.query();
        auto const& query = iSession.finding;
        if (query.what.empty()) { view.mark_all({}); return; }
        try
        {
            if (aCommand != find_bar::command::All) view.mark_only(query); // (not what was looked for before)
            switch (aCommand)
            {
            case find_bar::command::Next: case find_bar::command::Previous:
                if (view.find_next(query, aCommand == find_bar::command::Next)) iStatus.clear_message();
                else iStatus.set_message(ng::string{ say("Not found: {1}", { query.what }) });
                break;
            case find_bar::command::All:
                iStatus.set_message(ng::string{ say("Found: {1}", { std::to_string(view.mark_all(query)) }) });
                break;
            case find_bar::command::Replace:
                if (view.replace_found(query)) aDocument.find.replaced(view);
                if (!view.find_next(query, true)) iStatus.set_message(ng::string{ say("Not found: {1}", { query.what }) });
                break;
            case find_bar::command::ReplaceAll:
                if (auto const count = view.replace_all(query); count != 0) { tell(say("Replaced: {1}", { std::to_string(count) })); aDocument.find.replaced(view); }
                else iStatus.set_message(ng::string{ say("Not found: {1}", { query.what }) });
                break;
            case find_bar::command::Close:
                break;
            }
        }
        catch (std::exception const& e) { iStatus.set_message(ng::string{ e.what() }); }
        // (the selection shows what was found once the text has the keyboard)
        if (!aDocument.find.visible()) { if (view.has_focus()) view.select_found(); else view.set_focus(); }
    }

    void main_window::export_document(export_format const& aFormat)
    {
        auto const d = current();
        if (!d || !save(*d, true)) return;
        if (iExport.valid()) { tell("An export is still running"); return; }
        auto const source = d->view.path();
        auto suggested = source;
        suggested.replace_extension(aFormat.extension);
        auto const chosen = ng::save_file_dialog(*this, ng::file_dialog_spec{ say("Export"), path_to_utf8(suggested), { "*" + aFormat.extension }, aFormat.name });
        if (!chosen) return;
        auto target = path_from_utf8(*chosen);
        if (target.extension().empty()) target += aFormat.extension;
        std::error_code ec;
        if (target == source || fs::equivalent(target, source, ec)) { error("A document can't be exported over itself."); return; }
        // (a copy of the document as it is to be exported: beside nothing of the user's, and removed afterwards)
        auto const copy = unused_path(fs::temp_directory_path() / source.filename());
        try { write_file(copy, prepare_export(to_utf8(d->view.contents()), iPreferences.flag("export.documents.strip_tags"), iPreferences.flag("export.documents.strip_links"))); }
        catch (std::exception const& e) { error(e.what()); return; }
        iExportCopy = copy;
        start_export([source, copy, target, aFormat, b = iBibliographyPath, options = export_options()]
            {
                auto a = pandoc_arguments(source, target, aFormat, b);
                a.back() = path_to_utf8(copy);
                a.insert(a.begin(), options.begin(), options.end());
                return a;
            }, target, source.parent_path());
    }

    std::vector<std::string> main_window::export_options() const
    {
        std::vector<std::string> options;
        if (auto const csl = iPreferences.path("export.programs.csl"); !csl.empty() && iBibliographyPath) options.push_back("--csl=" + path_to_utf8(csl));
        return options;
    }

    void main_window::start_export(std::function<std::vector<std::string>()> aArguments, fs::path const& aTarget, fs::path const& aFolder)
    {
        iExportTarget = aTarget;
        tell("Exporting...");
        iExport = std::async(std::launch::async, [program = path_to_utf8(iPreferences.path("export.programs.pandoc")), aArguments, aFolder]() -> std::string
            {
                try
                {
                    auto const r = run_process(program, aArguments(), aFolder);
                    return r.exitCode == 0 ? std::string{} : r.output.empty() ? "Pandoc failed" : r.output;
                }
                catch (std::exception const& e) { return e.what(); }
            });
    }

    void main_window::open_bibliography(fs::path const& aPath)
    {
        try { iBibliography = load_bibliography(aPath); } catch (std::exception const& e) { error(e.what()); return; }
        iBibliographyPath = aPath;
        iPreferences.change("export.programs.bibliography", aPath);
        tell(std::to_string(iBibliography.size()) + " references");
        show_sidebar();
    }

    void main_window::remember()
    {
        try { iSession.remember(); } catch (std::exception const& e) { tell(e.what()); }
    }

    fs::path main_window::settings_folder() const { return path_from_utf8(iApp.info().settings_folder().to_std_string()); }

    std::optional<std::string> main_window::ask(std::string const& aTitle, std::string const& aQuestion, std::string const& aAnswer)
    {
        ng::dialog dialog{ top(), tr(aTitle), ng::window_style::Dialog | ng::window_style::Modal | ng::window_style::TitleBar | ng::window_style::Close };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 12.0_dip });
        ng::vertical_layout layout{ dialog.client_layout() };
        ng::label question{ layout, tr(aQuestion) };
        ng::line_edit answer{ layout };
        answer.set_minimum_size(ng::size{ 360.0_dip, answer.minimum_size().cy });
        answer.set_text(aAnswer);
        dialog.button_box().add_button(ng::standard_button::Ok);
        dialog.button_box().add_button(ng::standard_button::Cancel);
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        answer.set_focus();
        answer.select_all();
        if (dialog.exec() != ng::dialog_result::Accepted) return {};
        auto const text = trim(answer.text().to_std_string());
        return text.empty() ? std::nullopt : std::optional{ text };
    }

    void main_window::complete_here()
    {
        auto const d = current();
        if (!d) return;
        std::vector<std::string> names;
        for (auto const& s : iSnippets) names.push_back(s.first);
        auto const at = d->view.selected().last;
        auto const found = complete(d->view.contents(), at, iWorkspace, iBibliography, names);
        if (!found) { tell("Nothing to complete"); return; }
        auto const line = d->view.line_rect(static_cast<ng::text_edit::position_type>(at));
        auto const where = d->view.to_window_coordinates(line ? line->bottom_left() : ng::point{}) + window_position();
        std::optional<completion> chosen;
        ng::context_menu menu{ *this, where };
        std::vector<std::unique_ptr<ng::action>> actions;
        for (auto const& c : found->items)
        {
            actions.push_back(std::make_unique<ng::action>(ng::string{ c.label }));
            actions.back()->Triggered([&chosen, &c] { chosen = c; });
            menu.menu().add_action(*actions.back());
        }
        menu.exec();
        d->view.set_focus();
        if (!chosen) return;
        if (chosen->kind == completion_kind::Snippet) d->view.insert_snippet(iSnippets.at(chosen->label), found->first);
        else
        {
            auto const caret = found->first + chosen->insert.size();
            d->view.apply({ found->first, at, chosen->insert, { caret, caret } });
        }
    }

    void main_window::rename_document()
    {
        auto const d = current();
        if (!d || !save(*d, true)) return;
        auto const from = d->view.path();
        auto const name = ask("Rename", "New name", path_to_utf8(from.filename()));
        if (!name) return;
        if (!valid_file_name(*name)) { error(say("A file can't be called {1}", { *name })); return; }
        auto to = from.parent_path() / path_from_utf8(*name);
        if (!is_document(to)) to += from.extension();
        if (to == from) return;
        save_all();
        try { move_file(iWorkspace, from, to); }
        catch (std::exception const& e) { error(e.what()); return; }
        if (auto const x = find(from)) close_tab(*x);
        iSession.moved(from, to);
        check_disk();
        open(to);
    }

    void main_window::move_document()
    {
        auto const d = current();
        if (!d || !save(*d, true)) return;
        auto const from = d->view.path();
        auto const folder = ng::select_folder_dialog(*this, tr("Move to Folder"));
        if (!folder) return;
        auto const to = path_from_utf8(*folder) / from.filename();
        if (to == from) return;
        save_all();
        try { move_file(iWorkspace, from, to); }
        catch (std::exception const& e) { error(e.what()); return; }
        if (auto const x = find(from)) close_tab(*x);
        iSession.moved(from, to);
        check_disk();
        open(to);
    }

    void main_window::duplicate_document()
    {
        auto const d = current();
        if (!d) return;
        auto const to = unused_path(d->view.path());
        try { d->view.save_copy(to); }
        catch (std::exception const& e) { error(e.what()); return; }
        check_disk();
        open(to);
    }

    void main_window::delete_document()
    {
        auto const d = current();
        if (!d) return;
        auto const path = d->view.path();
        if (ng::message_box::question(top(), tr("Move to Trash"), ng::string{ say("Move {1} to the trash?", { path_to_utf8(path.filename()) }) }) != ng::standard_button::Yes) return;
        if (!save(*d, true)) return; // (what goes to the trash is the text as it is here)
        try { move_to_trash(path); }
        catch (std::exception const& e) { error(e.what()); return; }
        if (auto const x = find(path)) close_tab(*x);
        check_disk();
    }

    void main_window::new_folder()
    {
        if (auto const parent = current_folder(); !parent.empty()) new_folder_in(parent);
    }

    void main_window::new_folder_in(fs::path const& parent)
    {
        auto const name = ask("New Folder", "Name");
        if (!name) return;
        if (!valid_file_name(*name)) { error(say("A folder can't be called {1}", { *name })); return; }
        std::error_code ec;
        if (!fs::create_directory(parent / path_from_utf8(*name), ec)) error(ec ? ec.message() : say("{1} already exists", { *name }));
        check_disk();
    }

    void main_window::rename_a_tag(std::string const& aTag)
    {
        auto const from = aTag.empty() ? ask("Rename Tag", "Tag to rename") : std::optional{ aTag };
        if (!from) return;
        auto const to = ask("Rename Tag", "New name", *from);
        if (!to || *to == *from) return;
        auto const plain = [](std::string t) { if (t.starts_with('#')) t.erase(0, 1); return t; };
        if (plain(*to).find_first_of(" ,[]\"'") != std::string::npos || plain(*to).empty()) { error("A tag can't have spaces, commas, quotes or brackets in it."); return; }
        save_all();
        auto const changes = rename_tag(iWorkspace, plain(*from), plain(*to));
        if (changes.empty()) { tell("No document has that tag"); return; }
        if (ng::message_box::question(top(), tr("Rename Tag"), ng::string{ say("Documents to change: {1}. Change them?", { std::to_string(changes.size()) }) }) != ng::standard_button::Yes) return;
        try { for (auto const& c : changes) write_file(c.path, c.contents); }
        catch (std::exception const& e) { error(e.what()); }
        check_disk();
    }

    void main_window::export_project()
    {
        auto const d = current();
        if (!d) return;
        auto folder = d->view.path().parent_path();
        while (!load_project(folder) && folder.has_relative_path()) folder = folder.parent_path();
        auto const p = load_project(folder);
        if (!p) { error("This document isn't in a project."); return; }
        if (iExport.valid()) { tell("An export is still running"); return; }
        save_all();
        auto const format = std::find_if(export_formats().begin(), export_formats().end(), [&](export_format const& f) { return !p->formats.empty() && f.name == p->formats.front(); });
        auto const& f = format == export_formats().end() ? export_formats().front() : *format;
        auto const chosen = ng::save_file_dialog(*this, ng::file_dialog_spec{ say("Export Project"), path_to_utf8(folder / path_from_utf8(expand_file_name(p->title, "") + f.extension)), { "*" + f.extension }, f.name });
        if (!chosen) return;
        auto const target = path_from_utf8(*chosen);
        if (is_document(target) && iWorkspace.documents().contains(target)) { error("A project can't be exported over one of its documents."); return; }
        start_export([folder, p = *p, target, f, options = export_options()] { auto a = project_arguments(folder, p, target, f); a.insert(a.begin(), options.begin(), options.end()); return a; }, target, folder);
    }

    void main_window::show_statistics(bool aEditTarget)
    {
        if (!iStatistics)
        {
            iStatistics = std::make_unique<statistics_window>(*this, iFizz);
            iStatistics->on_target = [this](writing_target aTarget)
            {
                auto const d = current();
                if (!d) return;
                iLog.set_target(d->view.path(), aTarget);
                try { iLog.save(); } catch (std::exception const&) {} // (it'll be tried again)
                show_status();
                refresh_statistics();
            };
            iStatistics->on_timer = [this] { later([this] { toggle_timer(); }); };
            iStatistics->set_ready_to_render(true);
        }
        bool const first = iStatistics->hidden();
        iStatistics->show();
        refresh_statistics();
        // above the status bar, on the right
        if (first && iStatistics->is_surface() && is_surface())
        {
            auto const& main = surface();
            auto& own = iStatistics->surface();
            own.move_surface(main.surface_position() + ng::point{ main.surface_extents() } - ng::point{ own.surface_extents() } - ng::point{ 24.0_dip, 48.0_dip });
        }
        iStatistics->activate();
        if (aEditTarget) iStatistics->edit_target();
    }

    void main_window::refresh_statistics()
    {
        if (!iStatistics || iStatistics->hidden()) return;
        statistics_window::contents now;
        if (auto const d = current()) now.current = { path_to_utf8(d->view.path().filename()), d->view.content().stats, iLog.target(d->view.path()) };
        for (auto const& [path, d] : iWorkspace.documents()) { now.words += d.content.stats.words; now.characters += d.content.stats.characters; }
        now.documents = iWorkspace.documents().size();
        now.tags = iWorkspace.tags().size();
        now.today = iLog.today();
        now.average = static_cast<long long>(iLog.average());
        iStatistics->show_contents(now, iPomodoro);
    }

    void main_window::open_dictionary()
    {
        auto const paths = ng::open_file_dialog(*this, ng::file_dialog_spec{ say("Open Dictionary"), {}, { "*.dic" }, say("Hunspell Dictionaries") });
        if (!paths || paths->empty()) return;
        auto const dic = path_from_utf8(paths->front());
        try
        {
            auto aff = dic;
            dictionary fresh;
            fresh.load(aff.replace_extension(".aff"), dic);
            for (auto const& word : iSettings.get_all("word")) fresh.add(word);
            iDictionary = std::move(fresh);
            iSpelling = true;
            iPreferences.change("editor.writing.dictionary", dic);
            iSession.wordsPath = dic;
            each([this](document& d) { d.view.check_spelling(&iDictionary); });
        }
        catch (std::exception const& e) { error(e.what()); }
    }

    void main_window::import_document()
    {
        fs::path folder;
        if (auto const d = current()) folder = d->view.path().parent_path();
        else if (!iWorkspace.folders().empty()) folder = iWorkspace.folders().front();
        else { error("Open a workspace first, for the imported files to go in."); return; }
        if (iExport.valid()) { tell("An export or import is still running"); return; }
        auto const paths = ng::open_file_dialog(*this, ng::file_dialog_spec{ say("Import"), {}, { "*.docx", "*.odt", "*.html", "*.tex", "*.rst", "*.org", "*.epub", "*.rtf" }, say("Documents") });
        if (!paths || paths->empty()) return;
        auto const source = path_from_utf8(paths->front());
        auto const target = unused_path(folder / (path_to_utf8(source.stem()) + ".md"));
        auto const media = path_to_utf8(target.stem()) + "-media";
        start_export([source, target, media] { return std::vector<std::string>{ "--to=markdown", "--wrap=none", "--standalone", "--extract-media=" + media, "--output=" + path_to_utf8(target), "--", path_to_utf8(source) }; }, target, folder);
    }

    void main_window::print_document()
    {
        auto const d = current();
        if (!d) return;
        // (as it reads, not its Markdown)
        d->view.settle();
        render(*d);
        ng::text_edit_printable pages{ d->rendered, [](ng::i_graphics_context& aGc, ng::print_layout const& aLayout, std::uint32_t aPage, std::uint32_t aPageCount)
            {
                ng::string const text{ std::to_string(aPage + 1) + " / " + std::to_string(aPageCount) };
                auto const font = aLayout.font(ng::font{});
                auto const extents = aGc.text_extent(text, font);
                auto const margin = aLayout.extents.cy - aLayout.area.bottom();
                if (extents.cy < margin)
                    aGc.draw_text(ng::point{ aLayout.area.center().x - extents.cx / 2.0, aLayout.area.bottom() + (margin - extents.cy) / 2.0 }.floor(), text, font, ng::color::Black);
            } };
        auto const number = [&](char const* aName, double aStandard, double aLeast, double aMost)
            { try { return std::clamp(std::stod(iSettings.get(aName)), aLeast, aMost); } catch (std::exception const&) { return aStandard; } };
        ng::print_settings settings;
        settings.title = path_to_utf8(d->view.path().stem());
        settings.printer = iSettings.get("printer");
        settings.paper = { iSettings.get("paper", "A4"), ng::size{ number("paper-width", 210.0, 20.0, 2000.0), number("paper-height", 297.0, 20.0, 2000.0) } };
        settings.margins = ng::margin{ number("print-margin", 20.0, 0.0, 100.0) };
        settings.orientation = iSettings.get_bool("print-landscape", false) ? ng::page_orientation::Landscape : ng::page_orientation::Portrait;
        settings.method = iSettings.get_bool("print-images", false) ? ng::print_method::Images : ng::print_method::TextAndShapes;
        settings.resolution = static_cast<std::uint32_t>(number("print-resolution", 300.0, 72.0, 1200.0));
        settings.color = iSettings.get_bool("print-color", true);
        try
        {
            ng::print_dialog dialog{ *this, pages, settings };
            if (dialog.exec() != ng::dialog_result::Accepted) return;
            settings = dialog.settings();
        }
        catch (std::exception const& e) { error(say("The document couldn't be printed.") + "\n\n" + e.what()); return; }
        iSettings.set("printer", settings.printer);
        iSettings.set("paper", settings.paper.name);
        iSettings.set("paper-width", std::to_string(settings.paper.extents.cx));
        iSettings.set("paper-height", std::to_string(settings.paper.extents.cy));
        iSettings.set("print-margin", std::to_string(settings.margins.left));
        iSettings.set("print-landscape", settings.orientation == ng::page_orientation::Landscape ? "true" : "false");
        iSettings.set("print-images", settings.method == ng::print_method::Images ? "true" : "false");
        iSettings.set("print-resolution", std::to_string(settings.resolution));
        iSettings.set("print-color", settings.color ? "true" : "false");
        tell(settings.file.empty() ? say("Printed") : say("Saved {1}", { settings.file }));
    }

    void main_window::edit_stylesheet()
    {
        static char const* const example =
            "/* CSS for the rendered view. Everything here is an example: take a rule out of its comment to use it.\n"
            "   Selectors: elements, .class, #id, \"a b\", \"a > b\" and li::marker.\n"
            "   For dark mode only: @media (prefers-color-scheme: dark) { ... } */\n\n"
            "/* body { font-size: 11pt; line-height: 1.5; tab-size: 4; padding: 0 24px } */\n"
            "/* h1, h2 { color: teal } */\n"
            "/* a { color: #2f81f7; text-decoration: none } */\n"
            "/* ul, ol { padding-left: 40px } */\n"
            "/* ul { list-style-type: square } */\n"
            "/* li::marker { color: orange } */\n"
            "/* blockquote { border-left: 3px solid orange; padding-left: 12px; color: gray } */\n"
            "/* code { background: none; color: crimson } */\n"
            "/* pre { margin: 1em 24px } */\n";
        auto const file = settings_folder() / "custom.css";
        auto const use = [&](std::string const& aStyle)
        {
            iSession.stylesheet = aStyle;
            for (auto const& w : iSession.windows)
                for (auto const& d : w->iDocuments) d->renderPending = true;
            try { write_file(file, aStyle); } catch (std::exception const& e) { error(e.what()); }
        };
        ng::dialog dialog{ top(), tr("Rendered View Style"), ng::window_style::DefaultDialog | ng::window_style::Modal | ng::window_style::Resize };
        open_dialog const opened{ *this, dialog };
        dialog.set_standard_layout(ng::size{ 8.0_dip, 8.0_dip }, ng::padding{ 12.0_dip });
        dialog.set_minimum_size(ng::size{ 640.0_dip, 460.0_dip });
        ng::vertical_layout layout{ dialog.client_layout() };
        layout.set_size_policy(ng::size_constraint::Expanding);
        ng::text_edit css{ layout };
        css.set_size_policy(ng::size_constraint::Expanding);
        css.set_font(ng::font{ iPreferences.font() });
        css.set_text(iSession.stylesheet.empty() ? std::string{ example } : iSession.stylesheet);
        css.cursor().set_position(0);
        dialog.button_box().add_button(ng::standard_button::Ok);
        dialog.button_box().add_button(ng::standard_button::Apply);
        dialog.button_box().add_button(ng::standard_button::Cancel);
        ng::sink events;
        events += dialog.button_box().Clicked([&](ng::standard_button aButton)
            {
                if (aButton != ng::standard_button::Apply) return;
                use(css.text().to_std_string());
                if (auto const d = current(); d && iRendered) render(*d);
            });
        dialog.center_on_parent();
        dialog.set_ready_to_render(true);
        css.set_focus();
        if (dialog.exec() == ng::dialog_result::Accepted) use(css.text().to_std_string());
    }

    void main_window::show_image(fs::path const& aPath)
    {
        ng::dialog dialog{ top(), ng::size{ 800.0_dip, 600.0_dip }, ng::string{ path_to_utf8(aPath.filename()) }, ng::window_style::DefaultDialog | ng::window_style::Modal | ng::window_style::Resize };
        open_dialog const opened{ *this, dialog };
        ng::vertical_layout layout{ dialog.client_layout() };
        try
        {
            ng::image_widget picture{ layout, ng::image{ ng::string{ path_to_utf8(aPath) } } };
            picture.set_size_policy(ng::size_constraint::Expanding);
            dialog.center_on_parent();
            dialog.set_ready_to_render(true);
            dialog.exec();
        }
        catch (std::exception const& e) { error(e.what()); }
    }

    void main_window::show_panel(ng::tab_page_container<>& aPanel, bool aShow)
    {
        aPanel.show(aShow);
        if (!iQuiet) iSettings.set(&aPanel == &iLeft ? "files-panel" : "document-panel", aShow ? "true" : "false"); // (for next time)
    }

    bool main_window::nothing_open() const { return iDocuments.empty() && iPdfs.empty() && iWorkspace.folders().empty(); }

    void main_window::show_panels()
    {
        iNothingOpen = nothing_open();
        bool const wanted = !iQuiet && !iNothingOpen;
        iLeft.show(wanted && iSettings.get_bool("files-panel", true));
        iRight.show(wanted && iSettings.get_bool("document-panel", true));
    }

    void main_window::show_left(std::uint32_t aTab)
    {
        if (iLeft.hidden()) show_panel(iLeft, true);
        iLeft.tab(aTab).select();
    }

    void main_window::set_quiet(bool aQuiet)
    {
        iQuiet = aQuiet;
        show_panels();
        iStatus.show(!aQuiet);
        if (auto const d = current()) d->view.set_focus();
    }
}
