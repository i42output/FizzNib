// FizzNib - changing files, projects, and writing statistics
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/references.hpp>
#include <fizznib/core/settings.hpp>

#include <algorithm>
#include <chrono>

namespace fizznib
{
    bool valid_file_name(std::string_view aName); // on Windows too, wherever this is
    // %id, %Y, %M, %D, %h, %m, %s and %title in a pattern for new files' names
    std::string expand_file_name(std::string_view aPattern, std::string_view aTitle);
    fs::path unused_path(fs::path const& aPath); // itself, or with -2, -3... added

    struct file_change { fs::path path; std::string contents; }; // to write
    // the documents whose links lead to aFrom, as they should be once it is aTo (aFrom itself is not moved, and its own links are given under aTo)
    std::vector<file_change> relink(workspace const& aWorkspace, fs::path const& aFrom, fs::path const& aTo);
    void move_file(workspace const& aWorkspace, fs::path const& aFrom, fs::path const& aTo); // with the links to it; throws if aTo exists
    std::vector<file_change> rename_tag(workspace const& aWorkspace, std::string_view aFrom, std::string_view aTo);
    void move_to_trash(fs::path const& aPath); // throws if it can't be, rather than delete it

    // a folder whose documents make one: kept in the folder, as .fizznib-project
    struct project
    {
        std::string title;
        std::vector<std::string> files; // in order, relative to the folder, with /
        std::vector<std::string> formats; // names of export_formats
        std::string bibliography;
    };
    std::optional<project> load_project(fs::path const& aFolder);
    void save_project(fs::path const& aFolder, project const& aProject);
    void remove_project(fs::path const& aFolder);
    std::vector<std::string> project_arguments(fs::path const& aFolder, project const& aProject, fs::path const& aTarget, export_format const& aFormat);

    // how a folder is shown: kept in the folder, as .fizznib-folder
    struct folder_look
    {
        std::string icon; // shown before its name
        std::string color; // #RRGGBB, or empty
        std::string sort; // name, title, newest or oldest; empty: as the rest are
        bool operator==(folder_look const&) const = default;
    };
    folder_look load_folder_look(fs::path const& aFolder);
    void save_folder_look(fs::path const& aFolder, folder_look const& aLook); // (the file is removed if there's nothing to say)

    // the files in a folder that aren't documents
    std::vector<fs::path> other_files(fs::path const& aFolder);

    // a command line's parts, with {file}, {folder} and {name} replaced in each of them: "..." keeps spaces, and nothing is run by a shell
    std::vector<std::string> split_command(std::string_view aCommand, fs::path const& aFile);

    // words written, by day (YYYY-MM-DD), and targets by document
    struct writing_target
    {
        std::size_t count = 0;
        bool characters = false; // rather than words
        bool operator==(writing_target const&) const = default;
    };

    class writing_log
    {
    public:
        explicit writing_log(fs::path aFile);
        void count(fs::path const& aDocument, std::size_t aWords); // as it is now: the difference from last time is what was written
        std::map<std::string, long long> const& days() const { return iDays; }
        long long today() const;
        double average(std::size_t aDays = 30) const; // over the days that anything was written on
        std::optional<writing_target> target(fs::path const& aDocument) const;
        void set_target(fs::path const& aDocument, writing_target aTarget); // (of 0: none)
        void save() const;
    private:
        fs::path iFile;
        std::map<std::string, long long> iDays;
        std::map<std::string, writing_target> iTargets;
        std::map<fs::path, std::size_t> iLast;
    };

    class pomodoro
    {
    public:
        enum class phase { Stopped, Work, ShortBreak, LongBreak };
        struct lengths { std::chrono::seconds work{ 25 * 60 }, shortBreak{ 5 * 60 }, longBreak{ 20 * 60 }; };
        using clock = std::chrono::steady_clock;
        void start(lengths const& aLengths, clock::time_point aNow) { iLengths = aLengths; iDone = 0; iPhase = phase::Work; iBegan = aNow; iEnds = aNow + aLengths.work; }
        void stop() { iPhase = phase::Stopped; }
        bool update(clock::time_point aNow); // true when a phase ends (and the next begins): every fourth break is long
        phase current() const { return iPhase; }
        std::chrono::seconds left(clock::time_point aNow) const { return iPhase == phase::Stopped ? std::chrono::seconds{ 0 } : std::chrono::ceil<std::chrono::seconds>(iEnds - aNow); }
        double progress(clock::time_point aNow) const { return iPhase == phase::Stopped ? 0.0 : std::clamp(std::chrono::duration<double>(aNow - iBegan) / std::chrono::duration<double>(iEnds - iBegan), 0.0, 1.0); } // 1: over
        std::size_t done() const { return iDone; }
    private:
        lengths iLengths;
        phase iPhase = phase::Stopped;
        clock::time_point iBegan{}, iEnds{};
        std::size_t iDone = 0;
    };
}
