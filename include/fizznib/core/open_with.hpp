// FizzNib - being opened by other programs: files given on the command line, and being what opens .md files
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <fizznib/core/workspace.hpp>

namespace fizznib
{
    struct command_line
    {
        std::vector<fs::path> files; // and folders
        bool help = false, version = false, newWindow = false;
        std::string unknown; // an option that isn't one
    };
    command_line read_command_line(int argc, char* argv[]);
    std::string usage();
    void print(std::string const& aText); // where the program was started from
    inline fs::path const NewWindow = "--new-window"; // sent as if it were a file

    // files go to the program that's already running, if it is, rather than being opened by another
    class instance
    {
    public:
        explicit instance(fs::path const& aSettingsFolder);
        ~instance();
        instance(instance const&) = delete;
        instance& operator=(instance const&) = delete;
        bool first() const { return iFirst; }
        void send(std::vector<fs::path> const& aFiles) const;
        std::optional<std::vector<fs::path>> received() const; // (without any files: the program was started again, so it's wanted)
    private:
        fs::path iFolder;
        bool iFirst = false;
        void* iMutex = nullptr;
        int iLock = -1;
    };

    std::optional<bool> system_is_dark(); // none: it doesn't say
    void open_externally(std::string const& aTarget); // a file, folder or address, with the system's program for it

#ifdef _WIN32
    // whether .md files open with this program (which only the user can decide once they've chosen another for them: see ask_windows())
    bool opens_markdown();
    void open_markdown(bool aOpen);
    void ask_windows();
#endif
}
