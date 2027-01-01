<picture>
  <source media="(prefers-color-scheme: dark)" srcset="res/fizznib-logo-dark.png">
  <img src="res/fizznib-logo.png" alt="FizzNib" width="508">
</picture>

# FizzNib

A Markdown workbench for notes and academic writing, written in C++23 with [neoGFX](https://github.com/i42output/neoGFX).

FizzNib sets out to do what [Zettlr](https://github.com/Zettlr/Zettlr) does, without *Electron*.
FizzNib is new code with its own design being a separate project, not made or endorsed by Zettlr's authors.

![screen1](screenshots/screen1.png)

## Building

Needs CMake 3.24 or later, a C++23 compiler, and neoGFX and neolib installed (to `/usr/local`, their default prefix, or on `CMAKE_PREFIX_PATH`).
On Windows, from a Visual Studio developer prompt:

    cmake -S . -B ../fizznib-build
    cmake --build ../fizznib-build --config Release
    ctest --test-dir ../fizznib-build -C Release

The program is `bin/Release/FizzNib.exe` in the build folder. `-DFIZZNIB_BUILD_APP=OFF` builds only the core library and its tests, without neoGFX.

Exporting needs [Pandoc](https://pandoc.org) on the PATH (or chosen in the preferences), and PDF also needs a LaTeX engine.

PDFs are shown by [PDFium](https://pdfium.googlesource.com/pdfium), which is optional: without it they open in the system's viewer. Unpack a build
of it (from [pdfium-binaries](https://github.com/bblanchon/pdfium-binaries), say) into `/usr/local/pdfium`, or set the environment variable
`PDFium_DIR` to where it is, and run CMake again. It's then put beside the program, and in the installer.

### Installer

With [NSIS](https://nsis.sourceforge.io) installed, on Windows:

    cd ../fizznib-build
    cpack -C Release

makes `FizzNib-1.0.4-setup.exe`, with the program, `emoji.zip`, and the DLLs from the Vulkan SDK that it needs (`shaderc_shared.dll` and
`spirv-cross-c-shared.dll`).

## Layout

* `include/fizznib/core`, `src/core`: Markdown analysis, workspaces, search, editing commands, bibliographies, export, settings. No dependencies.
* `src/gui`: the neoGFX app: `editor` (a `text_edit`), `list_panel` (a `tree_view`), `main_window`, and `panes` (split panes, and what windows share).
* `res`: the icon, the logo and the translations (`tools/check_translations.py` lists what they lack).
* `tests`: tests of the core.

## What it does

* Workspaces: folders shown as a tree, watched for changes by other programs; filter by name or title
* Live Markdown highlighting: headings, emphasis, code, math, quotes, tables, links, tags, citations, footnotes, front matter
* Zettelkasten: IDs, `[[links]]` by ID, file name or title (Ctrl+click follows them), backlinks, `#tags`, documents that share tags
* Search across the workspace: words, `"phrases"`, `either | or`, `!not`, `#tag`
* Contents, links and references for the current document; moving sections
* Citations from BibTeX or CSL JSON
* Export with Pandoc to HTML, Word, OpenDocument, PDF, LaTeX, EPUB, RTF, reStructuredText, Org and plain text
* Autosave (which never overwrites another program's changes), undo and redo, find and replace, light and dark modes, word counts

* A rendered view beside the editor, with images and math, that CSS can restyle (View > Rendered View Style)
* Images, math and links shown within the text as you write; Vim's and Emacs' keys; grammar, by a LanguageTool server that you choose; English, Chinese, Danish, Finnish, French, German, Japanese, Norwegian, Polish, Portuguese, Spanish, Swedish and Ukrainian
* Tables: inserting, tidying, rows, columns and alignment; text transforms; snippets; autocorrection; completion (Ctrl+Space)
* Spelling with Hunspell dictionaries; writing targets, statistics and a Pomodoro timer
* Renaming and moving files (links to them follow), duplicating, trashing, renaming tags, projects, import and printing with Pandoc

## Licence

GNU General Public License, version 3 or later: see `LICENSE`.
