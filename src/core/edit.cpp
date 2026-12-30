// FizzNib - editing commands
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/edit.hpp>

#include <algorithm>

namespace fizznib
{
    namespace
    {
        using view = std::u32string_view;
        std::size_t line_start(view t, std::size_t p) { if (p == 0) return 0; auto const n = t.rfind(U'\n', p - 1); return n == view::npos ? 0 : n + 1; }
        std::size_t line_end(view t, std::size_t p) { return std::min(t.find(U'\n', p), t.size()); }
        std::u32string number(std::size_t n) { std::u32string r; for (char c : std::to_string(n)) r += static_cast<char32_t>(c); return r; }

        template <typename F>
        edit each_line(view t, selection s, F f)
        {
            auto const first = line_start(t, s.first);
            // (a selection that ends at a line's start doesn't include that line)
            auto const last = line_end(t, s.last > s.first && t[s.last - 1] == U'\n' ? s.last - 1 : s.last);
            std::u32string r;
            for (auto p = first; p <= last;)
            {
                auto const e = line_end(t, p);
                r += f(t.substr(p, e - p));
                if (e < last) r += U'\n';
                p = e + 1;
            }
            auto const end = first + r.size();
            return { first, last, r, s.first == s.last ? selection{ end, end } : selection{ first, end } };
        }
    }

    edit toggle_inline(view t, selection s, view m)
    {
        auto const n = m.size();
        // a lone * must not take one from a ** for its own
        auto const marked = [&](std::size_t before, std::size_t after)
        {
            if (t.substr(before, n) != m || t.substr(after, n) != m) return false;
            if (n != 1) return true;
            auto run = std::size_t{ 0 };
            for (auto p = before + 1; p-- > 0 && t[p] == m[0];) ++run;
            return run != 2;
        };
        if (s.first >= n && s.last + n <= t.size() && marked(s.first - n, s.last))
            return { s.first - n, s.last + n, std::u32string{ t.substr(s.first, s.last - s.first) }, { s.first - n, s.last - n } };
        auto const inner = t.substr(s.first, s.last - s.first);
        return { s.first, s.last, std::u32string{ m } + std::u32string{ inner } + std::u32string{ m }, { s.first + n, s.last + n } };
    }

    edit set_heading(view t, selection s, int aLevel)
    {
        return each_line(t, s, [&](view line)
            {
                auto l = line;
                std::size_t n = 0;
                while (n < l.size() && l[n] == U'#') ++n;
                if (n >= 1 && n <= 6 && (n == l.size() || l[n] == U' ')) l.remove_prefix(std::min(n + 1, l.size()));
                return aLevel == 0 ? std::u32string{ l } : std::u32string(static_cast<std::size_t>(aLevel), U'#') + U' ' + std::u32string{ l };
            });
    }

    edit toggle_line_prefix(view t, selection s, view aPrefix)
    {
        auto const probe = each_line(t, s, [](view l) { return std::u32string{ l }; });
        bool all = true;
        for (std::size_t p = 0; p <= probe.text.size();)
        {
            auto const e = line_end(probe.text, p);
            all = all && view{ probe.text }.substr(p, e - p).starts_with(aPrefix);
            p = e + 1;
        }
        return each_line(t, s, [&](view l) { return all ? std::u32string{ l.substr(aPrefix.size()) } : std::u32string{ aPrefix } + std::u32string{ l }; });
    }

    edit insert_link(view t, selection s)
    {
        std::u32string const inner{ t.substr(s.first, s.last - s.first) };
        if (inner.starts_with(U"http://") || inner.starts_with(U"https://"))
            return { s.first, s.last, U"[](" + inner + U")", { s.first + 1, s.first + 1 } };
        auto const target = s.first + inner.size() + 3;
        return { s.first, s.last, U"[" + inner + U"]()", inner.empty() ? selection{ s.first + 1, s.first + 1 } : selection{ target, target } };
    }

    edit insert_footnote(view t, std::size_t aPosition)
    {
        std::size_t n = 1;
        while (t.find(U"[^" + number(n) + U"]") != view::npos) ++n;
        auto const mark = U"[^" + number(n) + U"]";
        std::u32string text = mark + std::u32string{ t.substr(aPosition) };
        while (!text.empty() && text.back() == U'\n') text.pop_back();
        text += U"\n\n" + mark + U": ";
        auto const end = aPosition + text.size();
        return { aPosition, t.size(), text + U"\n", { end, end } };
    }

    std::optional<edit> continue_list(view t, std::size_t aPosition)
    {
        auto const start = line_start(t, aPosition);
        auto const line = t.substr(start, line_end(t, aPosition) - start);
        std::size_t p = 0;
        while (p < line.size() && (line[p] == U' ' || line[p] == U'\t')) ++p;
        std::u32string next{ line.substr(0, p) };
        auto const rest = line.substr(p);
        std::size_t marker = 0;
        if (rest.starts_with(U"> ")) { marker = 2; next += U"> "; }
        else if (rest.size() >= 2 && (rest[0] == U'-' || rest[0] == U'*' || rest[0] == U'+') && rest[1] == U' ')
        {
            marker = 2;
            next += rest.substr(0, 2);
            if (auto const task = rest.substr(2, 4); task == U"[ ] " || task == U"[x] " || task == U"[X] ") { marker = 6; next += U"[ ] "; }
        }
        else
        {
            std::size_t d = 0, value = 0;
            while (d < rest.size() && d < 9 && rest[d] >= U'0' && rest[d] <= U'9') value = value * 10 + (rest[d++] - U'0');
            if (d == 0 || d + 1 >= rest.size() || (rest[d] != U'.' && rest[d] != U')') || rest[d + 1] != U' ') return {};
            marker = d + 2;
            next += number(value + 1) + rest[d] + U' ';
        }
        if (aPosition < start + p + marker) return {};
        if (rest.size() == marker) return edit{ start, start + line.size(), {}, { start, start } };
        auto const end = aPosition + 1 + next.size();
        return edit{ aPosition, aPosition, U"\n" + next, { end, end } };
    }

    std::u32string move_section(view t, std::vector<heading> const& h, std::size_t aHeading, std::size_t aBefore)
    {
        std::u32string const all{ t };
        if (aHeading >= h.size() || aBefore > h.size()) return all;
        auto next = aHeading + 1;
        while (next < h.size() && h[next].level > h[aHeading].level) ++next;
        if (aBefore >= aHeading && aBefore <= next) return all;
        auto const at = [&](std::size_t i) { return i < h.size() ? h[i].position : t.size(); };
        auto const first = at(aHeading), last = at(next), to = at(aBefore);
        std::u32string section{ t.substr(first, last - first) };
        auto rest = all;
        rest.erase(first, last - first);
        auto const where = to > first ? to - section.size() : to;
        // the last section may not end with a new line
        if (!section.empty() && section.back() != U'\n') section += U'\n';
        if (where == rest.size() && !rest.empty() && rest.back() != U'\n') section.insert(0, 1, U'\n');
        // where there was a blank line before the heading there still is before each, and none is left over at the end
        auto const blank = [](std::u32string const& x, std::size_t p) { return p < 2 || (x[p - 1] == U'\n' && x[p - 2] == U'\n'); };
        bool const spaced = first >= 2 ? blank(all, first) : (to >= 2 && to < all.size() && blank(all, to));
        rest.insert(where, section);
        if (spaced)
        {
            auto const end = where + section.size();
            if (end < rest.size() && !blank(rest, end)) rest.insert(end, 1, U'\n');
            auto const start = where + (section.front() == U'\n' ? 1 : 0);
            if (!blank(rest, start)) rest.insert(start, 1, U'\n');
            while (rest.ends_with(U"\n\n") && !all.ends_with(U"\n\n")) rest.pop_back();
        }
        return rest;
    }
}
