#pragma once

#include "types.hpp"

#include <guiddef.h>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace fg {

struct DirEntryInfo;

// Official Windows GUID_DEVINTERFACE_WPD ({6ac27878-a6fa-4155-ba85-f98f491d4f33})
inline constexpr GUID kGuidDevInterfaceWpd = {
    0x6ac27878, 0xa6fa, 0x4155, {0xba, 0x85, 0xf9, 0x8f, 0x49, 0x1d, 0x4f, 0x33}
};
// Official Windows GUID_DEVINTERFACE_USB_DEVICE ({A5DCBF10-6530-11D2-901F-00C04FB951ED})
inline constexpr GUID kGuidDevInterfaceUsbDevice = {
    0xa5dcbf10, 0x6530, 0x11d2, {0x90, 0x1f, 0x00, 0xc0, 0x4f, 0xb9, 0x51, 0xed}
};

struct PortableDeviceInfo {
    std::wstring device_id;          // WPD PnP device ID
    std::wstring friendly_name;      // e.g. "Xiaomi 15 Pro"
    std::wstring description;
    std::wstring manufacturer;
    bool is_removable_drive = false; // true if removable drive letter (USB mass storage / SD card)
    std::wstring drive_root;         // e.g. "E:\\" when is_removable_drive == true
};

struct PortableStorageInfo {
    std::wstring storage_name; // e.g. "内部共享存储空间" / "Internal shared storage" / "SD card"
    std::wstring display_name; // friendly label including optional capacity
    uint64_t capacity_bytes = 0;
    uint64_t free_bytes = 0;
    bool read_only = false;
};

struct PortablePathParts {
    bool valid = false;
    bool is_root = false; // true for "mtp://"
    std::wstring device_name;
    std::wstring storage_name;
    std::vector<std::wstring> sub_segments;
};

struct PortableNodeInfo {
    std::wstring object_id;
    std::wstring name;
    std::wstring original_file_name;
    bool is_dir = false;
    uint64_t file_size = 0;
    int64_t modified_time = 0;
};

// Path utilities for portable phone storage ("mtp://...")
bool is_portable_path(const std::wstring& path);
std::wstring normalize_portable_path(const std::wstring& raw);
std::wstring parent_portable_path(const std::wstring& path);
std::wstring join_portable_path(const std::wstring& base, const std::wstring& child);
std::wstring sanitize_portable_segment(const std::wstring& name);
PortablePathParts parse_portable_path(const std::wstring& path);
bool is_same_or_sub_portable_path(const std::wstring& candidate, const std::wstring& base);

// Lifecycle & discovery
void init_portable_devices();
void shutdown_portable_devices();
void invalidate_portable_device_cache(const std::wstring& device_name_or_id = L"");

std::vector<PortableDeviceInfo> list_portable_devices(bool include_removable_drives = true);
std::vector<PortableStorageInfo> list_portable_storages(const std::wstring& device_name_or_id,
                                                        UiLang lang = UiLang::ZhCN);
std::wstring build_portable_display_for_local_path(const std::wstring& path);

// Directory & file operations on phone storage ("mtp://...")
bool portable_directory_exists(const std::wstring& path);
bool portable_create_directory(const std::wstring& path, std::wstring* out_err = nullptr);
Status portable_list_entries(const std::wstring& dir_path,
                             std::vector<DirEntryInfo>& out_entries,
                             UiLang lang = UiLang::ZhCN);

bool portable_stat_node(const std::wstring& path, PortableNodeInfo& out_node);
bool portable_delete_object(const std::wstring& portable_file_path, std::wstring* out_err = nullptr);
bool portable_delete_empty_subdirs(const std::wstring& root_source,
                                   const std::wstring& protected_target,
                                   const std::atomic<bool>* cancel_flag,
                                   size_t& out_removed);

// Streaming transfer helpers (cancellable, safe against partial files on cancel)
bool portable_copy_file_to_local(const std::wstring& src_portable_path,
                                 const std::wstring& dst_local_path,
                                 const std::atomic<bool>* cancel_flag,
                                 bool& out_cancelled,
                                 uint64_t& out_bytes,
                                 std::wstring* out_err = nullptr);

bool portable_copy_local_to_file(const std::wstring& src_local_path,
                                 const std::wstring& dst_portable_path,
                                 int64_t src_mtime_ticks,
                                 const std::atomic<bool>* cancel_flag,
                                 bool& out_cancelled,
                                 uint64_t& out_bytes,
                                 std::wstring* out_err = nullptr);

bool portable_copy_portable_to_portable(const std::wstring& src_portable_path,
                                        const std::wstring& dst_portable_path,
                                        const std::atomic<bool>* cancel_flag,
                                        bool& out_cancelled,
                                        uint64_t& out_bytes,
                                        std::wstring* out_err = nullptr);

// Windows Shell integration (IFileOpenDialog & Windows Explorer)
std::wstring resolve_shell_parsing_to_portable_path(const std::wstring& parsing_path);
bool open_portable_path_in_explorer(const std::wstring& portable_path);

} // namespace fg
