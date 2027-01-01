// FizzNib - the writing target, the timer and the statistics, in a window that stays in front
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fizz.hpp"

#include <fizznib/core/files.hpp>
#include <fizznib/core/markdown.hpp>

#include <neogfx/neogfx.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/label.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/radio_button.hpp>
#include <neogfx/gui/widget/spin_box.hpp>
#include <neogfx/gui/widget/text_edit.hpp>
#include <neogfx/gui/window/window.hpp>

namespace fizznib
{
    namespace ng = neogfx;
    using namespace ng::unit_literals;

    std::string timer_text(pomodoro const& aTimer); // "Work 24:31", or without its first word:
    std::string timer_time(pomodoro const& aTimer);
    double target_progress(writing_target const& aTarget, statistics const& aStatistics); // percent, 100 at most
    ng::color target_color(double aProgress); // pastel red, then pastel green once it's been reached
    ng::dimension target_outline(); // the width of the black line around what has that colour
    void show_count(ng::label& aLabel, std::string const& aCount, std::optional<ng::color> const& aColor); // (no colour: like other text, without the outline, whose width is the font's)

    // how much has been done (neoGFX's progress bar is always moving, and these can be there for hours)
    class meter : public ng::widget<>
    {
    public:
        meter(ng::i_layout& aLayout, ng::size const& aSize);
        void set_value(double aPercent);
        void set_color(ng::color const& aColor); // instead of the accent colour, and with a black outline
        void paint(ng::i_graphics_context& aGc) const override;
    private:
        double iValue = 0.0;
        std::optional<ng::color> iColor;
    };

    // a line of text whose parts can look different: they're spaced as one text's are, as those of labels side by side aren't
    class text_line : public ng::text_edit
    {
    public:
        struct part
        {
            std::string text;
            std::optional<ng::color> color = {}; // with a black outline
            std::optional<ng::font> font = {};
            bool operator==(part const&) const = default;
        };
    public:
        text_line(ng::i_layout& aLayout);
        void show_parts(std::vector<part> const& aParts, ng::font const& aLargest); // (its height is always that of the largest font)
    private:
        std::vector<part> iParts;
    };

    class statistics_window : public ng::window
    {
    public:
        struct contents
        {
            struct document { std::string name; statistics counts; std::optional<writing_target> target; };
            std::optional<document> current;
            std::size_t documents = 0, words = 0, characters = 0, tags = 0; // the workspace's
            long long today = 0, average = 0; // words
        };
        std::function<void(writing_target)> on_target; // the user has changed it
        std::function<void()> on_timer; // start or stop it
    public:
        statistics_window(ng::i_widget& aParent, fizz const& aFizz);
        bool can_close() const override; // (it's only hidden)
        void show_contents(contents const& aContents, pomodoro const& aTimer);
        void edit_target();
    private:
        void target_changed();
        ng::font large_font() const; // of a count that has a target, and of the timer while it's running
        ng::font middle_font() const; // of the target, and of the words that go with those
    private:
        ng::sink iEvents;
        bool iFitted = false;
        bool iShowing = false; // so what changes isn't by the user
        ng::vertical_layout iLayout;
        ng::label iDocument;
        text_line iCounts;
        ng::horizontal_layout iTargetLayout;
        ng::label iTargetLabel;
        ng::uint32_spin_box iTarget;
        ng::radio_button iWords;
        ng::radio_button iCharacters;
        meter iTargetBar;
        ng::label iTimerTitle;
        ng::horizontal_layout iTimerLayout;
        text_line iTime;
        ng::push_button iStart;
        meter iTimerBar;
        ng::label iDone;
        ng::label iStatisticsTitle;
        ng::label iStatistics;
    };
}
