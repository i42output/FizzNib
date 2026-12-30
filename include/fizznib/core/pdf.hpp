// FizzNib - PDFs, read by PDFium (https://pdfium.googlesource.com/pdfium), which is only loaded once one is opened
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/workspace.hpp>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace fizznib
{
    struct pdf_needs_password : std::runtime_error { pdf_needs_password() : std::runtime_error{ "This PDF has a password" } {} };

    inline bool is_pdf(fs::path const& aPath) { return to_lower(path_to_utf8(aPath.extension())) == ".pdf"; }

    // pages are counted from 0, and places on them are in points (1/72 inch) from the top left
    class pdf_document
    {
    public:
        struct extents { double width, height; };
        struct box { double left, top, right, bottom; };
        struct link { std::string address; /* or */ std::optional<std::size_t> page; };
        struct chapter { std::string title; std::optional<std::size_t> page; int depth; };
    public:
        static bool available(); // whether PDFium is there: beside the program, or installed on Linux
        // these throw std::runtime_error if the file isn't a PDF that can be read
        explicit pdf_document(fs::path const& aPath, std::string const& aPassword = {});
        ~pdf_document();
        pdf_document(pdf_document const&) = delete;
        pdf_document& operator=(pdf_document const&) = delete;
        std::vector<extents> const& pages() const { return iPages; }
        std::vector<chapter> const& contents() const { return iContents; }
        // these can be used from any thread, but only one is done at a time
        std::vector<std::uint8_t> render(std::size_t aPage, std::size_t aWidth, std::size_t aHeight) const; // RGBA
        std::u32string text(std::size_t aPage) const;
        std::optional<std::size_t> character_at(std::size_t aPage, double aX, double aY) const; // in text()
        std::vector<box> boxes(std::size_t aPage, std::size_t aFirst, std::size_t aLast) const; // around those characters, a line at a time
        std::optional<link> link_at(std::size_t aPage, double aX, double aY) const;
    private:
        struct loaded;
        loaded& page(std::size_t aPage) const;
    private:
        std::string iData; // (PDFium reads it as it goes)
        void* iDocument = nullptr;
        std::vector<extents> iPages;
        std::vector<chapter> iContents;
        mutable std::vector<std::unique_ptr<loaded>> iLoaded; // the last few that were used
    };
}
