// FizzNib - Vim's and Emacs' keys, as functions of a text and a selection
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/keys.hpp>
#include <fizznib/core/search.hpp>

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <utility>
#include <vector>

namespace fizznib
{
    namespace
    {
        using view = std::u32string_view;

        bool space(char32_t c) { return c == U' ' || c == U'\t' || c == U'\n'; }
        int kind(char32_t c, bool aBig) // of character: words are runs of one kind
        {
            if (space(c)) return 0;
            if (aBig) return 1;
            return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == U'_' || c >= 0xC0 ? 1 : 2;
        }

        std::size_t line_start(view t, std::size_t p) { auto const n = p == 0 ? view::npos : t.rfind(U'\n', p - 1); return n == view::npos ? 0 : n + 1; }
        std::size_t line_end(view t, std::size_t p) { return std::min(t.find(U'\n', p), t.size()); }
        std::size_t first_letter(view t, std::size_t p) { auto s = line_start(t, p); while (s < t.size() && (t[s] == U' ' || t[s] == U'\t')) ++s; return s; }

        std::size_t word_forward(view t, std::size_t p, bool aBig)
        {
            if (p >= t.size()) return t.size();
            auto const k = kind(t[p], aBig);
            if (k != 0) while (p < t.size() && kind(t[p], aBig) == k) ++p;
            while (p < t.size() && space(t[p]))
            {
                if (t[p] == U'\n' && p + 1 < t.size() && t[p + 1] == U'\n') return p + 1; // (an empty line is a word)
                ++p;
            }
            return p;
        }
        std::size_t word_back(view t, std::size_t p, bool aBig)
        {
            while (p > 0 && space(t[p - 1])) --p;
            if (p == 0) return 0;
            auto const k = kind(t[p - 1], aBig);
            while (p > 0 && kind(t[p - 1], aBig) == k) --p;
            return p;
        }
        std::size_t word_end(view t, std::size_t p, bool aBig)
        {
            if (p + 1 >= t.size()) return t.empty() ? 0 : t.size() - 1;
            ++p;
            while (p < t.size() && space(t[p])) ++p;
            if (p >= t.size()) return t.size() - 1;
            auto const k = kind(t[p], aBig);
            while (p + 1 < t.size() && kind(t[p + 1], aBig) == k) ++p;
            return p;
        }

        std::optional<std::size_t> matching(view t, std::size_t p)
        {
            static view const open = U"([{<", close = U")]}>";
            auto const end = line_end(t, p);
            while (p < end && open.find(t[p]) == view::npos && close.find(t[p]) == view::npos) ++p;
            if (p >= end) return {};
            auto const o = open.find(t[p]);
            int depth = 0;
            if (o != view::npos)
            {
                for (auto i = p; i < t.size(); ++i) { if (t[i] == open[o]) ++depth; else if (t[i] == close[o] && --depth == 0) return i; }
                return {};
            }
            auto const c = close.find(t[p]);
            for (auto i = p + 1; i-- > 0;) { if (t[i] == close[c]) ++depth; else if (t[i] == open[c] && --depth == 0) return i; }
            return {};
        }
    }

    std::string vim_keys::status() const
    {
        static char const* const names[]{ "NORMAL", "INSERT", "VISUAL", "VISUAL LINE" };
        return names[static_cast<int>(iMode)] + (iKeys.empty() ? std::string{} : "  " + to_utf8(iKeys));
    }

    std::optional<std::size_t> vim_keys::motion(char32_t k, std::size_t n, bool aCounted, view t, std::size_t p, bool aOperator, bool& aLines, bool& aInclusive)
    {
        aLines = aInclusive = false;
        auto const start = line_start(t, p), end = line_end(t, p);
        auto const column = iColumn.value_or(p - start);
        switch (k)
        {
        case U'h': case static_cast<char32_t>(special_key::Backspace): return p - std::min(n, p - start);
        case U'l': case U' ': return std::min(p + n, aOperator ? end : std::max(start, end == start ? end : end - 1));
        case U'j': case U'k': case static_cast<char32_t>(special_key::Return):
        {
            aLines = true;
            auto s = start;
            for (std::size_t i = 0; i < n; ++i)
                if (k == U'k') { if (s == 0) break; s = line_start(t, s - 1); }
                else { auto const e = line_end(t, s); if (e == t.size()) break; s = e + 1; }
            if (s == start && aOperator) return {};
            if (k == static_cast<char32_t>(special_key::Return)) return first_letter(t, s);
            auto const e = line_end(t, s);
            iColumn = column;
            return std::min(s + column, e == s ? e : e - 1);
        }
        case U'0': return start;
        case U'^': return first_letter(t, p);
        case U'$': { auto s = start; for (std::size_t i = 1; i < n; ++i) { auto const e = line_end(t, s); if (e == t.size()) break; s = e + 1; } auto const e = line_end(t, s); aInclusive = true; return e == s ? e : e - 1; }
        case U'w': case U'W': { for (std::size_t i = 0; i < n; ++i) p = word_forward(t, p, k == U'W'); if (aOperator && p > start && n == 1 && p > end) p = end; return std::min(p, t.size()); }
        case U'b': case U'B': for (std::size_t i = 0; i < n; ++i) p = word_back(t, p, k == U'B'); return p;
        case U'e': case U'E': for (std::size_t i = 0; i < n; ++i) p = word_end(t, p, k == U'E'); aInclusive = true; return p;
        case U'G':
        {
            aLines = true;
            if (!aCounted) return first_letter(t, t.size());
            std::size_t s = 0;
            for (std::size_t i = 1; i < n; ++i) { auto const e = line_end(t, s); if (e == t.size()) break; s = e + 1; }
            return first_letter(t, s);
        }
        case U'}': for (std::size_t i = 0; i < n; ++i) { while (p < t.size() && line_end(t, p) == line_start(t, p) && p + 1 < t.size()) ++p; auto const e = t.find(U"\n\n", p); p = e == view::npos ? t.size() : e + 1; } return p;
        case U'{': for (std::size_t i = 0; i < n; ++i) { while (p > 0 && t[p - 1] == U'\n') --p; auto const e = p == 0 ? view::npos : t.rfind(U"\n\n", p - 1); p = e == view::npos ? 0 : e + 1; } return p;
        case U'%': { aInclusive = true; return matching(t, p); }
        case U'\n': case U';': case U',': // (the first: as soon as it's typed, when it may be the next character)
        {
            bool const again = k != U'\n';
            if (iFound == 0) return {};
            auto const was = iFindKind;
            auto const reversed = k == U',' ? (was == U'f' ? U'F' : was == U'F' ? U'f' : was == U't' ? U'T' : U't') : was;
            auto const to = [&]() -> std::optional<std::size_t>
            {
                bool const forward = reversed == U'f' || reversed == U't';
                auto q = p;
                for (std::size_t i = 0; i < n; ++i)
                {
                    if (forward) { auto const from = q + (again && reversed == U't' && q + 1 < end && t[q + 1] == iFound && i == 0 ? 2 : 1); q = from >= end ? view::npos : t.find(iFound, from); if (q == view::npos || q >= end) return {}; }
                    else { auto const from = again && reversed == U'T' && q > start && t[q - 1] == iFound && i == 0 ? q - 1 : q; if (from == start) return {}; q = t.rfind(iFound, from - 1); if (q == view::npos || q < start) return {}; }
                }
                return reversed == U't' ? q - 1 : reversed == U'T' ? q + 1 : q;
            }();
            aInclusive = reversed == U'f' || reversed == U't';
            return to;
        }
        default: return {};
        }
    }

    std::optional<vim_keys::range> vim_keys::object(char32_t aKind, char32_t k, view t, std::size_t p) const
    {
        bool const around = aKind == U'a';
        if (k == U'w' || k == U'W')
        {
            if (p >= t.size()) return {};
            bool const big = k == U'W';
            auto const c = kind(t[p], big);
            auto f = p, l = p;
            while (f > 0 && kind(t[f - 1], big) == c && t[f - 1] != U'\n') --f;
            while (l < t.size() && kind(t[l], big) == c && t[l] != U'\n') ++l;
            if (around) { auto const before = l; while (l < t.size() && (t[l] == U' ' || t[l] == U'\t')) ++l; if (l == before) while (f > 0 && (t[f - 1] == U' ' || t[f - 1] == U'\t')) --f; }
            return range{ f, l };
        }
        if (k == U'p')
        {
            auto f = line_start(t, p), l = line_end(t, p);
            while (f > 0 && line_start(t, f - 1) != f - 1) f = line_start(t, f - 1);
            while (l < t.size() && l + 1 < t.size() && t[l + 1] != U'\n') l = line_end(t, l + 1);
            if (around) while (l + 1 < t.size() && t[l + 1] == U'\n') ++l;
            return range{ f, l, true };
        }
        if (k == U'"' || k == U'\'' || k == U'`' || k == U'*' || k == U'_')
        {
            auto const start = line_start(t, p), end = line_end(t, p);
            std::optional<std::size_t> open;
            for (auto i = start; i < end; ++i)
                if (t[i] == k)
                {
                    if (!open) open = i;
                    else { if (p <= i) return around ? range{ *open, i + 1 } : range{ *open + 1, i }; open.reset(); }
                }
            return {};
        }
        static view const opens = U"([{<", closes = U")]}>";
        auto which = std::min(opens.find(k), closes.find(k));
        if (k == U'b') which = 0;
        if (k == U'B') which = 2;
        if (which == view::npos) return {};
        int depth = 0;
        for (auto i = std::min(p + 1, t.size()); i-- > 0;)
        {
            if (t[i] == closes[which] && i != p) ++depth;
            else if (t[i] == opens[which] && depth-- == 0)
                if (auto const m = matching(t, i)) return around ? range{ i, *m + 1 } : range{ i + 1, *m };
        }
        return {};
    }

    key_result vim_keys::operate(char32_t aOperator, range r, view t, std::size_t p)
    {
        key_result result{ true, {}, {}, key_action::None, {} };
        r.last = std::min(r.last, t.size());
        if (r.lines) { r.first = line_start(t, r.first); r.last = line_end(t, std::max(r.first, r.last)); }
        if (aOperator == U'>' || aOperator == U'<')
        {
            r.first = line_start(t, r.first);
            r.last = line_end(t, r.last > r.first && !r.lines && r.last > 0 ? r.last - 1 : r.last);
            std::u32string text;
            for (auto s = r.first; s <= r.last;)
            {
                auto const e = std::min(line_end(t, s), r.last);
                auto line = std::u32string{ t.substr(s, e - s) };
                if (aOperator == U'>') { if (!line.empty()) line.insert(0, U"    "); }
                else for (int i = 0; i < 4 && !line.empty() && (line[0] == U' ' || line[0] == U'\t'); ++i) { bool const tab = line[0] == U'\t'; line.erase(0, 1); if (tab) break; }
                text += line;
                if (e == r.last) break;
                text += U'\n';
                s = e + 1;
            }
            auto at = r.first;
            while (at - r.first < text.size() && (text[at - r.first] == U' ' || text[at - r.first] == U'\t')) ++at;
            result.change = edit{ r.first, r.last, text, { at, at } };
            return result;
        }
        iRegister = std::u32string{ t.substr(r.first, r.last - r.first) };
        iRegisterLines = r.lines;
        if (r.lines) iRegister += U'\n';
        result.copied = iRegister;
        if (aOperator == U'y')
        {
            auto const to = r.lines ? std::max(r.first, std::min(p, r.last)) : r.first;
            result.select = selection{ to, to };
        }
        else if (aOperator == U'c')
        {
            iMode = mode::Insert;
            if (r.lines) r.first = std::min(first_letter(t, r.first), r.last); // (it keeps its indent)
            result.change = edit{ r.first, r.last, {}, { r.first, r.first } };
        }
        else
        {
            auto first = r.first, last = r.last;
            if (r.lines) { if (last < t.size()) ++last; else if (first > 0) --first; }
            // where the caret goes in what's left: on a character of its line
            std::u32string const left = std::u32string{ t.substr(0, first) } + std::u32string{ t.substr(last) };
            auto at = std::min(first, left.size());
            if (r.lines) at = first_letter(left, line_start(left, last == t.size() && first < r.first && first > 0 ? first : at));
            else if (auto const s = line_start(left, at), e = line_end(left, at); at == e && e > s) --at;
            result.change = edit{ first, last, {}, { at, at } };
        }
        return result;
    }

    key_result vim_keys::press(char32_t k, bool aControl, view t, std::size_t aAnchor, std::size_t aCaret, std::u32string const& aClipboard)
    {
        auto result = run(k, aControl, t, aAnchor, std::min(aCaret, t.size()), aClipboard);
        if (k != U'j' && k != U'k') iColumn.reset();
        return result;
    }

    key_result vim_keys::run(char32_t k, bool aControl, view t, std::size_t aAnchor, std::size_t p, std::u32string const& aClipboard)
    {
        key_result done{ true, {}, {}, key_action::None, {} };
        auto const to = [&](std::size_t a) { auto r = done; r.select = selection{ a, a }; return r; };
        // in normal mode the caret is on a character, not after the last
        auto const on = [&](std::size_t a) { auto const s = line_start(t, a), e = line_end(t, a); return a == e && e > s ? e - 1 : a; };
        if (k == static_cast<char32_t>(special_key::Escape) || (aControl && (k == U'[' || k == U'c')))
        {
            bool const inserting = iMode == mode::Insert;
            iMode = mode::Normal;
            reset();
            return to(inserting && p > line_start(t, p) ? p - 1 : on(p));
        }
        if (iMode == mode::Insert) return {};
        if (aControl)
        {
            if (k == U'r') { reset(); auto r = done; r.action = key_action::Redo; return r; }
            if (k == U'd' || k == U'u' || k == U'f' || k == U'b')
            {
                bool lines, inclusive;
                auto const m = motion(k == U'd' || k == U'f' ? U'j' : U'k', k == U'd' || k == U'u' ? 15 : 30, true, t, p, false, lines, inclusive);
                reset();
                if (iMode == mode::Normal) return to(m.value_or(p));
                auto r = done; r.select = selection{ aAnchor, m.value_or(p) }; return r;
            }
            return {};
        }
        iKeys += k < 0xF0000 ? k : U'?';
        auto const visual = iMode == mode::Visual || iMode == mode::VisualLine;
        // a selection includes the character that the caret is on
        auto const select = [&](std::size_t aTo)
        {
            auto r = done;
            auto const a = iVisualAnchor;
            if (iMode == mode::VisualLine) r.select = aTo >= a ? selection{ line_start(t, a), line_end(t, aTo) } : selection{ line_end(t, a), line_start(t, aTo) };
            else r.select = aTo >= a ? selection{ a, std::min(aTo + 1, t.size()) } : selection{ std::min(a + 1, t.size()), aTo };
            return r;
        };
        auto const at = visual ? (p > aAnchor && p > 0 ? p - 1 : p) : p;
        auto const finish = [&](key_result r) { reset(); return r; };
        auto const repeats = [&](key_result r) { if (!iRepeating) iLastKeys = iKeys; return r; };

        // the rest of f, t, r, g, i and a
        if (iPrefix != 0)
        {
            auto const prefix = std::exchange(iPrefix, 0);
            auto const n = std::max<std::size_t>(iCount, 1) * std::max<std::size_t>(iOperatorCount, 1);
            if (prefix == U'r')
            {
                if (at + n > line_end(t, at) || k >= 0xF0000) return finish(done);
                auto r = done;
                r.change = edit{ at, at + n, std::u32string(n, k), { at + n - 1, at + n - 1 } };
                r = repeats(r);
                return finish(r);
            }
            std::optional<std::size_t> target;
            bool inclusive = false, lines = false;
            std::optional<range> found;
            if (prefix == U'g')
            {
                if (k == U'g') { auto const c = iCount != 0 || iOperatorCount != 0; target = c ? motion(U'G', n, true, t, at, iOperator != 0, lines, inclusive) : first_letter(t, 0); lines = true; }
                else return finish(done);
            }
            else if (prefix == U'i' || prefix == U'a') found = object(prefix, k, t, at);
            else
            {
                iFound = k;
                iFindKind = prefix;
                target = motion(U'\n', n, true, t, at, iOperator != 0, lines, inclusive);
            }
            if (found)
            {
                if (iOperator != 0) { auto const r = repeats(operate(iOperator, *found, t, p)); return finish(r); }
                iVisualAnchor = found->first;
                auto const r = select(found->last > found->first ? found->last - 1 : found->first);
                return finish(r);
            }
            if (!target) return finish(done);
            if (iOperator != 0)
            {
                range r{ std::min(at, *target), std::max(at, *target), lines };
                if (inclusive && !lines) ++r.last;
                auto const result = repeats(operate(iOperator, r, t, p));
                return finish(result);
            }
            return finish(visual ? select(*target) : to(on(*target)));
        }

        if ((k >= U'1' && k <= U'9') || (k == U'0' && iCount != 0)) { iCount = std::min<std::size_t>(iCount * 10 + (k - U'0'), 100000); return done; }
        auto const counted = iCount != 0 || iOperatorCount != 0;
        auto const n = std::max<std::size_t>(iCount, 1) * std::max<std::size_t>(iOperatorCount, 1);

        if (k == U'f' || k == U'F' || k == U't' || k == U'T' || k == U'g' || (k == U'r' && iOperator == 0) || ((k == U'i' || k == U'a') && (iOperator != 0 || visual))) { iPrefix = k; return done; }

        if (iOperator != 0)
        {
            if (k == iOperator) // dd, yy, cc, >>
            {
                auto last = at;
                for (std::size_t i = 1; i < n; ++i) { auto const e = line_end(t, last); if (e == t.size()) break; last = e + 1; }
                auto const r = repeats(operate(iOperator, { at, last, true }, t, p));
                return finish(r);
            }
            bool lines, inclusive;
            // (cw is ce, on a word)
            auto const which = iOperator == U'c' && (k == U'w' || k == U'W') && at < t.size() && !space(t[at]) ? (k == U'w' ? U'e' : U'E') : k;
            // ce on a word's last character stays there
            auto const from = which != k && at + 1 < t.size() && kind(t[at], k == U'W') != kind(t[at + 1], k == U'W') && n == 1 ? std::optional{ at } : motion(which, n, counted, t, at, true, lines, inclusive);
            if (which != k) { inclusive = true; lines = false; }
            if (!from) return finish(done);
            range r{ std::min(at, *from), std::max(at, *from), lines };
            if (inclusive && !lines && r.last < t.size() && line_end(t, r.last) != r.last) ++r.last;
            auto const result = repeats(operate(iOperator, r, t, p));
            return finish(result);
        }

        if (visual)
        {
            range const chosen{ std::min(aAnchor, p), std::max(aAnchor, p), iMode == mode::VisualLine };
            switch (k)
            {
            case U'v': case U'V':
            {
                auto const wanted = k == U'v' ? mode::Visual : mode::VisualLine;
                if (iMode == wanted) { iMode = mode::Normal; return finish(to(on(at))); }
                iMode = wanted;
                return finish(select(at));
            }
            case U'd': case U'x': case U'X': case U'c': case U's': case U'y': case U'>': case U'<':
            {
                iMode = mode::Normal;
                return finish(operate(k == U'x' || k == U'X' ? U'd' : k == U's' ? U'c' : k, chosen, t, chosen.first));
            }
            case U'o': { auto const a = iVisualAnchor; iVisualAnchor = at; return finish(select(a)); }
            case U'~': case U'u': case U'U':
            {
                iMode = mode::Normal;
                auto text = std::u32string{ t.substr(chosen.first, chosen.last - chosen.first) };
                for (auto& c : text)
                    if (c >= U'a' && c <= U'z' && k != U'u') c -= 32;
                    else if (c >= U'A' && c <= U'Z' && k != U'U') c += 32;
                auto r = done;
                r.change = edit{ chosen.first, chosen.last, text, { chosen.first, chosen.first } };
                return finish(r);
            }
            default: break;
            }
        }
        else
            switch (k)
            {
            case U'd': case U'c': case U'y': case U'>': case U'<': iOperator = k; iOperatorCount = std::exchange(iCount, 0); return done;
            case U'i': iMode = mode::Insert; return finish(to(p));
            case U'I': iMode = mode::Insert; return finish(to(first_letter(t, p)));
            case U'a': iMode = mode::Insert; return finish(to(std::min(p + 1, line_end(t, p))));
            case U'A': iMode = mode::Insert; return finish(to(line_end(t, p)));
            case U'o': case U'O':
            {
                iMode = mode::Insert;
                auto const s = line_start(t, p), e = line_end(t, p);
                auto const indent = std::u32string{ t.substr(s, first_letter(t, p) - s) };
                auto r = done;
                if (k == U'o') r.change = edit{ e, e, U"\n" + indent, { e + 1 + indent.size(), e + 1 + indent.size() } };
                else r.change = edit{ s, s, indent + U"\n", { s + indent.size(), s + indent.size() } };
                return finish(r);
            }
            case U'x': case U's': { auto const e = std::min(p + n, line_end(t, p)); if (e == p && k == U'x') return finish(done); auto const r = repeats(operate(k == U'x' ? U'd' : U'c', { p, e }, t, p)); return finish(r); }
            case U'X': { auto const s = p - std::min(n, p - line_start(t, p)); auto const r = repeats(operate(U'd', { s, p }, t, p)); return finish(r); }
            case U'D': case U'C': { auto const r = repeats(operate(k == U'D' ? U'd' : U'c', { p, line_end(t, p) }, t, p)); return finish(r); }
            case U'S': { auto const r = operate(U'c', { p, p, true }, t, p); return finish(r); }
            case U'Y': return finish(operate(U'y', { p, p, true }, t, p));
            case U'v': case U'V': iMode = k == U'v' ? mode::Visual : mode::VisualLine; iVisualAnchor = p; return finish(select(p));
            case U'p': case U'P':
            {
                // (what another program copied, if it's not what was copied here)
                auto const& text = aClipboard.empty() || aClipboard == iRegister ? iRegister : aClipboard;
                bool const lines = &text == &iRegister ? iRegisterLines : text.ends_with(U'\n');
                if (text.empty()) return finish(done);
                std::u32string all;
                for (std::size_t i = 0; i < std::min<std::size_t>(n, 1000); ++i) all += text;
                auto r = done;
                if (lines)
                {
                    if (k == U'P') { auto const s = line_start(t, p); r.change = edit{ s, s, all, { s, s } }; }
                    else if (auto const e = line_end(t, p); e < t.size()) r.change = edit{ e + 1, e + 1, all, { e + 1, e + 1 } };
                    else { all.pop_back(); r.change = edit{ e, e, U"\n" + all, { e + 1, e + 1 } }; }
                }
                else
                {
                    auto const where = k == U'P' ? p : std::min(p + 1, line_end(t, p));
                    r.change = edit{ where, where, all, { where + all.size() - 1, where + all.size() - 1 } };
                }
                r = repeats(r);
                return finish(r);
            }
            case U'J':
            {
                auto const e = line_end(t, p);
                if (e == t.size()) return finish(done);
                auto next = e + 1;
                while (next < t.size() && (t[next] == U' ' || t[next] == U'\t')) ++next;
                auto r = done;
                r.change = edit{ e, next, U" ", { e, e } };
                r = repeats(r);
                return finish(r);
            }
            case U'~':
            {
                auto const e = std::min(p + n, line_end(t, p));
                auto text = std::u32string{ t.substr(p, e - p) };
                for (auto& c : text) if (c >= U'a' && c <= U'z') c -= 32; else if (c >= U'A' && c <= U'Z') c += 32;
                auto r = done;
                auto const caret = e == line_end(t, p) && e > p ? e - 1 : e;
                r.change = edit{ p, e, text, { caret, caret } };
                r = repeats(r);
                return finish(r);
            }
            case U'u': { auto r = done; r.action = key_action::Undo; return finish(r); }
            case U'/': case U'?': { auto r = done; r.action = key_action::Find; return finish(r); }
            case U'n': case U'N': { auto r = done; r.action = k == U'n' ? key_action::FindNext : key_action::FindPrevious; return finish(r); }
            case U':': { auto r = done; r.action = key_action::Command; return finish(r); }
            case U'.':
            {
                if (iLastKeys.empty()) return finish(done);
                auto const keys = iLastKeys;
                reset();
                iRepeating = true;
                key_result r = done;
                for (auto c : keys) r = run(c, false, t, p, p, aClipboard);
                iRepeating = false;
                return finish(r);
            }
            default: break;
            }
        bool lines, inclusive;
        auto const m = motion(k, n, counted, t, at, visual, lines, inclusive);
        if (!m) return finish(done); // (nothing is typed in normal mode)
        return finish(visual ? select(std::min(*m, t.size())) : to(on(std::min(*m, t.size()))));
    }

    key_result vim_keys::command(std::string const& aCommand, view t, std::size_t aCaret)
    {
        key_result r{ true, {}, {}, key_action::None, {} };
        auto c = trim(aCommand);
        if (c.starts_with(':')) c.erase(0, 1);
        if (c == "w" || c == "wa") r.action = key_action::Save;
        else if (c == "q" || c == "wq" || c == "x" || c == "q!") r.action = key_action::Close; // (closing saves)
        else if (!c.empty() && c.find_first_not_of("0123456789") == std::string::npos && c.size() < 8)
        {
            std::size_t s = 0;
            for (auto i = std::stoul(c); i > 1; --i) { auto const e = line_end(t, s); if (e == t.size()) break; s = e + 1; }
            r.select = selection{ s, s };
        }
        else if (c == "$") { auto const s = line_start(t, t.size()); r.select = selection{ s, s }; }
        else if (bool const all = c.starts_with('%'); c.size() > (all ? 3u : 2u) && c[all ? 1 : 0] == 's' && !std::isalnum(static_cast<unsigned char>(c[all ? 2 : 1])))
        {
            auto const mark = c[all ? 2 : 1];
            std::vector<std::string> parts(1);
            for (std::size_t i = all ? 3 : 2; i < c.size(); ++i)
                if (c[i] == '\\' && i + 1 < c.size() && c[i + 1] == mark) parts.back() += c[++i];
                else if (c[i] == mark) parts.emplace_back();
                else parts.back() += c[i];
            if (parts.size() < 2 || parts[0].empty()) throw std::runtime_error{ "It should be s/what/with/" };
            bool const every = parts.size() > 2 && parts[2].find('g') != std::string::npos;
            find_options const o{ parts.size() <= 2 || parts[2].find('i') == std::string::npos, true, false };
            auto const first = all ? 0 : line_start(t, aCaret), last = all ? t.size() : line_end(t, aCaret);
            auto const text = t.substr(first, last - first);
            auto const what = to_utf32(parts[0]), with = to_utf32(parts[1]);
            std::u32string result;
            std::size_t from = 0, line = view::npos;
            for (auto const& [f, l] : find_all(text, what, o))
            {
                auto const s = line_start(text, f);
                if (!every && s == line) continue; // (only the first on each line)
                line = s;
                result.append(text.substr(from, f - from)).append(replacement(text.substr(f, l - f), what, with, o));
                from = l;
            }
            if (from == 0) throw std::runtime_error{ "Not found: " + parts[0] };
            result.append(text.substr(from));
            auto const at = std::min(aCaret, first + result.size());
            r.change = edit{ first, last, result, { at, at } };
        }
        else throw std::runtime_error{ "There's no such command as :" + c };
        return r;
    }

    key_result emacs_keys::press(char32_t k, bool aControl, bool aAlt, view t, std::size_t aAnchor, std::size_t p)
    {
        key_result r{ true, {}, {}, key_action::None, {} };
        auto const killing = std::exchange(iKilling, false);
        auto const go = [&](std::size_t aTo) { r.select = iMark ? selection{ aAnchor, aTo } : selection{ aTo, aTo }; return r; };
        auto const kill = [&](std::size_t f, std::size_t l, bool aBack)
        {
            if (f == l) return r;
            auto const text = std::u32string{ t.substr(f, l - f) };
            if (!killing) iKilled = text; else if (aBack) iKilled = text + iKilled; else iKilled += text;
            iKilling = true;
            iMark = false;
            r.copied = iKilled;
            r.change = edit{ f, l, {}, { f, f } };
            return r;
        };
        auto const start = line_start(t, p), end = line_end(t, p);
        if (aControl && !aAlt)
            switch (k)
            {
            case U'a': return go(start);
            case U'e': return go(end);
            case U'f': return go(std::min(p + 1, t.size()));
            case U'b': return go(p == 0 ? 0 : p - 1);
            case U'n': { if (end == t.size()) return go(end); auto const e = line_end(t, end + 1); return go(std::min(end + 1 + (p - start), e)); }
            case U'p': { if (start == 0) return go(0); auto const s = line_start(t, start - 1); return go(std::min(s + (p - start), start - 1)); }
            case U'd': if (p < t.size()) r.change = edit{ p, p + 1, {}, { p, p } }; iMark = false; return r;
            case U'k': return kill(p, p == end && end < t.size() ? end + 1 : end, false);
            case U'w': return kill(std::min(aAnchor, p), std::max(aAnchor, p), false);
            case U'y': if (!iKilled.empty()) r.change = edit{ std::min(aAnchor, p), std::max(aAnchor, p), iKilled, { std::min(aAnchor, p) + iKilled.size(), std::min(aAnchor, p) + iKilled.size() } }; iMark = false; return r;
            case U't':
            {
                auto const q = p == end && p > start ? p - 1 : p;
                if (q == start || q >= t.size()) return r;
                r.change = edit{ q - 1, q + 1, { t[q], t[q - 1] }, { q + 1, q + 1 } };
                return r;
            }
            case U' ': iMark = true; r.select = selection{ p, p }; return r;
            case U'g': iMark = false; r.select = selection{ p, p }; return r;
            case U's': r.action = key_action::Find; return r;
            case U'/': r.action = key_action::Undo; return r;
            default: break;
            }
        if (aAlt && !aControl)
            switch (k)
            {
            case U'f': { auto q = p; while (q < t.size() && kind(t[q], false) != 1) ++q; while (q < t.size() && kind(t[q], false) == 1) ++q; return go(q); }
            case U'b': { auto q = p; while (q > 0 && kind(t[q - 1], false) != 1) --q; while (q > 0 && kind(t[q - 1], false) == 1) --q; return go(q); }
            case U'd': { auto q = p; while (q < t.size() && kind(t[q], false) != 1) ++q; while (q < t.size() && kind(t[q], false) == 1) ++q; return kill(p, q, false); }
            case U'w': if (aAnchor != p) { iKilled = std::u32string{ t.substr(std::min(aAnchor, p), std::max(aAnchor, p) - std::min(aAnchor, p)) }; r.copied = iKilled; } iMark = false; r.select = selection{ p, p }; return r;
            case U'<': return go(0);
            case U'>': return go(t.size());
            default: break;
            }
        r.handled = false;
        iMark = iMark && k == 0;
        return r;
    }
}
