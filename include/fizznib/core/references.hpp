// FizzNib - bibliographies (BibTeX and CSL JSON) and export with Pandoc
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/workspace.hpp>

namespace fizznib
{
    struct bibliography_entry
    {
        std::string key;
        std::string authors;
        std::string title;
        std::string year;
        std::vector<std::string> files = {}; // of the work itself, as the bibliography gives them (they may be relative to it)
        std::string summary() const; // Authors (year): Title
    };
    using bibliography = std::map<std::string, bibliography_entry>;
    bibliography parse_bibtex(std::string_view aText);
    bibliography parse_csl_json(std::string_view aText); // throws std::runtime_error if it isn't JSON
    // where those that can be read as documents are, of those that are there
    std::vector<fs::path> attachments(bibliography_entry const& aEntry, fs::path const& aBibliography);
    bibliography load_bibliography(fs::path const& aPath);

    struct export_format { std::string name; std::string extension; std::string writer; };
    std::vector<export_format> const& export_formats();
    // a document as it is exported: without #tags, and with [[links]] as plain text, if asked
    std::string prepare_export(std::string_view aText, bool aStripTags, bool aStripLinks);
    std::vector<std::string> pandoc_arguments(fs::path const& aSource, fs::path const& aTarget, export_format const& aFormat, std::optional<fs::path> const& aBibliography);
    struct process_result { int exitCode; std::string output; };
    // runs a program without a shell (so that nothing in a file's name is a command) and waits for it
    process_result run_process(std::string const& aProgram, std::vector<std::string> const& aArguments, fs::path const& aWorkingDirectory);
}
