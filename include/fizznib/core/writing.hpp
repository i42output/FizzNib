// FizzNib - text transforms, tables, snippets and autocorrection
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/edit.hpp>

#include <map>

namespace fizznib
{
    enum class transform
    {
        TitleCase, SentenceCase, JoinLines, SingleSpaces, StraightQuotes, CurlyQuotes, DoubleToSingleQuotes, SingleToDoubleQuotes,
        QuotesToItalics, ItalicsToQuotes, SpaceEmDashes, UnspaceEmDashes, RemoveInvisible
    };
    struct transform_name { transform which; char const* name; };
    std::vector<transform_name> const& transforms();
    std::u32string apply_transform(std::u32string_view aText, transform aTransform);

    enum class column_alignment { None, Left, Centre, Right };
    struct table
    {
        std::vector<std::vector<std::u32string>> rows; // the first is the header; all have as many cells as there are alignments
        std::vector<column_alignment> alignments;
        std::size_t first = 0; // where it is in the text
        std::size_t last = 0;
    };
    std::optional<table> table_at(std::u32string_view aText, std::size_t aPosition); // the pipe table there, if any
    std::pair<std::size_t, std::size_t> table_cell_at(std::u32string_view aText, table const& aTable, std::size_t aPosition); // row, column
    std::u32string format_table(table const& aTable); // columns lined up
    table make_table(std::size_t aRows, std::size_t aColumns);
    void insert_row(table& aTable, std::size_t aBefore); // (never above the header)
    void remove_row(table& aTable, std::size_t aRow);
    void insert_column(table& aTable, std::size_t aBefore);
    void remove_column(table& aTable, std::size_t aColumn);

    // $1, ${1:default}: where the caret goes next; $0: where it ends up; $NAME, ${NAME}: a variable (unknown ones are left as they are)
    struct snippet_stop { int order; selection where; };
    struct expanded_snippet { std::u32string text; std::vector<snippet_stop> stops; }; // the stops in the order they are visited
    expanded_snippet expand_snippet(std::u32string_view aSnippet, std::map<std::u32string, std::u32string> const& aVariables);

    struct autocorrect_options
    {
        std::map<std::u32string, std::u32string> replacements{ { U"-->", U"\u2192" }, { U"<--", U"\u2190" }, { U"...", U"\u2026" }, { U"--", U"\u2013" }, { U"---", U"\u2014" } };
        bool wholeWords = false;
        std::u32string quotes = U"\u201C\u201D\u2018\u2019"; // opening and closing, double then single; empty: left straight
    };
    // aTyped is about to be inserted at aPosition: what to do instead, if anything (nothing in code, math or front matter)
    std::optional<edit> autocorrect(std::u32string_view aText, analysis const& aAnalysis, std::size_t aPosition, char32_t aTyped, autocorrect_options const& aOptions);
}
