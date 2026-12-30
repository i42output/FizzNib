// FizzNib - full text search
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/search.hpp>

#include <algorithm>
#include <regex>
#include <stdexcept>

namespace fizznib
{
    std::vector<search_term> parse_query(std::string_view aQuery)
    {
        std::vector<search_term> result;
        bool either = false;
        auto const query = to_lower(aQuery);
        for (std::size_t p = 0; p < query.size();)
        {
            auto const c = query[p];
            if (c == ' ' || c == '\t') { ++p; continue; }
            if (c == '|') { either = !result.empty(); ++p; continue; }
            bool const exclude = c == '!' && p + 1 < query.size() && query[p + 1] != ' ';
            if (exclude) ++p;
            std::string word;
            if (query[p] == '"')
            {
                auto const e = std::min(query.find('"', p + 1), query.size());
                word = query.substr(p + 1, e - p - 1);
                p = std::min(e + 1, query.size());
            }
            else
            {
                auto const e = std::min(query.find_first_of(" \t|", p), query.size());
                word = query.substr(p, e - p);
                p = e;
            }
            if (word.empty()) continue;
            if (either && result.back().exclude == exclude) result.back().alternatives.push_back(word);
            else result.push_back({ { word }, exclude });
            either = false;
        }
        return result;
    }

    std::optional<search_result> search_document(document_info const& aDocument, std::string_view aContents, std::vector<search_term> const& aTerms)
    {
        search_result result{ aDocument.path, 0.0, {} };
        // (to_lower maps code points one to one, so offsets in the lower case text are the document's)
        // line endings are one character each, as they are in the editor
        std::string contents;
        contents.reserve(aContents.size());
        for (std::size_t i = 0; i < aContents.size(); ++i)
            if (aContents[i] != '\r') contents += aContents[i];
            else if (i + 1 == aContents.size() || aContents[i + 1] != '\n') contents += '\n';
        auto const text = to_utf32(contents);
        auto const lower = to_utf32(to_lower(contents));
        auto const name = to_lower(aDocument.name()), title = to_lower(aDocument.content.title);
        bool wanted = false;
        for (auto const& term : aTerms)
        {
            bool matched = false;
            for (auto const& a : term.alternatives)
            {
                bool const named = name.find(a) != std::string::npos || title.find(a) != std::string::npos;
                bool const tagged = a.size() > 1 && a[0] == '#' && std::binary_search(aDocument.content.tags.begin(), aDocument.content.tags.end(), a.substr(1));
                matched = matched || named || tagged;
                if (!term.exclude) result.weight += (named ? 10.0 : 0.0) + (tagged ? 5.0 : 0.0);
                auto const needle = to_utf32(a);
                for (auto p = lower.find(needle); p != std::u32string::npos; p = lower.find(needle, p + needle.size()))
                {
                    matched = true;
                    if (term.exclude) break;
                    result.weight += 1.0;
                    auto const before = p == 0 ? std::u32string::npos : text.rfind(U'\n', p - 1);
                    auto const start = before == std::u32string::npos ? 0 : before + 1;
                    auto const end = std::min(text.find(U'\n', p), text.size());
                    result.hits.push_back({ 0, p, needle.size(), trim(to_utf8(std::u32string_view{ text }.substr(start, end - start))) });
                }
            }
            if (matched == term.exclude) return {};
            wanted = wanted || !term.exclude;
        }
        if (!wanted) return {};
        std::sort(result.hits.begin(), result.hits.end(), [](auto const& a, auto const& b) { return a.position < b.position; });
        std::size_t line = 0, at = 0;
        for (auto& h : result.hits)
        {
            line += static_cast<std::size_t>(std::count(text.begin() + static_cast<std::ptrdiff_t>(at), text.begin() + static_cast<std::ptrdiff_t>(h.position), U'\n'));
            at = h.position;
            h.line = line;
        }
        return result;
    }

    std::vector<search_result> search(workspace const& aWorkspace, std::string_view aQuery, fs::path const& aFolder)
    {
        std::vector<search_result> results;
        auto const terms = parse_query(aQuery);
        if (terms.empty()) return results;
        for (auto const& [path, d] : aWorkspace.documents())
        {
            if (!aFolder.empty())
                if (auto const r = path.lexically_relative(aFolder); r.empty() || *r.begin() == "..") continue;
            if (auto const contents = read_file(path))
                if (auto r = search_document(d, *contents, terms)) results.push_back(std::move(*r));
        }
        std::stable_sort(results.begin(), results.end(), [](auto const& a, auto const& b) { return a.weight > b.weight; });
        return results;
    }

    std::optional<std::string> replace_found(document_info const& aDocument, std::string_view aContents, std::vector<search_term> const& aTerms, std::string_view aWith)
    {
        auto const found = search_document(aDocument, aContents, aTerms);
        if (!found || found->hits.empty()) return {};
        // (the hits' positions count each line ending as one character)
        auto const text = to_utf32(aContents);
        auto const with = to_utf32(aWith);
        std::u32string result;
        std::size_t at = 0, position = 0, until = 0;
        auto const skip = [&](std::size_t aTo, bool aKeep)
        {
            for (; at < text.size() && position < aTo; ++position)
            {
                bool const two = text[at] == U'\r' && at + 1 < text.size() && text[at + 1] == U'\n';
                if (aKeep) result.append(text, at, two ? 2 : 1);
                at += two ? 2 : 1;
            }
        };
        for (auto const& h : found->hits)
        {
            if (h.position < until) continue; // (it overlaps the one before)
            skip(h.position, true);
            skip(until = h.position + h.length, false);
            result += with;
        }
        return to_utf8(result.append(text, at));
    }

    namespace
    {
        bool word_character(char32_t c) { return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == U'_' || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00) && !(c >= 0x3000 && c < 0x3040)); }

        std::regex make_expression(std::u32string_view aWhat, bool aMatchCase)
        {
            auto flags = std::regex::ECMAScript;
            if (!aMatchCase) flags |= std::regex::icase;
            try { return std::regex{ to_utf8(aWhat), flags }; }
            catch (std::regex_error const&) { throw std::runtime_error{ "That isn't a regular expression" }; }
        }
    }

    std::vector<std::pair<std::size_t, std::size_t>> find_all(std::u32string_view t, std::u32string_view aWhat, find_options const& aOptions)
    {
        std::vector<std::pair<std::size_t, std::size_t>> result;
        if (aWhat.empty()) return result;
        auto const add = [&](std::size_t f, std::size_t l)
        {
            if (aOptions.wholeWords && ((f > 0 && word_character(t[f - 1]) && word_character(t[f])) || (l < t.size() && word_character(t[l]) && word_character(t[l - 1])))) return false;
            result.emplace_back(f, l);
            return true;
        };
        if (!aOptions.expression)
        {
            // (to_lower maps code points one to one)
            auto const text = aOptions.matchCase ? std::u32string{ t } : to_utf32(to_lower(to_utf8(t)));
            auto const what = aOptions.matchCase ? std::u32string{ aWhat } : to_utf32(to_lower(to_utf8(aWhat)));
            for (auto p = text.find(what); p != std::u32string::npos;) p = text.find(what, add(p, p + what.size()) ? p + what.size() : p + 1);
            return result;
        }
        // a line at a time: so ^ and $ are its ends, and one long document can't be too much for the expression
        auto const e = make_expression(aWhat, aOptions.matchCase);
        for (std::size_t start = 0; start <= t.size();)
        {
            auto const end = std::min(t.find(U'\n', start), t.size());
            auto const line = to_utf8(t.substr(start, end - start));
            std::size_t at = 0, characters = 0; // of the line, as bytes and as code points
            auto const count = [&](std::size_t aTo) { for (; at < aTo; ++at) if ((static_cast<unsigned char>(line[at]) & 0xC0) != 0x80) ++characters; return characters; };
            try
            {
                for (std::sregex_iterator i{ line.begin(), line.end(), e }, last; i != last; ++i)
                    if (i->length() > 0)
                    {
                        auto const f = count(static_cast<std::size_t>(i->position()));
                        add(start + f, start + count(static_cast<std::size_t>(i->position() + i->length())));
                    }
            }
            catch (std::regex_error const&) { throw std::runtime_error{ "That regular expression is too much work" }; }
            if (end == t.size()) break;
            start = end + 1;
        }
        return result;
    }

    std::u32string replacement(std::u32string_view aFound, std::u32string_view aWhat, std::u32string_view aWith, find_options const& aOptions)
    {
        if (!aOptions.expression) return std::u32string{ aWith };
        auto const found = to_utf8(aFound);
        std::smatch m;
        // (it may have been found because of what's around it: then there are no groups to use)
        if (!std::regex_search(found, m, make_expression(aWhat, aOptions.matchCase))) return std::u32string{ aWith };
        return to_utf32(m.format(to_utf8(aWith)));
    }
}
