// FizzNib - help with writing: problems in the Markdown, how hard sentences are to read, emoji, and pairs of brackets
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/assist.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace fizznib
{
    namespace
    {
        using view = std::u32string_view;

        bool blank(char32_t c) { return c == U' ' || c == U'\t'; }

        bool letter(char32_t c) { return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00) && !(c >= 0x3000 && c < 0x3040)); }

        // true for each character that's part of something that isn't prose
        std::vector<bool> not_prose(view aText, analysis const& aAnalysis)
        {
            std::vector<bool> result(aText.size());
            for (auto const& s : aAnalysis.spans)
                switch (s.kind)
                {
                case span_kind::Code: case span_kind::CodeBlock: case span_kind::Math: case span_kind::Table: case span_kind::Tag: case span_kind::Citation:
                case span_kind::Footnote: case span_kind::Comment: case span_kind::FrontMatter: case span_kind::Rule:
                    std::fill(result.begin() + static_cast<std::ptrdiff_t>(std::min(s.first, result.size())), result.begin() + static_cast<std::ptrdiff_t>(std::min(s.last, result.size())), true);
                    break;
                default:
                    break;
                }
            return result;
        }

        std::size_t syllables(view aWord)
        {
            static view const vowels = U"aeiouy\u00E0\u00E1\u00E2\u00E4\u00E8\u00E9\u00EA\u00EB\u00EC\u00ED\u00EE\u00EF\u00F2\u00F3\u00F4\u00F6\u00F9\u00FA\u00FB\u00FC";
            std::size_t count = 0;
            bool before = false;
            for (auto c : aWord)
            {
                bool const vowel = vowels.find(c >= U'A' && c <= U'Z' ? c + 32 : c) != view::npos;
                if (vowel && !before) ++count;
                before = vowel;
            }
            // (a silent e)
            if (count > 1 && aWord.ends_with(U'e') && !aWord.ends_with(U"le")) --count;
            return std::max<std::size_t>(count, 1);
        }

        void lint_front_matter(view t, std::size_t aFirst, std::size_t aLast, std::size_t aLine, std::vector<problem>& aProblems)
        {
            std::set<std::u32string> keys;
            bool block = false; // text that's as it is: after | or >
            for (std::size_t start = aFirst; start < aLast; ++aLine)
            {
                auto const end = std::min(t.find(U'\n', start), aLast);
                auto const line = t.substr(start, end - start);
                auto const text = line.find_first_not_of(U" \t");
                auto const add = [&](std::size_t f, std::size_t l, char const* m) { aProblems.push_back({ aLine, start + f, start + l, m }); };
                if (text != view::npos && line[text] != U'#')
                {
                    if (text != 0 && line.substr(0, text).find(U'\t') != view::npos) add(0, text, "YAML can't be indented with tabs");
                    if (text == 0) block = false;
                    if (!block && text == 0 && line[0] != U'-' && line != U"...")
                    {
                        auto const quoted = line[0] == U'"' || line[0] == U'\'' ? line.find(line[0], 1) : 0;
                        auto const colon = quoted == view::npos ? view::npos : line.find(U':', quoted);
                        if (colon == view::npos) add(0, line.size(), "This isn't a setting: there is no colon");
                        else
                        {
                            if (colon + 1 < line.size() && !blank(line[colon + 1])) add(colon, colon + 1, "There must be a space after the colon");
                            if (!keys.insert(std::u32string{ line.substr(0, colon) }).second) add(0, colon, "This has been set already");
                        }
                    }
                    if (!block)
                    {
                        auto const value = line.find_last_not_of(U" \t");
                        if (auto const colon = line.find(U": "); colon != view::npos)
                        {
                            auto const v = line.substr(line.find_first_not_of(U" \t", colon + 1) == view::npos ? line.size() : line.find_first_not_of(U" \t", colon + 1));
                            if (!v.empty() && (v[0] == U'|' || v[0] == U'>')) block = true;
                            else if (!v.empty() && (v[0] == U'"' || v[0] == U'\'') && (value == line.size() - v.size() || line[value] != v[0]) && v.find(U'#') == view::npos)
                                add(line.size() - v.size(), line.size(), "This quote isn't closed");
                            else if (!v.empty() && v[0] == U'[' && line[value] != U']' && v.find(U'#') == view::npos && t.substr(end, aLast - end).find(U']') == view::npos)
                                add(line.size() - v.size(), line.size(), "This list isn't closed");
                        }
                    }
                }
                if (end >= aLast) break;
                start = end + 1;
            }
        }
    }

    std::vector<shown> previews(std::u32string_view t, analysis const& a)
    {
        std::vector<shown> all;
        auto const tabular = [&](std::size_t p) // (hiding part of a table's row would spoil its columns)
        {
            auto s = p == 0 ? std::u32string_view::npos : t.rfind(U'\n', p - 1);
            s = s == std::u32string_view::npos ? 0 : s + 1;
            while (s < t.size() && (t[s] == U' ' || t[s] == U'\t')) ++s;
            return s < t.size() && t[s] == U'|';
        };
        for (auto const& l : a.links)
        {
            if (l.last > t.size() || l.first >= l.last || tabular(l.first)) continue;
            auto const link = t.substr(l.first, l.last - l.first);
            auto const middle = link.find(U"](");
            if (middle == std::u32string_view::npos) continue;
            if (link[0] == U'!') all.push_back({ l.first, l.last, { { l.first, l.last, shown::what::Image, l.target } } });
            else if (middle > 1) all.push_back({ l.first, l.last, { { l.first, l.first + 1, shown::what::Hidden, {} }, { l.first + middle, l.last, shown::what::Hidden, {} } } });
        }
        for (auto const& l : a.wikiLinks)
        {
            if (l.last > t.size() || l.last - l.first < 5 || tabular(l.first)) continue;
            auto const link = t.substr(l.first, l.last - l.first);
            auto const bar = link.find(U'|');
            auto const from = bar == std::u32string_view::npos || bar + 3 >= link.size() ? 2 : bar + 1;
            all.push_back({ l.first, l.last, { { l.first, l.first + from, shown::what::Hidden, {} }, { l.last - 2, l.last, shown::what::Hidden, {} } } });
        }
        for (auto const& s : a.spans)
        {
            if (s.last > t.size() || s.last - s.first < 3) continue;
            std::size_t mark = 0;
            switch (s.kind)
            {
            case span_kind::Math:
                if (tabular(s.first)) break;
                if (bool const wide = t[s.first + 1] == U'$'; !wide || s.last - s.first > 4)
                    all.push_back({ s.first, s.last, { { s.first, s.last, wide ? shown::what::DisplayMath : shown::what::Math, trim(to_utf8(t.substr(s.first + (wide ? 2 : 1), s.last - s.first - (wide ? 4 : 2)))) } } });
                break;
            case span_kind::Emphasis: mark = 1; break;
            case span_kind::Strong: case span_kind::Strikethrough: case span_kind::Highlight: mark = 2; break;
            case span_kind::StrongEmphasis: mark = 3; break;
            default: break;
            }
            if (mark != 0 && s.last - s.first > 2 * mark && !tabular(s.first))
                all.push_back({ s.first, s.last, { { s.first, s.first + mark, shown::what::Hidden, {} }, { s.last - mark, s.last, shown::what::Hidden, {} } } });
        }
        std::stable_sort(all.begin(), all.end(), [](shown const& x, shown const& y) { return x.first < y.first; });
        std::size_t end = 0;
        std::erase_if(all, [&](shown const& x) { if (x.first < end) return true; end = x.last; return false; });
        return all;
    }

    std::vector<problem> lint(view t, analysis const& a)
    {
        std::vector<problem> result;
        std::vector<bool> skip(t.size()); // code, math and front matter
        std::size_t body = 0;
        for (auto const& s : a.spans)
            if (s.kind == span_kind::Code || s.kind == span_kind::CodeBlock || s.kind == span_kind::Math || s.kind == span_kind::FrontMatter || s.kind == span_kind::Comment)
            {
                std::fill(skip.begin() + static_cast<std::ptrdiff_t>(std::min(s.first, t.size())), skip.begin() + static_cast<std::ptrdiff_t>(std::min(s.last, t.size())), true);
                if (s.kind == span_kind::FrontMatter && s.first == 0) body = std::min(s.last, t.size());
            }
        if (body != 0)
        {
            auto const first = t.find(U'\n');
            auto inside = t.substr(0, body);
            while (!inside.empty() && (inside.back() == U'\n' || blank(inside.back()))) inside.remove_suffix(1);
            auto const last = inside.rfind(U'\n');
            if (first != view::npos && last != view::npos && last > first) lint_front_matter(t, first + 1, last, 1, result);
        }
        else if (t.starts_with(U"---\n")) result.push_back({ 0, 0, 3, "The front matter isn't closed: it ends with --- or ..." });

        std::set<std::u32string> defined, notes; // footnotes
        std::vector<std::pair<std::size_t, std::size_t>> used;
        std::size_t line = 0, empty = 0;
        std::optional<std::size_t> fence; // the open one's line
        std::size_t fenceAt = 0;
        std::u32string mark;
        char32_t bullet = 0;
        for (std::size_t start = 0; start <= t.size(); ++line)
        {
            auto const end = std::min(t.find(U'\n', start), t.size());
            auto const text = t.substr(start, end - start);
            auto const add = [&](std::size_t f, std::size_t l, std::string m) { result.push_back({ line, start + f, start + l, std::move(m) }); };
            auto const indent = std::min(text.find_first_not_of(U" "), text.size());
            if (start >= body && indent < 4 && (text.substr(indent).starts_with(U"```") || text.substr(indent).starts_with(U"~~~")))
            {
                auto const n = std::min(text.find_first_not_of(text[indent], indent), text.size()) - indent;
                if (!fence) { fence = line; fenceAt = start; mark = std::u32string(n, text[indent]); }
                else if (text[indent] == mark[0] && n >= mark.size() && text.find_first_not_of(U" \t", indent + n) == view::npos) fence.reset();
            }
            else if (start >= body && !fence && (text.empty() || start >= skip.size() || !skip[start]))
            {
                if (text.find_first_not_of(U" \t") == view::npos)
                {
                    if (++empty == 2) add(0, text.size(), "More than one empty line");
                }
                else
                {
                    empty = 0;
                    auto const last = text.find_last_not_of(U" \t") + 1;
                    if (last != text.size() && text.substr(last) != U"  ") add(last, text.size(), "Spaces at the end of the line (two make a line break)");
                    auto const hashes = std::min(text.find_first_not_of(U'#'), text.size());
                    if (hashes > 0 && hashes <= 6 && hashes < text.size() && text[hashes] == U'#') {}
                    else if (hashes > 1 && hashes <= 6 && hashes < text.size() && !blank(text[hashes])) add(0, hashes, "A heading needs a space after its #s");
                    if (indent + 1 < text.size() && (text[indent] == U'-' || text[indent] == U'*' || text[indent] == U'+') && text[indent + 1] == U' ' && text.find_first_not_of(U" -*", indent) != view::npos)
                    {
                        if (indent == 0)
                        {
                            if (bullet != 0 && bullet != text[0]) add(0, 1, "This document's other lists use " + to_utf8(std::u32string(1, bullet)));
                            else bullet = text[0];
                        }
                    }
                    // footnotes
                    for (auto p = text.find(U"[^"); p != view::npos; p = text.find(U"[^", p + 2))
                    {
                        if (skip[start + p]) continue;
                        auto const close = text.find(U']', p);
                        if (close == view::npos || close == p + 2) continue;
                        std::u32string const name{ text.substr(p + 2, close - p - 2) };
                        if (p == 0 && close + 1 < text.size() && text[close + 1] == U':')
                        {
                            if (!defined.insert(name).second) add(0, close + 1, "There is already a footnote [^" + to_utf8(name) + "]");
                        }
                        else { notes.insert(name); used.emplace_back(line, start + p); }
                    }
                    // links and images with nothing in them
                    for (auto p = text.find(U"]("); p != view::npos; p = text.find(U"](", p + 2))
                        if (!skip[start + p])
                        {
                            auto const open = text.rfind(U'[', p);
                            if (p + 2 < text.size() && text[p + 2] == U')') add(open == view::npos ? p : open, p + 3, "This link leads nowhere");
                            if (open != view::npos && open > 0 && text[open - 1] == U'!' && open + 1 == p) add(open - 1, p, "This image has no description");
                        }
                }
            }
            else empty = 0;
            if (end == t.size()) break;
            start = end + 1;
        }
        if (fence) result.push_back({ *fence, fenceAt, fenceAt + mark.size(), "This code block isn't closed" });
        for (auto const& [l, p] : used)
        {
            auto const close = t.find(U']', p);
            std::u32string const name{ t.substr(p + 2, close - p - 2) };
            if (!defined.contains(name)) result.push_back({ l, p, close + 1, "There is no footnote [^" + to_utf8(name) + "]" });
        }
        // headings that skip a level
        int level = 0;
        for (auto const& h : a.headings)
        {
            if (level != 0 && h.level > level + 1)
                result.push_back({ static_cast<std::size_t>(std::count(t.begin(), t.begin() + static_cast<std::ptrdiff_t>(h.position), U'\n')), h.position,
                    std::min(t.find(U'\n', h.position), t.size()), "This heading is " + std::to_string(h.level - level) + " levels below the one before" });
            level = h.level;
        }
        std::stable_sort(result.begin(), result.end(), [](problem const& x, problem const& y) { return x.first < y.first; });
        return result;
    }

    std::vector<sentence_score> readability(view t, analysis const& a, readability_formula aFormula)
    {
        std::vector<sentence_score> result;
        auto const skip = not_prose(t, a);
        auto const score = [&](std::size_t aFirst, std::size_t aLast)
        {
            while (aFirst < aLast && !letter(t[aFirst])) ++aFirst;
            double words = 0.0, letters = 0.0, beats = 0.0, hard = 0.0;
            for (auto i = aFirst; i < aLast;)
            {
                auto e = i;
                while (e < aLast && !skip[e] && (letter(t[e]) || (e > i && (t[e] == U'\'' || t[e] == U'\u2019')))) ++e;
                if (e == i) { ++i; continue; }
                auto const n = syllables(t.substr(i, e - i));
                ++words;
                letters += static_cast<double>(e - i);
                beats += static_cast<double>(n);
                hard += n >= 3 ? 1.0 : 0.0;
                i = e;
            }
            if (words < 3.0) return; // (too short to tell)
            double grade = 0.0; // years of school
            switch (aFormula)
            {
            case readability_formula::Fog: grade = 0.4 * (words + 100.0 * hard / words); break;
            case readability_formula::ColemanLiau: grade = 5.88 * letters / words - 29.6 / words - 15.8; break;
            case readability_formula::Automated: grade = 4.71 * letters / words + 0.5 * words - 21.43; break;
            case readability_formula::Flesch: grade = (100.0 - (206.835 - 1.015 * words - 84.6 * beats / words)) / 5.0; break;
            }
            result.push_back({ aFirst, aLast, static_cast<int>(std::lround(std::clamp((grade - 5.0) / 1.5, 0.0, 10.0))) });
        };
        std::size_t start = 0;
        for (std::size_t i = 0; i < t.size(); ++i)
        {
            bool const stop = (t[i] == U'.' || t[i] == U'!' || t[i] == U'?' || t[i] == U'\u3002') && !skip[i] && (i + 1 == t.size() || t[i + 1] == U' ' || t[i + 1] == U'\n' || t[i + 1] == U'"' || t[i + 1] == U'\u201D' || t[i + 1] == U')');
            // (a paragraph ends where a line is empty, or the next is an item, a heading or a quote)
            bool const paragraph = t[i] == U'\n' && (i + 1 == t.size() || t[i + 1] == U'\n' || t[i + 1] == U'#' || t[i + 1] == U'-' || t[i + 1] == U'*' || t[i + 1] == U'>' || t[start] == U'#');
            if (stop || paragraph) { score(start, stop ? i + 1 : i); start = i + 1; }
        }
        score(start, t.size());
        return result;
    }

    std::vector<std::pair<char const*, char32_t>> const& emoji()
    {
        static std::vector<std::pair<char const*, char32_t>> const all{
            { "airplane", 0x2708 }, { "alarm", 0x23F0 }, { "alien", 0x1F47D }, { "anchor", 0x2693 }, { "angry", 0x1F620 }, { "apple", 0x1F34E }, { "art", 0x1F3A8 },
            { "baby", 0x1F476 }, { "balloon", 0x1F388 }, { "banana", 0x1F34C }, { "bank", 0x1F3E6 }, { "battery", 0x1F50B }, { "bear", 0x1F43B }, { "bee", 0x1F41D }, { "beer", 0x1F37A },
            { "bell", 0x1F514 }, { "bike", 0x1F6B2 }, { "bird", 0x1F426 }, { "blossom", 0x1F33C }, { "boat", 0x26F5 }, { "book", 0x1F4D6 }, { "bookmark", 0x1F516 }, { "books", 0x1F4DA },
            { "boom", 0x1F4A5 }, { "bouquet", 0x1F490 }, { "brain", 0x1F9E0 }, { "bread", 0x1F35E }, { "broken-heart", 0x1F494 }, { "bug", 0x1F41B }, { "bulb", 0x1F4A1 }, { "bus", 0x1F68C }, { "butterfly", 0x1F98B },
            { "cake", 0x1F382 }, { "calendar", 0x1F4C5 }, { "camera", 0x1F4F7 }, { "candle", 0x1F56F }, { "car", 0x1F697 }, { "cat", 0x1F431 }, { "chart", 0x1F4CA }, { "check", 0x2705 }, { "cheese", 0x1F9C0 },
            { "cherry", 0x1F352 }, { "chess", 0x265F }, { "chicken", 0x1F414 }, { "chocolate", 0x1F36B }, { "clap", 0x1F44F }, { "clipboard", 0x1F4CB }, { "clock", 0x1F552 }, { "cloud", 0x2601 }, { "coffee", 0x2615 },
            { "compass", 0x1F9ED }, { "computer", 0x1F4BB }, { "confetti", 0x1F38A }, { "confused", 0x1F615 }, { "construction", 0x1F6A7 }, { "cookie", 0x1F36A }, { "cool", 0x1F60E }, { "cow", 0x1F42E }, { "crab", 0x1F980 }, { "crown", 0x1F451 }, { "cry", 0x1F622 },
            { "dice", 0x1F3B2 }, { "dna", 0x1F9EC }, { "dog", 0x1F436 }, { "door", 0x1F6AA }, { "dove", 0x1F54A }, { "dragon", 0x1F409 }, { "duck", 0x1F986 },
            { "ear", 0x1F442 }, { "earth", 0x1F30D }, { "egg", 0x1F95A }, { "elephant", 0x1F418 }, { "email", 0x1F4E7 }, { "eyes", 0x1F440 },
            { "factory", 0x1F3ED }, { "fire", 0x1F525 }, { "fireworks", 0x1F386 }, { "fish", 0x1F41F }, { "flag", 0x1F6A9 }, { "flower", 0x1F338 }, { "folder", 0x1F4C1 }, { "fox", 0x1F98A }, { "frog", 0x1F438 },
            { "gear", 0x2699 }, { "ghost", 0x1F47B }, { "gift", 0x1F381 }, { "globe", 0x1F310 }, { "grapes", 0x1F347 }, { "grin", 0x1F601 }, { "guitar", 0x1F3B8 },
            { "hammer", 0x1F528 }, { "happy", 0x1F603 }, { "headphones", 0x1F3A7 }, { "heart", 0x2764 }, { "heart-eyes", 0x1F60D }, { "hedgehog", 0x1F994 }, { "herb", 0x1F33F }, { "horse", 0x1F434 }, { "hospital", 0x1F3E5 }, { "hotel", 0x1F3E8 }, { "hourglass", 0x23F3 }, { "house", 0x1F3E0 }, { "hug", 0x1F917 },
            { "ice-cream", 0x1F368 }, { "inbox", 0x1F4E5 }, { "info", 0x2139 }, { "island", 0x1F3DD },
            { "key", 0x1F511 }, { "keyboard", 0x2328 }, { "kiss", 0x1F618 }, { "laugh", 0x1F602 }, { "leaf", 0x1F343 }, { "lemon", 0x1F34B }, { "lightning", 0x26A1 }, { "link", 0x1F517 }, { "lion", 0x1F981 }, { "lock", 0x1F512 },
            { "mag", 0x1F50D }, { "magnet", 0x1F9F2 }, { "map", 0x1F5FA }, { "medal", 0x1F3C5 }, { "megaphone", 0x1F4E3 }, { "memo", 0x1F4DD }, { "microphone", 0x1F3A4 }, { "microscope", 0x1F52C }, { "money", 0x1F4B0 }, { "monkey", 0x1F412 }, { "moon", 0x1F319 }, { "mountain", 0x26F0 }, { "mouse", 0x1F42D }, { "muscle", 0x1F4AA }, { "mushroom", 0x1F344 }, { "music", 0x1F3B5 },
            { "neutral", 0x1F610 }, { "newspaper", 0x1F4F0 }, { "no-entry", 0x26D4 }, { "ocean", 0x1F30A }, { "octopus", 0x1F419 }, { "ok", 0x1F44C }, { "orange", 0x1F34A }, { "outbox", 0x1F4E4 }, { "owl", 0x1F989 },
            { "package", 0x1F4E6 }, { "palm", 0x1F334 }, { "panda", 0x1F43C }, { "paperclip", 0x1F4CE }, { "party", 0x1F389 }, { "pencil", 0x270F }, { "penguin", 0x1F427 }, { "phone", 0x1F4DE }, { "piano", 0x1F3B9 }, { "pig", 0x1F437 }, { "pill", 0x1F48A }, { "pin", 0x1F4CC }, { "pizza", 0x1F355 }, { "plant", 0x1F331 }, { "point-down", 0x1F447 }, { "point-left", 0x1F448 }, { "point-right", 0x1F449 }, { "point-up", 0x1F446 }, { "pray", 0x1F64F }, { "printer", 0x1F5A8 }, { "puzzle", 0x1F9E9 },
            { "question", 0x2753 }, { "rabbit", 0x1F430 }, { "rain", 0x1F327 }, { "rainbow", 0x1F308 }, { "recycle", 0x267B }, { "ring", 0x1F48D }, { "robot", 0x1F916 }, { "rocket", 0x1F680 }, { "rose", 0x1F339 }, { "ruler", 0x1F4CF },
            { "sad", 0x1F641 }, { "scales", 0x2696 }, { "school", 0x1F3EB }, { "scissors", 0x2702 }, { "scream", 0x1F631 }, { "scroll", 0x1F4DC }, { "seedling", 0x1F331 }, { "sheep", 0x1F411 }, { "ship", 0x1F6A2 }, { "shrug", 0x1F937 }, { "sleeping", 0x1F634 }, { "smile", 0x1F642 }, { "snail", 0x1F40C }, { "snake", 0x1F40D }, { "snowflake", 0x2744 }, { "snowman", 0x26C4 }, { "soccer", 0x26BD }, { "sos", 0x1F198 }, { "sparkles", 0x2728 }, { "speech", 0x1F4AC }, { "spider", 0x1F577 }, { "star", 0x2B50 }, { "stop", 0x1F6D1 }, { "strawberry", 0x1F353 }, { "sun", 0x2600 }, { "sunflower", 0x1F33B }, { "surprised", 0x1F62E }, { "sweat", 0x1F605 },
            { "target", 0x1F3AF }, { "taxi", 0x1F695 }, { "tea", 0x1F375 }, { "telescope", 0x1F52D }, { "tent", 0x26FA }, { "test-tube", 0x1F9EA }, { "thinking", 0x1F914 }, { "thumbs-down", 0x1F44E }, { "thumbs-up", 0x1F44D }, { "tiger", 0x1F42F }, { "tools", 0x1F6E0 }, { "tooth", 0x1F9B7 }, { "train", 0x1F686 }, { "trash", 0x1F5D1 }, { "tree", 0x1F333 }, { "trophy", 0x1F3C6 }, { "truck", 0x1F69A }, { "turtle", 0x1F422 },
            { "umbrella", 0x2614 }, { "unlock", 0x1F513 }, { "volcano", 0x1F30B }, { "warning", 0x26A0 }, { "watch", 0x231A }, { "watermelon", 0x1F349 }, { "wave", 0x1F44B }, { "whale", 0x1F433 }, { "wheelchair", 0x267F }, { "wine", 0x1F377 }, { "wink", 0x1F609 }, { "wolf", 0x1F43A }, { "worried", 0x1F61F }, { "wrench", 0x1F527 },
            { "x", 0x274C }, { "yum", 0x1F60B }, { "zap", 0x26A1 }, { "zebra", 0x1F993 }, { "zzz", 0x1F4A4 } };
        return all;
    }

    namespace
    {
        struct pair_type { char32_t open, close; bool plain; }; // plain: also with nothing selected
        constexpr pair_type pairs[]{ { U'(', U')', true }, { U'[', U']', true }, { U'{', U'}', true }, { U'"', U'"', true }, { U'`', U'`', true }, { U'*', U'*', false }, { U'_', U'_', false }, { U'~', U'~', false }, { U'=', U'=', false }, { U'$', U'$', false } };

        bool in_code(analysis const& a, std::size_t aPosition)
        {
            return std::any_of(a.spans.begin(), a.spans.end(), [&](span const& s) { return s.kind == span_kind::CodeBlock && aPosition > s.first && aPosition < s.last; });
        }
    }

    std::optional<edit> close_bracket(view t, analysis const& a, selection s, char32_t c)
    {
        auto const next = s.last < t.size() ? t[s.last] : U'\n';
        auto const previous = s.first > 0 ? t[s.first - 1] : U'\n';
        if (s.first == s.last)
            for (auto const& p : pairs)
                if (p.plain && c == p.close && next == c)
                {
                    // over it, if it's one that has been opened on this line
                    auto const nl = s.first == 0 ? view::npos : t.rfind(U'\n', s.first - 1);
                    auto const start = nl == view::npos ? 0 : nl + 1;
                    auto const before = t.substr(start, s.first - start);
                    auto const opened = std::count(before.begin(), before.end(), p.open);
                    if (p.open == p.close ? opened % 2 == 1 : opened > std::count(before.begin(), before.end(), p.close)) return edit{ s.last, s.last, {}, { s.last + 1, s.last + 1 } };
                }
        for (auto const& p : pairs)
        {
            if (c != p.open) continue;
            if (s.first != s.last)
            {
                auto const inside = t.substr(s.first, s.last - s.first);
                if (inside.find(U'\n') != view::npos && !p.plain) return {};
                return edit{ s.first, s.last, std::u32string(1, p.open) + std::u32string{ inside } + p.close, { s.first + 1, s.last + 1 } };
            }
            if (!p.plain) return {};
            // (before a word it's the word that is being bracketed; a quote after one closes it; ``` starts a block; ( after ] is a link)
            if (letter(next) || (next >= U'0' && next <= U'9')) return {};
            if (p.open == p.close && (letter(previous) || previous == p.open || (previous >= U'0' && previous <= U'9'))) return {};
            if (c == U'`' && in_code(a, s.first)) return {};
            return edit{ s.first, s.first, { p.open, p.close }, { s.first + 1, s.first + 1 } };
        }
        return {};
    }

    std::optional<edit> remove_pair(view t, selection s)
    {
        if (s.first != s.last || s.first == 0 || s.first >= t.size()) return {};
        for (auto const& p : pairs)
            if (p.plain && t[s.first - 1] == p.open && t[s.first] == p.close) return edit{ s.first - 1, s.first + 1, {}, { s.first - 1, s.first - 1 } };
        return {};
    }

    bool in_schedule(int aNow, int aStart, int aEnd) { return aStart <= aEnd ? aNow >= aStart && aNow < aEnd : aNow >= aStart || aNow < aEnd; }

    std::optional<int> parse_time(std::string_view t)
    {
        auto const colon = t.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon > 2 || t.size() != colon + 3 || t.find_first_not_of("0123456789:") != std::string_view::npos || t.rfind(':') != colon) return {};
        auto const h = std::stoi(std::string{ t.substr(0, colon) }), m = std::stoi(std::string{ t.substr(colon + 1) });
        if (h > 23 || m > 59) return {};
        return h * 60 + m;
    }
}
