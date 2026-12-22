#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace fg::gui {

struct LaunchArgs {
    std::wstring initial_source;
    std::wstring initial_target;
    std::wstring initial_ext;
    bool is_installed_edition = false;
    std::wstring exe_path;
};

int run_gui_window(HINSTANCE hinst, const LaunchArgs& args);

} // namespace fg::gui
