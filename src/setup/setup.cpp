#include "../core/gather.hpp"
#include "../core/types.hpp"
#include "install_path.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace fg;

namespace {

constexpr int IDR_PACKAGE = 201;
constexpr DWORD kAlgLzms = 0x00000005u;
constexpr int kInfoBlockSize = 1;
constexpr uint8_t kPkgMagic[8] = {'F','G','P','K','G','0','1','\0'};

using DecompHandle = void*;
using FnCreateDecomp = BOOL(WINAPI*)(DWORD, PVOID, DecompHandle*);
using FnCloseDecomp  = BOOL(WINAPI*)(DecompHandle);
using FnDecompress   = BOOL(WINAPI*)(DecompHandle, LPCVOID, SIZE_T, PVOID, SIZE_T, PSIZE_T);
using FnSetCompInfo  = BOOL(WINAPI*)(DecompHandle, int, LPCVOID, SIZE_T);

template <typename Fn>
Fn sym(HMODULE m, const char* name) {
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(m, name)));
}

std::wstring local_utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::wstring get_version_wide() {
    return local_utf8_to_wide(kVersionString);
}

uint32_t get_u32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint64_t get_u64(const uint8_t* p) {
    return uint64_t(get_u32(p)) | (uint64_t(get_u32(p + 4)) << 32);
}

bool decompress_lzms(const uint8_t* comp, size_t comp_len, size_t orig_len, std::vector<uint8_t>& out) {
    HMODULE mod = LoadLibraryW(L"cabinet.dll");
    if (!mod) return false;
    auto pCreate  = sym<FnCreateDecomp>(mod, "CreateDecompressor");
    auto pClose   = sym<FnCloseDecomp>(mod, "CloseDecompressor");
    auto pDecomp  = sym<FnDecompress>(mod, "Decompress");
    auto pSetInfo = sym<FnSetCompInfo>(mod, "SetDecompressorInformation");

    DecompHandle h = nullptr;
    if (!pCreate(kAlgLzms, nullptr, &h)) return false;
    DWORD blk = 4u << 20;
    if (pSetInfo) pSetInfo(h, kInfoBlockSize, &blk, sizeof(blk));

    out.resize(orig_len);
    SIZE_T out_len = 0;
    BOOL ok = pDecomp(h, comp, comp_len, out.data(), out.size(), &out_len);
    pClose(h);
    return ok && out_len == orig_len;
}

bool extract_embedded_package(const fs::path& install_dir) {
    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_PACKAGE), RT_RCDATA);
    if (!hRes) return false;
    HGLOBAL hGlob = LoadResource(nullptr, hRes);
    if (!hGlob) return false;
    const uint8_t* data = static_cast<const uint8_t*>(LockResource(hGlob));
    DWORD sz = SizeofResource(nullptr, hRes);
    if (!data || sz < 12) return false;

    if (std::memcmp(data, kPkgMagic, 8) != 0) return false;
    const uint32_t count = get_u32(data + 8);
    size_t pos = 12;

    std::error_code ec;
    fs::create_directories(install_dir, ec);
    if (ec) return false;

    for (uint32_t i = 0; i < count; ++i) {
        if (pos + 16 > sz) return false;
        uint32_t name_len = get_u32(data + pos);
        uint64_t raw_len  = get_u64(data + pos + 4);
        uint32_t comp_len = get_u32(data + pos + 12);
        pos += 16;
        if (pos + name_len + comp_len > sz) return false;

        std::string name_u8(reinterpret_cast<const char*>(data + pos), name_len);
        pos += name_len;

        std::vector<uint8_t> raw;
        if (!decompress_lzms(data + pos, comp_len, static_cast<size_t>(raw_len), raw)) {
            return false;
        }
        pos += comp_len;

        std::wstring fname = local_utf8_to_wide(name_u8);
        fs::path out_p = install_dir / fname;
        std::ofstream ofs(out_p, std::ios::binary | std::ios::trunc);
        if (!ofs || !ofs.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
            return false;
        }
    }
    return true;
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

constexpr const wchar_t* kUninstallKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FileGather";
constexpr const wchar_t* kDirShellKey =
    L"Software\\Classes\\Directory\\shell\\FileGather.Source";

std::wstring get_program_files_dir() {
#ifdef _WIN64
    std::wstring pf = get_known_folder(FOLDERID_ProgramFilesX64);
    if (pf.empty()) pf = get_known_folder(FOLDERID_ProgramFiles);
    if (pf.empty()) pf = L"C:\\Program Files";
    return pf;
#else
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    const bool is_os_64 = (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
                           si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64);
    if (is_os_64) {
        wchar_t win_dir[MAX_PATH]{};
        UINT n = GetWindowsDirectoryW(win_dir, MAX_PATH);
        if (n >= 3 && n < MAX_PATH && win_dir[1] == L':' && win_dir[2] == L'\\') {
            return std::wstring(1, win_dir[0]) + L":\\Program Files";
        }
        return L"C:\\Program Files";
    }
    std::wstring pf = get_known_folder(FOLDERID_ProgramFiles);
    if (pf.empty()) pf = L"C:\\Program Files";
    return pf;
#endif
}

std::wstring get_program_files_x86_dir() {
    std::wstring pf86 = get_known_folder(FOLDERID_ProgramFilesX86);
    if (pf86.empty()) pf86 = L"C:\\Program Files (x86)";
    return pf86;
}

std::wstring get_registered_install_dir() {
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, KEY_READ, &h) != ERROR_SUCCESS) {
        return {};
    }
    wchar_t buf[MAX_PATH * 2]{};
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    std::wstring out;
    if (RegQueryValueExW(h, L"InstallLocation", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS &&
        type == REG_SZ && buf[0] != L'\0') {
        out = buf;
    }
    RegCloseKey(h);
    return out;
}

std::wstring default_install_dir() {
    // If previously installed to a custom location, reuse previous InstallLocation;
    // if not installed yet or previously installed to the legacy 0.1.x default path,
    // default to C:\Program Files\bg2foa-tools\FileGather.
    std::wstring pf = get_program_files_dir();
    std::wstring prev = get_registered_install_dir();
    if (!prev.empty() && !fg::setup_path::is_legacy_default_install_dir(prev, pf, get_program_files_x86_dir())) {
        return prev;
    }
    return fg::setup_path::make_default_install_dir(pf);
}

void cleanup_legacy_default_install_dir_if_needed(const std::wstring& prev_install_dir,
                                                  const std::wstring& new_install_dir) {
    if (prev_install_dir.empty() || new_install_dir.empty()) return;
    std::wstring pf = get_program_files_dir();
    std::wstring pf86 = get_program_files_x86_dir();
    if (!fg::setup_path::is_legacy_default_install_dir(prev_install_dir, pf, pf86)) return;
    if (!fg::setup_path::is_same_install_path(prev_install_dir, new_install_dir)) {
        // Remove only FileGather's own binaries and remove the legacy directory only if completely empty.
        DeleteFileW((fs::path(prev_install_dir) / L"FileGather.exe").c_str());
        DeleteFileW((fs::path(prev_install_dir) / L"Uninstall.exe").c_str());
        RemoveDirectoryW(prev_install_dir.c_str());
    }
}

bool create_shortcut(const std::wstring& lnk_path, const std::wstring& target_exe,
                     const std::wstring& args, const std::wstring& desc,
                     const std::wstring& work_dir, const std::wstring& icon_path) {
    IShellLinkW* psl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&psl))) || !psl) {
        return false;
    }
    psl->SetPath(target_exe.c_str());
    if (!args.empty()) psl->SetArguments(args.c_str());
    if (!desc.empty()) psl->SetDescription(desc.c_str());
    if (!work_dir.empty()) psl->SetWorkingDirectory(work_dir.c_str());
    if (!icon_path.empty()) psl->SetIconLocation(icon_path.c_str(), 0);

    IPersistFile* ppf = nullptr;
    HRESULT hr = psl->QueryInterface(IID_PPV_ARGS(&ppf));
    bool ok = false;
    if (SUCCEEDED(hr) && ppf) {
        std::error_code ec;
        fs::path p(lnk_path);
        if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
        ok = SUCCEEDED(ppf->Save(lnk_path.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

void register_uninstall_entry(const std::wstring& install_dir) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &h, nullptr) != ERROR_SUCCESS) {
        return;
    }

    auto set_sz = [&](const wchar_t* name, const std::wstring& val) {
        RegSetValueExW(h, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()),
                       static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
    };
    auto set_dw = [&](const wchar_t* name, DWORD val) {
        RegSetValueExW(h, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    };

#ifdef _WIN64
    const wchar_t* disp = L"文件归集器 FileGather (64-bit)";
#else
    const wchar_t* disp = L"文件归集器 FileGather (32-bit)";
#endif
    std::wstring exe = (fs::path(install_dir) / L"FileGather.exe").wstring();
    std::wstring uninst = (fs::path(install_dir) / L"Uninstall.exe").wstring();

    set_sz(L"DisplayName", disp);
    set_sz(L"DisplayVersion", get_version_wide());
    set_sz(L"Publisher", L"FileGather (@bg2foa)");
    set_sz(L"InstallLocation", install_dir);
    set_sz(L"DisplayIcon", L"\"" + exe + L"\",0");
    set_sz(L"UninstallString", L"\"" + uninst + L"\"");
    set_sz(L"QuietUninstallString", L"\"" + uninst + L"\" /S");
    set_dw(L"NoModify", 1);
    set_dw(L"NoRepair", 1);
    set_dw(L"EstimatedSize", 1024);

    RegCloseKey(h);
}

void register_dir_context_menu(const std::wstring& exe_path) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kDirShellKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return;
    }
    const wchar_t* label = L"使用文件归集器打开为来源目录(&G)";
    RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(label),
                   static_cast<DWORD>((wcslen(label) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hKey, L"Icon", 0, REG_SZ, reinterpret_cast<const BYTE*>(exe_path.c_str()),
                   static_cast<DWORD>((exe_path.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);

    std::wstring cmd_key = std::wstring(kDirShellKey) + L"\\command";
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, cmd_key.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return;
    }
    std::wstring cmd = L"\"" + exe_path + L"\" \"%1\"";
    RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                   static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

// ============================================================
// 安装判断逻辑（参考 SecureShardStorage 0.3.0）
// ============================================================
struct SemVer {
    int major = -1;
    int minor = 0;
    int patch = 0;
    bool valid() const { return major >= 0; }
};

SemVer parse_semver(const std::wstring& s) {
    SemVer v{};
    int parts[3] = {-1, 0, 0};
    size_t pos = 0;
    for (int idx = 0; idx < 3 && pos < s.size(); ++idx) {
        size_t end = s.find(L'.', pos);
        if (end == std::wstring::npos) end = s.size();
        if (end == pos) return {};
        int val = 0;
        for (size_t i = pos; i < end; ++i) {
            if (s[i] < L'0' || s[i] > L'9') return {};
            val = val * 10 + (s[i] - L'0');
        }
        parts[idx] = val;
        if (end < s.size()) pos = end + 1;
        else break;
    }
    v.major = parts[0];
    v.minor = parts[1];
    v.patch = parts[2];
    return v;
}

int compare_semver(const SemVer& a, const SemVer& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    return 0;
}

SemVer get_installed_semver() {
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, KEY_READ, &h) != ERROR_SUCCESS) {
        return {};
    }

    auto query_sz = [&](const wchar_t* name) -> std::wstring {
        wchar_t buf[MAX_PATH * 2]{};
        DWORD sz = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(h, name, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS &&
            type == REG_SZ && buf[0] != L'\0') {
            return buf;
        }
        return {};
    };

    std::wstring ver_str = query_sz(L"DisplayVersion");
    std::wstring loc_str = query_sz(L"InstallLocation");
    RegCloseKey(h);

    if (ver_str.empty()) return {};
    std::error_code ec;
    if (!loc_str.empty() && !fs::exists(fs::path(loc_str) / L"FileGather.exe", ec)) {
        return {};
    }
    return parse_semver(ver_str);
}

std::vector<DWORD> find_running_filegather_pids() {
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

struct CloseEnumCtx {
    const std::vector<DWORD>* pids = nullptr;
};

BOOL CALLBACK close_pid_windows_cb(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<CloseEnumCtx*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != 0 && ctx && ctx->pids &&
        std::find(ctx->pids->begin(), ctx->pids->end(), pid) != ctx->pids->end()) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

void close_running_filegather_processes() {
    std::vector<DWORD> pids = find_running_filegather_pids();
    if (pids.empty()) return;

    CloseEnumCtx ctx{&pids};
    EnumWindows(close_pid_windows_cb, reinterpret_cast<LPARAM>(&ctx));

    for (int i = 0; i < 20; ++i) {
        if (find_running_filegather_pids().empty()) return;
        Sleep(100);
    }

    for (DWORD pid : find_running_filegather_pids()) {
        HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (hProc) {
            TerminateProcess(hProc, 0);
            WaitForSingleObject(hProc, 3000);
            CloseHandle(hProc);
        }
    }
    Sleep(200);
}

bool perform_install(const std::wstring& install_dir, bool add_context_menu,
                     bool add_start_menu, bool add_desktop, bool launch_after,
                     const std::function<void(const std::wstring&, int)>& on_status) {
    if (on_status) on_status(L"正在释放程序文件到 " + install_dir + L" ...", 25);
    if (!extract_embedded_package(fs::path(install_dir))) {
        return false;
    }

    std::wstring exe = (fs::path(install_dir) / L"FileGather.exe").wstring();
    std::wstring uninst = (fs::path(install_dir) / L"Uninstall.exe").wstring();

    if (on_status) on_status(L"正在注册卸载信息与快捷方式...", 55);
    register_uninstall_entry(install_dir);

    if (add_start_menu) {
        std::wstring prog_menu = get_known_folder(FOLDERID_CommonPrograms);
        if (!prog_menu.empty()) {
            std::wstring sm_dir = prog_menu + L"\\FileGather";
            create_shortcut(sm_dir + L"\\文件归集器.lnk", exe, L"",
                            L"文件归集器 (FileGather) - 极简同类型文件归集工具", install_dir, exe);
            create_shortcut(sm_dir + L"\\卸载 文件归集器.lnk", uninst, L"",
                            L"卸载 文件归集器 (FileGather)", install_dir, exe);
        }
    }

    if (add_desktop) {
        std::wstring pub_desktop = get_known_folder(FOLDERID_PublicDesktop);
        if (!pub_desktop.empty()) {
            create_shortcut(pub_desktop + L"\\文件归集器.lnk", exe, L"",
                            L"文件归集器 (FileGather) - 极简同类型文件归集工具", install_dir, exe);
        }
    }

    if (add_context_menu) {
        if (on_status) on_status(L"正在注册文件夹右键菜单 (HKLM)...", 85);
        register_dir_context_menu(exe);
    }

    if (on_status) on_status(L"安装完成！", 100);

    if (launch_after) {
        ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, install_dir.c_str(), SW_SHOWNORMAL);
    }
    return true;
}

// ============================================================
// 极简黑白蓝安装程序界面（参考 SecureShardStorage 0.3.0）
// ============================================================
struct Palette {
    static constexpr COLORREF Bg           = RGB(255, 255, 255);
    static constexpr COLORREF Surface      = RGB(247, 247, 248);
    static constexpr COLORREF SurfaceHover = RGB(236, 236, 240);
    static constexpr COLORREF Border       = RGB(204, 204, 210);
    static constexpr COLORREF Divider      = RGB(226, 226, 231);
    static constexpr COLORREF Dark         = RGB(18, 18, 22);
    static constexpr COLORREF Text         = RGB(24, 24, 27);
    static constexpr COLORREF Muted        = RGB(113, 113, 122);
    static constexpr COLORREF Blue         = RGB(37, 99, 235);
    static constexpr COLORREF BlueHover    = RGB(29, 78, 216);
};

void fill_c(HDC hdc, const RECT& r, COLORREF c) {
    HBRUSH br = CreateSolidBrush(c);
    FillRect(hdc, &r, br);
    DeleteObject(br);
}

void draw_border_rect(HDC hdc, const RECT& rc, COLORREF c) {
    fill_c(hdc, {rc.left, rc.top, rc.right, rc.top + 1}, c);
    fill_c(hdc, {rc.left, rc.bottom - 1, rc.right, rc.bottom}, c);
    fill_c(hdc, {rc.left, rc.top, rc.left + 1, rc.bottom}, c);
    fill_c(hdc, {rc.right - 1, rc.top, rc.right, rc.bottom}, c);
}

void draw_flat_btn(const DRAWITEMSTRUCT& dis, bool primary, bool hovered, HFONT font) {
    HDC hdc = dis.hDC;
    RECT rc = dis.rcItem;
    const bool disabled = (dis.itemState & ODS_DISABLED) != 0;
    COLORREF bg = primary
                      ? (disabled ? RGB(168, 190, 245) : (hovered ? Palette::BlueHover : Palette::Blue))
                      : (disabled ? Palette::Surface : (hovered ? Palette::SurfaceHover : Palette::Bg));
    COLORREF bd = primary ? bg : (disabled ? Palette::Border : (hovered ? Palette::Dark : RGB(166, 166, 174)));
    COLORREF fg = primary ? Palette::Bg : (disabled ? Palette::Muted : Palette::Text);

    fill_c(hdc, rc, bg);
    draw_border_rect(hdc, rc, bd);

    wchar_t txt[64]{};
    GetWindowTextW(dis.hwndItem, txt, 64);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    HGDIOBJ old = SelectObject(hdc, font);
    DrawTextW(hdc, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (old) SelectObject(hdc, old);
    if ((dis.itemState & ODS_FOCUS) && !disabled) {
        RECT fr = rc;
        InflateRect(&fr, -3, -3);
        draw_border_rect(hdc, fr, primary ? RGB(255, 255, 255) : Palette::Dark);
    }
}

struct PromptDlgState {
    HWND owner = nullptr;
    std::wstring title;
    std::wstring message;
    std::wstring btn_cancel_text; // empty => single "确定" button
    HFONT font_ui = nullptr;
    HBRUSH br_bg = nullptr;
    HICON icon_app = nullptr;
    UINT dpi = 96;
    HWND h_btn_left = nullptr;
    HWND h_btn_right = nullptr;
    int hover_id = 0;
    int result = 0; // 0: exit / cancel, 1: confirm ("确定" or "关闭并安装")
    bool done = false;

    int S(int px) const { return MulDiv(px, static_cast<int>(dpi ? dpi : 96u), 96); }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        PromptDlgState* self = nullptr;
        if (msg == WM_NCCREATE) {
            self = static_cast<PromptDlgState*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<PromptDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_CREATE: {
                self->dpi = GetDpiForWindow(hwnd);
                if (!self->dpi) self->dpi = 96;
                self->font_ui = CreateFontW(-self->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                             CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
                self->br_bg = CreateSolidBrush(Palette::Bg);
                self->icon_app = LoadIconW(
                    self->owner ? reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(self->owner, GWLP_HINSTANCE)) : nullptr,
                    MAKEINTRESOURCEW(101));

                auto mk_btn = [&](const wchar_t* text, int x, int y, int w, int h, int id) -> HWND {
                    HWND b = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                              self->S(x), self->S(y), self->S(w), self->S(h),
                                              hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                              reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(self->owner, GWLP_HINSTANCE)), nullptr);
                    SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(self->font_ui), TRUE);
                    SetWindowTheme(b, L"", L"");
                    return b;
                };

                if (self->btn_cancel_text.empty()) {
                    self->h_btn_right = mk_btn(L"确定", 298, 102, 78, 28, IDOK);
                } else {
                    self->h_btn_left  = mk_btn(self->btn_cancel_text.c_str(), 126, 102, 130, 28, IDCANCEL);
                    self->h_btn_right = mk_btn(L"关闭并安装", 268, 102, 108, 28, IDOK);
                }
                SetFocus(self->h_btn_right);
                return 0;
            }
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd, &ps);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                fill_c(hdc, rc, Palette::Bg);
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, Palette::Text);
                HGDIOBJ old = SelectObject(hdc, self->font_ui);
                RECT tr{self->S(24), self->S(22), rc.right - self->S(24), self->S(88)};
                DrawTextW(hdc, self->message.c_str(), -1, &tr, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
                if (old) SelectObject(hdc, old);
                EndPaint(hwnd, &ps);
                return 0;
            }
            case WM_CTLCOLORBTN:
            case WM_CTLCOLORSTATIC:
                return reinterpret_cast<LRESULT>(self->br_bg);
            case WM_MEASUREITEM: {
                auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
                if (mis && mis->CtlType == ODT_BUTTON) mis->itemHeight = self->S(28);
                return TRUE;
            }
            case WM_DRAWITEM: {
                auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
                if (dis && dis->CtlType == ODT_BUTTON) {
                    bool prim = (dis->CtlID == IDOK);
                    draw_flat_btn(*dis, prim, self->hover_id == static_cast<int>(dis->CtlID), self->font_ui);
                    return TRUE;
                }
                break;
            }
            case WM_COMMAND: {
                int id = LOWORD(wp);
                if (id == IDOK) { self->result = 1; DestroyWindow(hwnd); return 0; }
                if (id == IDCANCEL) { self->result = 0; DestroyWindow(hwnd); return 0; }
                break;
            }
            case WM_KEYDOWN: {
                if (wp == VK_ESCAPE) { self->result = 0; DestroyWindow(hwnd); return 0; }
                if (wp == VK_RETURN) {
                    HWND f = GetFocus();
                    self->result = (self->h_btn_left && f == self->h_btn_left) ? 0 : 1;
                    DestroyWindow(hwnd);
                    return 0;
                }
                break;
            }
            case WM_MOUSEMOVE: {
                POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                int nh = 0;
                for (HWND b : {self->h_btn_left, self->h_btn_right}) {
                    if (!b) continue;
                    RECT r{}; GetWindowRect(b, &r);
                    MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&r), 2);
                    if (PtInRect(&r, pt)) { nh = GetDlgCtrlID(b); break; }
                }
                if (nh != self->hover_id) {
                    int old = self->hover_id;
                    self->hover_id = nh;
                    if (old) InvalidateRect(GetDlgItem(hwnd, old), nullptr, TRUE);
                    if (nh) InvalidateRect(GetDlgItem(hwnd, nh), nullptr, TRUE);
                }
                break;
            }
            case WM_CLOSE:
                self->result = 0;
                DestroyWindow(hwnd);
                return 0;
            case WM_DESTROY:
                if (self->font_ui) DeleteObject(self->font_ui);
                if (self->br_bg) DeleteObject(self->br_bg);
                self->done = true;
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

int show_prompt_dialog(HWND owner, UINT dpi, const std::wstring& title,
                       const std::wstring& message, const std::wstring& btn_cancel_text) {
    HINSTANCE hinst = owner ? reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(owner, GWLP_HINSTANCE)) : GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &PromptDlgState::Proc;
        wc.hInstance = hinst;
        wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"FileGatherPromptDialogClass";
        RegisterClassExW(&wc);
        registered = true;
    }

    PromptDlgState st;
    st.owner = owner;
    st.title = title;
    st.message = message;
    st.btn_cancel_text = btn_cancel_text;
    st.dpi = dpi ? dpi : 96;

    RECT rc{0, 0, st.S(400), st.S(154)};
    AdjustWindowRectEx(&rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    int x = 100, y = 100;
    RECT anchor{};
    if (owner && GetWindowRect(owner, &anchor)) {
        x = anchor.left + ((anchor.right - anchor.left) - w) / 2;
        y = anchor.top + ((anchor.bottom - anchor.top) - h) / 2;
    }

    if (owner) EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, L"FileGatherPromptDialogClass",
                               title.c_str(), WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                               x, y, w, h, owner, nullptr, hinst, &st);
    if (dlg) {
        ShowWindow(dlg, SW_SHOWNORMAL);
        UpdateWindow(dlg);
        MSG msg{};
        while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(dlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
    }
    return st.result;
}

struct SetupUi {
    HINSTANCE hinst = nullptr;
    HWND hwnd = nullptr;
    HFONT font_ui = nullptr;
    HFONT font_title = nullptr;
    HBRUSH br_bg = nullptr;
    HICON icon_app = nullptr;
    UINT dpi = 96;

    HWND h_path = nullptr;
    HWND h_chk_shell = nullptr;
    HWND h_chk_start = nullptr;
    HWND h_chk_desk = nullptr;
    HWND h_chk_launch = nullptr;
    HWND h_status = nullptr;
    HWND h_btn_install = nullptr;
    HWND h_btn_cancel = nullptr;
    int hover_id = 0;
    int progress = 0;
    bool done = false;

    int S(int px) const { return MulDiv(px, static_cast<int>(dpi ? dpi : 96u), 96); }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        SetupUi* self = nullptr;
        if (msg == WM_NCCREATE) {
            self = static_cast<SetupUi*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd = hwnd;
        } else {
            self = reinterpret_cast<SetupUi*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_CREATE: {
                self->dpi = GetDpiForWindow(hwnd);
                if (!self->dpi) self->dpi = 96;
                self->font_ui = CreateFontW(-self->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                             CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
                self->font_title = CreateFontW(-self->S(18), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                               CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
                self->br_bg = CreateSolidBrush(Palette::Bg);
                self->icon_app = LoadIconW(self->hinst, MAKEINTRESOURCEW(101));

                auto mk = [&](DWORD ex, const wchar_t* cls, const wchar_t* txt, DWORD st,
                              int x, int y, int w, int h, int id) -> HWND {
                    HWND c = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | st,
                                             self->S(x), self->S(y), self->S(w), self->S(h),
                                             hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                             self->hinst, nullptr);
                    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(self->font_ui), TRUE);
                    SetWindowTheme(c, L"", L"");
                    return c;
                };

                mk(0, L"STATIC", L"安装目录", SS_LEFT,
                   26, 76, 440, 24, -1);
                self->h_path = mk(WS_EX_CLIENTEDGE, L"EDIT", default_install_dir().c_str(),
                                  ES_AUTOHSCROLL | WS_TABSTOP, 26, 102, 378, 26, 101);
                mk(0, L"BUTTON", L"浏览...", BS_OWNERDRAW | WS_TABSTOP, 412, 102, 82, 26, 102);

                mk(0, L"STATIC", L"附加选项", SS_LEFT, 26, 146, 200, 22, -2);
                self->h_chk_shell  = mk(0, L"BUTTON", L"为所有用户添加文件夹右键菜单（打开为来源目录）",
                                        BS_AUTOCHECKBOX | WS_TABSTOP, 26, 172, 460, 24, 103);
                self->h_chk_start  = mk(0, L"BUTTON", L"创建开始菜单快捷方式",
                                        BS_AUTOCHECKBOX | WS_TABSTOP, 26, 200, 460, 24, 104);
                self->h_chk_desk   = mk(0, L"BUTTON", L"创建桌面快捷方式",
                                        BS_AUTOCHECKBOX | WS_TABSTOP, 26, 228, 460, 24, 105);
                self->h_chk_launch = mk(0, L"BUTTON", L"安装完成后立即启动 文件归集器",
                                        BS_AUTOCHECKBOX | WS_TABSTOP, 26, 256, 460, 24, 106);

                for (HWND chk : {self->h_chk_shell, self->h_chk_start, self->h_chk_desk, self->h_chk_launch}) {
                    SendMessageW(chk, BM_SETCHECK, BST_CHECKED, 0);
                }

                self->h_status = mk(0, L"STATIC", L"准备就绪。点击「立即安装」开始。", SS_LEFT,
                                    26, 294, 468, 24, -3);

                self->h_btn_cancel  = mk(0, L"BUTTON", L"取消", BS_OWNERDRAW | WS_TABSTOP, 314, 332, 78, 32, 108);
                self->h_btn_install = mk(0, L"BUTTON", L"立即安装", BS_OWNERDRAW | WS_TABSTOP, 402, 332, 92, 32, 107);
                return 0;
            }

            case WM_ERASEBKGND:
                return 1;

            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd, &ps);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                fill_c(hdc, rc, Palette::Bg);

                // Header bar
                RECT hdr{0, 0, rc.right, self->S(62)};
                fill_c(hdc, hdr, Palette::Bg);
                RECT hline{0, self->S(61), rc.right, self->S(62)};
                fill_c(hdc, hline, Palette::Divider);

                if (self->icon_app) {
                    DrawIconEx(hdc, self->S(24), self->S(17), self->icon_app,
                               self->S(30), self->S(30), 0, nullptr, DI_NORMAL);
                }
                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ old = SelectObject(hdc, self->font_title);
                SetTextColor(hdc, Palette::Dark);
                RECT tr1{self->S(64), self->S(10), self->S(490), self->S(38)};
                DrawTextW(hdc, L"安装 文件归集器 (FileGather)", -1, &tr1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                SelectObject(hdc, self->font_ui);
                SetTextColor(hdc, Palette::Muted);
#ifdef _WIN64
                std::wstring sub = L"FileGather " + get_version_wide() + L" · 64-bit 安装包";
#else
                std::wstring sub = L"FileGather " + get_version_wide() + L" · 32-bit 安装包";
#endif
                RECT tr2{self->S(64), self->S(36), self->S(490), self->S(56)};
                DrawTextW(hdc, sub.c_str(), -1, &tr2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                // Flat progress bar
                RECT pb{self->S(26), self->S(322), self->S(494), self->S(329)};
                fill_c(hdc, pb, Palette::Surface);
                if (self->progress > 0) {
                    RECT pf = pb;
                    pf.right = pf.left + MulDiv(pb.right - pb.left, self->progress, 100);
                    fill_c(hdc, pf, Palette::Blue);
                }
                draw_border_rect(hdc, pb, Palette::Border);

                if (old) SelectObject(hdc, old);
                EndPaint(hwnd, &ps);
                return 0;
            }

            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLOREDIT: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, Palette::Text);
                SetBkColor(hdc, Palette::Bg);
                return reinterpret_cast<LRESULT>(self->br_bg);
            }
            case WM_MEASUREITEM: {
                auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
                if (mis && mis->CtlType == ODT_BUTTON) mis->itemHeight = self->S(32);
                return TRUE;
            }
            case WM_DRAWITEM: {
                auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
                if (dis && dis->CtlType == ODT_BUTTON) {
                    int cid = static_cast<int>(dis->CtlID);
                    bool prim = (cid == 107);
                    draw_flat_btn(*dis, prim, self->hover_id == cid, self->font_ui);
                    return TRUE;
                }
                break;
            }
            case WM_MOUSEMOVE: {
                POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                const int ids[3] = {102, 107, 108};
                int nh = 0;
                for (int id : ids) {
                    HWND b = GetDlgItem(hwnd, id);
                    if (!b || !IsWindowEnabled(b)) continue;
                    RECT r{}; GetWindowRect(b, &r);
                    MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&r), 2);
                    if (PtInRect(&r, pt)) { nh = id; break; }
                }
                if (nh != self->hover_id) {
                    int old = self->hover_id;
                    self->hover_id = nh;
                    if (old) InvalidateRect(GetDlgItem(hwnd, old), nullptr, TRUE);
                    if (nh) InvalidateRect(GetDlgItem(hwnd, nh), nullptr, TRUE);
                }
                break;
            }
            case WM_COMMAND: {
                int id = LOWORD(wp);
                if (id == 102) {
                    IFileOpenDialog* dlg = nullptr;
                    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                                    IID_PPV_ARGS(&dlg))) && dlg) {
                        DWORD opts = 0;
                        dlg->GetOptions(&opts);
                        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
                        dlg->SetTitle(L"选择 文件归集器 安装目录");
                        if (SUCCEEDED(dlg->Show(hwnd))) {
                            IShellItem* item = nullptr;
                            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                                PWSTR p = nullptr;
                                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                                    std::wstring dir = fg::setup_path::build_browse_install_dir(p);
                                    if (!dir.empty()) {
                                        SetWindowTextW(self->h_path, dir.c_str());
                                    }
                                    CoTaskMemFree(p);
                                }
                                item->Release();
                            }
                        }
                        dlg->Release();
                    }
                    return 0;
                }
                if (id == 108) {
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    return 0;
                }
                if (id == 107) {
                    if (self->done) {
                        PostMessageW(hwnd, WM_CLOSE, 0, 0);
                        return 0;
                    }
                    int len = GetWindowTextLengthW(self->h_path);
                    std::wstring raw_dir(static_cast<size_t>(len), L'\0');
                    if (len > 0) {
                        GetWindowTextW(self->h_path, raw_dir.data(), len + 1);
                    }
                    std::wstring dir = fg::setup_path::resolve_manual_install_dir(raw_dir);
                    if (dir.empty()) {
                        show_prompt_dialog(hwnd, self->dpi, L"提示", L"请指定有效的安装目录。", L"");
                        return 0;
                    }

                    // 1. 安装版安装判断逻辑（完全参考 SecureShardStorage 0.3.0）
                    const SemVer cur_ver = parse_semver(get_version_wide());
                    const SemVer inst_ver = get_installed_semver();
                    if (inst_ver.valid()) {
                        const int cmp = compare_semver(cur_ver, inst_ver);
                        if (cmp == 0) {
                            show_prompt_dialog(hwnd, self->dpi, L"提示",
                                               L"已安装此版本，即将退出安装程序。", L"");
                            PostMessageW(hwnd, WM_CLOSE, 0, 0);
                            return 0;
                        }
                        if (cmp < 0) {
                            show_prompt_dialog(hwnd, self->dpi, L"提示",
                                               L"已安装更高版本，即将退出安装程序。", L"");
                            PostMessageW(hwnd, WM_CLOSE, 0, 0);
                            return 0;
                        }
                    }

                    // 2. 检测是否正在运行 FileGather.exe
                    if (!find_running_filegather_pids().empty()) {
                        int choice = show_prompt_dialog(
                            hwnd, self->dpi, L"提示",
                            L"文件归集器正在运行，是否关闭并安装？",
                            L"退出安装程序");
                        if (choice == 0) {
                            PostMessageW(hwnd, WM_CLOSE, 0, 0);
                            return 0;
                        }
                        close_running_filegather_processes();
                    }

                    EnableWindow(self->h_path, FALSE);
                    EnableWindow(GetDlgItem(hwnd, 102), FALSE);
                    for (HWND chk : {self->h_chk_shell, self->h_chk_start, self->h_chk_desk, self->h_chk_launch}) {
                        EnableWindow(chk, FALSE);
                    }
                    EnableWindow(self->h_btn_install, FALSE);
                    EnableWindow(self->h_btn_cancel, FALSE);
                    bool sh = SendMessageW(self->h_chk_shell, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    bool sm = SendMessageW(self->h_chk_start, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    bool dk = SendMessageW(self->h_chk_desk, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    bool ln = SendMessageW(self->h_chk_launch, BM_GETCHECK, 0, 0) == BST_CHECKED;

                    std::wstring prev_install_dir = get_registered_install_dir();
                    bool ok = perform_install(dir, sh, sm, dk, ln, [&](const std::wstring& msg, int pct) {
                        SetWindowTextW(self->h_status, msg.c_str());
                        self->progress = pct;
                        InvalidateRect(hwnd, nullptr, FALSE);
                        UpdateWindow(hwnd);
                    });

                    if (ok) {
                        cleanup_legacy_default_install_dir_if_needed(prev_install_dir, dir);
                        self->done = true;
                        SetWindowTextW(self->h_status, L"安装完成！");
                        self->progress = 100;
                        InvalidateRect(hwnd, nullptr, FALSE);
                        UpdateWindow(hwnd);
                        PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    } else {
                        SetWindowTextW(self->h_status, L"安装失败，请检查目录权限。");
                        MessageBoxW(hwnd, L"安装失败，请确保您具有管理员权限且目录可写。",
                                    L"安装失败", MB_OK | MB_ICONERROR);
                        EnableWindow(self->h_path, TRUE);
                        EnableWindow(GetDlgItem(hwnd, 102), TRUE);
                        for (HWND chk : {self->h_chk_shell, self->h_chk_start, self->h_chk_desk, self->h_chk_launch}) {
                            EnableWindow(chk, TRUE);
                        }
                        EnableWindow(self->h_btn_install, TRUE);
                        EnableWindow(self->h_btn_cancel, TRUE);
                    }
                    return 0;
                }
                break;
            }
            case WM_CLOSE:
                DestroyWindow(hwnd);
                return 0;
            case WM_DESTROY:
                if (self->font_ui) DeleteObject(self->font_ui);
                if (self->font_title) DeleteObject(self->font_title);
                if (self->br_bg) DeleteObject(self->br_bg);
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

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

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool silent = false;
    std::wstring custom_dir;

    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            if (_wcsicmp(a.c_str(), L"/S") == 0 || _wcsicmp(a.c_str(), L"-S") == 0 ||
                _wcsicmp(a.c_str(), L"--silent") == 0) {
                silent = true;
            } else if ((a.rfind(L"/D=", 0) == 0 || a.rfind(L"-D=", 0) == 0) && a.size() > 3) {
                custom_dir = a.substr(3);
            }
        }
        LocalFree(argv);
    }

    if (silent) {
        const SemVer cur_ver = parse_semver(get_version_wide());
        const SemVer inst_ver = get_installed_semver();
        if (inst_ver.valid() && compare_semver(cur_ver, inst_ver) <= 0) {
            return 0;
        }
        if (!find_running_filegather_pids().empty()) {
            close_running_filegather_processes();
        }
        std::wstring dir = custom_dir.empty()
            ? default_install_dir()
            : fg::setup_path::resolve_manual_install_dir(custom_dir);
        if (dir.empty()) return 1;
        std::wstring prev_install_dir = get_registered_install_dir();
        bool ok = perform_install(dir, true, true, true, false, nullptr);
        if (ok) {
            cleanup_legacy_default_install_dir_if_needed(prev_install_dir, dir);
        }
        return ok ? 0 : 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SetupUi::Proc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"FileGatherSetupWindow";
    RegisterClassExW(&wc);

    SetupUi ui;
    ui.hinst = hInstance;
    UINT dpi = 96;
    if (HDC hdc = GetDC(nullptr)) {
        dpi = static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX));
        ReleaseDC(nullptr, hdc);
    }
    if (!dpi) dpi = 96;
    auto sd = [&](int px) { return MulDiv(px, static_cast<int>(dpi), 96); };
    RECT win_rc{0, 0, sd(520), sd(384)};
    const DWORD win_style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&win_rc, win_style, FALSE, 0);
    int w = win_rc.right - win_rc.left;
    int h = win_rc.bottom - win_rc.top;
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = wa.left + ((wa.right - wa.left) - w) / 2;
    int y = wa.top + ((wa.bottom - wa.top) - h) / 2;

    CreateWindowExW(0, wc.lpszClassName, L"文件归集器 (FileGather) 安装程序",
                    win_style, x, y, w, h, nullptr, nullptr, hInstance, &ui);
    ShowWindow(ui.hwnd, SW_SHOWNORMAL);
    UpdateWindow(ui.hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(ui.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}
