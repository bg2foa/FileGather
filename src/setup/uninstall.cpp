#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include "install_path.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr const wchar_t* kUninstallKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FileGather";
constexpr const wchar_t* kDirShellKey =
    L"Software\\Classes\\Directory\\shell\\FileGather.Source";

std::wstring get_install_dir() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf)) return {};
    return fs::path(std::wstring(buf, len)).parent_path().wstring();
}

std::wstring get_known_folder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        out = p;
        CoTaskMemFree(p);
    }
    return out;
}

void remove_dir_if_empty(const std::wstring& dir) {
    RemoveDirectoryW(dir.c_str());
}

std::vector<DWORD> find_running_fg_pids() {
    std::vector<DWORD> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"FileGather.exe") == 0) {
                pids.push_back(pe.th32ProcessID);
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pids;
}

void close_running_fg() {
    auto pids = find_running_fg_pids();
    for (DWORD pid : pids) {
        HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (hProc) {
            TerminateProcess(hProc, 0);
            WaitForSingleObject(hProc, 2000);
            CloseHandle(hProc);
        }
    }
}

void spawn_delayed_self_delete(const std::wstring& install_dir) {
    std::wstring clean_dir = fg::setup_path::strip_trailing_sep(install_dir);
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 2 >nul & rd /s /q \"" + clean_dir + L"\"";
    std::wstring suite_parent = fg::setup_path::bg2foa_suite_parent_dir(clean_dir);
    if (!suite_parent.empty()) {
        // rd without /s removes bg2foa-tools only when completely empty (safe if sibling tools exist)
        cmd += L" & rd \"" + suite_parent + L"\" 2>nul";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring mutable_cmd = cmd;
    if (CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool silent = false;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            if (_wcsicmp(a.c_str(), L"/S") == 0 || _wcsicmp(a.c_str(), L"-S") == 0 ||
                _wcsicmp(a.c_str(), L"--silent") == 0) {
                silent = true;
            }
        }
        LocalFree(argv);
    }

    if (!silent) {
        int rc = MessageBoxW(
            nullptr,
            L"确定要从计算机上卸载 文件归集器 (FileGather) 吗？\n\n"
            L"卸载将移除安装目录中的程序文件、右键菜单以及快捷方式（不会删除您已归集的文件）。",
            L"卸载 文件归集器 (FileGather)",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (rc != IDYES) return 0;
    }

    close_running_fg();

    std::wstring install_dir = get_install_dir();
    if (install_dir.empty()) return 1;

    // 1. Remove Explorer folder context menu
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kDirShellKey);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);

    // 2. Remove Start Menu & Desktop shortcuts
    std::wstring prog_menu = get_known_folder(FOLDERID_CommonPrograms);
    if (!prog_menu.empty()) {
        std::wstring sm_dir = prog_menu + L"\\FileGather";
        DeleteFileW((sm_dir + L"\\文件归集器.lnk").c_str());
        DeleteFileW((sm_dir + L"\\卸载 文件归集器.lnk").c_str());
        remove_dir_if_empty(sm_dir);
    }
    std::wstring pub_desktop = get_known_folder(FOLDERID_PublicDesktop);
    if (!pub_desktop.empty()) {
        DeleteFileW((pub_desktop + L"\\文件归集器.lnk").c_str());
    }

    // 3. Remove Add/Remove Programs registry entry
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kUninstallKey);

    // 4. Delete FileGather.exe and schedule self-cleanup of Uninstall.exe + folder
    DeleteFileW((fs::path(install_dir) / L"FileGather.exe").c_str());
    spawn_delayed_self_delete(install_dir);

    if (!silent) {
        MessageBoxW(nullptr, L"文件归集器 (FileGather) 已成功卸载。",
                    L"卸载完成", MB_OK | MB_ICONINFORMATION);
    }
    return 0;
}
