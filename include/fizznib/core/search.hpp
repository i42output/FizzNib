// FizzNib - full text search
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/workspace.hpp>

namespace fizznib
{
    // words are all required; "a phrase"; a | b: either; !word: not in the document; #tag: a tag of the document
    struct search_term
    {
        std::vector<std::string> alternatives; // lower case
        bool exclude = false;
    };
    std::vector<search_term> parse_query(std::string_view aQuery);

    // finding within a document
    struct find_options
    {
        bool matchCase = false;
        bool expression = false; // the text is a regular expression (^ and $ are a line's start and end)
        bool wholeWords = false;
        bool operator==(find_options const&) const = default;
    };
    // where aWhat is, in order and not overlapping; throws std::runtime_error if it's an expression that can't be understood
    std::vector<std::pair<std::size_t, std::size_t>> find_all(std::u32string_view aText, std::u32string_view aWhat, find_options const& aOptions);
    // what one of those is replaced with ($1 and so on: the expression's groups; $&: all of it; $$: a $)
    std::u32string replacement(std::u32string_view aFound, std::u32string_view aWhat, std::u32string_view aWith, find_options const& aOptions);

    struct search_hit
    {
        std::size_t line; // from 0
        std::size_t position; // code point offset in the document
        std::size_t length;
        std::string text; // the line
    };
    struct search_result
    {
        fs::path path;
        double weight;
        std::vector<search_hit> hits;
    };
    std::optional<search_result> search_document(document_info const& aDocument, std::string_view aContents, std::vector<search_term> const& aTerms);
    std::vector<search_result> search(workspace const& aWorkspace, std::string_view aQuery, fs::path const& aFolder = {}); // the best first; in aFolder only, if there is one
    // the contents with what the search found in them replaced (empty: nothing was)
    std::optional<std::string> replace_found(document_info const& aDocument, std::string_view aContents, std::vector<search_term> const& aTerms, std::string_view aWith);
}
