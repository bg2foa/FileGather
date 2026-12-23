#include "cli/cli.hpp"
#include "core/portable_device.hpp"
#include "gui/app.hpp"
#include "shell/context_menu.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <filesystem>
#include <string>

namespace {

void attach_parent_console_if_needed() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == nullptr || hOut == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE* fp = nullptr;
            freopen_s(&fp, "CONOUT$", "w", stdout);
            freopen_s(&fp, "CONOUT$", "w", stderr);
            freopen_s(&fp, "CONIN$", "r", stdin);
        }
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
        using FnSetDpiCtx = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        auto pSetCtx = reinterpret_cast<FnSetDpiCtx>(
            reinterpret_cast<void*>(GetProcAddress(hUser32, "SetProcessDpiAwarenessContext")));
        if (pSetCtx) {
            pSetCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;

    int exit_code = 0;

#ifndef FG_PORTABLE
    // 1. Silent elevated HKLM shell registration/unregistration helper (Installed Edition only)
    if (argc >= 3 && std::wstring(argv[1]) == L"--shell-elevated") {
        std::wstring action = argv[2];
        bool ok = (action == L"install")
            ? fg::install_context_menu_hklm(fg::get_module_exe_path())
            : fg::uninstall_context_menu_hklm();
        exit_code = ok ? 0 : 1;
        LocalFree(argv);
        return exit_code;
    }
    if (argc >= 2 && std::wstring(argv[1]) == L"--uninstall") {
        fg::uninstall_context_menu_hklm();
        LocalFree(argv);
        return 0;
    }
#endif

    fg::gui::LaunchArgs gui_args;
    gui_args.is_installed_edition = fg::is_installed_edition();
    gui_args.exe_path = fg::get_module_exe_path();

    // 2. Default GUI launch (no arguments)
    if (argc <= 1) {
        exit_code = fg::gui::run_gui_window(hInstance, gui_args);
        LocalFree(argv);
        return exit_code;
    }

    std::wstring first = argv[1];
    if (first == L"--gui") {
        for (int i = 2; i < argc; ++i) {
            std::wstring a = argv[i];
            if ((a == L"-s" || a == L"--source") && i + 1 < argc) {
                gui_args.initial_source = argv[++i];
            } else if ((a == L"-t" || a == L"--target") && i + 1 < argc) {
                gui_args.initial_target = argv[++i];
            } else if ((a == L"-e" || a == L"--ext") && i + 1 < argc) {
                gui_args.initial_ext = argv[++i];
            }
        }
        exit_code = fg::gui::run_gui_window(hInstance, gui_args);
        LocalFree(argv);
        return exit_code;
    }

    // 3. Single existing folder/file or mtp:// path argument -> launch GUI with pre-filled source
    if (argc == 2 && !first.empty() && first[0] != L'-' && first != L"/?") {
        std::error_code ec;
        if (fg::is_portable_path(first) || std::filesystem::exists(first, ec)) {
            gui_args.initial_source = first;
            exit_code = fg::gui::run_gui_window(hInstance, gui_args);
            LocalFree(argv);
            return exit_code;
        }
    }

    // 4. CLI subcommands & flags
    attach_parent_console_if_needed();
    int cli_rc = fg::try_run_cli(argc, argv);
    if (cli_rc >= 0) {
        LocalFree(argv);
        return cli_rc;
    }

    // Fallback: open GUI
    exit_code = fg::gui::run_gui_window(hInstance, gui_args);
    LocalFree(argv);
    return exit_code;
}
