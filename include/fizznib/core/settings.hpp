// FizzNib - settings: lines of name=value (a name may have many values)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/workspace.hpp>

namespace fizznib
{
    class settings
    {
    public:
        explicit settings(fs::path aFile);
        std::string get(std::string const& aName, std::string const& aDefault = {}) const;
        bool get_bool(std::string const& aName, bool aDefault) const;
        std::vector<std::string> get_all(std::string const& aName) const;
        void set(std::string const& aName, std::string const& aValue);
        void set_all(std::string const& aName, std::vector<std::string> const& aValues);
        void save() const;
    private:
        fs::path iFile;
        std::map<std::string, std::vector<std::string>> iValues;
    };
}
