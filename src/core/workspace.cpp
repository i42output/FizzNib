// FizzNib - workspaces
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/workspace.hpp>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <system_error>
#ifdef _WIN32
#include <io.h>
#include <share.h>
#include <stdlib.h>
#else
#include <unistd.h>
#endif

namespace fizznib
{
    namespace
    {
        // out of the system's cache and onto the disk (true too if the file system, such as a network's, has no way to)
        bool flush_to_disk(std::FILE* aFile)
        {
            if (std::fflush(aFile) != 0) return false;
#ifdef _WIN32
            if (::_commit(::_fileno(aFile)) == 0) return true;
            unsigned long error = 0;
            ::_get_doserrno(&error);
            return error == 1 /* ERROR_INVALID_FUNCTION */ || error == 50 /* ERROR_NOT_SUPPORTED */;
#else
            return ::fsync(::fileno(aFile)) == 0 || errno == EINVAL || errno == ENOTSUP;
#endif
        }
    }

    std::string path_to_utf8(fs::path const& aPath)
    {
        auto const s = aPath.u8string();
        return { reinterpret_cast<char const*>(s.data()), s.size() };
    }

    fs::path path_from_utf8(std::string_view aPath)
    {
        return fs::path{ std::u8string{ reinterpret_cast<char8_t const*>(aPath.data()), aPath.size() } };
    }

    std::optional<std::string> read_file(fs::path const& aPath)
    {
        std::ifstream in{ aPath, std::ios::binary };
        if (!in) return {};
        std::string s{ std::istreambuf_iterator<char>{ in }, {} };
        if (in.bad()) return {};
        if (s.starts_with("\xEF\xBB\xBF")) s.erase(0, 3);
        return s;
    }

    void write_file(fs::path const& aPath, std::string_view aContents)
    {
        auto temporary = aPath;
        temporary += ".fizznibtmp";
        try
        {
            {
#ifdef _WIN32
                auto* const out = ::_wfsopen(temporary.c_str(), L"wb", _SH_DENYWR);
#else
                auto* const out = std::fopen(temporary.c_str(), "wb");
#endif
                // (on the disk before it's renamed: otherwise, if the computer crashed, the name could be there without the text)
                bool const written = out != nullptr && std::fwrite(aContents.data(), 1, aContents.size(), out) == aContents.size() && flush_to_disk(out);
                bool const closed = out != nullptr && std::fclose(out) == 0;
                if (!written || !closed) throw std::runtime_error{ "Could not write " + path_to_utf8(aPath) };
            }
            std::error_code ec;
            if (auto const status = fs::status(aPath, ec); !ec && fs::exists(status))
                fs::permissions(temporary, status.permissions(), ec);
            // (through a symbolic link: the file that it leads to is replaced, not the link)
            fs::rename(temporary, fs::is_symlink(aPath, ec) ? fs::canonical(aPath) : aPath);
        }
        catch (...)
        {
            std::error_code ec;
            fs::remove(temporary, ec);
            throw;
        }
    }

    bool is_document(fs::path const& aPath)
    {
        static std::set<std::string> const extensions{ ".md", ".markdown", ".mdown", ".mkd", ".rmd", ".qmd", ".txt" };
        return extensions.contains(to_lower(path_to_utf8(aPath.extension())));
    }

    std::string extract_id(std::string_view aName, std::string_view aContents)
    {
        auto const find = [](std::string_view s) -> std::string
        {
            for (std::size_t i = 0; i < s.size();)
            {
                auto e = i;
                while (e < s.size() && s[e] >= '0' && s[e] <= '9') ++e;
                if (e - i == 14) return std::string{ s.substr(i, 14) };
                i = e + 1;
            }
            return {};
        };
        if (auto id = find(aName); !id.empty()) return id;
        // in the text an ID is only the document's own where it says so: "@ID:", or "id:" in the front matter
        for (std::size_t p = 0, lines = 0; p < aContents.size() && lines < 50; ++lines)
        {
            auto const e = std::min(aContents.find('\n', p), aContents.size());
            auto const line = to_lower(trim(aContents.substr(p, e - p)));
            if (line.starts_with("@id:") || line.starts_with("id:"))
                if (auto id = find(line); !id.empty()) return id;
            p = e + 1;
        }
        return {};
    }

    std::string make_id()
    {
        auto const now = std::time(nullptr);
        std::tm t{};
#ifdef _WIN32
        localtime_s(&t, &now);
#else
        localtime_r(&now, &t);
#endif
        char buffer[16];
        std::strftime(buffer, sizeof buffer, "%Y%m%d%H%M%S", &t);
        return buffer;
    }

    void workspace::open(fs::path const& aFolder)
    {
        std::error_code ec;
        auto folder = fs::canonical(aFolder, ec);
        if (ec || !fs::is_directory(folder, ec)) throw std::runtime_error{ "Not a folder: " + path_to_utf8(aFolder) };
        if (std::find(iFolders.begin(), iFolders.end(), folder) == iFolders.end())
            iFolders.push_back(std::move(folder));
        refresh();
    }

    void workspace::close(fs::path const& aFolder)
    {
        std::erase(iFolders, aFolder);
        refresh();
    }

    tree_node workspace::scan(fs::path const& aFolder, std::set<fs::path>& aFound, int aDepth) const
    {
        tree_node result{ aFolder, true, {} };
        if (aDepth > 32) return result;
        std::error_code ec;
        for (fs::directory_iterator i{ aFolder, fs::directory_options::skip_permission_denied, ec }, end; !ec && i != end; i.increment(ec))
        {
            std::error_code ignored;
            auto const name = path_to_utf8(i->path().filename());
            if (name.starts_with('.') || name == "node_modules") continue;
            if (i->is_directory(ignored))
            {
                if (!i->is_symlink(ignored)) // (links to folders could go round in circles)
                    result.children.push_back(scan(i->path(), aFound, aDepth + 1));
            }
            else if (is_document(i->path()) && i->is_regular_file(ignored))
            {
                aFound.insert(i->path());
                result.children.push_back({ i->path(), false, {} });
            }
        }
        std::sort(result.children.begin(), result.children.end(), [](tree_node const& a, tree_node const& b)
            {
                if (a.directory != b.directory) return a.directory;
                auto const x = to_lower(path_to_utf8(a.path.filename())), y = to_lower(path_to_utf8(b.path.filename()));
                return x != y ? x < y : a.path < b.path;
            });
        return result;
    }

    bool workspace::refresh()
    {
        std::set<fs::path> found;
        std::vector<tree_node> tree;
        for (auto const& folder : iFolders)
            tree.push_back(scan(folder, found, 0));
        bool changed = std::erase_if(iDocuments, [&](auto const& d) { return !found.contains(d.first); }) != 0;
        changed = changed || tree.size() != iTree.size();
        for (auto const& path : found)
        {
            std::error_code ec;
            auto const modified = fs::last_write_time(path, ec);
            auto const existing = iDocuments.find(path);
            if (ec || (existing != iDocuments.end() && existing->second.modified == modified)) continue;
            auto const contents = read_file(path);
            if (!contents) continue;
            iDocuments[path] = { path, extract_id(path_to_utf8(path.stem()), *contents), modified, analyse(*contents) };
            changed = true;
        }
        auto const same = [](auto const& self, std::vector<tree_node> const& a, std::vector<tree_node> const& b) -> bool
        {
            return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](tree_node const& x, tree_node const& y)
                { return x.path == y.path && x.directory == y.directory && self(self, x.children, y.children); });
        };
        changed = changed || !same(same, tree, iTree); // (new or removed empty folders)
        iTree = std::move(tree);
        return changed;
    }

    void workspace::update(fs::path const& aPath, std::string_view aContents, analysis const& aAnalysis)
    {
        if (auto const d = iDocuments.find(aPath); d != iDocuments.end())
        {
            d->second.content = aAnalysis;
            d->second.id = extract_id(d->second.name(), aContents);
        }
    }

    std::optional<fs::path> workspace::resolve(std::string_view aLink) const
    {
        auto link = trim(aLink.substr(0, aLink.find('#')));
        if (link.empty()) return {};
        for (auto const& [path, d] : iDocuments)
            if (d.id == link) return path;
        auto const wanted = to_lower(link);
        for (auto const& [path, d] : iDocuments)
            if (to_lower(d.name()) == wanted || to_lower(path_to_utf8(path.filename())) == wanted) return path;
        for (auto const& [path, d] : iDocuments)
            if (to_lower(d.content.title) == wanted) return path;
        return {};
    }

    std::vector<fs::path> workspace::backlinks(fs::path const& aPath) const
    {
        std::vector<fs::path> result;
        for (auto const& [path, d] : iDocuments)
        {
            if (path == aPath) continue;
            bool const wiki = std::any_of(d.content.wikiLinks.begin(), d.content.wikiLinks.end(), [&](reference const& r) { return resolve(r.target) == aPath; });
            bool const links = wiki || std::any_of(d.content.links.begin(), d.content.links.end(), [&](reference const& r)
                {
                    if (r.target.find("://") != std::string::npos) return false;
                    return (path.parent_path() / path_from_utf8(r.target.substr(0, r.target.find('#')))).lexically_normal() == aPath;
                });
            if (links) result.push_back(path);
        }
        return result;
    }

    std::vector<std::pair<fs::path, std::size_t>> workspace::related(fs::path const& aPath) const
    {
        std::vector<std::pair<fs::path, std::size_t>> result;
        auto const self = iDocuments.find(aPath);
        if (self == iDocuments.end()) return result;
        auto const& mine = self->second.content.tags;
        for (auto const& [path, d] : iDocuments)
        {
            if (path == aPath) continue;
            std::vector<std::string> common;
            std::set_intersection(mine.begin(), mine.end(), d.content.tags.begin(), d.content.tags.end(), std::back_inserter(common));
            if (!common.empty()) result.emplace_back(path, common.size());
        }
        std::stable_sort(result.begin(), result.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
        return result;
    }

    std::map<std::string, std::size_t> workspace::tags() const
    {
        std::map<std::string, std::size_t> result;
        for (auto const& [path, d] : iDocuments)
            for (auto const& t : d.content.tags) ++result[t];
        return result;
    }
}
