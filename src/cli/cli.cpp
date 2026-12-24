#include "cli.hpp"

#include "../core/gather.hpp"
#include "../core/types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <io.h>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace fg {

namespace {

void write_handle(HANDLE h, const std::wstring& ws) {
    if (h == nullptr || h == INVALID_HANDLE_VALUE || ws.empty()) return;
    DWORD mode = 0;
    if (GetConsoleMode(h, &mode)) {
        DWORD written = 0;
        WriteConsoleW(h, ws.data(), static_cast<DWORD>(ws.size()), &written, nullptr);
    } else {
        std::string u8 = wide_to_utf8(ws);
        DWORD written = 0;
        WriteFile(h, u8.data(), static_cast<DWORD>(u8.size()), &written, nullptr);
    }
}

void cli_out(const std::wstring& s) {
    write_handle(GetStdHandle(STD_OUTPUT_HANDLE), s);
}

void cli_err(const std::wstring& s) {
    write_handle(GetStdHandle(STD_ERROR_HANDLE), s);
}

std::wstring u8w(const std::string& s) {
    return utf8_to_wide(s);
}

std::wstring to_wstr(uint64_t v) { return std::to_wstring(v); }

std::string json_escape(const std::wstring& ws) {
    std::string u8 = wide_to_utf8(ws);
    std::string out;
    out.reserve(u8.size() + 8);
    for (unsigned char c : u8) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

bool parse_action_str(const std::wstring& s, GatherAction& out) {
    std::wstring l = to_lower_ascii(s);
    if (l == L"move" || l == L"m" || l == L"移动") { out = GatherAction::Move; return true; }
    if (l == L"copy" || l == L"c" || l == L"复制") { out = GatherAction::Copy; return true; }
    return false;
}

bool parse_conflict_str(const std::wstring& s, DuplicatePolicy& out) {
    std::wstring l = to_lower_ascii(s);
    if (l == L"rename" || l == L"auto" || l == L"autoname") { out = DuplicatePolicy::AutoRename; return true; }
    if (l == L"skip") { out = DuplicatePolicy::Skip; return true; }
    if (l == L"overwrite-newer" || l == L"newer") { out = DuplicatePolicy::OverwriteNewer; return true; }
    if (l == L"overwrite" || l == L"replace") { out = DuplicatePolicy::Overwrite; return true; }
    return false;
}

bool parse_organize_str(const std::wstring& s, OrganizeMode& out) {
    std::wstring l = to_lower_ascii(s);
    if (l == L"flat") { out = OrganizeMode::Flat; return true; }
    if (l == L"by-ext" || l == L"ext" || l == L"byext") { out = OrganizeMode::ByExtension; return true; }
    return false;
}

bool parse_cli_lang(const std::wstring& s, UiLang& out) {
    std::wstring l = to_lower_ascii(s);
    if (l == L"zh-cn" || l == L"zh_cn" || l == L"zh-hans" || l == L"zh") { out = UiLang::ZhCN; return true; }
    if (l == L"zh-tw" || l == L"zh_tw" || l == L"zh-hk" || l == L"zh-mo" || l == L"zh-hant") { out = UiLang::ZhTW; return true; }
    if (l == L"en" || l == L"en-us" || l == L"en_us") { out = UiLang::En; return true; }
    if (l == L"ru" || l == L"ru-ru" || l == L"ru_ru") { out = UiLang::Ru; return true; }
    return false;
}

UiLang detect_cli_lang() {
    wchar_t loc[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH) > 0 && loc[0] != L'\0') {
        std::wstring low = to_lower_ascii(loc);
        if (low.rfind(L"zh", 0) == 0) {
            if (low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo" || low.rfind(L"zh-hant", 0) == 0) {
                return UiLang::ZhTW;
            }
            return UiLang::ZhCN;
        }
        if (low == L"ru" || low.rfind(L"ru-", 0) == 0) return UiLang::Ru;
        if (low == L"en" || low.rfind(L"en-", 0) == 0) return UiLang::En;
    }
    LANGID lid = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(lid) == LANG_CHINESE) {
        WORD sub = SUBLANGID(lid);
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU) {
            return UiLang::ZhTW;
        }
        return UiLang::ZhCN;
    }
    if (PRIMARYLANGID(lid) == LANG_RUSSIAN) return UiLang::Ru;
    return UiLang::En;
}

UiLang parse_lang_arg_or_default(int argc, wchar_t** argv) {
    UiLang lang = detect_cli_lang();
    if (!argv) return lang;
    for (int i = 2; i < argc; ++i) {
        std::wstring a = argv[i];
        if ((a == L"--lang" || a == L"-l") && i + 1 < argc) {
            parse_cli_lang(argv[++i], lang);
        } else if (a.rfind(L"--lang=", 0) == 0) {
            parse_cli_lang(a.substr(7), lang);
        }
    }
    return lang;
}

void print_help(UiLang lang) {
    std::wstring ver = u8w(kVersionString);
    if (lang == UiLang::ZhTW) {
        cli_out(
            L"檔案歸集器 (FileGather) " + ver + L" (GPLv3)\n"
            L"用法:\n"
            L"  FileGather.exe                                      啟動圖形介面 (GUI)\n"
            L"  FileGather.exe [source_dir]                         開啟 GUI 並指定來源目錄\n"
            L"  FileGather.exe gather -s <來源目錄> -t <目標目錄> -e <副檔名> [選項]\n"
            L"  FileGather.exe scan   -s <來源目錄> [-e <副檔名>] [選項]\n"
            L"  FileGather.exe --version                            顯示版本與架構資訊\n"
            L"  FileGather.exe --help                               顯示本說明資訊\n"
            L"\n"
            L"gather 選項:\n"
            L"  -s, --source <dir>       來源資料夾路徑（必填，支援本機路徑或手機儲存空間 mtp://手機名/儲存名）\n"
            L"  -t, --target <dir>       目標資料夾路徑（可與來源相同，支援本機或手機儲存空間；必填）\n"
            L"  -e, --ext <list>         副檔名清單，如 \".jpg,.png\" 或 \"*.*\"\n"
            L"  --preset <type>          預設類型: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           僅掃描目前資料夾（不含子資料夾）\n"
            L"  --mode <move|copy>       歸集方式: move 移動（預設）| copy 複製\n"
            L"  --conflict <policy>      重名處理: rename（預設）| skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        存放結構: flat 平鋪（預設）| by-ext 按副檔名分子目錄\n"
            L"  --cleanup-empty          移動完成後清理來源子目錄中的空資料夾\n"
            L"  --skip-same-size         跳過目標目錄中已存在同名且同大小的檔案\n"
            L"  --lang <locale>          介面語言: zh-CN|zh-TW|en-US|ru-RU\n"
            L"  -q, --quiet              簡潔輸出（僅輸出最終統計）\n"
            L"  --json                   以 JSON 格式輸出結果\n"
            L"\n"
            L"scan 選項:\n"
            L"  -s, --source <dir>       來源資料夾路徑（必填，支援本機路徑或手機儲存空間 mtp://手機名/儲存名）\n"
            L"  -e, --ext <list>         副檔名清單，如 \".pdf,.docx\" 或 \"*.*\"\n"
            L"  --preset <type>          預設類型: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           僅掃描目前資料夾（不含子資料夾）\n"
            L"  --lang <locale>          介面語言: zh-CN|zh-TW|en-US|ru-RU\n"
            L"  --json                   以 JSON 格式輸出符合檔案清單\n"
        );
        return;
    }
    if (lang == UiLang::En) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Usage:\n"
            L"  FileGather.exe                                      Launch graphical interface (GUI)\n"
            L"  FileGather.exe [source_dir]                         Open GUI with a source folder\n"
            L"  FileGather.exe gather -s <src> -t <dst> -e <ext> [options]\n"
            L"  FileGather.exe scan   -s <src> [-e <ext>] [options]\n"
            L"  FileGather.exe --version                            Show version and architecture\n"
            L"  FileGather.exe --help                               Show this help message\n"
            L"\n"
            L"gather options:\n"
            L"  -s, --source <dir>       Source folder path (local path or mtp://phone/storage)\n"
            L"  -t, --target <dir>       Target folder path (may equal source; local or mtp://...)\n"
            L"  -e, --ext <list>         Extensions such as \".jpg,.png\" or \"*.*\"\n"
            L"  --preset <type>          Preset: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Scan current folder only (exclude subfolders)\n"
            L"  --mode <move|copy>       Action: move (default) | copy\n"
            L"  --conflict <policy>      Duplicates: rename (default) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Layout: flat (default) | by-ext\n"
            L"  --cleanup-empty          Remove empty source subfolders after moving\n"
            L"  --skip-same-size         Skip existing files with identical name and size\n"
            L"  --lang <locale>          Output language: zh-CN|zh-TW|en-US|ru-RU\n"
            L"  -q, --quiet              Quiet output (final summary only)\n"
            L"  --json                   Output results as JSON\n"
            L"\n"
            L"scan options:\n"
            L"  -s, --source <dir>       Source folder path (local path or mtp://phone/storage)\n"
            L"  -e, --ext <list>         Extensions such as \".pdf,.docx\" or \"*.*\"\n"
            L"  --preset <type>          Preset: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Scan current folder only (exclude subfolders)\n"
            L"  --lang <locale>          Output language: zh-CN|zh-TW|en-US|ru-RU\n"
            L"  --json                   Output matched files list as JSON\n"
        );
        return;
    }
    if (lang == UiLang::Ru) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Использование:\n"
            L"  FileGather.exe                                      Запуск графического интерфейса (GUI)\n"
            L"  FileGather.exe [source_dir]                         Открыть GUI с указанной исходной папкой\n"
            L"  FileGather.exe gather -s <источник> -t <цель> -e <расш.> [параметры]\n"
            L"  FileGather.exe scan   -s <источник> [-e <расш.>] [параметры]\n"
            L"  FileGather.exe --version                            Показать версию и архитектуру\n"
            L"  FileGather.exe --help                               Показать эту справку\n"
            L"\n"
            L"Параметры gather:\n"
            L"  -s, --source <dir>       Путь к исходной папке (локальный или mtp://телефон/память)\n"
            L"  -t, --target <dir>       Путь к целевой папке (может совпадать с источником)\n"
            L"  -e, --ext <list>         Расширения, напр. \".jpg,.png\" или \"*.*\"\n"
            L"  --preset <type>          Набор: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Сканировать только текущую папку (без подпапок)\n"
            L"  --mode <move|copy>       Действие: move переместить (по умолч.) | copy копировать\n"
            L"  --conflict <policy>      Совпадения: rename (по умолч.) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Структура: flat (по умолч.) | by-ext по расширениям\n"
            L"  --cleanup-empty          Удалять пустые подпапки источника после перемещения\n"
            L"  --skip-same-size         Пропускать файлы с одинаковым именем и размером\n"
            L"  --lang <locale>          Язык вывода: zh-CN|zh-TW|en-US|ru-RU\n"
            L"  -q, --quiet              Краткий вывод (только итоговая статистика)\n"
            L"  --json                   Вывод результата в формате JSON\n"
            L"\n"
            L"Параметры scan:\n"
            L"  -s, --source <dir>       Путь к исходной папке (локальный или mtp://телефон/память)\n"
            L"  -e, --ext <list>         Расширения, напр. \".pdf,.docx\" или \"*.*\"\n"
            L"  --preset <type>          Набор: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Сканировать только текущую папку (без подпапок)\n"
            L"  --lang <locale>          Язык вывода: zh-CN|zh-TW|en-US|ru-RU\n"
            L"  --json                   Вывод списка найденных файлов в JSON\n"
        );
        return;
    }
    cli_out(
        L"文件归集器 (FileGather) " + ver + L" (GPLv3)\n"
        L"用法 / Usage:\n"
        L"  FileGather.exe                                      启动图形界面 (GUI)\n"
        L"  FileGather.exe [source_dir]                         打开 GUI 并指定来源目录\n"
        L"  FileGather.exe gather -s <源目录> -t <目标目录> -e <扩展名> [选项]\n"
        L"  FileGather.exe scan   -s <源目录> [-e <扩展名>] [选项]\n"
        L"  FileGather.exe --version                            显示版本与架构信息\n"
        L"  FileGather.exe --help                               显示本帮助信息\n"
        L"\n"
        L"gather 选项 / Options:\n"
        L"  -s, --source <dir>       来源文件夹路径（必填，支持本地路径或手机存储 mtp://手机名/存储名）\n"
        L"  -t, --target <dir>       目标文件夹路径（可与来源相同，支持本地路径或手机存储；必填）\n"
        L"  -e, --ext <list>         扩展名列表，如 \".jpg,.png\" 或 \"*.*\"\n"
        L"  --preset <type>          预设类型: image|video|audio|doc|archive|app|code|all\n"
        L"  --no-recursive           仅扫描当前文件夹（不含子文件夹）\n"
        L"  --mode <move|copy>       归集方式: move 移动（默认）| copy 复制\n"
        L"  --conflict <policy>      重名处理: rename（默认）| skip | overwrite-newer | overwrite\n"
        L"  --organize <mode>        存放结构: flat 平铺（默认）| by-ext 按扩展名分子目录\n"
        L"  --cleanup-empty          移动完成后清理来源子目录中的空文件夹\n"
        L"  --skip-same-size         跳过目标目录中已存在同名且同大小的文件\n"
        L"  --lang <locale>          输出语言: zh-CN|zh-TW|en-US|ru-RU\n"
        L"  -q, --quiet              简洁输出（仅输出最终统计）\n"
        L"  --json                   以 JSON 格式输出结果\n"
        L"\n"
        L"scan 选项 / Options:\n"
        L"  -s, --source <dir>       来源文件夹路径（必填，支持本地路径或手机存储 mtp://手机名/存储名）\n"
        L"  -e, --ext <list>         扩展名列表，如 \".pdf,.docx\" 或 \"*.*\"\n"
        L"  --preset <type>          预设类型: image|video|audio|doc|archive|app|code|all\n"
        L"  --no-recursive           仅扫描当前文件夹（不含子文件夹）\n"
        L"  --lang <locale>          输出语言: zh-CN|zh-TW|en-US|ru-RU\n"
        L"  --json                   以 JSON 格式输出匹配文件列表\n"
    );
}

int run_gather_cli(int argc, wchar_t** argv) {
    GatherOptions opt;
    opt.ui_lang = detect_cli_lang();
    std::wstring raw_ext;
    bool quiet = false;
    bool as_json = false;

    for (int i = 2; i < argc; ++i) {
        std::wstring a = argv[i];
        if ((a == L"-s" || a == L"--source") && i + 1 < argc) {
            opt.source_dir = argv[++i];
        } else if ((a == L"-t" || a == L"--target") && i + 1 < argc) {
            opt.target_dir = argv[++i];
        } else if ((a == L"-e" || a == L"--ext" || a == L"--extensions") && i + 1 < argc) {
            raw_ext = argv[++i];
        } else if (a == L"--preset" && i + 1 < argc) {
            raw_ext = get_preset_extensions(argv[++i]);
            if (raw_ext.empty()) {
                cli_err(L"[ERROR] Unknown preset.\n");
                return 2;
            }
        } else if (a == L"--no-recursive" || a == L"--no-subdirs") {
            opt.subfolder_mode = SubfolderMode::CurrentOnly;
        } else if (a == L"--recursive") {
            opt.subfolder_mode = SubfolderMode::Recursive;
        } else if (a == L"--mode" && i + 1 < argc) {
            if (!parse_action_str(argv[++i], opt.action)) {
                cli_err(L"[ERROR] Invalid --mode value (use move or copy).\n");
                return 2;
            }
        } else if (a == L"--conflict" && i + 1 < argc) {
            if (!parse_conflict_str(argv[++i], opt.duplicate_policy)) {
                cli_err(L"[ERROR] Invalid --conflict value.\n");
                return 2;
            }
        } else if (a == L"--organize" && i + 1 < argc) {
            if (!parse_organize_str(argv[++i], opt.organize_mode)) {
                cli_err(L"[ERROR] Invalid --organize value.\n");
                return 2;
            }
        } else if (a == L"--cleanup-empty") {
            opt.cleanup_empty_subdirs = true;
        } else if (a == L"--skip-same-size") {
            opt.skip_same_size = true;
        } else if (a == L"--lang" && i + 1 < argc) {
            parse_cli_lang(argv[++i], opt.ui_lang);
        } else if (a.rfind(L"--lang=", 0) == 0) {
            parse_cli_lang(a.substr(7), opt.ui_lang);
        } else if (a == L"-q" || a == L"--quiet") {
            quiet = true;
        } else if (a == L"--json") {
            as_json = true;
            quiet = true;
        }
    }

    if (opt.source_dir.empty() || opt.target_dir.empty()) {
        cli_err(L"[ERROR] Both -s/--source and -t/--target are required.\n");
        return 2;
    }
    if (raw_ext.empty()) {
        cli_err(L"[ERROR] Specify -e/--ext or --preset.\n");
        return 2;
    }

    ExtParseResult pr = parse_extensions(raw_ext);
    if (!pr.ok) {
        cli_err(L"[ERROR] Invalid extension filter: " + u8w(pr.error) + L"\n");
        return 2;
    }
    opt.extensions = pr.extensions;
    opt.match_all = pr.match_all;

    GatherResult res;
    ProgressCallback pcb = nullptr;
    if (!quiet) {
        pcb = [](const ProgressInfo& pi) {
            if (!pi.current_file.empty()) {
                cli_out(L"[" + std::to_wstring(pi.percent) + L"%] " + pi.stage + L" " + pi.current_file + L"\n");
            }
            return true;
        };
    }

    Status st = gather_files(opt, res, pcb);
    if (as_json) {
        std::string j = "{";
        j += "\"ok\":" + std::string(st.ok() ? "true" : "false") + ",";
        j += "\"error\":\"" + (st.ok() ? "" : json_escape(u8w(st.message))) + "\",";
        j += "\"scanned\":" + std::to_string(res.scanned_total) + ",";
        j += "\"matched\":" + std::to_string(res.matched_total) + ",";
        j += "\"moved\":" + std::to_string(res.moved_count) + ",";
        j += "\"copied\":" + std::to_string(res.copied_count) + ",";
        j += "\"skipped_same_dir\":" + std::to_string(res.skipped_same_dir) + ",";
        j += "\"skipped_duplicate\":" + std::to_string(res.skipped_duplicate) + ",";
        j += "\"cleaned_empty_dirs\":" + std::to_string(res.cleaned_empty_dirs) + ",";
        j += "\"failed\":" + std::to_string(res.failed_count) + ",";
        j += "\"bytes_processed\":" + std::to_string(res.total_bytes_processed);
        j += "}\n";
        cli_out(u8w(j));
        return st.ok() ? 0 : 1;
    }

    if (!st.ok()) {
        cli_err(L"[ERROR] " + u8w(st.message) + L"\n");
        return 1;
    }

    if (!quiet) {
        for (const auto& rec : res.records) {
            std::wstring line = L"  [" + rec.action_str + L"] " + rec.src_path;
            if (!rec.dst_path.empty() && rec.kind != FileOpKind::Skipped) {
                line += L" -> " + rec.dst_path;
            }
            if (!rec.detail.empty()) {
                line += L" (" + rec.detail + L")";
            }
            line += L"\n";
            cli_out(line);
        }
    }

    switch (opt.ui_lang) {
        case UiLang::ZhTW:
            cli_out(L"歸集完成: "
                    + std::wstring(opt.action == GatherAction::Move ? L"移動 " : L"複製 ")
                    + to_wstr(res.moved_count + res.copied_count) + L" 個檔案, 跳過 "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", 清理空目錄 "
                    + to_wstr(res.cleaned_empty_dirs) + L", 失敗 " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::En:
            cli_out(L"Done: "
                    + std::wstring(opt.action == GatherAction::Move ? L"Moved " : L"Copied ")
                    + to_wstr(res.moved_count + res.copied_count) + L" file(s), skipped "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", cleaned "
                    + to_wstr(res.cleaned_empty_dirs) + L" empty dir(s), failed " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::Ru:
            cli_out(L"Готово: "
                    + std::wstring(opt.action == GatherAction::Move ? L"перемещено " : L"скопировано ")
                    + to_wstr(res.moved_count + res.copied_count) + L" файл(ов), пропущено "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", очищено папок "
                    + to_wstr(res.cleaned_empty_dirs) + L", ошибок " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::ZhCN:
        default:
            cli_out(L"归集完成 / Done: "
                    + std::wstring(opt.action == GatherAction::Move ? L"移动 " : L"复制 ")
                    + to_wstr(res.moved_count + res.copied_count) + L" 个文件, 跳过 "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", 清理空目录 "
                    + to_wstr(res.cleaned_empty_dirs) + L", 失败 " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
    }
    return res.failed_count == 0 ? 0 : 1;
}

int run_scan_cli(int argc, wchar_t** argv) {
    GatherOptions opt;
    opt.ui_lang = detect_cli_lang();
    std::wstring raw_ext = L"*.*";
    bool as_json = false;

    for (int i = 2; i < argc; ++i) {
        std::wstring a = argv[i];
        if ((a == L"-s" || a == L"--source") && i + 1 < argc) {
            opt.source_dir = argv[++i];
        } else if ((a == L"-e" || a == L"--ext" || a == L"--extensions") && i + 1 < argc) {
            raw_ext = argv[++i];
        } else if (a == L"--preset" && i + 1 < argc) {
            raw_ext = get_preset_extensions(argv[++i]);
            if (raw_ext.empty()) {
                cli_err(L"[ERROR] Unknown preset.\n");
                return 2;
            }
        } else if (a == L"--no-recursive" || a == L"--no-subdirs") {
            opt.subfolder_mode = SubfolderMode::CurrentOnly;
        } else if (a == L"--lang" && i + 1 < argc) {
            parse_cli_lang(argv[++i], opt.ui_lang);
        } else if (a.rfind(L"--lang=", 0) == 0) {
            parse_cli_lang(a.substr(7), opt.ui_lang);
        } else if (a == L"--json") {
            as_json = true;
        }
    }

    if (opt.source_dir.empty()) {
        cli_err(L"[ERROR] Missing -s/--source.\n");
        return 2;
    }

    ExtParseResult pr = parse_extensions(raw_ext);
    if (!pr.ok) {
        cli_err(L"[ERROR] Invalid extension filter: " + u8w(pr.error) + L"\n");
        return 2;
    }
    opt.extensions = pr.extensions;
    opt.match_all = pr.match_all;

    ScanSummary sum;
    Status st = scan_matched_files(opt, sum);
    if (!st.ok()) {
        cli_err(L"[ERROR] " + u8w(st.message) + L"\n");
        return 1;
    }

    if (as_json) {
        std::string j = "{\"ok\":true,\"scanned\":" + std::to_string(sum.scanned_total)
                      + ",\"matched\":" + std::to_string(sum.matched_total)
                      + ",\"total_bytes\":" + std::to_string(sum.matched_bytes)
                      + ",\"files\":[";
        for (size_t i = 0; i < sum.files.size(); ++i) {
            if (i > 0) j += ",";
            j += "{\"path\":\"" + json_escape(sum.files[i].full_path)
               + "\",\"relative\":\"" + json_escape(sum.files[i].relative_path)
               + "\",\"size\":" + std::to_string(sum.files[i].file_size) + "}";
        }
        j += "]}\n";
        cli_out(u8w(j));
        return 0;
    }

    switch (opt.ui_lang) {
        case UiLang::ZhTW:
            cli_out(L"掃描完成: 掃描 " + to_wstr(sum.scanned_total)
                    + L" 個檔案，符合 " + to_wstr(sum.matched_total) + L" 個 ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::En:
            cli_out(L"Scan complete: scanned " + to_wstr(sum.scanned_total)
                    + L" file(s), matched " + to_wstr(sum.matched_total) + L" ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::Ru:
            cli_out(L"Сканирование завершено: проверено " + to_wstr(sum.scanned_total)
                    + L" файл(ов), найдено " + to_wstr(sum.matched_total) + L" ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::ZhCN:
        default:
            cli_out(L"扫描完成 / Scan complete: 扫描 " + to_wstr(sum.scanned_total)
                    + L" 个文件，匹配 " + to_wstr(sum.matched_total) + L" 个 ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
    }
    for (const auto& f : sum.files) {
        cli_out(L"  " + f.relative_path + L"  (" + format_size_human(f.file_size) + L")\n");
    }
    return 0;
}

} // namespace

int try_run_cli(int argc, wchar_t** argv) {
    if (argc < 2 || !argv || !argv[1]) return -1;
    std::wstring cmd = argv[1];

    if (cmd == L"gather") return run_gather_cli(argc, argv);
    if (cmd == L"scan")   return run_scan_cli(argc, argv);
    UiLang lang = parse_lang_arg_or_default(argc, argv);
    if (cmd == L"--version" || cmd == L"-v" || cmd == L"version") {
#ifdef _WIN64
        const wchar_t* arch = L"x64 (64-bit)";
#else
        const wchar_t* arch = L"x86 (32-bit)";
#endif
#ifdef FG_PORTABLE
        const wchar_t* ed = (lang == UiLang::Ru) ? L"Портативная" : (lang == UiLang::ZhTW ? L"可攜版" : (lang == UiLang::ZhCN ? L"免安装版" : L"Portable"));
#else
        const wchar_t* ed = (lang == UiLang::Ru) ? L"Установленная" : (lang == UiLang::ZhTW ? L"安裝版" : (lang == UiLang::ZhCN ? L"安装版" : L"Installed"));
#endif
        const wchar_t* name = (lang == UiLang::ZhTW) ? L"檔案歸集器 (FileGather)"
                            : (lang == UiLang::Ru)   ? L"FileGather"
                            : (lang == UiLang::En)   ? L"FileGather"
                                                     : L"文件归集器 (FileGather)";
        cli_out(std::wstring(name) + L" " + u8w(kVersionString)
                + L" | " + arch + L" | " + ed + L" | GPLv3\n");
        return 0;
    }
    if (cmd == L"--help" || cmd == L"-h" || cmd == L"/?" || cmd == L"help") {
        print_help(lang);
        return 0;
    }
    return -1;
}

} // namespace fg
