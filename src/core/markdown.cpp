// FizzNib - Markdown analysis
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/markdown.hpp>

#include <algorithm>
#include <optional>
#include <set>

namespace fizznib
{
    namespace
    {
        using view = std::u32string_view;
        constexpr auto npos = view::npos;

        bool space(char32_t c) { return c == U' ' || c == U'\t' || c == U'\r' || c == U'\n' || c == 0xA0 || c == 0x3000; }
        bool digit(char32_t c) { return c >= U'0' && c <= U'9'; }
        bool alpha(char32_t c) { return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c <= 0x206F) && !(c >= 0x3000 && c <= 0x303F)); }
        bool word(char32_t c) { return alpha(c) || digit(c) || c == U'_'; }
        // scripts written without spaces: each character counts as a word
        bool ideograph(char32_t c) { return (c >= 0x3040 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x9FFF) || (c >= 0x20000 && c <= 0x2FA1F); }

        view trimmed(view v)
        {
            while (!v.empty() && space(v.front())) v.remove_prefix(1);
            while (!v.empty() && space(v.back())) v.remove_suffix(1);
            return v;
        }

        std::string unquoted(view v)
        {
            v = trimmed(v);
            if (v.size() >= 2 && (v.front() == U'"' || v.front() == U'\'') && v.back() == v.front())
                v = v.substr(1, v.size() - 2);
            return to_utf8(v);
        }

        class analyser
        {
        public:
            analyser(view aText) : iText{ aText } {}
            analysis run()
            {
                std::size_t pos = front_matter();
                char32_t fence = 0;
                std::size_t fenceLength = 0;
                std::size_t fenceStart = 0;
                bool math = false;
                std::size_t mathStart = 0;
                while (pos < iText.size())
                {
                    auto const eol = std::min(iText.find(U'\n', pos), iText.size());
                    auto const line = iText.substr(pos, eol - pos);
                    auto const t = trimmed(line);
                    auto const run_ = [&](char32_t c) { std::size_t n = 0; while (n < t.size() && t[n] == c) ++n; return n; };
                    if (fence != 0)
                    {
                        if (auto const n = run_(fence); n >= fenceLength && n == t.size())
                        {
                            add(fenceStart, eol, span_kind::CodeBlock);
                            fence = 0;
                        }
                    }
                    else if (math)
                    {
                        if (t.ends_with(U"$$"))
                        {
                            add(mathStart, eol, span_kind::Math);
                            math = false;
                        }
                    }
                    else if (run_(U'`') >= 3 && t.find(U'`', run_(U'`')) == npos)
                        fence = U'`', fenceLength = run_(U'`'), fenceStart = pos;
                    else if (run_(U'~') >= 3)
                        fence = U'~', fenceLength = run_(U'~'), fenceStart = pos;
                    else if (t == U"$$" || (t.starts_with(U"$$") && t.find(U"$$", 2) == npos))
                        math = true, mathStart = pos;
                    else
                        block(pos, eol);
                    pos = eol + 1;
                }
                if (fence != 0) add(fenceStart, iText.size(), span_kind::CodeBlock);
                if (math) add(mathStart, iText.size(), span_kind::Math);
                count();
                iResult.tags.assign(iTags.begin(), iTags.end());
                if (iResult.title.empty())
                    for (auto const& h : iResult.headings)
                        if (h.level == 1) { iResult.title = h.text; break; }
                return std::move(iResult);
            }
        private:
            void add(std::size_t aFirst, std::size_t aLast, span_kind aKind)
            {
                if (aLast > aFirst) iResult.spans.push_back({ aFirst, aLast, aKind });
            }
            std::size_t front_matter()
            {
                auto line_at = [&](std::size_t p) { auto const e = std::min(iText.find(U'\n', p), iText.size()); return std::pair{ iText.substr(p, e - p), e }; };
                auto [first, eol] = line_at(0);
                if (first.empty() || trimmed(first) != U"---" || eol == iText.size())
                    return 0;
                auto end = npos;
                for (auto p = eol + 1; p < iText.size();)
                {
                    auto [l, e] = line_at(p);
                    if (trimmed(l) == U"---" || trimmed(l) == U"...") { end = e; break; }
                    p = e + 1;
                }
                if (end == npos)
                    return 0;
                bool list = false;
                for (auto p = eol + 1; p < end;)
                {
                    auto [l, e] = line_at(p);
                    p = e + 1;
                    auto const t = trimmed(l);
                    if (list && t.starts_with(U"- ")) { tag(unquoted(t.substr(2))); continue; }
                    list = false;
                    auto const colon = t.find(U':');
                    if (colon == npos || (!l.empty() && space(l.front()))) continue;
                    auto const key = to_lower(to_utf8(t.substr(0, colon)));
                    auto value = trimmed(t.substr(colon + 1));
                    if (key == "title")
                        iResult.title = unquoted(value);
                    else if (key == "keywords" || key == "tags")
                    {
                        list = value.empty();
                        if (value.starts_with(U'[') && value.ends_with(U']') && value.size() >= 2) value = value.substr(1, value.size() - 2);
                        while (!value.empty())
                        {
                            auto const comma = std::min(value.find(U','), value.size());
                            tag(unquoted(value.substr(0, comma)));
                            value.remove_prefix(std::min(comma + 1, value.size()));
                        }
                    }
                }
                add(0, end, span_kind::FrontMatter);
                iBody = end;
                return end + 1;
            }
            void tag(std::string const& aTag)
            {
                auto t = to_lower(aTag);
                if (t.starts_with('#')) t.erase(0, 1);
                if (!t.empty()) iTags.insert(t);
            }
            void block(std::size_t aFirst, std::size_t aLast)
            {
                auto pos = aFirst;
                auto const skip = [&] { while (pos < aLast && (iText[pos] == U' ' || iText[pos] == U'\t')) ++pos; };
                skip();
                if (pos == aLast) return;
                auto const indent = pos - aFirst;
                auto const rest = iText.substr(pos, aLast - pos);
                // ATX heading
                std::size_t level = 0;
                while (level < rest.size() && rest[level] == U'#') ++level;
                if (indent <= 3 && level >= 1 && level <= 6 && (level == rest.size() || space(rest[level])))
                {
                    auto text = trimmed(rest.substr(level));
                    auto closing = text;
                    while (!closing.empty() && closing.back() == U'#') closing.remove_suffix(1);
                    if (closing.empty() || space(closing.back())) text = trimmed(closing);
                    iResult.headings.push_back({ static_cast<int>(level), to_utf8(text), aFirst });
                    add(aFirst, aLast, static_cast<span_kind>(static_cast<int>(span_kind::Heading1) + static_cast<int>(level) - 1));
                    add(pos, pos + level, span_kind::Markup);
                    inlines(pos + level, aLast);
                    return;
                }
                // thematic break
                if (auto const c = rest.front(); c == U'-' || c == U'*' || c == U'_')
                {
                    std::size_t n = 0;
                    if (std::all_of(rest.begin(), rest.end(), [&](char32_t x) { n += (x == c); return x == c || space(x); }) && n >= 3)
                    {
                        add(aFirst, aLast, span_kind::Rule);
                        return;
                    }
                }
                if (rest.front() == U'>')
                {
                    add(aFirst, aLast, span_kind::Quote);
                    while (pos < aLast && (iText[pos] == U'>' || iText[pos] == U' ')) ++pos;
                    inlines(pos, aLast);
                    return;
                }
                if (rest.front() == U'|')
                    add(aFirst, aLast, span_kind::Table);
                // list item
                std::size_t marker = 0;
                if (rest.size() >= 2 && (rest[0] == U'-' || rest[0] == U'*' || rest[0] == U'+') && space(rest[1]))
                    marker = 1;
                else
                {
                    while (marker < rest.size() && digit(rest[marker])) ++marker;
                    if (marker > 0 && marker < 10 && marker + 1 < rest.size() && (rest[marker] == U'.' || rest[marker] == U')') && space(rest[marker + 1])) ++marker;
                    else marker = 0;
                }
                if (marker != 0)
                {
                    auto const after = trimmed(rest.substr(marker));
                    if (after.size() >= 3 && after[0] == U'[' && after[2] == U']' && (after[1] == U' ' || after[1] == U'x' || after[1] == U'X'))
                        marker = static_cast<std::size_t>(after.data() - rest.data()) + 3;
                    add(pos, pos + marker, span_kind::ListMarker);
                    pos += marker;
                }
                else if (indent >= 4 && (aFirst == 0 || blank_before(aFirst)))
                {
                    add(aFirst, aLast, span_kind::CodeBlock);
                    return;
                }
                inlines(pos, aLast);
            }
            bool blank_before(std::size_t aLineStart) const
            {
                if (aLineStart < 2) return true;
                auto const previous = iText.rfind(U'\n', aLineStart - 2);
                auto const start = previous == npos ? 0 : previous + 1;
                return trimmed(iText.substr(start, aLineStart - 1 - start)).empty();
            }
            std::optional<std::size_t> find(view aWhat, std::size_t aFrom, std::size_t aLast) const
            {
                auto const p = iText.substr(0, aLast).find(aWhat, aFrom);
                return p == npos ? std::nullopt : std::optional{ p };
            }
            void cite(std::size_t& aPos, std::size_t aLast)
            {
                auto e = aPos + 1;
                while (e < aLast && (word(iText[e]) || view{ U":.#$%&-+?<>~/" }.find(iText[e]) != npos)) ++e;
                while (e > aPos + 1 && !word(iText[e - 1])) --e;
                auto const key = to_utf8(iText.substr(aPos + 1, e - aPos - 1));
                if (std::find(iResult.citations.begin(), iResult.citations.end(), key) == iResult.citations.end())
                    iResult.citations.push_back(key);
                add(aPos, e, span_kind::Citation);
                aPos = e;
            }
            void inlines(std::size_t aFirst, std::size_t aLast)
            {
                auto const at = [&](std::size_t p) { return p < aLast ? iText[p] : U'\0'; };
                for (auto pos = aFirst; pos < aLast;)
                {
                    auto const c = iText[pos];
                    auto const before = pos > aFirst ? iText[pos - 1] : U' ';
                    if (c == U'\\') { pos += 2; continue; }
                    if (c == U'`')
                    {
                        auto n = pos;
                        while (at(n) == U'`') ++n;
                        std::u32string const ticks(n - pos, U'`');
                        auto e = find(ticks, n, aLast);
                        while (e && at(*e + ticks.size()) == U'`')
                        {
                            auto q = *e;
                            while (at(q) == U'`') ++q;
                            e = find(ticks, q, aLast);
                        }
                        if (e) { add(pos, *e + ticks.size(), span_kind::Code); pos = *e + ticks.size(); }
                        else pos = n;
                        continue;
                    }
                    if (c == U'<' && iText.substr(pos, 4) == U"<!--")
                    {
                        auto const e = find(U"-->", pos + 4, aLast);
                        auto const end = e ? *e + 3 : aLast;
                        add(pos, end, span_kind::Comment);
                        pos = end;
                        continue;
                    }
                    if (c == U'$' && at(pos + 1) != U'\0' && !space(at(pos + 1)))
                    {
                        auto const wide = at(pos + 1) == U'$';
                        auto const e = find(wide ? U"$$" : U"$", pos + (wide ? 2 : 1), aLast);
                        // (as Pandoc: no space before the closing $ and no digit after it, so that prices aren't math)
                        if (e && *e > pos + 1 && !space(iText[*e - 1]) && !digit(at(*e + 1)))
                        {
                            auto const end = *e + (wide ? 2 : 1);
                            add(pos, end, span_kind::Math);
                            pos = end;
                            continue;
                        }
                    }
                    if (c == U'[' && at(pos + 1) == U'[')
                    {
                        if (auto const e = find(U"]]", pos + 2, aLast); e && *e > pos + 2)
                        {
                            auto target = iText.substr(pos + 2, *e - pos - 2);
                            target = target.substr(0, target.find(U'|'));
                            iResult.wikiLinks.push_back({ to_utf8(trimmed(target)), pos, *e + 2 });
                            add(pos, *e + 2, span_kind::WikiLink);
                            pos = *e + 2;
                            continue;
                        }
                    }
                    if (c == U'[' && at(pos + 1) == U'^')
                    {
                        if (auto const e = find(U"]", pos + 2, aLast))
                        {
                            add(pos, *e + 1, span_kind::Footnote);
                            pos = *e + 1;
                            continue;
                        }
                    }
                    if (c == U'[')
                    {
                        if (auto const e = find(U"](", pos + 1, aLast); e && iText.substr(pos + 1, *e - pos - 1).find(U'[') == npos)
                        {
                            auto depth = 1;
                            auto q = *e + 2;
                            for (; q < aLast && depth > 0; ++q)
                                depth += iText[q] == U'(' ? 1 : iText[q] == U')' ? -1 : 0;
                            if (depth == 0)
                            {
                                auto const start = before == U'!' ? pos - 1 : pos;
                                auto target = trimmed(iText.substr(*e + 2, q - 1 - *e - 2));
                                target = target.substr(0, target.find(U" \""));
                                if (target.size() > 1 && target.front() == U'<' && target.find(U'>') != npos) target = target.substr(1, target.find(U'>') - 1);
                                iResult.links.push_back({ to_utf8(target), start, q });
                                add(start, q, span_kind::Link);
                                pos = q;
                                continue;
                            }
                        }
                    }
                    if (c == U'h' && !word(before) && (iText.substr(pos, 7) == U"http://" || iText.substr(pos, 8) == U"https://"))
                    {
                        auto e = pos;
                        while (e < aLast && !space(iText[e]) && iText[e] != U'>' && iText[e] != U')') ++e;
                        while (e > pos && view{ U".,;:!?" }.find(iText[e - 1]) != npos) --e;
                        iResult.links.push_back({ to_utf8(iText.substr(pos, e - pos)), pos, e });
                        add(pos, e, span_kind::Link);
                        pos = e;
                        continue;
                    }
                    if (c == U'#' && !word(before) && before != U'#' && before != U'&')
                    {
                        auto e = pos + 1;
                        while (e < aLast && (word(iText[e]) || iText[e] == U'-' || iText[e] == U'/')) ++e;
                        auto const body = iText.substr(pos + 1, e - pos - 1);
                        if (std::any_of(body.begin(), body.end(), alpha))
                        {
                            tag(to_utf8(body));
                            add(pos, e, span_kind::Tag);
                            pos = e;
                            continue;
                        }
                    }
                    if (c == U'@' && !word(before) && word(at(pos + 1)))
                    {
                        cite(pos, aLast);
                        continue;
                    }
                    if (c == U'*' || c == U'_')
                    {
                        std::size_t n = 1;
                        while (n < 3 && at(pos + n) == c) ++n;
                        if (!space(at(pos + n)) && at(pos + n) != U'\0' && (c == U'*' || !word(before)))
                        {
                            std::u32string const mark(n, c);
                            auto e = find(mark, pos + n + 1, aLast);
                            while (e && (space(iText[*e - 1]) || (n < 3 && (at(*e + n) == c || iText[*e - 1] == c)) || (c == U'_' && word(at(*e + n)))))
                                e = find(mark, *e + 1, aLast);
                            if (e)
                            {
                                add(pos, *e + n, n == 1 ? span_kind::Emphasis : n == 2 ? span_kind::Strong : span_kind::StrongEmphasis);
                                add(pos, pos + n, span_kind::Markup);
                                add(*e, *e + n, span_kind::Markup);
                            }
                        }
                        pos += n;
                        continue;
                    }
                    if ((c == U'~' || c == U'=') && at(pos + 1) == c && !space(at(pos + 2)))
                    {
                        std::u32string const mark(2, c);
                        if (auto const e = find(mark, pos + 3, aLast))
                        {
                            add(pos, *e + 2, c == U'~' ? span_kind::Strikethrough : span_kind::Highlight);
                            add(pos, pos + 2, span_kind::Markup);
                            add(*e, *e + 2, span_kind::Markup);
                        }
                        pos += 2;
                        continue;
                    }
                    ++pos;
                }
            }
            void count()
            {
                auto& s = iResult.stats;
                auto const body = iText.substr(std::min(iBody, iText.size()));
                bool in = false;
                for (std::size_t i = 0; i < body.size(); ++i)
                {
                    auto const c = body[i];
                    if (c != U'\n' && c != U'\r') ++s.characters;
                    if (!space(c)) ++s.charactersWithoutSpaces;
                    if (ideograph(c)) { ++s.words; in = false; continue; }
                    bool const joins = (c == U'\'' || c == 0x2019 || c == U'-') && in && i + 1 < body.size() && word(body[i + 1]);
                    bool const w = word(c) || joins;
                    if (w && !in) ++s.words;
                    in = w;
                }
                s.lines = iText.empty() ? 0 : static_cast<std::size_t>(std::count(iText.begin(), iText.end(), U'\n')) + 1;
            }
        private:
            view iText;
            std::size_t iBody = 0;
            std::set<std::string> iTags;
            analysis iResult;
        };
    }

    std::u32string to_utf32(std::string_view s)
    {
        std::u32string result;
        result.reserve(s.size());
        for (std::size_t i = 0; i < s.size();)
        {
            auto const b = static_cast<unsigned char>(s[i]);
            std::size_t const n = b < 0x80 ? 1 : (b >= 0xC2 && b < 0xE0) ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b >= 0xF0 && b < 0xF5) ? 4 : 0;
            char32_t c = n == 1 ? b : n == 2 ? b & 0x1F : n == 3 ? b & 0x0F : b & 0x07;
            bool ok = n != 0 && i + n <= s.size();
            for (std::size_t k = 1; ok && k < n; ++k)
            {
                auto const x = static_cast<unsigned char>(s[i + k]);
                ok = (x & 0xC0) == 0x80;
                c = (c << 6) | (x & 0x3F);
            }
            ok = ok && !(n == 3 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) && !(n == 4 && (c < 0x10000 || c > 0x10FFFF));
            result.push_back(ok ? c : char32_t{ 0xFFFD });
            i += ok ? n : 1;
        }
        return result;
    }

    std::string to_utf8(std::u32string_view aText)
    {
        std::string r;
        r.reserve(aText.size());
        for (auto c : aText)
        {
            if (c < 0x80) r += static_cast<char>(c);
            else if (c < 0x800) { r += static_cast<char>(0xC0 | (c >> 6)); r += static_cast<char>(0x80 | (c & 0x3F)); }
            else if (c < 0x10000) { r += static_cast<char>(0xE0 | (c >> 12)); r += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); r += static_cast<char>(0x80 | (c & 0x3F)); }
            else { r += static_cast<char>(0xF0 | (c >> 18)); r += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); r += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); r += static_cast<char>(0x80 | (c & 0x3F)); }
        }
        return r;
    }

    std::string to_lower(std::string_view aText)
    {
        auto t = to_utf32(aText);
        for (auto& c : t)
            if ((c >= U'A' && c <= U'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) c += 32;
            else if (c >= 0x400 && c <= 0x40F) c += 80;
        return to_utf8(t);
    }

    std::string trim(std::string_view aText)
    {
        auto const f = aText.find_first_not_of(" \t\r\n");
        return f == std::string_view::npos ? std::string{} : std::string{ aText.substr(f, aText.find_last_not_of(" \t\r\n") - f + 1) };
    }

    analysis analyse(std::u32string_view aText) { return analyser{ aText }.run(); }
}
