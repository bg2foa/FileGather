#include "gather.hpp"
#include "portable_device.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>

namespace fg {

namespace fs = std::filesystem;

namespace {

const wchar_t* tr4(UiLang lang,
                   const wchar_t* zh_cn,
                   const wchar_t* zh_tw,
                   const wchar_t* en,
                   const wchar_t* ru) {
    switch (lang) {
        case UiLang::ZhTW: return zh_tw;
        case UiLang::En:   return en;
        case UiLang::Ru:   return ru;
        case UiLang::ZhCN:
        default:           return zh_cn;
    }
}

bool is_illegal_ext_char(wchar_t ch) {
    switch (ch) {
        case L'\\': case L'/': case L':': case L'*': case L'?':
        case L'"':  case L'<': case L'>': case L'|':
            return true;
        default:
            return ch < 0x20;
    }
}

std::wstring to_extended_path(const std::wstring& path) {
    if (path.size() < MAX_PATH) return path;
    if (path.rfind(L"\\\\?\\", 0) == 0) return path;
    if (path.rfind(L"\\\\", 0) == 0) {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    return L"\\\\?\\" + path;
}

DWORD get_attrs_safe(const std::wstring& path) {
    std::wstring ext = to_extended_path(path);
    return GetFileAttributesW(ext.c_str());
}

bool path_exists_safe(const std::wstring& path) {
    return get_attrs_safe(path) != INVALID_FILE_ATTRIBUTES;
}

bool is_directory_safe(const std::wstring& path) {
    DWORD a = get_attrs_safe(path);
    return (a != INVALID_FILE_ATTRIBUTES) && ((a & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

int compare_win_path(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()),
                                b.c_str(), static_cast<int>(b.size()), TRUE);
}

std::wstring canonical_loose(const std::wstring& raw) {
    if (raw.empty()) return {};
    std::wstring s = trim_ws(raw);
    // Remove surrounding quotes if pasted from Explorer "Copy as path"
    if (s.size() >= 2 && ((s.front() == L'"' && s.back() == L'"') ||
                          (s.front() == L'\'' && s.back() == L'\''))) {
        s = s.substr(1, s.size() - 2);
    }
    for (auto& ch : s) {
        if (ch == L'/') ch = L'\\';
    }
    std::error_code ec;
    fs::path p(s);
    fs::path abs_p = fs::absolute(p, ec);
    if (ec || abs_p.empty()) abs_p = p;
    fs::path norm = abs_p.lexically_normal();
    std::wstring res = norm.wstring();
    return strip_trailing_sep(res);
}

int64_t filetime_to_i64(const FILETIME& ft) {
    ULARGE_INTEGER u{};
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return static_cast<int64_t>(u.QuadPart);
}

bool is_protected_system_dir_name(const std::wstring& name) {
    return _wcsicmp(name.c_str(), L"$RECYCLE.BIN") == 0 ||
           _wcsicmp(name.c_str(), L"System Volume Information") == 0;
}

struct CopyCancelCtx {
    const std::atomic<bool>* cancel_flag;
};

DWORD CALLBACK copy_progress_total_cb(LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER,
                                      LARGE_INTEGER, DWORD, DWORD,
                                      HANDLE, HANDLE, LPVOID data) {
    auto* ctx = static_cast<CopyCancelCtx*>(data);
    if (ctx && ctx->cancel_flag && ctx->cancel_flag->load()) {
        return PROGRESS_CANCEL;
    }
    return PROGRESS_CONTINUE;
}

bool copy_file_cancellable(const std::wstring& src, const std::wstring& dst,
                           const std::atomic<bool>* cancel_flag, bool& was_cancelled) {
    was_cancelled = false;
    std::wstring src_ext = to_extended_path(src);
    std::wstring dst_ext = to_extended_path(dst);
    CopyCancelCtx ctx{cancel_flag};
    BOOL ok = CopyFileExW(src_ext.c_str(), dst_ext.c_str(),
                          &copy_progress_total_cb, &ctx, nullptr, 0);
    if (ok) return true;
    DWORD err = GetLastError();
    if (err == ERROR_REQUEST_ABORTED || (cancel_flag && cancel_flag->load())) {
        was_cancelled = true;
        DeleteFileW(dst_ext.c_str());
        return false;
    }
    return false;
}

std::wstring make_unique_target_path(const std::wstring& desired_dir,
                                     const std::wstring& filename,
                                     const std::set<std::wstring>& reserved_lower) {
    fs::path p(filename);
    std::wstring stem = p.stem().wstring();
    std::wstring ext = p.extension().wstring();
    if (stem.empty()) {
        stem = filename;
        ext.clear();
    }

    auto is_taken = [&](const std::wstring& candidate) -> bool {
        if (reserved_lower.count(to_lower_ascii(candidate)) > 0) return true;
        return path_exists_safe(candidate);
    };

    std::wstring first_try = (fs::path(desired_dir) / filename).wstring();
    if (!is_taken(first_try)) {
        return first_try;
    }

    for (uint32_t idx = 1; idx <= 100000; ++idx) {
        std::wstring cand_name = stem + L" (" + std::to_wstring(idx) + L")" + ext;
        std::wstring cand_path = (fs::path(desired_dir) / cand_name).wstring();
        if (!is_taken(cand_path)) {
            return cand_path;
        }
    }
    return {};
}

bool cleanup_empty_subdirs_recursive(const std::wstring& dir,
                                     const std::wstring& root_source,
                                     const std::wstring& protected_target,
                                     const std::atomic<bool>* cancel_flag,
                                     size_t& removed_count) {
    if (is_portable_path(dir)) {
        return portable_delete_empty_subdirs(root_source, protected_target, cancel_flag, removed_count);
    }
    if (cancel_flag && cancel_flag->load()) return false;
    std::error_code ec;
    std::vector<fs::path> subdirs;
    std::wstring ext_dir = to_extended_path(dir);

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((ext_dir + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return false;

    bool has_any_file = false;
    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        std::wstring full = (fs::path(dir) / name).wstring();
        if (!protected_target.empty() &&
            (is_same_path(full, protected_target) || is_subpath(protected_target, full))) {
            // Never remove target_dir or any ancestor of target_dir
            has_any_file = true;
            continue;
        }
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                has_any_file = true;
                continue;
            }
            subdirs.push_back(fs::path(full));
        } else {
            has_any_file = true;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    bool all_subdirs_empty = true;
    for (const auto& sd : subdirs) {
        std::wstring sdw = sd.wstring();
        bool child_empty = cleanup_empty_subdirs_recursive(sdw, root_source, protected_target,
                                                           cancel_flag, removed_count);
        if (!child_empty) {
            all_subdirs_empty = false;
        }
    }

    if (is_same_path(dir, root_source)) {
        return false;
    }
    if (!has_any_file && all_subdirs_empty) {
        std::wstring ext_d = to_extended_path(dir);
        if (RemoveDirectoryW(ext_d.c_str())) {
            removed_count++;
            return true;
        }
        return false;
    }
    return false;
}

} // namespace

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string wide_to_utf8(const std::wstring& s) {
    if (s.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                  nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                        out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring format_size_human(uint64_t bytes) {
    wchar_t buf[64]{};
    if (bytes < 1024ull) {
        swprintf(buf, 64, L"%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ull * 1024ull) {
        swprintf(buf, 64, L"%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else if (bytes < 1024ull * 1024ull * 1024ull) {
        swprintf(buf, 64, L"%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        swprintf(buf, 64, L"%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

std::wstring format_filetime_local(int64_t filetime_ticks) {
    if (filetime_ticks <= 0) return L"-";
    FILETIME utc{};
    utc.dwLowDateTime = static_cast<DWORD>(filetime_ticks & 0xFFFFFFFFull);
    utc.dwHighDateTime = static_cast<DWORD>((filetime_ticks >> 32) & 0xFFFFFFFFull);
    FILETIME loc{};
    SYSTEMTIME st{};
    if (!FileTimeToLocalFileTime(&utc, &loc) || !FileTimeToSystemTime(&loc, &st)) {
        return L"-";
    }
    wchar_t buf[64]{};
    swprintf(buf, 64, L"%04u-%02u-%02u %02u:%02u",
             static_cast<unsigned>(st.wYear),
             static_cast<unsigned>(st.wMonth),
             static_cast<unsigned>(st.wDay),
             static_cast<unsigned>(st.wHour),
             static_cast<unsigned>(st.wMinute));
    return buf;
}

std::wstring trim_ws(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

std::wstring to_lower_ascii(std::wstring s) {
    for (auto& ch : s) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return s;
}

std::wstring strip_trailing_sep(std::wstring path) {
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) {
        path.pop_back();
    }
    if (path.size() == 3 && path[1] == L':' && path[2] == L'\\') {
        return path;
    }
    if (path.size() > 2 && path[0] == L'\\' && path[1] == L'\\') {
        while (path.size() > 2 && (path.back() == L'\\' || path.back() == L'/')) {
            path.pop_back();
        }
    }
    return path;
}

std::wstring normalize_dir_path(const std::wstring& raw) {
    if (is_portable_path(raw)) return normalize_portable_path(raw);
    return canonical_loose(raw);
}

bool is_same_path(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return false;
    if (is_portable_path(a) || is_portable_path(b)) {
        if (is_portable_path(a) && is_portable_path(b)) {
            return _wcsicmp(normalize_portable_path(a).c_str(), normalize_portable_path(b).c_str()) == 0;
        }
        return false;
    }
    std::wstring na = canonical_loose(a);
    std::wstring nb = canonical_loose(b);
    return compare_win_path(na, nb) == CSTR_EQUAL;
}

bool is_subpath(const std::wstring& candidate_child, const std::wstring& parent) {
    if (candidate_child.empty() || parent.empty()) return false;
    if (is_portable_path(candidate_child) || is_portable_path(parent)) {
        return is_same_or_sub_portable_path(candidate_child, parent) &&
               !is_same_or_sub_portable_path(parent, candidate_child);
    }
    std::wstring child = canonical_loose(candidate_child);
    std::wstring par = canonical_loose(parent);
    if (child.size() <= par.size()) return false;

    if (compare_win_path(child.substr(0, par.size()), par) != CSTR_EQUAL) {
        return false;
    }
    // If parent is a drive root like "C:\", next char doesn't need another backslash
    if (par.back() == L'\\') {
        return true;
    }
    return child[par.size()] == L'\\';
}

bool is_same_volume(const std::wstring& a, const std::wstring& b) {
    if (is_portable_path(a) || is_portable_path(b)) return false;
    std::wstring na = canonical_loose(a);
    std::wstring nb = canonical_loose(b);
    if (na.size() >= 2 && nb.size() >= 2 && na[1] == L':' && nb[1] == L':') {
        return towlower(na[0]) == towlower(nb[0]);
    }
    if (na.rfind(L"\\\\", 0) == 0 && nb.rfind(L"\\\\", 0) == 0) {
        size_t ea = na.find(L'\\', 2);
        if (ea == std::wstring::npos) ea = na.size();
        ea = na.find(L'\\', ea + 1);
        if (ea == std::wstring::npos) ea = na.size();

        size_t eb = nb.find(L'\\', 2);
        if (eb == std::wstring::npos) eb = nb.size();
        eb = nb.find(L'\\', eb + 1);
        if (eb == std::wstring::npos) eb = nb.size();

        return compare_win_path(na.substr(0, ea), nb.substr(0, eb)) == CSTR_EQUAL;
    }
    return false;
}

std::wstring get_file_extension_clean(const std::wstring& filename) {
    size_t slash = filename.find_last_of(L"\\/");
    std::wstring base = (slash == std::wstring::npos) ? filename : filename.substr(slash + 1);
    size_t dot = base.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 >= base.size() || dot == 0) {
        return {};
    }
    return to_lower_ascii(base.substr(dot + 1));
}

std::wstring get_preset_extensions(const std::wstring& preset_key) {
    std::wstring k = to_lower_ascii(trim_ws(preset_key));
    if (k == L"image" || k == L"img" || k == L"pic" || k == L"图片" || k == L"图片图像") {
        return L".jpg, .jpeg, .png, .gif, .bmp, .webp, .svg, .ico, .tif, .tiff, .heic";
    }
    if (k == L"video" || k == L"vid" || k == L"视频" || k == L"视频文件") {
        return L".mp4, .mkv, .avi, .mov, .wmv, .flv, .webm, .m4v, .ts, .rmvb";
    }
    if (k == L"audio" || k == L"music" || k == L"音频" || k == L"音频文件") {
        return L".mp3, .wav, .flac, .aac, .ogg, .wma, .m4a, .opus";
    }
    if (k == L"doc" || k == L"document" || k == L"文档" || k == L"文档办公") {
        return L".pdf, .doc, .docx, .xls, .xlsx, .ppt, .pptx, .txt, .md, .csv, .rtf";
    }
    if (k == L"archive" || k == L"zip" || k == L"压缩包" || k == L"压缩文件") {
        return L".zip, .rar, .7z, .tar, .gz, .bz2, .xz, .cab, .iso";
    }
    if (k == L"app" || k == L"installer" || k == L"程序" || k == L"程序安装包") {
        return L".exe, .msi, .msix, .appx";
    }
    if (k == L"code" || k == L"代码" || k == L"代码与配置") {
        return L".c, .cpp, .h, .hpp, .py, .java, .js, .ts, .html, .css, .json, .xml, .yaml, .yml, .ini";
    }
    if (k == L"all" || k == L"*" || k == L"*.*" || k == L"所有文件") {
        return L"*.*";
    }
    return {};
}

ExtParseResult parse_extensions(const std::wstring& raw) {
    ExtParseResult res;
    std::wstring trimmed = trim_ws(raw);
    if (trimmed.empty()) {
        res.ok = false;
        res.error = "Extension filter cannot be empty";
        return res;
    }

    // Check match-all directly
    if (trimmed == L"*" || trimmed == L"*.*" || trimmed == L"全部" || trimmed == L"所有文件") {
        res.match_all = true;
        return res;
    }

    std::wstring normalized = trimmed;
    for (auto& ch : normalized) {
        if (ch == L'，' || ch == L'；') ch = L',';
        if (ch == L';') ch = L',';
        if (ch == L'\t' || ch == L'\r' || ch == L'\n') ch = L' ';
    }

    size_t pos = 0;
    while (pos < normalized.size()) {
        while (pos < normalized.size() && (normalized[pos] == L',' || normalized[pos] == L' ')) ++pos;
        if (pos >= normalized.size()) break;
        size_t end = normalized.find_first_of(L", ", pos);
        if (end == std::wstring::npos) end = normalized.size();

        std::wstring tok = trim_ws(normalized.substr(pos, end - pos));
        pos = end + 1;
        if (tok.empty()) continue;

        if (tok == L"*" || tok == L"*.*") {
            res.match_all = true;
            res.extensions.clear();
            return res;
        }

        // Strip leading "*." or "."
        while (!tok.empty() && (tok.front() == L'*' || tok.front() == L'.')) {
            tok.erase(tok.begin());
        }
        tok = trim_ws(tok);
        if (tok.empty()) continue;

        for (wchar_t ch : tok) {
            if (is_illegal_ext_char(ch)) {
                res.ok = false;
                res.error = "Invalid character in extension filter";
                return res;
            }
        }
        tok = to_lower_ascii(tok);
        if (std::find(res.extensions.begin(), res.extensions.end(), tok) == res.extensions.end()) {
            res.extensions.push_back(tok);
        }
    }

    if (!res.match_all && res.extensions.empty()) {
        res.ok = false;
        res.error = "No valid extension specified";
        return res;
    }
    return res;
}

bool matches_extension(const std::wstring& filename, const std::vector<std::wstring>& exts, bool match_all) {
    if (match_all) return true;
    if (exts.empty()) return false;

    size_t slash = filename.find_last_of(L"\\/");
    std::wstring base = (slash == std::wstring::npos) ? filename : filename.substr(slash + 1);
    std::wstring lower_base = to_lower_ascii(base);
    std::wstring single_ext = get_file_extension_clean(base);

    for (const auto& ext : exts) {
        if (ext == single_ext) return true;
        // Compound extension support (e.g. tar.gz)
        if (ext.find(L'.') != std::wstring::npos) {
            std::wstring suffix = L"." + ext;
            if (lower_base.size() > suffix.size() &&
                lower_base.compare(lower_base.size() - suffix.size(), suffix.size(), suffix) == 0) {
                return true;
            }
        }
    }
    return false;
}

namespace {

std::wstring join_any_path(const std::wstring& base, const std::wstring& child) {
    if (is_portable_path(base)) {
        return join_portable_path(base, child);
    }
    return (fs::path(base) / child).wstring();
}

std::wstring make_unique_target_any(const std::wstring& dest_dir,
                                    const std::wstring& filename,
                                    const std::set<std::wstring>& existing_lower_names) {
    size_t dot = filename.find_last_of(L'.');
    std::wstring stem = (dot == std::wstring::npos || dot == 0) ? filename : filename.substr(0, dot);
    std::wstring ext  = (dot == std::wstring::npos || dot == 0) ? L"" : filename.substr(dot);

    for (int n = 1; n < 10000; ++n) {
        std::wstring cand_name = stem + L" (" + std::to_wstring(n) + L")" + ext;
        std::wstring cand_path = join_any_path(dest_dir, cand_name);
        std::wstring low_name = to_lower_ascii(cand_name);
        if (existing_lower_names.count(low_name) == 0 && !path_exists_safe(cand_path)) {
            return cand_path;
        }
    }
    return {};
}

Status scan_portable_source(const GatherOptions& opt,
                            const std::wstring& src,
                            const std::wstring& dst,
                            ScanSummary& out_summary,
                            const ProgressCallback& on_progress,
                            const std::atomic<bool>* cancel_flag,
                            const MatchedCallback& on_matched) {
    if (!portable_directory_exists(src)) {
        return Status::Error(StatusCode::SourceNotFound, "Phone source directory does not exist or phone disconnected");
    }
    const UiLang lang = opt.ui_lang;
    const bool has_target = !dst.empty();
    const bool target_inside_source = has_target && is_portable_path(dst) && is_subpath(dst, src);
    const bool same_src_dst = has_target && is_same_path(src, dst);

    auto should_cancel = [&]() -> bool {
        return cancel_flag && cancel_flag->load();
    };

    if (opt.subfolder_mode == SubfolderMode::CurrentOnly) {
        std::vector<DirEntryInfo> entries;
        Status st = portable_list_entries(src, entries, opt.ui_lang);
        if (!st) return st;

        for (const auto& e : entries) {
            if (should_cancel()) {
                out_summary.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            if (e.is_dir) continue;
            out_summary.scanned_total++;
            if (!matches_extension(e.name, opt.extensions, opt.match_all)) continue;

            MatchedFile mf;
            mf.full_path = e.full_path;
            mf.file_name = e.name;
            mf.relative_path = e.name;
            mf.extension = e.ext_clean;
            mf.file_size = e.file_size;
            mf.modified_time = e.modified_time;

            if (same_src_dst) {
                bool already_placed = true;
                if (opt.organize_mode == OrganizeMode::ByExtension) {
                    std::wstring desired_sub = join_any_path(dst, mf.extension.empty() ? L"_no_ext" : mf.extension);
                    already_placed = is_same_path(src, desired_sub);
                }
                if (already_placed) out_summary.skipped_already_in_target++;
            }

            out_summary.matched_total++;
            out_summary.matched_bytes += mf.file_size;
            out_summary.files.push_back(mf);
            if (on_matched) on_matched(mf);
        }
        return Status::OK();
    }

    // Recursive scan on phone storage
    std::vector<std::pair<std::wstring, std::wstring>> stack;
    stack.push_back({src, L""});
    size_t visited_dirs = 0;

    while (!stack.empty()) {
        if (should_cancel()) {
            out_summary.cancelled = true;
            return Status::Error(StatusCode::Cancelled, "Operation cancelled");
        }
        auto [cur_dir, cur_rel] = std::move(stack.back());
        stack.pop_back();
        visited_dirs++;

        if (on_progress && (visited_dirs % 4 == 1)) {
            ProgressInfo pi;
            pi.stage = tr4(lang,
                           L"正在扫描手机存储...",
                           L"正在掃描手機儲存空間...",
                           L"Scanning phone storage...",
                           L"Сканирование памяти телефона...");
            pi.current_file = cur_dir;
            pi.processed = out_summary.matched_total;
            pi.total = 0;
            pi.percent = 0;
            if (!on_progress(pi)) {
                out_summary.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
        }

        std::vector<DirEntryInfo> entries;
        Status st = portable_list_entries(cur_dir, entries, opt.ui_lang);
        if (!st) {
            if (visited_dirs == 1) return st;
            continue;
        }

        std::vector<std::pair<std::wstring, std::wstring>> child_dirs;
        for (const auto& e : entries) {
            if (should_cancel()) {
                out_summary.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            if (e.is_dir) {
                std::wstring sub_full = e.full_path;
                if (target_inside_source &&
                    (is_same_path(sub_full, dst) || is_subpath(sub_full, dst))) {
                    continue;
                }
                std::wstring sub_rel = cur_rel.empty() ? e.name : (cur_rel + L"/" + e.name);
                child_dirs.push_back({sub_full, sub_rel});
                continue;
            }

            out_summary.scanned_total++;
            if (!matches_extension(e.name, opt.extensions, opt.match_all)) continue;

            MatchedFile mf;
            mf.full_path = e.full_path;
            mf.file_name = e.name;
            mf.relative_path = cur_rel.empty() ? e.name : (cur_rel + L"/" + e.name);
            mf.extension = e.ext_clean;
            mf.file_size = e.file_size;
            mf.modified_time = e.modified_time;

            if (has_target && is_portable_path(dst)) {
                std::wstring src_parent = parent_portable_path(mf.full_path);
                std::wstring desired_dir = dst;
                if (opt.organize_mode == OrganizeMode::ByExtension) {
                    desired_dir = join_any_path(dst, mf.extension.empty() ? L"_no_ext" : mf.extension);
                }
                if (is_same_path(src_parent, desired_dir)) {
                    out_summary.skipped_already_in_target++;
                }
            }

            out_summary.matched_total++;
            out_summary.matched_bytes += mf.file_size;
            out_summary.files.push_back(mf);
            if (on_matched) on_matched(mf);
        }

        for (auto it = child_dirs.rbegin(); it != child_dirs.rend(); ++it) {
            stack.push_back(std::move(*it));
        }
    }
    return Status::OK();
}

Status gather_portable_files(const GatherOptions& opt,
                             const std::wstring& src,
                             const std::wstring& dst,
                             GatherResult& out_result,
                             const ProgressCallback& on_progress,
                             const std::atomic<bool>* cancel_flag) {
    const UiLang lang = opt.ui_lang;
    ScanSummary scan;
    Status st = scan_matched_files(opt, scan, on_progress, cancel_flag);
    out_result.scanned_total = scan.scanned_total;
    out_result.matched_total = scan.matched_total;
    out_result.skipped_same_dir = 0;
    out_result.cancelled = scan.cancelled;
    if (!st) return st;

    if (scan.files.empty()) {
        return Status::Error(StatusCode::NoFilesMatched, "No matching files found in source directory");
    }

    if (!create_directory_recursive(dst)) {
        return Status::Error(StatusCode::TargetCreateFailed,
                             is_portable_path(dst)
                                 ? "Failed to create target folder on phone storage"
                                 : "Failed to create target directory");
    }

    // Cache target directory listing: lower(dest_dir) -> map(lower(filename) -> DirEntryInfo)
    std::map<std::wstring, std::map<std::wstring, DirEntryInfo>> dest_dir_cache;
    auto ensure_dest_cache = [&](const std::wstring& ddir) -> std::map<std::wstring, DirEntryInfo>& {
        std::wstring key = to_lower_ascii(ddir);
        auto it = dest_dir_cache.find(key);
        if (it != dest_dir_cache.end()) return it->second;

        std::map<std::wstring, DirEntryInfo> mp;
        if (is_portable_path(ddir)) {
            std::vector<DirEntryInfo> entries;
            if (portable_list_entries(ddir, entries, opt.ui_lang).ok()) {
                for (auto& e : entries) {
                    if (!e.is_dir) mp[to_lower_ascii(e.name)] = std::move(e);
                }
            }
        } else {
            std::wstring ext_dir = to_extended_path(ddir);
            WIN32_FIND_DATAW fd{};
            HANDLE hFind = FindFirstFileW((ext_dir + L"\\*").c_str(), &fd);
            if (hFind != INVALID_HANDLE_VALUE) {
                do {
                    std::wstring name = fd.cFileName;
                    if (name == L"." || name == L"..") continue;
                    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
                    DirEntryInfo info;
                    info.name = name;
                    info.full_path = (fs::path(ddir) / name).wstring();
                    info.is_dir = false;
                    ULARGE_INTEGER sz{};
                    sz.LowPart = fd.nFileSizeLow;
                    sz.HighPart = fd.nFileSizeHigh;
                    info.file_size = sz.QuadPart;
                    info.modified_time = filetime_to_i64(fd.ftLastWriteTime);
                    mp[to_lower_ascii(name)] = std::move(info);
                } while (FindNextFileW(hFind, &fd));
                FindClose(hFind);
            }
        }
        auto [ins, _] = dest_dir_cache.emplace(key, std::move(mp));
        return ins->second;
    };

    const size_t total = scan.files.size();
    for (size_t i = 0; i < total; ++i) {
        if (cancel_flag && cancel_flag->load()) {
            out_result.cancelled = true;
            return Status::Error(StatusCode::Cancelled, "Operation cancelled");
        }

        const auto& f = scan.files[i];
        int pct = static_cast<int>((i * 100) / (total > 0 ? total : 1));

        if (on_progress) {
            ProgressInfo pi;
            pi.stage = (opt.action == GatherAction::Move)
                ? tr4(lang, L"正在归集（移动）...", L"正在歸集（移動）...", L"Gathering (moving)...", L"Сбор (перемещение)...")
                : tr4(lang, L"正在归集（复制）...", L"正在歸集（複製）...", L"Gathering (copying)...", L"Сбор (копирование)...");
            pi.current_file = f.file_name;
            pi.processed = i;
            pi.total = total;
            pi.percent = pct;
            if (!on_progress(pi)) {
                out_result.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
        }

        std::wstring dest_dir = dst;
        if (opt.organize_mode == OrganizeMode::ByExtension) {
            std::wstring sub = f.extension.empty() ? L"_no_ext" : f.extension;
            std::wstring safe_sub;
            for (wchar_t ch : sub) {
                if (!is_illegal_ext_char(ch)) safe_sub.push_back(ch);
            }
            if (safe_sub.empty()) safe_sub = L"_no_ext";
            dest_dir = join_any_path(dst, safe_sub);
            if (!create_directory_recursive(dest_dir)) {
                out_result.failed_count++;
                out_result.errors.push_back(tr4(lang,
                    L"无法创建子目录: ", L"無法建立子目錄: ", L"Failed to create subfolder: ", L"Не удалось создать подпапку: ") + dest_dir);
                out_result.records.push_back({f.full_path, dest_dir,
                    tr4(lang, L"失败", L"失敗", L"Failed", L"Ошибка"),
                    tr4(lang, L"无法创建目标子目录", L"無法建立目標子目錄", L"Cannot create target subfolder", L"Не удалось создать целевую подпапку"),
                    FileOpKind::Failed});
                continue;
            }
        }

        std::wstring dest_path = join_any_path(dest_dir, f.file_name);
        if (is_same_path(f.full_path, dest_path)) {
            out_result.skipped_same_dir++;
            out_result.records.push_back({f.full_path, dest_path,
                tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                tr4(lang, L"文件已在目标目录", L"檔案已在目標目錄", L"File already in target folder", L"Файл уже в целевой папке"),
                FileOpKind::Skipped});
            continue;
        }

        auto& dir_map = ensure_dest_cache(dest_dir);
        std::wstring orig_low = to_lower_ascii(f.file_name);
        auto exist_it = dir_map.find(orig_low);
        bool dest_exists = (exist_it != dir_map.end());
        std::wstring existing_dest_path = dest_exists ? exist_it->second.full_path : dest_path;
        uint64_t existing_size = dest_exists ? exist_it->second.file_size : 0;
        int64_t existing_mtime = dest_exists ? exist_it->second.modified_time : 0;
        std::wstring existing_obj_name = dest_exists ? exist_it->second.name : f.file_name;
        bool do_overwrite = false;

        if (dest_exists) {
            if (opt.skip_same_size && existing_size == f.file_size) {
                out_result.skipped_duplicate++;
                out_result.records.push_back({f.full_path, existing_dest_path,
                    tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                    tr4(lang, L"目标已存在同名同大小文件", L"目標已存在同名同大小檔案", L"Same name and size exists in target", L"Файл с таким именем и размером уже существует"),
                    FileOpKind::Skipped});
                continue;
            }
            switch (opt.duplicate_policy) {
                case DuplicatePolicy::Skip:
                    out_result.skipped_duplicate++;
                    out_result.records.push_back({f.full_path, existing_dest_path,
                                                  tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                                                  tr4(lang, L"目标文件已存在", L"目標檔案已存在", L"Target file already exists", L"Целевой файл уже существует"),
                                                  FileOpKind::Skipped});
                    continue;
                case DuplicatePolicy::OverwriteNewer:
                    if (f.modified_time <= existing_mtime) {
                        out_result.skipped_duplicate++;
                        out_result.records.push_back({f.full_path, existing_dest_path,
                                                      tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                                                      tr4(lang, L"目标文件不早于来源文件", L"目標檔案不早於來源檔案", L"Target file is not older than source", L"Целевой файл не старше исходного"),
                                                      FileOpKind::Skipped});
                        continue;
                    }
                    do_overwrite = true;
                    dest_path = existing_dest_path;
                    break;
                case DuplicatePolicy::Overwrite:
                    do_overwrite = true;
                    dest_path = existing_dest_path;
                    break;
                case DuplicatePolicy::AutoRename:
                default: {
                    std::set<std::wstring> name_set;
                    for (const auto& kv : dir_map) name_set.insert(kv.first);
                    dest_path = make_unique_target_any(dest_dir, f.file_name, name_set);
                    if (dest_path.empty()) {
                        out_result.failed_count++;
                        out_result.errors.push_back(tr4(lang,
                            L"无法为同名文件生成编号名称: ", L"無法為同名檔案產生編號名稱: ", L"Cannot generate unique name for: ", L"Не удалось создать уникальное имя для: ") + f.file_name);
                        out_result.records.push_back({f.full_path, dest_path,
                                                      tr4(lang, L"失败", L"失敗", L"Failed", L"Ошибка"),
                                                      tr4(lang, L"自动编号超出上限", L"自動編號超出上限", L"Auto-rename limit exceeded", L"Превышен лимит автонумерации"),
                                                      FileOpKind::Failed});
                        continue;
                    }
                    break;
                }
            }
        }

        // Perform overwrite deletion if needed (for portable targets, MTP requires removing existing object first)
        if (do_overwrite) {
            if (is_portable_path(dest_path)) {
                portable_delete_object(dest_path);
                dir_map.erase(to_lower_ascii(existing_obj_name));
            } else if (path_exists_safe(dest_path)) {
                std::wstring dst_ext = to_extended_path(dest_path);
                SetFileAttributesW(dst_ext.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(dst_ext.c_str());
            }
        }

        bool ok = false;
        bool was_cancelled = false;
        uint64_t bytes_written = 0;
        std::wstring err_msg;

        if (is_portable_path(f.full_path) && !is_portable_path(dest_path)) {
            // Phone -> Local
            ok = portable_copy_file_to_local(f.full_path, dest_path, cancel_flag, was_cancelled, bytes_written, &err_msg);
            if (!ok && was_cancelled) {
                out_result.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            if (ok && opt.action == GatherAction::Move) {
                std::wstring del_err;
                if (!portable_delete_object(f.full_path, &del_err)) {
                    ok = false;
                    err_msg = del_err;
                }
            }
        } else if (!is_portable_path(f.full_path) && is_portable_path(dest_path)) {
            // Local -> Phone
            ok = portable_copy_local_to_file(f.full_path, dest_path, f.modified_time,
                                             cancel_flag, was_cancelled, bytes_written, &err_msg);
            if (!ok && was_cancelled) {
                out_result.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            if (ok && opt.action == GatherAction::Move) {
                std::wstring src_ext = to_extended_path(f.full_path);
                SetFileAttributesW(src_ext.c_str(), FILE_ATTRIBUTE_NORMAL);
                if (!DeleteFileW(src_ext.c_str())) {
                    ok = false;
                    err_msg = tr4(lang,
                        L"已写入手机但删除本地原文件失败",
                        L"已寫入手機但刪除本機原檔失敗",
                        L"Copied to phone but failed to remove local source file",
                        L"Скопировано на телефон, но не удалось удалить исходный файл");
                }
            }
        } else if (is_portable_path(f.full_path) && is_portable_path(dest_path)) {
            // Phone -> Phone (same phone or cross-phone)
            ok = portable_copy_portable_to_portable(f.full_path, dest_path, cancel_flag, was_cancelled, bytes_written, &err_msg);
            if (!ok && was_cancelled) {
                out_result.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            if (ok && opt.action == GatherAction::Move) {
                std::wstring del_err;
                if (!portable_delete_object(f.full_path, &del_err)) {
                    ok = false;
                    err_msg = del_err;
                }
            }
        } else {
            // Fallback local -> local
            ok = copy_file_cancellable(f.full_path, dest_path, cancel_flag, was_cancelled);
            if (was_cancelled) {
                out_result.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            bytes_written = ok ? f.file_size : 0;
            if (ok && opt.action == GatherAction::Move) {
                std::wstring src_ext = to_extended_path(f.full_path);
                SetFileAttributesW(src_ext.c_str(), FILE_ATTRIBUTE_NORMAL);
                if (!DeleteFileW(src_ext.c_str())) ok = false;
            }
        }

        if (ok) {
            if (opt.action == GatherAction::Move) out_result.moved_count++;
            else out_result.copied_count++;
            out_result.total_bytes_processed += (bytes_written > 0 ? bytes_written : f.file_size);
            std::wstring actual_name = fs::path(dest_path).filename().wstring();
            dir_map[to_lower_ascii(actual_name)] = DirEntryInfo{actual_name, dest_path, L"", L"", L"",
                                                                get_file_extension_clean(actual_name),
                                                                f.file_size, f.modified_time, false};
            out_result.records.push_back({f.full_path, dest_path,
                                          opt.action == GatherAction::Move
                                              ? tr4(lang, L"已移动", L"已移動", L"Moved", L"Перемещено")
                                              : tr4(lang, L"已复制", L"已複製", L"Copied", L"Скопировано"),
                                          L"",
                                          opt.action == GatherAction::Move ? FileOpKind::Moved : FileOpKind::Copied});
        } else {
            out_result.failed_count++;
            if (err_msg.empty()) {
                err_msg = std::wstring(opt.action == GatherAction::Move
                    ? tr4(lang, L"移动失败: ", L"移動失敗: ", L"Move failed: ", L"Ошибка перемещения: ")
                    : tr4(lang, L"复制失败: ", L"複製失敗: ", L"Copy failed: ", L"Ошибка копирования: ")) + f.file_name;
            }
            out_result.errors.push_back(err_msg);
            out_result.records.push_back({f.full_path, dest_path,
                                          tr4(lang, L"失败", L"失敗", L"Failed", L"Ошибка"),
                                          err_msg,
                                          FileOpKind::Failed});
        }
    }

    if (opt.action == GatherAction::Move &&
        opt.subfolder_mode == SubfolderMode::Recursive &&
        opt.cleanup_empty_subdirs &&
        !(cancel_flag && cancel_flag->load())) {
        size_t removed = 0;
        cleanup_empty_subdirs_recursive(src, src, dst, cancel_flag, removed);
        out_result.cleaned_empty_dirs = removed;
    }

    if (on_progress) {
        ProgressInfo pi;
        pi.stage = tr4(lang, L"归集完成", L"歸集完成", L"Gather complete", L"Сбор завершён");
        pi.current_file.clear();
        pi.processed = total;
        pi.total = total;
        pi.percent = 100;
        on_progress(pi);
    }
    return Status::OK();
}

} // namespace

Status scan_matched_files(const GatherOptions& opt,
                          ScanSummary& out_summary,
                          const ProgressCallback& on_progress,
                          const std::atomic<bool>* cancel_flag,
                          const MatchedCallback& on_matched) {
    out_summary = ScanSummary{};

    std::wstring src = normalize_dir_path(opt.source_dir);
    if (src.empty()) {
        return Status::Error(StatusCode::InvalidArgument, "Source directory is empty");
    }

    std::wstring dst = normalize_dir_path(opt.target_dir);
    if (is_portable_path(src)) {
        return scan_portable_source(opt, src, dst, out_summary, on_progress, cancel_flag, on_matched);
    }

    if (!is_directory_safe(src)) {
        return Status::Error(StatusCode::SourceNotFound, "Source directory does not exist");
    }
    bool has_target = !dst.empty();
    bool target_inside_source = has_target && is_subpath(dst, src);
    bool same_src_dst = has_target && is_same_path(src, dst);

    std::wstring src_ext = to_extended_path(src);

    auto should_cancel = [&]() -> bool {
        return cancel_flag && cancel_flag->load();
    };

    if (opt.subfolder_mode == SubfolderMode::CurrentOnly) {
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((src_ext + L"\\*").c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND) return Status::OK();
            return Status::Error(StatusCode::IoError, "Failed to enumerate source directory");
        }
        do {
            if (should_cancel()) {
                FindClose(hFind);
                out_summary.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
            if (!opt.include_hidden && (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0) continue;
            if (!opt.include_hidden && (fd.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) != 0) continue;

            out_summary.scanned_total++;
            if (!matches_extension(name, opt.extensions, opt.match_all)) continue;

            MatchedFile mf;
            mf.full_path = (fs::path(src) / name).wstring();
            mf.file_name = name;
            mf.relative_path = name;
            mf.extension = get_file_extension_clean(name);
            ULARGE_INTEGER sz{};
            sz.LowPart = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            mf.file_size = sz.QuadPart;
            mf.modified_time = filetime_to_i64(fd.ftLastWriteTime);

            if (same_src_dst) {
                bool already_placed = true;
                if (opt.organize_mode == OrganizeMode::ByExtension) {
                    std::wstring desired_sub = (fs::path(dst) / (mf.extension.empty() ? L"_no_ext" : mf.extension)).wstring();
                    already_placed = is_same_path(src, desired_sub);
                }
                if (already_placed) {
                    out_summary.skipped_already_in_target++;
                }
            }

            out_summary.matched_total++;
            out_summary.matched_bytes += mf.file_size;
            out_summary.files.push_back(mf);
            if (on_matched) on_matched(mf);
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
        return Status::OK();
    }

    // Recursive iterative stack (avoids stack overflow on deep trees and skips reparse points)
    std::vector<std::wstring> dir_stack;
    dir_stack.push_back(src);
    size_t visited_dirs = 0;

    while (!dir_stack.empty()) {
        if (should_cancel()) {
            out_summary.cancelled = true;
            return Status::Error(StatusCode::Cancelled, "Operation cancelled");
        }

        std::wstring cur = std::move(dir_stack.back());
        dir_stack.pop_back();
        visited_dirs++;

        if (on_progress && (visited_dirs % 16 == 1)) {
            ProgressInfo pi;
            pi.stage = tr4(opt.ui_lang,
                           L"正在扫描目录...",
                           L"正在掃描目錄...",
                           L"Scanning folder...",
                           L"Сканирование папки...");
            pi.current_file = cur;
            pi.processed = out_summary.matched_total;
            pi.total = 0;
            pi.percent = 0;
            if (!on_progress(pi)) {
                out_summary.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
        }

        std::wstring cur_ext = to_extended_path(cur);
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((cur_ext + L"\\*").c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) continue;

        std::vector<std::wstring> child_dirs;
        do {
            if (should_cancel()) {
                FindClose(hFind);
                out_summary.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;

            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) continue;
                if (is_protected_system_dir_name(name)) continue;
                if (!opt.include_hidden && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0) {
                    continue;
                }
                std::wstring sub_full = (fs::path(cur) / name).wstring();
                // Crucial safety: never traverse into target_dir when target is inside source_dir!
                if (target_inside_source &&
                    (is_same_path(sub_full, dst) || is_subpath(sub_full, dst))) {
                    continue;
                }
                child_dirs.push_back(std::move(sub_full));
                continue;
            }

            if (!opt.include_hidden && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0) {
                continue;
            }

            out_summary.scanned_total++;
            if (!matches_extension(name, opt.extensions, opt.match_all)) continue;

            MatchedFile mf;
            mf.full_path = (fs::path(cur) / name).wstring();
            mf.file_name = name;
            std::error_code ec;
            fs::path rel = fs::relative(fs::path(mf.full_path), fs::path(src), ec);
            mf.relative_path = (!ec && !rel.empty()) ? rel.wstring() : name;
            mf.extension = get_file_extension_clean(name);
            ULARGE_INTEGER sz{};
            sz.LowPart = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            mf.file_size = sz.QuadPart;
            mf.modified_time = filetime_to_i64(fd.ftLastWriteTime);

            if (has_target && !same_src_dst) {
                fs::path src_parent = fs::path(mf.full_path).parent_path();
                std::wstring desired_dir = dst;
                if (opt.organize_mode == OrganizeMode::ByExtension) {
                    desired_dir = (fs::path(dst) / (mf.extension.empty() ? L"_no_ext" : mf.extension)).wstring();
                }
                if (is_same_path(src_parent.wstring(), desired_dir)) {
                    out_summary.skipped_already_in_target++;
                }
            } else if (same_src_dst) {
                fs::path src_parent = fs::path(mf.full_path).parent_path();
                std::wstring desired_dir = dst;
                if (opt.organize_mode == OrganizeMode::ByExtension) {
                    desired_dir = (fs::path(dst) / (mf.extension.empty() ? L"_no_ext" : mf.extension)).wstring();
                }
                if (is_same_path(src_parent.wstring(), desired_dir)) {
                    out_summary.skipped_already_in_target++;
                }
            }

            out_summary.matched_total++;
            out_summary.matched_bytes += mf.file_size;
            out_summary.files.push_back(mf);
            if (on_matched) on_matched(mf);
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);

        for (auto it = child_dirs.rbegin(); it != child_dirs.rend(); ++it) {
            dir_stack.push_back(std::move(*it));
        }
    }

    return Status::OK();
}

bool create_directory_recursive(const std::wstring& dir_path) {
    std::wstring norm = normalize_dir_path(dir_path);
    if (norm.empty()) return false;
    if (is_portable_path(norm)) {
        return portable_create_directory(norm);
    }
    if (is_directory_safe(norm)) return true;
    std::error_code ec;
    std::wstring ext = to_extended_path(norm);
    fs::create_directories(fs::path(ext), ec);
    return !ec && is_directory_safe(norm);
}

Status gather_files(const GatherOptions& opt,
                    GatherResult& out_result,
                    const ProgressCallback& on_progress,
                    const std::atomic<bool>* cancel_flag) {
    out_result = GatherResult{};

    std::wstring src = normalize_dir_path(opt.source_dir);
    std::wstring dst = normalize_dir_path(opt.target_dir);

    if (src.empty()) {
        return Status::Error(StatusCode::InvalidArgument, "Source directory is empty");
    }
    if (dst.empty()) {
        return Status::Error(StatusCode::InvalidArgument, "Target directory is empty");
    }
    if (!opt.match_all && opt.extensions.empty()) {
        return Status::Error(StatusCode::InvalidArgument, "No file extension specified");
    }

    if (is_portable_path(src) || is_portable_path(dst)) {
        return gather_portable_files(opt, src, dst, out_result, on_progress, cancel_flag);
    }

    if (!is_directory_safe(src)) {
        return Status::Error(StatusCode::SourceNotFound, "Source directory does not exist");
    }

    // 1. Scan matched files
    ScanSummary scan;
    Status st = scan_matched_files(opt, scan, on_progress, cancel_flag);
    out_result.scanned_total = scan.scanned_total;
    out_result.matched_total = scan.matched_total;
    out_result.skipped_same_dir = 0;
    out_result.cancelled = scan.cancelled;
    if (!st) {
        return st;
    }

    if (scan.files.empty()) {
        return Status::Error(StatusCode::NoFilesMatched, "No matching files found in source directory");
    }

    // 2. Ensure target directory exists
    if (!create_directory_recursive(dst)) {
        return Status::Error(StatusCode::TargetCreateFailed, "Failed to create target directory");
    }

    const size_t total = scan.files.size();
    const bool same_vol = is_same_volume(src, dst);
    const UiLang lang = opt.ui_lang;
    std::set<std::wstring> reserved_targets;

    // 3. Process each matched file
    for (size_t i = 0; i < total; ++i) {
        if (cancel_flag && cancel_flag->load()) {
            out_result.cancelled = true;
            return Status::Error(StatusCode::Cancelled, "Operation cancelled");
        }

        const auto& f = scan.files[i];
        int pct = static_cast<int>((i * 100) / (total > 0 ? total : 1));

        if (on_progress) {
            ProgressInfo pi;
            pi.stage = (opt.action == GatherAction::Move)
                ? tr4(lang, L"正在归集（移动）...", L"正在歸集（移動）...", L"Gathering (moving)...", L"Сбор (перемещение)...")
                : tr4(lang, L"正在归集（复制）...", L"正在歸集（複製）...", L"Gathering (copying)...", L"Сбор (копирование)...");
            pi.current_file = f.file_name;
            pi.processed = i;
            pi.total = total;
            pi.percent = pct;
            if (!on_progress(pi)) {
                out_result.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
        }

        std::wstring dest_dir = dst;
        if (opt.organize_mode == OrganizeMode::ByExtension) {
            std::wstring sub = f.extension.empty() ? L"_no_ext" : f.extension;
            std::wstring safe_sub;
            for (wchar_t ch : sub) {
                if (!is_illegal_ext_char(ch)) safe_sub.push_back(ch);
            }
            if (safe_sub.empty()) safe_sub = L"_no_ext";
            dest_dir = (fs::path(dst) / safe_sub).wstring();
            if (!create_directory_recursive(dest_dir)) {
                out_result.failed_count++;
                out_result.errors.push_back(tr4(lang,
                    L"无法创建子目录: ", L"無法建立子目錄: ", L"Failed to create subdir: ", L"Не удалось создать подпапку: ") + dest_dir);
                FileOpRecord rec{f.full_path, dest_dir,
                                 tr4(lang, L"失败", L"失敗", L"Failed", L"Ошибка"),
                                 tr4(lang, L"无法创建目标子目录", L"無法建立目標子目錄", L"Cannot create target subfolder", L"Не удалось создать целевую подпапку"),
                                 FileOpKind::Failed};
                out_result.records.push_back(std::move(rec));
                continue;
            }
        }

        std::wstring dest_path = (fs::path(dest_dir) / f.file_name).wstring();

        // Never move/copy a file onto itself (crucial when source == target!)
        if (is_same_path(f.full_path, dest_path)) {
            out_result.skipped_same_dir++;
            FileOpRecord rec{f.full_path, dest_path,
                             tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                             tr4(lang, L"文件已在目标目录", L"檔案已在目標目錄", L"File already in target folder", L"Файл уже в целевой папке"),
                             FileOpKind::Skipped};
            out_result.records.push_back(std::move(rec));
            continue;
        }

        // Also protect case-insensitive collision within same directory (rare on NTFS, safety check)
        std::wstring dest_lower = to_lower_ascii(dest_path);
        bool dest_exists = path_exists_safe(dest_path) || (reserved_targets.count(dest_lower) > 0);

        if (dest_exists) {
            if (opt.skip_same_size && path_exists_safe(dest_path)) {
                WIN32_FILE_ATTRIBUTE_DATA attr{};
                if (GetFileAttributesExW(to_extended_path(dest_path).c_str(), GetFileExInfoStandard, &attr)) {
                    ULARGE_INTEGER dsz{};
                    dsz.LowPart = attr.nFileSizeLow;
                    dsz.HighPart = attr.nFileSizeHigh;
                    if (dsz.QuadPart == f.file_size) {
                        out_result.skipped_duplicate++;
                        FileOpRecord rec{f.full_path, dest_path,
                                         tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                                         tr4(lang, L"目标已存在同名同大小文件", L"目標已存在同名同大小檔案", L"Same name and size exists in target", L"Файл с таким именем и размером уже существует"),
                                         FileOpKind::Skipped};
                        out_result.records.push_back(std::move(rec));
                        continue;
                    }
                }
            }

            switch (opt.duplicate_policy) {
                case DuplicatePolicy::Skip: {
                    out_result.skipped_duplicate++;
                    FileOpRecord rec{f.full_path, dest_path,
                                     tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                                     tr4(lang, L"目标文件已存在", L"目標檔案已存在", L"Target file already exists", L"Целевой файл уже существует"),
                                     FileOpKind::Skipped};
                    out_result.records.push_back(std::move(rec));
                    continue;
                }
                case DuplicatePolicy::OverwriteNewer: {
                    if (path_exists_safe(dest_path)) {
                        WIN32_FILE_ATTRIBUTE_DATA dattr{};
                        if (GetFileAttributesExW(to_extended_path(dest_path).c_str(),
                                                 GetFileExInfoStandard, &dattr)) {
                            int64_t dst_mtime = filetime_to_i64(dattr.ftLastWriteTime);
                            if (f.modified_time <= dst_mtime) {
                                out_result.skipped_duplicate++;
                                FileOpRecord rec{f.full_path, dest_path,
                                                 tr4(lang, L"已跳过", L"已跳過", L"Skipped", L"Пропущено"),
                                                 tr4(lang, L"目标文件不早于来源文件", L"目標檔案不早於來源檔案", L"Target file is not older than source", L"Целевой файл не старше исходного"),
                                                 FileOpKind::Skipped};
                                out_result.records.push_back(std::move(rec));
                                continue;
                            }
                        }
                    } else {
                        dest_path = make_unique_target_path(dest_dir, f.file_name, reserved_targets);
                        if (dest_path.empty()) {
                            out_result.failed_count++;
                            out_result.errors.push_back(tr4(lang,
                                L"无法为同名文件生成编号名称: ", L"無法為同名檔案產生編號名稱: ", L"Cannot generate unique name for: ", L"Не удалось создать уникальное имя для: ") + f.file_name);
                            continue;
                        }
                    }
                    break;
                }
                case DuplicatePolicy::Overwrite: {
                    break;
                }
                case DuplicatePolicy::AutoRename:
                default: {
                    dest_path = make_unique_target_path(dest_dir, f.file_name, reserved_targets);
                    if (dest_path.empty()) {
                        out_result.failed_count++;
                        out_result.errors.push_back(tr4(lang,
                            L"无法为同名文件生成编号名称: ", L"無法為同名檔案產生編號名稱: ", L"Cannot generate unique name for: ", L"Не удалось создать уникальное имя для: ") + f.file_name);
                        FileOpRecord rec{f.full_path, dest_path,
                                         tr4(lang, L"失败", L"失敗", L"Failed", L"Ошибка"),
                                         tr4(lang, L"自动编号超出上限", L"自動編號超出上限", L"Auto-rename limit exceeded", L"Превышен лимит автонумерации"),
                                         FileOpKind::Failed};
                        out_result.records.push_back(std::move(rec));
                        continue;
                    }
                    break;
                }
            }
        }

        bool ok = false;
        bool was_cancelled = false;
        const bool allow_replace = (opt.duplicate_policy == DuplicatePolicy::Overwrite ||
                                    opt.duplicate_policy == DuplicatePolicy::OverwriteNewer) &&
                                   !is_same_path(f.full_path, dest_path);

        if (opt.action == GatherAction::Move) {
            std::wstring src_ext = to_extended_path(f.full_path);
            std::wstring dst_ext = to_extended_path(dest_path);
            DWORD flags = MOVEFILE_COPY_ALLOWED | (allow_replace ? MOVEFILE_REPLACE_EXISTING : 0);
            if (same_vol) {
                ok = MoveFileExW(src_ext.c_str(), dst_ext.c_str(), flags) != FALSE;
                DWORD mv_err = ok ? 0 : GetLastError();
                if (!ok && (mv_err == ERROR_ALREADY_EXISTS || mv_err == ERROR_FILE_EXISTS) &&
                    opt.duplicate_policy == DuplicatePolicy::AutoRename) {
                    dest_path = make_unique_target_path(dest_dir, f.file_name, reserved_targets);
                    if (!dest_path.empty()) {
                        dst_ext = to_extended_path(dest_path);
                        ok = MoveFileExW(src_ext.c_str(), dst_ext.c_str(), flags) != FALSE;
                    }
                }
            } else {
                if (allow_replace && path_exists_safe(dest_path)) {
                    SetFileAttributesW(dst_ext.c_str(), FILE_ATTRIBUTE_NORMAL);
                    DeleteFileW(dst_ext.c_str());
                }
                ok = copy_file_cancellable(f.full_path, dest_path, cancel_flag, was_cancelled);
                if (was_cancelled) {
                    out_result.cancelled = true;
                    return Status::Error(StatusCode::Cancelled, "Operation cancelled");
                }
                if (ok) {
                    SetFileAttributesW(src_ext.c_str(), FILE_ATTRIBUTE_NORMAL);
                    if (!DeleteFileW(src_ext.c_str())) {
                        ok = false;
                    }
                }
            }

            if (ok) {
                out_result.moved_count++;
                out_result.total_bytes_processed += f.file_size;
                reserved_targets.insert(to_lower_ascii(dest_path));
                out_result.records.push_back({f.full_path, dest_path,
                                              tr4(lang, L"已移动", L"已移動", L"Moved", L"Перемещено"),
                                              L"",
                                              FileOpKind::Moved});
            } else {
                DWORD err = GetLastError();
                out_result.failed_count++;
                std::wstring emsg = std::wstring(tr4(lang,
                    L"移动失败 (错误码 ", L"移動失敗 (錯誤碼 ", L"Move failed (error ", L"Ошибка перемещения (код "))
                    + std::to_wstring(err) + L"): " + f.file_name;
                out_result.errors.push_back(emsg);
                out_result.records.push_back({f.full_path, dest_path,
                                              tr4(lang, L"失败", L"失敗", L"Failed", L"Ошибка"),
                                              emsg,
                                              FileOpKind::Failed});
            }
        } else {
            std::wstring dst_ext = to_extended_path(dest_path);
            if (allow_replace && path_exists_safe(dest_path)) {
                SetFileAttributesW(dst_ext.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(dst_ext.c_str());
            }
            ok = copy_file_cancellable(f.full_path, dest_path, cancel_flag, was_cancelled);
            if (was_cancelled) {
                out_result.cancelled = true;
                return Status::Error(StatusCode::Cancelled, "Operation cancelled");
            }
            if (ok) {
                out_result.copied_count++;
                out_result.total_bytes_processed += f.file_size;
                reserved_targets.insert(to_lower_ascii(dest_path));
                out_result.records.push_back({f.full_path, dest_path,
                                              tr4(lang, L"已复制", L"已複製", L"Copied", L"Скопировано"),
                                              L"",
                                              FileOpKind::Copied});
            } else {
                DWORD err = GetLastError();
                out_result.failed_count++;
                std::wstring emsg = std::wstring(tr4(lang,
                    L"复制失败 (错误码 ", L"複製失敗 (錯誤碼 ", L"Copy failed (error ", L"Ошибка копирования (код "))
                    + std::to_wstring(err) + L"): " + f.file_name;
                out_result.errors.push_back(emsg);
                out_result.records.push_back({f.full_path, dest_path,
                                              tr4(lang, L"失败", L"失敗", L"Failed", L"Ошибка"),
                                              emsg,
                                              FileOpKind::Failed});
            }
        }
    }

    // 4. Cleanup empty subdirectories in source if requested (Move + Recursive)
    if (opt.action == GatherAction::Move &&
        opt.subfolder_mode == SubfolderMode::Recursive &&
        opt.cleanup_empty_subdirs &&
        !(cancel_flag && cancel_flag->load())) {
        size_t removed = 0;
        cleanup_empty_subdirs_recursive(src, src, dst, cancel_flag, removed);
        out_result.cleaned_empty_dirs = removed;
    }

    if (on_progress) {
        ProgressInfo pi;
        pi.stage = tr4(lang, L"归集完成", L"歸集完成", L"Gather complete", L"Сбор завершён");
        pi.current_file.clear();
        pi.processed = total;
        pi.total = total;
        pi.percent = 100;
        on_progress(pi);
    }

    return Status::OK();
}

Status list_directory_entries(const std::wstring& dir_path,
                              std::vector<DirEntryInfo>& out_entries,
                              bool include_hidden,
                              UiLang lang) {
    out_entries.clear();
    std::wstring norm = normalize_dir_path(dir_path);
    if (is_portable_path(norm)) {
        return portable_list_entries(norm, out_entries, lang);
    }
    if (norm.empty() || !is_directory_safe(norm)) {
        return Status::Error(StatusCode::SourceNotFound, "Directory not found");
    }

    std::wstring ext_dir = to_extended_path(norm);
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((ext_dir + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND) return Status::OK();
        return Status::Error(StatusCode::IoError, "Cannot read directory");
    }

    const UiLang ui_lang = lang;
    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (!include_hidden && (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0) continue;

        DirEntryInfo info;
        info.name = name;
        info.full_path = (fs::path(norm) / name).wstring();
        info.is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        info.modified_time = filetime_to_i64(fd.ftLastWriteTime);
        info.modified_str = format_filetime_local(info.modified_time);

        if (info.is_dir) {
            info.size_str = L"<DIR>";
            info.type_str = tr4(ui_lang, L"文件夹", L"資料夾", L"Folder", L"Папка");
        } else {
            ULARGE_INTEGER sz{};
            sz.LowPart = fd.nFileSizeLow;
            sz.HighPart = fd.nFileSizeHigh;
            info.file_size = sz.QuadPart;
            info.size_str = format_size_human(info.file_size);
            info.ext_clean = get_file_extension_clean(name);
            if (ui_lang == UiLang::En) {
                if (info.ext_clean.empty()) {
                    info.type_str = L"File";
                } else {
                    std::wstring up = to_lower_ascii(info.ext_clean);
                    for (auto& ch : up) {
                        if (ch >= L'a' && ch <= L'z') ch = static_cast<wchar_t>(ch - L'a' + L'A');
                    }
                    info.type_str = up + L" File";
                }
            } else if (ui_lang == UiLang::Ru) {
                if (info.ext_clean.empty()) {
                    info.type_str = L"Файл";
                } else {
                    std::wstring up = to_lower_ascii(info.ext_clean);
                    for (auto& ch : up) {
                        if (ch >= L'a' && ch <= L'z') ch = static_cast<wchar_t>(ch - L'a' + L'A');
                    }
                    info.type_str = up + L" файл";
                }
            } else {
                const wchar_t* file_word = (ui_lang == UiLang::ZhTW) ? L"檔案" : L"文件";
                info.type_str = info.ext_clean.empty()
                    ? file_word
                    : (to_lower_ascii(info.ext_clean) + L" " + file_word);
                for (auto& ch : info.type_str) {
                    if (ch >= L'a' && ch <= L'z') ch = static_cast<wchar_t>(ch - L'a' + L'A');
                }
            }
        }
        out_entries.push_back(std::move(info));
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    std::sort(out_entries.begin(), out_entries.end(), [](const DirEntryInfo& a, const DirEntryInfo& b) {
        if (a.is_dir != b.is_dir) return a.is_dir && !b.is_dir;
        return compare_win_path(a.name, b.name) == CSTR_LESS_THAN;
    });

    return Status::OK();
}

} // namespace fg
