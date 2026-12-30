// FizzNib - settings
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/settings.hpp>

#include <sstream>

namespace fizznib
{
    settings::settings(fs::path aFile) : iFile{ std::move(aFile) }
    {
        std::istringstream in{ read_file(iFile).value_or("") };
        for (std::string line; std::getline(in, line);)
        {
            if (line.ends_with('\r')) line.pop_back();
            if (auto const eq = line.find('='); eq != std::string::npos && !line.starts_with('#'))
                iValues[line.substr(0, eq)].push_back(line.substr(eq + 1));
        }
    }
    std::string settings::get(std::string const& aName, std::string const& aDefault) const
    {
        auto const v = iValues.find(aName);
        return v == iValues.end() || v->second.empty() ? aDefault : v->second.back();
    }
    bool settings::get_bool(std::string const& aName, bool aDefault) const { return get(aName, aDefault ? "true" : "false") == "true"; }
    std::vector<std::string> settings::get_all(std::string const& aName) const
    {
        auto const v = iValues.find(aName);
        return v == iValues.end() ? std::vector<std::string>{} : v->second;
    }
    void settings::set(std::string const& aName, std::string const& aValue) { iValues[aName] = { aValue }; }
    void settings::set_all(std::string const& aName, std::vector<std::string> const& aValues) { iValues[aName] = aValues; }
    void settings::save() const
    {
        std::string out;
        for (auto const& [name, values] : iValues)
            for (auto const& v : values)
                if (v.find('\n') == std::string::npos) out += name + "=" + v + "\n";
        fs::create_directories(iFile.parent_path());
        write_file(iFile, out);
    }
}
