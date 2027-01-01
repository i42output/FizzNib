// FizzNib - a PDF's pages
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "i18n.hpp"

#include <fizznib/core/pdf.hpp>

#include <neogfx/neogfx.hpp>
#include <neogfx/app/i_clipboard.hpp>
#include <neogfx/gfx/texture.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/spacer.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/scrollable_widget.hpp>
#include <neogfx/gui/widget/timer.hpp>

#include <functional>
#include <future>

namespace fizznib
{
    namespace ng = neogfx;
    using namespace ng::unit_literals;

    class pdf_view : public ng::framed_scrollable_widget, public ng::i_clipboard_sink
    {
    public:
        pdf_view(ng::i_layout& aLayout, fs::path const& aPath, std::string const& aPassword); // throws as pdf_document does
        ~pdf_view();
        std::function<void()> on_changed; // the page that's shown, or its size
        std::function<void(std::string const&)> on_address; // a link to the web has been clicked
    public:
        fs::path const& path() const { return iPath; }
        pdf_document const& content() const { return *iDocument; }
        std::size_t page() const; // the one in the middle
        void go_to(std::size_t aPage);
        double scrolled() const; // how much of it is above, of 1
        void set_scrolled(double aPlace); // (once it can be seen)
        double zoom() const; // 1: as large as it is on paper
        void zoom(int aBy); // 1: larger; -1: smaller; 0: as wide as this is
        bool find(std::string const& aWhat, bool aForward); // false: it isn't there
    public:
        ng::rect scroll_area() const override;
        void paint(ng::i_graphics_context& aGc) const override;
        void resized() override;
        void focus_gained(ng::focus_reason aFocusReason) override;
        void focus_lost(ng::focus_reason aFocusReason) override;
        bool mouse_wheel_scrolled(ng::mouse_wheel aWheel, ng::point const& aPosition, ng::delta aDelta, ng::key_modifier aKeyModifier) override;
        void mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        void mouse_button_double_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        void mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition) override;
        void mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
    public:
        bool can_undo() const override { return false; }
        bool can_redo() const override { return false; }
        bool can_cut() const override { return false; }
        bool can_copy() const override { return iSelected && iSelected->first != iSelected->last; }
        bool can_paste() const override { return false; }
        bool can_delete_selected() const override { return false; }
        bool can_select_all() const override { return true; }
        void undo(ng::i_clipboard&) override {}
        void redo(ng::i_clipboard&) override {}
        void cut(ng::i_clipboard&) override {}
        void copy(ng::i_clipboard& aClipboard) override;
        void paste(ng::i_clipboard&) override {}
        void delete_selected() override {}
        void select_all() override;
    protected:
        bool use_scrollbar_container_updater() const override { return false; } // (at once, as the size changes)
        void scrollbar_updated(ng::i_scrollbar const& aScrollbar, ng::i_scrollbar::update_reason_e aReason) override;
    private:
        struct place // in the text
        {
            std::size_t page, character;
            auto operator<=>(place const&) const = default;
        };
        struct range { place first, last; };
        struct picture { std::size_t page; std::size_t width; ng::texture image; };
        struct drawn { std::size_t page, width, height; std::vector<std::uint8_t> pixels; };
        double scale() const; // pixels in a point
        void change_zoom(std::optional<double> aZoom);
        double top(std::size_t aPage) const; // from the top of the first
        double height() const;
        double width() const;
        ng::rect page_rect(std::size_t aPage) const; // as it's scrolled
        std::pair<std::size_t, std::size_t> seen() const; // the pages that can be seen
        std::optional<std::pair<std::size_t, ng::point>> page_at(ng::point const& aPosition) const; // in points
        std::optional<place> character_at(ng::point const& aPosition) const;
        std::u32string const& text(std::size_t aPage) const;
        void select(std::optional<range> const& aRange);
        void draw();
    private:
        fs::path iPath;
        std::shared_ptr<pdf_document const> iDocument; // (shared with what's drawing it)
        std::vector<double> iTops; // of the pages, in points, without the gaps between them
        double iWidest = 1.0;
        std::optional<double> iZoom; // none: as wide as this is
        std::optional<double> iScroll; // where to, once this can be seen
        std::vector<std::unique_ptr<picture>> iPictures; // the last few, the most recent first
        std::future<drawn> iDrawing;
        mutable std::vector<std::optional<std::u32string>> iTexts;
        std::optional<range> iSelected;
        std::vector<std::vector<pdf_document::box>> iBoxes; // around what's selected, from its first page
        std::optional<place> iDragged; // from here
        std::optional<ng::point> iPressed;
        ng::widget_timer iTimer;
    };

    // (it can be made narrower than what's in it, which then takes two rows: see pdf_panel::fit)
    struct pdf_bar : ng::widget<>
    {
        explicit pdf_bar(ng::i_layout& aLayout) : ng::widget<>{ aLayout } {}
        ng::size minimum_size(ng::optional_size const& aAvailableSpace = ng::optional_size{}) const override
        {
            auto result = ng::widget<>::minimum_size(aAvailableSpace);
            result.cx = std::min(result.cx, static_cast<double>(60.0_dip));
            return result;
        }
    };

    // the view and what's above it
    class pdf_panel
    {
    public:
        pdf_panel(ng::i_layout& aLayout, fs::path const& aPath, std::string const& aPassword);
        void edit_find(); // puts the keyboard there
        void find(bool aForward);
        ~pdf_panel() { iFitter.cancel(); }
        void show_place(); // which page it is, and the size
    public:
        pdf_bar bar;
        pdf_view view;
        std::function<void(std::string const&)> on_tell;
    private:
        void fit();
    private:
        ng::vertical_layout iRows;
        ng::horizontal_layout iRow;
        ng::push_button iSmaller, iLarger, iFit;
        ng::line_edit iPage;
        ng::label iPages;
        ng::horizontal_spacer iSpace;
        ng::line_edit iFind;
        ng::push_button iPrevious, iNext;
        ng::horizontal_layout iSecond;
        ng::horizontal_spacer iSpace2;
        bool iNarrow = false;
        double iWidth = 0.0; // that one row takes
        ng::widget_timer iFitter;
        ng::sink iEvents;
    };
}
