// FizzNib - a PDF's pages
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdf_view.hpp"

#include <fizznib/core/search.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/hid/i_keyboard.hpp>

#include <algorithm>
#include <cmath>

namespace fizznib
{
    namespace
    {
        constexpr double Gap = 12.0; // between pages, and around them
        constexpr std::size_t MostPictures = 8;

        bool part_of_word(char32_t c) { return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == U'_' || c >= 0xC0; }
    }

    pdf_view::pdf_view(ng::i_layout& aLayout, fs::path const& aPath, std::string const& aPassword) :
        ng::framed_scrollable_widget(aLayout, ng::scrollbar_style::Normal, ng::frame_style::NoFrame),
        iPath{ aPath },
        iDocument{ std::make_shared<pdf_document>(aPath, aPassword) },
        iTexts(iDocument->pages().size()),
        iTimer{ *this, [this](ng::widget_timer& aTimer) { aTimer.again(); if (iScroll && !effectively_hidden() && !client_rect(false).empty()) vertical_scrollbar().set_position(*std::exchange(iScroll, std::nullopt) * vertical_scrollbar().maximum()); draw(); }, std::chrono::milliseconds{ 20 } }
    {
        double y = 0.0;
        for (auto const& p : iDocument->pages())
        {
            iTops.push_back(y);
            y += p.height;
            iWidest = std::max(iWidest, p.width);
        }
        iTops.push_back(y);
        set_padding(ng::padding{});
        set_size_policy(ng::size_constraint::Expanding);
        set_focus_policy(ng::focus_policy::ClickTabFocus);
        vertical_scrollbar().set_step(48.0_dip);
        horizontal_scrollbar().set_step(48.0_dip);
    }

    pdf_view::~pdf_view()
    {
        iTimer.cancel();
        if (auto& clipboard = ng::service<ng::i_clipboard>(); clipboard.sink_active() && &clipboard.active_sink() == this) clipboard.deactivate(*this);
    }

    void pdf_view::focus_gained(ng::focus_reason aFocusReason)
    {
        ng::framed_scrollable_widget::focus_gained(aFocusReason);
        ng::service<ng::i_clipboard>().activate(*this);
    }

    void pdf_view::focus_lost(ng::focus_reason aFocusReason)
    {
        if (auto& clipboard = ng::service<ng::i_clipboard>(); clipboard.sink_active() && &clipboard.active_sink() == this) clipboard.deactivate(*this);
        ng::framed_scrollable_widget::focus_lost(aFocusReason);
    }

    // --- where the pages are

    double pdf_view::scale() const
    {
        if (iZoom) return *iZoom * dpi_scale(96.0 / 72.0);
        // (there's always room for the scrollbar, or whether there is one could depend on whether there is one)
        auto const room = non_client_rect().width() - vertical_scrollbar().width() - 2.0 * dpi_scale(Gap);
        return std::clamp(room / iWidest, 0.05, 20.0);
    }

    double pdf_view::zoom() const { return scale() / dpi_scale(96.0 / 72.0); }

    double pdf_view::top(std::size_t aPage) const { return std::floor(dpi_scale(Gap) * static_cast<double>(aPage + 1) + iTops[aPage] * scale()); }
    double pdf_view::height() const { return std::ceil(dpi_scale(Gap) * static_cast<double>(iTops.size()) + iTops.back() * scale()); }
    double pdf_view::width() const { return std::ceil(iWidest * scale() + 2.0 * dpi_scale(Gap)); }

    ng::rect pdf_view::scroll_area() const
    {
        return ng::rect{ ng::point{}, ng::size{ iZoom ? width() : 1.0, height() } };
    }

    ng::rect pdf_view::page_rect(std::size_t aPage) const
    {
        auto const area = client_rect(false);
        auto const& p = iDocument->pages()[aPage];
        auto const w = std::round(p.width * scale()), h = std::round(p.height * scale());
        auto const x = std::floor((std::max(area.width(), iZoom ? width() : 0.0) - w) / 2.0) - (horizontal_scrollbar().visible() ? horizontal_scrollbar().position() : 0.0);
        return ng::rect{ ng::point{ area.left() + std::floor(x), area.top() + top(aPage) - std::floor(vertical_scrollbar().position()) }, ng::size{ w, h } };
    }

    std::pair<std::size_t, std::size_t> pdf_view::seen() const
    {
        auto const from = vertical_scrollbar().position(), to = from + client_rect(false).height();
        std::size_t first = 0, last = iDocument->pages().size();
        while (last > first) // the last that starts at or before the top
            if (auto const middle = (first + last + 1) / 2; middle < iDocument->pages().size() && top(middle) <= from) first = middle; else last = middle - 1;
        last = first;
        while (last < iDocument->pages().size() && top(last) < to) ++last;
        return { first, std::max(last, std::min(first + 1, iDocument->pages().size())) };
    }

    std::size_t pdf_view::page() const
    {
        auto const middle = client_rect(false).center().y;
        auto const [first, last] = seen();
        for (auto p = first; p < last; ++p) if (page_rect(p).bottom() >= middle) return p;
        return last == 0 ? 0 : last - 1;
    }

    void pdf_view::go_to(std::size_t aPage)
    {
        if (aPage < iDocument->pages().size()) vertical_scrollbar().set_position(top(aPage) - dpi_scale(Gap) / 2.0);
    }

    double pdf_view::scrolled() const { return iScroll ? *iScroll : std::round(vertical_scrollbar().position() / std::max(vertical_scrollbar().maximum(), 1.0) * 1e6) / 1e6; }

    void pdf_view::set_scrolled(double aPlace) { iScroll = aPlace; }

    void pdf_view::change_zoom(std::optional<double> aZoom)
    {
        // the same place stays in the middle
        auto const half = client_rect(false).height() / 2.0;
        auto const middle = (vertical_scrollbar().position() + half) / std::max(height(), 1.0);
        auto const across = (horizontal_scrollbar().position() + client_rect(false).width() / 2.0) / std::max(width(), 1.0);
        iZoom = aZoom;
        update_scrollbar_visibility();
        vertical_scrollbar().set_position(middle * height() - half);
        horizontal_scrollbar().set_position(across * width() - client_rect(false).width() / 2.0);
        update(true);
        if (on_changed) on_changed();
    }

    void pdf_view::zoom(int aBy)
    {
        if (aBy == 0) change_zoom({});
        else change_zoom(std::clamp(zoom() * (aBy > 0 ? 1.2 : 1.0 / 1.2), 0.1, 8.0));
    }

    void pdf_view::resized()
    {
        auto const place = iTops.back() > 0.0 ? vertical_scrollbar().position() / std::max(vertical_scrollbar().maximum(), 1.0) : 0.0;
        ng::framed_scrollable_widget::resized();
        update_scrollbar_visibility();
        if (!iZoom) vertical_scrollbar().set_position(place * vertical_scrollbar().maximum());
        update();
        if (on_changed) on_changed();
    }

    void pdf_view::scrollbar_updated(ng::i_scrollbar const& aScrollbar, ng::i_scrollbar::update_reason_e aReason)
    {
        ng::framed_scrollable_widget::scrollbar_updated(aScrollbar, aReason);
        update();
        if (on_changed) on_changed();
    }

    // --- drawing them: on another thread, one at a time, so that nothing else has to wait

    void pdf_view::draw()
    {
        if (effectively_hidden()) return;
        if (iDrawing.valid())
        {
            if (iDrawing.wait_for(std::chrono::seconds{ 0 }) != std::future_status::ready) return;
            try
            {
                auto const d = iDrawing.get();
                auto const w = static_cast<double>(d.width), h = static_cast<double>(d.height);
                ng::texture image{ ng::size{ w, h }, 1.0, ng::texture_sampling::Normal };
                image.set_pixels(ng::rect{ ng::point{}, ng::size{ w, h } }, d.pixels.data());
                std::erase_if(iPictures, [&](auto const& p) { return p->page == d.page; });
                iPictures.insert(iPictures.begin(), std::make_unique<picture>(d.page, d.width, image));
                if (iPictures.size() > MostPictures) iPictures.pop_back();
                update();
            }
            catch (std::exception const&) {}
        }
        // those that can be seen first, then the ones either side of them
        auto const [first, last] = seen();
        std::vector<std::size_t> wanted;
        for (auto p = first; p < last; ++p) wanted.push_back(p);
        if (last < iDocument->pages().size()) wanted.push_back(last);
        if (first > 0) wanted.push_back(first - 1);
        if (wanted.size() > MostPictures) wanted.resize(MostPictures);
        for (auto const p : wanted)
        {
            auto const size = page_rect(p).extents();
            // (no larger than a texture can be)
            auto const less = std::min(1.0, 8192.0 / std::max({ size.cx, size.cy, 1.0 }));
            auto const w = static_cast<std::size_t>(std::max(size.cx * less, 1.0)), h = static_cast<std::size_t>(std::max(size.cy * less, 1.0));
            if (std::any_of(iPictures.begin(), iPictures.end(), [&](auto const& x) { return x->page == p && x->width == w; })) continue;
            iDrawing = std::async(std::launch::async, [document = iDocument, p, w, h]
                {
                    drawn d{ p, w, h, document->render(p, w, h) };
                    // (a texture's rows are from the bottom up)
                    auto const row = [&](std::size_t y) { return d.pixels.begin() + static_cast<std::ptrdiff_t>(y * w * 4); };
                    for (std::size_t y = 0; y < h / 2; ++y) std::swap_ranges(row(y), row(y + 1), row(h - 1 - y));
                    return d;
                });
            return;
        }
    }

    void pdf_view::paint(ng::i_graphics_context& aGc) const
    {
        ng::framed_scrollable_widget::paint(aGc);
        auto const [first, last] = seen();
        for (auto p = first; p < last; ++p)
        {
            auto const page = page_rect(p);
            aGc.fill_rect(page, ng::color::White);
            if (auto const i = std::find_if(iPictures.begin(), iPictures.end(), [&](auto const& x) { return x->page == p; }); i != iPictures.end()) aGc.draw_texture(page, (**i).image);
            if (iSelected && p >= iSelected->first.page && p - iSelected->first.page < iBoxes.size())
                for (auto const& b : iBoxes[p - iSelected->first.page])
                    aGc.fill_rect(ng::rect{ ng::point{ page.x + b.left * scale(), page.y + b.top * scale() }, ng::point{ page.x + b.right * scale(), page.y + b.bottom * scale() } }, ng::color{ 60, 130, 246, 90 });
            aGc.draw_rect(page.inflated(ng::size{ 1.0, 1.0 }), ng::pen{ ng::color{ 128, 128, 128, 128 }, 1.0 });
        }
    }

    // --- its text

    std::u32string const& pdf_view::text(std::size_t aPage) const
    {
        if (!iTexts[aPage]) iTexts[aPage] = iDocument->text(aPage);
        return *iTexts[aPage];
    }

    std::optional<std::pair<std::size_t, ng::point>> pdf_view::page_at(ng::point const& aPosition) const
    {
        auto const [first, last] = seen();
        for (auto p = first; p < last; ++p)
            if (auto const page = page_rect(p); aPosition.y >= page.top() && aPosition.y < page.bottom()) return std::pair{ p, (aPosition - page.top_left()) / scale() };
        return {};
    }

    std::optional<pdf_view::place> pdf_view::character_at(ng::point const& aPosition) const
    {
        if (auto const at = page_at(aPosition))
            if (auto const c = iDocument->character_at(at->first, at->second.x, at->second.y)) return place{ at->first, *c };
        return {};
    }

    void pdf_view::select(std::optional<range> const& aRange)
    {
        iSelected = aRange;
        iBoxes.clear();
        if (iSelected)
            for (auto p = iSelected->first.page; p <= iSelected->last.page; ++p)
                iBoxes.push_back(iDocument->boxes(p, p == iSelected->first.page ? iSelected->first.character : 0, p == iSelected->last.page ? iSelected->last.character : text(p).size()));
        update();
    }

    void pdf_view::copy(ng::i_clipboard& aClipboard)
    {
        if (!can_copy()) return;
        std::u32string result;
        for (auto p = iSelected->first.page; p <= iSelected->last.page; ++p)
        {
            auto const& t = text(p);
            auto const from = p == iSelected->first.page ? std::min(iSelected->first.character, t.size()) : 0, to = p == iSelected->last.page ? std::min(iSelected->last.character, t.size()) : t.size();
            if (!result.empty()) result += U'\n';
            result.append(t, from, to - from);
        }
        // (there's a space where each line ends as well as its \n)
        for (auto at = result.find(U" \n"); at != std::u32string::npos; at = result.find(U" \n", at)) result.erase(at, 1);
        aClipboard.set_text(ng::string{ to_utf8(result) });
    }

    void pdf_view::select_all()
    {
        if (iDocument->pages().empty()) return;
        auto const last = iDocument->pages().size() - 1;
        select(range{ { 0, 0 }, { last, text(last).size() } });
    }

    bool pdf_view::find(std::string const& aWhat, bool aForward)
    {
        auto const what = to_utf32(aWhat);
        auto const count = iDocument->pages().size();
        if (what.empty() || count == 0) return false;
        // from what's selected, or the top of the page
        auto const from = iSelected ? (aForward ? iSelected->last : iSelected->first) : place{ page(), 0 };
        for (std::size_t i = 0; i <= count; ++i)
        {
            auto const p = (aForward ? from.page + i : from.page + count * 2 - i) % count;
            auto const found = find_all(text(p), what, {});
            std::optional<std::pair<std::size_t, std::size_t>> best;
            for (auto const& f : found)
                if (aForward) { if (!best && (i != 0 || f.first >= from.character)) best = f; }
                else if (i != 0 || f.second <= from.character) best = f;
            if (!best) continue;
            select(range{ { p, best->first }, { p, best->second } });
            // in sight, and not at the very edge
            if (!iBoxes.empty() && !iBoxes.front().empty())
            {
                auto const y = top(p) + iBoxes.front().front().top * scale();
                auto const area = client_rect(false).height();
                if (auto const now = vertical_scrollbar().position(); y < now + area * 0.1 || y > now + area * 0.8) vertical_scrollbar().set_position(y - area / 3.0);
            }
            return true;
        }
        return false;
    }

    // --- the mouse

    bool pdf_view::mouse_wheel_scrolled(ng::mouse_wheel aWheel, ng::point const& aPosition, ng::delta aDelta, ng::key_modifier aKeyModifier)
    {
        if (aWheel == ng::mouse_wheel::Vertical && (aKeyModifier & ng::key_modifier::CTRL) != ng::key_modifier::None && aDelta.dy != 0.0)
        {
            zoom(aDelta.dy > 0.0 ? 1 : -1);
            return true;
        }
        return ng::framed_scrollable_widget::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
    }

    void pdf_view::mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        ng::framed_scrollable_widget::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        if (aButton != ng::mouse_button::Left || !client_rect(false).contains(aPosition)) return;
        set_focus();
        iPressed = aPosition;
        iDragged = character_at(aPosition);
        select({});
    }

    void pdf_view::mouse_button_double_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        ng::framed_scrollable_widget::mouse_button_double_clicked(aButton, aPosition, aKeyModifier);
        auto const at = aButton == ng::mouse_button::Left ? character_at(aPosition) : std::nullopt;
        if (!at) return;
        auto const& t = text(at->page);
        auto first = std::min(at->character, t.size()), last = first;
        while (first > 0 && part_of_word(t[first - 1])) --first;
        while (last < t.size() && part_of_word(t[last])) ++last;
        if (first < last) select(range{ { at->page, first }, { at->page, last } });
        iPressed.reset();
        iDragged.reset();
    }

    void pdf_view::mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        ng::framed_scrollable_widget::mouse_moved(aPosition, aKeyModifier);
        if (!iPressed || !capturing()) return;
        // further on, when it's past the edge
        auto const area = client_rect(false);
        if (aPosition.y < area.top() || aPosition.y > area.bottom()) vertical_scrollbar().set_position(vertical_scrollbar().position() + (aPosition.y < area.top() ? -24.0_dip : 24.0_dip));
        auto const at = character_at(aPosition);
        if (!at) return;
        if (!iDragged) iDragged = at;
        if (at->page == iDragged->page && at->character == iDragged->character) return;
        auto const [first, last] = std::minmax(*at, *iDragged);
        select(range{ first, { last.page, last.character + 1 } });
    }

    void pdf_view::mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition)
    {
        ng::framed_scrollable_widget::mouse_button_released(aButton, aPosition);
        auto const pressed = std::exchange(iPressed, std::nullopt);
        iDragged.reset();
        if (aButton != ng::mouse_button::Left || !pressed || iSelected || (aPosition - *pressed).to_vec2().magnitude() > 4.0_dip) return;
        auto const at = page_at(aPosition);
        auto const link = at ? iDocument->link_at(at->first, at->second.x, at->second.y) : std::nullopt;
        if (!link) return;
        if (link->page) go_to(*link->page);
        else if (on_address) on_address(link->address);
    }

    // --- what's above it

    pdf_panel::pdf_panel(ng::i_layout& aLayout, fs::path const& aPath, std::string const& aPassword) :
        bar{ aLayout },
        view{ aLayout, aPath, aPassword },
        iRows{ bar },
        iRow{ iRows },
        iSmaller{ iRow, ng::string{ "\xE2\x88\x92" } },
        iLarger{ iRow, ng::string{ "+" } },
        iFit{ iRow, tr("Fit Width") },
        iPage{ iRow },
        iPages{ iRow },
        iSpace{ iRow },
        iFind{ iRow },
        iPrevious{ iRow, tr("Previous") },
        iNext{ iRow, tr("Next") },
        iSecond{ iRows },
        iSpace2{ iSecond },
        iFitter{ bar, [this](ng::widget_timer& aTimer) { aTimer.again(); fit(); }, std::chrono::milliseconds{ 50 } }
    {
        iPages.set_minimum_size(ng::size{ bar.dpi_scale(110.0), iPages.minimum_size().cy }); // (what it says changes)
        bar.set_size_policy(ng::size_policy{ ng::size_constraint::Expanding, ng::size_constraint::Minimum });
        bar.set_padding(ng::padding{});
        iRows.set_padding(ng::padding{ 8.0_dip, 6.0_dip });
        iRows.set_spacing(ng::size{ 4.0_dip, 4.0_dip });
        for (auto* row : { &iRow, &iSecond })
        {
            row->set_padding(ng::padding{});
            row->set_spacing(ng::size{ 6.0_dip, 4.0_dip });
            row->set_size_policy(ng::size_policy{ ng::size_constraint::Expanding, ng::size_constraint::Minimum });
        }
        for (auto* b : { &iSmaller, &iLarger, &iFit, &iPrevious, &iNext }) b->set_size_policy(ng::size_constraint::Minimum);
        for (auto const& [field, width] : { std::pair{ &iPage, 48.0 }, std::pair{ &iFind, 160.0 } })
        {
            ng::size const size{ bar.dpi_scale(width), field->minimum_size().cy };
            field->set_minimum_size(size);
            field->set_maximum_size(size);
            // (without this Enter is for the window's default button)
            field->set_focus_policy(field->focus_policy() | ng::focus_policy::ConsumeReturnKey);
            iEvents += field->CanAcceptText([](ng::i_string const&, bool& aCan) { aCan = true; });
        }
        iEvents += iPage.AcceptText([this](ng::i_string const& aText)
            {
                try { view.go_to(static_cast<std::size_t>(std::clamp<long>(std::stol(aText.to_std_string()), 1, static_cast<long>(view.content().pages().size())) - 1)); } catch (std::exception const&) {}
                show_place();
            });
        iEvents += iFind.AcceptText([this](ng::i_string const&) { find(true); });
        iEvents += iSmaller.Clicked([this] { view.zoom(-1); });
        iEvents += iLarger.Clicked([this] { view.zoom(1); });
        iEvents += iFit.Clicked([this] { view.zoom(0); });
        iEvents += iPrevious.Clicked([this] { find(false); });
        iEvents += iNext.Clicked([this] { find(true); });
        view.on_changed = [this] { show_place(); };
        show_place();
    }

    void pdf_panel::show_place()
    {
        auto const page = std::to_string(view.page() + 1);
        if (!iPage.has_focus() && iPage.text().to_std_string() != page) iPage.set_text(ng::string{ page });
        auto const rest = "/ " + std::to_string(view.content().pages().size()) + "    " + std::to_string(static_cast<int>(std::lround(view.zoom() * 100.0))) + "%";
        if (iPages.text().to_std_string() != rest) iPages.set_text(ng::string{ rest });
    }

    void pdf_panel::fit()
    {
        if (!bar.visible() || bar.extents().cx <= 0.0) return;
        if (!iNarrow) iWidth = iRow.minimum_size().cx + 16.0_dip;
        bool const narrow = bar.extents().cx < iWidth;
        if (narrow == iNarrow) return;
        iNarrow = narrow;
        auto& from = narrow ? iRow : iSecond;
        auto& to = narrow ? iSecond : iRow;
        ng::layout_item_index at = narrow ? 0u : 6u; // after the space
        for (auto* w : std::initializer_list<ng::i_widget*>{ &iFind, &iPrevious, &iNext })
        {
            from.remove(*w);
            to.add_at(at++, *w);
        }
        bar.update_layout();
    }

    void pdf_panel::edit_find()
    {
        iFind.set_focus();
        iFind.select_all();
    }

    void pdf_panel::find(bool aForward)
    {
        auto const what = trim(iFind.text().to_std_string());
        if (what.empty()) { edit_find(); return; }
        ng::scoped_mouse_cursor const waiting{ view.root(), ng::mouse_system_cursor::Wait };
        if (!view.find(what, aForward) && on_tell) on_tell(say("Not found: {1}", { what }));
    }
}
