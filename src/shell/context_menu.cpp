#include "context_menu.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <filesystem>

namespace fs = std::filesystem;

namespace fg {

namespace {

#ifndef FG_PORTABLE
constexpr const wchar_t* kUninstallKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FileGather";
constexpr const wchar_t* kDirShellKey =
    L"Software\\Classes\\Directory\\shell\\FileGather.Source";

std::wstring normalize_exe(const std::wstring& p) {
    if (p.empty()) return {};
    std::error_code ec;
    fs::path abs_p = fs::weakly_canonical(fs::path(p), ec);
    if (ec || abs_p.empty()) abs_p = fs::path(p);
    std::wstring s = abs_p.wstring();
    for (auto& ch : s) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return s;
}
#endif

} // namespace

std::wstring get_module_exe_path() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf)) return {};
    return std::wstring(buf, len);
}

bool is_installed_edition() {
#ifdef FG_PORTABLE
    return false;
#else
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t loc[MAX_PATH * 2]{};
    DWORD sz = sizeof(loc);
    DWORD type = 0;
    bool ok = false;
    if (RegQueryValueExW(hKey, L"InstallLocation", nullptr, &type,
                         reinterpret_cast<LPBYTE>(loc), &sz) == ERROR_SUCCESS &&
        type == REG_SZ && loc[0] != L'\0') {
        std::wstring inst_exe = (fs::path(loc) / L"FileGather.exe").wstring();
        std::wstring cur_exe = get_module_exe_path();
        std::error_code ec;
        if (fs::exists(inst_exe, ec) && normalize_exe(inst_exe) == normalize_exe(cur_exe)) {
            ok = true;
        }
    }
    RegCloseKey(hKey);
    return ok;
#endif
}

#ifndef FG_PORTABLE

bool is_context_menu_installed() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kDirShellKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return true;
    }
    return false;
}

bool install_context_menu_hklm(const std::wstring& exe_path) {
    if (exe_path.empty()) return false;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kDirShellKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const wchar_t* label = L"使用文件归集器打开为来源目录(&G)";
    RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(label),
                   static_cast<DWORD>((wcslen(label) + 1) * sizeof(wchar_t)));
    const wchar_t* icon_val = exe_path.c_str();
    RegSetValueExW(hKey, L"Icon", 0, REG_SZ, reinterpret_cast<const BYTE*>(icon_val),
                   static_cast<DWORD>((exe_path.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);

    std::wstring cmd_key = std::wstring(kDirShellKey) + L"\\command";
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, cmd_key.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    std::wstring cmd = L"\"" + exe_path + L"\" \"%1\"";
    RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                   static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}

bool uninstall_context_menu_hklm() {
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kDirShellKey);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}

#endif

} // namespace fg
