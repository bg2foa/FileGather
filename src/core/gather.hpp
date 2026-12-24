#pragma once

#include "types.hpp"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace fg {

using ProgressCallback = std::function<bool(const ProgressInfo&)>;
using MatchedCallback  = std::function<void(const MatchedFile&)>;

// String & path utilities
std::wstring utf8_to_wide(const std::string& s);
std::string  wide_to_utf8(const std::wstring& s);
std::wstring format_size_human(uint64_t bytes);
std::wstring format_filetime_local(int64_t filetime_ticks);
std::wstring trim_ws(const std::wstring& s);
std::wstring to_lower_ascii(std::wstring s);
std::wstring strip_trailing_sep(std::wstring path);
std::wstring normalize_dir_path(const std::wstring& raw);
bool          is_same_path(const std::wstring& a, const std::wstring& b);
bool          is_subpath(const std::wstring& candidate_child, const std::wstring& parent);
bool          is_same_volume(const std::wstring& a, const std::wstring& b);
std::wstring get_file_extension_clean(const std::wstring& filename);
std::wstring get_preset_extensions(const std::wstring& preset_key);

// Extension parsing & matching
ExtParseResult parse_extensions(const std::wstring& raw);
bool matches_extension(const std::wstring& filename, const std::vector<std::wstring>& exts, bool match_all);

// Core operations
Status scan_matched_files(const GatherOptions& opt,
                          ScanSummary& out_summary,
                          const ProgressCallback& on_progress = nullptr,
                          const std::atomic<bool>* cancel_flag = nullptr,
                          const MatchedCallback& on_matched = nullptr);

Status gather_files(const GatherOptions& opt,
                    GatherResult& out_result,
                    const ProgressCallback& on_progress = nullptr,
                    const std::atomic<bool>* cancel_flag = nullptr);

// Directory listing for dual-pane GUI browsing
struct DirEntryInfo {
    std::wstring name;
    std::wstring full_path;
    std::wstring size_str;
    std::wstring modified_str;
    std::wstring type_str;
    std::wstring ext_clean;
    uint64_t file_size = 0;
    int64_t modified_time = 0;
    bool is_dir = false;
};

Status list_directory_entries(const std::wstring& dir_path,
                              std::vector<DirEntryInfo>& out_entries,
                              bool include_hidden = false,
                              UiLang lang = UiLang::ZhCN);

bool create_directory_recursive(const std::wstring& dir_path);

} // namespace fg
