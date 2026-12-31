// FizzNib - finding and replacing in a document: above its text, when it's wanted
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/search.hpp>

#include <neogfx/neogfx.hpp>
#include <neogfx/gui/layout/horizontal_layout.hpp>
#include <neogfx/gui/layout/spacer.hpp>
#include <neogfx/gui/layout/vertical_layout.hpp>
#include <neogfx/gui/widget/check_box.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/gui/widget/timer.hpp>
#include <neogfx/gui/widget/widget.hpp>

#include <functional>
#include <string>

namespace fizznib
{
    namespace ng = neogfx;

    struct find_query
    {
        std::string what;
        std::string with;
        find_options options;
        bool operator==(find_query const&) const = default;
    };

    // what's typed in one can be undone, until something's replaced: then it's the document's changes that are undone
    class find_field : public ng::line_edit
    {
    public:
        using ng::line_edit::line_edit;
        ng::i_clipboard_sink* document = nullptr;
        bool can_undo() const override { return document != nullptr ? document->can_undo() : ng::line_edit::can_undo(); }
        bool can_redo() const override { return document != nullptr ? document->can_redo() : ng::line_edit::can_redo(); }
        void undo(ng::i_clipboard& aClipboard) override { if (document != nullptr) document->undo(aClipboard); else ng::line_edit::undo(aClipboard); }
        void redo(ng::i_clipboard& aClipboard) override { if (document != nullptr) document->redo(aClipboard); else ng::line_edit::redo(aClipboard); }
    };

    class find_bar : public ng::widget<>
    {
    public:
        enum class command { Next, Previous, All, Replace, ReplaceAll, Close };
        explicit find_bar(ng::i_layout& aLayout);
        ~find_bar();
        std::function<void(command)> on_command;
        find_query query() const;
        void set_query(find_query const& aQuery);
        void edit(); // the keyboard to what's to be found, all of it selected
        void replaced(ng::i_clipboard_sink& aDocument); // it's what undo is for now
        bool has_keyboard() const { return iFind.has_focus() || iReplace.has_focus(); }
    public:
        ng::size minimum_size(ng::optional_size const& aAvailableSpace = {}) const override; // (it fits a narrow pane rather than making it scroll)
    private:
        void fit(); // the options go on a row of their own if there isn't the width for them
    private:
        bool iNarrow = false;
        double iWidth = 0.0; // that it takes to have the options on the first row
        ng::vertical_layout iRows;
        ng::horizontal_layout iFirst;
        find_field iFind;
        ng::push_button iNext, iPrevious, iAll;
        ng::check_box iCase, iExpression, iWords;
        ng::horizontal_spacer iSpace1;
        ng::push_button iClose;
        ng::horizontal_layout iSecond;
        find_field iReplace;
        ng::push_button iReplaceOne, iReplaceAll;
        ng::horizontal_spacer iSpace2;
        ng::horizontal_layout iThird;
        ng::widget_timer iFitter;
        ng::sink iEvents;
    };
}
