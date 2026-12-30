// FizzNib - Markdown analysis (no neoGFX dependency)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace fizznib
{
    enum class span_kind
    {
        Heading1, Heading2, Heading3, Heading4, Heading5, Heading6,
        Strong, Emphasis, StrongEmphasis, Strikethrough, Highlight,
        Code, CodeBlock, Math, Quote, ListMarker, Rule, Table,
        Link, WikiLink, Tag, Citation, Footnote, Comment, FrontMatter, Markup
    };

    // offsets are in code points, as text_edit's positions are
    struct span
    {
        std::size_t first;
        std::size_t last;
        span_kind kind;
        bool operator==(span const&) const = default;
    };

    struct heading
    {
        int level;
        std::string text;
        std::size_t position; // code point offset of the line's start
    };

    struct reference
    {
        std::string target;
        std::size_t first;
        std::size_t last;
    };

    struct statistics
    {
        std::size_t words = 0;
        std::size_t characters = 0;
        std::size_t charactersWithoutSpaces = 0;
        std::size_t lines = 0;
    };

    struct analysis
    {
        std::string title; // from the front matter, else the first level 1 heading
        std::vector<span> spans; // in order of application: later spans go on top of earlier ones
        std::vector<heading> headings;
        std::vector<reference> wikiLinks;
        std::vector<reference> links;
        std::vector<std::string> tags; // lower case, unique, sorted; includes the front matter's keywords and tags
        std::vector<std::string> citations; // unique, in order of first use
        statistics stats;
    };

    std::u32string to_utf32(std::string_view aUtf8); // invalid sequences become U+FFFD
    std::string to_utf8(std::u32string_view aText);
    std::string to_lower(std::string_view aText); // ASCII and Latin-1/Greek/Cyrillic basics
    std::string trim(std::string_view aText);

    analysis analyse(std::u32string_view aText);
    inline analysis analyse(std::string_view aUtf8) { return analyse(std::u32string_view{ to_utf32(aUtf8) }); }
}
