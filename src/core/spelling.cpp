// FizzNib - spelling and autocompletion
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/assist.hpp>
#include <fizznib/core/spelling.hpp>

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace fizznib
{
    namespace
    {
        using view = std::u32string_view;
        bool letter(char32_t c) { return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= 0xC0 && c < 0x2000 && c != 0xD7 && c != 0xF7); }
        std::u32string lowered(view t) { return to_utf32(to_lower(to_utf8(t))); }
        std::string from_latin1(std::string_view s) { std::u32string r; for (unsigned char c : s) r += c; return to_utf8(r); }
    }

    void dictionary::load(fs::path const& aAff, fs::path const& aDic)
    {
        auto aff = read_file(aAff), dic = read_file(aDic);
        if (!aff || !dic) throw std::runtime_error{ "Could not read the dictionary " + path_to_utf8(aDic) };
        if (aff->find("SET UTF-8") == std::string::npos)
        {
            if (aff->find("SET ISO8859-1") == std::string::npos && aff->find("SET ") != std::string::npos) throw std::runtime_error{ "The dictionary " + path_to_utf8(aDic) + " is not UTF-8 or Latin-1" };
            aff = from_latin1(*aff);
            dic = from_latin1(*dic);
        }
        parse(*aff, *dic);
    }

    dictionary::flags dictionary::parse_flags(std::string_view aText) const
    {
        if (iFlagType == flag_type::Character) return to_utf32(aText);
        flags r;
        if (iFlagType == flag_type::Long)
            for (std::size_t i = 0; i + 1 < aText.size(); i += 2) r += static_cast<char32_t>(static_cast<unsigned char>(aText[i]) << 8 | static_cast<unsigned char>(aText[i + 1]));
        else
            for (std::size_t i = 0; i < aText.size();)
            {
                char32_t n = 0;
                while (i < aText.size() && aText[i] >= '0' && aText[i] <= '9') n = n * 10 + static_cast<char32_t>(aText[i++] - '0');
                r += n;
                ++i;
            }
        return r;
    }

    void dictionary::parse(std::string_view aAff, std::string_view aDic)
    {
        std::istringstream aff{ std::string{ aAff } };
        std::vector<flags> aliases;
        std::map<std::string, bool> cross;
        auto const one = [&](std::string const& s) { auto const f = parse_flags(s); return f.empty() ? U'\0' : f[0]; };
        auto const with_flags = [&](std::string const& s) { auto const n = std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }) && !s.empty() ? std::stoul(s.substr(0, 9)) : 0; return !aliases.empty() && n > 0 && n <= aliases.size() ? aliases[n - 1] : parse_flags(s); };
        for (std::string line; std::getline(aff, line);)
        {
            std::istringstream in{ line };
            std::string what, a, b, c, d;
            in >> what >> a >> b >> c >> d;
            if (what == "FLAG") iFlagType = a == "long" ? flag_type::Long : a == "num" ? flag_type::Number : flag_type::Character;
            else if (what == "TRY") iTry = to_utf32(a);
            else if (what == "FORBIDDENWORD") iForbidden = one(a);
            else if (what == "NEEDAFFIX") iNeedAffix = one(a);
            else if (what == "ONLYINCOMPOUND") iCompoundOnly = one(a);
            else if (what == "AF" && b.empty()) { if (!aliases.empty() || a.find_first_not_of("0123456789") != std::string::npos) aliases.push_back(parse_flags(a)); else aliases.reserve(1); }
            else if (what == "REP" && !b.empty()) iReplacements.emplace_back(to_utf32(a), to_utf32(b));
            else if (what == "PFX" || what == "SFX")
            {
                if (d.empty() && !cross.contains(what + a)) { cross[what + a] = b == "Y"; continue; } // (the header: flag, cross product, count)
                affix x;
                x.flag = one(a);
                x.cross = cross[what + a];
                x.strip = b == "0" ? std::u32string{} : to_utf32(b);
                auto added = c.substr(0, c.find('/'));
                x.add = added == "0" ? std::u32string{} : to_utf32(added);
                auto const condition = to_utf32(d.empty() ? "." : d);
                for (std::size_t i = 0; i < condition.size(); ++i)
                    if (condition[i] == U'[')
                    {
                        auto const e = std::min(condition.find(U']', i), condition.size());
                        auto set = condition.substr(i + 1, e - i - 1);
                        bool const negated = set.starts_with(U'^');
                        if (negated) set.erase(0, 1);
                        x.condition.emplace_back(!negated, set);
                        i = e;
                    }
                    else if (condition[i] == U'.') { if (condition.size() > 1) x.condition.emplace_back(false, std::u32string{}); }
                    else x.condition.emplace_back(true, condition.substr(i, 1));
                auto& longest = what == "PFX" ? iLongestPrefix : iLongestSuffix;
                longest = std::max(longest, x.add.size());
                (what == "PFX" ? iPrefixes : iSuffixes)[x.add].push_back(std::move(x));
            }
        }
        std::istringstream dic{ std::string{ aDic } };
        std::string line;
        std::getline(dic, line); // (how many there are)
        while (std::getline(dic, line))
        {
            line = trim(line.substr(0, line.find('\t')));
            std::size_t slash = 0;
            while ((slash = line.find('/', slash)) != std::string::npos && slash > 0 && line[slash - 1] == '\\') ++slash;
            auto const word = line.substr(0, slash);
            auto const flagged = slash == std::string::npos ? std::string{} : line.substr(slash + 1, line.find(' ', slash) - slash - 1);
            if (!word.empty()) iStems[to_utf32(word)] += with_flags(flagged);
        }
    }

    void dictionary::add(std::string_view aWord) { iOwn.insert(to_utf32(aWord)); }

    bool dictionary::matches(affix const& a, bool aSuffix, view aStem)
    {
        if (aStem.size() < a.condition.size()) return false;
        auto const from = aSuffix ? aStem.size() - a.condition.size() : 0;
        for (std::size_t i = 0; i < a.condition.size(); ++i)
            if ((a.condition[i].second.find(aStem[from + i]) != std::u32string::npos) != a.condition[i].first) return false;
        return true;
    }

    bool dictionary::known(std::u32string const& w) const
    {
        if (iOwn.contains(w)) return true;
        auto const has = [](flags const& f, char32_t x) { return x != 0 && f.find(x) != flags::npos; };
        auto const stem = iStems.find(w);
        if (stem != iStems.end())
        {
            if (has(stem->second, iForbidden)) return false;
            if (!has(stem->second, iNeedAffix) && !has(stem->second, iCompoundOnly)) return true;
        }
        auto const suffixed = [&](std::u32string const& word, affix const* aPrefix)
        {
            for (std::size_t n = 0; n <= std::min(iLongestSuffix, word.size()); ++n)
            {
                auto const s = iSuffixes.find(word.substr(word.size() - n));
                if (s == iSuffixes.end()) continue;
                for (auto const& x : s->second)
                {
                    if (aPrefix && !(x.cross && aPrefix->cross)) continue;
                    auto const base = word.substr(0, word.size() - n) + x.strip;
                    auto const f = iStems.find(base);
                    if (f != iStems.end() && has(f->second, x.flag) && matches(x, true, base) && (!aPrefix || has(f->second, aPrefix->flag))) return true;
                }
            }
            return false;
        };
        if (suffixed(w, nullptr)) return true;
        for (std::size_t n = 0; n <= std::min(iLongestPrefix, w.size()); ++n)
        {
            auto const p = iPrefixes.find(w.substr(0, n));
            if (p == iPrefixes.end()) continue;
            for (auto const& x : p->second)
            {
                auto const base = x.strip + w.substr(n);
                if (!matches(x, false, base)) continue;
                auto const f = iStems.find(base);
                if ((f != iStems.end() && has(f->second, x.flag)) || suffixed(base, &x)) return true;
            }
        }
        return false;
    }

    bool dictionary::correct(view aWord) const
    {
        std::u32string w{ aWord };
        for (auto& c : w) if (c == 0x2019) c = U'\'';
        if (known(w)) return true;
        auto const lower = lowered(w);
        if (lower == w) return false;
        // Capitalized as at a sentence's start, or ALL CAPITALS
        auto const rest = w.substr(1), lowerRest = lower.substr(1);
        if (rest == lowerRest) return known(lower);
        bool const capitals = std::none_of(w.begin(), w.end(), [](char32_t c) { auto const l = lowered(view{ &c, 1 }); return letter(c) && l[0] == c; });
        return capitals && (known(lower) || known(w.substr(0, 1) + lowerRest));
    }

    std::vector<std::string> dictionary::suggest(view aWord, std::size_t aCount) const
    {
        std::vector<std::string> r;
        std::u32string const w{ aWord };
        auto const offer = [&](std::u32string const& c)
        {
            auto const s = to_utf8(c);
            if (r.size() < aCount && c != w && !c.empty() && correct(c) && std::find(r.begin(), r.end(), s) == r.end()) r.push_back(s);
        };
        for (auto const& [from, to] : iReplacements)
            for (auto p = w.find(from); p != std::u32string::npos && !from.empty(); p = w.find(from, p + 1)) offer(w.substr(0, p) + to + w.substr(p + from.size()));
        for (std::size_t i = 0; i + 1 < w.size(); ++i) { auto c = w; std::swap(c[i], c[i + 1]); offer(c); }
        for (std::size_t i = 0; i < w.size(); ++i) offer(w.substr(0, i) + w.substr(i + 1));
        for (std::size_t i = 0; i < w.size() && r.size() < aCount; ++i) for (auto t : iTry) { auto c = w; c[i] = t; offer(c); }
        for (std::size_t i = 0; i <= w.size() && r.size() < aCount; ++i) for (auto t : iTry) offer(w.substr(0, i) + t + w.substr(i));
        for (std::size_t i = 1; i < w.size() && r.size() < aCount; ++i)
            if (correct(view{ w }.substr(0, i)) && correct(view{ w }.substr(i))) r.push_back(to_utf8(w.substr(0, i) + U" " + w.substr(i)));
        return r;
    }

    std::vector<std::pair<std::size_t, std::size_t>> misspelt(view t, analysis const& aAnalysis, dictionary const& aDictionary)
    {
        std::vector<std::pair<std::size_t, std::size_t>> r;
        if (aDictionary.empty()) return r;
        std::vector<bool> skip(t.size());
        for (auto const& s : aAnalysis.spans)
            switch (s.kind)
            {
            case span_kind::Code: case span_kind::CodeBlock: case span_kind::Math: case span_kind::Link: case span_kind::WikiLink: case span_kind::Tag:
            case span_kind::Citation: case span_kind::Footnote: case span_kind::Comment: case span_kind::FrontMatter:
                std::fill(skip.begin() + static_cast<std::ptrdiff_t>(s.first), skip.begin() + static_cast<std::ptrdiff_t>(std::min(s.last, t.size())), true);
                break;
            default: break;
            }
        for (std::size_t i = 0; i < t.size();)
        {
            if (skip[i] || !letter(t[i])) { ++i; continue; }
            auto e = i;
            while (e < t.size() && !skip[e] && (letter(t[e]) || ((t[e] == U'\'' || t[e] == 0x2019) && e + 1 < t.size() && letter(t[e + 1])))) ++e;
            bool const part = (i > 0 && t[i - 1] >= U'0' && t[i - 1] <= U'9') || (e < t.size() && t[e] >= U'0' && t[e] <= U'9');
            if (e - i > 1 && !part && !aDictionary.correct(t.substr(i, e - i))) r.emplace_back(i, e);
            i = e;
        }
        return r;
    }

    std::optional<completions> complete(view t, std::size_t aPosition, workspace const& aWorkspace, bibliography const& aBibliography, std::vector<std::string> const& aSnippets, std::size_t aLimit)
    {
        aPosition = std::min(aPosition, t.size());
        auto const nl = aPosition == 0 ? view::npos : t.rfind(U'\n', aPosition - 1);
        auto const start = nl == view::npos ? 0 : nl + 1;
        auto const line = t.substr(start, aPosition - start);
        completions r{ aPosition, {} };
        auto const wanted = [](std::string const& aText, std::string const& aTyped) { return to_lower(aText).find(aTyped) != std::string::npos; };
        auto const offer = [&](std::string aLabel, std::u32string aInsert, completion_kind aKind) { if (r.items.size() < aLimit) r.items.push_back({ std::move(aLabel), std::move(aInsert), aKind }); };
        auto const done = [&]() -> std::optional<completions> { return r.items.empty() ? std::nullopt : std::optional{ r }; };
        // ``` at a line's start: a language
        if (line.starts_with(U"```") && line.find(U'`', 3) == view::npos)
        {
            auto const typed = to_lower(to_utf8(line.substr(3)));
            r.first = start + 3;
            for (char const* l : { "bash", "c", "cpp", "csharp", "css", "go", "haskell", "html", "java", "javascript", "json", "julia", "kotlin", "latex", "lua", "markdown", "mermaid", "php", "python", "r", "ruby", "rust", "sql", "swift", "typescript", "xml", "yaml" })
                if (std::string_view{ l }.starts_with(typed) && l != typed) offer(l, to_utf32(l), completion_kind::CodeLanguage);
            return done();
        }
        if (auto const open = line.rfind(U"[["); open != view::npos && line.find(U"]]", open) == view::npos)
        {
            auto const typed = to_lower(to_utf8(line.substr(open + 2)));
            r.first = start + open + 2;
            for (auto const& [path, d] : aWorkspace.documents())
                if (wanted(d.name(), typed) || wanted(d.content.title, typed)) offer(d.display_name(), to_utf32(d.id.empty() ? d.name() : d.id) + (t.substr(aPosition).starts_with(U"]]") ? U"" : U"]]"), completion_kind::File);
            return done();
        }
        if (auto const open = line.rfind(U"](#"); open != view::npos && line.find(U')', open) == view::npos)
        {
            auto const typed = to_lower(to_utf8(line.substr(open + 3)));
            r.first = start + open + 3;
            for (auto const& h : analyse(t).headings)
            {
                // (Pandoc's identifiers)
                std::u32string id;
                for (auto c : lowered(to_utf32(h.text))) if (letter(c) || (c >= U'0' && c <= U'9') || c == U'_' || c == U'-' || c == U'.') id += c; else if (c == U' ') id += U'-';
                while (!id.empty() && !letter(id.front())) id.erase(0, 1);
                if (wanted(h.text, typed)) offer(h.text, id.empty() ? U"section" : id, completion_kind::Heading);
            }
            return done();
        }
        auto word = aPosition;
        while (word > start && t[word - 1] != U' ' && t[word - 1] != U'\t' && t[word - 1] != U'[' && t[word - 1] != U'(' && t[word - 1] != U';' && t[word - 1] != U'-') --word;
        auto const typed = t.substr(word, aPosition - word);
        auto const rest = typed.empty() ? std::string{} : to_lower(to_utf8(typed.substr(1)));
        r.first = word;
        if (typed.starts_with(U'@'))
            for (auto const& [key, b] : aBibliography) { if (wanted(b.summary(), rest) || wanted(key, rest)) offer(b.summary(), U"@" + to_utf32(key), completion_kind::Citation); }
        else if (typed.starts_with(U'#') && typed.size() > 1)
        {
            std::vector<std::pair<std::string, std::size_t>> tags;
            for (auto const& x : aWorkspace.tags()) if (x.first.starts_with(rest) && x.first != rest && x.first.find(' ') == std::string::npos) tags.push_back(x);
            std::stable_sort(tags.begin(), tags.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
            for (auto const& x : tags) offer("#" + x.first, U"#" + to_utf32(x.first), completion_kind::Tag);
        }
        else if (typed.starts_with(U':'))
        {
            for (auto const& s : aSnippets) if (wanted(s, rest)) offer(s, to_utf32(s), completion_kind::Snippet);
            if (!rest.empty())
                for (bool begins : { true, false })
                    for (auto const& [name, c] : emoji())
                        if (std::string_view const n{ name }; n.starts_with(rest) == begins && n.find(rest) != std::string_view::npos)
                            offer(to_utf8(std::u32string(1, c)) + "  " + name, std::u32string(1, c), completion_kind::Emoji);
        }
        return done();
    }
}
