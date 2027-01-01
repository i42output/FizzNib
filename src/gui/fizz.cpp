// FizzNib - bubbles that rise while you're typing
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fizz.hpp"

#include <neogfx/app/i_app.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace fizznib
{
    namespace ng = neogfx;
    using namespace ng::unit_literals;

    namespace
    {
        // the same number, from 0 to 1, for the same bubble each time
        double chance(std::uint32_t aBubble, std::uint32_t aWhat)
        {
            auto n = aBubble * 2654435761u ^ (aWhat + 1u) * 2246822519u;
            n = (n ^ n >> 15) * 3266489917u;
            n = (n ^ n >> 13) * 668265263u;
            return static_cast<double>((n ^ n >> 16) & 0xFFFFFFu) / 0xFFFFFFp0;
        }
    }

    ng::color accent_color()
    {
        auto const& palette = ng::service<ng::i_app>().current_style().palette();
        return palette.color(palette.has_color(ng::color_role::PrimaryAccent) ? ng::color_role::PrimaryAccent : ng::color_role::Selection);
    }

    void fizz::step(bool aTyping, ng::color const& aColor)
    {
        iColor = aColor;
        auto const now = std::chrono::steady_clock::now();
        auto const passed = flat() ? 0.03 : std::chrono::duration<double>(now - iLast).count(); // (it's been still for as long as it's been flat)
        iLast = now;
        iPop = std::max(iPop - passed / 4.0, 0.0);
        iTime += std::min(passed, 0.1) * (1.0 + 2.0 * iPop); // (faster, too)
        iStrength = std::clamp(iStrength + (aTyping ? passed / 0.4 : -passed / 2.0), 0.0, 1.0);
    }

    void fizz::paint(ng::i_graphics_context& aGc, ng::rect const& aWhere) const
    {
        if (flat() || aWhere.empty()) return;
        double const unit = 1.0_dip;
        double const width = aWhere.width(), height = aWhere.height();
        // as many for its size in a caption bar as in a window, within reason
        auto const count = static_cast<std::uint32_t>(std::clamp(width * height / (unit * unit) / 700.0, 24.0, 90.0));
        auto const all = popping() ? count * 4 : count;
        for (std::uint32_t i = 0; i < all; ++i)
        {
            double const speed = (14.0 + 26.0 * chance(i, 0)) * unit; // a second
            double const way = height + 12.0 * unit; // (from below what's seen to its top)
            double const travelled = iTime * speed / way + chance(i, 1);
            auto const time = static_cast<std::uint32_t>(travelled); // each time it's somewhere else
            double const risen = travelled - time;
            double const radius = (1.0 + 3.0 * chance(i, 2) * chance(i, 3)) * unit * (0.7 + 0.3 * risen);
            double const sway = std::sin(iTime * (1.0 + 2.0 * chance(i, 4)) + chance(i, 5) * 2.0 * std::numbers::pi) * 2.0 * unit;
            ng::point const centre{ aWhere.left() + chance(i + time * 131u, 6) * width + sway, aWhere.bottom() + 6.0 * unit - risen * way };
            double const strength = iStrength * (i < count ? 1.0 : std::min(1.0, 2.0 * iPop)) * (0.35 + 0.4 * chance(i, 7)) * std::min(1.0, (1.0 - risen) / 0.2); // (fading at the top)
            aGc.draw_circle(centre, radius, ng::pen{ iColor.with_combined_alpha(strength), unit }, ng::brush{ iColor.with_combined_alpha(strength * 0.35) });
        }
    }
}
