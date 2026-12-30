// FizzNib - a tree of things to click
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <neogfx/neogfx.hpp>
#include <neogfx/gui/widget/item_model.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gui/widget/tree_view.hpp>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fizznib
{
    namespace ng = neogfx;

    struct list_entry
    {
        std::string text;
        std::function<void()> action; // none: a heading
        std::vector<list_entry> children;
        bool expanded = true;
        std::string file = {}; // that it can be dragged as
        std::string place = {}; // what on_menu is told
        std::optional<ng::color> color = {};
    };

    class list_panel : public ng::tree_view
    {
        using model_type = ng::basic_item_model<std::size_t, 0, ng::item_cell_data, ng::item_tree_container_traits<std::size_t, ng::item_cell_data, 0>>;
        struct presentation_type : ng::basic_item_presentation_model<model_type>
        {
            using base_type = ng::basic_item_presentation_model<model_type>;
            using base_type::base_type;
            // half an expander's width for each level (rather than all of it), after the room for the entry's own expander
            ng::dimension indent(ng::item_presentation_model_index const& aIndex, ng::i_units_context const& aUnitsContext) const override
            {
                auto const standard = base_type::indent(aIndex, aUnitsContext);
                return standard == 0.0 ? 0.0 : (standard + cell_tree_expander_size(aIndex, aUnitsContext)->cx) / 2.0;
            }
            ng::optional_color cell_color(ng::item_presentation_model_index const& aIndex, ng::color_role aColorRole) const override
            {
                if (aColorRole == ng::color_role::Text && colors != nullptr)
                    if (auto const i = item_model().item(to_item_model_index(aIndex)); i < colors->size() && (*colors)[i]) return *(*colors)[i];
                return base_type::cell_color(aIndex, aColorRole);
            }
            std::vector<std::optional<ng::color>> const* colors = nullptr;
        };
    public:
        std::function<void(std::string const& /* place */, ng::point const& /* in the panel */)> on_menu; // the right mouse button
    public:
        explicit list_panel(ng::i_layout& aLayout);
        ~list_panel();
        void set_entries(std::vector<list_entry> aEntries);
        std::string pressed_file() const; // that of the entry that the mouse button went down on
        void follow_selection(); // an entry's action is done when it becomes the current one, not only when it's clicked
    protected:
        void mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        void mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition) override;
        void mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier) override;
        bool key_pressed(ng::scan_code_e aScanCode, ng::key_code_e aKeyCode, ng::key_modifier aKeyModifier) override;
    private:
        void act(ng::item_presentation_model_index const& aIndex);
        bool replace_actions(std::vector<list_entry>& aEntries, std::size_t aDepth, std::size_t& aIndex);
        void add(list_entry& aEntry, ng::i_item_model::iterator const* aParent, std::size_t aDepth);
    private:
        ng::ref_ptr<model_type> iModel;
        ng::ref_ptr<presentation_type> iPresentation;
        std::vector<std::function<void()>> iActions;
        std::vector<std::string> iPlaces; // likewise
        std::vector<std::optional<ng::color>> iColors; // likewise
        std::vector<std::string> iFiles; // in the same order as the actions
        std::vector<std::pair<std::size_t, std::string>> iShown; // each entry's depth and text, in the same order as the actions
        std::vector<std::size_t> iExpanded; // the entries to show open, by their actions' indexes
        std::function<void()> iClicked;
        ng::optional_item_presentation_model_index iPressed;
        ng::sink iEvents;
        ng::widget_timer iTimer;
    };
}
