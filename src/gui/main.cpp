// FizzNib
// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"

#include <fizznib/core/open_with.hpp>

#include <neolib/app/application_info.hpp>
#include <neogfx/app/app.hpp>
#include <neogfx/gfx/image.hpp>
#include <neogfx/hid/i_surface_manager.hpp>

int main(int argc, char* argv[])
{
    namespace ng = neogfx;
    auto options = fizznib::read_command_line(argc, argv);
    if (options.help || options.version || !options.unknown.empty())
    {
        fizznib::print(options.help ? fizznib::usage() : options.version ? "FizzNib " FIZZNIB_VERSION "\n" : "There's no such option as " + options.unknown + "\n\n" + fizznib::usage());
        return options.unknown.empty() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    auto& files = options.files;
    fizznib::instance const programs{ fizznib::path_from_utf8(neolib::settings_folder("FizzNib", "i42 Software")) };
    // (the first window is new anyway)
    if (options.newWindow && !programs.first()) files.insert(files.begin(), fizznib::NewWindow);
    if (!files.empty() || !programs.first())
        try
        {
            // (opened by whichever program is running, which may be this one)
            programs.send(files);
            if (!programs.first()) return EXIT_SUCCESS;
        }
        catch (std::exception const&) {}
    ng::app app(argc, argv, "FizzNib", "i42 Software");
    try
    {
        app.set_default_window_icon(ng::image{ ":/fizznib/fizznib-icon.svg" });
        fizznib::session session{ app, programs };
        session.open_windows();
        return app.exec();
    }
    catch (std::exception const& e)
    {
        app.thread().halt();
        ng::service<ng::debug::logger>() << "ng::app::exec: terminating with exception: " << e.what() << std::endl;
        ng::service<ng::i_surface_manager>().display_error_message(ng::string{ "FizzNib - Abnormal Program Termination" }, ng::string{ e.what() });
        return EXIT_FAILURE;
    }
}
