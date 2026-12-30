// FizzNib - as much JSON as bibliographies and web services need
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace fizznib
{
    struct json
    {
        enum class type { Null, Scalar, Array, Object } kind = type::Null;
        std::string text; // a scalar's
        std::vector<json> items;
        std::vector<std::string> names; // an object's, in the same order as the items
        json const* find(std::string_view aName) const
        {
            for (std::size_t i = 0; i < names.size(); ++i) if (names[i] == aName) return &items[i];
            return nullptr;
        }
        std::string get(std::string_view aName) const { auto const j = find(aName); return j ? j->text : std::string{}; }
    };
    json parse_json(std::string_view aText); // throws std::runtime_error if it isn't JSON
    std::string json_string(std::string_view aText); // quoted
}
