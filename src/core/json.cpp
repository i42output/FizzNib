// FizzNib - JSON
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/json.hpp>
#include <fizznib/core/markdown.hpp>

#include <stdexcept>

namespace fizznib
{
    namespace
    {
        class json_reader
        {
        public:
            json_reader(std::string_view t) : t{ t } {}
            json read() { auto r = value(0); ws(); if (p != t.size()) fail(); return r; }
        private:
            [[noreturn]] void fail() const { throw std::runtime_error{ "Invalid JSON at byte " + std::to_string(p) }; }
            void ws() { while (p < t.size() && std::string_view{ " \t\r\n" }.find(t[p]) != std::string_view::npos) ++p; }
            char peek() { ws(); if (p >= t.size()) fail(); return t[p]; }
            void expect(char c) { if (peek() != c) fail(); ++p; }
            unsigned hex()
            {
                if (p + 4 > t.size()) fail();
                unsigned v = 0;
                for (int i = 0; i < 4; ++i, ++p)
                {
                    char const c = t[p];
                    v = v * 16 + static_cast<unsigned>(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : (fail(), 0));
                }
                return v;
            }
            std::string string()
            {
                expect('"');
                std::string r;
                while (true)
                {
                    if (p >= t.size()) fail();
                    char const c = t[p++];
                    if (c == '"') return r;
                    if (c != '\\') { r += c; continue; }
                    if (p >= t.size()) fail();
                    char const e = t[p++];
                    if (e == 'u')
                    {
                        char32_t u = hex();
                        if (u >= 0xD800 && u < 0xDC00 && t.substr(p, 2) == "\\u") { p += 2; u = 0x10000 + ((u - 0xD800) << 10) + ((hex() - 0xDC00) & 0x3FF); }
                        r += to_utf8(std::u32string(1, u));
                    }
                    else r += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
                }
            }
            json value(int aDepth)
            {
                if (aDepth > 64) fail();
                json j;
                auto const c = peek();
                if (c == '"') { j.kind = json::type::Scalar; j.text = string(); }
                else if (c == '[' || c == '{')
                {
                    char const close = c == '[' ? ']' : '}';
                    j.kind = c == '[' ? json::type::Array : json::type::Object;
                    ++p;
                    if (peek() == close) { ++p; return j; }
                    while (true)
                    {
                        if (c == '{') { ws(); j.names.push_back(string()); expect(':'); }
                        j.items.push_back(value(aDepth + 1));
                        if (peek() == ',') { ++p; continue; }
                        expect(close);
                        break;
                    }
                }
                else
                {
                    auto const s = p;
                    while (p < t.size() && std::string_view{ ",]} \t\r\n" }.find(t[p]) == std::string_view::npos) ++p;
                    if (p == s) fail();
                    j.text = t.substr(s, p - s);
                    j.kind = j.text == "null" ? json::type::Null : json::type::Scalar;
                    if (j.text == "null") j.text.clear();
                }
                return j;
            }
        private:
            std::string_view t;
            std::size_t p = 0;
        };
    }

    json parse_json(std::string_view aText) { return json_reader{ aText }.read(); }

    std::string json_string(std::string_view aText)
    {
        static char const* const hex = "0123456789abcdef";
        std::string r = "\"";
        for (char c : aText)
            if (c == '"' || c == '\\') { r += '\\'; r += c; }
            else if (c == '\n') r += "\\n";
            else if (static_cast<unsigned char>(c) < 0x20) { r += "\\u00"; r += hex[c >> 4]; r += hex[c & 15]; }
            else r += c;
        return r + '"';
    }
}
