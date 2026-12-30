// FizzNib - bibliographies and export
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/json.hpp>
#include <fizznib/core/references.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fizznib
{
    std::string bibliography_entry::summary() const
    {
        auto s = authors.empty() ? key : authors;
        if (!year.empty()) s += " (" + year + ")";
        return title.empty() ? s : s + ": " + title;
    }

    namespace
    {
        // "description:path:type" for each, with ; between them, or only the path; \ keeps a :, ; or \ from meaning that
        std::vector<std::string> bibtex_files(std::string_view aField)
        {
            std::vector<std::string> result, parts(1);
            auto const end = [&]
            {
                std::string path;
                if (parts.size() < 3) for (auto const& p : parts) path += (&p == &parts.front() ? "" : ":") + p; // (C:\... has a : of its own)
                else for (std::size_t i = 1; i + 1 < parts.size(); ++i) path += (i == 1 ? "" : ":") + parts[i];
                if (path = trim(path); !path.empty()) result.push_back(path);
                parts.assign(1, {});
            };
            for (std::size_t i = 0; i < aField.size(); ++i)
                if (aField[i] == '\\' && i + 1 < aField.size() && std::string_view{ ":;\\_&%#$" }.find(aField[i + 1]) != std::string_view::npos) parts.back() += aField[++i];
                else if (aField[i] == ';') end();
                else if (aField[i] == ':') parts.emplace_back();
                else parts.back() += aField[i];
            end();
            return result;
        }
    }

    std::vector<fs::path> attachments(bibliography_entry const& aEntry, fs::path const& aBibliography)
    {
        std::vector<fs::path> result;
        for (auto const& f : aEntry.files)
        {
            auto const path = (aBibliography.parent_path() / path_from_utf8(f.starts_with("file://") ? f.substr(7) : f)).lexically_normal();
            auto const type = to_lower(path_to_utf8(path.extension()));
            // (only these: a bibliography from someone else mustn't be able to run a program)
            if (std::error_code ec; (type == ".pdf" || type == ".epub" || type == ".djvu") && fs::is_regular_file(path, ec)) result.push_back(path);
        }
        return result;
    }

    bibliography parse_bibtex(std::string_view t)
    {
        bibliography result;
        auto const skip = [&](std::size_t p) { while (p < t.size() && (std::string_view{ " \t\r\n," }.find(t[p]) != std::string_view::npos)) ++p; return p; };
        auto const clean = [](std::string_view v)
        {
            std::string r;
            for (char c : v)
                if (c == '{' || c == '}') continue;
                else if (c == '\n' || c == '\r' || c == '\t' || c == ' ') { if (!r.empty() && r.back() != ' ') r += ' '; }
                else r += c;
            return trim(r);
        };
        for (auto p = t.find('@'); p != std::string_view::npos; p = t.find('@', p))
        {
            auto const open = t.find('{', p);
            if (open == std::string_view::npos) break;
            auto const type = to_lower(trim(t.substr(p + 1, open - p - 1)));
            p = open + 1;
            if (type == "comment" || type == "string" || type == "preamble") continue;
            auto const comma = t.find_first_of(",}", p);
            if (comma == std::string_view::npos) break;
            bibliography_entry e;
            e.key = trim(t.substr(p, comma - p));
            p = comma;
            while ((p = skip(p)) < t.size() && t[p] != '}')
            {
                auto const eq = t.find_first_of("=}", p);
                if (eq == std::string_view::npos || t[eq] == '}') { p = std::min(eq, t.size()); break; }
                auto const field = to_lower(trim(t.substr(p, eq - p)));
                p = skip(eq + 1);
                auto const start = p;
                int depth = 0;
                bool const quoted = p < t.size() && t[p] == '"';
                if (quoted) ++p;
                for (; p < t.size(); ++p)
                {
                    if (t[p] == '\\') { ++p; continue; }
                    if (t[p] == '{') ++depth;
                    else if (t[p] == '}') { if (depth == 0) break; --depth; }
                    else if (depth == 0 && quoted && t[p] == '"') { ++p; break; }
                    else if (depth == 0 && !quoted && t[p] == ',') break;
                }
                p = std::min(p, t.size());
                auto raw = t.substr(start, p - start);
                if (quoted && raw.size() >= 2) raw = raw.substr(1, raw.size() - 2);
                auto const value = clean(raw);
                if (field == "title") e.title = value;
                else if (field == "author" || (field == "editor" && e.authors.empty())) e.authors = value;
                else if (field == "file") e.files = bibtex_files(value);
                else if (field == "year" || (field == "date" && e.year.empty())) e.year = value.substr(0, 4);
            }
            for (auto a = e.authors.find(" and "); a != std::string::npos; a = e.authors.find(" and ", a)) e.authors.replace(a, 5, "; ");
            if (!e.key.empty()) result[e.key] = e;
        }
        return result;
    }

    bibliography parse_csl_json(std::string_view aText)
    {
        bibliography result;
        for (auto const& item : parse_json(aText).items)
        {
            bibliography_entry e;
            e.key = item.get("id");
            e.title = item.get("title");
            auto const people = item.find("author") ? item.find("author") : item.find("editor");
            if (people)
                for (auto const& a : people->items)
                {
                    auto name = a.get("family").empty() ? a.get("literal") : a.get("family");
                    if (!a.get("given").empty()) name += ", " + a.get("given");
                    e.authors += (e.authors.empty() ? "" : "; ") + name;
                }
            if (auto const issued = item.find("issued"))
                if (auto const parts = issued->find("date-parts"); parts && !parts->items.empty() && !parts->items[0].items.empty())
                    e.year = parts->items[0].items[0].text;
            if (!e.key.empty()) result[e.key] = e;
        }
        return result;
    }

    bibliography load_bibliography(fs::path const& aPath)
    {
        auto const text = read_file(aPath);
        if (!text) throw std::runtime_error{ "Could not read " + path_to_utf8(aPath) };
        return to_lower(path_to_utf8(aPath.extension())) == ".json" ? parse_csl_json(*text) : parse_bibtex(*text);
    }

    std::vector<export_format> const& export_formats()
    {
        static std::vector<export_format> const formats{
            { "HTML", ".html", "html" }, { "Word", ".docx", "docx" }, { "OpenDocument", ".odt", "odt" }, { "PDF", ".pdf", "" },
            { "LaTeX", ".tex", "latex" }, { "EPUB", ".epub", "epub" }, { "Rich Text", ".rtf", "rtf" }, { "reStructuredText", ".rst", "rst" },
            { "Org Mode", ".org", "org" }, { "Plain Text", ".txt", "plain" } };
        return formats;
    }

    std::string prepare_export(std::string_view aText, bool aStripTags, bool aStripLinks)
    {
        auto text = to_utf32(aText);
        auto const a = analyse(text);
        std::vector<span> cuts;
        for (auto const& s : a.spans)
            if ((aStripTags && s.kind == span_kind::Tag) || (aStripLinks && s.kind == span_kind::WikiLink)) cuts.push_back(s);
        std::sort(cuts.begin(), cuts.end(), [](span const& x, span const& y) { return x.first > y.first; });
        for (auto const& c : cuts)
        {
            std::u32string with;
            if (c.kind == span_kind::WikiLink)
            {
                with = text.substr(c.first + 2, c.last - c.first - 4);
                if (auto const bar = with.find(U'|'); bar != std::u32string::npos) with.erase(0, bar + 1);
            }
            auto first = c.first;
            if (with.empty() && first > 0 && text[first - 1] == U' ') --first; // (the space before a tag goes with it)
            text.replace(first, c.last - first, with);
        }
        return to_utf8(text);
    }

    std::vector<std::string> pandoc_arguments(fs::path const& aSource, fs::path const& aTarget, export_format const& aFormat, std::optional<fs::path> const& aBibliography)
    {
        std::vector<std::string> a{ "--from=markdown+wikilinks_title_after_pipe+mark", "--standalone" };
        if (!aFormat.writer.empty()) a.push_back("--to=" + aFormat.writer);
        a.push_back("--resource-path=" + path_to_utf8(aSource.parent_path()));
        if (aBibliography) { a.push_back("--citeproc"); a.push_back("--bibliography=" + path_to_utf8(*aBibliography)); }
        a.push_back("--output=" + path_to_utf8(aTarget));
        a.push_back("--");
        a.push_back(path_to_utf8(aSource));
        return a;
    }

#ifdef _WIN32
    process_result run_process(std::string const& aProgram, std::vector<std::string> const& aArguments, fs::path const& aWorkingDirectory)
    {
        // quoted as CommandLineToArgvW reads it
        std::wstring command;
        auto const append = [&](std::string const& a)
        {
            auto const w = path_from_utf8(a).wstring();
            if (!command.empty()) command += L' ';
            command += L'"';
            std::size_t slashes = 0;
            for (auto c : w)
            {
                if (c == L'\\') { ++slashes; continue; }
                command.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
                slashes = 0;
                command += c;
            }
            command.append(slashes * 2, L'\\');
            command += L'"';
        };
        append(aProgram);
        for (auto const& a : aArguments) append(a);
        SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
        HANDLE read = nullptr, write = nullptr;
        if (!CreatePipe(&read, &write, &sa, 0)) throw std::runtime_error{ "Could not create a pipe" };
        SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
        HANDLE const nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = nul;
        si.hStdOutput = si.hStdError = write;
        PROCESS_INFORMATION pi{};
        auto const directory = aWorkingDirectory.wstring();
        bool const started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, directory.empty() ? nullptr : directory.c_str(), &si, &pi);
        CloseHandle(write);
        if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
        if (!started) { CloseHandle(read); throw std::runtime_error{ "Could not run " + aProgram + " (is it installed and on the PATH?)" }; }
        process_result result{ -1, {} };
        std::array<char, 4096> buffer;
        for (DWORD n = 0; ReadFile(read, buffer.data(), static_cast<DWORD>(buffer.size()), &n, nullptr) && n != 0;) result.output.append(buffer.data(), n);
        CloseHandle(read);
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        result.exitCode = static_cast<int>(code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return result;
    }
#else
    process_result run_process(std::string const& aProgram, std::vector<std::string> const& aArguments, fs::path const& aWorkingDirectory)
    {
        std::vector<char*> argv{ const_cast<char*>(aProgram.c_str()) };
        for (auto const& a : aArguments) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        auto const directory = aWorkingDirectory.string();
        int fds[2];
        if (::pipe(fds) != 0) throw std::runtime_error{ "Could not create a pipe" };
        auto const pid = ::fork();
        if (pid < 0) { ::close(fds[0]); ::close(fds[1]); throw std::runtime_error{ "Could not start a process" }; }
        if (pid == 0)
        {
            ::dup2(fds[1], 1);
            ::dup2(fds[1], 2);
            ::close(fds[0]);
            ::close(fds[1]);
            if (!directory.empty() && ::chdir(directory.c_str()) != 0) ::_exit(126);
            ::execvp(argv[0], argv.data());
            ::_exit(127);
        }
        ::close(fds[1]);
        process_result result{ -1, {} };
        std::array<char, 4096> buffer;
        for (ssize_t n; (n = ::read(fds[0], buffer.data(), buffer.size())) > 0 || (n < 0 && errno == EINTR);)
            if (n > 0) result.output.append(buffer.data(), static_cast<std::size_t>(n));
        ::close(fds[0]);
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        if (result.exitCode == 127) throw std::runtime_error{ "Could not run " + aProgram + " (is it installed and on the PATH?)" };
        return result;
    }
#endif
}
