// FizzNib - finding and replacing in a document
// SPDX-License-Identifier: GPL-3.0-or-later
#include "find_bar.hpp"
#include "i18n.hpp"

#include <neogfx/gfx/graphics_context.hpp>

namespace fizznib
{
    using namespace ng::unit_literals;

    find_bar::find_bar(ng::i_layout& aLayout) :
        ng::widget<>{ aLayout },
        iRows{ *this },
        iFirst{ iRows },
        iFind{ iFirst },
        iNext{ iFirst, tr("Next") },
        iPrevious{ iFirst, tr("Previous") },
        iAll{ iFirst, tr("All") },
        iCase{ iFirst, tr("Match case") },
        iExpression{ iFirst, tr("Regexp") },
        iWords{ iFirst, tr("By word") },
        iSpace1{ iFirst },
        iClose{ iFirst, ng::string{ "\xC3\x97" }, ng::push_button_style::Toolbar },
        iSecond{ iRows },
        iReplace{ iSecond },
        iReplaceOne{ iSecond, tr("Replace") },
        iReplaceAll{ iSecond, tr("Replace All") },
        iSpace2{ iSecond },
        iThird{ iRows },
        // (not while it's being laid out)
        iFitter{ *this, [this](ng::widget_timer& aTimer) { aTimer.again(); fit(); }, std::chrono::milliseconds{ 50 } }
    {
        set_size_policy(ng::size_policy{ ng::size_constraint::Expanding, ng::size_constraint::Minimum });
        set_padding(ng::padding{});
        iRows.set_padding(ng::padding{ 8.0_dip, 6.0_dip });
        iRows.set_spacing(ng::size{ 4.0_dip, 4.0_dip });
        for (auto* row : { &iFirst, &iSecond, &iThird })
        {
            row->set_padding(ng::padding{});
            row->set_spacing(ng::size{ 6.0_dip, 4.0_dip });
            row->set_size_policy(ng::size_policy{ ng::size_constraint::Expanding, ng::size_constraint::Minimum });
        }
        for (auto* button : { &iNext, &iPrevious, &iAll, &iClose, &iReplaceOne, &iReplaceAll }) button->set_size_policy(ng::size_constraint::Minimum);
        for (auto* box : { &iCase, &iExpression, &iWords }) box->set_size_policy(ng::size_constraint::Minimum);
        auto const does = [this](ng::push_button& aButton, command aCommand) { aButton.Clicked([this, aCommand] { if (on_command) on_command(aCommand); }); };
        does(iNext, command::Next);
        does(iPrevious, command::Previous);
        does(iAll, command::All);
        does(iClose, command::Close);
        does(iReplaceOne, command::Replace);
        does(iReplaceAll, command::ReplaceAll);
        for (auto const& [field, what, enter] : { std::tuple{ &iFind, "Find", command::Next }, std::tuple{ &iReplace, "Replace", command::Replace } })
        {
            field->set_size_policy(ng::size_policy{ ng::size_constraint::Expanding, ng::size_constraint::Minimum });
            field->set_minimum_size(ng::size{ 60.0_dip, field->minimum_size().cy });
            field->set_maximum_size(ng::size{ 210.0_dip, field->minimum_size().cy });
            // (without this Enter is for the window's default button, and never gets to a single line's text)
            field->set_focus_policy(field->focus_policy() | ng::focus_policy::ConsumeReturnKey);
            iEvents += field->CanAcceptText([](ng::i_string const&, bool& aCan) { aCan = true; });
            iEvents += field->AcceptText([this, enter](ng::i_string const&) { if (on_command) on_command(enter); });
            iEvents += field->TextChanged([this] { iFind.document = iReplace.document = nullptr; });
            // what it's for, while there's nothing in it
            iEvents += field->Painted([field, what](ng::i_graphics_context& aGc)
                {
                    if (!field->text().empty()) return;
                    auto const area = field->client_rect(false);
                    aGc.draw_text(ng::point{ area.x + 2.0_dip, std::floor(area.y + (area.cy - field->font().height()) / 2.0) }, tr(what), field->font(), field->default_text_color().with_alpha(0.4));
                });
        }
    }

    find_bar::~find_bar() { iFitter.cancel(); }

    ng::size find_bar::minimum_size(ng::optional_size const& aAvailableSpace) const
    {
        auto result = ng::widget<>::minimum_size(aAvailableSpace);
        result.cx = std::min(result.cx, static_cast<double>(60.0_dip));
        return result;
    }

    void find_bar::fit()
    {
        if (!visible() || extents().cx <= 0.0) return;
        if (!iNarrow) iWidth = iFirst.minimum_size().cx + 16.0_dip + 60.0_dip;
        bool const narrow = extents().cx < iWidth;
        if (narrow == iNarrow) return;
        iNarrow = narrow;
        auto& from = narrow ? iFirst : iThird;
        auto& to = narrow ? iThird : iFirst;
        ng::layout_item_index at = narrow ? 0u : 4u; // after the buttons
        for (auto* box : { &iCase, &iExpression, &iWords })
        {
            from.remove(*box);
            to.add_at(at++, *box);
        }
        update_layout();
    }

    void find_bar::replaced(ng::i_clipboard_sink& aDocument)
    {
        iFind.document = iReplace.document = &aDocument;
        if (!has_keyboard()) iReplace.set_focus(); // (a button that was clicked has it, and can't undo anything)
    }

    find_query find_bar::query() const
    {
        return { iFind.text().to_std_string(), iReplace.text().to_std_string(), { iCase.is_checked(), iExpression.is_checked(), iWords.is_checked() } };
    }

    void find_bar::set_query(find_query const& q)
    {
        if (iFind.text().to_std_string() != q.what) iFind.set_text(q.what);
        if (iReplace.text().to_std_string() != q.with) iReplace.set_text(q.with);
        iCase.set_checked(q.options.matchCase);
        iExpression.set_checked(q.options.expression);
        iWords.set_checked(q.options.wholeWords);
    }

    void find_bar::edit()
    {
        iFind.set_focus();
        iFind.select_all();
    }
}
