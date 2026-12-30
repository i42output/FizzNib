// FizzNib - files made of others: ZIP, PNG, and Textbundles
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/files.hpp>
#include <fizznib/core/package.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>

namespace fizznib
{
    namespace
    {
        std::uint32_t crc32(std::string_view aData, std::uint32_t aCrc = 0)
        {
            static auto const table = []
            {
                std::array<std::uint32_t, 256> t{};
                for (std::uint32_t i = 0; i < 256; ++i)
                {
                    auto c = i;
                    for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                    t[i] = c;
                }
                return t;
            }();
            aCrc = ~aCrc;
            for (char c : aData) aCrc = table[(aCrc ^ static_cast<std::uint8_t>(c)) & 0xFF] ^ (aCrc >> 8);
            return ~aCrc;
        }

        constexpr std::uint16_t LengthBase[]{ 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        constexpr std::uint8_t LengthExtra[]{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        constexpr std::uint16_t DistanceBase[]{ 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        constexpr std::uint8_t DistanceExtra[]{ 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

        class huffman // a decoder, from the lengths of the codes
        {
        public:
            explicit huffman(std::vector<std::uint8_t> const& aLengths)
            {
                for (auto l : aLengths) ++iCounts[l];
                iCounts[0] = 0;
                std::array<std::uint32_t, 17> offsets{};
                for (std::size_t i = 1; i < 16; ++i) offsets[i + 1] = offsets[i] + iCounts[i];
                iSymbols.resize(aLengths.size());
                for (std::size_t s = 0; s < aLengths.size(); ++s) if (aLengths[s] != 0) iSymbols[offsets[aLengths[s]]++] = static_cast<std::uint16_t>(s);
            }
            template <typename Bit>
            std::uint32_t decode(Bit aBit) const
            {
                std::uint32_t code = 0, first = 0, index = 0;
                for (std::size_t length = 1; length < 16; ++length)
                {
                    code |= aBit();
                    auto const count = iCounts[length];
                    if (code < first + count) return iSymbols[index + (code - first)];
                    index += count;
                    first = (first + count) << 1;
                    code <<= 1;
                }
                throw std::runtime_error{ "The compressed data is damaged" };
            }
        private:
            std::array<std::uint32_t, 16> iCounts{};
            std::vector<std::uint16_t> iSymbols;
        };

        void put16(std::string& s, std::uint32_t v) { s += static_cast<char>(v & 0xFF); s += static_cast<char>((v >> 8) & 0xFF); }
        void put32(std::string& s, std::uint32_t v) { put16(s, v & 0xFFFF); put16(s, v >> 16); }
        std::uint32_t get16(std::string_view s, std::size_t p)
        {
            if (p + 2 > s.size()) throw std::runtime_error{ "The ZIP file is damaged" };
            return static_cast<std::uint8_t>(s[p]) | static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[p + 1])) << 8;
        }
        std::uint32_t get32(std::string_view s, std::size_t p) { return get16(s, p) | get16(s, p + 2) << 16; }

        std::string read_bytes(fs::path const& aPath)
        {
            std::ifstream in{ aPath, std::ios::binary };
            std::string s{ std::istreambuf_iterator<char>{ in }, {} };
            if (!in || in.bad()) throw std::runtime_error{ "Could not read " + path_to_utf8(aPath) };
            return s;
        }

        bool safe_name(std::string_view aName)
        {
            if (aName.empty() || aName.front() == '/' || aName.find('\\') != std::string_view::npos || aName.find(':') != std::string_view::npos || aName.find('\0') != std::string_view::npos) return false;
            for (std::size_t at = 0; at <= aName.size();)
            {
                auto const end = std::min(aName.find('/', at), aName.size());
                if (aName.substr(at, end - at) == "..") return false;
                at = end + 1;
            }
            return true;
        }

        bool is_image(fs::path const& aPath)
        {
            static std::set<std::string> const all{ ".png", ".jpg", ".jpeg", ".gif", ".svg", ".webp", ".bmp", ".tif", ".tiff" };
            return all.contains(to_lower(path_to_utf8(aPath.extension())));
        }
    }

    std::string deflate(std::string_view d)
    {
        // one block with the standard codes, and matches found by the hash of three bytes
        std::string out;
        std::uint64_t bits = 0;
        int count = 0;
        auto const put = [&](std::uint32_t v, int n) { bits |= static_cast<std::uint64_t>(v) << count; for (count += n; count >= 8; count -= 8, bits >>= 8) out += static_cast<char>(bits & 0xFF); };
        auto const code = [&](std::uint32_t v, int n) { std::uint32_t r = 0; for (int i = 0; i < n; ++i) r |= ((v >> i) & 1) << (n - 1 - i); put(r, n); };
        auto const symbol = [&](std::uint32_t s)
        {
            if (s < 144) code(0x30 + s, 8);
            else if (s < 256) code(0x190 + s - 144, 9);
            else if (s < 280) code(s - 256, 7);
            else code(0xC0 + s - 280, 8);
        };
        put(1, 1);
        put(1, 2);
        constexpr std::size_t Window = 32768;
        std::vector<std::ptrdiff_t> head(1 << 15, -1), previous(Window, -1);
        auto const hash = [&](std::size_t p) { return ((static_cast<std::uint8_t>(d[p]) << 10) ^ (static_cast<std::uint8_t>(d[p + 1]) << 5) ^ static_cast<std::uint8_t>(d[p + 2])) & 0x7FFF; };
        auto const enter = [&](std::size_t p) { if (p + 2 < d.size()) { auto& h = head[static_cast<std::size_t>(hash(p))]; previous[p % Window] = h; h = static_cast<std::ptrdiff_t>(p); } };
        for (std::size_t p = 0; p < d.size();)
        {
            std::size_t best = 0, from = 0;
            if (p + 2 < d.size())
            {
                auto const most = std::min<std::size_t>(258, d.size() - p);
                int tries = 32;
                for (auto c = head[static_cast<std::size_t>(hash(p))]; c >= 0 && p - static_cast<std::size_t>(c) <= Window && tries-- > 0; )
                {
                    std::size_t n = 0;
                    while (n < most && d[static_cast<std::size_t>(c) + n] == d[p + n]) ++n;
                    if (n > best) { best = n; from = p - static_cast<std::size_t>(c); if (n == most) break; }
                    auto const next = previous[static_cast<std::size_t>(c) % Window];
                    if (next >= c) break;
                    c = next;
                }
            }
            if (best < 3) { symbol(static_cast<std::uint8_t>(d[p])); enter(p++); continue; }
            auto const l = static_cast<std::size_t>(std::upper_bound(std::begin(LengthBase), std::end(LengthBase), best) - std::begin(LengthBase)) - 1;
            symbol(static_cast<std::uint32_t>(257 + l));
            put(static_cast<std::uint32_t>(best - LengthBase[l]), LengthExtra[l]);
            auto const i = static_cast<std::size_t>(std::upper_bound(std::begin(DistanceBase), std::end(DistanceBase), from) - std::begin(DistanceBase)) - 1;
            code(static_cast<std::uint32_t>(i), 5);
            put(static_cast<std::uint32_t>(from - DistanceBase[i]), DistanceExtra[i]);
            for (auto const end = p + best; p < end;) enter(p++);
        }
        symbol(256);
        if (count > 0) put(0, 8 - count);
        return out;
    }

    std::string inflate(std::string_view d, std::size_t aMost)
    {
        std::string out;
        std::size_t at = 0;
        std::uint32_t held = 0;
        int count = 0;
        auto const bit = [&]() -> std::uint32_t
        {
            if (count == 0)
            {
                if (at == d.size()) throw std::runtime_error{ "The compressed data is damaged" };
                held = static_cast<std::uint8_t>(d[at++]);
                count = 8;
            }
            auto const b = held & 1;
            held >>= 1;
            --count;
            return b;
        };
        auto const take = [&](int n) { std::uint32_t v = 0; for (int i = 0; i < n; ++i) v |= bit() << i; return v; };
        auto const more = [&](std::size_t n) { if (n > aMost - out.size()) throw std::runtime_error{ "The compressed data is too long" }; };
        for (bool last = false; !last;)
        {
            last = bit() != 0;
            auto const kind = take(2);
            if (kind == 0)
            {
                count = 0;
                auto const n = get16(d, at);
                at += 4;
                if (at > d.size() || n > d.size() - at) throw std::runtime_error{ "The compressed data is damaged" };
                more(n);
                out.append(d.substr(at, n));
                at += n;
                continue;
            }
            if (kind == 3) throw std::runtime_error{ "The compressed data is damaged" };
            std::vector<std::uint8_t> lengths, distances;
            if (kind == 1)
            {
                lengths.assign(144, 8);
                lengths.insert(lengths.end(), 112, 9);
                lengths.insert(lengths.end(), 24, 7);
                lengths.insert(lengths.end(), 8, 8);
                distances.assign(30, 5);
            }
            else
            {
                auto const nl = take(5) + 257, nd = take(5) + 1, nc = take(4) + 4;
                static constexpr std::uint8_t order[]{ 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
                std::vector<std::uint8_t> codes(19);
                for (std::uint32_t i = 0; i < nc; ++i) codes[order[i]] = static_cast<std::uint8_t>(take(3));
                huffman const h{ codes };
                while (lengths.size() < nl + nd)
                {
                    auto const s = h.decode(bit);
                    if (s < 16) { lengths.push_back(static_cast<std::uint8_t>(s)); continue; }
                    if (s == 16 && lengths.empty()) throw std::runtime_error{ "The compressed data is damaged" };
                    auto const value = s == 16 ? lengths.back() : std::uint8_t{ 0 };
                    lengths.insert(lengths.end(), s == 16 ? 3 + take(2) : s == 17 ? 3 + take(3) : 11 + take(7), value);
                }
                if (lengths.size() != nl + nd) throw std::runtime_error{ "The compressed data is damaged" };
                distances.assign(lengths.begin() + nl, lengths.end());
                lengths.resize(nl);
            }
            huffman const l{ lengths }, dist{ distances };
            for (;;)
            {
                auto const s = l.decode(bit);
                if (s == 256) break;
                if (s < 256) { more(1); out += static_cast<char>(s); continue; }
                if (s > 285) throw std::runtime_error{ "The compressed data is damaged" };
                std::size_t const n = LengthBase[s - 257] + take(LengthExtra[s - 257]);
                auto const i = dist.decode(bit);
                if (i > 29) throw std::runtime_error{ "The compressed data is damaged" };
                std::size_t const back = DistanceBase[i] + take(DistanceExtra[i]);
                if (back > out.size()) throw std::runtime_error{ "The compressed data is damaged" };
                more(n);
                for (std::size_t k = 0; k < n; ++k) out += out[out.size() - back];
            }
        }
        return out;
    }

    std::string make_zip(std::vector<std::pair<std::string, std::string>> const& aFiles)
    {
        std::string out, directory;
        for (auto const& [name, contents] : aFiles)
        {
            auto const packed = deflate(contents);
            bool const smaller = packed.size() < contents.size();
            auto const& data = smaller ? packed : contents;
            std::string header;
            put16(header, 20);
            put16(header, 0x800); // (names are UTF-8)
            put16(header, smaller ? 8 : 0);
            put16(header, 0);
            put16(header, 0x21); // (the first of January 1980: ZIP has no other way to say that there's no date)
            put32(header, crc32(contents));
            put32(header, static_cast<std::uint32_t>(data.size()));
            put32(header, static_cast<std::uint32_t>(contents.size()));
            put16(header, static_cast<std::uint32_t>(name.size()));
            put16(header, 0);
            directory += std::string{ "PK\x01\x02\x14\x00", 6 } + header;
            put16(directory, 0);
            put16(directory, 0);
            put16(directory, 0);
            put32(directory, 0);
            put32(directory, static_cast<std::uint32_t>(out.size()));
            directory += name;
            out += "PK\x03\x04" + header + name + data;
        }
        auto const start = out.size();
        out += directory + std::string{ "PK\x05\x06\0\0\0\0", 8 };
        put16(out, static_cast<std::uint32_t>(aFiles.size()));
        put16(out, static_cast<std::uint32_t>(aFiles.size()));
        put32(out, static_cast<std::uint32_t>(directory.size()));
        put32(out, static_cast<std::uint32_t>(start));
        put16(out, 0);
        return out;
    }

    std::vector<std::pair<std::string, std::string>> open_zip(std::string_view z)
    {
        std::vector<std::pair<std::string, std::string>> result;
        auto const end = z.rfind(std::string_view{ "PK\x05\x06", 4 });
        if (end == std::string_view::npos) throw std::runtime_error{ "This isn't a ZIP file" };
        auto const count = get16(z, end + 10);
        std::size_t at = get32(z, end + 16), total = 0;
        constexpr std::size_t Most = std::size_t{ 1 } << 30;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (get32(z, at) != 0x02014B50) throw std::runtime_error{ "The ZIP file is damaged" };
            auto const flags = get16(z, at + 8), method = get16(z, at + 10);
            std::size_t const packed = get32(z, at + 20), local = get32(z, at + 42), nameLength = get16(z, at + 28);
            if (at + 46 + nameLength > z.size()) throw std::runtime_error{ "The ZIP file is damaged" };
            std::string const name{ z.substr(at + 46, nameLength) };
            auto const crc = get32(z, at + 16);
            at += 46 + nameLength + get16(z, at + 30) + get16(z, at + 32);
            if (name.ends_with('/')) continue;
            if (!safe_name(name)) throw std::runtime_error{ "The ZIP file has a file that would go outside its folder: " + name };
            if (flags & 1) throw std::runtime_error{ "The ZIP file is encrypted" };
            std::size_t const data = local + 30 + get16(z, local + 26) + get16(z, local + 28);
            if (data > z.size() || packed > z.size() - data) throw std::runtime_error{ "The ZIP file is damaged" };
            if (method != 0 && method != 8) throw std::runtime_error{ "The ZIP file is compressed in a way that isn't supported" };
            auto contents = method == 0 ? std::string{ z.substr(data, packed) } : inflate(z.substr(data, packed), Most - total);
            total += contents.size();
            if (crc32(contents) != crc) throw std::runtime_error{ "The ZIP file is damaged: " + name };
            result.emplace_back(name, std::move(contents));
        }
        return result;
    }

    std::string make_png(std::size_t aWidth, std::size_t aHeight, std::vector<std::uint8_t> const& aPixels)
    {
        std::string raw;
        raw.reserve(aHeight * (aWidth * 4 + 1));
        auto const row = aWidth * 4;
        for (std::size_t y = 0; y < aHeight; ++y)
        {
            // each byte less the one above, which for most pictures of screens is mostly nothing
            raw += y == 0 ? '\0' : '\2';
            for (std::size_t x = 0; x < row; ++x) raw += static_cast<char>(aPixels[y * row + x] - (y == 0 ? 0 : aPixels[(y - 1) * row + x]));
        }
        std::uint32_t a = 1, b = 0;
        for (char c : raw) { a = (a + static_cast<std::uint8_t>(c)) % 65521; b = (b + a) % 65521; }
        auto const big = [](std::uint32_t v) { return std::string{ static_cast<char>(v >> 24), static_cast<char>((v >> 16) & 0xFF), static_cast<char>((v >> 8) & 0xFF), static_cast<char>(v & 0xFF) }; };
        auto const chunk = [&](std::string const& aName, std::string const& aData) { return big(static_cast<std::uint32_t>(aData.size())) + aName + aData + big(crc32(aName + aData)); };
        return "\x89PNG\r\n\x1A\n" + chunk("IHDR", big(static_cast<std::uint32_t>(aWidth)) + big(static_cast<std::uint32_t>(aHeight)) + std::string{ "\x08\x06\0\0\0", 5 }) +
            chunk("IDAT", "\x78\x01" + deflate(raw) + big(b << 16 | a)) + chunk("IEND", {});
    }

    void export_textbundle(fs::path const& aSource, std::string_view aContents, fs::path const& aTarget)
    {
        auto text = to_utf32(aContents);
        std::vector<std::pair<std::string, std::string>> files;
        std::map<fs::path, std::string> names;
        std::set<std::string> used;
        auto const links = analyse(text).links;
        for (auto l = links.rbegin(); l != links.rend(); ++l)
        {
            if (l->target.find("://") != std::string::npos || !is_image(path_from_utf8(l->target))) continue;
            std::error_code ec;
            auto const path = fs::weakly_canonical(aSource.parent_path() / path_from_utf8(l->target), ec);
            if (ec || !fs::is_regular_file(path, ec)) continue;
            auto& name = names[path];
            if (name.empty())
            {
                name = path_to_utf8(path.filename());
                for (int i = 2; !used.insert(to_lower(name)).second; ++i) name = path_to_utf8(path.stem()) + "-" + std::to_string(i) + path_to_utf8(path.extension());
                files.emplace_back("assets/" + name, read_bytes(path));
            }
            auto const from = to_utf32(l->target);
            auto const link = std::u32string_view{ text }.substr(l->first, l->last - l->first);
            if (auto const at = link.rfind(from); at != std::u32string_view::npos) text.replace(l->first + at, from.size(), to_utf32("assets/" + name));
        }
        files.insert(files.begin(), { { "info.json", "{\n    \"version\": 2,\n    \"type\": \"net.daringfireball.markdown\",\n    \"creatorIdentifier\": \"com.i42software.fizznib\"\n}\n" }, { "text.markdown", to_utf8(text) } });
        if (to_lower(path_to_utf8(aTarget.extension())) == ".textpack")
        {
            auto const folder = path_to_utf8(aTarget.stem()) + ".textbundle/";
            for (auto& f : files) f.first.insert(0, folder);
            write_file(aTarget, make_zip(files));
            return;
        }
        if (fs::exists(aTarget)) throw std::runtime_error{ path_to_utf8(aTarget) + " already exists" };
        fs::create_directories(aTarget / "assets");
        for (auto const& [name, contents] : files) write_file(aTarget / path_from_utf8(name), contents);
    }

    fs::path import_textbundle(fs::path const& aSource, fs::path const& aFolder)
    {
        std::vector<std::pair<std::string, std::string>> files;
        if (fs::is_directory(aSource))
        {
            for (auto const& e : fs::recursive_directory_iterator{ aSource })
                if (e.is_regular_file() && !e.is_symlink()) files.emplace_back(path_to_utf8(e.path().lexically_relative(aSource).generic_u8string()), read_bytes(e.path()));
        }
        else
        {
            files = open_zip(read_bytes(aSource));
            for (auto& f : files) // (the bundle is a folder in it)
                if (auto const at = f.first.find(".textbundle/"); at != std::string::npos) f.first.erase(0, at + 12);
        }
        auto const text = std::find_if(files.begin(), files.end(), [](auto const& f) { return f.first.starts_with("text.") && f.first.find('/') == std::string::npos; });
        if (text == files.end()) throw std::runtime_error{ "There is no text in " + path_to_utf8(aSource) };
        auto const target = unused_path(aFolder / path_from_utf8(path_to_utf8(aSource.stem()) + ".md"));
        auto const assets = path_to_utf8(target.stem()) + "-assets";
        auto contents = to_utf32(text->second);
        auto const links = analyse(contents).links;
        for (auto l = links.rbegin(); l != links.rend(); ++l)
            if (auto const at = std::u32string_view{ contents }.substr(l->first, l->last - l->first).rfind(U"assets/"); at != std::u32string_view::npos && l->target.starts_with("assets/"))
            {
                auto const with = assets.find(' ') == std::string::npos ? assets : [&] { std::string r; for (char c : assets) if (c == ' ') r += "%20"; else r += c; return r; }();
                contents.replace(l->first + at, 6, to_utf32(with));
            }
        for (auto const& [name, data] : files)
            if (name.starts_with("assets/") && safe_name(name))
            {
                auto const path = aFolder / path_from_utf8(assets) / path_from_utf8(name.substr(7));
                fs::create_directories(path.parent_path());
                write_file(path, data);
            }
        write_file(target, to_utf8(contents));
        return target;
    }
}
