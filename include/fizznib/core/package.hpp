// FizzNib - files made of others: ZIP, PNG, and Textbundles (a document with its images: textbundle.org)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/workspace.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fizznib
{
    std::string deflate(std::string_view aData);
    std::string inflate(std::string_view aData, std::size_t aMost = std::size_t{ 1 } << 30); // throws if it's damaged, or longer than aMost

    std::string make_zip(std::vector<std::pair<std::string, std::string>> const& aFiles); // names (with /) and contents
    std::vector<std::pair<std::string, std::string>> open_zip(std::string_view aZip); // throws if it isn't one, or a name in it leads outside it

    std::string make_png(std::size_t aWidth, std::size_t aHeight, std::vector<std::uint8_t> const& aPixels); // RGBA, from the top

    // the document with the images that its folder has: a folder (.textbundle) or a ZIP of one (.textpack), by aTarget's extension
    void export_textbundle(fs::path const& aSource, std::string_view aContents, fs::path const& aTarget);
    // into aFolder, with the images in a folder beside it; returns the document
    fs::path import_textbundle(fs::path const& aSource, fs::path const& aFolder);
}
