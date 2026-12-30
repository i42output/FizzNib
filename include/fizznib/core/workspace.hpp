// FizzNib - workspaces: the files in the open folders and what they say about each other
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/markdown.hpp>

#include <filesystem>
#include <map>
#include <optional>
#include <set>

namespace fizznib
{
    namespace fs = std::filesystem;

    std::string path_to_utf8(fs::path const& aPath);
    fs::path path_from_utf8(std::string_view aPath);
    std::optional<std::string> read_file(fs::path const& aPath);
    // written beside the file, then renamed over it, so that a failure can't leave half a document
    void write_file(fs::path const& aPath, std::string_view aContents);
    bool is_document(fs::path const& aPath);

    struct document_info
    {
        fs::path path;
        std::string id; // Zettelkasten ID (14 digits by default), if any
        fs::file_time_type modified;
        analysis content;
        std::string name() const { return path_to_utf8(path.stem()); }
        std::string display_name() const { return content.title.empty() ? name() : content.title; }
    };

    struct tree_node
    {
        fs::path path;
        bool directory;
        std::vector<tree_node> children; // directories first, then by name
    };

    class workspace
    {
    public:
        void open(fs::path const& aFolder);
        void close(fs::path const& aFolder);
        std::vector<fs::path> const& folders() const { return iFolders; }
        // brings the index up to date with the disk (unchanged files aren't read again); true if anything changed
        bool refresh();
        // a document's content as it is in an editor
        void update(fs::path const& aPath, std::string_view aContents, analysis const& aAnalysis);
        std::vector<tree_node> const& tree() const { return iTree; }
        std::map<fs::path, document_info> const& documents() const { return iDocuments; }
    public:
        std::optional<fs::path> resolve(std::string_view aLink) const; // by ID, file name (with or without extension), or title
        std::vector<fs::path> backlinks(fs::path const& aPath) const;
        // documents that share tags with this one, the most in common first
        std::vector<std::pair<fs::path, std::size_t>> related(fs::path const& aPath) const;
        std::map<std::string, std::size_t> tags() const; // tag: number of documents
    private:
        tree_node scan(fs::path const& aFolder, std::set<fs::path>& aFound, int aDepth) const;
    private:
        std::vector<fs::path> iFolders;
        std::vector<tree_node> iTree;
        std::map<fs::path, document_info> iDocuments;
    };

    std::string extract_id(std::string_view aName, std::string_view aContents);
    std::string make_id(); // YYYYMMDDhhmmss, now
}
