// FizzNib - the main window
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "editor.hpp"
#include "i18n.hpp"
#include "list_panel.hpp"
#include "pdf_view.hpp"
#include "preferences.hpp"
#include "sounds.hpp"
#include "statistics_window.hpp"
#include "tray.hpp"

#include <fizznib/core/files.hpp>
#include <fizznib/core/online.hpp>
#include <fizznib/core/open_with.hpp>
#include <fizznib/core/references.hpp>
#include <fizznib/core/search.hpp>
#include <fizznib/core/settings.hpp>

#include <neogfx/app/app.hpp>
#include <neogfx/app/drag_drop.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/menu_bar.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/splitter.hpp>
#include <neogfx/gui/widget/progress_bar.hpp>
#include <neogfx/gui/widget/status_bar.hpp>
#include <neogfx/gui/widget/tab_page_container.hpp>
#include <neogfx/gui/widget/toolbar.hpp>
#include <neogfx/gui/window/window.hpp>

#include <array>
#include <future>
#include <optional>

namespace fizznib
{
    class main_window;

    struct update_answer { std::optional<release> latest; std::string error; };
    struct grammar_answer { std::vector<grammar_problem> problems; std::string error; };

    // what the windows share
    struct session
    {
        ng::app& app;
        settings options; // what's remembered
        preferences chosen;
        workspace files;
        bibliography references;
        std::optional<fs::path> referencesPath;
        dictionary words;
        writing_log log;
        std::string stylesheet; // the rendered view's: custom.css in the settings folder
        bool spelling = false, autocorrect, autoSave, dark, lineNumbers;
        find_query finding; // what was last looked for
        struct replaced_file { fs::path path; std::string before, after; };
        std::vector<replaced_file> replaced; // by the last Replace in Results
        double zoom = 1.0; // of documents' text
        ng::font_info font; // likewise, before zooming
        fs::path wordsPath;
        std::vector<std::string> happened; // since the program was started: see main_window::show_log
        std::optional<bool> darkWanted; // by the time of day or the system, when last looked at
        std::future<std::optional<bool>> systemDark;
        std::chrono::steady_clock::time_point nextSystemDark{};
        std::future<update_answer> update;
        bool updateAsked = false; // by the user, who's then told the answer whatever it is
        std::unique_ptr<tray> icon; // while the program's kept running
        bool exiting = false;
        std::vector<std::string> layoutSaved;
        std::vector<std::pair<std::string, reading_place>> places, placesSaved; // in each document, the most recent first
        std::chrono::steady_clock::time_point saved{};
        bool preferencesChanged = false;
        ng::sink events;
        int busy = 0; // using windows, so none can be destroyed
        std::vector<std::unique_ptr<main_window>> windows; // (one that's closed is destroyed by one that isn't: see main_window::tick)

        instance const& programs;
        std::chrono::steady_clock::time_point asked{}; // when other programs' requests were last looked for

        session(ng::app& aApp, instance const& aPrograms);
        ~session();
        // the windows, their panes and what's open in them are remembered for each set of folders that has been open
        std::vector<std::string> folders() const;
        std::vector<std::vector<std::string>> remembered() const; // those of the folders that are open: each window's contents
        void open_windows(); // as remembered, or one
        void change_folders(main_window& aWindow, std::function<void()> const& aChange); // aChange opens or closes some
        main_window& new_window(std::vector<std::string> const& aContents = {});
        void remember(main_window const* aClosing = nullptr); // (without that one)
        void remember_changes(); // if there are any
        void note_place(fs::path const& aDocument, reading_place const& aPlace);
        void note_places(); // of what's open
        reading_place place(fs::path const& aDocument) const; // (its start if it isn't known)
        void moved(fs::path const& aFrom, fs::path const& aTo); // a document: what's remembered of it goes with it
        void apply_preferences(); // if they've changed
        void open_requests(); // the files that other programs have asked for
        void exit();
    };

    class main_window : public ng::drag_drop_target<ng::window> // (files from other programs)
    {
        friend struct session;
    public:
        main_window(session& aSession, std::size_t aNumber, std::vector<std::string> const& aContents);
        ~main_window();
        void close() override;
    private:
        // the middle of the window: either tabs, or a splitter with other panes in it
        struct pane
        {
            pane* parent = nullptr;
            std::unique_ptr<ng::splitter> splitter;
            bool horizontal = true; // the splitter's parts are side by side
            std::vector<std::unique_ptr<pane>> parts;
            std::unique_ptr<ng::tab_page_container<>> tabs;
            ng::sink events;
            ng::i_widget& widget() { return splitter ? static_cast<ng::i_widget&>(*splitter) : *tabs; }
        };
        enum class side { Centre, Left, Right, Top, Bottom };
        struct drop_place
        {
            pane* in;
            side where;
            std::optional<std::uint32_t> index; // between tabs
            ng::rect shown;
        };
        // what a command has to have to be used (Tab: a document or PDF; Tabs: more than one in the pane)
        enum class needs { Nothing, Document, Tab, Tabs, OtherPane, Folder, Workspace, Table, Dictionary, Replaced, Count };
        struct drag_state
        {
            fs::path path;
            ng::point from;
            ng::point at;
            bool active = false; // (not until it has moved far enough not to be a click)
            std::optional<drop_place> place;
            bool files = false; // from another program
        };
        struct document
        {
            pane* in;
            ng::i_tab_page* page;
            std::unique_ptr<ng::vertical_layout> layout; // (the page's: another one if it moves to another pane)
            find_bar find; // above the text, when it's wanted
            ng::splitter panes;
            editor view;
            ng::text_edit rendered; // the document as it reads
            bool renderPending = true;
            double zoom = 0.0; // that its text is shown at (0: its font has changed): that of a document that can't be seen waits until it can
            bool colorsPending = false; // likewise
            bool titleDirty = false;
            std::optional<scroll_place> renderedScroll; // likewise
            std::array<double, 3> renderedAt{}; // its scrollbar's position, maximum and page when last looked at
            reading_place place() const { return { view.caret(), view.scrolled(), renderedScroll ? *renderedScroll : scrolled_to(rendered) }; }
            std::optional<writing_target> short_of; // the target it hadn't reached when last looked at
            bool conflict = false; // the file changed on disk while there were changes here: not saved unless asked
            ng::sink tabEvents;
            document(pane& aPane, ng::i_tab_page& aPage, fs::path const& aPath, editor_colors const& aPalette) :
                in{ &aPane }, page{ &aPage }, layout{ std::make_unique<ng::vertical_layout>(aPage.as_widget()) }, find{ *layout }, panes{ *layout, ng::splitter_style::Horizontal }, view{ panes.layout(), aPath, aPalette }, rendered{ panes.layout(), ng::text_edit_caps::MultiLine | ng::text_edit_caps::AllowRichText | ng::text_edit_caps::AllowExternalResources /* images */, ng::frame_style::NoFrame }
            {
                layout->set_padding(ng::padding{ 0.0 });
                layout->set_spacing(ng::size{});
                find.hide();
                panes.set_size_policy(ng::size_constraint::Expanding);
                panes.layout().set_spacing(ng::size{}); // (nothing to see between the views; it can still be dragged)
                rendered.set_size_policy(ng::size_constraint::Expanding);
                rendered.set_read_only();
                rendered.set_padding(ng::padding{ 24.0, 16.0 });
                rendered.hide();
            }
        };
        struct pdf_tab
        {
            pane* in;
            ng::i_tab_page* page;
            std::unique_ptr<ng::vertical_layout> layout; // (likewise)
            pdf_panel panel;
            ng::sink tabEvents;
            pdf_tab(pane& aPane, ng::i_tab_page& aPage, fs::path const& aPath, std::string const& aPassword) :
                in{ &aPane }, page{ &aPage }, layout{ std::make_unique<ng::vertical_layout>(aPage.as_widget()) }, panel{ *layout, aPath, aPassword }
            {
                layout->set_padding(ng::padding{ 0.0 });
                layout->set_spacing(ng::size{});
            }
        };
        void make_menus();
        void make_toolbar();
        ng::i_action& command(ng::i_menu& aMenu, std::string const& aText, std::string const& aShortcut, std::function<void()> aFunction, std::function<bool()> aOn = {});
        void later(std::function<void()> aFunction); // once the current event has been handled
        void tick();
        // documents
        document* current();
        document* find(fs::path const& aPath);
        document* open(fs::path const& aPath, std::size_t aPosition = 0, std::size_t aLength = 0);
        void open_pdf(fs::path const& aPath); // here or, if that's wanted or it can't be here, with the system's program
        pdf_tab* current_pdf();
        pdf_tab* find_pdf(fs::path const& aPath);
        void close_tab(pdf_tab& aPdf);
        bool save(document& aDocument, bool aAsked);
        void save_all();
        void close_tab(document& aDocument);
        void each(std::function<void(document&)> const& aFunction); // every window's documents
        // panes
        std::unique_ptr<pane> make_pane();
        std::vector<pane*> panes(); // those with tabs
        void list_panes(pane& aPane, std::vector<pane*>& aPanes);
        std::pair<ng::i_layout*, std::unique_ptr<pane>*> slot(pane& aPane, std::uint32_t& aIndex);
        pane& split(pane& aPane, side aSide);
        void remove_pane(pane& aPane);
        void check_panes();
        bool available(needs aNeeds);
        void enable_commands(); // those that can be used
        ng::image logo(double aWidth) const; // for what it's shown on
        bool on_dark() const;
        void about();
        void paint_logo(ng::i_graphics_context& aGc, ng::rect const& aArea);
        void remove_empty_panes();
        void replace_contents(std::vector<std::string> const& aContents);
        void move(document& aDocument, pane& aPane, std::optional<std::uint32_t> aIndex = {});
        void move(pdf_tab& aPdf, pane& aPane, std::optional<std::uint32_t> aIndex = {});
        void move_page(pane*& aIn, ng::i_tab_page*& aPage, std::unique_ptr<ng::vertical_layout>& aLayout, std::initializer_list<ng::i_widget*> aContents, pane& aPane, std::optional<std::uint32_t> aIndex, std::function<void()> const& aMoved);
        std::optional<std::pair<pane*, ng::i_tab_page*>> where(fs::path const& aPath); // the document or PDF is, if it's open
        void move_to_new_pane(side aSide);
        void move_to_next_pane();
        void move_to_new_window();
        void describe(pane& aPane, std::vector<std::string>& aContents);
        void restore(pane& aPane, std::vector<std::string> const& aContents, std::size_t& aLine);
        // dragging tabs, and files from the list
        void watch_tab(document& aDocument);
        void watch_tab(pdf_tab& aPdf);
        void drag(ng::mouse_event const& aEvent, std::function<std::optional<fs::path>()> const& aPath);
        std::optional<drop_place> place_at(ng::point const& aPosition, fs::path const& aPath);
        void drop(fs::path const& aPath, drop_place const& aPlace);
        void files_dragged(ng::i_drag_drop_file_list const& aFiles, ng::point const& aWhere);
        bool is_shown_in_tab(fs::path const& aPath) const;
        void paint_drag(ng::i_graphics_context& aGc);
        void set_paper(document& aDocument);
        void page_removed(ng::i_tab_page& aPage);
        void new_document();
        void new_document_in(fs::path const& aFolder);
        void follow(std::string const& aTarget, bool aWiki);
        void open_source(std::string const& aKey); // what a citation is of, if the bibliography says where it is
        void check_disk();
        // workspaces
        void open_folder(fs::path const& aFolder);
        void close_folder();
        // panels
        void show_files(); // in every window
        void list_files();
        void show_search();
        void show_sidebar();
        void show_status();
        void show_progress();
        void render(document& aDocument);
        void apply_settings();
        void set_dark(bool aDark);
        // others
        void format(std::function<edit(std::u32string_view, selection)> aCommand);
        void toggle_find();
        void find_text(bool aForward);
        void find_command(document& aDocument, find_bar::command aCommand);
        void export_document(export_format const& aFormat);
        void open_bibliography(fs::path const& aPath);
        void remember();
        void complete_here();
        std::optional<std::string> ask(std::string const& aTitle, std::string const& aQuestion, std::string const& aAnswer = {});
        void rename_document();
        void move_document();
        void duplicate_document();
        void delete_document();
        void new_folder();
        void new_folder_in(fs::path const& aParent);
        void rename_a_tag(std::string const& aTag = {});
        void edit_project();
        void export_project();
        std::vector<std::string> export_options() const;
        void start_export(std::function<std::vector<std::string>()> aArguments, fs::path const& aTarget, fs::path const& aFolder);
        void show_timer();
        void play_sound(std::string const& aSetting, std::string const& aStandard, double aLeastSeconds = 0.0);
        void check_target(); // whether it has just been reached
        bool fizzing(); // whether there should be bubbles
        void show_fizz(ng::widget_timer& aTimer);
        void toggle_timer();
        void show_statistics(bool aEditTarget);
        void refresh_statistics();
        void open_dictionary();
        void import_document();
        void print_document();
        void edit_stylesheet();
        void show_image(fs::path const& aPath);
        void show_left(std::uint32_t aTab); // files, search or tags
        void set_quiet(bool aQuiet);
        void show_panel(ng::tab_page_container<>& aPanel, bool aShow); // the files' or the document's
        void show_panels(); // those that are to be, if there's anything for them to show
        bool nothing_open() const;
        fs::path settings_folder() const;
        // (see extras.cpp)
        std::optional<std::size_t> choose(std::string const& aTitle, std::vector<std::string> const& aItems, std::string const& aHint = {});
        void show_text(std::string const& aTitle, std::string const& aText);
        void show_menu(ng::point const& aWhere, std::vector<std::pair<std::string, std::function<void()>>> const& aItems); // (no text: a separator)
        void tell(std::string const& aText); // in the status bar, and the log
        void note(std::string const& aText); // in the log
        void show_log();
        std::string shortcut(std::string const& aCommand, std::string const& aStandard) const;
        void run_a_command();
        void change_shortcuts();
        void remember_recent(fs::path const& aPath);
        void open_recent();
        fs::path current_folder(); // the current document's, else the workspace's (empty: there's neither)
        void new_from_template();
        void edit_assets();
        void load_snippets();
        void add_image(ng::image const& aImage);
        void insert_image(fs::path const& aFile);
        void insert_image_file();
        void add_image_file(fs::path aFile);
        void file_menu(std::string const& aPlace, ng::point const& aWhere);
        void change_folder_look(fs::path const& aFolder, int aWhat);
        bool ask_color(std::string& aColor); // false: cancelled
        std::map<std::string, std::string> tag_colors() const;
        void tag_menu(std::string const& aTag, ng::point const& aWhere);
        void search_for_tag(std::string const& aTag);
        void replace_in_results();
        void undo_replace_in_results();
        void show_graph();
        void show_problems();
        void run_program(std::string const& aTitle, std::vector<std::string> aCommand, fs::path const& aFolder);
        void program_ended();
        void run_custom_command();
        void export_with_profile();
        void export_bundle(bool aPacked);
        void import_bundle();
        void format_references();
        void zoom(int aBy); // 0: as it was
        void set_text_size(document& aDocument);
        void check_dark_mode();
        void apply_theme();
        editor_options writing_options() const;
        void toggle(std::string const& aSetting, std::string const& aName);
        std::optional<std::string> preview(document& aDocument, std::size_t aPosition) const; // of what a link and so on leads to
        // (see helpers.cpp)
        void welcome();
        void make_example();
        void look_for_update(bool aAsked);
        void check_update();
        void check_grammar_here();
        void grammar_checked();
        void files_dropped(std::vector<fs::path> const& aFiles, std::optional<ng::point> const& aWhere /* in this window */);
        void keep_in_tray();
        void come_back();
        void do_key_action(key_action aAction); // Vim's and Emacs'
        void error(std::string const& aText);
        // what the next dialog belongs to: the last one that's still open (or the window would work again once that one closes), else the window
        ng::i_widget& top() { return iDialogs.empty() ? static_cast<ng::i_widget&>(*this) : *iDialogs.back(); }
        struct open_dialog // for as long as it is
        {
            std::vector<ng::i_widget*>& dialogs;
            open_dialog(main_window& aWindow, ng::i_widget& aDialog) : dialogs{ aWindow.iDialogs } { dialogs.push_back(&aDialog); }
            open_dialog(open_dialog const&) = delete;
            ~open_dialog() { dialogs.pop_back(); }
        };
    private:
        session& iSession;
        std::size_t iNumber;
        ng::app& iApp;
        settings& iSettings;
        preferences& iPreferences;
        workspace& iWorkspace;
        bibliography& iBibliography;
        dictionary& iDictionary;
        bool& iSpelling;
        bool& iAutocorrect;
        std::map<std::string, std::string> iSnippets;
        writing_log& iLog;
        pomodoro iPomodoro;
        std::optional<fs::path>& iBibliographyPath;
        bool& iDark;
        bool& iAutoSave;
        bool iRendered = false;
        bool& iLineNumbers;
        bool iFocusMode = false;
        bool iQuiet = false;
        bool iNothingOpen = false; // (no documents or workspace)
        bool iClosing = false;
        std::vector<std::function<void()>> iLater;
        std::vector<ng::i_widget*> iDialogs;
        std::future<std::string> iExport; // an error, or nothing
        fs::path iExportTarget;
        fs::path iExportCopy;
        std::future<process_result> iProgram;
        std::string iProgramTitle;
        fs::path iProgramFile; // to be removed when it ends
        std::future<grammar_answer> iGrammar;
        fs::path iGrammarPath; // what was checked
        std::u32string iGrammarText; // likewise, as it was
        fs::path iSearchIn; // empty: the whole workspace
        std::chrono::steady_clock::time_point iNextSave{}, iNextCheck{}, iNextSecond{};
        ng::sink iEvents;
        // widgets
        struct menu_command { ng::ref_ptr<ng::i_action> action; std::function<void()> function; std::string standard; /* shortcut */ needs what = needs::Nothing; std::function<bool()> on; /* if it turns something on and off */ };
        std::map<std::string, menu_command> iCommands; // by name
        needs iNeeds = needs::Nothing; // of the commands being added
        std::optional<std::array<bool, static_cast<std::size_t>(needs::Count)>> iAvailable; // which needs are met
        struct { document const* in = nullptr; std::size_t at = 0, size = 0; bool result = false; } iInTable; // (looked for only when the caret has moved)
        ng::menu_bar iMenus;
        ng::toolbar iToolbar;
        ng::status_bar iStatus;
        ng::horizontal_layout iStatusLayout; // (the status bar's own keeps the place of what's hidden)
        ng::progress_bar iLoading; // of the document that's being loaded
        std::optional<ng::scoped_mouse_cursor> iWaiting; // while there is one
        ng::label iTimerText; // while it runs
        meter iTargetBar; // likewise, while the document has one
        ng::widget<> iCountsArea; // (takes the mouse, which the counts, being disabled, don't)
        ng::horizontal_layout iCountsLayout;
        text_line iCounts;
        fizz iFizz;
        sounds iSounds;
        std::unique_ptr<statistics_window> iStatistics;
        ng::splitter iPanes;
        ng::tab_page_container<> iLeft;
        ng::vertical_layout iFilesLayout;
        ng::line_edit iFilter;
        list_panel iFiles;
        ng::vertical_layout iSearchLayout;
        ng::line_edit iQuery;
        list_panel iResults;
        ng::vertical_layout iTagsLayout;
        list_panel iTags;
        ng::widget<> iCentre;
        ng::vertical_layout iCentreLayout;
        std::unique_ptr<pane> iRootPane;
        pane* iActive = nullptr; // where the keyboard was last: documents open there
        std::optional<ng::texture> iLogo;
        double iLogoSize = 0.0;
        bool iLogoOnDark = false;
        std::optional<drag_state> iDrag;
        ng::sink iFilesDragged; // (when they are no longer over the window)
        ng::i_tab_page const* iShown = nullptr; // whose links and so on are in the sidebar
        ng::tab_page_container<> iRight;
        ng::vertical_layout iOutlineLayout;
        list_panel iOutline;
        ng::vertical_layout iRelatedLayout;
        list_panel iRelated;
        ng::vertical_layout iReferencesLayout;
        list_panel iReferences;
        std::vector<std::unique_ptr<document>> iDocuments;
        std::vector<std::unique_ptr<pdf_tab>> iPdfs;
        ng::widget_timer iTimer;
        bool iFizzTimerRuns = false; // (only while there are bubbles)
        ng::widget_timer iFizzTimer;
    };
}
