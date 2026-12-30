// FizzNib - the graph of the links between documents
// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph_view.hpp"

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_palette.hpp>
#include <neogfx/gfx/graphics_context.hpp>

#include <algorithm>
#include <cmath>

namespace fizznib
{
    using namespace ng::unit_literals;

    graph_view::graph_view(ng::i_layout& aLayout, link_graph aGraph, std::optional<fs::path> aCurrent) :
        ng::widget<>{ aLayout }, iGraph{ std::move(aGraph) }, iCurrent{ std::move(aCurrent) }
    {
        set_size_policy(ng::size_constraint::Expanding);
    }

    void graph_view::fit()
    {
        iFitted = true;
        if (iGraph.nodes.empty()) return;
        auto const [left, right] = std::minmax_element(iGraph.nodes.begin(), iGraph.nodes.end(), [](auto const& a, auto const& b) { return a.x < b.x; });
        auto const [top, bottom] = std::minmax_element(iGraph.nodes.begin(), iGraph.nodes.end(), [](auto const& a, auto const& b) { return a.y < b.y; });
        auto const area = client_rect().extents();
        iScale = std::clamp(std::min(area.cx / (right->x - left->x + 2.0), area.cy / (bottom->y - top->y + 2.0)), 4.0, static_cast<double>(120.0_dip));
        iOrigin = ng::point{ area.cx / 2.0 - (left->x + right->x) / 2.0 * iScale, area.cy / 2.0 - (top->y + bottom->y) / 2.0 * iScale };
        update();
    }

    void graph_view::resized()
    {
        ng::widget<>::resized();
        if (iFitted) fit();
    }

    ng::point graph_view::place(link_graph::node const& n) const { return { iOrigin.x + n.x * iScale, iOrigin.y + n.y * iScale }; }

    double graph_view::radius(link_graph::node const& n) const 
    {
        double const least = 3.0_dip;
        return std::min(least + std::sqrt(static_cast<double>(n.links)) * least / 2.0, std::max(iScale / 3.0, least));
    }

    std::optional<std::size_t> graph_view::node_at(ng::point const& aPosition) const
    {
        for (std::size_t i = iGraph.nodes.size(); i-- > 0;)
            if (auto const p = place(iGraph.nodes[i]); std::hypot(p.x - aPosition.x, p.y - aPosition.y) <= radius(iGraph.nodes[i]) + 2.0_dip) return i;
        return {};
    }

    void graph_view::paint(ng::i_graphics_context& aGc) const
    {
        auto const& palette = ng::service<ng::i_app>().current_style().palette();
        auto const text = palette.color(ng::color_role::Text), accent = palette.color(ng::color_role::Selection);
        auto const area = client_rect();
        aGc.fill_rect(area, palette.color(ng::color_role::Base));
        auto const beside = [&](std::size_t i) { return iHover && (i == *iHover || std::any_of(iGraph.edges.begin(), iGraph.edges.end(), [&](auto const& e) { return (e.first == i && e.second == *iHover) || (e.second == i && e.first == *iHover); })); };
        for (auto const& [a, b] : iGraph.edges)
        {
            bool const lit = iHover && (a == *iHover || b == *iHover);
            aGc.draw_line(place(iGraph.nodes[a]), place(iGraph.nodes[b]), ng::pen{ text.with_alpha(lit ? 0.9 : iHover ? 0.12 : 0.3), 1.0_dip });
        }
        for (std::size_t i = 0; i < iGraph.nodes.size(); ++i)
        {
            auto const& n = iGraph.nodes[i];
            auto const p = place(n);
            bool const current = iCurrent && *iCurrent == n.path, lit = !iHover || beside(i);
            auto const color = current ? ng::color{ 242, 160, 60 } : n.links == 0 ? text.with_alpha(0.5) : accent;
            aGc.fill_circle(p, radius(n), color.with_combined_alpha(lit ? 1.0 : 0.3));
            // (names only where there's room for them, and always for what's under the mouse)
            if ((iScale > 45.0_dip && lit) || beside(i) || current)
            {
                ng::string const name{ n.name.size() > 60 ? to_utf8(to_utf32(n.name).substr(0, 40)) + "\xE2\x80\xA6" : n.name };
                auto const extents = aGc.text_extent(name, font());
                ng::point const at{ std::floor(p.x - extents.cx / 2.0), std::floor(p.y + radius(n) + 2.0_dip) };
                if (area.contains(at) || area.contains(at + ng::point{ extents.cx, 0.0 })) aGc.draw_text(at, name, font(), text.with_alpha(lit ? 1.0 : 0.4));
            }
        }
    }

    bool graph_view::mouse_wheel_scrolled(ng::mouse_wheel aWheel, ng::point const& aPosition, ng::delta aDelta, ng::key_modifier)
    {
        if (aWheel != ng::mouse_wheel::Vertical || aDelta.dy == 0.0) return false;
        // (what's under the mouse stays there)
        auto const scale = std::clamp(iScale * std::pow(1.15, aDelta.dy > 0.0 ? 1.0 : -1.0), 2.0, static_cast<double>(400.0_dip));
        iOrigin = ng::point{ aPosition.x - (aPosition.x - iOrigin.x) * scale / iScale, aPosition.y - (aPosition.y - iOrigin.y) * scale / iScale };
        iScale = scale;
        iFitted = false;
        update();
        return true;
    }

    void graph_view::mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        ng::widget<>::mouse_button_clicked(aButton, aPosition, aKeyModifier);
        if (aButton != ng::mouse_button::Left) return;
        iPressed = node_at(aPosition);
        iDragged = aPosition;
        iMoved = false;
    }

    void graph_view::mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition)
    {
        ng::widget<>::mouse_button_released(aButton, aPosition);
        if (aButton != ng::mouse_button::Left) return;
        iDragged.reset();
        auto const pressed = std::exchange(iPressed, std::nullopt);
        if (!iMoved && pressed && node_at(aPosition) == pressed && on_open) on_open(iGraph.nodes[*pressed].path);
    }

    void graph_view::mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        ng::widget<>::mouse_moved(aPosition, aKeyModifier);
        if (iDragged)
        {
            if (!iMoved && std::hypot(aPosition.x - iDragged->x, aPosition.y - iDragged->y) < 4.0_dip) return;
            iMoved = true;
            iFitted = false;
            if (iPressed)
            {
                iGraph.nodes[*iPressed].x = (aPosition.x - iOrigin.x) / iScale;
                iGraph.nodes[*iPressed].y = (aPosition.y - iOrigin.y) / iScale;
            }
            else
            {
                iOrigin.x += aPosition.x - iDragged->x;
                iOrigin.y += aPosition.y - iDragged->y;
                iDragged = aPosition;
            }
            update();
            return;
        }
        if (auto const now = node_at(aPosition); now != iHover) { iHover = now; update(); }
    }

    void graph_view::mouse_left()
    {
        ng::widget<>::mouse_left();
        if (!iDragged && std::exchange(iHover, std::nullopt)) update();
    }
}
