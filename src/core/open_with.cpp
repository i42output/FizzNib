// FizzNib - being opened by other programs
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/open_with.hpp>
#include <fizznib/core/references.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <fstream>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fizznib
{
    command_line read_command_line(int argc, char* argv[])
    {
        std::vector<fs::path> arguments;
#ifdef _WIN32
        // (argv can't hold every file's name)
        (void)argc, (void)argv;
        int count = 0;
        if (auto const all = ::CommandLineToArgvW(::GetCommandLineW(), &count))
        {
            for (int i = 1; i < count; ++i) arguments.emplace_back(all[i]);
            ::LocalFree(all);
        }
#else
        for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
#endif
        command_line r;
        bool options = true;
        for (auto const& a : arguments)
        {
            auto const text = path_to_utf8(a);
            std::error_code ec;
            if (!options || !text.starts_with('-'))
            {
                if (fs::is_regular_file(a, ec) || fs::is_directory(a, ec)) r.files.push_back(fs::absolute(a, ec));
            }
            else if (text == "--") options = false;
            else if (text == "--help" || text == "-h") r.help = true;
            else if (text == "--version" || text == "-v") r.version = true;
            else if (text == "--new-window" || text == "-n") r.newWindow = true;
            else if (r.unknown.empty()) r.unknown = text;
        }
        return r;
    }

    std::string usage()
    {
        return "FizzNib [options] [files and folders]\n\n"
            "  -n, --new-window  open them in a new window\n"
            "  -h, --help        show this\n"
            "  -v, --version     show the version\n"
            "  --                what follows are files, even if they start with -\n\n"
            "If FizzNib is running already, that's what opens them.\n";
    }

    void print(std::string const& aText)
    {
#ifdef _WIN32
        // (a program with windows has no console, but it may have been started from one; its output may also have been redirected)
        auto out = ::GetStdHandle(STD_OUTPUT_HANDLE);
        bool const attached = (out == nullptr || out == INVALID_HANDLE_VALUE) && ::AttachConsole(ATTACH_PARENT_PROCESS);
        if (attached) out = ::CreateFileW(L"CONOUT$", GENERIC_WRITE | GENERIC_READ, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        DWORD written = 0;
        auto const text = attached ? "\r\n" + aText : aText;
        if (out != nullptr && out != INVALID_HANDLE_VALUE) ::WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        else ::MessageBoxW(nullptr, path_from_utf8(aText).c_str(), L"FizzNib", MB_OK);
        if (attached) { ::CloseHandle(out); ::FreeConsole(); }
#else
        std::fwrite(aText.data(), 1, aText.size(), stdout);
        std::fflush(stdout);
#endif
    }

    instance::instance(fs::path const& aSettingsFolder) : iFolder{ aSettingsFolder / "requests" }
    {
        std::error_code ec;
        fs::create_directories(iFolder, ec);
#ifdef _WIN32
        iMutex = ::CreateMutexW(nullptr, FALSE, L"Local\\i42 Software.FizzNib");
        iFirst = (iMutex != nullptr && ::GetLastError() != ERROR_ALREADY_EXISTS);
#else
        iLock = ::open((aSettingsFolder / "lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        iFirst = (iLock != -1 && ::flock(iLock, LOCK_EX | LOCK_NB) == 0);
#endif
    }

    instance::~instance()
    {
#ifdef _WIN32
        if (iMutex != nullptr) ::CloseHandle(iMutex);
#else
        if (iLock != -1) ::close(iLock);
#endif
    }

    void instance::send(std::vector<fs::path> const& aFiles) const
    {
        // a file for each request, as opening several files at once starts a program for each
#ifdef _WIN32
        auto const id = ::GetCurrentProcessId();
        ::AllowSetForegroundWindow(ASFW_ANY);
#else
        auto const id = ::getpid();
#endif
        std::string lines;
        for (auto const& f : aFiles) lines += path_to_utf8(f) + "\n";
        write_file(iFolder / (std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + "-" + std::to_string(id) + ".open"), lines);
    }

    std::optional<std::vector<fs::path>> instance::received() const
    {
        std::vector<fs::path> requests, files;
        std::error_code ec;
        for (fs::directory_iterator i{ iFolder, ec }, end; !ec && i != end; i.increment(ec))
            if (i->path().extension() == ".open") requests.push_back(i->path());
        if (requests.empty()) return {};
        std::sort(requests.begin(), requests.end());
        for (auto const& r : requests)
        {
            std::istringstream in{ read_file(r).value_or("") };
            if (!fs::remove(r, ec)) continue; // (another window's program has it)
            for (std::string line; std::getline(in, line);)
                if (!line.empty()) files.push_back(path_from_utf8(line));
        }
        return files;
    }

#ifdef _WIN32
    // The installer writes the same for every user (see CMakeLists.txt); this is for the current one.
    namespace
    {
        constexpr wchar_t Extension[] = L"Software\\Classes\\.md";
        constexpr wchar_t OpenWith[] = L"Software\\Classes\\.md\\OpenWithProgids";
        constexpr wchar_t Document[] = L"Software\\Classes\\FizzNib.Document";
        constexpr wchar_t Registered[] = L"Software\\RegisteredApplications";
        constexpr wchar_t Id[] = L"FizzNib.Document";

        std::wstring program()
        {
            std::wstring path(32768, L'\0');
            path.resize(::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
            return path;
        }

        void write(std::wstring const& aKey, wchar_t const* aName, std::wstring const& aValue)
        {
            if (::RegSetKeyValueW(HKEY_CURRENT_USER, aKey.c_str(), aName, REG_SZ, aValue.c_str(), static_cast<DWORD>((aValue.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
                throw std::runtime_error{ "Could not change what opens .md files" };
        }

        std::wstring read(std::wstring const& aKey, wchar_t const* aName)
        {
            wchar_t value[1024];
            DWORD size = sizeof(value);
            if (::RegGetValueW(HKEY_CURRENT_USER, aKey.c_str(), aName, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS) return {};
            return value;
        }
    }

    bool opens_markdown()
    {
        std::wstring found(32768, L'\0');
        auto size = static_cast<DWORD>(found.size());
        if (FAILED(::AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, L".md", L"open", found.data(), &size))) return false;
        found.resize(std::wcslen(found.c_str()));
        std::error_code ec;
        return fs::equivalent(found, program(), ec);
    }

    void open_markdown(bool aOpen)
    {
        std::wstring const document = Document;
        if (aOpen)
        {
            auto const exe = program();
            if (auto const now = read(Extension, nullptr); now != Id) write(document, L"Previous", now);
            write(document, nullptr, L"Markdown document");
            write(document + L"\\DefaultIcon", nullptr, L"\"" + exe + L"\",0");
            write(document + L"\\shell\\open\\command", nullptr, L"\"" + exe + L"\" \"%1\"");
            write(document + L"\\Capabilities", L"ApplicationName", L"FizzNib");
            write(document + L"\\Capabilities", L"ApplicationDescription", L"A Markdown workbench");
            write(document + L"\\Capabilities\\FileAssociations", L".md", Id);
            write(Registered, L"FizzNib", document + L"\\Capabilities");
            write(OpenWith, Id, L"");
            write(Extension, nullptr, Id);
        }
        else
        {
            if (read(Extension, nullptr) == Id)
            {
                if (auto const previous = read(document, L"Previous"); !previous.empty()) write(Extension, nullptr, previous);
                else ::RegDeleteKeyValueW(HKEY_CURRENT_USER, Extension, nullptr);
            }
            ::RegDeleteKeyValueW(HKEY_CURRENT_USER, OpenWith, Id);
            ::RegDeleteKeyValueW(HKEY_CURRENT_USER, Registered, L"FizzNib");
            ::RegDeleteTreeW(HKEY_CURRENT_USER, Document);
        }
        ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    }

    void ask_windows()
    {
        ::ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
    }
#endif

    std::optional<bool> system_is_dark()
    {
#ifdef _WIN32
        DWORD light = 1, size = sizeof light;
        if (::RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) != ERROR_SUCCESS) return {};
        return light == 0;
#else
        try
        {
            auto const r = run_process("gsettings", { "get", "org.gnome.desktop.interface", "color-scheme" }, {});
            if (r.exitCode != 0) return {};
            return r.output.find("dark") != std::string::npos;
        }
        catch (std::exception const&) { return {}; }
#endif
    }

    void open_externally(std::string const& aTarget)
    {
#ifdef _WIN32
        ::ShellExecuteW(nullptr, L"open", path_from_utf8(aTarget).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
        run_process("xdg-open", { aTarget }, {});
#endif
    }
}
