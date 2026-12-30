// FizzNib - help with writing: problems in the Markdown, how hard sentences are to read, emoji, and pairs of brackets
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/edit.hpp>

#include <string>
#include <utility>
#include <vector>

namespace fizznib
{
    struct problem
    {
        std::size_t line; // from 0
        std::size_t first; // code point offsets in the document
        std::size_t last;
        std::string message;
    };
    // what's shown instead of its Markdown while the caret isn't there
    struct shown
    {
        enum class what { Hidden, Image, Math, DisplayMath };
        struct part { std::size_t first, last; what kind; std::string source; }; // source: LaTeX, or the image's address
        std::size_t first, last; // of the Markdown
        std::vector<part> parts; // of it that aren't shown as they are
    };
    std::vector<shown> previews(std::u32string_view aText, analysis const& aAnalysis); // in order, not overlapping

    std::vector<problem> lint(std::u32string_view aText, analysis const& aAnalysis); // in order; the front matter's YAML too

    enum class readability_formula { Fog, ColemanLiau, Automated, Flesch };
    struct sentence_score { std::size_t first; std::size_t last; int difficulty; }; // 0 (easy) to 10
    std::vector<sentence_score> readability(std::u32string_view aText, analysis const& aAnalysis, readability_formula aFormula);

    std::vector<std::pair<char const*, char32_t>> const& emoji(); // by name, without the colons

    // aTyped is about to be typed over the selection: the pair of brackets, quotes or marks to put around it or the caret, or to step over the
    // closing one that's there already; none: just type it
    std::optional<edit> close_bracket(std::u32string_view aText, analysis const& aAnalysis, selection aSelection, char32_t aTyped);
    // backspace between the two halves of an empty pair
    std::optional<edit> remove_pair(std::u32string_view aText, selection aSelection);

    // minutes since midnight; aStart may be after aEnd (overnight)
    bool in_schedule(int aNow, int aStart, int aEnd);
    std::optional<int> parse_time(std::string_view aText); // hh:mm
}
