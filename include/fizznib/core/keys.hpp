// FizzNib - Vim's and Emacs' keys, as functions of a text and a selection
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/edit.hpp>

#include <optional>
#include <string>

namespace fizznib
{
    enum class special_key : char32_t { None = 0, Escape = 0xF0000, Return, Backspace, Tab };

    enum class key_action { None, Undo, Redo, Save, Close, Find, FindNext, FindPrevious, Command /* : */ };

    struct key_result
    {
        bool handled = false; // otherwise it's typed, or does what it usually does
        std::optional<edit> change;
        std::optional<selection> select; // first: where it's from, last: where the caret is (which may be before it)
        key_action action = key_action::None;
        std::optional<std::u32string> copied; // for the clipboard
    };

    class vim_keys
    {
    public:
        enum class mode { Normal, Insert, Visual, VisualLine };
        // aCaret and aAnchor are the same if nothing is selected; aClipboard is what p puts back
        key_result press(char32_t aKey, bool aControl, std::u32string_view aText, std::size_t aAnchor, std::size_t aCaret, std::u32string const& aClipboard);
        // what's typed after : (w, q, wq, x, a line number, or s/what/with/g and %s/what/with/g)
        static key_result command(std::string const& aCommand, std::u32string_view aText, std::size_t aCaret);
        mode current() const { return iMode; }
        std::string status() const; // the mode, and the keys so far
    private:
        struct range { std::size_t first, last; bool lines = false; };
        std::optional<std::size_t> motion(char32_t aKey, std::size_t aCount, bool aCounted, std::u32string_view t, std::size_t aCaret, bool aOperator, bool& aLines, bool& aInclusive);
        std::optional<range> object(char32_t aKind, char32_t aKey, std::u32string_view t, std::size_t aCaret) const;
        key_result operate(char32_t aOperator, range aRange, std::u32string_view t, std::size_t aCaret);
        key_result run(char32_t aKey, bool aControl, std::u32string_view t, std::size_t aAnchor, std::size_t aCaret, std::u32string const& aClipboard);
        void reset() { iCount = iOperatorCount = 0; iOperator = iPrefix = 0; iKeys.clear(); }
    private:
        mode iMode = mode::Normal;
        std::size_t iCount = 0, iOperatorCount = 0;
        char32_t iOperator = 0, iPrefix = 0;
        char32_t iFound = 0, iFindKind = 0; // for ; and ,
        std::u32string iKeys; // so far
        std::u32string iRegister;
        bool iRegisterLines = false;
        std::size_t iVisualAnchor = 0; // in visual mode the character there is selected too
        std::optional<std::size_t> iColumn; // that j and k keep to
        std::u32string iLastKeys; // the last change's, for .
        bool iRepeating = false;
    };

    // Ctrl+A, E, F, B, N, P, D, K, W, Y, T, Space and Alt+F, B, D, W, as in Emacs
    class emacs_keys
    {
    public:
        key_result press(char32_t aKey, bool aControl, bool aAlt, std::u32string_view aText, std::size_t aAnchor, std::size_t aCaret);
    private:
        std::u32string iKilled;
        bool iMark = false; // moving selects
        bool iKilling = false; // the last key killed text, so that the next adds to it
    };
}
