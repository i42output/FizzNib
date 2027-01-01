// FizzNib - the Markdown editor
// SPDX-License-Identifier: GPL-3.0-or-later
#include "editor.hpp"

#include <neogfx/app/i_app.hpp>
#include <neogfx/app/i_clipboard.hpp>
#include <neogfx/hid/i_keyboard.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <utility>

namespace fizznib
{
    namespace
    {
        // a look: the size (heading level), font style and colours of a character
        constexpr std::uint32_t Level = 0x7, Bold = 0x8, Italic = 0x10, Mono = 0x20, Shaded = 0x40, Marked = 0x80, Misspelt = 0x1000, ColorShift = 8, ColorMask = 0xF00, Faulty = 0x2000, Found = 0x4000, FoundHere = 0x8000, HardShift = 16, HardMask = 0xF0000 /* 1 to 11: how hard to read */;
        constexpr std::uint32_t Unknown = 0xFFFFFFFF;
        std::u32string normalized(std::string_view aUtf8, bool& aCrLf)
        {
            auto const t = to_utf32(aUtf8);
            std::u32string r;
            r.reserve(t.size());
            aCrLf = t.find(U"\r\n") != std::u32string::npos;
            for (std::size_t i = 0; i < t.size(); ++i)
                if (t[i] != U'\r') r += t[i];
                else if (i + 1 == t.size() || t[i + 1] != U'\n') r += U'\n';
            return r;
        }
    }

    std::optional<std::string> image_address(fs::path const& aFolder, std::string const& aTarget)
    {
        if (aTarget.empty() || aTarget.find("://") != std::string::npos || aTarget.starts_with("data:")) return {};
        std::error_code ec;
        auto path = (aFolder / path_from_utf8(aTarget)).lexically_normal();
        if (!fs::is_regular_file(path, ec))
        {
            // (a space may be written %20)
            std::string decoded;
            for (std::size_t i = 0; i < aTarget.size(); ++i)
                if (unsigned c = 0; aTarget[i] == '%' && i + 2 < aTarget.size() && std::from_chars(&aTarget[i + 1], &aTarget[i + 1] + 2, c, 16).ptr == &aTarget[i + 1] + 2) { decoded += static_cast<char>(c); i += 2; }
                else decoded += aTarget[i];
            path = (aFolder / path_from_utf8(decoded)).lexically_normal();
            if (!fs::is_regular_file(path, ec)) return {};
        }
        // % is decoded when the image is loaded
        std::string uri = "file:///";
        for (char const c : path_to_utf8(path.generic_u8string())) if (c == '%') uri += "%25"; else uri += c;
        return uri;
    }

    editor::editor(ng::i_layout& aLayout, fs::path const& aPath, editor_colors const& aPalette) :
        ng::text_edit{ aLayout, ng::text_edit_caps::MultiLine | ng::text_edit_caps::AllowExternalResources /* images */, ng::frame_style::NoFrame },
        iPath{ aPath },
        iColors{ aPalette },
        iStyler{ *this, [this](ng::widget_timer& aTimer) { aTimer.again(); if (std::exchange(iPreviewsPending, false) && !iStylePending) show_previews(); if (std::exchange(iCentrePending, false)) centre_caret(); if (iScroll && !iLoading && !iStylePending && !effectively_hidden()) scroll_view_to(*this, *iScroll); check_hover(); if (iStylePending && !iLoading && !effectively_hidden() /* (it can wait until it's seen) */ && std::chrono::steady_clock::now() - iChanged >= iPause) restyle(); }, std::chrono::milliseconds{ 30 } },
        iLoader{ *this, [this](ng::widget_timer& aTimer)
            {
                aTimer.again();
                if (!iLoading) return;
                // pieces that take about as long as everything else does between them, within what isn't noticed
                auto const started = std::chrono::steady_clock::now();
                auto const target = std::clamp(std::chrono::duration<double>(started - iLoading->last).count(), 0.05, 0.2);
                auto const piece = iLoading->piece;
                load_more(piece);
                if (!iLoading) return;
                iLoading->last = std::chrono::steady_clock::now();
                auto const took = std::max(std::chrono::duration<double>(iLoading->last - started).count(), 0.001);
                iLoading->piece = static_cast<std::size_t>(std::clamp(static_cast<double>(piece) * std::clamp(target / took, 0.5, 2.0), 8192.0, 1048576.0));
            }, std::chrono::milliseconds{ 10 } }
    {
        set_size_policy(ng::size_constraint::Expanding);
        // (Tab goes to a table's next cell and a snippet's next stop, or is a tab, rather than leaving the editor)
        set_focus_policy(focus_policy() | ng::focus_policy::ConsumeTabKey);
        set_undo_limit(0); // (the editor has its own, which leaves styling out)
        set_padding(ng::padding{ 24.0_dip, 16.0_dip });
        iEvents += TextChanged([this]() { if (!iBusy) text_changed(); });
        iEvents += cursor().PositionChanged([this]() { if (iBusy) return; iScroll.reset(); iCentrePending = iOptions.typewriter; reveal_caret(); if (iFocusMode && focused() != iFocused) iStylePending = true; iPreviewsPending = true; if (on_moved) on_moved(); });
    }

    editor::~editor()
    {
        iStyler.cancel();
        iLoader.cancel();
    }

    bool editor::load()
    {
        std::error_code ec;
        auto const modified = fs::last_write_time(iPath, ec);
        auto const contents = read_file(iPath);
        if (!contents) return false;
        iModified = modified;
        iText = normalized(*contents, iCrLf);
        iLineStarts.clear();
        iSavedText = iText;
        iUndo.clear();
        iRedo.clear();
        iGrammar.clear();
        iImages.clear();
        iAnalysis = analyse(iText);
        set_hidden_text({});
        if (iText.size() < 200000)
            set_all_text(iText);
        else
        {
            iLooks = looks();
            iLoading.emplace();
            iLoading->runs = styled_runs(iText, iLoading->utf8);
            set_read_only(true);
            load_more(iLoading->piece);
        }
        cursor().set_position(0);
        return true;
    }

    bool editor::reload()
    {
        finish_loading();
        std::error_code ec;
        auto const modified = fs::last_write_time(iPath, ec);
        auto const contents = read_file(iPath);
        if (!contents) return false;
        auto const now = normalized(*contents, iCrLf);
        // only what's different is replaced
        auto const limit = std::min(now.size(), iText.size());
        std::size_t head = 0, tail = 0;
        while (head < limit && now[head] == iText[head]) ++head;
        while (tail < limit - head && now[now.size() - 1 - tail] == iText[iText.size() - 1 - tail]) ++tail;
        if (now != iText)
        {
            auto const at = std::min(selected().first, now.size());
            apply({ head, iText.size() - tail, now.substr(head, now.size() - tail - head), { at, at } });
        }
        iModified = modified;
        iSavedText = iText;
        return true;
    }

    void editor::save_copy(fs::path const& aPath) const
    {
        auto contents = to_utf8(iText);
        if (iCrLf)
        {
            std::string r;
            for (char c : contents) { if (c == '\n') r += '\r'; r += c; }
            contents = std::move(r);
        }
        write_file(aPath, contents);
    }

    void editor::save()
    {
        save_copy(iPath);
        std::error_code ec;
        iModified = fs::last_write_time(iPath, ec);
        iSavedText = iText;
    }

    bool editor::changed_on_disk() const
    {
        std::error_code ec;
        auto const modified = fs::last_write_time(iPath, ec);
        return !ec && modified != iModified;
    }

    void editor::set_colors(editor_colors const& aPalette)
    {
        if (iColors == aPalette) return;
        iColors = aPalette;
        show_mode();
        iStyles.clear();
        auto const position = cursor().position();
        set_all_text(iText);
        cursor().set_position(position);
    }

    void editor::set_text_font(ng::font_info const& aFont)
    {
        try { set_font(ng::font{ aFont }); }
        catch (std::exception const&) { return; } // (no such font: as it was)
        iStyles.clear();
        auto const position = cursor().position();
        set_all_text(iText);
        cursor().set_position(position);
    }

    void editor::set_line_numbers(bool aShow)
    {
        if (iLineNumbers == aShow) return;
        iLineNumbers = aShow;
        set_padding(ng::padding{ aShow ? 64.0_dip : 24.0_dip, 16.0_dip, 24.0_dip, 16.0_dip });
        update();
    }

    void editor::set_focus_mode(bool aFocus)
    {
        iFocusMode = aFocus;
        iStylePending = true;
    }

    std::pair<std::size_t, std::size_t> editor::focused() const
    {
        auto const at = selected().last;
        auto const before = at == 0 ? std::u32string::npos : iText.rfind(U'\n', at - 1);
        return { before == std::u32string::npos ? 0 : before + 1, std::min(iText.find(U'\n', at), iText.size()) };
    }

    void editor::paint(ng::i_graphics_context& aGc) const
    {
        ng::text_edit::paint(aGc);
        if (iOptions.whitespace) paint_whitespace(aGc);
        paint_tools(aGc);
        auto const area = client_rect();
        auto const line_at = [&](std::size_t p) -> std::optional<ng::rect>
            {
                if (iLoading && p >= iLoading->characters) return {};
                return line_rect(static_cast<position_type>(std::min(p, iText.size())));
            };
        auto const at = [&](heading const& h) { return line_at(h.position); };
        for (auto h = std::partition_point(iAnalysis.headings.begin(), iAnalysis.headings.end(), [&](heading const& h) { auto const line = at(h); return line && line->bottom() < area.top(); });
            h != iAnalysis.headings.end(); ++h)
        {
            auto const line = at(*h);
            if (!line) continue;
            if (line->top() > area.bottom()) break;
            if (line->height() == 0.0) continue;
            auto const index = static_cast<std::size_t>(h - iAnalysis.headings.begin());
            if (auto const [first, last] = body(index); first >= last) continue;
            // pointing down when open, right when folded
            auto const r = 3.0_dip;
            auto const x = fold_marker_x(), y = std::floor(line->center().y);
            bool const closed = folded(index);
            ng::pen const pen{ iColors[static_cast<std::size_t>(closed ? hue::Heading : hue::Muted)], 1.5_dip };
            auto const tip = closed ? ng::point{ x + r / 2.0, y } : ng::point{ x, y + r / 2.0 };
            aGc.draw_line(closed ? ng::point{ x - r / 2.0, y - r } : ng::point{ x - r, y - r / 2.0 }, tip, pen);
            aGc.draw_line(tip, closed ? ng::point{ x - r / 2.0, y + r } : ng::point{ x + r, y - r / 2.0 }, pen);
        }
        if (!iLineNumbers) return;
        if (iLineStarts.empty())
        {
            iLineStarts.push_back(0);
            for (auto next = iText.find(U'\n'); next != std::u32string::npos; next = iText.find(U'\n', next + 1)) iLineStarts.push_back(next + 1);
        }
        auto const first = std::partition_point(iLineStarts.begin(), iLineStarts.end(), [&](std::size_t p)
            { auto const line = line_at(p); return line && line->bottom() < area.top(); });
        for (auto p = first; p != iLineStarts.end(); ++p)
        {
            auto const line = line_at(*p);
            if (!line) continue;
            if (line->top() > area.bottom()) break;
            if (line->height() == 0.0) continue; // folded
            ng::string const text{ std::to_string(p - iLineStarts.begin() + 1) };
            auto const width = aGc.text_extent(text, font()).cx;
            aGc.draw_text(ng::point{ 48.0_dip - width, line->top() }, text, font(), iColors[static_cast<std::size_t>(hue::Muted)]);
        }
    }

    void editor::paint_whitespace(ng::i_graphics_context& aGc) const
    {
        auto const area = client_rect();
        auto const until = std::min(iLoading ? iLoading->characters : iText.size(), iText.size());
        auto const last = static_cast<std::size_t>(std::max<position_type>(document_hit_test(area.bottom_right()), 0));
        std::optional<ng::rect> line;
        double from = 0.0;
        for (auto p = static_cast<std::size_t>(std::max<position_type>(document_hit_test(area.top_left()), 0)); p < until && p <= last; ++p)
        {
            if (iText[p] != U' ' && iText[p] != U'\t' && iText[p] != U'\u00A0') continue;
            auto const here = line_rect(static_cast<position_type>(p));
            if (!here || here->height() == 0.0) continue;
            if (!line || line->top() != here->top()) { line = here; from = here->left(); }
            // (the nearest place for the caret changes from before the character to after it at its middle)
            auto left = from, right = here->right();
            auto const y = here->center().y;
            while (right - left > 0.5)
                if (auto const x = (left + right) / 2.0; document_hit_test(ng::point{ x, y }) > static_cast<position_type>(p)) right = x; else left = x;
            from = right;
            if (right >= here->right() - 1.0) continue; // (it's where the line wraps)
            auto const x = std::floor(right), middle = std::floor(y);
            auto const color = iColors[static_cast<std::size_t>(hue::Muted)].with_alpha(0.6);
            if (iText[p] == U'\t')
            {
                auto const r = 2.5_dip; // (a tab can be as narrow as a space)
                ng::pen const pen{ color, 1.0_dip };
                aGc.draw_line(ng::point{ x - r, middle }, ng::point{ x + r, middle }, pen);
                aGc.draw_line(ng::point{ x + r / 2.0, middle - r / 2.0 }, ng::point{ x + r, middle }, pen);
                aGc.draw_line(ng::point{ x + r / 2.0, middle + r / 2.0 }, ng::point{ x + r, middle }, pen);
            }
            else aGc.fill_rect(ng::rect{ ng::point{ x - 1.0_dip, middle }, ng::size{ 2.0_dip, 2.0_dip } }, color);
        }
    }

    void editor::show_previews()
    {
        // (not until the mouse button is let go of: what moved under it would be selected)
        if (capturing()) return;
        // (they'd hide what's to be seen, and take too long to lay out in a very long text)
        std::vector<preview> wanted;
        if (iOptions.previews && !iOptions.whitespace && !iLoading && iText.size() < 200000)
        {
            auto const here = selected();
            for (auto const& s : iPreviews)
            {
                if (s.last > iText.size()) break;
                if (here.first <= s.last && here.last >= s.first) continue; // (it's being edited)
                for (auto const& p : s.parts)
                {
                    preview x{ static_cast<position_type>(p.first), static_cast<position_type>(p.last), preview::kind_e::Nothing, {}, {} };
                    if (p.kind == shown::what::Image)
                    {
                        auto known = iImages.find(p.source);
                        if (known == iImages.end() || !known->second) known = iImages.insert_or_assign(p.source, image_address(iPath.parent_path(), p.source)).first;
                        if (!known->second) continue; // (one from the web is only fetched by the rendered view)
                        x.kind = preview::kind_e::Image;
                        x.source = ng::string{ *known->second };
                        x.maximumHeight = 300.0_dip;
                    }
                    else if (p.kind != shown::what::Hidden)
                    {
                        x.kind = p.kind == shown::what::Math ? preview::kind_e::Math : preview::kind_e::DisplayMath;
                        x.source = ng::string{ p.source };
                    }
                    wanted.push_back(std::move(x));
                }
            }
        }
        set_previews(wanted);
    }

    void editor::set_grammar(std::vector<problem> aProblems)
    {
        iGrammar = std::move(aProblems);
        iStylePending = true;
    }

    void editor::move_problems(std::size_t aPosition, std::size_t aRemoved, std::size_t aInserted)
    {
        std::erase_if(iGrammar, [&](problem const& p) { return p.first < aPosition + aRemoved && p.last > aPosition; });
        for (auto& p : iGrammar)
            if (p.first >= aPosition + aRemoved) { p.first = p.first - aRemoved + aInserted; p.last = p.last - aRemoved + aInserted; }
    }

    // --- Vim's and Emacs' keys

    void editor::show_mode()
    {
        // (a wide caret is on a character, and a narrow one is before it)
        if (iOptions.keys == 1 && iVim.current() != vim_keys::mode::Insert) 
        {
            cursor().set_width(std::ceil(font().height() * 0.45));
            cursor().set_color(iColors[static_cast<std::size_t>(hue::Text)].with_alpha(0.5));
        }
        else
        {
            cursor().clear_wdith();
            cursor().set_color(neolib::none);
        }
        update();
    }

    bool editor::act(key_result const& aResult)
    {
        if (!aResult.handled) return false;
        if (aResult.copied) ng::service<ng::i_clipboard>().set_text(ng::string{ to_utf8(*aResult.copied) });
        if (aResult.change) { if (!read_only()) apply(*aResult.change); }
        else if (aResult.select)
        {
            cursor().set_position(static_cast<position_type>(aResult.select->first));
            if (aResult.select->last != aResult.select->first) cursor().set_position(static_cast<position_type>(aResult.select->last), false);
        }
        switch (aResult.action)
        {
        case key_action::None: break;
        case key_action::Undo: undo(ng::service<ng::i_clipboard>()); break;
        case key_action::Redo: redo(ng::service<ng::i_clipboard>()); break;
        default: if (on_key_action) on_key_action(aResult.action);
        }
        show_mode();
        if (on_moved) on_moved();
        return true;
    }

    bool editor::press(char32_t aKey, bool aControl, bool aAlt)
    {
        auto const anchor = std::min(static_cast<std::size_t>(cursor().anchor()), iText.size()), caret = std::min(static_cast<std::size_t>(cursor().position()), iText.size());
        if (iOptions.keys == 2) return act(iEmacs.press(aKey, aControl, aAlt, iText, anchor, caret));
        if (iOptions.keys != 1 || aAlt) return false;
        auto& clipboard = ng::service<ng::i_clipboard>();
        bool const puts = (aKey == U'p' || aKey == U'P' || aKey == U'.') && iVim.current() != vim_keys::mode::Insert;
        return act(iVim.press(aKey, aControl, iText, anchor, caret, puts && clipboard.has_text() ? to_utf32(clipboard.text().to_std_string()) : std::u32string{}));
    }

    bool editor::wants(std::string const& aShortcut)
    {
        if (iOptions.keys == 0 || !has_focus() || !aShortcut.starts_with("Ctrl+") || aShortcut.size() != 6) return false;
        auto const key = static_cast<char32_t>(std::tolower(static_cast<unsigned char>(aShortcut.back())));
        if (iOptions.keys == 1 && (iVim.current() == vim_keys::mode::Insert || std::u32string_view{ U"rdufb" }.find(key) == std::u32string_view::npos)) return false;
        return press(key, true, false);
    }

    void editor::select_all()
    {
        // (Ctrl+A is the start of the line in Emacs; the menu's command still selects everything)
        if (iOptions.keys == 2 && ng::service<ng::i_keyboard>().is_key_pressed(ng::ScanCode_A) && press(U'a', true, false)) return;
        ng::text_edit::select_all();
    }

    void editor::focus_lost(ng::focus_reason aFocusReason)
    {
        iTools = false;
        ng::text_edit::focus_lost(aFocusReason);
    }

    // --- the toolbar beside the selection

    std::vector<ng::rect> editor::tools() const
    {
        auto const s = selected();
        if (!iTools || s.first == s.last || iLoading) return {};
        auto const to = line_rect(static_cast<position_type>(s.last));
        if (!to) return {};
        auto const area = client_rect();
        ng::size const button{ 28.0_dip, 24.0_dip };
        constexpr std::size_t Count = 6;
        // just above and to the right of where the mouse was let go of, or under it if there's no room
        auto const mouse = to->top_left() + iToolsAt;
        auto y = mouse.y - button.cy - 12.0_dip;
        if (y < area.top() + 4.0_dip) y = mouse.y + 24.0_dip;
        auto const x = std::floor(std::clamp(mouse.x + 12.0_dip, area.left() + 8.0_dip, std::max(area.left() + 8.0_dip, area.right() - button.cx * Count - 24.0_dip)));
        std::vector<ng::rect> result;
        for (std::size_t i = 0; i < Count; ++i) result.push_back(ng::rect{ ng::point{ x + button.cx * static_cast<double>(i), std::floor(y) }, button });
        return result;
    }

    ng::rect editor::tools_area() const
    {
        auto const places = tools();
        return places.empty() ? ng::rect{} : ng::rect{ places.front().top_left(), places.back().bottom_right() }.inflated(ng::size{ 4.0_dip, 2.0_dip });
    }

    ng::mouse_cursor editor::mouse_cursor() const
    {
        if (iTools && !capturing() && tools_area().contains(mouse_position())) return ng::mouse_system_cursor::Arrow;
        return ng::text_edit::mouse_cursor();
    }

    void editor::paint_tools(ng::i_graphics_context& aGc) const
    {
        auto const places = tools();
        if (places.empty()) return;
        auto const ink = iColors[static_cast<std::size_t>(hue::Text)];
        auto const all = tools_area();
        aGc.fill_rounded_rect(all, 4.0_dip, iColors[static_cast<std::size_t>(hue::Shade)].with_alpha(1.0));
        aGc.draw_rounded_rect(all, 4.0_dip, ng::pen{ iColors[static_cast<std::size_t>(hue::Muted)], 1.0 });
        ng::string const family{ font().family_name() };
        auto const size = 11.0;
        std::pair<char const*, ng::font_style> const names[]{ { "B", ng::font_style::Bold }, { "I", ng::font_style::Italic }, { "S", ng::font_style::Normal }, { "<>", ng::font_style::Normal }, { "H", ng::font_style::Normal }, { "[ ]", ng::font_style::Normal } };
        for (std::size_t i = 0; i < places.size(); ++i)
        {
            ng::font const f{ family, names[i].second, size };
            ng::string const text{ names[i].first };
            auto const extents = aGc.text_extent(text, f);
            auto const at = (places[i].center() - ng::point{ extents.cx / 2.0, extents.cy / 2.0 }).floor();
            if (i == 4) aGc.fill_rect(ng::rect{ at, extents }.inflated(ng::size{ 3.0_dip, 0.0 }), iColors[static_cast<std::size_t>(hue::Highlight)]);
            aGc.draw_text(at, text, f, ink);
            if (i == 2) aGc.draw_line(ng::point{ at.x - 2.0_dip, std::floor(places[i].center().y) }, ng::point{ at.x + extents.cx + 2.0_dip, std::floor(places[i].center().y) }, ng::pen{ ink, 1.0_dip });
        }
    }

    void editor::centre_caret()
    {
        auto const line = line_rect(static_cast<position_type>(cursor().position()));
        if (!line || iLoading) return;
        auto const move = line->center().y - client_rect().center().y;
        if (std::abs(move) > line->height() / 2.0) vertical_scrollbar().set_position(vertical_scrollbar().position() + move);
    }

    void editor::set_options(editor_options const& aOptions)
    {
        if (iOptions == aOptions) return;
        bool const looksChange = iOptions.problems != aOptions.problems || iOptions.readability != aOptions.readability;
        if (iOptions.keys != aOptions.keys) iVim = {};
        iOptions = aOptions;
        show_mode();
        if (!iStylePending) show_previews();
        iCentrePending = iOptions.typewriter;
        if (looksChange) iStylePending = true;
        update();
    }

    bool editor::can_paste() const
    {
        return ng::text_edit::can_paste() || (on_paste_image && !read_only() && ng::service<ng::i_clipboard>().has_image());
    }

    void editor::paste(ng::i_clipboard& aClipboard)
    {
        finish_loading();
        if (on_paste_image && !aClipboard.has_text() && aClipboard.has_image()) on_paste_image(aClipboard.image());
        else ng::text_edit::paste(aClipboard);
    }

    bool editor::mouse_wheel_scrolled(ng::mouse_wheel aWheel, ng::point const& aPosition, ng::delta aDelta, ng::key_modifier aKeyModifier)
    {
        iScroll.reset();
        if (on_zoom && aWheel == ng::mouse_wheel::Vertical && (aKeyModifier & ng::key_modifier::CTRL) != ng::key_modifier::None && aDelta.dy != 0.0)
        {
            on_zoom(aDelta.dy > 0.0 ? 1 : -1);
            return true;
        }
        return ng::text_edit::mouse_wheel_scrolled(aWheel, aPosition, aDelta, aKeyModifier);
    }

    scroll_place scrolled_to(ng::text_edit const& aView)
    {
        if (aView.vertical_scrollbar().position() <= 0.0) return {};
        auto const area = aView.client_rect(false);
        auto const at = aView.document_hit_test(area.top_left() + ng::point{ 1.0, 1.0 });
        auto const line = aView.line_rect(at);
        if (!line) return {};
        return { static_cast<std::size_t>(at), std::round((line->top() - area.top()) / aView.dpi_scale_factor() * 100.0) / 100.0 };
    }

    void scroll_view_to(ng::text_edit& aView, scroll_place const& aPlace)
    {
        auto& bar = aView.vertical_scrollbar();
        if (aPlace == scroll_place{}) { if (bar.position() != 0.0) bar.set_position(0.0); return; }
        // (the text may be shorter now)
        if (auto const line = aView.line_rect(static_cast<ng::text_edit::position_type>(std::min(aPlace.top, static_cast<std::size_t>(aView.document_length())))))
            if (auto const move = line->top() - aView.client_rect(false).top() - aPlace.offset * aView.dpi_scale_factor(); std::abs(move) >= 1.0)
                bar.set_position(bar.position() + move);
    }

    std::size_t editor::caret() const { return iLoading ? iLoading->goTo.value_or(std::pair<std::size_t, std::size_t>{}).first : static_cast<std::size_t>(cursor().position()); }

    scroll_place editor::scrolled() const { return iScroll ? *iScroll : iLoading ? scroll_place{} : scrolled_to(*this); }

    void editor::set_place(std::size_t aCaret, scroll_place const& aScrolled)
    {
        if (aCaret != 0) go_to(aCaret, 0, false);
        iScroll = aScrolled;
    }

    void editor::go_to(std::size_t aPosition, std::size_t aLength, bool aFocus)
    {
        if (aFocus) iScroll.reset(); // (this is what's to be seen)
        auto const scroll = iScroll; // (moving the caret forgets it)
        if (iLoading)
        {
            iLoading->goTo.emplace(aPosition, aLength);
            iLoading->focus = aFocus;
            if (aFocus) set_focus();
            return;
        }
        auto const first = std::min(aPosition, iText.size());
        cursor().set_position(static_cast<position_type>(first));
        if (aLength != 0) cursor().set_position(static_cast<position_type>(std::min(first + aLength, iText.size())), false);
        if (aFocus) set_focus();
        iScroll = scroll;
    }

    fizznib::selection editor::selected() const
    {
        auto const a = static_cast<std::size_t>(cursor().anchor()), p = static_cast<std::size_t>(cursor().position());
        return { std::min({ a, p, iText.size() }), std::min(std::max(a, p), iText.size()) };
    }

    void editor::apply(edit const& aEdit)
    {
        finish_loading();
        iBusy = true;
        delete_text(static_cast<position_type>(aEdit.first), static_cast<position_type>(aEdit.last));
        if (!aEdit.text.empty()) insert_text(static_cast<position_type>(aEdit.first), to_utf8(aEdit.text));
        cursor().set_position(static_cast<position_type>(aEdit.select.first));
        if (aEdit.select.last != aEdit.select.first) cursor().set_position(static_cast<position_type>(aEdit.select.last), false);
        iBusy = false;
        text_changed();
        // all of the text put in has no style yet, even where it's the same as the text that it replaced
        auto const styled = std::min(aEdit.first + aEdit.text.size(), iLooks.size());
        std::fill(iLooks.begin() + static_cast<std::ptrdiff_t>(std::min(aEdit.first, styled)), iLooks.begin() + static_cast<std::ptrdiff_t>(styled), Unknown);
        iStylePending = true;
        reveal_caret();
    }

    void editor::replace_all_text(std::u32string const& aText)
    {
        auto const at = std::min(selected().first, aText.size());
        apply({ 0, iText.size(), aText, { at, at } });
    }

    bool editor::find_next(find_query const& aQuery, bool aForward)
    {
        finish_loading();
        auto const found = find_all(iText, to_utf32(aQuery.what), aQuery.options);
        if (found.empty())
        {
            show_found({});
            return false;
        }
        auto const at = iFoundHere.value_or(std::pair{ selected().first, selected().last });
        auto next = found.end();
        if (aForward)
        {
            next = std::find_if(found.begin(), found.end(), [&](auto const& f) { return f.first >= at.second; });
            if (next == found.end()) next = found.begin();
        }
        else
        {
            while (next != found.begin() && std::prev(next)->second > at.first) --next;
            next = std::prev(next == found.begin() ? found.end() : next);
        }
        cursor().set_position(static_cast<position_type>(next->second));
        show_found(*next);
        return true;
    }

    std::size_t editor::mark_all(std::optional<find_query> const& aQuery)
    {
        if (iMarked == aQuery && !aQuery) return 0;
        iMarked = aQuery;
        iStylePending = true;
        return aQuery ? find_all(iText, to_utf32(aQuery->what), aQuery->options).size() : 0;
    }

    void editor::show_found(std::optional<std::pair<std::size_t, std::size_t>> const& aFound)
    {
        // (not selected until the text has the keyboard: what's selected is hard to see until then)
        if (iFoundHere == aFound) return;
        auto const change = [&](std::pair<std::size_t, std::size_t> const& aRange, bool aOn)
        {
            iBusy = true;
            for (auto i = aRange.first; i < std::min(aRange.second, iLooks.size());)
            {
                auto e = i;
                while (e < std::min(aRange.second, iLooks.size()) && iLooks[e] == iLooks[i]) ++e;
                if (iLooks[i] != Unknown)
                {
                    auto const now = aOn ? iLooks[i] | FoundHere : iLooks[i] & ~FoundHere;
                    apply_style(static_cast<position_type>(i), static_cast<position_type>(e), to_style(now));
                    std::fill(iLooks.begin() + static_cast<std::ptrdiff_t>(i), iLooks.begin() + static_cast<std::ptrdiff_t>(e), now);
                }
                i = e;
            }
            iBusy = false;
        };
        auto const position = cursor().position(), anchor = cursor().anchor();
        if (iFoundHere) change(*iFoundHere, false);
        iFoundHere = aFound;
        if (iFoundHere) change(*iFoundHere, true);
        if (cursor().position() != position || cursor().anchor() != anchor)
        {
            iBusy = true;
            cursor().set_position(anchor);
            if (position != anchor) cursor().set_position(position, false);
            iBusy = false;
        }
    }

    void editor::focus_gained(ng::focus_reason aFocusReason)
    {
        ng::text_edit::focus_gained(aFocusReason);
        if (aFocusReason == ng::focus_reason::ClickClient) show_found({}); // (the click says where the caret goes)
        else select_found();
    }

    void editor::select_found()
    {
        if (!iFoundHere) return;
        auto const [first, last] = *iFoundHere;
        show_found({});
        cursor().set_position(static_cast<position_type>(first));
        cursor().set_position(static_cast<position_type>(last), false);
    }

    bool editor::replace_found(find_query const& aQuery)
    {
        auto const s = iFoundHere ? selection{ iFoundHere->first, iFoundHere->second } : selected();
        auto const found = find_all(iText, to_utf32(aQuery.what), aQuery.options);
        if (s.first == s.last || std::find(found.begin(), found.end(), std::pair{ s.first, s.last }) == found.end()) return false;
        auto const text = replacement(std::u32string_view{ iText }.substr(s.first, s.last - s.first), to_utf32(aQuery.what), to_utf32(aQuery.with), aQuery.options);
        show_found({});
        apply({ s.first, s.last, text, { s.first + text.size(), s.first + text.size() } });
        return true;
    }

    std::size_t editor::replace_all(find_query const& aQuery)
    {
        auto const what = to_utf32(aQuery.what), with = to_utf32(aQuery.with);
        auto const found = find_all(iText, what, aQuery.options);
        if (found.empty()) return 0;
        show_found({});
        std::u32string result;
        std::size_t from = 0;
        for (auto const& [first, last] : found)
        {
            result.append(iText, from, first - from).append(replacement(std::u32string_view{ iText }.substr(first, last - first), what, with, aQuery.options));
            from = last;
        }
        replace_all_text(result.append(iText, from));
        return found.size();
    }

    double editor::fold_marker_x() const { return iLineNumbers ? 56.0_dip : 13.0_dip; }

    std::pair<std::size_t, std::size_t> editor::body(std::size_t aHeading) const
    {
        auto const& headings = iAnalysis.headings;
        auto const newline = iText.find(U'\n', headings[aHeading].position);
        auto const next = std::find_if(headings.begin() + static_cast<std::ptrdiff_t>(aHeading) + 1, headings.end(), [&](heading const& h) { return h.level <= headings[aHeading].level; });
        return { newline == std::u32string::npos ? iText.size() : newline + 1, std::min(next == headings.end() ? iText.size() : next->position, iText.size()) };
    }

    bool editor::folded(std::size_t aHeading) const
    {
        auto const [first, last] = body(aHeading);
        return first < last && is_hidden(static_cast<position_type>(first)) && !is_hidden(static_cast<position_type>(iAnalysis.headings[aHeading].position));
    }

    void editor::set_folded(std::vector<std::size_t> const& aHeadings, bool aFold)
    {
        if (aHeadings.empty()) return;
        finish_loading();
        std::vector<std::pair<position_type, position_type>> bodies, ranges;
        for (auto const h : aHeadings)
            if (auto const [first, last] = body(h); first < last) bodies.emplace_back(static_cast<position_type>(first), static_cast<position_type>(last));
        if (aFold)
        {
            // the caret stays in sight, on the heading's line
            auto const caret = static_cast<position_type>(cursor().position());
            std::optional<position_type> to;
            for (auto const& [first, last] : bodies)
                if (caret >= first && (caret < last || last == static_cast<position_type>(iText.size())) && (!to || first - 1 < *to)) to = first - 1;
            if (to) cursor().set_position(*to);
            bodies.insert(bodies.end(), hidden_text().begin(), hidden_text().end());
            std::sort(bodies.begin(), bodies.end());
            for (auto const& b : bodies)
                if (!ranges.empty() && b.first < ranges.back().second) ranges.back().second = std::max(ranges.back().second, b.second);
                else ranges.push_back(b);
        }
        else
            for (auto range : hidden_text())
            {
                for (auto const& [first, last] : bodies)
                {
                    if (last <= range.first || first >= range.second) continue;
                    if (range.first < first) ranges.emplace_back(range.first, first);
                    range.first = std::min(last, range.second);
                }
                if (range.first < range.second) ranges.push_back(range);
            }
        set_hidden_text(ranges);
        update();
    }

    void editor::fold(bool aFold)
    {
        settle();
        auto const& headings = iAnalysis.headings;
        auto const after = std::partition_point(headings.begin(), headings.end(), [&](heading const& h) { return h.position <= selected().last; });
        if (after != headings.begin()) set_folded({ static_cast<std::size_t>(after - headings.begin()) - 1 }, aFold);
    }

    void editor::fold_all(bool aFold)
    {
        settle();
        if (!aFold) { set_hidden_text({}); update(); return; }
        std::vector<std::size_t> all;
        for (std::size_t i = 0; i < iAnalysis.headings.size(); ++i) all.push_back(i);
        set_folded(all, true);
    }

    void editor::check_folds()
    {
        if (hidden_text().empty()) return;
        auto ranges = hidden_text();
        std::erase_if(ranges, [&](auto const& r)
            {
                auto const h = std::partition_point(iAnalysis.headings.begin(), iAnalysis.headings.end(), [&](heading const& h) { return static_cast<position_type>(h.position) < r.first; });
                return h == iAnalysis.headings.begin() || static_cast<position_type>(body(static_cast<std::size_t>(h - iAnalysis.headings.begin()) - 1).first) != r.first;
            });
        set_hidden_text(ranges);
    }

    void editor::reveal_caret()
    {
        if (iFolding || hidden_text().empty()) return;
        auto const caret = static_cast<position_type>(cursor().position());
        if (!is_hidden(caret)) return;
        auto ranges = hidden_text();
        std::erase_if(ranges, [&](auto const& r) { return caret >= r.first && caret <= r.second; });
        iFolding = true;
        set_hidden_text(ranges);
        iFolding = false;
    }

    void editor::mouse_button_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        iScroll.reset();
        if (auto const places = tools(); aButton == ng::mouse_button::Left && !places.empty() && tools_area().contains(aPosition))
        {
            iToolPressed = true; // (even between them and its edge: what's selected stays so)
            for (std::size_t i = 0; i < places.size(); ++i)
                if (places[i].contains(aPosition) && on_tool)
                {
                    on_tool(static_cast<int>(i));
                    break;
                }
            return;
        }
        if (iTools) { iTools = false; update(); }
        if (aButton == ng::mouse_button::Left && std::abs(aPosition.x - fold_marker_x()) <= 8.0_dip)
        {
            settle();
            for (std::size_t i = 0; i < iAnalysis.headings.size(); ++i)
                if (auto const line = line_rect(static_cast<position_type>(iAnalysis.headings[i].position)); line && line->height() > 0.0 && aPosition.y >= line->top() && aPosition.y < line->bottom())
                {
                    set_folded({ i }, !folded(i));
                    return;
                }
        }
        ng::text_edit::mouse_button_clicked(aButton, aPosition, aKeyModifier);
    }

    // until the text is next analysed (which waits for a pause in typing), so that what's drawn beside headings stays beside them
    void editor::move_headings(std::size_t aPosition, std::u32string_view aRemoved, std::u32string_view aInserted)
    {
        for (auto& h : iAnalysis.headings)
            if (h.position >= aPosition + aRemoved.size() && (h.position != aPosition || (!aInserted.empty() && aInserted.back() == U'\n')))
                h.position = h.position - aRemoved.size() + aInserted.size();
            else if (h.position > aPosition) h.position = aPosition;
    }

    void editor::text_changed()
    {
        bool ignored;
        auto now = normalized(text().to_std_string_view(), ignored);
        if (now == iText) return;
        iFoundHere.reset();
        // what changed: all but the common start and end. What's after the caret comes first, as text that's the same as what it was put
        // beside (a copy of it, say) could otherwise be taken for it
        auto const limit = std::min(now.size(), iText.size());
        auto const after = now.size() - std::min(now.size(), static_cast<std::size_t>(cursor().position()));
        std::size_t head = 0, tail = 0;
        auto const grow_tail = [&](std::size_t aMost) { while (tail < aMost && now[now.size() - 1 - tail] == iText[iText.size() - 1 - tail]) ++tail; };
        grow_tail(std::min(limit, after));
        while (head < limit - tail && now[head] == iText[head]) ++head;
        grow_tail(limit - head);
        change c{ head, iText.substr(head, iText.size() - tail - head), now.substr(head, now.size() - tail - head), std::chrono::steady_clock::now() };
        iLooks.erase(iLooks.begin() + static_cast<std::ptrdiff_t>(head), iLooks.begin() + static_cast<std::ptrdiff_t>(head + c.removed.size()));
        iLooks.insert(iLooks.begin() + static_cast<std::ptrdiff_t>(head), c.inserted.size(), Unknown);
        move_headings(c.position, c.removed, c.inserted);
        move_problems(c.position, c.removed.size(), c.inserted.size());
        // a snippet's stops move with the text before them
        for (auto& stop : iStops)
            if (stop.first >= head + c.removed.size()) { stop.first += c.inserted.size() - c.removed.size(); stop.last += c.inserted.size() - c.removed.size(); }
            else if (stop.last > head) { iStops.clear(); break; }
        // typing is undone a word at a time
        auto const space = [](char32_t x) { return x == U' ' || x == U'\n' || x == U'\t'; };
        if (!iUndo.empty() && iRedo.empty() && c.removed.empty() && c.inserted.size() == 1 && iUndo.back().removed.empty() && !iUndo.back().inserted.empty() &&
            iUndo.back().position + iUndo.back().inserted.size() == c.position && c.when - iUndo.back().when < std::chrono::seconds{ 2 } &&
            !(space(iUndo.back().inserted.back()) && !space(c.inserted.front())))
        {
            iUndo.back().inserted += c.inserted;
            iUndo.back().when = c.when;
        }
        else
            iUndo.push_back(std::move(c));
        if (iUndo.size() > 1000) iUndo.erase(iUndo.begin());
        iRedo.clear();
        iText = std::move(now);
        iLineStarts.clear();
        iStylePending = true;
        iEdited = iChanged = std::chrono::steady_clock::now();
    }

    void editor::replay(change const& c, bool aUndo)
    {
        finish_loading();
        auto const& out = aUndo ? c.inserted : c.removed;
        auto const& in = aUndo ? c.removed : c.inserted;
        iBusy = true;
        auto const first = static_cast<position_type>(c.position);
        delete_text(first, first + static_cast<position_type>(out.size()));
        if (!in.empty()) insert_text(first, to_utf8(in));
        cursor().set_position(first + static_cast<position_type>(in.size()));
        iBusy = false;
        iFoundHere.reset();
        move_headings(c.position, out, in);
        move_problems(c.position, out.size(), in.size());
        iText.replace(c.position, out.size(), in);
        iEdited = std::chrono::steady_clock::now();
        iLineStarts.clear();
        iLooks.erase(iLooks.begin() + first, iLooks.begin() + first + static_cast<std::ptrdiff_t>(out.size()));
        iLooks.insert(iLooks.begin() + first, in.size(), Unknown);
        iStylePending = true;
        reveal_caret();
    }

    void editor::undo(ng::i_clipboard&)
    {
        if (iUndo.empty()) return;
        auto c = std::move(iUndo.back());
        iUndo.pop_back();
        replay(c, true);
        iRedo.push_back(std::move(c));
    }

    void editor::redo(ng::i_clipboard&)
    {
        if (iRedo.empty()) return;
        auto c = std::move(iRedo.back());
        iRedo.pop_back();
        replay(c, false);
        iUndo.push_back(std::move(c));
    }

    bool editor::text_input(ng::i_string const& aText)
    {
        finish_loading();
        iTools = false;
        auto const typed = to_utf32(aText.to_std_string_view());
        if (iOptions.keys == 1)
        {
            bool done = false;
            for (auto const c : typed) done = press(c, false, false) || done;
            if (done) return true;
        }
        if (iOptions.brackets && typed.size() == 1)
            if (auto const e = close_bracket(iText, iAnalysis, selected(), typed[0]))
            {
                // (stepping over one changes nothing, so there's nothing to undo)
                if (e->first == e->last && e->text.empty()) cursor().set_position(static_cast<position_type>(e->select.first));
                else apply(*e);
                return true;
            }
        if (iAutocorrect && typed.size() == 1)
            if (auto const s = selected(); s.first == s.last)
                // (the analysis may be a moment behind the text, so it's made again)
                if (auto const e = autocorrect(iText, analyse(iText), s.first, typed[0], *iAutocorrect))
                {
                    apply(*e);
                    return true;
                }
        return ng::text_edit::text_input(aText);
    }

    bool editor::next_cell(bool aForward)
    {
        auto const at = selected().last;
        auto t = table_at(iText, at);
        if (!t) return false;
        auto [row, column] = table_cell_at(iText, *t, at);
        auto const columns = t->alignments.size();
        if (aForward) { if (++column == columns) { column = 0; if (++row == t->rows.size()) insert_row(*t, row); } }
        else if (column > 0) --column;
        else if (row > 0) { --row; column = columns - 1; }
        auto const text = format_table(*t);
        // the cell's text, in the table as it now is
        std::size_t p = 0;
        for (std::size_t line = row == 0 ? 0 : row + 1; line > 0; --line) p = text.find(U'\n', p) + 1;
        for (std::size_t bars = 0; p < text.size(); ++p)
            if (text[p] == U'\\') ++p;
            else if (text[p] == U'|' && bars++ == column) break;
        p += 2;
        auto const& cell = t->rows[row][column];
        if (!cell.empty()) p = text.find(cell, p);
        apply({ t->first, t->last, text, { t->first + p, t->first + p + cell.size() } });
        return true;
    }

    void editor::edit_table(std::function<void(table&, std::size_t, std::size_t)> aChange)
    {
        auto const at = selected().last;
        auto t = table_at(iText, at);
        if (!t) return;
        auto const [row, column] = table_cell_at(iText, *t, at);
        aChange(*t, row, column);
        auto const text = format_table(*t);
        auto const caret = t->first + std::min(at - t->first, text.size());
        apply({ t->first, t->last, text, { caret, caret } });
    }

    void editor::transform_selection(transform aTransform)
    {
        auto s = selected();
        if (s.first == s.last) // the paragraph
        {
            auto const before = s.first == 0 ? std::u32string::npos : iText.rfind(U"\n\n", s.first - 1);
            s.first = before == std::u32string::npos ? 0 : before + 2;
            s.last = std::min(iText.find(U"\n\n", s.first), iText.size());
        }
        auto const text = apply_transform(std::u32string_view{ iText }.substr(s.first, s.last - s.first), aTransform);
        apply({ s.first, s.last, text, { s.first, s.first + text.size() } });
    }

    void editor::insert_snippet(std::string_view aSnippet, std::size_t aFirst)
    {
        auto const id = make_id();
        auto const now = to_utf32(id);
        auto const clip = ng::service<ng::i_clipboard>().has_text() ? to_utf32(ng::service<ng::i_clipboard>().text().to_std_string()) : std::u32string{};
        auto const s = expand_snippet(to_utf32(aSnippet), { { U"CURRENT_YEAR", now.substr(0, 4) }, { U"CURRENT_MONTH", now.substr(4, 2) }, { U"CURRENT_DATE", now.substr(6, 2) },
            { U"CURRENT_HOUR", now.substr(8, 2) }, { U"CURRENT_MINUTE", now.substr(10, 2) }, { U"CURRENT_SECOND", now.substr(12, 2) }, { U"CLIPBOARD", clip },
            { U"ZKN_ID", now }, { U"CURRENT_ID", extract_id({}, to_utf8(iText)).empty() ? to_utf32(extract_id(path_to_utf8(iPath.stem()), {})) : to_utf32(extract_id({}, to_utf8(iText))) },
            { U"FILENAME", to_utf32(path_to_utf8(iPath.filename())) }, { U"DIRECTORY", to_utf32(path_to_utf8(iPath.parent_path())) }, { U"FILE_EXTENSION", to_utf32(path_to_utf8(iPath.extension())) } });
        auto const last = selected().last;
        auto const first = std::min(aFirst, last);
        auto const at = [&](selection const& x) { return selection{ first + x.first, first + x.last }; };
        apply({ first, last, s.text, at(s.stops.front().where) });
        iStops.clear();
        for (auto i = s.stops.rbegin(); i + 1 != s.stops.rend(); ++i) iStops.push_back(at(i->where)); // (the next is at the back)
    }

    void editor::check_spelling(dictionary const* aDictionary)
    {
        iDictionary = aDictionary;
        iStylePending = true;
    }

    void editor::set_autocorrect(std::optional<autocorrect_options> const& aOptions) { iAutocorrect = aOptions; }

    bool editor::key_pressed(ng::scan_code_e aScanCode, ng::key_code_e aKeyCode, ng::key_modifier aKeyModifier)
    {
        iScroll.reset();
        finish_loading();
        auto const modifiers = aKeyModifier & (ng::key_modifier::CTRL | ng::key_modifier::SHIFT | ng::key_modifier::ALT);
        if (iOptions.keys != 0)
        {
            bool const control = (modifiers & ng::key_modifier::CTRL) != ng::key_modifier::None, alt = (modifiers & ng::key_modifier::ALT) != ng::key_modifier::None;
            char32_t key = 0;
            if (aScanCode >= ng::ScanCode_A && aScanCode <= ng::ScanCode_Z) key = control || alt ? U'a' + static_cast<char32_t>(aScanCode - ng::ScanCode_A) : 0; // (otherwise it's text)
            else if (aScanCode == ng::ScanCode_ESCAPE) key = static_cast<char32_t>(special_key::Escape);
            else if (iOptions.keys == 1 && iVim.current() != vim_keys::mode::Insert && (aScanCode == ng::ScanCode_RETURN || aScanCode == ng::ScanCode_KEYPAD_ENTER)) key = static_cast<char32_t>(special_key::Return);
            else if (iOptions.keys == 1 && iVim.current() != vim_keys::mode::Insert && aScanCode == ng::ScanCode_BACKSPACE) key = static_cast<char32_t>(special_key::Backspace);
            else if (control && aScanCode == ng::ScanCode_LEFTBRACKET) key = U'[';
            else if (control && aScanCode == ng::ScanCode_SLASH) key = U'/';
            else if (control && aScanCode == ng::ScanCode_SPACE && iOptions.keys == 2) key = U' ';
            if (key != 0 && !(control && alt) && press(key, control, alt)) return true;
        }
        if (aScanCode == ng::ScanCode_ESCAPE && iTools) { iTools = false; update(); }
        if (aScanCode == ng::ScanCode_SPACE && (modifiers & ng::key_modifier::CTRL) != ng::key_modifier::None && on_complete)
        {
            on_complete();
            return true;
        }
        if (aScanCode == ng::ScanCode_ESCAPE) iStops.clear();
        if (aScanCode == ng::ScanCode_BACKSPACE && modifiers == ng::key_modifier::None && iOptions.brackets)
            if (auto const e = remove_pair(iText, selected()))
            {
                apply(*e);
                return true;
            }
        if (aScanCode == ng::ScanCode_TAB && (modifiers & (ng::key_modifier::CTRL | ng::key_modifier::ALT)) == ng::key_modifier::None)
        {
            bool const forward = (modifiers & ng::key_modifier::SHIFT) == ng::key_modifier::None;
            if (forward && !iStops.empty())
            {
                auto const stop = iStops.back();
                iStops.pop_back();
                go_to(stop.first, stop.last - stop.first);
                return true;
            }
            if (next_cell(forward)) return true;
        }
        if ((aScanCode == ng::ScanCode_RETURN || aScanCode == ng::ScanCode_KEYPAD_ENTER) &&
            (aKeyModifier & (ng::key_modifier::CTRL | ng::key_modifier::SHIFT | ng::key_modifier::ALT)) == ng::key_modifier::None)
            if (auto const s = selected(); s.first == s.last)
                if (auto const next = continue_list(iText, s.first))
                {
                    apply(*next);
                    return true;
                }
        return ng::text_edit::key_pressed(aScanCode, aKeyCode, aKeyModifier);
    }

    void editor::mouse_button_double_clicked(ng::mouse_button aButton, ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        // (not the text under the tools: the first click has done what the tool does)
        if (iTools && tools_area().contains(aPosition))
        {
            iToolPressed = true;
            return;
        }
        ng::text_edit::mouse_button_double_clicked(aButton, aPosition, aKeyModifier);
    }

    void editor::mouse_button_released(ng::mouse_button aButton, ng::point const& aPosition)
    {
        if (std::exchange(iToolPressed, false)) return;
        ng::text_edit::mouse_button_released(aButton, aPosition);
        if (!iStylePending) show_previews();
        if (bool const wanted = aButton == ng::mouse_button::Left && iOptions.tools && !read_only() && selected().first != selected().last; wanted || iTools)
        {
            iTools = wanted;
            if (auto const line = line_rect(static_cast<position_type>(selected().last))) iToolsAt = aPosition - line->top_left();
            update();
        }
        if (aButton != ng::mouse_button::Left || !on_follow || (ng::service<ng::i_keyboard>().modifiers() & ng::key_modifier::CTRL) == ng::key_modifier::None) return;
        auto const at = selected().last;
        for (auto const& [list, wiki] : { std::pair{ &iAnalysis.wikiLinks, true }, std::pair{ &iAnalysis.links, false } })
            for (auto const& r : *list)
                if (at >= r.first && at < r.last)
                {
                    // (a copy: following the link may close this editor)
                    auto const target = r.target;
                    on_follow(target, wiki);
                    return;
                }
        for (auto const& s : iAnalysis.spans)
            if (s.kind == span_kind::Citation && at >= s.first && at <= s.last && on_citation)
            {
                on_citation(to_utf8(std::u32string_view{ iText }.substr(s.first + 1, s.last - s.first - 1)));
                return;
            }
    }

    void editor::mouse_moved(ng::point const& aPosition, ng::key_modifier aKeyModifier)
    {
        ng::text_edit::mouse_moved(aPosition, aKeyModifier);
        if (iRests && iRests->first == aPosition) return;
        iTooltip.reset();
        if (on_hover && !capturing() && !tools_area().contains(aPosition)) iRests.emplace(aPosition, std::chrono::steady_clock::now());
        else iRests.reset();
    }

    void editor::mouse_left()
    {
        iRests.reset();
        iTooltip.reset();
        ng::text_edit::mouse_left();
    }

    void editor::check_hover()
    {
        if (!iRests || iTooltip || std::chrono::steady_clock::now() - iRests->second < std::chrono::milliseconds{ 600 }) return;
        auto const [at, inside] = document_hit_test_ex(iRests->first);
        iRests.reset(); // (once, until it moves)
        if (!inside || iLoading) return;
        if (auto const text = on_hover(static_cast<std::size_t>(std::max<position_type>(at, 0))))
        {
            iTooltip = std::make_unique<ng::tooltip>(*this, ng::string{ *text });
            iTooltip->show(true);
        }
    }

    std::vector<editor::look> editor::looks() const
    {
        std::vector<look> result(iText.size(), 0);
        for (auto const& s : iAnalysis.spans)
        {
            look set = 0;
            std::optional<hue> color;
            switch (s.kind)
            {
            case span_kind::Heading1: case span_kind::Heading2: case span_kind::Heading3: case span_kind::Heading4: case span_kind::Heading5: case span_kind::Heading6:
                set = (static_cast<look>(s.kind) - static_cast<look>(span_kind::Heading1) + 1) | Bold; color = hue::Heading; break;
            case span_kind::Strong: set = Bold; break;
            case span_kind::Emphasis: set = Italic; break;
            case span_kind::StrongEmphasis: set = Bold | Italic; break;
            case span_kind::Highlight: set = Marked; break;
            case span_kind::Code: set = Mono | Shaded; color = hue::Code; break;
            case span_kind::CodeBlock: set = Mono | Shaded; break;
            case span_kind::Math: set = Mono; color = hue::Citation; break;
            case span_kind::Table: set = Mono; break;
            case span_kind::FrontMatter: set = Mono; color = hue::Muted; break;
            case span_kind::Quote: color = hue::Quote; break;
            case span_kind::ListMarker: set = Bold; color = hue::ListMarker; break;
            case span_kind::Link: case span_kind::WikiLink: color = hue::Link; break;
            case span_kind::Tag: color = hue::Tag; break;
            case span_kind::Citation: case span_kind::Footnote: color = hue::Citation; break;
            case span_kind::Rule: case span_kind::Strikethrough: case span_kind::Comment: case span_kind::Markup: color = hue::Muted; break;
            }
            for (auto i = s.first; i < std::min(s.last, result.size()); ++i)
            {
                result[i] |= set;
                if (color) result[i] = (result[i] & ~ColorMask) | (static_cast<look>(*color) << ColorShift);
            }
        }
        if (iFocusMode)
        {
            auto const [first, last] = focused();
            for (std::size_t i = 0; i < result.size(); ++i)
                if (i < first || i >= last) result[i] = (result[i] & ~ColorMask) | (static_cast<look>(hue::Muted) << ColorShift);
        }
        if (iDictionary)
            for (auto const& [first, last] : misspelt(iText, iAnalysis, *iDictionary))
                for (auto i = first; i < last; ++i) result[i] |= Misspelt;
        iProblems = iOptions.problems ? lint(iText, iAnalysis) : std::vector<problem>{};
        iProblems.insert(iProblems.end(), iGrammar.begin(), iGrammar.end());
        for (auto const& p : iProblems)
            for (auto i = p.first; i < std::min(p.last, result.size()); ++i) result[i] |= Faulty;
        if (iMarked)
            try
            {
                for (auto const& [first, last] : find_all(iText, to_utf32(iMarked->what), iMarked->options))
                    for (auto i = first; i < last; ++i) result[i] |= Found;
            }
            catch (std::exception const&) {}
        if (iFoundHere)
            for (auto i = iFoundHere->first; i < std::min(iFoundHere->second, result.size()); ++i) result[i] |= FoundHere;
        if (iOptions.readability)
            for (auto const& s : readability(iText, iAnalysis, *iOptions.readability))
                for (auto i = s.first; i < std::min(s.last, result.size()); ++i) result[i] |= static_cast<look>(s.difficulty + 1) << HardShift;
        return result;
    }

    ng::text_edit::style const& editor::to_style(look aLook)
    {
        if (auto const s = iStyles.find(aLook); s != iStyles.end()) return s->second;
        static constexpr double sizes[] = { 1.0, 1.7, 1.45, 1.25, 1.12, 1.0, 1.0 };
        ng::text_edit::character_style c;
        auto const& base = font();
        auto fontStyle = ng::font_style::Normal;
        if (aLook & Bold) fontStyle = (aLook & Italic) ? ng::font_style::BoldItalic : ng::font_style::Bold;
        else if (aLook & Italic) fontStyle = ng::font_style::Italic;
        if (aLook & (Level | Bold | Italic | Mono | Misspelt | Faulty))
        {
#ifdef _WIN32
            auto const mono = "Consolas";
#else
            auto const mono = "DejaVu Sans Mono";
#endif
            auto const size = base.size() * sizes[aLook & Level];
            auto const f = ng::font{ (aLook & Mono) ? ng::string{ mono } : ng::string{ base.family_name() }, fontStyle, size };
            c.set_font((aLook & (Misspelt | Faulty)) ? f.with_underline(true) : f);
        }
        c.set_text_color(iColors[(aLook & ColorMask) >> ColorShift]);
        if (aLook & FoundHere)
        {
            c.set_paper_color(ng::color{ 255, 150, 50 });
            c.set_text_color(ng::color{ 0, 0, 0 });
        }
        else if (aLook & Found)
        {
            c.set_paper_color(ng::color{ 255, 220, 90 });
            c.set_text_color(ng::color{ 0, 0, 0 });
        }
        else if (aLook & Marked) c.set_paper_color(iColors[static_cast<std::size_t>(hue::Highlight)]);
        else if (aLook & HardMask)
        {
            // green to red
            auto const hard = (((aLook & HardMask) >> HardShift) - 1) / 10.0;
            c.set_paper_color(ng::color::from_hsv(120.0 * (1.0 - hard), 0.8, 0.8).with_alpha(0.3));
        }
        else if (aLook & Shaded) c.set_paper_color(iColors[static_cast<std::size_t>(hue::Shade)]);
        return iStyles.emplace(aLook, ng::text_edit::style{ c }).first->second;
    }

    std::vector<std::pair<std::ptrdiff_t, editor::look>> editor::styled_runs(std::u32string const& aText, std::string& aUtf8) const
    {
        std::vector<std::pair<std::ptrdiff_t, look>> runs;
        for (std::size_t i = 0; i < aText.size();)
        {
            auto e = i;
            while (e < aText.size() && iLooks[e] == iLooks[i]) ++e;
            aUtf8 += to_utf8(std::u32string_view{ aText }.substr(i, e - i));
            runs.emplace_back(static_cast<std::ptrdiff_t>(aUtf8.size()), iLooks[i]);
            i = e;
        }
        return runs;
    }

    void editor::load_more(std::size_t aBytes)
    {
        auto& l = *iLoading;
        auto const start = l.done;
        // (whole paragraphs, as each is laid out as one)
        auto const newline = aBytes < l.utf8.size() - start ? l.utf8.find('\n', start + aBytes) : std::string::npos;
        l.done = newline == std::string::npos ? l.utf8.size() : newline + 1;
        ng::text_edit::format f;
        f.style = ng::text_edit::style_callback{ [&](std::ptrdiff_t) -> std::tuple<ng::text_edit::style const&, std::ptrdiff_t>
            {
                auto const& [last, look] = l.runs[l.run];
                if (last <= static_cast<std::ptrdiff_t>(l.done)) ++l.run;
                return { to_style(look), std::min(last, static_cast<std::ptrdiff_t>(l.done)) - static_cast<std::ptrdiff_t>(start) };
            } };
        ng::string const piece{ l.utf8.substr(start, l.done - start) };
        iBusy = true;
        if (start == 0) set_text(piece, f);
        else insert_text(static_cast<position_type>(l.characters), piece, f);
        iBusy = false;
        l.characters += static_cast<std::size_t>(std::count_if(piece.to_std_string_view().begin(), piece.to_std_string_view().end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
        if (l.done < l.utf8.size()) return;
        auto const goTo = l.goTo;
        auto const focus = l.focus;
        iLoading.reset();
        set_read_only(false);
        if (goTo) go_to(goTo->first, goTo->second, focus);
    }

    void editor::finish_loading()
    {
        if (iLoading) load_more(std::string::npos);
    }

    void editor::set_all_text(std::u32string const& aText)
    {
        auto const goTo = iLoading ? iLoading->goTo : std::nullopt;
        auto const focus = iLoading && iLoading->focus;
        if (iLoading) set_read_only(false);
        iLoading.reset();
        iBusy = true;
        iLooks = looks();
        if (aText.empty())
            clear();
        else
        {
            std::string utf8;
            auto const runs = styled_runs(aText, utf8);
            auto next = runs.begin();
            ng::text_edit::format f;
            f.style = ng::text_edit::style_callback{ [&](std::ptrdiff_t) -> std::tuple<ng::text_edit::style const&, std::ptrdiff_t>
                {
                    auto const& run = *next++;
                    return { to_style(run.second), run.first };
                } };
            auto const folds = hidden_text();
            set_text(ng::string{ utf8 }, f);
            set_hidden_text(folds);
        }
        iBusy = false;
        iStylePending = false;
        iPreviews = fizznib::previews(aText, iAnalysis);
        show_previews();
        if (goTo) go_to(goTo->first, goTo->second, focus);
    }

    void editor::restyle()
    {
        iStylePending = false;
        auto const started = std::chrono::steady_clock::now();
        iAnalysis = analyse(iText);
        check_folds();
        iFocused = focused();
        auto const wanted = looks();
        std::vector<std::pair<std::size_t, std::size_t>> runs;
        for (std::size_t i = 0; i < wanted.size();)
        {
            if (wanted[i] == iLooks[i]) { ++i; continue; }
            auto e = i;
            while (e < wanted.size() && wanted[e] == wanted[i] && iLooks[e] != wanted[e]) ++e;
            runs.emplace_back(i, e);
            i = e;
        }
        auto const position = cursor().position(), anchor = cursor().anchor();
        if (runs.size() > 200)
            set_all_text(iText); // (each run styled on its own copies the text)
        else
        {
            iBusy = true;
            for (auto const& [first, last] : runs)
                apply_style(static_cast<position_type>(first), static_cast<position_type>(last), to_style(wanted[first]));
            iBusy = false;
            iLooks = wanted;
            iPreviews = fizznib::previews(iText, iAnalysis);
            show_previews();
        }
        if (cursor().position() != position || cursor().anchor() != anchor)
        {
            iBusy = true;
            cursor().set_position(anchor);
            if (position != anchor) cursor().set_position(position, false);
            iBusy = false;
        }
        if (on_changed) on_changed();
        iPause = std::min<std::chrono::steady_clock::duration>((std::chrono::steady_clock::now() - started) * 3, std::chrono::milliseconds{ 750 });
    }
}
