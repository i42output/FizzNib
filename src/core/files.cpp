// FizzNib - changing files, projects, and writing statistics
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/files.hpp>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

namespace fizznib
{
    namespace
    {
        std::string generic(fs::path const& aPath)
        {
            auto const s = aPath.generic_u8string();
            return { reinterpret_cast<char const*>(s.data()), s.size() };
        }
        std::string today_text() { auto const id = make_id(); return id.substr(0, 4) + "-" + id.substr(4, 2) + "-" + id.substr(6, 2); }
        void replace(std::u32string& aText, reference const& aWhere, std::u32string_view aTarget, std::u32string_view aWith)
        {
            // (the target, in the link that holds it: from the end, so that a label that is the same is left alone)
            auto const link = aText.substr(aWhere.first, aWhere.last - aWhere.first);
            auto const at = link.starts_with(U"[[") ? link.find(aTarget) : link.rfind(aTarget);
            if (at != std::u32string::npos) aText.replace(aWhere.first + at, aTarget.size(), aWith);
        }
    }

    bool valid_file_name(std::string_view n)
    {
        if (n.empty() || n.size() > 240 || n == "." || n == ".." || n.back() == '.' || n.back() == ' ' || n.find_first_of("<>:\"/\\|?*") != std::string_view::npos) return false;
        if (std::any_of(n.begin(), n.end(), [](unsigned char c) { return c < 32; })) return false;
        static std::set<std::string> const reserved{ "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9" };
        return !reserved.contains(to_lower(n.substr(0, n.find('.'))));
    }

    std::string expand_file_name(std::string_view p, std::string_view aTitle)
    {
        auto const id = make_id();
        std::pair<std::string_view, std::string> const parts[] = { { "%id", id }, { "%title", std::string{ aTitle } }, { "%Y", id.substr(0, 4) }, { "%M", id.substr(4, 2) },
            { "%D", id.substr(6, 2) }, { "%h", id.substr(8, 2) }, { "%m", id.substr(10, 2) }, { "%s", id.substr(12, 2) } };
        std::string r;
        while (!p.empty())
        {
            auto const x = std::find_if(std::begin(parts), std::end(parts), [&](auto const& part) { return p.starts_with(part.first); });
            if (x == std::end(parts)) { r += p.front(); p.remove_prefix(1); }
            else { r += x->second; p.remove_prefix(x->first.size()); }
        }
        for (auto& c : r) if (std::string_view{ "<>:\"/\\|?*" }.find(c) != std::string_view::npos) c = '-';
        r = trim(r);
        return valid_file_name(r) ? r : id;
    }

    fs::path unused_path(fs::path const& aPath)
    {
        auto r = aPath;
        for (int n = 2; fs::exists(r); ++n)
        {
            r = aPath.parent_path() / aPath.stem();
            r += "-" + std::to_string(n);
            r += aPath.extension();
        }
        return r;
    }

    std::vector<file_change> relink(workspace const& aWorkspace, fs::path const& aFrom, fs::path const& aTo)
    {
        std::vector<file_change> r;
        auto const self = aWorkspace.documents().find(aFrom);
        if (self == aWorkspace.documents().end()) return r;
        auto const newName = to_utf32(path_to_utf8(aTo.stem()));
        for (auto const& [path, d] : aWorkspace.documents())
        {
            auto const contents = read_file(path);
            if (!contents) continue;
            auto text = to_utf32(*contents);
            auto const a = analyse(text); // (as it is now, not as it was indexed)
            auto const here = path == aFrom ? aTo.parent_path() : path.parent_path();
            struct change { reference where; std::u32string from, to; };
            std::vector<change> changes;
            for (auto const& l : a.wikiLinks)
            {
                auto const target = trim(l.target.substr(0, l.target.find('#')));
                // (links by ID or by title still work)
                bool const byName = to_lower(target) == to_lower(self->second.name()) || to_lower(target) == to_lower(path_to_utf8(aFrom.filename()));
                if (byName && target != self->second.id && aWorkspace.resolve(l.target) == aFrom) changes.push_back({ l, to_utf32(target), newName });
            }
            for (auto const& l : a.links)
            {
                auto const target = l.target.substr(0, l.target.find('#'));
                if (target.empty() || target.find(':') != std::string::npos || target.front() == '/') continue;
                auto const leads = (path.parent_path() / path_from_utf8(target)).lexically_normal();
                if (leads != aFrom && path != aFrom) continue;
                auto const now = generic((leads == aFrom ? aTo : leads).lexically_relative(here));
                if (!now.empty() && now != target) changes.push_back({ l, to_utf32(target), to_utf32(now) });
            }
            if (changes.empty()) continue;
            std::sort(changes.begin(), changes.end(), [](change const& x, change const& y) { return x.where.first > y.where.first; });
            for (auto const& c : changes) replace(text, c.where, c.from, c.to);
            r.push_back({ path == aFrom ? aTo : path, to_utf8(text) });
        }
        return r;
    }

    void move_file(workspace const& aWorkspace, fs::path const& aFrom, fs::path const& aTo)
    {
        std::error_code ec;
        // (on Windows a file "exists" under a name that differs only in case: that is a rename all the same)
        if (fs::exists(aTo, ec) && !fs::equivalent(aFrom, aTo, ec)) throw std::runtime_error{ path_to_utf8(aTo.filename()) + " already exists" };
        auto const changes = relink(aWorkspace, aFrom, aTo);
        fs::rename(aFrom, aTo);
        for (auto const& c : changes) write_file(c.path, c.contents);
    }

    std::vector<file_change> rename_tag(workspace const& aWorkspace, std::string_view aFrom, std::string_view aTo)
    {
        std::vector<file_change> r;
        auto const from = to_lower(aFrom);
        for (auto const& [path, d] : aWorkspace.documents())
        {
            if (!std::binary_search(d.content.tags.begin(), d.content.tags.end(), from)) continue;
            auto const contents = read_file(path);
            if (!contents) continue;
            auto text = to_utf32(*contents);
            auto const a = analyse(text);
            auto const to = to_utf32(aTo);
            std::vector<std::pair<std::size_t, std::size_t>> where;
            for (auto const& s : a.spans)
                if (s.kind == span_kind::Tag && to_lower(to_utf8(std::u32string_view{ text }.substr(s.first + 1, s.last - s.first - 1))) == from) where.emplace_back(s.first + 1, s.last);
                else if (s.kind == span_kind::FrontMatter)
                {
                    // whole items of its lists of tags
                    auto const lower = to_utf32(to_lower(to_utf8(std::u32string_view{ text }.substr(s.first, s.last - s.first))));
                    auto const wanted = to_utf32(from);
                    bool in = false;
                    for (std::size_t p = 0; p < lower.size();)
                    {
                        auto const e = std::min(lower.find(U'\n', p), lower.size());
                        auto const line = std::u32string_view{ lower }.substr(p, e - p);
                        bool const key = line.starts_with(U"tags:") || line.starts_with(U"keywords:");
                        if (key || !(in && (line.starts_with(U' ') || line.starts_with(U'-')))) in = key;
                        for (auto x = in ? line.find(wanted) : line.npos; x != line.npos; x = line.find(wanted, x + 1))
                        {
                            auto const edge = [&](std::size_t i, int step) { while (i < line.size() && (line[i] == U' ' || line[i] == U'\r')) i += static_cast<std::size_t>(step); return i >= line.size() || std::u32string_view{ U",[]'\"-:#" }.find(line[i]) != line.npos; };
                            if (x > 0 && edge(x - 1, -1) && edge(x + wanted.size(), 1)) where.emplace_back(s.first + p + x, s.first + p + x + wanted.size());
                        }
                        p = e + 1;
                    }
                }
            std::sort(where.rbegin(), where.rend());
            for (auto const& [first, last] : where) text.replace(first, last - first, to);
            if (!where.empty()) r.push_back({ path, to_utf8(text) });
        }
        return r;
    }

    void move_to_trash(fs::path const& aPath)
    {
#ifdef _WIN32
        auto from = fs::absolute(aPath).wstring();
        from.push_back(L'\0'); // (it's a list, ended by an empty one)
        SHFILEOPSTRUCTW op{};
        op.wFunc = FO_DELETE;
        op.pFrom = from.c_str();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOF_WANTNUKEWARNING;
        if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted) throw std::runtime_error{ "Could not move " + path_to_utf8(aPath) + " to the Recycle Bin" };
#else
        // the FreeDesktop trash
        auto const* data = std::getenv("XDG_DATA_HOME");
        auto const* home = std::getenv("HOME");
        if ((!data || !*data) && !home) throw std::runtime_error{ "There is no trash folder" };
        auto const trash = (data && *data ? fs::path{ data } : fs::path{ home } / ".local/share") / "Trash";
        fs::create_directories(trash / "files");
        fs::create_directories(trash / "info");
        auto const to = unused_path(trash / "files" / aPath.filename());
        std::string escaped;
        for (unsigned char c : path_to_utf8(fs::absolute(aPath)))
            if (std::isalnum(c) || std::string_view{ "/-_.~" }.find(static_cast<char>(c)) != std::string_view::npos) escaped += static_cast<char>(c);
            else { char const* const hex = "0123456789ABCDEF"; escaped += '%'; escaped += hex[c >> 4]; escaped += hex[c & 15]; }
        auto const id = make_id();
        auto info = trash / "info" / to.filename();
        info += ".trashinfo";
        write_file(info, "[Trash Info]\nPath=" + escaped + "\nDeletionDate=" + today_text() + "T" + id.substr(8, 2) + ":" + id.substr(10, 2) + ":" + id.substr(12, 2) + "\n");
        std::error_code ec;
        fs::rename(aPath, to, ec);
        if (ec) { std::error_code ignored; fs::remove(info, ignored); throw std::runtime_error{ "Could not move " + path_to_utf8(aPath) + " to the trash: " + ec.message() }; }
#endif
    }

    std::optional<project> load_project(fs::path const& aFolder)
    {
        std::error_code ec;
        auto file = aFolder / ".fizznib-project";
        for (auto const previous : { ".fizzmd-project", ".ngmarkdown-project" }) // (this program's previous names)
            if (!fs::is_regular_file(file, ec)) file = aFolder / previous;
        if (!fs::is_regular_file(file, ec)) return {};
        settings const s{ file };
        return project{ s.get("title", path_to_utf8(aFolder.filename())), s.get_all("file"), s.get_all("format"), s.get("bibliography") };
    }

    void save_project(fs::path const& aFolder, project const& p)
    {
        settings s{ aFolder / ".fizznib-project" };
        s.set("title", p.title);
        s.set_all("file", p.files);
        s.set_all("format", p.formats);
        s.set("bibliography", p.bibliography);
        s.save();
        std::error_code ec;
        for (auto const previous : { ".fizzmd-project", ".ngmarkdown-project" }) fs::remove(aFolder / previous, ec);
    }

    void remove_project(fs::path const& aFolder)
    {
        for (auto const name : { ".fizznib-project", ".fizzmd-project", ".ngmarkdown-project" }) fs::remove(aFolder / name);
    }

    std::vector<std::string> project_arguments(fs::path const& aFolder, project const& p, fs::path const& aTarget, export_format const& aFormat)
    {
        std::vector<fs::path> files;
        for (auto const& f : p.files)
        {
            auto const path = (aFolder / path_from_utf8(f)).lexically_normal();
            if (!fs::exists(path)) throw std::runtime_error{ "The project's " + f + " is missing" };
            files.push_back(path);
        }
        if (files.empty()) throw std::runtime_error{ "The project has no files" };
        auto const bibliography = p.bibliography.empty() ? std::optional<fs::path>{} : (aFolder / path_from_utf8(p.bibliography)).lexically_normal();
        auto a = pandoc_arguments(files.front(), aTarget, aFormat, bibliography);
        for (std::size_t i = 1; i < files.size(); ++i) a.push_back(path_to_utf8(files[i]));
        // (images are found from each file's folder)
        a.insert(a.begin(), { "--metadata=title:" + p.title, "--file-scope" });
        return a;
    }

    folder_look load_folder_look(fs::path const& aFolder)
    {
        std::error_code ec;
        auto file = aFolder / ".fizznib-folder";
        if (!fs::is_regular_file(file, ec)) file = aFolder / ".fizzmd-folder"; // (this program's previous name)
        if (!fs::is_regular_file(file, ec)) return {};
        settings const s{ file };
        return { s.get("icon"), s.get("color"), s.get("sort") };
    }

    void save_folder_look(fs::path const& aFolder, folder_look const& aLook)
    {
        auto const file = aFolder / ".fizznib-folder";
        auto const previous = aFolder / ".fizzmd-folder";
        if (aLook == folder_look{}) { fs::remove(file); fs::remove(previous); return; }
        settings s{ file };
        s.set("icon", aLook.icon);
        s.set("color", aLook.color);
        s.set("sort", aLook.sort);
        s.save();
        std::error_code ec;
        fs::remove(previous, ec);
    }

    std::vector<fs::path> other_files(fs::path const& aFolder)
    {
        std::vector<fs::path> result;
        std::error_code ec;
        for (fs::directory_iterator i{ aFolder, ec }, end; !ec && i != end; i.increment(ec))
            if (std::error_code ignored; i->is_regular_file(ignored) && !is_document(i->path()) && !path_to_utf8(i->path().filename()).starts_with('.')) result.push_back(i->path());
        std::sort(result.begin(), result.end(), [](auto const& a, auto const& b) { return to_lower(path_to_utf8(a)) < to_lower(path_to_utf8(b)); });
        return result;
    }

    std::vector<std::string> split_command(std::string_view aCommand, fs::path const& aFile)
    {
        std::vector<std::string> parts;
        bool quoted = false, any = false;
        std::string part;
        for (char c : std::string{ aCommand } + " ")
            if (c == '"') { quoted = !quoted; any = true; }
            else if (!quoted && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) { if (any) parts.push_back(std::exchange(part, {})); any = false; }
            else { part += c; any = true; }
        for (auto& p : parts)
            for (auto const& [name, value] : { std::pair{ "{file}", path_to_utf8(aFile) }, std::pair{ "{folder}", path_to_utf8(aFile.parent_path()) }, std::pair{ "{name}", path_to_utf8(aFile.stem()) } })
                for (std::size_t at = 0; (at = p.find(name, at)) != std::string::npos; at += value.size()) p.replace(at, std::string_view{ name }.size(), value);
        return parts;
    }

    writing_log::writing_log(fs::path aFile) : iFile{ std::move(aFile) }
    {
        settings const s{ iFile };
        auto const each = [&](char const* aName, auto f)
        {
            for (auto const& v : s.get_all(aName))
                if (auto const sep = v.find('|'); sep != std::string::npos)
                    try { f(v.substr(sep + 1), std::stoll(v.substr(0, sep))); } catch (std::exception const&) {}
        };
        each("day", [&](std::string const& k, long long n) { iDays[k] = n; });
        each("target", [&](std::string const& k, long long n) { if (n > 0) iTargets[k] = { static_cast<std::size_t>(n) }; });
        each("target-characters", [&](std::string const& k, long long n) { if (n > 0) iTargets[k] = { static_cast<std::size_t>(n), true }; });
    }

    void writing_log::count(fs::path const& aDocument, std::size_t aWords)
    {
        auto const last = iLast.find(aDocument);
        if (last != iLast.end() && last->second != aWords) iDays[today_text()] += static_cast<long long>(aWords) - static_cast<long long>(last->second);
        iLast[aDocument] = aWords;
    }

    long long writing_log::today() const { auto const d = iDays.find(today_text()); return d == iDays.end() ? 0 : d->second; }

    double writing_log::average(std::size_t aDays) const
    {
        double sum = 0;
        std::size_t n = 0;
        for (auto d = iDays.rbegin(); d != iDays.rend() && n < aDays; ++d, ++n) sum += static_cast<double>(d->second);
        return n == 0 ? 0.0 : sum / static_cast<double>(n);
    }

    std::optional<writing_target> writing_log::target(fs::path const& aDocument) const
    {
        auto const t = iTargets.find(path_to_utf8(aDocument));
        return t == iTargets.end() ? std::nullopt : std::optional{ t->second };
    }

    void writing_log::set_target(fs::path const& aDocument, writing_target aTarget)
    {
        if (aTarget.count > 0) iTargets[path_to_utf8(aDocument)] = aTarget;
        else iTargets.erase(path_to_utf8(aDocument));
    }

    void writing_log::save() const
    {
        settings s{ iFile };
        std::vector<std::string> days, targets, characters;
        for (auto const& [k, n] : iDays) days.push_back(std::to_string(n) + "|" + k);
        for (auto const& [k, n] : iTargets) (n.characters ? characters : targets).push_back(std::to_string(n.count) + "|" + k);
        s.set_all("day", days);
        s.set_all("target", targets);
        s.set_all("target-characters", characters);
        s.save();
    }

    bool pomodoro::update(clock::time_point aNow)
    {
        if (iPhase == phase::Stopped || aNow < iEnds) return false;
        if (iPhase == phase::Work) iPhase = ++iDone % 4 == 0 ? phase::LongBreak : phase::ShortBreak;
        else iPhase = phase::Work;
        iBegan = aNow;
        iEnds = aNow + (iPhase == phase::Work ? iLengths.work : iPhase == phase::LongBreak ? iLengths.longBreak : iLengths.shortBreak);
        return true;
    }
}
