// FizzNib - the graph of the links between documents
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/graph.hpp>

#include <neogfx/neogfx.hpp>
#include <neogfx/gui/widget/widget.hpp>

#include <functional>
#include <optional>

namespace fizznib
{
    namespace ng = neogfx;

    class graph_view : public ng::widget<>
    {
    public:
        graph_view(ng::i_layout& aLayout, link_graph aGraph, std::optional<fs::path> aCurrent);
        std::function<void(fs::path const&)> on_open;
        void fit(); // all of it in sight
    public:
        void paint(ng::i_graphics_context& aGc) const override;
        void resized() override;
        bool mouse_wheel_scrolled(ng::mouse_wheel aWheel, ng::point const& aPosition, ng::delta aDelta, ng::key_modifier aKeyModifier) override;
        void mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        void mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition) override;
        void mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        void mouse_left() override;
    private:
        ng::point place(link_graph::node const& aNode) const;
        double radius(link_graph::node const& aNode) const;
        std::optional<std::size_t> node_at(ng::point const& aPosition) const;
    private:
        link_graph iGraph;
        std::optional<fs::path> iCurrent;
        double iScale = 60.0;
        ng::point iOrigin; // where 0,0 is
        std::optional<std::size_t> iHover, iPressed;
        std::optional<ng::point> iDragged; // from here
        bool iMoved = false;
        bool iFitted = true; // until it's moved or zoomed
    };
}
