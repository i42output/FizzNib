// FizzNib - tests of the core
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/assist.hpp>
#include <fizznib/core/edit.hpp>
#include <fizznib/core/files.hpp>
#include <fizznib/core/graph.hpp>
#include <fizznib/core/keys.hpp>
#include <fizznib/core/json.hpp>
#include <fizznib/core/online.hpp>
#include <fizznib/core/package.hpp>
#include <fizznib/core/references.hpp>
#include <fizznib/core/search.hpp>
#include <fizznib/core/spelling.hpp>
#include <fizznib/core/writing.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>

using namespace fizznib;

static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " #x "\n"; } } while (false)

static bool has(analysis const& a, std::size_t f, std::size_t l, span_kind k) { return std::find(a.spans.begin(), a.spans.end(), span{ f, l, k }) != a.spans.end(); }
static bool any(analysis const& a, span_kind k) { return std::any_of(a.spans.begin(), a.spans.end(), [&](span const& s) { return s.kind == k; }); }
static std::u32string apply(std::u32string t, edit const& e) { t.replace(e.first, e.last - e.first, e.text); return t; }

int main(int argc, char* argv[]) // (a folder: some of the files made are copied there)
{
    // Markdown
    auto a = analyse("# One\n\nSome **bold**, *it* and `co*de*`.\n\n## Two ##\n");
    CHECK(a.title == "One" && a.headings.size() == 2 && a.headings[1].text == "Two" && a.headings[1].level == 2);
    CHECK(has(a, 12, 20, span_kind::Strong));
    CHECK(has(a, 22, 26, span_kind::Emphasis));
    CHECK(has(a, 31, 39, span_kind::Code));
    CHECK(!any(analyse("a * b * c and snake_case_name"), span_kind::Emphasis));
    CHECK(any(analyse("***both***"), span_kind::StrongEmphasis));
    CHECK(has(analyse("**a *b* c**"), 0, 11, span_kind::Strong) && has(analyse("**a *b* c**"), 4, 7, span_kind::Emphasis));
    a = analyse("```cpp\n# not a heading #nottag\n```\n#tag and #Über/x but not a#b or #12");
    CHECK(a.headings.empty());
    CHECK((a.tags == std::vector<std::string>{ "tag", "über/x" }));
    a = analyse("---\ntitle: \"My: Note\"\nkeywords: [A, 'b c']\ntags:\n  - x\n---\none two\n");
    CHECK(a.title == "My: Note" && (a.tags == std::vector<std::string>{ "a", "b c", "x" }) && a.stats.words == 2);
    a = analyse("[[20240101120000|Label]] and [t](a(b).md \"T\") see [@doe2020, p. 3; @roe] https://x.org/a. me@example.com");
    CHECK(a.wikiLinks.size() == 1 && a.wikiLinks[0].target == "20240101120000");
    CHECK(a.links.size() == 2 && a.links[0].target == "a(b).md" && a.links[1].target == "https://x.org/a");
    CHECK(analyse("![x](<./a b.png> \"t\")").links.at(0).target == "./a b.png");
    CHECK((a.citations == std::vector<std::string>{ "doe2020", "roe" }));
    CHECK(any(analyse("$x^2$"), span_kind::Math) && !any(analyse("costs $5 or $6"), span_kind::Math));
    CHECK(analyse("don't well-known caf\xC3\xA9 - 1").stats.words == 4);
    CHECK(analyse("").stats.lines == 0 && analyse("```\nopen").spans.size() == 1);
    CHECK(any(analyse("- [x] done"), span_kind::ListMarker) && any(analyse("***"), span_kind::Rule));
    CHECK(to_utf8(to_utf32("h\xC3\xA9\xF0\x9F\x98\x80")) == "h\xC3\xA9\xF0\x9F\x98\x80" && to_utf32("\xFF" "a").size() == 2);

    // editing
    CHECK(apply(U"a word b", toggle_inline(U"a word b", { 2, 6 }, U"**")) == U"a **word** b");
    CHECK(apply(U"a **word** b", toggle_inline(U"a **word** b", { 4, 8 }, U"**")) == U"a word b");
    CHECK(apply(U"**word**", toggle_inline(U"**word**", { 2, 6 }, U"*")) == U"***word***");
    CHECK(apply(U"***word***", toggle_inline(U"***word***", { 3, 7 }, U"*")) == U"**word**");
    CHECK(apply(U"x\n# h\ny", set_heading(U"x\n# h\ny", { 3, 3 }, 3)) == U"x\n### h\ny");
    CHECK(apply(U"## h", set_heading(U"## h", { 0, 0 }, 0)) == U"h");
    CHECK(apply(U"a\nb\nc", toggle_line_prefix(U"a\nb\nc", { 0, 4 }, U"- ")) == U"- a\n- b\nc");
    CHECK(apply(U"- a\n- b", toggle_line_prefix(U"- a\n- b", { 0, 7 }, U"- ")) == U"a\nb");
    CHECK(apply(U"9. a", *continue_list(U"9. a", 4)) == U"9. a\n10. ");
    CHECK(apply(U"  - [x] a", *continue_list(U"  - [x] a", 9)) == U"  - [x] a\n  - [ ] ");
    CHECK(apply(U"- a\n- ", *continue_list(U"- a\n- ", 6)) == U"- a\n" && !continue_list(U"plain", 5));
    CHECK(apply(U"ab", insert_footnote(U"ab", 1)) == U"a[^1]b\n\n[^1]: \n");
    std::u32string const doc = U"# A\na\n## A1\nx\n# B\nb";
    CHECK(move_section(doc, analyse(doc).headings, 0, 3) == U"# B\nb\n# A\na\n## A1\nx\n");
    CHECK(move_section(doc, analyse(doc).headings, 2, 0) == U"# B\nb\n# A\na\n## A1\nx\n");
    CHECK(move_section(doc, analyse(doc).headings, 0, 1) == doc);
    std::u32string const spaced = U"# T\n\n## One\n\na\n\n## Two\n\nb\n";
    std::u32string const swapped = U"# T\n\n## Two\n\nb\n\n## One\n\na\n";
    CHECK(move_section(spaced, analyse(spaced).headings, 2, 1) == swapped);
    CHECK(move_section(spaced, analyse(spaced).headings, 1, 3) == swapped);
    CHECK(move_section(swapped, analyse(swapped).headings, 2, 1) == spaced);

    // transforms
    auto const tr = [](std::u32string const& t, transform x) { return apply_transform(t, x); };
    CHECK(tr(U"the art of iPhone war", transform::TitleCase) == U"The Art of iPhone War");
    CHECK(tr(U"THIS is. a TEST", transform::SentenceCase) == U"This is. A test");
    CHECK(tr(U"a\nb\n\nc\n", transform::JoinLines) == U"a b\n\nc\n");
    CHECK(tr(U"a   b", transform::SingleSpaces) == U"a b");
    CHECK(tr(U"\"it's\"", transform::CurlyQuotes) == U"\u201Cit\u2019s\u201D" && tr(U"\u201Cit\u2019s\u201D", transform::StraightQuotes) == U"\"it's\"");
    CHECK(tr(U"\"a\" b", transform::DoubleToSingleQuotes) == U"'a' b" && tr(U"'don't' b", transform::SingleToDoubleQuotes) == U"\"don't\" b");
    CHECK(tr(U"\"a\"", transform::QuotesToItalics) == U"*a*" && tr(U"*a* **b** c_d_e", transform::ItalicsToQuotes) == U"\"a\" **b** c_d_e");
    CHECK(tr(U"a\u2014b", transform::SpaceEmDashes) == U"a \u2014 b" && tr(U"a \u2014 b", transform::UnspaceEmDashes) == U"a\u2014b" && tr(U"a \u2014 b", transform::SpaceEmDashes) == U"a \u2014 b");
    CHECK(tr(U"a\u200Bb\u00A0c", transform::RemoveInvisible) == U"ab c");

    // tables
    std::u32string const tt = U"x\n\n| A | B\\|b |\n|:-|--:|\n| 1 | `a|b` |\n| 2 |\n\ny";
    auto tb = table_at(tt, 30);
    CHECK(tb && tb->rows.size() == 3 && tb->rows[0][1] == U"B\\|b" && tb->rows[1][1] == U"`a|b`" && tb->rows[2][1].empty() && tb->first == 3);
    CHECK(tb && tb->alignments == (std::vector<column_alignment>{ column_alignment::Left, column_alignment::Right }));
    CHECK(tb && format_table(*tb) == U"| A   |  B\\|b |\n| :-- | ----: |\n| 1   | `a|b` |\n| 2   |       |");
    CHECK(tb && table_at(format_table(*tb), 0) && table_at(format_table(*tb), 0)->rows == tb->rows);
    CHECK(tb && table_cell_at(tt, *tb, 5) == std::pair(std::size_t{ 0 }, std::size_t{ 0 }) && table_cell_at(tt, *tb, tt.find(U"`a") + 1) == std::pair(std::size_t{ 1 }, std::size_t{ 1 }));
    CHECK(!table_at(U"a | b\nc | d", 0) && !table_at(U"", 0) && !table_at(U"|", 1));
    if (tb)
    {
        insert_column(*tb, 1); insert_row(*tb, 0); remove_column(*tb, 0); remove_row(*tb, 0);
        CHECK(tb->rows.size() == 4 && tb->alignments.size() == 2 && tb->rows[1][0].empty() && tb->rows[0][1] == U"B\\|b");
    }
    CHECK(format_table(make_table(1, 1)) == U"|     |\n| --- |");

    // snippets
    auto const sn = expand_snippet(U"${2:two} $1 $DATE \\$5 $NOPE ${NOPE:x} $", { { U"DATE", U"today" } });
    CHECK(sn.text == U"two  today $5 $NOPE x $");
    CHECK(sn.stops.size() == 3 && sn.stops[0].order == 1 && sn.stops[0].where == (selection{ 4, 4 }) && sn.stops[1].where == (selection{ 0, 3 }) && sn.stops[2].order == 0);

    // autocorrection
    auto const ac = [](std::u32string const& t, char32_t c) { auto const e = autocorrect(t, analyse(t), t.size(), c, {}); return e ? apply(t, *e) : t + c; };
    CHECK(ac(U"a -->", U' ') == U"a \u2192 " && ac(U"a ---", U' ') == U"a \u2014 " && ac(U"---", U'\n') == U"---\n");
    CHECK(ac(U"say ", U'"') == U"say \u201C" && ac(U"say \u201Chi", U'"') == U"say \u201Chi\u201D" && ac(U"don", U'\'') == U"don\u2019");
    CHECK(ac(U"```\na -->", U' ') == U"```\na --> " && ac(U"x", U'y') == U"xy");

    // Vim: the text and the caret (|) after some keys (^ is Escape), from those before them
    {
        auto const vim = [](std::u32string t, std::u32string const& keys)
        {
            auto caret = t.find(U'|');
            t.erase(caret, 1);
            auto anchor = caret;
            vim_keys v;
            std::u32string clipboard;
            for (auto k : keys)
            {
                auto const r = v.press(k == U'^' ? static_cast<char32_t>(special_key::Escape) : k, false, t, anchor, caret, clipboard);
                if (r.copied) clipboard = *r.copied;
                if (r.change) { t = apply(t, *r.change); anchor = caret = r.change->select.first; }
                else if (r.select) { anchor = r.select->first; caret = r.select->last; }
                else if (!r.handled) { t.insert(caret, 1, k); anchor = ++caret; }
            }
            return to_utf8(t.insert(caret, 1, U'|'));
        };
        struct { char32_t const *from, *keys; char const* to; } const cases[]{
            { U"|one two", U"w", "one |two" }, { U"one two|", U"b", "one |two" }, { U"|one two", U"e", "on|e two" }, { U"|one two", U"$", "one tw|o" }, { U"one |two", U"0", "|one two" },
            { U"|one two", U"dw", "|two" }, { U"|one two three", U"d2w", "|three" }, { U"|one two three", U"2dw", "|three" }, { U"one |two", U"dw", "one| " }, { U"|one two", U"cwx^", "|x two" }, { U"|one two", U"cwab^", "a|b two" },
            { U"o|ne\ntwo\nthree", U"dd", "|two\nthree" }, { U"one\ntwo\nth|ree", U"dd", "one\n|two" }, { U"o|ne\ntwo\nthree", U"2dd", "|three" }, { U"o|ne\ntwo", U"yyp", "one\n|one\ntwo" }, { U"one\nt|wo", U"yyp", "one\ntwo\n|two" }, { U"o|ne\ntwo", U"ddp", "two\n|one" },
            { U"|abc", U"x", "|bc" }, { U"ab|c", U"x", "a|b" }, { U"|abc", U"3x", "|" }, { U"|abc", U"xp", "b|ac" }, { U"|abc", U"rx", "|xbc" }, { U"|abc", U"~", "A|bc" },
            { U"o|ne\ntwo", U"ox^", "one\n|x\ntwo" }, { U"  o|ne", U"Ox^", "  |x\n  one" }, { U"o|ne", U"Ax^", "one|x" }, { U"o|ne", U"Ix^", "|xone" }, { U"o|ne", U"ax^", "on|xe" },
            { U"one (t|wo) x", U"di(", "one (|) x" }, { U"one (t|wo) x", U"da(", "one | x" }, { U"one \"t|wo\" x", U"ci\"y^", "one \"|y\" x" }, { U"one t|wo three", U"diw", "one | three" }, { U"one t|wo three", U"daw", "one |three" },
            { U"|a,b,c", U"f,", "a|,b,c" }, { U"|a,b,c", U"f,;", "a,b|,c" }, { U"|a,b,c", U"dt,", "|,b,c" }, { U"|a,b,c", U"df,", "|b,c" }, { U"|f(x(y))z", U"%", "f(x(y)|)z" },
            { U"one\n|two\nthree", U"j", "one\ntwo\n|three" }, { U"ab|c\nd\nefg", U"jj", "abc\nd\nef|g" }, { U"one\n|two", U"gg", "|one\ntwo" }, { U"|one\ntwo", U"G", "one\n|two" }, { U"|a\nb\nc", U"2G", "a\n|b\nc" }, { U"|a\nb\nc", U"dG", "|" }, { U"a\n|b\nc", U"dj", "|a" }, { U"a\nb\n|c", U"dgg", "|" },
            { U"|one two", U"vld", "|e two" }, { U"|one two", U"vey", "|one two" }, { U"a\n|b\nc", U"Vd", "a\n|c" }, { U"|one two", U"vwcx^", "|xwo" }, { U"|one two", U"viwU", "|ONE two" }, { U"on|e", U"vhhd", "|" },
            { U"|a b c d", U"dw.", "|c d" }, { U"|abcd", U"x..", "|d" }, { U"|a\nb\nc", U"dd.", "|c" }, { U"o|ne\n  two", U"J", "one| two" }, { U"|a\nb", U">>", "    |a\nb" }, { U"    |a", U"<<", "|a" }, { U"a|bc", U"D", "|a" }, { U"a|bc", U"Cx^", "a|x" },
            { U"|a\n\nb\n", U"}", "a\n|\nb\n" }, { U"a\n\nb|\n", U"{", "a\n|\nb\n" }, { U"|a b", U"zq", "|a b" }, { U"| ", U"x", "|" } };
        for (auto const& c : cases)
            if (auto const got = vim(c.from, c.keys); got != c.to) { std::cerr << to_utf8(c.from) << " " << to_utf8(c.keys) << ": " << got << " not " << c.to << "\n"; ++failures; } else ++checks;
        CHECK(apply(U"a a\na", *vim_keys::command("%s/a/b/", U"a a\na", 0).change) == U"b a\nb" && apply(U"a a\na", *vim_keys::command(":s/a/b/g", U"a a\na", 0).change) == U"b b\na" && vim_keys::command("2", U"a\nb", 0).select->first == 2);
        // whatever is pressed, what it does is within the text
        unsigned x = 7;
        std::u32string const keys = U"hjklwbeWBE0^$GgfFtT;,%dcyxXsSDCYpPoOiIaArvVJ~u./nN123{}()\"ab <>\x1b";
        bool inside = true;
        for (int run = 0; run < 300; ++run)
        {
            std::u32string t = U"One (two) \"x\"\n\n  - three, four\n\nfive";
            std::size_t anchor = 0, caret = 0;
            vim_keys v;
            emacs_keys e;
            for (int i = 0; i < 200; ++i)
            {
                x = x * 1103515245u + 12345u;
                auto const k = keys[(x >> 16) % keys.size()];
                auto const r = run % 3 == 2 ? e.press(k, (x >> 8) & 1, !((x >> 8) & 1), t, anchor, caret) : v.press(k == 0x1b ? static_cast<char32_t>(special_key::Escape) : k, (x >> 12) % 16 == 0, t, anchor, caret, {});
                if (r.change)
                {
                    inside = inside && r.change->first <= r.change->last && r.change->last <= t.size();
                    if (!inside) break;
                    t = apply(t, *r.change);
                    anchor = caret = r.change->select.first;
                }
                else if (r.select) { anchor = r.select->first; caret = r.select->last; }
                inside = inside && anchor <= t.size() && caret <= t.size();
                if (!inside) { std::cerr << "out: " << to_utf8(std::u32string(1, k)) << " " << anchor << " " << caret << " of " << t.size() << "\n"; break; }
                if (t.size() > 5000) t.resize(50), anchor = caret = 0;
            }
        }
        CHECK(inside);
        emacs_keys e;
        CHECK(e.press(U'e', true, false, U"one\ntwo", 0, 0).select->last == 3 && e.press(U'f', false, true, U"one two", 0, 0).select->last == 3 && *e.press(U'k', true, false, U"one\ntwo", 0, 0).copied == U"one" && !e.press(U'x', false, false, U"", 0, 0).handled);
    }

    // previews
    {
        auto const show = [](std::u32string const& t)
        {
            std::string r;
            std::size_t at = 0;
            for (auto const& s : previews(t, analyse(t)))
                for (auto const& p : s.parts)
                {
                    r += to_utf8(t.substr(at, p.first - at)) + (p.kind == shown::what::Hidden ? "" : "{" + p.source + "}");
                    at = p.last;
                }
            return r + to_utf8(t.substr(at));
        };
        CHECK(show(U"a [b](c.md) **d** *e* ==f== ~~g~~ $x^2$ $$y$$ ![i](j k.png) [[n|m]] [[o]]") == "a b d e f g {x^2} {y} {j k.png} m o");
        CHECK(show(U"| [b](c) |\n") == "| [b](c) |\n" && show(U"**a [b](c)**") == "a [b](c)" && show(U"[](c) https://x.y") == "[](c) https://x.y" && show(U"").empty());
    }

    // the web
    CHECK(newer_version("v0.2.0", "0.1.9") && newer_version("1.10", "1.9.5") && !newer_version("0.1", "0.1.0") && !newer_version("v0.1.0-beta", "0.1.0") && !newer_version("0.1.0", "0.1.0"));
    CHECK(parse_release(R"({"tag_name":"v1.2","html_url":"https://github.com/a/b/releases/tag/v1.2","body":"New\nthings"})")->version == "v1.2" && !parse_release(R"({"message":"Not Found"})") && !parse_release(R"({"tag_name":"v1","html_url":"https://example.com/x"})"));
    CHECK(json_string("a\"\\\n\x01") == "\"a\\\"\\\\\\n\\u0001\"" && parse_json(json_string("a\"\\\n\x01")).text == "a\"\\\n\x01");
    {
        std::u32string const t = U"\U0001F600 A **bad** `code` [a](b.md).";
        auto const j = parse_json(annotate(t, analyse(t)));
        std::string all;
        for (auto const& i : j.find("annotation")->items) all += i.get("text") + i.get("markup");
        CHECK(all == to_utf8(t));
        auto const g = parse_grammar(R"({"matches":[{"message":"No","offset":7,"length":3,"replacements":[{"value":"good"}]},{"offset":900,"length":3}]})", t);
        CHECK(g.size() == 1 && t.substr(g[0].first, g[0].last - g[0].first) == U"bad" && g[0].suggestions.size() == 1);
    }

    // finding in a document
    {
        using found = std::vector<std::pair<std::size_t, std::size_t>>;
        CHECK(find_all(U"Cat cat scatter\ncat", U"cat", {}) == (found{ { 0, 3 }, { 4, 7 }, { 9, 12 }, { 16, 19 } }) && find_all(U"Cat cat", U"cat", { true, false, false }) == (found{ { 4, 7 } }));
        CHECK(find_all(U"cat scatter cats cat", U"cat", { false, false, true }) == (found{ { 0, 3 }, { 17, 20 } }));
        CHECK(find_all(U"\u00E9 a1 b22\nc3", U"[a-z]\\d+$", { false, true, false }) == (found{ { 5, 8 }, { 9, 11 } }) && find_all(U"x\nx", U"^x", { false, true, false }).size() == 2 && find_all(U"ab", U"z*", { false, true, false }).empty());
        CHECK(replacement(U"b22", U"([a-z])(\\d+)", U"$2-$1", { false, true, false }) == U"22-b" && replacement(U"b", U"b", U"$1", {}) == U"$1");
        bool refused = false;
        try { find_all(U"x", U"(", { false, true, false }); } catch (std::exception const&) { refused = true; }
        CHECK(refused);
    }

    // problems
    auto const problems = [](std::u32string const& t) { std::string r; for (auto const& p : lint(t, analyse(t))) r += std::to_string(p.line) + ":" + to_utf8(std::u32string_view{ t }.substr(p.first, p.last - p.first)) + "|"; return r; };
    CHECK(problems(U"# One\n\nText.  \nMore [a](b) and ![x](y.png)[^1].\n\n- a\n- b\n\n[^1]: Note\n").empty());
    CHECK(problems(U"# One\n\n### Three\n") == "2:### Three|" && problems(U"##Two\n") == "0:##|" && problems(U"a \n") == "0: |");
    CHECK(problems(U"a\n\n\nb") == "2:|" && problems(U"- a\n\nb\n\n* c\n") == "4:*|" && problems(U"[a]() ![](b)") == "0:[a]()|0:![|");
    CHECK(problems(U"a[^x]\n") == "0:[^x]|" && problems(U"```\n##x \n\n\n") == "0:```|" && problems(U"```\n##x \n\n\n```\n").empty());
    CHECK(problems(U"---\ntitle: a\ntitle: b\nx\ny:1\nz: \"a\n---\nText\n") == "2:title|3:x|4::|5:\"a|" && problems(U"---\ntags: [a, b]\nabout: |\n  any: thing\n---\n").empty());

    // readability
    auto const hard = [](std::u32string const& t, readability_formula f) { auto const r = readability(t, analyse(t), f); return r.empty() ? -1 : r.front().difficulty; };
    for (auto f : { readability_formula::Fog, readability_formula::ColemanLiau, readability_formula::Automated, readability_formula::Flesch })
        CHECK(hard(U"The cat sat on the mat.", f) < 3 && hard(U"Institutional interdependencies characteristically necessitate multidimensional organizational considerations.", f) > 7);
    CHECK(readability(U"One two three. Four five six!\n\n`Code is not here.`", analyse(std::u32string_view{ U"One two three. Four five six!\n\n`Code is not here.`" }), readability_formula::Fog).size() == 2);

    // brackets
    auto const cb = [](std::u32string const& t, selection s, char32_t c) { auto const e = close_bracket(t, analyse(t), s, c); return e ? apply(t, *e) : std::u32string{ U"-" }; };
    CHECK(cb(U"a ", { 2, 2 }, U'(') == U"a ()" && cb(U"a", { 0, 0 }, U'(') == U"-" && cb(U"a b", { 2, 3 }, U'*') == U"a *b*" && cb(U"it", { 2, 2 }, U'"') == U"-" && cb(U"(a)", { 2, 2 }, U')') == U"(a)" && cb(U"a)", { 1, 1 }, U')') == U"-");
    CHECK(remove_pair(U"()", { 1, 1 }) && !remove_pair(U"(a", { 1, 1 }) && !remove_pair(U"", { 0, 0 }));
    CHECK(in_schedule(60, 1200, 360) && !in_schedule(720, 1200, 360) && in_schedule(720, 360, 1200) && parse_time("07:30") == 450 && !parse_time("25:00") && !parse_time("7") && !parse_time("7:3"));
    CHECK(complete(U"x :rock", 7, workspace{}, {}, {})->items.front().insert == U"\U0001F680");

    // packages
    {
        std::string noise, words;
        for (unsigned i = 0, x = 12345; i < 100000; ++i) { x = x * 1103515245u + 12345u; noise += static_cast<char>(x >> 16); words += i % 7 == 0 ? ' ' : static_cast<char>('a' + (x >> 20) % 5); }
        for (std::string const& s : { std::string{}, std::string{ "a" }, std::string(70000, 'x'), noise, words })
        {
            CHECK(inflate(deflate(s)) == s);
            auto const z = open_zip(make_zip({ { "a/b.txt", s }, { "c", "d" } }));
            CHECK(z.size() == 2 && z[0].first == "a/b.txt" && z[0].second == s && z[1].second == "d");
        }
        bool refused = false;
        try { open_zip(make_zip({ { "../b.txt", "x" } })); } catch (std::exception const&) { refused = true; }
        CHECK(refused);
        refused = false;
        try { inflate(deflate(std::string(5000, 'x')), 4999); } catch (std::exception const&) { refused = true; }
        CHECK(refused);
        auto const dir = fs::temp_directory_path() / ("fizznib-pack-" + make_id());
        fs::create_directories(dir / "pics");
        fs::create_directories(dir / "out");
        std::vector<std::uint8_t> pixels(64 * 32 * 4);
        for (std::size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<std::uint8_t>(i % 4 == 3 ? 255 : i / 5);
        write_file(dir / "pics" / "p.png", make_png(64, 32, pixels));
        for (std::string const name : { "b.textpack", "b.textbundle" })
        {
            export_textbundle(dir / "doc.md", "![x](pics/p.png) and [y](https://e.com/z.png)", dir / name);
            auto const doc = import_textbundle(dir / name, dir / "out");
            CHECK(fs::exists(doc) && fs::file_size(dir / "out" / (path_to_utf8(doc.stem()) + "-assets") / "p.png") == fs::file_size(dir / "pics" / "p.png"));
            CHECK(read_file(doc) == "![x](" + path_to_utf8(doc.stem()) + "-assets/p.png) and [y](https://e.com/z.png)");
        }
        if (argc > 1) fs::copy(dir, argv[1], fs::copy_options::recursive);
        fs::remove_all(dir);
    }

    // workspace
    auto const root = fs::temp_directory_path() / ("fizznib-test-" + make_id());
    fs::create_directories(root / "sub");
    // a save that fails leaves the document as it was, and nothing else
    write_file(root / "saved.md", "before");
    write_file(root / "saved.md", "after");
    CHECK(read_file(root / "saved.md") == "after" && !fs::exists(root / "saved.md.fizznibtmp"));
    fs::create_directories(root / "saved.md.fizznibtmp" / "in the way");
    bool failed = false;
    try { write_file(root / "saved.md", "lost"); } catch (std::exception const&) { failed = true; }
    CHECK(failed && read_file(root / "saved.md") == "after");
    fs::remove_all(root / "saved.md.fizznibtmp");
    fs::remove(root / "saved.md");
    write_file(root / "a.md", "# Alpha\n#one #two\nsee [[20240101120000]] and [b](sub/b.md)\nThe Quick fox\n");
    write_file(root / "sub" / "b.md", "---\nid: 20240101120000\ntitle: Beta\n---\n#one lazy dog [[a]]\n");
    write_file(root / "c d.md", "#two #one quick [[Beta]]");
    write_file(root / "image.png", "x");
    workspace w;
    w.open(root);
    auto const base = fs::canonical(root);
    CHECK(w.documents().size() == 3 && w.tree().size() == 1 && w.tree()[0].children.size() == 3 && w.tree()[0].children[0].directory);
    CHECK(w.resolve("20240101120000") == base / "sub" / "b.md" && w.resolve("beta") == base / "sub" / "b.md" && w.resolve("a.md#x") == base / "a.md" && !w.resolve("nope"));
    CHECK(w.backlinks(base / "sub" / "b.md").size() == 2 && w.backlinks(base / "a.md").size() == 1);
    CHECK(w.related(base / "a.md").front().first == base / "c d.md" && w.tags()["one"] == 3);
    CHECK(!w.refresh());
    {
        auto g = make_graph(w, false);
        lay_out(g);
        CHECK(g.nodes.size() == 3 && g.edges.size() == 2);
        bool apart = true;
        for (auto const& a : g.nodes) for (auto const& b : g.nodes) apart = apart && (&a == &b || std::hypot(a.x - b.x, a.y - b.y) > 0.3);
        CHECK(apart);
        save_folder_look(base, { "!", "#102030", "newest" });
        CHECK(load_folder_look(base).icon == "!" && load_folder_look(base / "sub") == folder_look{} && other_files(base).size() == 1);
        save_folder_look(base, {});
        CHECK(!fs::exists(base / ".fizznib-folder"));
        // a folder's look saved under the program's previous name
        save_folder_look(base, { "?", "", "" });
        fs::rename(base / ".fizznib-folder", base / ".fizzmd-folder");
        CHECK(load_folder_look(base).icon == "?");
        save_folder_look(base, load_folder_look(base));
        CHECK(fs::exists(base / ".fizznib-folder") && !fs::exists(base / ".fizzmd-folder"));
        save_folder_look(base, {});
        CHECK(load_folder_look(base) == folder_look{});
        CHECK(split_command("a \"b c\" --x={name} \"\" {file}", "/d e/f.md") == (std::vector<std::string>{ "a", "b c", "--x=f", "", path_to_utf8("/d e/f.md") }));
    }
    CHECK(search(w, "one", base / "sub").size() == 1 && search(w, "one").size() == 3);
    CHECK(replace_found(w.documents().at(base / "a.md"), "The Quick\r\nquick one\r\n", parse_query("quick"), "slow") == "The slow\r\nslow one\r\n" && !replace_found(w.documents().at(base / "a.md"), "x", parse_query("quick"), "slow"));
    fs::remove(root / "c d.md");
    CHECK(w.refresh() && w.documents().size() == 2);
    {
        // Windows' line endings are one character each, as they are in the editor
        auto const found = search_document({ "x.md", {}, {}, {} }, "one\r\n\xE2\x80\x9Ctwo\xE2\x80\x9D\r\nlook into it\r\n", parse_query("into"));
        CHECK(found && found->hits.size() == 1 && found->hits[0].line == 2 && found->hits[0].position == 15 && found->hits[0].text == "look into it");
    }
    CHECK(search(w, "quick").size() == 1 && search(w, "quick | lazy").size() == 2 && search(w, "#one !lazy").size() == 1);
    auto const hits = search(w, "\"quick fox\"");
    CHECK(hits.size() == 1 && hits[0].hits.size() == 1 && hits[0].hits[0].line == 3 && hits[0].hits[0].text == "The Quick fox");
    CHECK(search(w, "").empty() && search(w, "!quick").empty());

    // spelling
    dictionary dict;
    dict.parse("SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\nREP 1\nREP f ph\nNEEDAFFIX N\nPFX U Y 1\nPFX U 0 un .\nSFX S Y 2\nSFX S y ies [^aeiou]y\nSFX S 0 s [^y]\nSFX D Y 1\nSFX D 0 ed [^ey]\n",
        "7\ncity/S\nlock/USD\nphone/S\nParis\nNATO\ndon't\nroot/NS\n");
    auto const ok = [&](std::u32string_view w) { return dict.correct(w); };
    CHECK(ok(U"city") && ok(U"cities") && !ok(U"citys") && ok(U"unlocked") && ok(U"Locks") && ok(U"LOCKED") && !ok(U"unphone"));
    CHECK(ok(U"Paris") && !ok(U"paris") && ok(U"PARIS") && ok(U"NATO") && !ok(U"nato") && ok(U"don\u2019t") && !ok(U"root") && ok(U"roots"));
    CHECK(dict.suggest(U"fone").front() == "phone" && dict.suggest(U"lcok").front() == "lock");
    std::u32string const st = U"a lokc `lokc` #lokc [[lokc]] city lokc2";
    CHECK((misspelt(st, analyse(st), dict) == std::vector<std::pair<std::size_t, std::size_t>>{ { 2, 6 } }));
    dict.add("lokc");
    CHECK(ok(U"lokc") && misspelt(U"zzz", analyse(U"zzz"), dictionary{}).empty());

    // completion
    auto const cs = [&](std::u32string const& t) { return complete(t, t.size(), w, parse_bibtex("@book{k1, title={Tea}, author={Ito}}"), { "letter" }); };
    CHECK(cs(U"see [[bet") && cs(U"see [[bet")->first == 6 && cs(U"see [[bet")->items[0].insert == U"20240101120000]]");
    CHECK(cs(U"a [@ito") && cs(U"a [@ito")->items[0].insert == U"@k1" && cs(U"#on")->items[0].insert == U"#one" && cs(U":let")->items[0].kind == completion_kind::Snippet);
    CHECK(cs(U"```py")->items[0].insert == U"python" && cs(U"# My Heading 1!\n[x](#head")->items[0].insert == U"my-heading-1");
    CHECK(!cs(U"plain") && !cs(U"") && !cs(U"# ") && !cs(U"[[a]] x"));

    // references
    {
        auto const f = parse_bibtex(R"(@book{a, file = {Full Text:files/12/A b.pdf:application/pdf;C\:\\x\\y.pdf}}
@book{b, file = {:C\:/x/y.pdf:PDF}} @book{c, file = {C:/z.pdf}})");
        CHECK((f.at("a").files == std::vector<std::string>{ "files/12/A b.pdf", "C:\\x\\y.pdf" }) && f.at("b").files.front() == "C:/x/y.pdf" && f.at("c").files.front() == "C:/z.pdf");
        fs::create_directories(base / "files");
        write_file(base / "files/p.pdf", "x");
        write_file(base / "files/p.exe", "x");
        CHECK(attachments({ "k", "", "", "", { "files/p.pdf", "files/p.exe", "files/none.pdf" } }, base / "b.bib") == std::vector<fs::path>{ (base / "files/p.pdf").lexically_normal() });
    }
    auto b = parse_bibtex("@comment{x}\n@article{doe2020, title = {The {Big} One}, author=\"Doe, J. and Roe, R.\", year = 2020}\n@book{k, date={1999-01-02}, title={T}}");
    CHECK(b.size() == 2 && b["doe2020"].summary() == "Doe, J.; Roe, R. (2020): The Big One" && b["k"].year == "1999");
    b = parse_csl_json(R"([{"id":"z","title":"T \u00e9","author":[{"family":"Z","given":"A"}],"issued":{"date-parts":[[2001,2]]}}])");
    CHECK(b["z"].summary() == "Z, A (2001): T \xC3\xA9");
    CHECK(prepare_export("a #t [[x|y]] [[z]] `#k`", true, true) == "a y z `#k`" && prepare_export("a #t [[z]]", false, false) == "a #t [[z]]");
    bool threw = false;
    try { parse_csl_json("[{\"id\":"); } catch (std::runtime_error const&) { threw = true; }
    CHECK(threw);
    try
    {
        auto const html = base / "a out.html";
        auto const r = run_process("pandoc", pandoc_arguments(base / "a.md", html, export_formats()[0], {}), base);
        CHECK(r.exitCode == 0 && read_file(html).value_or("").find("Alpha") != std::string::npos);
        if (r.exitCode != 0) std::cerr << r.output;
    }
    catch (std::exception const& e) { std::cout << "export not tested: " << e.what() << "\n"; }
    // files
    CHECK(valid_file_name("a b.md") && !valid_file_name("a/b") && !valid_file_name("CON.md") && !valid_file_name("a.") && !valid_file_name(""));
    CHECK(expand_file_name("%Y-%title.md", "a/b: c").substr(4) == "-a-b- c.md" && expand_file_name("%id", "").size() == 14);
    write_file(base / "t.md", "---\ntags: [one, onerous]\ntitle: one\n---\n#one #onerous [a](a.md) [[a]] [[a|a]] [a](sub/b.md)\n");
    w.refresh();
    for (auto const& c : rename_tag(w, "one", "uno")) write_file(c.path, c.contents);
    w.refresh();
    CHECK(read_file(base / "t.md")->starts_with("---\ntags: [uno, onerous]\ntitle: one\n---\n#uno #onerous") && w.tags()["uno"] == 3 && !w.tags().contains("one"));
    move_file(w, base / "a.md", base / "sub" / "new name.md");
    w.refresh();
    CHECK(read_file(base / "t.md")->find("[a](sub/new name.md) [[new name]] [[new name|a]] [a](sub/b.md)") != std::string::npos);
    CHECK(read_file(base / "sub" / "new name.md")->find("[b](b.md)") != std::string::npos && w.backlinks(base / "sub" / "new name.md").size() == 2);
    threw = false;
    try { move_file(w, base / "t.md", base / "sub" / "b.md"); } catch (std::runtime_error const&) { threw = true; }
    CHECK(threw && fs::exists(base / "t.md") && unused_path(base / "t.md") == base / "t-2.md");
#ifndef _WIN32
    ::setenv("XDG_DATA_HOME", (base / "data").c_str(), 1);
    move_to_trash(base / "t.md");
    CHECK(!fs::exists(base / "t.md") && fs::exists(base / "data/Trash/files/t.md") && read_file(base / "data/Trash/info/t.md.trashinfo")->find("t.md") != std::string::npos);
#endif
    save_project(base, { "Book", { "sub/b.md", "sub/new name.md" }, { "HTML" }, "" });
    auto const pr = load_project(base);
    CHECK(pr && pr->title == "Book" && pr->files.size() == 2 && !load_project(base / "sub"));
    CHECK(pr && project_arguments(base, *pr, base / "o.html", export_formats()[0]).back() == path_to_utf8(base / "sub" / "new name.md"));
    remove_project(base);
    CHECK(!load_project(base));
    // a project saved under one of the program's previous names
    for (auto const previous : { ".fizzmd-project", ".ngmarkdown-project" })
    {
        save_project(base, { "Old", {}, {}, "" });
        fs::rename(base / ".fizznib-project", base / previous);
        CHECK(load_project(base) && load_project(base)->title == "Old");
        save_project(base, *load_project(base));
        CHECK(fs::exists(base / ".fizznib-project") && !fs::exists(base / previous));
        remove_project(base);
        CHECK(!load_project(base));
    }
    {
        writing_log l{ base / "log" };
        l.count("x", 100); l.count("x", 130); l.count("x", 120); l.set_target("x", { 500 }); l.set_target("y", { 3000, true }); l.set_target("z", { 9 }); l.set_target("z", { 0 }); l.save();
        writing_log const again{ base / "log" };
        CHECK(again.today() == 20 && again.target("x") == writing_target{ 500 } && again.average() == 20.0);
        CHECK(again.target("y") == (writing_target{ 3000, true }) && !again.target("z"));
    }
    pomodoro pm;
    pomodoro::clock::time_point const t0{};
    pm.start({}, t0);
    CHECK(!pm.update(t0 + std::chrono::minutes{ 24 }) && pm.update(t0 + std::chrono::minutes{ 25 }) && pm.current() == pomodoro::phase::ShortBreak && pm.done() == 1);
    CHECK(pm.progress(t0 + std::chrono::minutes{ 25 }) == 0.0 && pm.progress(t0 + std::chrono::minutes{ 30 }) == 1.0);
    fs::remove_all(root);
    std::cout << checks - failures << " of " << checks << " checks passed\n";
    return failures != 0;
}
