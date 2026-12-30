// FizzNib - PDFs
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/pdf.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <mutex>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fizznib
{
    namespace
    {
        // PDFium's C functions (see its fpdfview.h, fpdf_text.h and fpdf_doc.h): declared here, so that it isn't needed to build this
        struct library
        {
            struct size { float width, height; };
            void (*InitLibrary)() = nullptr;
            unsigned long (*GetLastError)() = nullptr;
            void* (*LoadMemDocument64)(void const*, std::size_t, char const*) = nullptr;
            void (*CloseDocument)(void*) = nullptr;
            int (*GetPageCount)(void*) = nullptr;
            int (*GetPageSizeByIndexF)(void*, int, size*) = nullptr;
            void* (*LoadPage)(void*, int) = nullptr;
            void (*ClosePage)(void*) = nullptr;
            void* (*Bitmap_CreateEx)(int, int, int, void*, int) = nullptr;
            int (*Bitmap_FillRect)(void*, int, int, int, int, unsigned long) = nullptr;
            void (*Bitmap_Destroy)(void*) = nullptr;
            void (*RenderPageBitmap)(void*, void*, int, int, int, int, int, int) = nullptr;
            int (*DeviceToPage)(void*, int, int, int, int, int, int, int, double*, double*) = nullptr;
            int (*PageToDevice)(void*, int, int, int, int, int, double, double, int*, int*) = nullptr;
            void* (*Text_LoadPage)(void*) = nullptr;
            void (*Text_ClosePage)(void*) = nullptr;
            int (*Text_CountChars)(void*) = nullptr;
            unsigned int (*Text_GetUnicode)(void*, int) = nullptr;
            int (*Text_GetCharIndexAtPos)(void*, double, double, double, double) = nullptr;
            int (*Text_CountRects)(void*, int, int) = nullptr;
            int (*Text_GetRect)(void*, int, double*, double*, double*, double*) = nullptr;
            void* (*Link_GetLinkAtPoint)(void*, double, double) = nullptr;
            void* (*Link_GetDest)(void*, void*) = nullptr;
            void* (*Link_GetAction)(void*) = nullptr;
            unsigned long (*Action_GetType)(void*) = nullptr;
            void* (*Action_GetDest)(void*, void*) = nullptr;
            unsigned long (*Action_GetURIPath)(void*, void*, void*, unsigned long) = nullptr;
            int (*Dest_GetDestPageIndex)(void*, void*) = nullptr;
            void* (*Bookmark_GetFirstChild)(void*, void*) = nullptr;
            void* (*Bookmark_GetNextSibling)(void*, void*) = nullptr;
            unsigned long (*Bookmark_GetTitle)(void*, void*, unsigned long) = nullptr;
            void* (*Bookmark_GetDest)(void*, void*) = nullptr;
            void* (*Bookmark_GetAction)(void*) = nullptr;
            bool ready = false;
            std::mutex busy; // (it can only do one thing at a time)

            library()
            {
#ifdef _WIN32
                // only the one beside the program
                std::wstring path(32768, L'\0');
                path.resize(::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
                auto const module = ::LoadLibraryExW((fs::path{ path }.parent_path() / L"pdfium.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
                if (module == nullptr) return;
                auto const find = [&](char const* aName) { return reinterpret_cast<void*>(::GetProcAddress(module, aName)); };
#else
                std::error_code ec;
                auto const beside = fs::read_symlink("/proc/self/exe", ec).parent_path() / "libpdfium.so";
                auto module = ::dlopen(beside.c_str(), RTLD_NOW | RTLD_LOCAL);
                if (module == nullptr) module = ::dlopen("libpdfium.so", RTLD_NOW | RTLD_LOCAL);
                if (module == nullptr) return;
                auto const find = [&](char const* aName) { return ::dlsym(module, aName); };
#endif
                bool all = true;
                auto const get = [&]<typename F>(F& aFunction, char const* aName) { aFunction = reinterpret_cast<F>(find(aName)); all = all && aFunction != nullptr; };
                get(InitLibrary, "FPDF_InitLibrary"); get(GetLastError, "FPDF_GetLastError");
                get(LoadMemDocument64, "FPDF_LoadMemDocument64"); get(CloseDocument, "FPDF_CloseDocument");
                get(GetPageCount, "FPDF_GetPageCount"); get(GetPageSizeByIndexF, "FPDF_GetPageSizeByIndexF");
                get(LoadPage, "FPDF_LoadPage"); get(ClosePage, "FPDF_ClosePage");
                get(Bitmap_CreateEx, "FPDFBitmap_CreateEx"); get(Bitmap_FillRect, "FPDFBitmap_FillRect"); get(Bitmap_Destroy, "FPDFBitmap_Destroy");
                get(RenderPageBitmap, "FPDF_RenderPageBitmap"); get(DeviceToPage, "FPDF_DeviceToPage"); get(PageToDevice, "FPDF_PageToDevice");
                get(Text_LoadPage, "FPDFText_LoadPage"); get(Text_ClosePage, "FPDFText_ClosePage"); get(Text_CountChars, "FPDFText_CountChars");
                get(Text_GetUnicode, "FPDFText_GetUnicode"); get(Text_GetCharIndexAtPos, "FPDFText_GetCharIndexAtPos");
                get(Text_CountRects, "FPDFText_CountRects"); get(Text_GetRect, "FPDFText_GetRect");
                get(Link_GetLinkAtPoint, "FPDFLink_GetLinkAtPoint"); get(Link_GetDest, "FPDFLink_GetDest"); get(Link_GetAction, "FPDFLink_GetAction");
                get(Action_GetType, "FPDFAction_GetType"); get(Action_GetDest, "FPDFAction_GetDest"); get(Action_GetURIPath, "FPDFAction_GetURIPath");
                get(Dest_GetDestPageIndex, "FPDFDest_GetDestPageIndex");
                get(Bookmark_GetFirstChild, "FPDFBookmark_GetFirstChild"); get(Bookmark_GetNextSibling, "FPDFBookmark_GetNextSibling");
                get(Bookmark_GetTitle, "FPDFBookmark_GetTitle"); get(Bookmark_GetDest, "FPDFBookmark_GetDest"); get(Bookmark_GetAction, "FPDFBookmark_GetAction");
                if (!all) return;
                InitLibrary();
                ready = true;
            }
        };

        library& pdfium()
        {
            static auto& l = *new library; // (never unloaded: a page may still be being drawn when the program ends)
            return l;
        }

        constexpr int Scale = 100; // places are asked for in whole pixels, so there are this many in a point
        constexpr unsigned long GoTo = 1, Uri = 3; // kinds of action
    }

    struct pdf_document::loaded
    {
        std::size_t number;
        void* page;
        void* text;
        int width, height; // in 1/Scale points
        loaded(void* aDocument, std::size_t aNumber, extents const& aSize) :
            number{ aNumber }, page{ pdfium().LoadPage(aDocument, static_cast<int>(aNumber)) }, text{ page != nullptr ? pdfium().Text_LoadPage(page) : nullptr },
            width{ static_cast<int>(std::lround(aSize.width * Scale)) }, height{ static_cast<int>(std::lround(aSize.height * Scale)) } {}
        ~loaded()
        {
            if (text != nullptr) pdfium().Text_ClosePage(text);
            if (page != nullptr) pdfium().ClosePage(page);
        }
        std::pair<double, double> to_page(double aX, double aY) const
        {
            double x = 0.0, y = 0.0;
            pdfium().DeviceToPage(page, 0, 0, width, height, 0, static_cast<int>(aX * Scale), static_cast<int>(aY * Scale), &x, &y);
            return { x, y };
        }
        std::pair<double, double> from_page(double aX, double aY) const
        {
            int x = 0, y = 0;
            pdfium().PageToDevice(page, 0, 0, width, height, 0, aX, aY, &x, &y);
            return { static_cast<double>(x) / Scale, static_cast<double>(y) / Scale };
        }
    };

    bool pdf_document::available() { return pdfium().ready; }

    pdf_document::pdf_document(fs::path const& aPath, std::string const& aPassword)
    {
        auto& l = pdfium();
        if (!l.ready) throw std::runtime_error{ "PDFium isn't installed" };
        auto data = read_file(aPath);
        if (!data) throw std::runtime_error{ "Could not read " + path_to_utf8(aPath) };
        iData = std::move(*data);
        std::scoped_lock const lock{ l.busy };
        iDocument = l.LoadMemDocument64(iData.data(), iData.size(), aPassword.empty() ? nullptr : aPassword.c_str());
        if (iDocument == nullptr)
        {
            if (l.GetLastError() == 4) throw pdf_needs_password{};
            throw std::runtime_error{ path_to_utf8(aPath.filename()) + " isn't a PDF that can be read" };
        }
        auto const count = l.GetPageCount(iDocument);
        for (int i = 0; i < count; ++i)
        {
            library::size s{ 612.0f, 792.0f };
            if (!l.GetPageSizeByIndexF(iDocument, i, &s) || !(s.width >= 1.0f && s.height >= 1.0f && s.width <= 20000.0f && s.height <= 20000.0f)) s = { 612.0f, 792.0f };
            iPages.push_back({ s.width, s.height });
        }
        // the contents, as far as they're worth showing (and they can lead back to themselves)
        std::function<void(void*, int)> const add = [&](void* aParent, int aDepth)
        {
            for (auto b = l.Bookmark_GetFirstChild(iDocument, aParent); b != nullptr && iContents.size() < 5000; b = l.Bookmark_GetNextSibling(iDocument, b))
            {
                std::u16string title(l.Bookmark_GetTitle(b, nullptr, 0) / 2, u'\0');
                l.Bookmark_GetTitle(b, title.data(), static_cast<unsigned long>(title.size() * 2));
                std::u32string name;
                for (std::size_t i = 0; i < title.size() && title[i] != u'\0'; ++i)
                    if (title[i] >= 0xD800 && title[i] < 0xDC00 && i + 1 < title.size() && title[i + 1] >= 0xDC00 && title[i + 1] < 0xE000) { name += static_cast<char32_t>(0x10000 + ((title[i] - 0xD800) << 10) + (title[i + 1] - 0xDC00)); ++i; }
                    else name += title[i] < 0x20 ? U' ' : title[i] >= 0xD800 && title[i] < 0xE000 ? U'\uFFFD' : static_cast<char32_t>(title[i]);
                auto dest = l.Bookmark_GetDest(iDocument, b);
                if (dest == nullptr) if (auto const action = l.Bookmark_GetAction(b); action != nullptr && l.Action_GetType(action) == GoTo) dest = l.Action_GetDest(iDocument, action);
                auto const page = dest != nullptr ? l.Dest_GetDestPageIndex(iDocument, dest) : -1;
                iContents.push_back({ to_utf8(name), page >= 0 && page < count ? std::optional<std::size_t>{ static_cast<std::size_t>(page) } : std::nullopt, aDepth });
                if (aDepth < 8) add(b, aDepth + 1);
            }
        };
        add(nullptr, 0);
    }

    pdf_document::~pdf_document()
    {
        if (iDocument == nullptr) return;
        std::scoped_lock const lock{ pdfium().busy };
        iLoaded.clear();
        pdfium().CloseDocument(iDocument);
    }

    pdf_document::loaded& pdf_document::page(std::size_t aPage) const
    {
        auto const i = std::find_if(iLoaded.begin(), iLoaded.end(), [&](auto const& p) { return p->number == aPage; });
        if (i != iLoaded.end()) std::rotate(iLoaded.begin(), i, i + 1);
        else
        {
            if (iLoaded.size() >= 6) iLoaded.pop_back();
            iLoaded.insert(iLoaded.begin(), std::make_unique<loaded>(iDocument, aPage, iPages.at(aPage)));
        }
        return *iLoaded.front();
    }

    std::vector<std::uint8_t> pdf_document::render(std::size_t aPage, std::size_t aWidth, std::size_t aHeight) const
    {
        std::vector<std::uint8_t> pixels(aWidth * aHeight * 4, 0xFF);
        auto& l = pdfium();
        std::scoped_lock const lock{ l.busy };
        auto const& p = page(aPage);
        auto const w = static_cast<int>(aWidth), h = static_cast<int>(aHeight);
        if (p.page == nullptr || w == 0 || h == 0) return pixels;
        constexpr int Bgra = 4, Annotations = 0x01, ReverseByteOrder = 0x10;
        if (auto const bitmap = l.Bitmap_CreateEx(w, h, Bgra, pixels.data(), w * 4))
        {
            l.Bitmap_FillRect(bitmap, 0, 0, w, h, 0xFFFFFFFF);
            l.RenderPageBitmap(bitmap, p.page, 0, 0, w, h, 0, Annotations | ReverseByteOrder);
            l.Bitmap_Destroy(bitmap);
        }
        return pixels;
    }

    std::u32string pdf_document::text(std::size_t aPage) const
    {
        auto& l = pdfium();
        std::scoped_lock const lock{ l.busy };
        auto const& p = page(aPage);
        std::u32string result;
        if (p.text == nullptr) return result;
        for (int i = 0, count = l.Text_CountChars(p.text); i < count; ++i)
        {
            auto const c = static_cast<char32_t>(l.Text_GetUnicode(p.text, i));
            // (one for each, so that they can be counted: \r is before each \n, and 0xFFFE or 2 is a hyphen where a word is broken)
            result += c == U'\r' || c == 0 ? U' ' : c == 0xFFFE || c == 2 ? U'-' : c > 0x10FFFF || (c >= 0xD800 && c < 0xE000) ? char32_t{ 0xFFFD } : c;
        }
        return result;
    }

    std::optional<std::size_t> pdf_document::character_at(std::size_t aPage, double aX, double aY) const
    {
        auto& l = pdfium();
        std::scoped_lock const lock{ l.busy };
        auto const& p = page(aPage);
        if (p.text == nullptr) return {};
        auto const [x, y] = p.to_page(aX, aY);
        auto const i = l.Text_GetCharIndexAtPos(p.text, x, y, 6.0, 6.0);
        return i >= 0 ? std::optional<std::size_t>{ static_cast<std::size_t>(i) } : std::nullopt;
    }

    std::vector<pdf_document::box> pdf_document::boxes(std::size_t aPage, std::size_t aFirst, std::size_t aLast) const
    {
        std::vector<box> result;
        auto& l = pdfium();
        std::scoped_lock const lock{ l.busy };
        auto const& p = page(aPage);
        if (p.text == nullptr || aLast <= aFirst) return result;
        for (int i = 0, count = l.Text_CountRects(p.text, static_cast<int>(aFirst), static_cast<int>(aLast - aFirst)); i < count; ++i)
        {
            double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0;
            if (!l.Text_GetRect(p.text, i, &left, &top, &right, &bottom)) continue;
            auto const a = p.from_page(left, top), b = p.from_page(right, bottom);
            result.push_back({ std::min(a.first, b.first), std::min(a.second, b.second), std::max(a.first, b.first), std::max(a.second, b.second) });
        }
        return result;
    }

    std::optional<pdf_document::link> pdf_document::link_at(std::size_t aPage, double aX, double aY) const
    {
        auto& l = pdfium();
        std::scoped_lock const lock{ l.busy };
        auto const& p = page(aPage);
        if (p.page == nullptr) return {};
        auto const [x, y] = p.to_page(aX, aY);
        auto const found = l.Link_GetLinkAtPoint(p.page, x, y);
        if (found == nullptr) return {};
        auto dest = l.Link_GetDest(iDocument, found);
        auto const action = l.Link_GetAction(found);
        if (dest == nullptr && action != nullptr && l.Action_GetType(action) == GoTo) dest = l.Action_GetDest(iDocument, action);
        if (dest != nullptr)
            if (auto const n = l.Dest_GetDestPageIndex(iDocument, dest); n >= 0 && static_cast<std::size_t>(n) < iPages.size()) return link{ {}, static_cast<std::size_t>(n) };
        if (action == nullptr || l.Action_GetType(action) != Uri) return {};
        std::string address(l.Action_GetURIPath(iDocument, action, nullptr, 0), '\0');
        l.Action_GetURIPath(iDocument, action, address.data(), static_cast<unsigned long>(address.size()));
        address.resize(std::min(address.find('\0'), address.size()));
        return link{ address, {} };
    }
}
