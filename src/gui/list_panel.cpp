// FizzNib - a tree of things to click
// SPDX-License-Identifier: GPL-3.0-or-later
#include "list_panel.hpp"

#include <algorithm>
#include <utility>

namespace fizznib
{
    list_panel::list_panel(ng::i_layout& aLayout) :
        ng::tree_view{ aLayout, true, ng::frame_style::NoFrame },
        iModel{ ng::make_ref<model_type>() },
        iPresentation{ ng::make_ref<presentation_type>(*iModel) },
        // (a click's action may replace the entries, so it waits until the view has finished handling the click)
        iTimer{ *this, [this](ng::widget_timer& aTimer) { aTimer.again(); if (iClicked) std::exchange(iClicked, {})(); }, std::chrono::milliseconds{ 20 } }
    {
        set_size_policy(ng::size_constraint::Expanding);
        set_model(*iModel);
        iPresentation->colors = &iColors;
        set_presentation_model(*iPresentation);
    }

    list_panel::~list_panel()
    {
        iTimer.cancel();
    }

    void list_panel::follow_selection()
    {
        iEvents += selection_model().current_index_changed([this](ng::optional_item_presentation_model_index const& aCurrent, ng::optional_item_presentation_model_index const&)
            {
                if (!aCurrent) return;
                selection_model().select(*aCurrent, ng::item_selection_operation::ClearAndSelect); // (the arrow keys only move the current entry)
                act(*aCurrent);
            });
    }

    std::string list_panel::pressed_file() const
    {
        return iPressed ? iFiles.at(iModel->item(iPresentation->to_item_model_index(*iPressed))) : std::string{};
    }

    void list_panel::act(ng::item_presentation_model_index const& aIndex)
    {
        iClicked = iActions.at(iModel->item(iPresentation->to_item_model_index(aIndex)));
    }

    // (item_view's CellClick is only for clicks on the item that's current already)
    void list_panel::mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        iPressed.reset();
        if (aButton == ng::mouse_button::Left)
            if (auto const item = item_at(aPosition); item && !cell_rect(*item, ng::cell_part::TreeExpander).contains(aPosition)) iPressed = item;
        ng::tree_view::mouse_button_clicked(aButton, aPosition, aKeyModifier);
    }

    void list_panel::mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition)
    {
        ng::tree_view::mouse_button_released(aButton, aPosition);
        auto const pressed = std::exchange(iPressed, std::nullopt);
        if (aButton == ng::mouse_button::Left && pressed && item_at(aPosition) == pressed) act(*pressed);
        if (aButton == ng::mouse_button::Right && on_menu)
            if (auto const item = item_at(aPosition))
                if (auto const place = iPlaces.at(iModel->item(iPresentation->to_item_model_index(*item))); !place.empty()) on_menu(place, aPosition);
    }

    void list_panel::mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        // (the selection would follow the mouse, but a file is being dragged)
        if (pressed_file().empty()) ng::tree_view::mouse_moved(aPosition, aKeyModifier);
    }

    bool list_panel::key_pressed(ng::scan_code_e aScanCode, ng::key_code_e aKeyCode, ng::key_modifier aKeyModifier)
    {
        if ((aScanCode == ng::ScanCode_RETURN || aScanCode == ng::ScanCode_KEYPAD_ENTER) && selection_model().has_current_index())
        {
            act(selection_model().current_index());
            return true;
        }
        return ng::tree_view::key_pressed(aScanCode, aKeyCode, aKeyModifier);
    }

    bool list_panel::replace_actions(std::vector<list_entry>& aEntries, std::size_t aDepth, std::size_t& aIndex)
    {
        for (auto& e : aEntries)
        {
            if (aIndex == iShown.size() || iShown[aIndex].first != aDepth || iShown[aIndex].second != e.text) return false;
            iActions[aIndex] = e.action;
            iPlaces[aIndex] = e.place;
            if (iColors[aIndex] != e.color) { iColors[aIndex] = e.color; update(); }
            iFiles[aIndex++] = e.file;
            if (!replace_actions(e.children, aDepth + 1, aIndex)) return false;
        }
        return true;
    }

    void list_panel::add(list_entry& aEntry, ng::i_item_model::iterator const* aParent, std::size_t aDepth)
    {
        auto const id = iActions.size();
        iActions.push_back(std::move(aEntry.action));
        iPlaces.push_back(std::move(aEntry.place));
        iColors.push_back(aEntry.color);
        iFiles.push_back(std::move(aEntry.file));
        iShown.emplace_back(aDepth, aEntry.text);
        auto const item = aParent == nullptr ? iModel->insert_item(iModel->send(), id, ng::string{ aEntry.text }) : iModel->append_item(*aParent, id, ng::string{ aEntry.text });
        for (auto& child : aEntry.children) add(child, &item, aDepth + 1);
        if (aEntry.expanded && !aEntry.children.empty()) iExpanded.push_back(id);
    }

    void list_panel::set_entries(std::vector<list_entry> aEntries)
    {
        // (typing mostly moves what's listed rather than changing it, and a long list takes a while to fill)
        if (std::size_t count = 0; replace_actions(aEntries, 0, count) && count == iShown.size() && count != 0) return;
        iPressed.reset();
        iActions.clear();
        iPlaces.clear();
        iColors.clear();
        iFiles.clear();
        iShown.clear();
        iExpanded.clear();
        {
            // (measured and laid out once, when all of them have been added)
            ng::scoped_item_update update{ *iPresentation };
            iModel->clear();
            for (auto& e : aEntries) add(e, nullptr, 0);
            iPresentation->set_column_read_only(0);
            std::sort(iExpanded.begin(), iExpanded.end());
            for (std::uint32_t row = 0; row < iModel->rows(); ++row)
                if (std::binary_search(iExpanded.begin(), iExpanded.end(), iModel->item(ng::item_model_index{ row, 0 })))
                    if (auto const index = ng::item_model_index{ row, 0 }; iPresentation->has_item_model_index(index))
                        iPresentation->expand(iPresentation->from_item_model_index(index));
        }
        update();
    }
}
