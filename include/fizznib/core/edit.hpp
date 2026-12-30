// FizzNib - editing commands, as functions of a text and a selection
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/markdown.hpp>

#include <optional>

namespace fizznib
{
    struct selection { std::size_t first = 0; std::size_t last = 0; bool operator==(selection const&) const = default; };
    struct edit // replace [first, last) with text, then select
    {
        std::size_t first;
        std::size_t last;
        std::u32string text;
        selection select;
    };
    edit toggle_inline(std::u32string_view aText, selection aSelection, std::u32string_view aMark); // **, *, `, ~~, ==
    edit set_heading(std::u32string_view aText, selection aSelection, int aLevel); // 0: none
    edit toggle_line_prefix(std::u32string_view aText, selection aSelection, std::u32string_view aPrefix); // "- ", "> ", "- [ ] "
    edit insert_link(std::u32string_view aText, selection aSelection);
    edit insert_footnote(std::u32string_view aText, std::size_t aPosition);
    // Enter in a list or quote: the next item, or the end of the list if the item is empty; none: an ordinary new line
    std::optional<edit> continue_list(std::u32string_view aText, std::size_t aPosition);
    // the section (a heading and all below it) at aHeading goes before the heading aBefore (headings.size(): the end)
    std::u32string move_section(std::u32string_view aText, std::vector<heading> const& aHeadings, std::size_t aHeading, std::size_t aBefore);
}
