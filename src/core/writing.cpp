// FizzNib - text transforms, tables, snippets and autocorrection
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/writing.hpp>

#include <algorithm>
#include <set>

namespace fizznib
{
    namespace
    {
        using view = std::u32string_view;
        bool space(char32_t c) { return c == U' ' || c == U'\t' || c == U'\n' || c == 0xA0; }
        bool letter(char32_t c) { return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= 0xC0 && c < 0x2000 && c != 0xD7 && c != 0xF7); }
        bool digit(char32_t c) { return c >= U'0' && c <= U'9'; }
        char32_t lower(char32_t c) { return to_utf32(to_lower(to_utf8(view{ &c, 1 })))[0]; }
        char32_t upper(char32_t c)
        {
            if ((c >= U'a' && c <= U'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) || (c >= 0x430 && c <= 0x44F)) return c - 32;
            return c >= 0x450 && c <= 0x45F ? c - 80 : c;
        }
        view trimmed(view v)
        {
            while (!v.empty() && space(v.front())) v.remove_prefix(1);
            while (!v.empty() && space(v.back())) v.remove_suffix(1);
            return v;
        }
        std::u32string replaced(std::u32string t, view aFrom, view aTo)
        {
            for (auto p = t.find(aFrom); p != std::u32string::npos; p = t.find(aFrom, p + aTo.size())) t.replace(p, aFrom.size(), aTo);
            return t;
        }
        bool opens(view t, std::size_t p) { return p == 0 || space(t[p - 1]) || view{ U"([{\u2014\u2013-/\"'\u201C\u2018*_" }.find(t[p - 1]) != view::npos; }

        std::u32string title_case(view t)
        {
            static std::set<std::u32string> const small{ U"a", U"an", U"and", U"as", U"at", U"but", U"by", U"for", U"in", U"nor", U"of", U"on", U"or", U"the", U"to", U"via", U"vs" };
            std::u32string r{ t };
            bool first = true;
            std::size_t lastWord = view::npos;
            for (std::size_t i = 0; i < r.size();)
            {
                if (!letter(r[i])) { if (r[i] == U'\n' || r[i] == U':' || r[i] == U'.') first = true; ++i; continue; }
                auto e = i;
                while (e < r.size() && (letter(r[e]) || ((r[e] == U'\'' || r[e] == 0x2019) && e + 1 < r.size() && letter(r[e + 1])))) ++e;
                auto const w = r.substr(i, e - i);
                // words with capitals inside them (NATO, iPhone) are as their writer wants them
                bool const own = std::any_of(w.begin() + 1, w.end(), [](char32_t c) { return lower(c) != c; });
                if (!own && (first || !small.contains(to_utf32(to_lower(to_utf8(w)))))) r[i] = upper(r[i]);
                else if (!own) r[i] = lower(r[i]);
                if (!own) lastWord = i;
                first = false;
                i = e;
            }
            if (lastWord != view::npos) r[lastWord] = upper(r[lastWord]);
            return r;
        }

        std::u32string sentence_case(view t)
        {
            std::u32string r{ t };
            bool first = true;
            for (auto& c : r)
                if (letter(c)) { c = first ? upper(c) : lower(c); first = false; }
                else if (c == U'.' || c == U'!' || c == U'?') first = true;
            return r;
        }

        std::u32string join_lines(view t)
        {
            // (blank lines still separate paragraphs)
            std::u32string r;
            for (std::size_t i = 0; i < t.size(); ++i)
            {
                if (t[i] != U'\n') { r += t[i]; continue; }
                auto e = i;
                while (e < t.size() && t[e] == U'\n') ++e;
                if (e - i > 1 || e == t.size()) r.append(e - i, U'\n');
                else if (!r.empty() && !space(r.back())) r += U' ';
                i = e - 1;
            }
            return r;
        }

        std::u32string curl(view t)
        {
            std::u32string r{ t };
            for (std::size_t i = 0; i < r.size(); ++i)
                if (r[i] == U'"') r[i] = opens(r, i) ? 0x201C : 0x201D;
                else if (r[i] == U'\'') r[i] = opens(r, i) ? 0x2018 : 0x2019;
            return r;
        }

        // pairs of marks around text on one line
        std::u32string between(view t, view aOpen, view aClose, view aNewOpen, view aNewClose, bool aWords)
        {
            std::u32string r;
            for (std::size_t i = 0; i < t.size();)
            {
                if (t.substr(i, aOpen.size()) == aOpen && (!aWords || i == 0 || !letter(t[i - 1])) && i + aOpen.size() < t.size() && !space(t[i + aOpen.size()]))
                {
                    auto e = t.find(aClose, i + aOpen.size());
                    while (aWords && e != view::npos && e + aClose.size() < t.size() && letter(t[e + aClose.size()])) e = t.find(aClose, e + 1);
                    if (e != view::npos && e > i + aOpen.size() && t.substr(i, e - i).find(U'\n') == view::npos)
                    {
                        r.append(aNewOpen).append(t.substr(i + aOpen.size(), e - i - aOpen.size())).append(aNewClose);
                        i = e + aClose.size();
                        continue;
                    }
                }
                r += t[i++];
            }
            return r;
        }

        std::vector<std::u32string> cells_of(view aLine)
        {
            auto l = trimmed(aLine);
            if (l.starts_with(U'|')) l.remove_prefix(1);
            std::vector<std::u32string> r{ {} };
            bool code = false;
            for (std::size_t i = 0; i < l.size(); ++i)
            {
                if (l[i] == U'\\' && i + 1 < l.size()) { r.back() += l[i]; r.back() += l[++i]; continue; }
                if (l[i] == U'`') code = !code;
                if (l[i] == U'|' && !code) r.emplace_back();
                else r.back() += l[i];
            }
            if (r.size() > 1 && trimmed(r.back()).empty() && l.ends_with(U'|')) r.pop_back();
            for (auto& c : r) c = std::u32string{ trimmed(c) };
            return r;
        }

        std::optional<std::vector<column_alignment>> alignments_of(view aLine)
        {
            if (aLine.find(U'|') == view::npos) return {};
            std::vector<column_alignment> r;
            for (auto const& c : cells_of(aLine))
            {
                view v{ c };
                bool const left = v.starts_with(U':'), right = v.size() > 1 && v.ends_with(U':');
                if (left) v.remove_prefix(1);
                if (right) v.remove_suffix(1);
                if (v.empty() || v.find_first_not_of(U'-') != view::npos) return {};
                r.push_back(left && right ? column_alignment::Centre : left ? column_alignment::Left : right ? column_alignment::Right : column_alignment::None);
            }
            return r;
        }
    }

    std::vector<transform_name> const& transforms()
    {
        static std::vector<transform_name> const names{
            { transform::TitleCase, "Title Case" }, { transform::SentenceCase, "Sentence case" }, { transform::JoinLines, "Remove Line Breaks" },
            { transform::SingleSpaces, "Remove Repeated Spaces" }, { transform::StraightQuotes, "Straighten Quotes" }, { transform::CurlyQuotes, "Curl Quotes" },
            { transform::DoubleToSingleQuotes, "Double to Single Quotes" }, { transform::SingleToDoubleQuotes, "Single to Double Quotes" },
            { transform::QuotesToItalics, "Quotes to Italics" }, { transform::ItalicsToQuotes, "Italics to Quotes" },
            { transform::SpaceEmDashes, "Add Spaces Around Em Dashes" }, { transform::UnspaceEmDashes, "Remove Spaces Around Em Dashes" },
            { transform::RemoveInvisible, "Remove Invisible Characters" } };
        return names;
    }

    std::u32string apply_transform(view t, transform aTransform)
    {
        std::u32string r{ t };
        switch (aTransform)
        {
        case transform::TitleCase: return title_case(t);
        case transform::SentenceCase: return sentence_case(t);
        case transform::JoinLines: return join_lines(t);
        case transform::SingleSpaces:
            r.clear();
            for (auto c : t) if (c != U' ' || r.empty() || r.back() != U' ') r += c;
            return r;
        case transform::StraightQuotes:
            for (auto& c : r)
                if (view{ U"\u201C\u201D\u201E\u201F\u00AB\u00BB" }.find(c) != view::npos) c = U'"';
                else if (view{ U"\u2018\u2019\u201A\u201B\u2039\u203A" }.find(c) != view::npos) c = U'\'';
            return r;
        case transform::CurlyQuotes: return curl(t);
        case transform::DoubleToSingleQuotes: return between(between(t, U"\u201C", U"\u201D", U"\u2018", U"\u2019", false), U"\"", U"\"", U"'", U"'", false);
        case transform::SingleToDoubleQuotes: return between(between(t, U"\u2018", U"\u2019", U"\u201C", U"\u201D", true), U"'", U"'", U"\"", U"\"", true);
        case transform::QuotesToItalics: return between(between(t, U"\u201C", U"\u201D", U"*", U"*", false), U"\"", U"\"", U"*", U"*", false);
        case transform::ItalicsToQuotes: return between(between(replaced(r, U"**", U"\uE000"), U"*", U"*", U"\"", U"\"", false), U"_", U"_", U"\"", U"\"", true).empty() ? r
            : replaced(between(between(replaced(r, U"**", U"\uE000"), U"*", U"*", U"\"", U"\"", false), U"_", U"_", U"\"", U"\"", true), U"\uE000", U"**");
        case transform::SpaceEmDashes: return replaced(apply_transform(t, transform::UnspaceEmDashes), U"\u2014", U" \u2014 ");
        case transform::UnspaceEmDashes:
            while (r.find(U" \u2014") != std::u32string::npos) r = replaced(r, U" \u2014", U"\u2014");
            while (r.find(U"\u2014 ") != std::u32string::npos) r = replaced(r, U"\u2014 ", U"\u2014");
            return r;
        case transform::RemoveInvisible:
            std::erase_if(r, [](char32_t c) { return (c < 0x20 && c != U'\n' && c != U'\t') || (c >= 0x7F && c < 0xA0) || c == 0xAD || c == 0x200B || c == 0x2060 || c == 0xFEFF || c == 0xFFFD || (c >= 0x202A && c <= 0x202E); });
            for (auto& c : r) if (c == 0xA0 || c == 0x202F) c = U' ';
            return r;
        }
        return r;
    }

    std::optional<table> table_at(view t, std::size_t aPosition)
    {
        auto const start_of = [&](std::size_t p) { if (p == 0) return std::size_t{ 0 }; auto const n = t.rfind(U'\n', p - 1); return n == view::npos ? 0 : n + 1; };
        auto const end_of = [&](std::size_t p) { return std::min(t.find(U'\n', p), t.size()); };
        auto const line = [&](std::size_t p) { return t.substr(p, end_of(p) - p); };
        auto first = start_of(std::min(aPosition, t.size()));
        if (line(first).find(U'|') == view::npos) return {};
        while (first > 0 && line(start_of(first - 1)).find(U'|') != view::npos) first = start_of(first - 1);
        table r;
        r.first = first;
        std::size_t n = 0;
        for (auto p = first; p <= t.size() && line(p).find(U'|') != view::npos; p = end_of(p) + 1, ++n)
        {
            if (n == 1)
            {
                auto const a = alignments_of(line(p));
                if (!a) return {};
                r.alignments = *a;
            }
            else r.rows.push_back(cells_of(line(p)));
            r.last = end_of(p);
        }
        if (n < 2 || r.rows[0].size() != r.alignments.size()) return {};
        for (auto& row : r.rows) row.resize(r.alignments.size());
        return r;
    }

    std::pair<std::size_t, std::size_t> table_cell_at(view t, table const& aTable, std::size_t aPosition)
    {
        aPosition = std::clamp(aPosition, aTable.first, aTable.last);
        auto const before = t.substr(aTable.first, aPosition - aTable.first);
        auto row = static_cast<std::size_t>(std::count(before.begin(), before.end(), U'\n'));
        if (row > 0) --row; // (the line under the header)
        auto const nl = before.rfind(U'\n');
        auto const line = nl == view::npos ? before : before.substr(nl + 1);
        std::size_t bars = 0;
        for (std::size_t i = 0; i < line.size(); ++i)
            if (line[i] == U'\\') ++i;
            else if (line[i] == U'|') ++bars;
        auto const lineStart = nl == view::npos ? aTable.first : aTable.first + nl + 1;
        if (trimmed(t.substr(lineStart, 64)).starts_with(U'|') && bars > 0) --bars;
        return { std::min(row, aTable.rows.size() - 1), std::min(bars, aTable.alignments.size() - 1) };
    }

    std::u32string format_table(table const& aTable)
    {
        std::vector<std::size_t> widths(aTable.alignments.size(), 3);
        for (auto const& row : aTable.rows)
            for (std::size_t c = 0; c < widths.size(); ++c) widths[c] = std::max(widths[c], row[c].size());
        std::u32string r;
        for (std::size_t i = 0; i < aTable.rows.size(); ++i)
        {
            r += U"|";
            for (std::size_t c = 0; c < widths.size(); ++c)
            {
                auto const pad = widths[c] - aTable.rows[i][c].size();
                auto const before = aTable.alignments[c] == column_alignment::Right ? pad : aTable.alignments[c] == column_alignment::Centre ? pad / 2 : 0;
                r += U" " + std::u32string(before, U' ') + aTable.rows[i][c] + std::u32string(pad - before, U' ') + U" |";
            }
            if (i == 0)
            {
                r += U"\n|";
                for (std::size_t c = 0; c < widths.size(); ++c)
                {
                    std::u32string dashes(widths[c], U'-');
                    if (aTable.alignments[c] == column_alignment::Left || aTable.alignments[c] == column_alignment::Centre) dashes.front() = U':';
                    if (aTable.alignments[c] == column_alignment::Right || aTable.alignments[c] == column_alignment::Centre) dashes.back() = U':';
                    r += U" " + dashes + U" |";
                }
            }
            if (i + 1 < aTable.rows.size()) r += U"\n";
        }
        return r;
    }

    table make_table(std::size_t aRows, std::size_t aColumns)
    {
        table t;
        t.alignments.assign(std::max<std::size_t>(aColumns, 1), column_alignment::None);
        t.rows.assign(std::max<std::size_t>(aRows, 1), std::vector<std::u32string>(t.alignments.size()));
        return t;
    }
    void insert_row(table& t, std::size_t aBefore) { t.rows.insert(t.rows.begin() + static_cast<std::ptrdiff_t>(std::clamp<std::size_t>(aBefore, 1, t.rows.size())), std::vector<std::u32string>(t.alignments.size())); }
    void remove_row(table& t, std::size_t aRow) { if (aRow > 0 && aRow < t.rows.size()) t.rows.erase(t.rows.begin() + static_cast<std::ptrdiff_t>(aRow)); }
    void insert_column(table& t, std::size_t aBefore)
    {
        auto const at = static_cast<std::ptrdiff_t>(std::min(aBefore, t.alignments.size()));
        t.alignments.insert(t.alignments.begin() + at, column_alignment::None);
        for (auto& r : t.rows) r.insert(r.begin() + at, std::u32string{});
    }
    void remove_column(table& t, std::size_t aColumn)
    {
        if (t.alignments.size() < 2 || aColumn >= t.alignments.size()) return;
        t.alignments.erase(t.alignments.begin() + static_cast<std::ptrdiff_t>(aColumn));
        for (auto& r : t.rows) r.erase(r.begin() + static_cast<std::ptrdiff_t>(aColumn));
    }

    expanded_snippet expand_snippet(view s, std::map<std::u32string, std::u32string> const& aVariables)
    {
        expanded_snippet r;
        auto const named = [](char32_t c) { return (c >= U'A' && c <= U'Z') || c == U'_' || digit(c); };
        for (std::size_t i = 0; i < s.size();)
        {
            if (s[i] == U'\\' && i + 1 < s.size() && (s[i + 1] == U'$' || s[i + 1] == U'\\')) { r.text += s[i + 1]; i += 2; continue; }
            if (s[i] != U'$' || i + 1 == s.size()) { r.text += s[i++]; continue; }
            bool const braced = s[i + 1] == U'{';
            auto p = i + (braced ? 2 : 1);
            auto e = p;
            bool const number = e < s.size() && digit(s[e]);
            while (e < s.size() && (number ? digit(s[e]) && e - p < 4 : named(s[e]))) ++e;
            auto const name = std::u32string{ s.substr(p, e - p) };
            view fallback;
            if (braced)
            {
                auto const close = s.find(U'}', e);
                if (close == view::npos || (s[e] != U'}' && s[e] != U':')) { r.text += s[i++]; continue; }
                if (s[e] == U':') fallback = s.substr(e + 1, close - e - 1);
                e = close + 1;
            }
            if (name.empty()) { r.text += s[i++]; continue; }
            if (number)
            {
                auto const at = r.text.size();
                r.text += fallback;
                r.stops.push_back({ std::stoi(to_utf8(name)), { at, r.text.size() } });
            }
            else if (auto const v = aVariables.find(name); v != aVariables.end()) r.text += v->second;
            else r.text += fallback.empty() ? s.substr(i, e - i) : fallback;
            i = e;
        }
        if (std::none_of(r.stops.begin(), r.stops.end(), [](snippet_stop const& x) { return x.order == 0; })) r.stops.push_back({ 0, { r.text.size(), r.text.size() } });
        std::stable_sort(r.stops.begin(), r.stops.end(), [](snippet_stop const& a, snippet_stop const& b) { return (a.order == 0 ? 10000 : a.order) < (b.order == 0 ? 10000 : b.order); });
        return r;
    }

    std::optional<edit> autocorrect(view t, analysis const& aAnalysis, std::size_t p, char32_t aTyped, autocorrect_options const& aOptions)
    {
        for (auto const& s : aAnalysis.spans)
            if ((s.kind == span_kind::Code || s.kind == span_kind::CodeBlock || s.kind == span_kind::Math || s.kind == span_kind::FrontMatter || s.kind == span_kind::Comment || s.kind == span_kind::Rule || s.kind == span_kind::Table) && p > s.first && p <= s.last)
                return {};
        if (aOptions.quotes.size() == 4 && (aTyped == U'"' || aTyped == U'\''))
        {
            auto const c = aOptions.quotes[(aTyped == U'"' ? 0u : 2u) + (opens(t, p) ? 0u : 1u)];
            return edit{ p, p, std::u32string(1, c), { p + 1, p + 1 } };
        }
        if (!space(aTyped)) return {};
        // the longest that the text before ends with
        std::pair<std::u32string const, std::u32string> const* best = nullptr;
        for (auto const& r : aOptions.replacements)
            if (!r.first.empty() && t.substr(0, p).ends_with(r.first) && (best == nullptr || r.first.size() > best->first.size())) best = &r;
        if (best == nullptr) return {};
        auto const first = p - best->first.size();
        auto const lineStart = first == 0 ? 0 : (t.rfind(U'\n', first - 1) == view::npos ? 0 : t.rfind(U'\n', first - 1) + 1);
        // (dashes alone on a line are a rule, front matter or a table's)
        if (trimmed(t.substr(lineStart, first - lineStart)).empty() && best->first.find_first_not_of(U'-') == std::u32string::npos) return {};
        if ((aOptions.wholeWords || letter(best->first.front())) && first > 0 && !space(t[first - 1])) return {};
        auto const text = best->second + aTyped;
        return edit{ first, p, text, { first + text.size(), first + text.size() } };
    }
}
