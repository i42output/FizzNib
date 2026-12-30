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
        ng::line_edit iFind;
        ng::push_button iNext, iPrevious, iAll;
        ng::check_box iCase, iExpression, iWords;
        ng::horizontal_spacer iSpace1;
        ng::push_button iClose;
        ng::horizontal_layout iSecond;
        ng::line_edit iReplace;
        ng::push_button iReplaceOne, iReplaceAll;
        ng::horizontal_spacer iSpace2;
        ng::horizontal_layout iThird;
        ng::widget_timer iFitter;
        ng::sink iEvents;
    };
}
