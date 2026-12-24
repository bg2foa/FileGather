#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fg {

constexpr const char* kVersionString = "0.2.2";
constexpr const wchar_t* kAppNameZh  = L"文件归集器";
constexpr const wchar_t* kAppNameEn  = L"FileGather";
constexpr const wchar_t* kAuthorTag  = L"@bg2foa";
constexpr const wchar_t* kRepoUrl    = L"https://github.com/bg2foa/FileGather";

enum class StatusCode {
    Ok = 0,
    InvalidArgument,
    SourceNotFound,
    TargetCreateFailed,
    NoFilesMatched,
    IoError,
    Cancelled,
    InternalError,
};

struct Status {
    StatusCode code = StatusCode::Ok;
    std::string message;

    bool ok() const { return code == StatusCode::Ok; }
    explicit operator bool() const { return ok(); }

    static Status OK() { return {StatusCode::Ok, {}}; }
    static Status Error(StatusCode c, std::string msg) { return {c, std::move(msg)}; }
};

enum class GatherAction {
    Move = 0, // 移动文件（剪切归集，默认）
    Copy = 1, // 复制文件（保留原文件）
};

enum class DuplicatePolicy {
    AutoRename      = 0, // 自动编号，如 file (1).ext
    Skip            = 1, // 跳过已存在文件
    OverwriteNewer  = 2, // 仅当来源较新时覆盖
    Overwrite       = 3, // 覆盖目标文件
};

enum class OrganizeMode {
    Flat       = 0, // 全部平铺至目标文件夹
    ByExtension = 1, // 按扩展名创建子文件夹存放
};

enum class SubfolderMode {
    Recursive   = 0, // 包含所有子文件夹（递归）
    CurrentOnly = 1, // 仅当前文件夹（不含子文件夹）
};

struct ExtParseResult {
    bool ok = true;
    bool match_all = false;
    std::vector<std::wstring> extensions; // normalized lowercase without leading dot
    std::string error;
};

enum class UiLang {
    ZhCN = 0, // 简体中文（默认）
    ZhTW = 1, // 繁體中文
    En   = 2, // English
    Ru   = 3, // Русский
    Es   = 4, // Español
    Pt   = 5, // Português
    Fr   = 6, // Français
    De   = 7, // Deutsch
    Ja   = 8, // 日本語
    Ko   = 9, // 한국어
};

struct GatherOptions {
    std::wstring source_dir;
    std::wstring target_dir;
    std::vector<std::wstring> extensions; // lowercase without dot; ignored if match_all
    bool match_all = false;

    SubfolderMode subfolder_mode = SubfolderMode::Recursive;
    GatherAction action = GatherAction::Move;
    DuplicatePolicy duplicate_policy = DuplicatePolicy::AutoRename;
    OrganizeMode organize_mode = OrganizeMode::Flat;

    bool cleanup_empty_subdirs = false; // 移动模式下清理来源子目录空文件夹
    bool skip_same_size = false;        // 跳过目标目录中同名同大小的文件
    bool include_hidden = false;        // 是否包含隐藏文件
    UiLang ui_lang = UiLang::ZhCN;      // 界面与日志提示语言
};

struct MatchedFile {
    std::wstring full_path;
    std::wstring file_name;
    std::wstring relative_path;
    std::wstring extension; // lowercase without dot
    uint64_t file_size = 0;
    int64_t modified_time = 0; // FILETIME 100-ns ticks
};

struct ScanSummary {
    size_t scanned_total = 0;
    size_t matched_total = 0;
    uint64_t matched_bytes = 0;
    size_t skipped_already_in_target = 0;
    bool cancelled = false;
    std::vector<MatchedFile> files;
};

struct ProgressInfo {
    std::wstring stage;
    std::wstring current_file;
    size_t processed = 0;
    size_t total = 0;
    int percent = 0;
};

enum class FileOpKind {
    Moved   = 0,
    Copied  = 1,
    Skipped = 2,
    Failed  = 3,
};

struct FileOpRecord {
    std::wstring src_path;
    std::wstring dst_path;
    std::wstring action_str;
    std::wstring detail;
    FileOpKind kind = FileOpKind::Moved;
};

struct GatherResult {
    size_t scanned_total = 0;
    size_t matched_total = 0;
    size_t moved_count = 0;
    size_t copied_count = 0;
    size_t skipped_same_dir = 0;
    size_t skipped_duplicate = 0;
    size_t failed_count = 0;
    size_t cleaned_empty_dirs = 0;
    uint64_t total_bytes_processed = 0;
    bool cancelled = false;
    std::vector<FileOpRecord> records;
    std::vector<std::wstring> errors;
};

} // namespace fg
