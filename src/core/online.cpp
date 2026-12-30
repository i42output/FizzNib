// FizzNib - what's asked of the web
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/files.hpp>
#include <fizznib/core/json.hpp>
#include <fizznib/core/online.hpp>
#include <fizznib/core/references.hpp>

#include <algorithm>
#include <stdexcept>

namespace fizznib
{
    namespace
    {
        std::string ask(std::string const& aAddress, std::vector<std::string> aArguments)
        {
            if (!aAddress.starts_with("https://") && !aAddress.starts_with("http://")) throw std::runtime_error{ aAddress + " isn't a web address" };
            aArguments.insert(aArguments.begin(), { "--silent", "--show-error", "--fail", "--location", "--proto", "=https,http", "--max-time", "30", "--max-filesize", "10000000", "--user-agent", "FizzNib" });
            aArguments.insert(aArguments.end(), { "--url", aAddress });
            auto const r = run_process("curl", aArguments, {});
            if (r.exitCode != 0) throw std::runtime_error{ r.output.empty() ? "No answer from " + aAddress : trim(r.output) };
            return r.output;
        }
    }

    std::string web_get(std::string const& aAddress) { return ask(aAddress, {}); }

    std::string web_post(std::string const& aAddress, std::vector<std::pair<std::string, std::string>> const& aFields)
    {
        // (from files: there may be too much for a command line, which other programs can read too)
        std::vector<fs::path> files;
        std::vector<std::string> arguments;
        auto const tidy = [&] { for (auto const& f : files) { std::error_code ec; fs::remove(f, ec); } };
        try
        {
            for (auto const& [name, value] : aFields)
            {
                files.push_back(unused_path(fs::temp_directory_path() / ("fizznib-" + make_id() + "-" + name + ".txt")));
                write_file(files.back(), value);
                arguments.insert(arguments.end(), { "--data-urlencode", name + "@" + path_to_utf8(files.back()) });
            }
            auto const answer = ask(aAddress, arguments);
            tidy();
            return answer;
        }
        catch (...) { tidy(); throw; }
    }

    std::optional<release> parse_release(std::string_view aJson)
    {
        auto const j = parse_json(aJson);
        release r{ j.get("tag_name"), j.get("html_url"), j.get("body") };
        if (r.version.empty() || !r.address.starts_with("https://github.com/")) return {};
        return r;
    }

    bool newer_version(std::string_view a, std::string_view b)
    {
        auto const next = [](std::string_view& s) -> unsigned long
        {
            while (!s.empty() && (s.front() < '0' || s.front() > '9')) { if (s.front() == '-' || s.front() == '+') { s = {}; return 0; } s.remove_prefix(1); }
            unsigned long n = 0;
            for (; !s.empty() && s.front() >= '0' && s.front() <= '9'; s.remove_prefix(1)) n = std::min(n * 10 + static_cast<unsigned long>(s.front() - '0'), 100000000ul);
            return n;
        };
        while (!a.empty() || !b.empty())
            if (auto const x = next(a), y = next(b); x != y) return x > y;
        return false;
    }

    std::optional<release> latest_release(std::string const& aRepository)
    {
        try { return parse_release(web_get("https://api.github.com/repos/" + aRepository + "/releases/latest")); }
        catch (std::exception const& e) { if (std::string_view{ e.what() }.find("404") != std::string_view::npos) return {}; throw; }
    }

    std::string annotate(std::u32string_view t, analysis const& a)
    {
        // 0: prose; 1: markup, as if it weren't there; 2: markup, as if it were a word
        std::vector<char> kinds(t.size());
        for (auto const& s : a.spans)
        {
            char k = 0;
            switch (s.kind)
            {
            case span_kind::CodeBlock: case span_kind::FrontMatter: case span_kind::Comment: case span_kind::Markup: case span_kind::ListMarker: case span_kind::Rule: case span_kind::Table: k = 1; break;
            case span_kind::Code: case span_kind::Math: case span_kind::Citation: case span_kind::Footnote: case span_kind::Tag: case span_kind::WikiLink: k = 2; break;
            default: continue;
            }
            std::fill(kinds.begin() + static_cast<std::ptrdiff_t>(std::min(s.first, t.size())), kinds.begin() + static_cast<std::ptrdiff_t>(std::min(s.last, t.size())), k);
        }
        // a link's address
        for (auto const& l : a.links)
            if (auto const at = t.substr(l.first, l.last - l.first).find(U"]("); at != std::u32string_view::npos)
            {
                std::fill_n(kinds.begin() + static_cast<std::ptrdiff_t>(l.first), t[l.first] == U'!' ? 2 : 1, char{ 1 });
                std::fill(kinds.begin() + static_cast<std::ptrdiff_t>(l.first + at), kinds.begin() + static_cast<std::ptrdiff_t>(std::min(l.last, t.size())), char{ 1 });
            }
        std::string r = "{\"annotation\":[";
        for (std::size_t i = 0; i < t.size();)
        {
            auto e = i;
            while (e < t.size() && kinds[e] == kinds[i]) ++e;
            auto const part = json_string(to_utf8(t.substr(i, e - i)));
            if (i != 0) r += ',';
            r += kinds[i] == 0 ? "{\"text\":" + part + "}" : "{\"markup\":" + part + (kinds[i] == 2 ? ",\"interpretAs\":\"X\"}" : t.substr(i, e - i).find(U'\n') != std::u32string_view::npos ? ",\"interpretAs\":\"\\n\\n\"}" : "}");
            i = e;
        }
        return r + "]}";
    }

    std::vector<grammar_problem> parse_grammar(std::string_view aJson, std::u32string_view t)
    {
        std::vector<grammar_problem> result;
        auto const j = parse_json(aJson);
        auto const matches = j.find("matches");
        if (matches == nullptr) return result;
        // its offsets are of UTF-16
        std::vector<std::size_t> starts;
        bool const wide = std::any_of(t.begin(), t.end(), [](char32_t c) { return c > 0xFFFF; });
        if (wide)
            for (std::size_t i = 0; i < t.size(); ++i) { starts.push_back(i); if (t[i] > 0xFFFF) starts.push_back(i); }
        auto const at = [&](std::size_t p) { return !wide ? std::min(p, t.size()) : p < starts.size() ? starts[p] : t.size(); };
        for (auto const& m : matches->items)
            try
            {
                std::size_t const offset = std::stoul(m.get("offset")), length = std::stoul(m.get("length"));
                if (length > 100000 || offset > 100000000) continue;
                grammar_problem p{ at(offset), at(offset + length), m.get("message"), {} };
                if (auto const r = m.find("replacements"))
                    for (auto const& x : r->items) if (p.suggestions.size() < 8) p.suggestions.push_back(x.get("value"));
                if (p.first < p.last) result.push_back(std::move(p));
            }
            catch (std::exception const&) {}
        return result;
    }

    std::vector<grammar_problem> check_grammar(std::string const& aServer, std::string const& aLanguage, std::u32string const& aText, analysis const& aAnalysis)
    {
        return parse_grammar(web_post(aServer, { { "language", aLanguage.empty() ? "auto" : aLanguage }, { "data", annotate(aText, aAnalysis) } }), aText);
    }
}
