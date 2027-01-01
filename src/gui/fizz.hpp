// FizzNib - bubbles that rise while you're typing
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <neogfx/neogfx.hpp>
#include <neogfx/gfx/i_graphics_context.hpp>

#include <chrono>

namespace fizznib
{
    neogfx::color accent_color(); // the style's, or what's selected's if it hasn't got one

    class fizz
    {
    public:
        void step(bool aTyping, neogfx::color const& aColor); // more of it while there's typing, and less and less once there isn't
        void pop() { iPop = 1.0; } // for a few seconds, a lot of it
        bool popping() const { return iPop > 0.0; }
        bool flat() const { return iStrength == 0.0; }
        void paint(neogfx::i_graphics_context& aGc, neogfx::rect const& aWhere) const;
    private:
        std::chrono::steady_clock::time_point iLast{};
        double iTime = 0.0; // seconds
        double iStrength = 0.0; // 0 to 1
        double iPop = 0.0; // likewise
        neogfx::color iColor;
    };
}
