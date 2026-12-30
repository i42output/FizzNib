// FizzNib - spelling, with Hunspell dictionaries (.aff and .dic), and autocompletion
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/references.hpp>

#include <unordered_map>
#include <unordered_set>

namespace fizznib
{
    class dictionary
    {
    public:
        void load(fs::path const& aAff, fs::path const& aDic); // UTF-8 or Latin-1; throws if they can't be read
        void parse(std::string_view aAff, std::string_view aDic);
        void add(std::string_view aWord); // the user's own
        bool empty() const { return iStems.empty() && iOwn.empty(); }
        bool correct(std::u32string_view aWord) const;
        std::vector<std::string> suggest(std::u32string_view aWord, std::size_t aCount = 6) const;
    private:
        struct affix { std::u32string strip, add; std::vector<std::pair<bool, std::u32string>> condition; bool cross; char32_t flag; };
        using flags = std::u32string;
        bool known(std::u32string const& aWord) const;
        static bool matches(affix const& aAffix, bool aSuffix, std::u32string_view aStem);
        flags parse_flags(std::string_view aText) const;
    private:
        enum class flag_type { Character, Long, Number } iFlagType = flag_type::Character;
        std::unordered_map<std::u32string, flags> iStems;
        std::unordered_set<std::u32string> iOwn;
        std::unordered_map<std::u32string, std::vector<affix>> iPrefixes, iSuffixes; // by what they add
        std::size_t iLongestPrefix = 0, iLongestSuffix = 0;
        std::vector<std::pair<std::u32string, std::u32string>> iReplacements;
        std::u32string iTry = U"esianrtolcdugmphbyfvkwzxjq'";
        char32_t iForbidden = 0, iNeedAffix = 0, iCompoundOnly = 0;
    };
    // the misspelt words of a text (not code, math, links, tags, citations or front matter)
    std::vector<std::pair<std::size_t, std::size_t>> misspelt(std::u32string_view aText, analysis const& aAnalysis, dictionary const& aDictionary);

    enum class completion_kind { File, Tag, Citation, Heading, CodeLanguage, Snippet, Emoji };
    struct completion { std::string label; std::u32string insert; completion_kind kind; };
    struct completions { std::size_t first; std::vector<completion> items; }; // the text from first to the caret is what is completed
    std::optional<completions> complete(std::u32string_view aText, std::size_t aPosition, workspace const& aWorkspace, bibliography const& aBibliography,
        std::vector<std::string> const& aSnippets, std::size_t aLimit = 12);
}
