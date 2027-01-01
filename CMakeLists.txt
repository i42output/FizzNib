cmake_minimum_required(VERSION 3.24)
cmake_policy(VERSION 3.24)

project(FizzNib VERSION 1.0.4 LANGUAGES CXX)

option(FIZZNIB_BUILD_APP "Build the app (needs neoGFX; without it only the core library and its tests are built)" ON)
option(FIZZNIB_BUILD_TESTS "Build the tests of the core library" ON)

# neoGFX and neolib install to /usr/local by default (C:/usr/local on Windows)
list(APPEND CMAKE_PREFIX_PATH "/usr/local")
if(WIN32)
    set(OPENSSL_USE_STATIC_LIBS TRUE)
    set(OPENSSL_MSVC_STATIC_RT TRUE)
endif()
# never let a release configuration fall back to a Debug library
set(CMAKE_MAP_IMPORTED_CONFIG_RELEASE "Release;RelWithDebInfo;")
set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL "MinSizeRel;Release;RelWithDebInfo;")
set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO "RelWithDebInfo;Release;")

include(GNUInstallDirs)

# compiler support (as neoGFX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/std:c++latest> /bigobj /utf-8)
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        add_compile_options(/MP)
    endif()
    add_compile_definitions(UNICODE _UNICODE)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-changes-meaning>)
endif()

# static C runtime (must match neoGFX and neolib)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")

# the core: everything that isn't the user interface (no dependencies)
add_library(fizznib_core STATIC
    src/core/assist.cpp
    src/core/edit.cpp
    src/core/files.cpp
    src/core/graph.cpp
    src/core/json.cpp
    src/core/keys.cpp
    src/core/markdown.cpp
    src/core/online.cpp
    src/core/open_with.cpp
    src/core/package.cpp
    src/core/pdf.cpp
    src/core/references.cpp
    src/core/search.cpp
    src/core/settings.cpp
    src/core/spelling.cpp
    src/core/workspace.cpp
    src/core/writing.cpp)
target_include_directories(fizznib_core PUBLIC include)
if(WIN32)
    target_link_libraries(fizznib_core PUBLIC advapi32 shell32 shlwapi)
else()
    target_link_libraries(fizznib_core PUBLIC ${CMAKE_DL_LIBS})
endif()

if(FIZZNIB_BUILD_APP)
    find_package(neogfx CONFIG REQUIRED)
    add_executable(FizzNib
        src/gui/colors.cpp
        src/gui/editor.cpp
        src/gui/extras.cpp
        src/gui/find_bar.cpp
        src/gui/fizz.cpp
        src/gui/graph_view.cpp
        src/gui/helpers.cpp
        src/gui/list_panel.cpp
        src/gui/main.cpp
        src/gui/main_window.cpp
        src/gui/panes.cpp
        src/gui/pdf_view.cpp
        src/gui/preferences.cpp
        src/gui/sounds.cpp
        src/gui/statistics_window.cpp
        src/gui/tray.cpp)
    target_compile_definitions(FizzNib PRIVATE FIZZNIB_VERSION="${PROJECT_VERSION}")
    neogfx_add_resources(FizzNib res/fizznib.nrc)
    if(WIN32)
        # (its icon, and its version for Explorer)
        configure_file(res/version.h.in "${PROJECT_BINARY_DIR}/generated/fizznib_version.h" @ONLY)
        target_sources(FizzNib PRIVATE res/fizznib.rc)
        target_include_directories(FizzNib PRIVATE "${PROJECT_BINARY_DIR}/generated")
        # main() but a GUI (no console) app
        set_property(TARGET FizzNib PROPERTY WIN32_EXECUTABLE ON)
        if(MSVC)
            target_link_options(FizzNib PRIVATE /ENTRY:mainCRTStartup)
        endif()
    endif()
    target_link_libraries(FizzNib PRIVATE fizznib_core neogfx::neogfx)
    # PDFium, which shows PDFs. It isn't needed to build this: it's loaded when a PDF is opened, and without it they open in the system's viewer.
    # See README.md for where to get it.
    find_file(FIZZNIB_PDFIUM NAMES pdfium.dll libpdfium.so PATHS "$ENV{PDFium_DIR}" /usr/local/pdfium PATH_SUFFIXES bin lib NO_DEFAULT_PATH
        DOC "PDFium's library, to put beside the program")
    if(FIZZNIB_PDFIUM)
        message(STATUS "PDFium: ${FIZZNIB_PDFIUM}")
        add_custom_command(TARGET FizzNib POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${FIZZNIB_PDFIUM}" "$<TARGET_FILE_DIR:FizzNib>" VERBATIM)
        install(FILES "${FIZZNIB_PDFIUM}" DESTINATION "${CMAKE_INSTALL_BINDIR}")
        cmake_path(GET FIZZNIB_PDFIUM PARENT_PATH pdfium_folder)
        cmake_path(GET pdfium_folder PARENT_PATH pdfium_folder)
        # (its own licence, and those of what it's made with)
        install(FILES "${pdfium_folder}/LICENSE" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/PDFium" OPTIONAL)
        install(DIRECTORY "${pdfium_folder}/licenses/" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/PDFium" OPTIONAL)
    else()
        message(STATUS "PDFium not found: PDFs will open in the system's viewer")
    endif()
    install(TARGETS FizzNib RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/FizzNib")
    install(FILES README.md DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/FizzNib")
    if(WIN32)
        # what a user's PC needs beside the program: see neogfxTools.cmake for what neoGFX's part of it is
        if(NOT COMMAND neogfx_install_runtime)
            message(FATAL_ERROR "The installed neoGFX is too old to package FizzNib with: build and install neoGFX again.")
        endif()
        neogfx_install_runtime(DESTINATION "${CMAKE_INSTALL_BINDIR}")
    endif()
endif()

if(FIZZNIB_BUILD_TESTS)
    enable_testing()
    add_executable(fizznib_core_tests tests/core_tests.cpp)
    target_link_libraries(fizznib_core_tests PRIVATE fizznib_core)
    add_test(NAME core COMMAND fizznib_core_tests)
endif()

# The installer: "cpack -C Release" in the build directory, or build the PACKAGE target. It needs NSIS (https://nsis.sourceforge.io),
# and installs whatever the install() rules above do.
if(WIN32 AND FIZZNIB_BUILD_APP)
    set(CPACK_VERBATIM_VARIABLES TRUE)
    set(CPACK_GENERATOR NSIS)
    set(CPACK_PACKAGE_NAME FizzNib)
    set(CPACK_PACKAGE_VENDOR "i42 Software")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A Markdown workbench")
    set(CPACK_PACKAGE_FILE_NAME "FizzNib-${PROJECT_VERSION}-setup")
    set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
    # No version in these, so that a new version replaces the old one.
    set(CPACK_PACKAGE_INSTALL_DIRECTORY FizzNib)
    set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY FizzNib)
    set(CPACK_NSIS_PACKAGE_NAME FizzNib)
    set(CPACK_NSIS_DISPLAY_NAME FizzNib)
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\FizzNib.exe")
    set(CPACK_NSIS_MUI_ICON "${PROJECT_SOURCE_DIR}/res/fizznib.ico")
    set(CPACK_NSIS_MUI_UNIICON "${PROJECT_SOURCE_DIR}/res/fizznib.ico")
    set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)
    set(CPACK_NSIS_CREATE_ICONS_EXTRA
        "CreateShortCut \"$SMPROGRAMS\\$STARTMENU_FOLDER\\FizzNib.lnk\" \"$INSTDIR\\bin\\FizzNib.exe\"")
    set(CPACK_NSIS_DELETE_ICONS_EXTRA "Delete \"$SMPROGRAMS\\$MUI_TEMP\\FizzNib.lnk\"")
    # A tick box on the last page: whether .md files open with FizzNib, for every user (see open_with.cpp, which does the same for one).
    set(CPACK_NSIS_DEFINES [==[
  !define MUI_FINISHPAGE_SHOWREADME ""
  !define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
  !define MUI_FINISHPAGE_SHOWREADME_TEXT "Open Markdown (.md) files with FizzNib"
  !define MUI_FINISHPAGE_SHOWREADME_FUNCTION OpenMarkdown
  Function OpenMarkdown
    ReadRegStr $0 SHCTX "Software\Classes\.md" ""
    StrCmp $0 "FizzNib.Document" +2
    WriteRegStr SHCTX "Software\Classes\FizzNib.Document" "Previous" $0
    WriteRegStr SHCTX "Software\Classes\FizzNib.Document" "" "Markdown document"
    WriteRegStr SHCTX "Software\Classes\FizzNib.Document\DefaultIcon" "" '"$INSTDIR\bin\FizzNib.exe",0'
    WriteRegStr SHCTX "Software\Classes\FizzNib.Document\shell\open\command" "" '"$INSTDIR\bin\FizzNib.exe" "%1"'
    WriteRegStr SHCTX "Software\Classes\FizzNib.Document\Capabilities" "ApplicationName" "FizzNib"
    WriteRegStr SHCTX "Software\Classes\FizzNib.Document\Capabilities" "ApplicationDescription" "A Markdown workbench"
    WriteRegStr SHCTX "Software\Classes\FizzNib.Document\Capabilities\FileAssociations" ".md" "FizzNib.Document"
    WriteRegStr SHCTX "Software\RegisteredApplications" "FizzNib" "Software\Classes\FizzNib.Document\Capabilities"
    WriteRegStr SHCTX "Software\Classes\.md\OpenWithProgids" "FizzNib.Document" ""
    WriteRegStr SHCTX "Software\Classes\.md" "" "FizzNib.Document"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, i 0, i 0)'
  FunctionEnd
  !macro CloseMarkdown Root
    ReadRegStr $0 ${Root} "Software\Classes\.md" ""
    StrCmp $0 "FizzNib.Document" 0 Other${Root}
    ReadRegStr $0 ${Root} "Software\Classes\FizzNib.Document" "Previous"
    StrCmp $0 "" 0 Restore${Root}
    DeleteRegValue ${Root} "Software\Classes\.md" ""
    Goto Other${Root}
  Restore${Root}:
    WriteRegStr ${Root} "Software\Classes\.md" "" $0
  Other${Root}:
    DeleteRegValue ${Root} "Software\Classes\.md\OpenWithProgids" "FizzNib.Document"
    DeleteRegValue ${Root} "Software\RegisteredApplications" "FizzNib"
    DeleteRegKey ${Root} "Software\Classes\FizzNib.Document"
  !macroend
]==])
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [==[
  !insertmacro CloseMarkdown SHCTX
  !insertmacro CloseMarkdown HKCU
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, i 0, i 0)'
]==])
    include(CPack)
endif()
