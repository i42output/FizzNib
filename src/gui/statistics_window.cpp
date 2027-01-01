// FizzNib - the writing target, the timer and the statistics, in a window that stays in front
// SPDX-License-Identifier: GPL-3.0-or-later
#include "i18n.hpp"
#include "statistics_window.hpp"

#include <neogfx/app/i_app.hpp>
#include <neogfx/gfx/graphics_context.hpp>
#include <neogfx/gui/widget/tool_title_bar.hpp>

#include <cmath>

namespace fizznib
{
    std::string timer_time(pomodoro const& aTimer)
    {
        auto const left = std::max<long long>(aTimer.left(pomodoro::clock::now()).count(), 0);
        return (left < 600 ? "0" : "") + std::to_string(left / 60) + (left % 60 < 10 ? ":0" : ":") + std::to_string(left % 60);
    }

    std::string timer_text(pomodoro const& aTimer) { return say(aTimer.current() == pomodoro::phase::Work ? "Work" : "Break") + " " + timer_time(aTimer); }

    double target_progress(writing_target const& aTarget, statistics const& aStatistics)
    {
        return std::min(100.0, 100.0 * static_cast<double>(aTarget.characters ? aStatistics.characters : aStatistics.words) / static_cast<double>(std::max<std::size_t>(aTarget.count, 1)));
    }

    ng::color target_color(double aProgress) { return aProgress < 100.0 ? ng::color{ 0xFF, 0x8A, 0x80 } : ng::color{ 0x8C, 0xE0, 0x8C }; }

    ng::dimension target_outline() { return std::max(std::round(static_cast<double>(1.0_dip)), 1.0); }

    void show_count(ng::label& aLabel, std::string const& aCount, std::optional<ng::color> const& aColor)
    {
        auto& text = aLabel.text_widget();
        if (text.has_text_format() != aColor.has_value() || (aColor && text.text_color() != *aColor))
        {
            // (how thick the outline is comes from the font)
            if (aColor) text.set_text_format(ng::text_format{ *aColor, ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black } });
            else text.set_text_format({});
            aLabel.update();
        }
        if (aLabel.text().to_std_string() != aCount) aLabel.set_text(ng::string{ aCount });
    }

    namespace
    {
        void change(ng::label& aLabel, std::string const& aText) { if (aLabel.text().to_std_string() != aText) aLabel.set_text(ng::string{ aText }); }
        void set_shown(ng::i_widget& aWidget, bool aShow) { if (aWidget.visible() != aShow) aWidget.show(aShow); }
    }

    meter::meter(ng::i_layout& aLayout, ng::size const& aSize) : ng::widget<>{ aLayout }
    {
        set_padding(ng::padding{});
        set_minimum_size(aSize);
        set_size_policy(ng::size_constraint::Minimum);
    }

    void meter::set_value(double aPercent)
    {
        if (iValue == aPercent) return;
        iValue = aPercent;
        update();
    }

    void meter::set_color(ng::color const& aColor)
    {
        if (iColor == aColor) return;
        iColor = aColor;
        update();
    }

    void meter::paint(ng::i_graphics_context& aGc) const
    {
        double const height = std::round(static_cast<double>(6.0_dip));
        auto const all = client_rect();
        ng::rect bar{ ng::point{ all.left(), std::floor(all.top() + (all.height() - height) / 2.0) }, ng::size{ all.width(), height } };
        if (iColor)
        {
            auto const outline = target_outline();
            aGc.fill_rounded_rect(ng::rect{ bar.top_left() - ng::point{ 0.0, outline }, ng::size{ bar.cx, height + outline * 2.0 } }, height / 2.0 + outline, ng::color::Black);
            bar.x += outline;
            bar.cx -= outline * 2.0;
            aGc.fill_rounded_rect(bar, height / 2.0, background_color());
        }
        aGc.fill_rounded_rect(bar, height / 2.0, ng::service<ng::i_app>().current_style().palette().color(ng::color_role::Text).with_alpha(0.2));
        bar.cx = std::max(bar.cx * iValue / 100.0, height); // (round, at least)
        if (iValue > 0.0) aGc.fill_rounded_rect(bar, height / 2.0, iColor ? *iColor : accent_color());
    }

    text_line::text_line(ng::i_layout& aLayout) : ng::text_edit{ aLayout, ng::text_edit_caps::SingleLine, ng::frame_style::NoFrame }
    {
        set_read_only();
        // (only to be looked at, but not dimmed)
        set_widget_flags(widget_flags() | ng::widget_flags::OpacityIgnoresEnabledState);
        disable();
        set_background_opacity(0.0);
        set_alignment(ng::alignment::Left | ng::alignment::Bottom);
        set_size_policy(ng::size_constraint::Minimum);
    }

    void text_line::show_parts(std::vector<part> const& aParts, ng::font const& aLargest)
    {
        if (iParts == aParts) return;
        iParts = aParts;
        auto const outline = target_outline();
        ng::graphics_context gc{ *this, ng::graphics_context::type::Unattached };
        double width = 0.0, below = 0.0;
        set_text(ng::string{});
        for (auto const& p : aParts)
        {
            auto const& f = p.font ? *p.font : font();
            ng::text_edit::character_style look;
            look.set_font(f);
            if (p.color) look.set_text_color(*p.color).set_text_effect(ng::text_effect{ ng::text_effect_type::Outline, ng::color::Black });
            ng::text_edit::format format;
            format.style = ng::text_edit::style{ look };
            append_text(ng::string{ p.text }, format);
            width += gc.text_extent(ng::string{ p.text }, f).cx;
            below = std::max(below, std::abs(f.descender()));
        }
        // (on the line that the largest font's text would be on)
        set_padding(ng::padding{ outline, outline, outline, outline + std::round(std::max(std::abs(aLargest.descender()) - below, 0.0)) });
        set_minimum_size(ng::size{ std::ceil(width) + outline * 2.0 + 2.0, std::ceil(aLargest.height()) + outline * 2.0 });
    }

    statistics_window::statistics_window(ng::i_widget& aParent, fizz const& aFizz) :
        ng::window{ aParent, tr("Statistics"), ng::window_style::TitleBar | ng::window_style::Close | ng::window_style::Tool | ng::window_style::AlwaysOnTop | ng::window_style::InitiallyHidden | ng::window_style::SizeToContents },
        iLayout{ client_layout() },
        iDocument{ iLayout },
        iCounts{ iLayout },
        iTargetLayout{ iLayout },
        iTargetLabel{ iTargetLayout, tr("Target (0: none)") },
        iTarget{ iTargetLayout },
        iWords{ iTargetLayout, tr("words") },
        iCharacters{ iTargetLayout, tr("characters") },
        iTargetBar{ iLayout, ng::size{ 240.0_dip, 8.0_dip } },
        iTimerTitle{ iLayout, tr("Timer") },
        iTimerLayout{ iLayout },
        iTime{ iTimerLayout },
        iStart{ iTimerLayout },
        iTimerBar{ iLayout, ng::size{ 240.0_dip, 8.0_dip } },
        iDone{ iLayout },
        iStatisticsTitle{ iLayout, tr("Statistics") },
        iStatistics{ iLayout }
    {
        client_layout().set_padding(ng::padding{});
        iLayout.set_padding(ng::padding{ 12.0_dip, 8.0_dip });
        iLayout.set_spacing(ng::size{ 8.0_dip, 6.0_dip });
        for (auto* l : { &iTargetLayout, &iTimerLayout })
        {
            l->set_padding(ng::padding{});
            l->set_spacing(ng::size{ 8.0_dip, 0.0 });
        }
        for (auto* l : { &iDocument, &iTimerTitle, &iStatisticsTitle }) l->text_widget().set_font(font().with_style(ng::font_style::Bold));
        for (auto* l : { &iCounts, &iTime }) l->set_size_policy(ng::size_constraint::Expanding, ng::size_constraint::Minimum);
        for (auto* l : { &iDocument, &iTimerTitle, &iDone, &iStatisticsTitle, &iStatistics })
        {
            l->set_size_policy(ng::size_constraint::Expanding, ng::size_constraint::Minimum);
            l->text_widget().set_alignment(ng::alignment::Left | ng::alignment::VCenter);
        }
        for (auto* b : { &iTargetBar, &iTimerBar }) b->set_size_policy(ng::size_constraint::Expanding, ng::size_constraint::Minimum);
        iTarget.set_maximum(9999999u);
        iTarget.set_step(100u);
        iTarget.set_value(1u, false); // (or it would show nothing, being 0 already)
        iTarget.set_value(0u, false);
        if (auto* const bar = dynamic_cast<ng::tool_title_bar*>(&title_bar()))
        {
            bar->pin_button().hide();
            bar->unpin_button().hide();
        }
        iEvents += client_widget().painting()([this, &aFizz](ng::i_graphics_context& aGc) { aFizz.paint(aGc, client_widget().client_rect()); });
        iEvents += iTarget.ValueChanged([this] { target_changed(); });
        iEvents += iWords.On([this] { target_changed(); });
        iEvents += iCharacters.On([this] { target_changed(); });
        iEvents += iStart.Clicked([this] { if (on_timer) on_timer(); });
    }

    ng::font statistics_window::large_font() const
    {
        return font().with_style(ng::font_style::Bold).with_size(font().size() * 2.0).with_outline({ target_outline() });
    }

    ng::font statistics_window::middle_font() const { return font().with_size(font().size() * 1.5).with_outline({ target_outline() }); }

    bool statistics_window::can_close() const
    {
        const_cast<statistics_window&>(*this).hide();
        return false;
    }

    void statistics_window::target_changed()
    {
        if (!iShowing && on_target) on_target({ iTarget.value(), iCharacters.is_on() });
    }

    void statistics_window::edit_target()
    {
        iTarget.text_box().set_focus();
        iTarget.text_box().select_all();
    }

    void statistics_window::show_contents(contents const& aContents, pomodoro const& aTimer)
    {
        iShowing = true;
        auto const number = [](auto aNumber) { return std::to_string(aNumber); };
        auto const& d = aContents.current;
        change(iDocument, d ? d->name : say("No document is open"));
        if (d)
        {
            std::optional<ng::color> color;
            if (d->target) color = target_color(target_progress(*d->target, d->counts));
            std::vector<text_line::part> parts;
            auto const add = [&](std::size_t aCount, bool aCharacters)
                {
                    auto const unit = " " + say(aCharacters ? "characters" : "words");
                    if (!d->target || d->target->characters != aCharacters) { parts.push_back({ number(aCount) + unit }); return; }
                    parts.push_back({ number(aCount), color, large_font() });
                    parts.push_back({ "/" + number(d->target->count) + unit, ng::color::White, middle_font() }); // (in light mode too)
                };
            add(d->counts.words, false);
            parts.push_back({ "      " });
            add(d->counts.characters, true);
            iCounts.show_parts(parts, large_font());
            auto const target = d->target.value_or(writing_target{ 0, iCharacters.is_on() });
            if (iTarget.value() != target.count) iTarget.set_value(static_cast<std::uint32_t>(target.count), false);
            if (auto& unit = target.characters ? iCharacters : iWords; !unit.is_on()) unit.set_on();
            if (d->target)
            {
                iTargetBar.set_value(target_progress(target, d->counts));
                iTargetBar.set_color(*color);
            }
        }
        for (auto* w : std::initializer_list<ng::i_widget*>{ &iCounts, &iTargetLabel, &iTarget, &iWords, &iCharacters }) set_shown(*w, d.has_value());
        set_shown(iTargetBar, d && d->target);
        bool const running = aTimer.current() != pomodoro::phase::Stopped;
        if (running) iTime.show_parts({ { timer_time(aTimer), ng::color::White, large_font() }, { " " + say(aTimer.current() == pomodoro::phase::Work ? "Work" : "Break"), ng::color::White, middle_font() } }, large_font());
        else iTime.show_parts({ { timer_time(aTimer) + "  " + say("Not running") } }, large_font());
        auto const button = say(running ? "Stop" : "Start");
        if (iStart.text().to_std_string() != button) iStart.set_text(ng::string{ button });
        iTimerBar.set_value(100.0 * aTimer.progress(pomodoro::clock::now()));
        change(iDone, say("Periods of work finished: {1}", { number(aTimer.done()) }));
        change(iStatistics, say("Words written today: {1}", { number(aContents.today) }) + "\n" + say("Words on an average day: {1}", { number(aContents.average) }) + "\n" +
            say("Documents: {1}", { number(aContents.documents) }) + "\n" + say("Words: {1}", { number(aContents.words) }) + "\n" +
            say("Characters: {1}", { number(aContents.characters) }) + "\n" + say("Tags: {1}", { number(aContents.tags) }));
        iShowing = false;
        // as big as what's in it (it doesn't become narrower whenever a number does)
        auto const least = minimum_size();
        ng::size const wanted{ std::max(std::ceil(least.cx), iFitted ? extents().cx : 0.0), std::ceil(least.cy) };
        if (!iFitted || std::abs(wanted.cx - extents().cx) >= 1.0 || std::abs(wanted.cy - extents().cy) >= 1.0)
        {
            // (its bottom stays where it is, which may be just above the status bar)
            double const taller = iFitted ? wanted.cy - extents().cy : 0.0;
            resize(wanted);
            if (taller != 0.0 && is_surface()) surface().move_surface(surface().surface_position() - ng::point{ 0.0, taller });
        }
        iFitted = true;
    }
}
