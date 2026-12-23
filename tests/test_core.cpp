#include "../src/core/gather.hpp"
#include "../src/core/portable_device.hpp"
#include "../src/core/types.hpp"
#include "../src/setup/install_path.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using namespace fg;

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* name) {
    if (cond) {
        g_passed++;
    } else {
        g_failed++;
        std::cerr << "[FAIL] " << name << "\n";
    }
}

void write_text_file(const fs::path& p, const std::string& content) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs << content;
}

std::string read_text_file(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

void test_extension_parsing() {
    auto r1 = parse_extensions(L".JPG, *.png; gif  bmp");
    check(r1.ok && !r1.match_all && r1.extensions.size() == 4, "parse_extensions basic mixed");
    check(r1.extensions[0] == L"jpg" && r1.extensions[1] == L"png" &&
          r1.extensions[2] == L"gif" && r1.extensions[3] == L"bmp", "parse_extensions normalized lowercase");

    auto r2 = parse_extensions(L"*.*");
    check(r2.ok && r2.match_all, "parse_extensions wildcard *.*");

    auto r3 = parse_extensions(L"tar.gz, .tar.gz");
    check(r3.ok && r3.extensions.size() == 1 && r3.extensions[0] == L"tar.gz", "parse_extensions compound dedup");
    check(matches_extension(L"archive.TAR.GZ", r3.extensions, false), "matches_extension compound case-insensitive");
    check(!matches_extension(L"foo.gz", r3.extensions, false), "matches_extension compound non-match");

    auto r4 = parse_extensions(L"");
    check(!r4.ok, "parse_extensions empty rejected");

    auto r5 = parse_extensions(L"jpg/pwn");
    check(!r5.ok, "parse_extensions illegal slash rejected");
}

void test_gather_move_recursive_and_collisions(const fs::path& root) {
    fs::path src = root / L"src1";
    fs::path dst = root / L"dst1";
    write_text_file(src / L"a.jpg", "imgA");
    write_text_file(src / L"sub1" / L"a.jpg", "imgA_sub1");
    write_text_file(src / L"sub1" / L"sub2" / L"a.JPG", "imgA_sub2");
    write_text_file(src / L"sub1" / L"note.txt", "hello");
    write_text_file(src / L"sub1" / L"pic.png", "png1");

    GatherOptions opt;
    opt.source_dir = src.wstring();
    opt.target_dir = dst.wstring();
    opt.extensions = {L"jpg"};
    opt.subfolder_mode = SubfolderMode::Recursive;
    opt.action = GatherAction::Move;
    opt.duplicate_policy = DuplicatePolicy::AutoRename;
    opt.organize_mode = OrganizeMode::Flat;
    opt.cleanup_empty_subdirs = true;

    GatherResult res;
    Status st = gather_files(opt, res);
    check(st.ok(), "gather move recursive ok");
    check(res.matched_total == 3, "gather matched 3 jpg files");
    check(res.moved_count == 3, "gather moved 3 files");
    check(res.failed_count == 0, "gather zero failures");
    check(fs::exists(dst / L"a.jpg") && fs::exists(dst / L"a (1).jpg") && fs::exists(dst / L"a (2).jpg"),
          "auto-rename created a.jpg, a (1).jpg, a (2).jpg");
    // Sub2 had only a.JPG so should be cleaned; sub1 still has note.txt & pic.png so must remain!
    check(!fs::exists(src / L"sub1" / L"sub2"), "empty nested subdir cleaned");
    check(fs::exists(src / L"sub1" / L"note.txt") && fs::exists(src / L"sub1" / L"pic.png"),
          "non-empty subdir preserved");
}

void test_gather_same_source_and_target(const fs::path& root) {
    // Explicitly required: "归集到一个目标文件夹（与来源文件夹可以相同）"
    fs::path dir = root / L"same_dir";
    write_text_file(dir / L"keep.pdf", "top");
    write_text_file(dir / L"subA" / L"doc1.pdf", "subA_pdf");
    write_text_file(dir / L"subA" / L"subB" / L"doc2.pdf", "subB_pdf");
    write_text_file(dir / L"subA" / L"ignore.txt", "txt");

    GatherOptions opt;
    opt.source_dir = dir.wstring();
    opt.target_dir = dir.wstring();
    opt.extensions = {L"pdf"};
    opt.subfolder_mode = SubfolderMode::Recursive;
    opt.action = GatherAction::Move;
    opt.duplicate_policy = DuplicatePolicy::AutoRename;
    opt.organize_mode = OrganizeMode::Flat;
    opt.cleanup_empty_subdirs = true;

    GatherResult res;
    Status st = gather_files(opt, res);
    check(st.ok(), "gather same source==target ok");
    check(res.matched_total == 3, "same dir matched 3 pdf");
    check(res.moved_count == 2, "same dir moved 2 from subfolders");
    check(res.skipped_same_dir == 1, "same dir skipped 1 already in root");
    check(read_text_file(dir / L"keep.pdf") == "top", "existing top-level file untouched");
    check(fs::exists(dir / L"doc1.pdf") && fs::exists(dir / L"doc2.pdf"), "subfolder files gathered to root");
    check(!fs::exists(dir / L"subA" / L"subB"), "empty subB removed");
    check(fs::exists(dir / L"subA" / L"ignore.txt"), "non-empty subA preserved");

    // Second run with CurrentOnly when source == target should safely skip all
    opt.subfolder_mode = SubfolderMode::CurrentOnly;
    GatherResult res2;
    Status st2 = gather_files(opt, res2);
    check(st2.ok() && res2.moved_count == 0 && res2.skipped_same_dir == 3,
          "same dir CurrentOnly skips all safely without renaming");
}

void test_target_inside_source_no_infinite_loop(const fs::path& root) {
    fs::path src = root / L"nested_case";
    fs::path dst = src / L"Collected";
    write_text_file(src / L"x.mp3", "track1");
    write_text_file(src / L"album1" / L"y.mp3", "track2");
    write_text_file(dst / L"already.mp3", "existing");

    GatherOptions opt;
    opt.source_dir = src.wstring();
    opt.target_dir = dst.wstring();
    opt.extensions = {L"mp3"};
    opt.subfolder_mode = SubfolderMode::Recursive;
    opt.action = GatherAction::Copy;
    opt.organize_mode = OrganizeMode::ByExtension;

    GatherResult res;
    Status st = gather_files(opt, res);
    check(st.ok(), "target inside source ok");
    // Must NOT scan inside dst (already.mp3) -> matched_total == 2
    check(res.matched_total == 2 && res.copied_count == 2, "target inside source skipped target traversal");
    check(fs::exists(dst / L"already.mp3"), "existing file in target untouched");
    check(fs::exists(dst / L"mp3" / L"x.mp3") && fs::exists(dst / L"mp3" / L"y.mp3"),
          "ByExtension organize placed files into target\\mp3");
    check(fs::exists(src / L"x.mp3") && fs::exists(src / L"album1" / L"y.mp3"),
          "Copy mode preserved source files");
}

void test_duplicate_policies_and_skip_same_size(const fs::path& root) {
    fs::path src = root / L"dup_src";
    fs::path dst = root / L"dup_dst";
    write_text_file(src / L"f.txt", "new_longer_content");
    write_text_file(src / L"same.txt", "identical_bytes");
    write_text_file(dst / L"same.txt", "identical_bytes");
    write_text_file(dst / L"f.txt", "old");

    // Skip policy
    GatherOptions opt;
    opt.source_dir = src.wstring();
    opt.target_dir = dst.wstring();
    opt.extensions = {L"txt"};
    opt.action = GatherAction::Copy;
    opt.duplicate_policy = DuplicatePolicy::Skip;
    opt.skip_same_size = true;

    GatherResult res;
    Status st = gather_files(opt, res);
    check(st.ok() && res.skipped_duplicate == 2 && res.copied_count == 0, "skip policy & skip_same_size");

    // Overwrite policy
    opt.duplicate_policy = DuplicatePolicy::Overwrite;
    opt.skip_same_size = true;
    GatherResult res2;
    Status st2 = gather_files(opt, res2);
    check(st2.ok() && res2.copied_count == 1 && res2.skipped_duplicate == 1, "overwrite + skip_same_size");
    check(read_text_file(dst / L"f.txt") == "new_longer_content", "overwrite updated content");
}

void test_portable_path_and_device_apis() {
    check(is_portable_path(L"mtp://"), "is_portable_path root");
    check(is_portable_path(L"  MTP://Xiaomi 15 Pro/内部共享存储空间/DCIM  "), "is_portable_path case-insensitive");
    check(!is_portable_path(L"C:\\Photos"), "is_portable_path rejects local path");

    std::wstring norm = normalize_portable_path(L"mtp://Xiaomi 15 Pro\\内部共享存储空间//DCIM/Camera/");
    check(norm == L"mtp://Xiaomi 15 Pro/内部共享存储空间/DCIM/Camera", "normalize_portable_path cleans slashes");

    PortablePathParts p0 = parse_portable_path(L"mtp://");
    check(p0.valid && p0.is_root, "parse_portable_path root");

    PortablePathParts p1 = parse_portable_path(norm);
    check(p1.valid && !p1.is_root && p1.device_name == L"Xiaomi 15 Pro" &&
          p1.storage_name == L"内部共享存储空间" &&
          p1.sub_segments.size() == 2 && p1.sub_segments[0] == L"DCIM" && p1.sub_segments[1] == L"Camera",
          "parse_portable_path full hierarchy");

    check(parent_portable_path(norm) == L"mtp://Xiaomi 15 Pro/内部共享存储空间/DCIM", "parent_portable_path folder");
    check(parent_portable_path(L"mtp://Xiaomi 15 Pro") == L"mtp://", "parent_portable_path device root");
    check(parent_portable_path(L"mtp://").empty(), "parent_portable_path root returns empty");
    check(join_portable_path(L"mtp://Xiaomi 15 Pro", L"内部共享存储空间") == L"mtp://Xiaomi 15 Pro/内部共享存储空间",
          "join_portable_path joins cleanly");

    check(is_same_or_sub_portable_path(L"mtp://Xiaomi 15 Pro/内部共享存储空间/DCIM/Camera",
                                       L"mtp://Xiaomi 15 Pro/内部共享存储空间/DCIM"),
          "is_same_or_sub_portable_path true for child");
    check(!is_same_or_sub_portable_path(L"mtp://Xiaomi 15 Pro/内部共享存储空间/Pictures",
                                        L"mtp://Xiaomi 15 Pro/内部共享存储空间/DCIM"),
          "is_same_or_sub_portable_path false for sibling");

    // Device discovery must not crash even when no phone is plugged in
    init_portable_devices();
    auto devs = list_portable_devices(true);
    auto mtp_devs = list_portable_devices(false);
    check(devs.size() >= mtp_devs.size(), "list_portable_devices runs safely");
    std::vector<DirEntryInfo> root_entries;
    Status root_st = portable_list_entries(L"mtp://", root_entries, UiLang::Zh);
    check(root_st.ok(), "portable_list_entries(mtp://) returns OK");
    check(root_entries.size() == mtp_devs.size(), "portable root lists exactly connected MTP devices");

    std::vector<DirEntryInfo> missing_entries;
    Status miss_st = portable_list_entries(L"mtp://NonExistentPhone_9999/Storage", missing_entries, UiLang::Zh);
    check(!miss_st.ok(), "portable_list_entries returns error for disconnected phone");

    shutdown_portable_devices();
}

void test_setup_install_path_rules() {
    namespace sp = fg::setup_path;

    check(std::string(kVersionString) == "0.2.0", "version string is 0.2.0");

    // Default install path -> C:\Program Files\bg2foa-tools\FileGather
    check(sp::make_default_install_dir(L"C:\\Program Files") == L"C:\\Program Files\\bg2foa-tools\\FileGather",
          "default install dir standard");
    check(sp::make_default_install_dir(L"C:\\Program Files\\") == L"C:\\Program Files\\bg2foa-tools\\FileGather",
          "default install dir trailing slash");
    check(sp::make_default_install_dir(L"D:\\") == L"D:\\bg2foa-tools\\FileGather",
          "default install dir drive root");
    check(sp::make_default_install_dir(L"") == L"C:\\Program Files\\bg2foa-tools\\FileGather",
          "default install dir empty fallback");

    // Browse-folder custom path -> <selected>\bg2foa-tools\FileGather
    check(sp::build_browse_install_dir(L"D:\\Tools") == L"D:\\Tools\\bg2foa-tools\\FileGather",
          "browse normal folder appends suite and app");
    check(sp::build_browse_install_dir(L"D:\\Tools\\") == L"D:\\Tools\\bg2foa-tools\\FileGather",
          "browse folder with trailing slash");
    check(sp::build_browse_install_dir(L"D:\\") == L"D:\\bg2foa-tools\\FileGather",
          "browse drive root");
    check(sp::build_browse_install_dir(L"D:/MyApps/Sub/") == L"D:\\MyApps\\Sub\\bg2foa-tools\\FileGather",
          "browse forward slashes normalized");
    check(sp::build_browse_install_dir(L"D:\\Apps\\bg2foa-tools") == L"D:\\Apps\\bg2foa-tools\\FileGather",
          "browse bg2foa-tools appends FileGather");
    check(sp::build_browse_install_dir(L"D:\\Apps\\bg2foa-tools\\") == L"D:\\Apps\\bg2foa-tools\\FileGather",
          "browse bg2foa-tools trailing slash appends FileGather");
    check(sp::build_browse_install_dir(L"D:\\Apps\\BG2FOA-TOOLS") == L"D:\\Apps\\BG2FOA-TOOLS\\FileGather",
          "browse BG2FOA-TOOLS case-insensitive");
    check(sp::build_browse_install_dir(L"D:\\Apps\\bg2foa-tools\\FileGather") == L"D:\\Apps\\bg2foa-tools\\FileGather",
          "browse exact suite\\app does not double-append");
    check(sp::build_browse_install_dir(L"D:\\Apps\\bg2foa-tools\\FileGather\\") == L"D:\\Apps\\bg2foa-tools\\FileGather",
          "browse exact suite\\app trailing slash does not double-append");
    check(sp::build_browse_install_dir(L"D:\\Apps\\BG2FOA-TOOLS\\filegather") == L"D:\\Apps\\BG2FOA-TOOLS\\filegather",
          "browse exact suite\\app case-insensitive");
    check(sp::build_browse_install_dir(L"D:\\mybg2foa-tools") == L"D:\\mybg2foa-tools\\bg2foa-tools\\FileGather",
          "browse partial name match still appends full suite");
    check(sp::build_browse_install_dir(L"D:\\Apps\\FileGather") == L"D:\\Apps\\FileGather\\bg2foa-tools\\FileGather",
          "browse FileGather without suite appends suite\\FileGather");
    check(sp::build_browse_install_dir(L"\\\\server\\share") == L"\\\\server\\share\\bg2foa-tools\\FileGather",
          "browse UNC path");
    check(sp::build_browse_install_dir(L"   ") == L"",
          "browse blank returns empty");

    // Manual input-box custom path -> preserved untouched (no appending/rewriting)
    check(sp::resolve_manual_install_dir(L"D:\\ExactDir") == L"D:\\ExactDir",
          "manual path preserved verbatim");
    check(sp::resolve_manual_install_dir(L"D:\\ExactDir\\") == L"D:\\ExactDir\\",
          "manual path trailing slash preserved");
    check(sp::resolve_manual_install_dir(L"D:\\ExactDir\\FileGather") == L"D:\\ExactDir\\FileGather",
          "manual path ending with FileGather not modified");
    check(sp::resolve_manual_install_dir(L"D:\\Custom\\MyFG") == L"D:\\Custom\\MyFG",
          "manual custom folder not modified");
    check(sp::resolve_manual_install_dir(L"   ") == L"",
          "manual whitespace rejected");

    // Legacy 0.1.x default detection
    check(sp::is_legacy_default_install_dir(L"C:\\Program Files\\FileGather", L"C:\\Program Files", L"C:\\Program Files (x86)"),
          "detects legacy PF\\FileGather");
    check(sp::is_legacy_default_install_dir(L"C:\\Program Files (x86)\\FileGather", L"C:\\Program Files", L"C:\\Program Files (x86)"),
          "detects legacy PFx86\\FileGather");
    check(!sp::is_legacy_default_install_dir(L"C:\\Program Files\\bg2foa-tools\\FileGather", L"C:\\Program Files", L"C:\\Program Files (x86)"),
          "new default is not legacy");
    check(!sp::is_legacy_default_install_dir(L"D:\\Custom\\FileGather", L"C:\\Program Files", L"C:\\Program Files (x86)"),
          "custom path is not legacy");

    // Uninstall empty-parent helper & path equality
    check(sp::bg2foa_suite_parent_dir(L"C:\\Program Files\\bg2foa-tools\\FileGather") == L"C:\\Program Files\\bg2foa-tools",
          "suite parent dir standard");
    check(sp::bg2foa_suite_parent_dir(L"D:\\Tools\\bg2foa-tools\\FileGather\\") == L"D:\\Tools\\bg2foa-tools",
          "suite parent dir trailing slash");
    check(sp::bg2foa_suite_parent_dir(L"D:\\Custom\\FileGather").empty(),
          "non-suite parent returns empty");
    check(sp::is_same_install_path(L"C:\\Program Files\\FileGather\\", L"c:/program files/filegather"),
          "is_same_install_path normalizes slash, case, trailing sep");
    check(!sp::is_same_install_path(L"C:\\Program Files\\FileGather", L"C:\\Program Files\\bg2foa-tools\\FileGather"),
          "is_same_install_path detects distinct paths");
}

} // namespace

int main() {
    wchar_t tmp_base[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp_base);
    fs::path root = fs::path(tmp_base) / (L"fg_test_" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    test_extension_parsing();
    test_gather_move_recursive_and_collisions(root);
    test_gather_same_source_and_target(root);
    test_target_inside_source_no_infinite_loop(root);
    test_duplicate_policies_and_skip_same_size(root);
    test_portable_path_and_device_apis();
    test_setup_install_path_rules();

    fs::remove_all(root, ec);
    std::cout << "Core tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
