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

using SetupLang = fg::setup_path::SetupLang;

struct UninstallStrings {
    const wchar_t* confirm_title;
    const wchar_t* confirm_body;
    const wchar_t* done_title;
    const wchar_t* done_body;
};

const UninstallStrings& get_uninstall_strings(SetupLang lang) {
    static const UninstallStrings kZhCN = {
        L"卸载 文件归集器 (FileGather)",
        L"确定要从计算机上卸载 文件归集器 (FileGather) 吗？\n\n"
        L"卸载将移除安装目录中的程序文件、右键菜单以及快捷方式（不会删除您已归集的文件）。",
        L"卸载完成",
        L"文件归集器 (FileGather) 已成功卸载。",
    };
    static const UninstallStrings kZhTW = {
        L"解除安裝 檔案歸集器 (FileGather)",
        L"確定要從電腦解除安裝 檔案歸集器 (FileGather) 嗎？\n\n"
        L"解除安裝將移除安裝目錄中的程式檔案、右鍵選單以及捷徑（不會刪除您已歸集的檔案）。",
        L"解除安裝完成",
        L"檔案歸集器 (FileGather) 已成功解除安裝。",
    };
    static const UninstallStrings kEn = {
        L"Uninstall FileGather",
        L"Are you sure you want to uninstall FileGather from this computer?\n\n"
        L"This will remove program files, the folder context menu, and shortcuts without deleting your gathered files.",
        L"Uninstall Complete",
        L"FileGather has been successfully uninstalled.",
    };
    static const UninstallStrings kRu = {
        L"Удаление FileGather",
        L"Вы действительно хотите удалить FileGather с этого компьютера?\n\n"
        L"Будут удалены файлы программы, контекстное меню папок и ярлыки (собранные вами файлы затронуты не будут).",
        L"Удаление завершено",
        L"Программа FileGather успешно удалена.",
    };
    static const UninstallStrings kEs = {
        L"Desinstalar FileGather",
        L"¿Seguro que desea desinstalar FileGather de este equipo?\n\n"
        L"Se eliminarán los archivos del programa, el menú contextual de carpetas y los accesos directos (no se borrarán sus archivos recopilados).",
        L"Desinstalación completada",
        L"FileGather se ha desinstalado correctamente.",
    };
    static const UninstallStrings kPt = {
        L"Desinstalar FileGather",
        L"Tem certeza de que deseja desinstalar o FileGather deste computador?\n\n"
        L"Serão removidos os arquivos do programa, o menu de contexto de pastas e os atalhos (seus arquivos coletados não serão excluídos).",
        L"Desinstalação concluída",
        L"O FileGather foi desinstalado com sucesso.",
    };
    static const UninstallStrings kFr = {
        L"Désinstaller FileGather",
        L"Voulez-vous vraiment désinstaller FileGather de cet ordinateur ?\n\n"
        L"Les fichiers du programme, le menu contextuel des dossiers et les raccourcis seront supprimés (vos fichiers collectés seront conservés).",
        L"Désinstallation terminée",
        L"FileGather a été désinstallé avec succès.",
    };
    static const UninstallStrings kDe = {
        L"FileGather deinstallieren",
        L"Möchten Sie FileGather wirklich von diesem Computer deinstallieren?\n\n"
        L"Programmdateien, Ordner-Kontextmenü und Verknüpfungen werden entfernt (Ihre gesammelten Dateien bleiben erhalten).",
        L"Deinstallation abgeschlossen",
        L"FileGather wurde erfolgreich deinstalliert.",
    };
    static const UninstallStrings kJa = {
        L"FileGather のアンインストール",
        L"このコンピューターから FileGather をアンインストールしますか？\n\n"
        L"プログラムファイル、フォルダー右クリックメニュー、ショートカットを削除します（整理済みのファイルは削除されません）。",
        L"アンインストール完了",
        L"FileGather のアンインストールが完了しました。",
    };
    static const UninstallStrings kKo = {
        L"FileGather 제거",
        L"이 컴퓨터에서 FileGather를 제거하시겠습니까?\n\n"
        L"프로그램 파일, 폴더 우클릭 메뉴 및 바로 가기가 제거됩니다(수집된 파일은 삭제되지 않습니다).",
        L"제거 완료",
        L"FileGather가 성공적으로 제거되었습니다.",
    };
    switch (lang) {
        case SetupLang::ZhTW: return kZhTW;
        case SetupLang::En:   return kEn;
        case SetupLang::Ru:   return kRu;
        case SetupLang::Es:   return kEs;
        case SetupLang::Pt:   return kPt;
        case SetupLang::Fr:   return kFr;
        case SetupLang::De:   return kDe;
        case SetupLang::Ja:   return kJa;
        case SetupLang::Ko:   return kKo;
        case SetupLang::ZhCN:
        default:              return kZhCN;
    }
}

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
    SetupLang lang = fg::setup_path::detect_system_setup_lang();

    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring a = argv[i];
            if (_wcsicmp(a.c_str(), L"/S") == 0 || _wcsicmp(a.c_str(), L"-S") == 0 ||
                _wcsicmp(a.c_str(), L"--silent") == 0) {
                silent = true;
            } else if (a.rfind(L"/LANG=", 0) == 0 && a.size() > 6) {
                fg::setup_path::parse_setup_lang_override(a.substr(6), lang);
            } else if (a.rfind(L"--lang=", 0) == 0 && a.size() > 7) {
                fg::setup_path::parse_setup_lang_override(a.substr(7), lang);
            } else if (a.rfind(L"--lang", 0) == 0 && i + 1 < argc) {
                fg::setup_path::parse_setup_lang_override(argv[++i], lang);
            }
        }
        LocalFree(argv);
    }

    const auto& S10n = get_uninstall_strings(lang);

    if (!silent) {
        int rc = MessageBoxW(
            nullptr,
            S10n.confirm_body,
            S10n.confirm_title,
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (rc != IDYES) return 0;
    }

    close_running_fg();

    std::wstring install_dir = get_install_dir();
    if (install_dir.empty()) return 1;

    // 1. Remove Explorer folder context menu
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kDirShellKey);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);

    // 2. Remove Start Menu & Desktop shortcuts across all localized names
    const wchar_t* app_lnks[] = { L"文件归集器.lnk", L"檔案歸集器.lnk", L"FileGather.lnk" };
    const wchar_t* uninst_lnks[] = {
        L"卸载 文件归集器.lnk",
        L"解除安裝 檔案歸集器.lnk",
        L"Uninstall FileGather.lnk",
        L"Удалить FileGather.lnk",
        L"Desinstalar FileGather.lnk",
        L"Désinstaller FileGather.lnk",
        L"FileGather deinstallieren.lnk",
        L"FileGather のアンインストール.lnk",
        L"FileGather 제거.lnk",
    };
    std::wstring prog_menu = get_known_folder(FOLDERID_CommonPrograms);
    if (!prog_menu.empty()) {
        std::wstring sm_dir = prog_menu + L"\\FileGather";
        for (const wchar_t* name : app_lnks) {
            DeleteFileW((sm_dir + L"\\" + name).c_str());
        }
        for (const wchar_t* name : uninst_lnks) {
            DeleteFileW((sm_dir + L"\\" + name).c_str());
        }
        remove_dir_if_empty(sm_dir);
    }
    std::wstring pub_desktop = get_known_folder(FOLDERID_PublicDesktop);
    if (!pub_desktop.empty()) {
        for (const wchar_t* name : app_lnks) {
            DeleteFileW((pub_desktop + L"\\" + name).c_str());
        }
    }

    // 3. Remove Add/Remove Programs registry entry
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kUninstallKey);

    // 4. Delete FileGather.exe and schedule self-cleanup of Uninstall.exe + folder
    DeleteFileW((fs::path(install_dir) / L"FileGather.exe").c_str());
    spawn_delayed_self_delete(install_dir);

    if (!silent) {
        MessageBoxW(nullptr, S10n.done_body,
                    S10n.done_title, MB_OK | MB_ICONINFORMATION);
    }
    return 0;
}
