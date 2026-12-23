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

void print_help() {
    cli_out(
        L"文件归集器 (FileGather) " + u8w(kVersionString) + L" (GPLv3)\n"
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
        L"  -q, --quiet              简洁输出（仅输出最终统计）\n"
        L"  --json                   以 JSON 格式输出结果\n"
        L"\n"
        L"scan 选项 / Options:\n"
        L"  -s, --source <dir>       来源文件夹路径（必填，支持本地路径或手机存储 mtp://手机名/存储名）\n"
        L"  -e, --ext <list>         扩展名列表，如 \".pdf,.docx\" 或 \"*.*\"\n"
        L"  --preset <type>          预设类型: image|video|audio|doc|archive|app|code|all\n"
        L"  --no-recursive           仅扫描当前文件夹（不含子文件夹）\n"
        L"  --json                   以 JSON 格式输出匹配文件列表\n"
    );
}

int run_gather_cli(int argc, wchar_t** argv) {
    GatherOptions opt;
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
            if (!rec.dst_path.empty() && rec.action_str != L"已跳过") {
                line += L" -> " + rec.dst_path;
            }
            if (!rec.detail.empty()) {
                line += L" (" + rec.detail + L")";
            }
            line += L"\n";
            cli_out(line);
        }
    }

    cli_out(L"归集完成 / Done: "
            + std::wstring(opt.action == GatherAction::Move ? L"移动 " : L"复制 ")
            + to_wstr(res.moved_count + res.copied_count) + L" 个文件, 跳过 "
            + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", 清理空目录 "
            + to_wstr(res.cleaned_empty_dirs) + L", 失败 " + to_wstr(res.failed_count)
            + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
    return res.failed_count == 0 ? 0 : 1;
}

int run_scan_cli(int argc, wchar_t** argv) {
    GatherOptions opt;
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

    cli_out(L"扫描完成 / Scan complete: 扫描 " + to_wstr(sum.scanned_total)
            + L" 个文件，匹配 " + to_wstr(sum.matched_total) + L" 个 ("
            + format_size_human(sum.matched_bytes) + L")\n");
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
    if (cmd == L"--version" || cmd == L"-v" || cmd == L"version") {
#ifdef _WIN64
        const wchar_t* arch = L"x64 (64-bit)";
#else
        const wchar_t* arch = L"x86 (32-bit)";
#endif
#ifdef FG_PORTABLE
        const wchar_t* ed = L"Portable";
#else
        const wchar_t* ed = L"Installed";
#endif
        cli_out(std::wstring(L"文件归集器 (FileGather) ") + u8w(kVersionString)
                + L" | " + arch + L" | " + ed + L" | GPLv3\n");
        return 0;
    }
    if (cmd == L"--help" || cmd == L"-h" || cmd == L"/?" || cmd == L"help") {
        print_help();
        return 0;
    }
    return -1;
}

} // namespace fg
