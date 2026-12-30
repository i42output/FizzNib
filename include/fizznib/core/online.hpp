// FizzNib - what's asked of the web: whether there's a new version, and LanguageTool's opinion of the grammar
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/markdown.hpp>

#include <optional>
#include <string>
#include <vector>

namespace fizznib
{
    // by curl, which Windows, macOS and most of Linux have; these wait for the answer, and throw std::runtime_error if there isn't one
    std::string web_get(std::string const& aAddress);
    std::string web_post(std::string const& aAddress, std::vector<std::pair<std::string, std::string>> const& aFields);

    struct release { std::string version; std::string address; std::string notes; };
    std::optional<release> parse_release(std::string_view aJson); // GitHub's answer; none: nothing has been released
    bool newer_version(std::string_view aVersion, std::string_view aThan); // 1.10 is newer than v1.9
    std::optional<release> latest_release(std::string const& aRepository); // owner/name

    struct grammar_problem
    {
        std::size_t first; // code point offsets
        std::size_t last;
        std::string message;
        std::vector<std::string> suggestions;
    };
    // the text as LanguageTool wants it, with what isn't prose marked so that it's left alone
    std::string annotate(std::u32string_view aText, analysis const& aAnalysis);
    std::vector<grammar_problem> parse_grammar(std::string_view aJson, std::u32string_view aText); // its answer
    std::vector<grammar_problem> check_grammar(std::string const& aServer, std::string const& aLanguage, std::u32string const& aText, analysis const& aAnalysis);
}
