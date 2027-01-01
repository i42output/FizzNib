// FizzNib - the Markdown editor
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "colors.hpp"
#include "find_bar.hpp"

#include <fizznib/core/assist.hpp>
#include <fizznib/core/edit.hpp>
#include <fizznib/core/keys.hpp>
#include <fizznib/core/spelling.hpp>
#include <fizznib/core/writing.hpp>

#include <neogfx/neogfx.hpp>
#include <neogfx/gfx/image.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gui/window/tooltip.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <string_view>

namespace fizznib
{
    namespace ng = neogfx;
    using namespace ng::unit_literals;

    struct editor_options
    {
        bool typewriter = false; // the caret's line stays in the middle
        bool whitespace = false; // spaces and tabs can be seen
        bool brackets = true; // closed as they are opened
        bool problems = false; // underlined
        bool previews = false; // images, math and links are shown as they'll read, except where the caret is
        bool tools = false; // a toolbar beside what's been selected
        int keys = 0; // 1: Vim's; 2: Emacs'
        std::optional<readability_formula> readability; // how hard each sentence is to read is shown behind it
        bool operator==(editor_options const&) const = default;
    };

    // how a rich text or the editor is to be told where an image is (none: there's no such file)
    std::optional<std::string> image_address(fs::path const& aFolder, std::string const& aTarget);

    struct scroll_place // where a view has been scrolled to, whatever its width and its font: the line at its top
    {
        std::size_t top = 0; // (a character of it)
        double offset = 0.0; // how far it is from the top, before the DPI's scaling
        bool operator==(scroll_place const&) const = default;
    };
    scroll_place scrolled_to(ng::text_edit const& aView);
    void scroll_view_to(ng::text_edit& aView, scroll_place const& aPlace);

    struct reading_place // what's remembered of a document that has been closed
    {
        std::size_t caret = 0;
        scroll_place text, rendered;
        double pdf = 0.0; // a PDF's: how much of it is above, of 1
        bool operator==(reading_place const&) const = default;
    };

    class editor : public ng::text_edit
    {
    public:
        editor(ng::i_layout& aLayout, fs::path const& aPath, editor_colors const& aPalette);
        ~editor();
    public:
        fs::path const& path() const { return iPath; }
        analysis const& content() const { return iAnalysis; }
        void settle() { if (iStylePending) restyle(); } // brings content() up to date with contents()
        bool settled() const { return !iStylePending; }
        std::u32string const& contents() const { return iText; } // lines end with \n
        bool dirty() const { return iText != iSavedText; }
        std::chrono::steady_clock::duration idle() const { return std::chrono::steady_clock::now() - iEdited; } // since the last edit
        bool load(); // false: the file can't be read
        void save(); // throws if the file can't be written
        void save_copy(fs::path const& aPath) const;
        bool changed_on_disk() const;
        void set_colors(editor_colors const& aPalette);
        void set_text_font(neogfx::font_info const& aFont); // empty: the app's
        void set_line_numbers(bool aShow);
        void set_focus_mode(bool aFocus); // all but the caret's paragraph muted
        void go_to(std::size_t aPosition, std::size_t aLength = 0, bool aFocus = true);
        std::size_t caret() const; // (or where it will be, once the text has been loaded)
        scroll_place scrolled() const; // likewise, once it has been seen
        void set_place(std::size_t aCaret, scroll_place const& aScrolled);
        std::optional<double> progress() const { return iLoading ? std::optional<double>{ static_cast<double>(iLoading->done) / static_cast<double>(iLoading->utf8.size()) } : std::nullopt; } // of loading (none: it's loaded)
        fizznib::selection selected() const;
        void fold(bool aFold); // the section that the caret is in
        void fold_all(bool aFold);
        void apply(edit const& aEdit);
        bool reload(); // what another program (or replacing in many documents) has made of it: undoable too
        void replace_all_text(std::u32string const& aText); // undoable
        // these throw std::runtime_error if what's to be found is an expression that can't be understood
        bool find_next(find_query const& aQuery, bool aForward);
        std::size_t mark_all(std::optional<find_query> const& aQuery); // shows them (none: no longer), and says how many there are
        void mark_only(find_query const& aQuery) { if (iMarked && (iMarked->what != aQuery.what || iMarked->options != aQuery.options)) mark_all({}); }
        bool replace_found(find_query const& aQuery); // if it's what's selected
        std::size_t replace_all(find_query const& aQuery);
        void select_found(); // instead of showing it
        void show_found(std::optional<std::pair<std::size_t, std::size_t>> const& aFound);
        void transform_selection(transform aTransform);
        void edit_table(std::function<void(table&, std::size_t /* row */, std::size_t /* column */)> aChange);
        void insert_snippet(std::string_view aSnippet, std::size_t aFirst); // in place of the text from aFirst to the caret
        void check_spelling(dictionary const* aDictionary); // none: not checked
        void set_options(editor_options const& aOptions);
        std::vector<problem> const& problems() const { return iProblems; } // if they're wanted
        void set_autocorrect(std::optional<autocorrect_options> const& aOptions);
        void set_grammar(std::vector<problem> aProblems); // underlined, until what each is about is changed
        std::string keys_status() const { return iOptions.keys == 1 ? iVim.status() : std::string{}; }
        bool wants(std::string const& aShortcut); // rather than it being a command's: it has then been done
    public:
        std::function<void()> on_changed;
        std::function<void()> on_moved;
        std::function<void(std::string const&, bool /* wiki link */)> on_follow;
        std::function<void(std::string const&)> on_citation; // Ctrl+click on one: its key
        std::function<void()> on_complete; // Ctrl+Space
        std::function<void(ng::image const&)> on_paste_image;
        std::function<std::optional<std::string>(std::size_t)> on_hover; // what to show when the mouse rests on a position
        std::function<void(key_action)> on_key_action; // Vim's and Emacs', other than undo and redo
        std::function<void(int)> on_tool; // the toolbar beside the selection
        std::function<void(int)> on_zoom; // Ctrl and the mouse wheel: 1 or -1
    public:
        void paint(ng::i_graphics_context& aGc) const override;
        bool can_undo() const override { return !iUndo.empty(); }
        bool can_redo() const override { return !iRedo.empty(); }
        void undo(ng::i_clipboard& aClipboard) override;
        void redo(ng::i_clipboard& aClipboard) override;
        void focus_gained(ng::focus_reason aFocusReason) override;
        void paste(ng::i_clipboard& aClipboard) override;
        bool can_paste() const override;
        void select_all() override;
        void focus_lost(ng::focus_reason aFocusReason) override;
        bool mouse_wheel_scrolled(ng::mouse_wheel aWheel, ng::point const& aPosition, ng::delta aDelta, ng::key_modifier aKeyModifier) override;
        bool text_input(ng::i_string const& aText) override;
        bool key_pressed(ng::scan_code_e aScanCode, ng::key_code_e aKeyCode, ng::key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        void mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        void mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition) override;
        void mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        ng::mouse_cursor mouse_cursor() const override;
        void mouse_left() override;
    private:
        struct change
        {
            std::size_t position;
            std::u32string removed;
            std::u32string inserted;
            std::chrono::steady_clock::time_point when;
        };
        using look = std::uint32_t;
        void text_changed();
        void move_headings(std::size_t aPosition, std::u32string_view aRemoved, std::u32string_view aInserted);
        void replay(change const& aChange, bool aUndo);
        void restyle();
        std::vector<look> looks() const;
        ng::text_edit::style const& to_style(look aLook);
        bool next_cell(bool aForward);
        std::pair<std::size_t, std::size_t> body(std::size_t aHeading) const; // a section's text, after its heading's line
        bool folded(std::size_t aHeading) const;
        void set_folded(std::vector<std::size_t> const& aHeadings, bool aFold);
        void check_folds(); // shows what no longer has a heading to be opened by
        void reveal_caret();
        double fold_marker_x() const;
        void paint_whitespace(ng::i_graphics_context& aGc) const;
        void show_previews();
        bool act(key_result const& aResult); // whether there was anything to do
        bool press(char32_t aKey, bool aControl, bool aAlt);
        void show_mode();
        std::vector<ng::rect> tools() const; // where each is (none: not shown)
        ng::rect tools_area() const;
        void paint_tools(ng::i_graphics_context& aGc) const;
        void move_problems(std::size_t aPosition, std::size_t aRemoved, std::size_t aInserted);
        void centre_caret();
        void check_hover();
        void set_all_text(std::u32string const& aText);
        void load_more(std::size_t aBytes);
        void finish_loading(); // at once
    private:
        fs::path iPath;
        editor_colors iColors;
        bool iCrLf = false;
        bool iBusy = false; // the text is being changed by the editor itself
        fs::file_time_type iModified;
        std::u32string iText;
        std::u32string iSavedText;
        // a long text is shown a piece at a time, so that the app isn't held up (it's read-only until then)
        struct loading
        {
            std::string utf8;
            std::vector<std::pair<std::ptrdiff_t, look>> runs; // the runs' ends, as offsets in the UTF-8 text
            std::size_t run = 0;
            std::size_t done = 0; // of the UTF-8 text
            std::size_t characters = 0; // that are shown
            std::size_t piece = 32768;
            std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now(); // when some was shown
            std::optional<std::pair<std::size_t, std::size_t>> goTo; // when it's all there
            bool focus = true; // likewise
        };
        std::optional<loading> iLoading;
        std::vector<std::pair<std::ptrdiff_t, look>> styled_runs(std::u32string const& aText, std::string& aUtf8) const;
        analysis iAnalysis;
        std::vector<look> iLooks; // as shown, by character
        std::map<look, ng::text_edit::style> iStyles;
        std::vector<change> iUndo;
        std::vector<change> iRedo;
        bool iStylePending = false;
        std::chrono::steady_clock::time_point iChanged; // when the text last was, by typing: styling waits for a pause
        std::chrono::steady_clock::time_point iEdited; // likewise, by undo and redo too
        std::chrono::steady_clock::duration iPause{}; // to wait for in typing before styling: longer the longer that styling takes
        mutable std::vector<std::size_t> iLineStarts; // empty: to be found again
        bool iLineNumbers = false;
        bool iFocusMode = false;
        std::pair<std::size_t, std::size_t> iFocused{};
        std::pair<std::size_t, std::size_t> focused() const;
        dictionary const* iDictionary = nullptr;
        std::optional<autocorrect_options> iAutocorrect;
        editor_options iOptions;
        mutable std::vector<problem> iProblems; // as of the last looks()
        std::vector<problem> iGrammar;
        std::vector<shown> iPreviews; // all that there could be
        std::map<std::string, std::optional<std::string>> iImages; // addresses, by target
        vim_keys iVim;
        emacs_keys iEmacs;
        bool iTools = false; // shown, if there's a selection
        ng::point iToolsAt; // where the mouse was let go of, from the top left of the selection's last line (so that they scroll with it)
        bool iToolPressed = false;
        std::optional<find_query> iMarked;
        std::optional<std::pair<std::size_t, std::size_t>> iFoundHere; // the one that was gone to last
        bool iCentrePending = false;
        std::optional<scroll_place> iScroll; // where it was when it was last open: it's kept there, as images are loaded and the window is laid out, until anything is done here
        bool iPreviewsPending = false; // the caret has moved (it can while the text is being changed, when what iPreviews has is out of date)
        std::optional<std::pair<ng::point, std::chrono::steady_clock::time_point>> iRests; // the mouse, here since then
        std::unique_ptr<ng::tooltip> iTooltip;
        bool iFolding = false;
        std::vector<selection> iStops; // of a snippet, still to visit
        ng::sink iEvents;
        ng::widget_timer iStyler;
        ng::widget_timer iLoader;
    };
}
