#include "portable_device.hpp"
#include "gather.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <ole2.h>
#include <initguid.h>
#include <portabledevice.h>
#include <portabledeviceapi.h>
#include <portabledevicetypes.h>
#include <shellapi.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <utility>

namespace fg {

namespace {

constexpr const wchar_t* kPortablePrefix = L"mtp://";
constexpr const wchar_t* kGuidThisPcParsing = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";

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

// Fallback CLSIDs / IIDs in case older WinSDK headers omit any (already verified on Windows 10/11 & LLVM-MinGW)
// Note: portabledeviceapi.h & portabledevicetypes.h in LLVM-MinGW already define these CLSIDs.

void ensure_thread_com() {
    thread_local bool attempted = false;
    if (!attempted) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        attempted = true;
    }
}

template <typename T>
class ComPtr {
public:
    ComPtr() noexcept = default;
    explicit ComPtr(T* p) noexcept : ptr_(p) {}
    ~ComPtr() { reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != std::addressof(other)) {
            reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    T* get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

    T** put() noexcept {
        reset();
        return &ptr_;
    }

    T** operator&() noexcept {
        return put();
    }

    void reset(T* p = nullptr) noexcept {
        if (ptr_) {
            ptr_->Release();
        }
        ptr_ = p;
    }

    T* detach() noexcept {
        T* tmp = ptr_;
        ptr_ = nullptr;
        return tmp;
    }

private:
    T* ptr_ = nullptr;
};

std::wstring lower_w(std::wstring s) {
    for (auto& ch : s) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return s;
}

bool iequals(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

bool icontains(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    std::wstring lh = lower_w(hay);
    std::wstring ln = lower_w(needle);
    return lh.find(ln) != std::wstring::npos;
}

bool is_wpd_disconnect_error(HRESULT hr) {
    return hr == HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED) ||
           hr == HRESULT_FROM_WIN32(ERROR_GEN_FAILURE) ||
           hr == HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE) ||
           hr == HRESULT_FROM_WIN32(ERROR_NOT_READY) ||
           hr == E_WPD_DEVICE_NOT_OPEN ||
           hr == E_WPD_DEVICE_IS_HUNG ||
           hr == HRESULT_FROM_WIN32(ERROR_BAD_COMMAND);
}

std::wstring format_wpd_err(const std::wstring& prefix, HRESULT hr) {
    wchar_t buf[64]{};
    swprintf(buf, 64, L"%s (0x%08X)", prefix.c_str(), static_cast<unsigned int>(hr));
    return buf;
}

// Convert Windows DATE (double) -> FILETIME 100-ns ticks (0 on failure)
int64_t ole_date_to_filetime(double d) {
    if (d <= 0.0) return 0;
    SYSTEMTIME st{};
    if (!VariantTimeToSystemTime(d, &st)) return 0;
    FILETIME ft{};
    if (!SystemTimeToFileTime(&st, &ft)) return 0;
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return static_cast<int64_t>(uli.QuadPart);
}

// Convert FILETIME 100-ns ticks -> Windows DATE (double, 0 on failure)
double filetime_to_ole_date(int64_t ticks) {
    if (ticks <= 0) return 0.0;
    ULARGE_INTEGER uli{};
    uli.QuadPart = static_cast<ULONGLONG>(ticks);
    FILETIME ft{};
    ft.dwLowDateTime = uli.LowPart;
    ft.dwHighDateTime = uli.HighPart;
    SYSTEMTIME st{};
    if (!FileTimeToSystemTime(&ft, &st)) return 0.0;
    double d = 0.0;
    if (!SystemTimeToVariantTime(&st, &d)) return 0.0;
    return d;
}

int64_t propvariant_to_filetime(const PROPVARIANT& pv) {
    if (pv.vt == VT_DATE) {
        return ole_date_to_filetime(pv.date);
    }
    if (pv.vt == VT_FILETIME) {
        ULARGE_INTEGER uli{};
        uli.LowPart = pv.filetime.dwLowDateTime;
        uli.HighPart = pv.filetime.dwHighDateTime;
        return static_cast<int64_t>(uli.QuadPart);
    }
    return 0;
}

// Choose best WPD content type for a filename (improves compatibility on Android MTP & iPhone)
GUID content_type_for_filename(const std::wstring& filename) {
    std::wstring ext = to_lower_ascii(get_file_extension_clean(filename));
    if (ext == L"jpg" || ext == L"jpeg" || ext == L"png" || ext == L"gif" ||
        ext == L"bmp" || ext == L"webp" || ext == L"tif" || ext == L"tiff" ||
        ext == L"heic" || ext == L"heif" || ext == L"svg" || ext == L"ico") {
        return WPD_CONTENT_TYPE_IMAGE;
    }
    if (ext == L"mp4" || ext == L"mkv" || ext == L"avi" || ext == L"mov" ||
        ext == L"wmv" || ext == L"flv" || ext == L"webm" || ext == L"m4v" ||
        ext == L"3gp" || ext == L"ts" || ext == L"rmvb") {
        return WPD_CONTENT_TYPE_VIDEO;
    }
    if (ext == L"mp3" || ext == L"wav" || ext == L"flac" || ext == L"aac" ||
        ext == L"ogg" || ext == L"wma" || ext == L"m4a" || ext == L"opus" || ext == L"amr") {
        return WPD_CONTENT_TYPE_AUDIO;
    }
    if (ext == L"pdf" || ext == L"doc" || ext == L"docx" || ext == L"xls" ||
        ext == L"xlsx" || ext == L"ppt" || ext == L"pptx" || ext == L"txt" ||
        ext == L"md" || ext == L"csv" || ext == L"rtf") {
        return WPD_CONTENT_TYPE_DOCUMENT;
    }
    return WPD_CONTENT_TYPE_GENERIC_FILE;
}

bool is_excluded_wpd_volume_id(const std::wstring& device_id) {
    std::wstring low = lower_w(device_id);
    // SWD\WPDBUSENUM\... and USBSTOR#DISK WPD entries are normal drive-letter USB drives
    if (low.find(L"wpdbusenum") != std::wstring::npos) return true;
    if (low.find(L"usbstor#disk") != std::wstring::npos) return true;
    return false;
}

std::wstring query_manager_string(IPortableDeviceManager* mgr,
                                  HRESULT (STDMETHODCALLTYPE IPortableDeviceManager::*fn)(LPCWSTR, WCHAR*, DWORD*),
                                  LPCWSTR dev_id) {
    DWORD len = 0;
    HRESULT hr = (mgr->*fn)(dev_id, nullptr, &len);
    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)) return {};
    if (len == 0) return {};
    std::wstring buf(len, L'\0');
    hr = (mgr->*fn)(dev_id, buf.data(), &len);
    if (FAILED(hr)) return {};
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return buf;
}

// Cached WPD Device Session
struct WpdDeviceSession {
    std::recursive_mutex mtx;
    std::wstring device_id;
    std::wstring friendly_name;
    ComPtr<IPortableDevice> device;
    ComPtr<IPortableDeviceContent> content;
    bool read_only_open = false;
    std::map<std::wstring, std::wstring> path_to_obj_id; // lower(normalized mtp://path) -> WPD object_id
    std::vector<PortableStorageInfo> cached_storages;
    bool storages_loaded = false;

    void close_locked() {
        if (content) content.reset();
        if (device) {
            device->Close();
            device.reset();
        }
        read_only_open = false;
        path_to_obj_id.clear();
        cached_storages.clear();
        storages_loaded = false;
    }

    bool ensure_open_locked(std::wstring* out_err = nullptr) {
        if (device && content) return true;
        close_locked();

        auto try_open = [&](DWORD desired_access) -> HRESULT {
            ComPtr<IPortableDeviceValues> client_info;
            HRESULT hr = CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_IPortableDeviceValues, reinterpret_cast<void**>(client_info.put()));
            if (FAILED(hr) || !client_info) return hr;

            client_info->SetStringValue(WPD_CLIENT_NAME, L"FileGather");
            client_info->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 0);
            client_info->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 2);
            client_info->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 1);
            client_info->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION);
            client_info->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS, desired_access);
            client_info->SetUnsignedIntegerValue(WPD_CLIENT_SHARE_MODE, FILE_SHARE_READ | FILE_SHARE_WRITE);

            ComPtr<IPortableDevice> dev;
            hr = CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IPortableDevice, reinterpret_cast<void**>(dev.put()));
            if (FAILED(hr) || !dev) return hr;

            hr = dev->Open(device_id.c_str(), client_info.get());
            if (FAILED(hr)) return hr;

            ComPtr<IPortableDeviceContent> cnt;
            hr = dev->Content(cnt.put());
            if (FAILED(hr) || !cnt) {
                dev->Close();
                return hr;
            }

            device = std::move(dev);
            content = std::move(cnt);
            read_only_open = (desired_access == GENERIC_READ);
            return S_OK;
        };

        HRESULT hr = try_open(GENERIC_READ | GENERIC_WRITE);
        if (FAILED(hr)) {
            // Retry read-only for iPhone or restricted MTP devices
            HRESULT hr_ro = try_open(GENERIC_READ);
            if (SUCCEEDED(hr_ro)) return true;
            if (out_err) {
                *out_err = format_wpd_err(L"Cannot open portable device", hr);
            }
            return false;
        }
        return true;
    }

    // Enumerate storage volumes (functional objects of category STORAGE)
    bool ensure_storages_loaded_locked(UiLang lang, std::wstring* out_err = nullptr) {
        if (storages_loaded && !cached_storages.empty()) return true;
        if (!ensure_open_locked(out_err)) return false;

        cached_storages.clear();
        path_to_obj_id.clear();

        ComPtr<IEnumPortableDeviceObjectIDs> enum_obj;
        // parent_object_id = nullptr enumerates device functional objects (including storage!)
        HRESULT hr = content->EnumObjects(0, nullptr, nullptr, enum_obj.put());
        if (FAILED(hr) || !enum_obj) {
            if (is_wpd_disconnect_error(hr)) close_locked();
            if (out_err) *out_err = format_wpd_err(L"Cannot enumerate phone storages", hr);
            return false;
        }

        ComPtr<IPortableDeviceProperties> props;
        hr = content->Properties(props.put());
        if (FAILED(hr) || !props) {
            if (out_err) *out_err = format_wpd_err(L"Cannot query phone properties", hr);
            return false;
        }

        ComPtr<IPortableDeviceKeyCollection> keys;
        hr = CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER,
                              IID_IPortableDeviceKeyCollection, reinterpret_cast<void**>(keys.put()));
        if (SUCCEEDED(hr) && keys) {
            keys->Add(WPD_FUNCTIONAL_OBJECT_CATEGORY);
            keys->Add(WPD_OBJECT_CONTENT_TYPE);
            keys->Add(WPD_OBJECT_NAME);
            keys->Add(WPD_STORAGE_DESCRIPTION);
            keys->Add(WPD_STORAGE_CAPACITY);
            keys->Add(WPD_STORAGE_FREE_SPACE_IN_BYTES);
            keys->Add(WPD_STORAGE_ACCESS_CAPABILITY);
        }

        const UiLang ui_lang = lang;
        LPWSTR ids[32]{};
        ULONG fetched = 0;
        while (true) {
            hr = enum_obj->Next(32, ids, &fetched);
            if (FAILED(hr)) {
                if (is_wpd_disconnect_error(hr)) close_locked();
                break;
            }
            if (fetched == 0) break;
            for (ULONG i = 0; i < fetched; ++i) {
                LPWSTR obj_id = ids[i];
                if (!obj_id) continue;
                std::wstring obj_id_s(obj_id);
                CoTaskMemFree(obj_id);
                ids[i] = nullptr;

                ComPtr<IPortableDeviceValues> vals;
                if (FAILED(props->GetValues(obj_id_s.c_str(), keys.get(), vals.put())) || !vals) continue;

                GUID cat{};
                bool is_storage = false;
                if (SUCCEEDED(vals->GetGuidValue(WPD_FUNCTIONAL_OBJECT_CATEGORY, &cat)) &&
                    IsEqualGUID(cat, WPD_FUNCTIONAL_CATEGORY_STORAGE)) {
                    is_storage = true;
                } else {
                    LPWSTR wdesc_chk = nullptr;
                    bool has_desc = SUCCEEDED(vals->GetStringValue(WPD_STORAGE_DESCRIPTION, &wdesc_chk)) && wdesc_chk && *wdesc_chk;
                    if (wdesc_chk) CoTaskMemFree(wdesc_chk);
                    ULONGLONG cap_chk = 0;
                    bool has_cap = SUCCEEDED(vals->GetUnsignedLargeIntegerValue(WPD_STORAGE_CAPACITY, &cap_chk)) && cap_chk > 0;
                    if (has_desc || has_cap) is_storage = true;
                }
                if (!is_storage) continue;

                LPWSTR wname = nullptr;
                std::wstring sname;
                if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_NAME, &wname)) && wname) {
                    sname = wname;
                    CoTaskMemFree(wname);
                }
                if (sname.empty()) {
                    LPWSTR wdesc = nullptr;
                    if (SUCCEEDED(vals->GetStringValue(WPD_STORAGE_DESCRIPTION, &wdesc)) && wdesc) {
                        sname = wdesc;
                        CoTaskMemFree(wdesc);
                    }
                }
                if (sname.empty()) {
                    sname = tr4(ui_lang, L"手机存储", L"手機儲存空間", L"Internal Storage", L"Память телефона");
                }

                PortableStorageInfo info;
                info.storage_name = sname;
                ULONGLONG cap = 0, fr = 0;
                if (SUCCEEDED(vals->GetUnsignedLargeIntegerValue(WPD_STORAGE_CAPACITY, &cap))) {
                    info.capacity_bytes = static_cast<uint64_t>(cap);
                }
                if (SUCCEEDED(vals->GetUnsignedLargeIntegerValue(WPD_STORAGE_FREE_SPACE_IN_BYTES, &fr))) {
                    info.free_bytes = static_cast<uint64_t>(fr);
                }
                ULONG access_cap = WPD_STORAGE_ACCESS_CAPABILITY_READWRITE;
                if (SUCCEEDED(vals->GetUnsignedIntegerValue(WPD_STORAGE_ACCESS_CAPABILITY, &access_cap))) {
                    info.read_only = (access_cap == WPD_STORAGE_ACCESS_CAPABILITY_READ_ONLY_WITHOUT_OBJECT_DELETION);
                }
                if (info.capacity_bytes > 0 && info.free_bytes > 0) {
                    info.display_name = info.storage_name + L" (" +
                        format_size_human(info.free_bytes) + L" / " +
                        format_size_human(info.capacity_bytes) + L")";
                } else {
                    info.display_name = info.storage_name;
                }
                cached_storages.push_back(std::move(info));

                std::wstring st_path = join_portable_path(
                    std::wstring(kPortablePrefix) + sanitize_portable_segment(friendly_name),
                    sanitize_portable_segment(sname));
                path_to_obj_id[lower_w(st_path)] = obj_id_s;
            }
        }

        // Fallback for iPhone / MTP drivers that expose storage folders directly under WPD_DEVICE_OBJECT_ID
        if (cached_storages.empty() && device && content) {
            ComPtr<IEnumPortableDeviceObjectIDs> fb_enum;
            if (SUCCEEDED(content->EnumObjects(0, WPD_DEVICE_OBJECT_ID, nullptr, fb_enum.put())) && fb_enum) {
                LPWSTR fb_ids[8]{};
                ULONG fb_cnt = 0;
                if (SUCCEEDED(fb_enum->Next(8, fb_ids, &fb_cnt)) && fb_cnt > 0) {
                    std::wstring child_root_id = WPD_DEVICE_OBJECT_ID;
                    std::wstring child_root_name = tr4(ui_lang, L"手机存储", L"手機儲存空間", L"Phone Storage", L"Память телефона");
                    bool found_named_storage_folder = false;

                    // If there is a single storage folder child (e.g. iPhone "Internal Storage"), bind directly to its object ID
                    if (fb_cnt == 1 && fb_ids[0] && props) {
                        ComPtr<IPortableDeviceKeyCollection> ckeys;
                        if (SUCCEEDED(CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER,
                                                        IID_IPortableDeviceKeyCollection, reinterpret_cast<void**>(ckeys.put()))) && ckeys) {
                            ckeys->Add(WPD_OBJECT_NAME);
                            ckeys->Add(WPD_OBJECT_CONTENT_TYPE);
                            ComPtr<IPortableDeviceValues> cvals;
                            if (SUCCEEDED(props->GetValues(fb_ids[0], ckeys.get(), cvals.put())) && cvals) {
                                GUID ctype{};
                                bool is_folder = SUCCEEDED(cvals->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &ctype)) &&
                                                 IsEqualGUID(ctype, WPD_CONTENT_TYPE_FOLDER);
                                LPWSTR cn = nullptr;
                                if (SUCCEEDED(cvals->GetStringValue(WPD_OBJECT_NAME, &cn)) && cn) {
                                    std::wstring cn_s(cn);
                                    CoTaskMemFree(cn);
                                    if (is_folder && !cn_s.empty() && !iequals(cn_s, L"DCIM") && !iequals(cn_s, L"Pictures")) {
                                        child_root_id = fb_ids[0];
                                        child_root_name = cn_s;
                                        found_named_storage_folder = true;
                                    }
                                }
                            }
                        }
                    }
                    for (ULONG i = 0; i < fb_cnt; ++i) {
                        if (fb_ids[i]) CoTaskMemFree(fb_ids[i]);
                    }

                    PortableStorageInfo info;
                    info.storage_name = child_root_name;
                    info.display_name = child_root_name;
                    cached_storages.push_back(std::move(info));
                    std::wstring st_path = join_portable_path(
                        std::wstring(kPortablePrefix) + sanitize_portable_segment(friendly_name),
                        sanitize_portable_segment(cached_storages[0].storage_name));
                    path_to_obj_id[lower_w(st_path)] = child_root_id;
                    if (found_named_storage_folder && !child_root_id.empty() && child_root_id != WPD_DEVICE_OBJECT_ID) {
                        // Note: child_root_id string was copied before CoTaskMemFree
                    }
                }
            }
        }

        storages_loaded = !cached_storages.empty();
        return storages_loaded;
    }

    // Resolve any portable path (mtp://Phone/Storage/sub1/sub2) to its WPD object_id
    bool resolve_path_to_object_id_locked(const std::wstring& portable_path,
                                          UiLang lang,
                                          std::wstring& out_obj_id,
                                          std::wstring* out_err = nullptr) {
        if (!ensure_storages_loaded_locked(lang, out_err)) return false;

        std::wstring norm = normalize_portable_path(portable_path);
        std::wstring key = lower_w(norm);
        auto cit = path_to_obj_id.find(key);
        if (cit != path_to_obj_id.end()) {
            out_obj_id = cit->second;
            return true;
        }

        PortablePathParts parts = parse_portable_path(norm);
        if (!parts.valid || parts.storage_name.empty()) {
            if (out_err) *out_err = L"Storage name required";
            return false;
        }

        std::wstring dev_base = std::wstring(kPortablePrefix) + sanitize_portable_segment(friendly_name);

        // Find matching storage
        std::wstring cur_path;
        std::wstring cur_obj_id;
        size_t seg_idx = 0;

        bool matched_storage = false;
        for (const auto& st : cached_storages) {
            if (iequals(st.storage_name, parts.storage_name) ||
                iequals(sanitize_portable_segment(st.storage_name), parts.storage_name)) {
                cur_path = join_portable_path(dev_base, sanitize_portable_segment(st.storage_name));
                auto it = path_to_obj_id.find(lower_w(cur_path));
                if (it != path_to_obj_id.end()) {
                    cur_obj_id = it->second;
                    matched_storage = true;
                    break;
                }
            }
        }

        if (!matched_storage) {
            // Friendly fallback: if phone has exactly 1 storage, allow omitting storage_name
            // (e.g. mtp://Xiaomi 15 Pro/DCIM resolves inside 内部共享存储空间!)
            if (cached_storages.size() == 1) {
                const auto& sole = cached_storages[0];
                cur_path = join_portable_path(dev_base, sanitize_portable_segment(sole.storage_name));
                auto it = path_to_obj_id.find(lower_w(cur_path));
                if (it != path_to_obj_id.end()) {
                    cur_obj_id = it->second;
                    matched_storage = true;
                    seg_idx = static_cast<size_t>(-1); // marker: prepend parts.storage_name
                }
            }
            if (!matched_storage) {
                if (out_err) *out_err = L"Phone storage volume not found";
                return false;
            }
        }

        // Build full segment list to descend
        std::vector<std::wstring> descend_segs;
        if (seg_idx == static_cast<size_t>(-1)) {
            descend_segs.push_back(parts.storage_name);
            for (const auto& s : parts.sub_segments) descend_segs.push_back(s);
        } else {
            descend_segs = parts.sub_segments;
        }

        ComPtr<IPortableDeviceProperties> props;
        HRESULT hr = content->Properties(props.put());
        if (FAILED(hr) || !props) {
            if (out_err) *out_err = format_wpd_err(L"Cannot read device properties", hr);
            return false;
        }

        ComPtr<IPortableDeviceKeyCollection> keys;
        CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER,
                         IID_IPortableDeviceKeyCollection, reinterpret_cast<void**>(keys.put()));
        if (keys) {
            keys->Add(WPD_OBJECT_NAME);
            keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME);
            keys->Add(WPD_OBJECT_CONTENT_TYPE);
        }

        for (const auto& seg : descend_segs) {
            std::wstring next_path = join_portable_path(cur_path, seg);
            auto cached_it = path_to_obj_id.find(lower_w(next_path));
            if (cached_it != path_to_obj_id.end()) {
                cur_path = next_path;
                cur_obj_id = cached_it->second;
                continue;
            }

            ComPtr<IEnumPortableDeviceObjectIDs> enum_obj;
            hr = content->EnumObjects(0, cur_obj_id.c_str(), nullptr, enum_obj.put());
            if (FAILED(hr) || !enum_obj) {
                if (is_wpd_disconnect_error(hr)) close_locked();
                if (out_err) *out_err = format_wpd_err(L"Cannot enumerate folder on phone", hr);
                return false;
            }

            bool found_child = false;
            LPWSTR ids[64]{};
            ULONG fetched = 0;
            while (!found_child) {
                hr = enum_obj->Next(64, ids, &fetched);
                if (FAILED(hr)) {
                    if (is_wpd_disconnect_error(hr)) close_locked();
                    break;
                }
                if (fetched == 0) break;
                for (ULONG i = 0; i < fetched; ++i) {
                    LPWSTR cid = ids[i];
                    if (!cid) continue;
                    std::wstring cid_s(cid);
                    CoTaskMemFree(cid);
                    ids[i] = nullptr;

                    ComPtr<IPortableDeviceValues> vals;
                    if (FAILED(props->GetValues(cid_s.c_str(), keys.get(), vals.put())) || !vals) continue;

                    GUID ctype{};
                    if (FAILED(vals->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &ctype)) ||
                        !IsEqualGUID(ctype, WPD_CONTENT_TYPE_FOLDER)) {
                        continue;
                    }

                    LPWSTR wn = nullptr, won = nullptr;
                    std::wstring name, orig;
                    if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_NAME, &wn)) && wn) {
                        name = wn;
                        CoTaskMemFree(wn);
                    }
                    if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, &won)) && won) {
                        orig = won;
                        CoTaskMemFree(won);
                    }
                    if (iequals(name, seg) || iequals(orig, seg) ||
                        iequals(sanitize_portable_segment(name), seg) ||
                        iequals(sanitize_portable_segment(orig), seg)) {
                        cur_path = next_path;
                        cur_obj_id = cid_s;
                        path_to_obj_id[lower_w(next_path)] = cur_obj_id;
                        found_child = true;
                        break;
                    }
                }
            }

            if (!found_child) {
                if (out_err) *out_err = L"Folder not found on phone: " + seg;
                return false;
            }
        }

        path_to_obj_id[key] = cur_obj_id;
        out_obj_id = cur_obj_id;
        return true;
    }
};

struct SessionRegistry {
    std::mutex mtx;
    std::map<std::wstring, std::shared_ptr<WpdDeviceSession>> by_device_id;
};

SessionRegistry& session_registry() {
    static SessionRegistry reg;
    return reg;
}

bool find_wpd_device_by_name_or_id(const std::wstring& query,
                                   PortableDeviceInfo& out_dev,
                                   std::wstring* out_err = nullptr) {
    auto devs = list_portable_devices(false);
    if (devs.empty()) {
        if (out_err) *out_err = L"No portable phone device connected";
        return false;
    }

    // 1. Exact device_id match
    for (const auto& d : devs) {
        if (iequals(d.device_id, query)) {
            out_dev = d;
            return true;
        }
    }
    // 2. Exact friendly_name match (raw or sanitized)
    for (const auto& d : devs) {
        if (iequals(d.friendly_name, query) ||
            iequals(sanitize_portable_segment(d.friendly_name), query)) {
            out_dev = d;
            return true;
        }
    }
    // 3. Partial friendly_name match (helpful if user typed "Xiaomi 15 Pro" vs "Xiaomi 15 Pro (MTP)")
    for (const auto& d : devs) {
        if (icontains(d.friendly_name, query) || icontains(query, d.friendly_name)) {
            out_dev = d;
            return true;
        }
    }
    if (out_err) *out_err = L"Phone device not connected: " + query;
    return false;
}

std::shared_ptr<WpdDeviceSession> acquire_session_by_device_name(const std::wstring& device_name_or_id,
                                                                 std::wstring* out_err = nullptr) {
    PortableDeviceInfo dev_info;
    if (!find_wpd_device_by_name_or_id(device_name_or_id, dev_info, out_err)) {
        return nullptr;
    }

    auto& reg = session_registry();
    std::lock_guard<std::mutex> lk(reg.mtx);
    std::wstring key = lower_w(dev_info.device_id);
    auto it = reg.by_device_id.find(key);
    if (it != reg.by_device_id.end() && it->second) {
        return it->second;
    }
    auto sess = std::make_shared<WpdDeviceSession>();
    sess->device_id = dev_info.device_id;
    sess->friendly_name = dev_info.friendly_name;
    reg.by_device_id[key] = sess;
    return sess;
}

bool get_session_and_object_id(const std::wstring& portable_path,
                               std::shared_ptr<WpdDeviceSession>& out_sess,
                               std::wstring& out_obj_id,
                               UiLang lang,
                               std::wstring* out_err = nullptr) {
    PortablePathParts parts = parse_portable_path(portable_path);
    if (!parts.valid || parts.is_root || parts.device_name.empty()) {
        if (out_err) *out_err = L"Invalid portable storage path";
        return false;
    }
    out_sess = acquire_session_by_device_name(parts.device_name, out_err);
    if (!out_sess) return false;
    std::lock_guard<std::recursive_mutex> lk(out_sess->mtx);
    return out_sess->resolve_path_to_object_id_locked(portable_path, lang, out_obj_id, out_err);
}

bool list_children_raw_locked(WpdDeviceSession& sess,
                              const std::wstring& dir_portable_path,
                              const std::wstring& parent_obj_id,
                              std::vector<DirEntryInfo>& out_entries,
                              UiLang lang,
                              std::wstring* out_err = nullptr) {
    const UiLang ui_lang = lang;
    ComPtr<IEnumPortableDeviceObjectIDs> enum_obj;
    HRESULT hr = sess.content->EnumObjects(0, parent_obj_id.c_str(), nullptr, enum_obj.put());
    if (FAILED(hr) || !enum_obj) {
        if (is_wpd_disconnect_error(hr)) sess.close_locked();
        if (out_err) *out_err = format_wpd_err(L"Cannot list phone folder", hr);
        return false;
    }

    ComPtr<IPortableDeviceProperties> props;
    hr = sess.content->Properties(props.put());
    if (FAILED(hr) || !props) {
        if (out_err) *out_err = format_wpd_err(L"Cannot query phone properties", hr);
        return false;
    }

    ComPtr<IPortableDeviceKeyCollection> keys;
    CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER,
                     IID_IPortableDeviceKeyCollection, reinterpret_cast<void**>(keys.put()));
    if (keys) {
        keys->Add(WPD_OBJECT_NAME);
        keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME);
        keys->Add(WPD_OBJECT_CONTENT_TYPE);
        keys->Add(WPD_OBJECT_SIZE);
        keys->Add(WPD_OBJECT_DATE_MODIFIED);
    }

    out_entries.clear();
    LPWSTR ids[64]{};
    ULONG fetched = 0;
    while (true) {
        hr = enum_obj->Next(64, ids, &fetched);
        if (FAILED(hr)) {
            if (is_wpd_disconnect_error(hr)) sess.close_locked();
            if (out_err) *out_err = format_wpd_err(L"Phone read error", hr);
            return false;
        }
        if (fetched == 0) break;

        for (ULONG i = 0; i < fetched; ++i) {
            LPWSTR raw_id = ids[i];
            if (!raw_id) continue;
            std::wstring obj_id(raw_id);
            CoTaskMemFree(raw_id);
            ids[i] = nullptr;

            ComPtr<IPortableDeviceValues> vals;
            if (FAILED(props->GetValues(obj_id.c_str(), keys.get(), vals.put())) || !vals) continue;

            GUID ctype{};
            if (FAILED(vals->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &ctype))) continue;
            if (IsEqualGUID(ctype, WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT)) continue;

            bool is_dir = IsEqualGUID(ctype, WPD_CONTENT_TYPE_FOLDER);

            LPWSTR wn = nullptr, won = nullptr;
            std::wstring name, orig;
            if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_NAME, &wn)) && wn) {
                name = wn;
                CoTaskMemFree(wn);
            }
            if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, &won)) && won) {
                orig = won;
                CoTaskMemFree(won);
            }

            std::wstring display_name = is_dir
                ? (!name.empty() ? name : orig)
                : (!orig.empty() ? orig : name);
            if (display_name.empty()) continue;

            DirEntryInfo info;
            info.name = display_name;
            info.full_path = join_portable_path(dir_portable_path, sanitize_portable_segment(display_name));
            info.is_dir = is_dir;

            int64_t mtime = 0;
            PROPVARIANT pv_date{};
            PropVariantInit(&pv_date);
            if (SUCCEEDED(vals->GetValue(WPD_OBJECT_DATE_MODIFIED, &pv_date))) {
                mtime = propvariant_to_filetime(pv_date);
                PropVariantClear(&pv_date);
            }
            info.modified_time = mtime;
            info.modified_str = mtime > 0 ? format_filetime_local(mtime) : L"";

            if (is_dir) {
                info.size_str = L"<DIR>";
                info.type_str = tr4(ui_lang, L"文件夹", L"資料夾", L"Folder", L"Папка");
            } else {
                ULONGLONG sz = 0;
                vals->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &sz);
                info.file_size = static_cast<uint64_t>(sz);
                info.size_str = format_size_human(info.file_size);
                info.ext_clean = get_file_extension_clean(display_name);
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
                    if (info.ext_clean.empty()) {
                        info.type_str = file_word;
                    } else {
                        std::wstring up = to_lower_ascii(info.ext_clean);
                        for (auto& ch : up) {
                            if (ch >= L'a' && ch <= L'z') ch = static_cast<wchar_t>(ch - L'a' + L'A');
                        }
                        info.type_str = up + L" " + file_word;
                    }
                }
            }
            out_entries.push_back(std::move(info));
        }
    }

    std::sort(out_entries.begin(), out_entries.end(), [](const DirEntryInfo& a, const DirEntryInfo& b) {
        if (a.is_dir != b.is_dir) return a.is_dir && !b.is_dir;
        return CompareStringOrdinal(a.name.c_str(), static_cast<int>(a.name.size()),
                                    b.name.c_str(), static_cast<int>(b.name.size()), TRUE) == CSTR_LESS_THAN;
    });
    return true;
}

bool find_child_object_by_name_locked(WpdDeviceSession& sess,
                                      const std::wstring& parent_obj_id,
                                      const std::wstring& target_name,
                                      UiLang lang,
                                      PortableNodeInfo& out_info,
                                      bool* out_enum_ok = nullptr) {
    std::vector<DirEntryInfo> children;
    std::wstring err;
    if (!list_children_raw_locked(sess, L"mtp://x", parent_obj_id, children, lang, &err)) {
        if (out_enum_ok) *out_enum_ok = false;
        return false;
    }
    if (out_enum_ok) *out_enum_ok = true;

    ComPtr<IEnumPortableDeviceObjectIDs> enum_obj;
    if (FAILED(sess.content->EnumObjects(0, parent_obj_id.c_str(), nullptr, enum_obj.put())) || !enum_obj) {
        return false;
    }
    ComPtr<IPortableDeviceProperties> props;
    if (FAILED(sess.content->Properties(props.put())) || !props) return false;

    ComPtr<IPortableDeviceKeyCollection> keys;
    CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER,
                     IID_IPortableDeviceKeyCollection, reinterpret_cast<void**>(keys.put()));
    if (keys) {
        keys->Add(WPD_OBJECT_NAME);
        keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME);
        keys->Add(WPD_OBJECT_CONTENT_TYPE);
        keys->Add(WPD_OBJECT_SIZE);
        keys->Add(WPD_OBJECT_DATE_MODIFIED);
    }

    LPWSTR ids[64]{};
    ULONG fetched = 0;
    while (true) {
        HRESULT hr = enum_obj->Next(64, ids, &fetched);
        if (FAILED(hr) || fetched == 0) break;
        for (ULONG i = 0; i < fetched; ++i) {
            LPWSTR raw_id = ids[i];
            if (!raw_id) continue;
            std::wstring obj_id(raw_id);
            CoTaskMemFree(raw_id);
            ids[i] = nullptr;

            ComPtr<IPortableDeviceValues> vals;
            if (FAILED(props->GetValues(obj_id.c_str(), keys.get(), vals.put())) || !vals) continue;

            GUID ctype{};
            if (FAILED(vals->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &ctype))) continue;
            bool is_dir = IsEqualGUID(ctype, WPD_CONTENT_TYPE_FOLDER);

            LPWSTR wn = nullptr, won = nullptr;
            std::wstring name, orig;
            if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_NAME, &wn)) && wn) {
                name = wn; CoTaskMemFree(wn);
            }
            if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, &won)) && won) {
                orig = won; CoTaskMemFree(won);
            }
            std::wstring disp = is_dir ? (!name.empty() ? name : orig) : (!orig.empty() ? orig : name);
            if (iequals(disp, target_name) ||
                iequals(name, target_name) ||
                iequals(orig, target_name) ||
                iequals(sanitize_portable_segment(disp), target_name)) {
                out_info.object_id = obj_id;
                out_info.name = disp;
                out_info.original_file_name = orig;
                out_info.is_dir = is_dir;
                ULONGLONG sz = 0;
                vals->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &sz);
                out_info.file_size = static_cast<uint64_t>(sz);
                PROPVARIANT pv_date{};
                PropVariantInit(&pv_date);
                if (SUCCEEDED(vals->GetValue(WPD_OBJECT_DATE_MODIFIED, &pv_date))) {
                    out_info.modified_time = propvariant_to_filetime(pv_date);
                    PropVariantClear(&pv_date);
                }
                return true;
            }
        }
    }
    return false;
}

bool create_folder_object_locked(WpdDeviceSession& sess,
                                 const std::wstring& parent_obj_id,
                                 const std::wstring& folder_name,
                                 std::wstring& out_new_obj_id,
                                 std::wstring* out_err) {
    ComPtr<IPortableDeviceValues> vals;
    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IPortableDeviceValues, reinterpret_cast<void**>(vals.put()));
    if (FAILED(hr) || !vals) {
        if (out_err) *out_err = format_wpd_err(L"Cannot create WPD values", hr);
        return false;
    }

    vals->SetStringValue(WPD_OBJECT_PARENT_ID, parent_obj_id.c_str());
    vals->SetStringValue(WPD_OBJECT_NAME, folder_name.c_str());
    vals->SetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, folder_name.c_str());
    vals->SetGuidValue(WPD_OBJECT_FORMAT, WPD_OBJECT_FORMAT_PROPERTIES_ONLY);
    vals->SetGuidValue(WPD_OBJECT_CONTENT_TYPE, WPD_CONTENT_TYPE_FOLDER);

    LPWSTR new_id = nullptr;
    hr = sess.content->CreateObjectWithPropertiesOnly(vals.get(), &new_id);
    if (FAILED(hr) && !is_wpd_disconnect_error(hr)) {
        // Fallback for iOS / MTP firmware that rejects WPD_OBJECT_ORIGINAL_FILE_NAME on folders
        ComPtr<IPortableDeviceValues> vals2;
        if (SUCCEEDED(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_IPortableDeviceValues, reinterpret_cast<void**>(vals2.put()))) && vals2) {
            vals2->SetStringValue(WPD_OBJECT_PARENT_ID, parent_obj_id.c_str());
            vals2->SetStringValue(WPD_OBJECT_NAME, folder_name.c_str());
            vals2->SetGuidValue(WPD_OBJECT_FORMAT, WPD_OBJECT_FORMAT_PROPERTIES_ONLY);
            vals2->SetGuidValue(WPD_OBJECT_CONTENT_TYPE, WPD_CONTENT_TYPE_FOLDER);
            new_id = nullptr;
            hr = sess.content->CreateObjectWithPropertiesOnly(vals2.get(), &new_id);
        }
    }
    if (FAILED(hr)) {
        if (is_wpd_disconnect_error(hr)) sess.close_locked();
        if (out_err) *out_err = format_wpd_err(L"Cannot create folder on phone", hr);
        return false;
    }
    if (new_id) {
        out_new_obj_id = new_id;
        CoTaskMemFree(new_id);
    }
    return true;
}

bool write_stream_from_local_file(const std::wstring& local_path,
                                  IStream* dst_stream,
                                  DWORD opt_buf,
                                  const std::atomic<bool>* cancel_flag,
                                  bool& out_cancelled,
                                  uint64_t& out_bytes,
                                  std::wstring* out_err) {
    out_cancelled = false;
    out_bytes = 0;

    std::wstring ext_path = local_path;
    if (ext_path.rfind(L"\\\\?\\", 0) != 0 && ext_path.size() >= MAX_PATH) {
        if (ext_path.rfind(L"\\\\", 0) != 0) ext_path = L"\\\\?\\" + ext_path;
    }
    HANDLE hFile = CreateFileW(ext_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (out_err) *out_err = L"Cannot open source file (error " + std::to_wstring(err) + L")";
        return false;
    }

    const DWORD chunk_sz = std::clamp<DWORD>(opt_buf ? opt_buf : (256 * 1024), 64 * 1024, 2 * 1024 * 1024);
    std::vector<BYTE> buf(chunk_sz);

    while (true) {
        if (cancel_flag && cancel_flag->load()) {
            CloseHandle(hFile);
            dst_stream->Revert();
            out_cancelled = true;
            return false;
        }
        DWORD rd = 0;
        if (!ReadFile(hFile, buf.data(), chunk_sz, &rd, nullptr)) {
            DWORD err = GetLastError();
            CloseHandle(hFile);
            dst_stream->Revert();
            if (out_err) *out_err = L"Failed reading local file (error " + std::to_wstring(err) + L")";
            return false;
        }
        if (rd == 0) break;

        ULONG written = 0;
        HRESULT hr = dst_stream->Write(buf.data(), rd, &written);
        if (FAILED(hr) || written != rd) {
            CloseHandle(hFile);
            dst_stream->Revert();
            if (out_err) *out_err = format_wpd_err(L"Failed writing to phone storage", hr);
            return false;
        }
        out_bytes += written;
    }

    CloseHandle(hFile);
    HRESULT hr = dst_stream->Commit(STGC_DEFAULT);
    if (FAILED(hr)) {
        if (out_err) *out_err = format_wpd_err(L"Failed committing file to phone storage", hr);
        return false;
    }
    return true;
}

bool write_stream_from_portable_stream(IStream* src_stream,
                                       DWORD src_opt_buf,
                                       IStream* dst_stream,
                                       DWORD dst_opt_buf,
                                       const std::atomic<bool>* cancel_flag,
                                       bool& out_cancelled,
                                       uint64_t& out_bytes,
                                       std::wstring* out_err) {
    out_cancelled = false;
    out_bytes = 0;

    const DWORD opt = std::max<DWORD>(src_opt_buf, dst_opt_buf);
    const DWORD chunk_sz = std::clamp<DWORD>(opt ? opt : (256 * 1024), 64 * 1024, 2 * 1024 * 1024);
    std::vector<BYTE> buf(chunk_sz);

    while (true) {
        if (cancel_flag && cancel_flag->load()) {
            dst_stream->Revert();
            out_cancelled = true;
            return false;
        }
        ULONG rd = 0;
        HRESULT hr = src_stream->Read(buf.data(), chunk_sz, &rd);
        if (FAILED(hr)) {
            dst_stream->Revert();
            if (out_err) *out_err = format_wpd_err(L"Failed reading from phone storage", hr);
            return false;
        }
        if (rd == 0) break;

        ULONG written = 0;
        hr = dst_stream->Write(buf.data(), rd, &written);
        if (FAILED(hr) || written != rd) {
            dst_stream->Revert();
            if (out_err) *out_err = format_wpd_err(L"Failed writing to target phone storage", hr);
            return false;
        }
        out_bytes += written;
    }

    HRESULT hr = dst_stream->Commit(STGC_DEFAULT);
    if (FAILED(hr)) {
        if (out_err) *out_err = format_wpd_err(L"Failed committing file to target phone storage", hr);
        return false;
    }
    return true;
}

bool write_local_file_from_portable_stream(IStream* src_stream,
                                           DWORD src_opt_buf,
                                           const std::wstring& dst_local_path,
                                           int64_t src_mtime_ticks,
                                           const std::atomic<bool>* cancel_flag,
                                           bool& out_cancelled,
                                           uint64_t& out_bytes,
                                           std::wstring* out_err) {
    out_cancelled = false;
    out_bytes = 0;

    std::wstring ext_dst = dst_local_path;
    if (ext_dst.rfind(L"\\\\?\\", 0) != 0 && ext_dst.size() >= MAX_PATH) {
        if (ext_dst.rfind(L"\\\\", 0) != 0) ext_dst = L"\\\\?\\" + ext_dst;
    }
    HANDLE hFile = CreateFileW(ext_dst.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (out_err) *out_err = L"Cannot create local target file (error " + std::to_wstring(err) + L")";
        return false;
    }

    const DWORD chunk_sz = std::clamp<DWORD>(src_opt_buf ? src_opt_buf : (256 * 1024), 64 * 1024, 2 * 1024 * 1024);
    std::vector<BYTE> buf(chunk_sz);
    bool ok = true;

    while (true) {
        if (cancel_flag && cancel_flag->load()) {
            out_cancelled = true;
            ok = false;
            break;
        }
        ULONG rd = 0;
        HRESULT hr = src_stream->Read(buf.data(), chunk_sz, &rd);
        if (FAILED(hr)) {
            if (out_err) *out_err = format_wpd_err(L"Failed reading from phone storage", hr);
            ok = false;
            break;
        }
        if (rd == 0) break;

        DWORD written = 0;
        if (!WriteFile(hFile, buf.data(), rd, &written, nullptr) || written != rd) {
            DWORD err = GetLastError();
            if (out_err) *out_err = L"Failed writing local file (error " + std::to_wstring(err) + L")";
            ok = false;
            break;
        }
        out_bytes += written;
    }

    if (ok && src_mtime_ticks > 0) {
        ULARGE_INTEGER uli{};
        uli.QuadPart = static_cast<ULONGLONG>(src_mtime_ticks);
        FILETIME ft{};
        ft.dwLowDateTime = uli.LowPart;
        ft.dwHighDateTime = uli.HighPart;
        SetFileTime(hFile, nullptr, nullptr, &ft);
    }

    CloseHandle(hFile);
    if (!ok) {
        DeleteFileW(ext_dst.c_str());
        return false;
    }
    return true;
}

bool create_file_write_stream_locked(WpdDeviceSession& sess,
                                     const std::wstring& parent_obj_id,
                                     const std::wstring& filename,
                                     uint64_t file_size,
                                     int64_t mtime_ticks,
                                     ComPtr<IStream>& out_stream,
                                     DWORD& out_opt_buf,
                                     std::wstring* out_err) {
    GUID primary_type = content_type_for_filename(filename);
    GUID types_to_try[2] = { primary_type, WPD_CONTENT_TYPE_GENERIC_FILE };
    int try_cnt = IsEqualGUID(primary_type, WPD_CONTENT_TYPE_GENERIC_FILE) ? 1 : 2;

    HRESULT last_hr = E_FAIL;
    for (int t = 0; t < try_cnt; ++t) {
        // First try with mtime (when available); if MTP firmware rejects DATE_MODIFIED, retry without it
        int mtime_modes = (mtime_ticks > 0) ? 2 : 1;
        for (int m = 0; m < mtime_modes; ++m) {
            ComPtr<IPortableDeviceValues> vals;
            HRESULT hr = CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_IPortableDeviceValues, reinterpret_cast<void**>(vals.put()));
            if (FAILED(hr) || !vals) {
                if (out_err) *out_err = format_wpd_err(L"Cannot create WPD property values", hr);
                return false;
            }

            vals->SetStringValue(WPD_OBJECT_PARENT_ID, parent_obj_id.c_str());
            vals->SetStringValue(WPD_OBJECT_NAME, filename.c_str());
            vals->SetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, filename.c_str());
            vals->SetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, static_cast<ULONGLONG>(file_size));
            vals->SetGuidValue(WPD_OBJECT_FORMAT, WPD_OBJECT_FORMAT_UNSPECIFIED);
            vals->SetGuidValue(WPD_OBJECT_CONTENT_TYPE, types_to_try[t]);
            if (mtime_ticks > 0 && m == 0) {
                double d = filetime_to_ole_date(mtime_ticks);
                if (d > 0.0) {
                    PROPVARIANT pv{};
                    PropVariantInit(&pv);
                    pv.vt = VT_DATE;
                    pv.date = d;
                    vals->SetValue(WPD_OBJECT_DATE_MODIFIED, &pv);
                }
            }

            IStream* raw_stream = nullptr;
            DWORD opt_buf = 0;
            LPWSTR cookie = nullptr;
            hr = sess.content->CreateObjectWithPropertiesAndData(vals.get(), &raw_stream, &opt_buf, &cookie);
            if (cookie) CoTaskMemFree(cookie);
            if (SUCCEEDED(hr) && raw_stream) {
                out_stream.reset(raw_stream);
                out_opt_buf = opt_buf;
                return true;
            }
            last_hr = hr;
            if (is_wpd_disconnect_error(hr)) {
                t = try_cnt;
                break;
            }
        }
    }

    if (is_wpd_disconnect_error(last_hr)) sess.close_locked();
    if (out_err) *out_err = format_wpd_err(L"Cannot create file on phone storage", last_hr);
    return false;
}

std::wstring get_shell_display(IShellItem* item, SIGDN sigdn) {
    PWSTR p = nullptr;
    std::wstring out;
    if (item && SUCCEEDED(item->GetDisplayName(sigdn, &p)) && p) {
        out = p;
        CoTaskMemFree(p);
    }
    return out;
}

} // namespace

// ============================================================
// Portable Path Utilities
// ============================================================

bool is_portable_path(const std::wstring& path) {
    std::wstring t = trim_ws(path);
    if (t.size() < 6) return false;
    return _wcsnicmp(t.c_str(), L"mtp://", 6) == 0;
}

std::wstring sanitize_portable_segment(const std::wstring& name) {
    std::wstring s = trim_ws(name);
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        if (ch == L'/' || ch == L'\\') out.push_back(L'_');
        else out.push_back(ch);
    }
    return out;
}

std::wstring normalize_portable_path(const std::wstring& raw) {
    std::wstring s = trim_ws(raw);
    if (s.size() < 6 || _wcsnicmp(s.c_str(), L"mtp://", 6) != 0) {
        return s;
    }
    std::wstring rest = s.substr(6);
    for (auto& ch : rest) {
        if (ch == L'\\') ch = L'/';
    }

    std::vector<std::wstring> segs;
    size_t i = 0;
    while (i <= rest.size()) {
        size_t slash = rest.find(L'/', i);
        std::wstring seg = (slash == std::wstring::npos) ? rest.substr(i) : rest.substr(i, slash - i);
        seg = trim_ws(seg);
        if (seg == L"." || seg.empty()) {
            // skip
        } else if (seg == L"..") {
            if (!segs.empty()) segs.pop_back();
        } else {
            segs.push_back(std::move(seg));
        }
        if (slash == std::wstring::npos) break;
        i = slash + 1;
    }

    std::wstring out = kPortablePrefix;
    for (size_t k = 0; k < segs.size(); ++k) {
        if (k > 0) out.push_back(L'/');
        out += segs[k];
    }
    return out;
}

std::wstring join_portable_path(const std::wstring& base, const std::wstring& child) {
    std::wstring b = normalize_portable_path(base);
    std::wstring c = trim_ws(child);
    while (!c.empty() && (c.front() == L'/' || c.front() == L'\\')) c.erase(c.begin());
    while (!c.empty() && (c.back() == L'/' || c.back() == L'\\')) c.pop_back();
    if (c.empty()) return b;
    if (b == kPortablePrefix) return b + c;
    return b + L"/" + c;
}

std::wstring parent_portable_path(const std::wstring& path) {
    std::wstring norm = normalize_portable_path(path);
    if (norm.size() <= 6) return {};
    size_t pos = norm.rfind(L'/');
    if (pos == std::wstring::npos || pos < 6) {
        return kPortablePrefix;
    }
    if (pos == 5) {
        return kPortablePrefix;
    }
    std::wstring par = norm.substr(0, pos);
    if (par.size() < 6) return kPortablePrefix;
    return par;
}

PortablePathParts parse_portable_path(const std::wstring& path) {
    PortablePathParts parts;
    std::wstring norm = normalize_portable_path(path);
    if (!is_portable_path(norm)) return parts;
    parts.valid = true;
    if (norm.size() <= 6) {
        parts.is_root = true;
        return parts;
    }
    std::wstring rest = norm.substr(6);
    std::vector<std::wstring> segs;
    size_t i = 0;
    while (i <= rest.size()) {
        size_t slash = rest.find(L'/', i);
        std::wstring seg = (slash == std::wstring::npos) ? rest.substr(i) : rest.substr(i, slash - i);
        if (!seg.empty()) segs.push_back(std::move(seg));
        if (slash == std::wstring::npos) break;
        i = slash + 1;
    }
    if (segs.empty()) {
        parts.is_root = true;
        return parts;
    }
    parts.device_name = segs[0];
    if (segs.size() >= 2) {
        parts.storage_name = segs[1];
        for (size_t k = 2; k < segs.size(); ++k) {
            parts.sub_segments.push_back(segs[k]);
        }
    }
    return parts;
}

bool is_same_or_sub_portable_path(const std::wstring& candidate, const std::wstring& base) {
    if (!is_portable_path(candidate) || !is_portable_path(base)) return false;
    std::wstring c = lower_w(normalize_portable_path(candidate));
    std::wstring b = lower_w(normalize_portable_path(base));
    if (c == b) return true;
    if (b == kPortablePrefix) return true;
    if (c.size() > b.size() && c.compare(0, b.size(), b) == 0 && c[b.size()] == L'/') {
        return true;
    }
    return false;
}

void init_portable_devices() {
    ensure_thread_com();
}

void shutdown_portable_devices() {
    auto& reg = session_registry();
    std::map<std::wstring, std::shared_ptr<WpdDeviceSession>> copy;
    {
        std::lock_guard<std::mutex> lk(reg.mtx);
        copy.swap(reg.by_device_id);
    }
    for (auto& kv : copy) {
        if (kv.second) {
            std::lock_guard<std::recursive_mutex> lk(kv.second->mtx);
            kv.second->close_locked();
        }
    }
}

void invalidate_portable_device_cache(const std::wstring& device_name_or_id) {
    auto& reg = session_registry();
    if (device_name_or_id.empty()) {
        std::map<std::wstring, std::shared_ptr<WpdDeviceSession>> copy;
        {
            std::lock_guard<std::mutex> lk(reg.mtx);
            copy.swap(reg.by_device_id);
        }
        for (auto& kv : copy) {
            if (kv.second) {
                std::lock_guard<std::recursive_mutex> lk(kv.second->mtx);
                kv.second->close_locked();
            }
        }
        return;
    }

    std::lock_guard<std::mutex> lk(reg.mtx);
    for (auto it = reg.by_device_id.begin(); it != reg.by_device_id.end(); ) {
        bool match = iequals(it->first, device_name_or_id);
        if (!match && it->second) {
            match = iequals(it->second->friendly_name, device_name_or_id);
        }
        if (match) {
            if (it->second) {
                std::lock_guard<std::recursive_mutex> slk(it->second->mtx);
                it->second->close_locked();
            }
            it = reg.by_device_id.erase(it);
        } else {
            ++it;
        }
    }
}

// ============================================================
// Device Discovery
// ============================================================

std::vector<PortableDeviceInfo> list_portable_devices(bool include_removable_drives) {
    ensure_thread_com();
    std::vector<PortableDeviceInfo> result;

    // 1. Enumerate WPD / MTP portable devices (Android MTP, iPhone, cameras, etc.)
    ComPtr<IPortableDeviceManager> mgr;
    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceManager, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IPortableDeviceManager, reinterpret_cast<void**>(mgr.put()));
    if (SUCCEEDED(hr) && mgr) {
        DWORD count = 0;
        hr = mgr->GetDevices(nullptr, &count);
        if ((SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)) && count > 0) {
            std::vector<LPWSTR> ids(count, nullptr);
            DWORD actual = count;
            if (SUCCEEDED(mgr->GetDevices(ids.data(), &actual))) {
                std::set<std::wstring> seen_friendly;
                for (DWORD i = 0; i < actual; ++i) {
                    LPWSTR raw = ids[i];
                    if (!raw) continue;
                    std::wstring dev_id(raw);
                    CoTaskMemFree(raw);
                    ids[i] = nullptr;

                    if (is_excluded_wpd_volume_id(dev_id)) continue;

                    std::wstring friendly = query_manager_string(
                        mgr.get(), &IPortableDeviceManager::GetDeviceFriendlyName, dev_id.c_str());
                    if (friendly.empty()) {
                        friendly = query_manager_string(
                            mgr.get(), &IPortableDeviceManager::GetDeviceDescription, dev_id.c_str());
                    }
                    if (friendly.empty()) continue;

                    std::wstring low_f = lower_w(friendly);
                    // Skip generic local volume letters exposed as WPD
                    if (friendly.size() <= 3 && friendly.find(L':') != std::wstring::npos) continue;

                    std::wstring desc = query_manager_string(
                        mgr.get(), &IPortableDeviceManager::GetDeviceDescription, dev_id.c_str());
                    std::wstring mfr = query_manager_string(
                        mgr.get(), &IPortableDeviceManager::GetDeviceManufacturer, dev_id.c_str());

                    std::wstring dedup_key = low_f;
                    if (seen_friendly.count(dedup_key)) continue;
                    seen_friendly.insert(dedup_key);

                    PortableDeviceInfo info;
                    info.device_id = std::move(dev_id);
                    info.friendly_name = std::move(friendly);
                    info.description = std::move(desc);
                    info.manufacturer = std::move(mfr);
                    info.is_removable_drive = false;
                    result.push_back(std::move(info));
                }
            }
        }
    }

    // 2. Optionally include removable drives (USB Mass Storage phones / SD cards)
    if (include_removable_drives) {
        DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if ((drives & (1u << i)) == 0) continue;
            wchar_t root[4] = { static_cast<wchar_t>(L'A' + i), L':', L'\\', L'\0' };
            UINT dtype = GetDriveTypeW(root);
            if (dtype != DRIVE_REMOVABLE) continue;

            wchar_t vol_name[MAX_PATH + 1]{};
            wchar_t fs_name[MAX_PATH + 1]{};
            GetVolumeInformationW(root, vol_name, MAX_PATH, nullptr, nullptr, nullptr, fs_name, MAX_PATH);
            std::wstring label = vol_name;
            wchar_t dl[3] = { static_cast<wchar_t>(L'A' + i), L':', L'\0' };
            std::wstring friendly = label.empty()
                ? (std::wstring(L"Removable Disk (") + dl + L")")
                : (label + L" (" + dl + L")");

            PortableDeviceInfo info;
            info.device_id = root;
            info.friendly_name = std::move(friendly);
            info.is_removable_drive = true;
            info.drive_root = root;
            result.push_back(std::move(info));
        }
    }

    return result;
}

std::vector<PortableStorageInfo> list_portable_storages(const std::wstring& device_name_or_id,
                                                        UiLang lang) {
    ensure_thread_com();
    std::vector<PortableStorageInfo> out;
    auto sess = acquire_session_by_device_name(device_name_or_id);
    if (!sess) return out;
    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    if (sess->ensure_storages_loaded_locked(lang)) {
        out = sess->cached_storages;
    }
    return out;
}

std::wstring build_portable_display_for_local_path(const std::wstring& path) {
    if (path.empty()) return L"";
    if (is_portable_path(path)) return normalize_portable_path(path);
    std::wstring norm = normalize_dir_path(path);
    if (norm.size() == 3 && norm[1] == L':' && norm[2] == L'\\') {
        wchar_t vol_name[MAX_PATH + 1]{};
        if (GetVolumeInformationW(norm.c_str(), vol_name, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0) && vol_name[0]) {
            return std::wstring(vol_name) + L" (" + norm.substr(0, 2) + L")";
        }
    }
    return norm;
}

// ============================================================
// Directory & File Operations on Phone Storage
// ============================================================

bool portable_directory_exists(const std::wstring& path) {
    ensure_thread_com();
    if (!is_portable_path(path)) return false;
    std::wstring norm = normalize_portable_path(path);
    PortablePathParts parts = parse_portable_path(norm);
    if (!parts.valid) return false;
    if (parts.is_root) return true;

    auto sess = acquire_session_by_device_name(parts.device_name);
    if (!sess) return false;

    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    std::wstring obj_id;
    if (parts.storage_name.empty()) {
        return sess->ensure_storages_loaded_locked(UiLang::ZhCN);
    }
    return sess->resolve_path_to_object_id_locked(norm, UiLang::ZhCN, obj_id);
}

bool portable_create_directory(const std::wstring& path, std::wstring* out_err) {
    ensure_thread_com();
    if (!is_portable_path(path)) {
        if (out_err) *out_err = L"Not a portable path";
        return false;
    }
    std::wstring norm = normalize_portable_path(path);
    PortablePathParts parts = parse_portable_path(norm);
    if (!parts.valid || parts.device_name.empty() || parts.storage_name.empty()) {
        if (out_err) *out_err = L"Cannot create folder at phone root; open a storage volume first";
        return false;
    }

    auto sess = acquire_session_by_device_name(parts.device_name, out_err);
    if (!sess) return false;

    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    if (!sess->ensure_storages_loaded_locked(UiLang::ZhCN, out_err)) return false;

    std::wstring dev_base = std::wstring(kPortablePrefix) + sanitize_portable_segment(sess->friendly_name);
    std::wstring cur_path;
    std::wstring cur_obj_id;
    size_t seg_idx = 0;

    bool matched_storage = false;
    for (const auto& st : sess->cached_storages) {
        if (iequals(st.storage_name, parts.storage_name) ||
            iequals(sanitize_portable_segment(st.storage_name), parts.storage_name)) {
            cur_path = join_portable_path(dev_base, sanitize_portable_segment(st.storage_name));
            auto it = sess->path_to_obj_id.find(lower_w(cur_path));
            if (it != sess->path_to_obj_id.end()) {
                cur_obj_id = it->second;
                matched_storage = true;
                break;
            }
        }
    }

    std::vector<std::wstring> segs_to_ensure;
    if (!matched_storage) {
        if (sess->cached_storages.size() == 1) {
            const auto& sole = sess->cached_storages[0];
            cur_path = join_portable_path(dev_base, sanitize_portable_segment(sole.storage_name));
            auto it = sess->path_to_obj_id.find(lower_w(cur_path));
            if (it != sess->path_to_obj_id.end()) {
                cur_obj_id = it->second;
                matched_storage = true;
                segs_to_ensure.push_back(parts.storage_name);
                for (const auto& s : parts.sub_segments) segs_to_ensure.push_back(s);
            }
        }
        if (!matched_storage) {
            if (out_err) *out_err = L"Phone storage volume not found";
            return false;
        }
    } else {
        segs_to_ensure = parts.sub_segments;
    }

    for (const auto& seg : segs_to_ensure) {
        if (seg.empty()) continue;
        std::wstring next_path = join_portable_path(cur_path, seg);
        auto it = sess->path_to_obj_id.find(lower_w(next_path));
        if (it != sess->path_to_obj_id.end()) {
            cur_path = next_path;
            cur_obj_id = it->second;
            continue;
        }

        PortableNodeInfo existing;
        if (find_child_object_by_name_locked(*sess, cur_obj_id, seg, UiLang::ZhCN, existing) && existing.is_dir) {
            cur_path = next_path;
            cur_obj_id = existing.object_id;
            sess->path_to_obj_id[lower_w(next_path)] = cur_obj_id;
            continue;
        }

        std::wstring new_id;
        if (!create_folder_object_locked(*sess, cur_obj_id, seg, new_id, out_err)) {
            return false;
        }
        cur_path = next_path;
        cur_obj_id = new_id;
        if (!cur_obj_id.empty()) {
            sess->path_to_obj_id[lower_w(next_path)] = cur_obj_id;
        }
    }

    (void)seg_idx;
    return true;
}

Status portable_list_entries(const std::wstring& dir_path,
                             std::vector<DirEntryInfo>& out_entries,
                             UiLang lang) {
    ensure_thread_com();
    out_entries.clear();
    const UiLang ui_lang = lang;
    std::wstring norm = normalize_portable_path(dir_path);
    if (!is_portable_path(norm)) {
        return Status::Error(StatusCode::InvalidArgument, "Invalid portable path");
    }

    PortablePathParts parts = parse_portable_path(norm);
    if (!parts.valid) {
        return Status::Error(StatusCode::InvalidArgument, "Invalid portable path");
    }

    // Level 0: mtp:// -> list all connected portable phones
    if (parts.is_root) {
        auto devs = list_portable_devices(false);
        for (const auto& d : devs) {
            DirEntryInfo info;
            info.name = d.friendly_name;
            info.full_path = join_portable_path(kPortablePrefix, sanitize_portable_segment(d.friendly_name));
            info.is_dir = true;
            info.size_str = L"<PHONE>";
            info.modified_str = L"";
            info.type_str = tr4(ui_lang, L"手机设备", L"手機裝置", L"Phone Device", L"Телефон");
            out_entries.push_back(std::move(info));
        }
        return Status::OK();
    }

    auto sess = acquire_session_by_device_name(parts.device_name);
    if (!sess) {
        return Status::Error(StatusCode::SourceNotFound, "Phone device not connected");
    }

    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    std::wstring err;

    // Level 1: mtp://<PhoneName> -> list storages on that phone
    if (parts.storage_name.empty()) {
        if (!sess->ensure_storages_loaded_locked(lang, &err)) {
            return Status::Error(StatusCode::IoError, wide_to_utf8(err.empty() ? L"Cannot open phone storage" : err));
        }
        std::wstring dev_base = std::wstring(kPortablePrefix) + sanitize_portable_segment(sess->friendly_name);
        for (const auto& st : sess->cached_storages) {
            DirEntryInfo info;
            info.name = st.storage_name;
            info.full_path = join_portable_path(dev_base, sanitize_portable_segment(st.storage_name));
            info.is_dir = true;
            info.modified_str = L"";
            if (st.capacity_bytes > 0 && st.free_bytes > 0) {
                info.size_str = format_size_human(st.free_bytes) + L" / " + format_size_human(st.capacity_bytes);
            } else {
                info.size_str = L"<DIR>";
            }
            info.type_str = tr4(ui_lang, L"手机存储", L"手機儲存空間", L"Phone Storage", L"Память телефона");
            out_entries.push_back(std::move(info));
        }
        return Status::OK();
    }

    // Level 2+: inside a phone storage or subfolder
    std::wstring obj_id;
    if (!sess->resolve_path_to_object_id_locked(norm, lang, obj_id, &err)) {
        return Status::Error(StatusCode::SourceNotFound, wide_to_utf8(err.empty() ? L"Phone folder not found" : err));
    }

    if (!list_children_raw_locked(*sess, norm, obj_id, out_entries, lang, &err)) {
        return Status::Error(StatusCode::IoError, wide_to_utf8(err.empty() ? L"Cannot read phone directory" : err));
    }
    return Status::OK();
}

bool portable_stat_node(const std::wstring& path, PortableNodeInfo& out_node) {
    ensure_thread_com();
    out_node = PortableNodeInfo{};
    if (!is_portable_path(path)) return false;
    std::wstring norm = normalize_portable_path(path);
    PortablePathParts parts = parse_portable_path(norm);
    if (!parts.valid || parts.is_root || parts.device_name.empty() || parts.storage_name.empty()) {
        return false;
    }

    auto sess = acquire_session_by_device_name(parts.device_name);
    if (!sess) return false;

    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    std::wstring obj_id;
    if (sess->resolve_path_to_object_id_locked(norm, UiLang::ZhCN, obj_id)) {
        out_node.object_id = obj_id;
        out_node.name = parts.sub_segments.empty() ? parts.storage_name : parts.sub_segments.back();
        out_node.is_dir = true;
        return true;
    }

    // Might be a file (resolve parent directory, then find file by name)
    if (parts.sub_segments.empty()) return false;
    std::wstring parent_p = parent_portable_path(norm);
    std::wstring fname = parts.sub_segments.back();
    std::wstring parent_obj_id;
    if (!sess->resolve_path_to_object_id_locked(parent_p, UiLang::ZhCN, parent_obj_id)) {
        return false;
    }
    return find_child_object_by_name_locked(*sess, parent_obj_id, fname, UiLang::ZhCN, out_node);
}

bool portable_delete_object(const std::wstring& portable_file_path, std::wstring* out_err) {
    ensure_thread_com();
    if (!is_portable_path(portable_file_path)) return false;
    std::wstring norm = normalize_portable_path(portable_file_path);
    PortablePathParts parts = parse_portable_path(norm);
    if (!parts.valid || parts.is_root || parts.device_name.empty() || parts.storage_name.empty()) {
        if (out_err) *out_err = L"Cannot delete phone root";
        return false;
    }
    if (parts.sub_segments.empty()) {
        if (out_err) *out_err = L"Cannot delete storage volume";
        return false;
    }

    auto sess = acquire_session_by_device_name(parts.device_name, out_err);
    if (!sess) return false;

    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    std::wstring obj_id;
    if (!sess->resolve_path_to_object_id_locked(norm, UiLang::ZhCN, obj_id)) {
        std::wstring parent_p = parent_portable_path(norm);
        std::wstring parent_obj_id;
        if (!sess->resolve_path_to_object_id_locked(parent_p, UiLang::ZhCN, parent_obj_id, out_err)) {
            return false;
        }
        PortableNodeInfo ni;
        if (!find_child_object_by_name_locked(*sess, parent_obj_id, parts.sub_segments.back(), UiLang::ZhCN, ni)) {
            if (out_err) *out_err = L"Object not found on phone";
            return false;
        }
        obj_id = ni.object_id;
    }

    ComPtr<IPortableDevicePropVariantCollection> ids_col;
    HRESULT hr = CoCreateInstance(CLSID_PortableDevicePropVariantCollection, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IPortableDevicePropVariantCollection,
                                  reinterpret_cast<void**>(ids_col.put()));
    if (FAILED(hr) || !ids_col) {
        if (out_err) *out_err = format_wpd_err(L"Cannot create delete collection", hr);
        return false;
    }

    PROPVARIANT pv{};
    PropVariantInit(&pv);
    pv.vt = VT_LPWSTR;
    pv.pwszVal = obj_id.data();
    ids_col->Add(&pv);

    ComPtr<IPortableDevicePropVariantCollection> results;
    hr = sess->content->Delete(PORTABLE_DEVICE_DELETE_NO_RECURSION, ids_col.get(), results.put());
    if (FAILED(hr)) {
        if (is_wpd_disconnect_error(hr)) sess->close_locked();
        if (out_err) *out_err = format_wpd_err(L"Cannot delete file on phone", hr);
        return false;
    }

    sess->path_to_obj_id.erase(lower_w(norm));
    return true;
}

bool portable_delete_empty_subdirs(const std::wstring& root_source,
                                   const std::wstring& protected_target,
                                   const std::atomic<bool>* cancel_flag,
                                   size_t& out_removed) {
    out_removed = 0;
    if (!is_portable_path(root_source)) return false;
    std::wstring src = normalize_portable_path(root_source);
    PortablePathParts src_parts = parse_portable_path(src);
    // Never delete storage root itself
    if (!src_parts.valid || src_parts.storage_name.empty()) return false;

    std::wstring dst = is_portable_path(protected_target) ? normalize_portable_path(protected_target) : L"";

    auto is_protected_dir_name = [](const std::wstring& name) {
        return iequals(name, L"Android") || iequals(name, L"LOST.DIR") || iequals(name, L"data");
    };

    auto rec = [&](auto& self, const std::wstring& cur, bool is_root) -> bool {
        if (cancel_flag && cancel_flag->load()) return false;
        std::vector<DirEntryInfo> entries;
        if (!portable_list_entries(cur, entries, UiLang::ZhCN).ok()) return false;

        bool has_any_file = false;
        std::vector<std::wstring> sub_dirs;
        for (const auto& e : entries) {
            if (e.is_dir) {
                if (is_root && is_protected_dir_name(e.name)) {
                    has_any_file = true;
                    continue;
                }
                sub_dirs.push_back(e.full_path);
            } else {
                has_any_file = true;
            }
        }

        bool all_sub_empty = true;
        for (const auto& sd : sub_dirs) {
            if (!dst.empty() && is_same_or_sub_portable_path(sd, dst)) {
                all_sub_empty = false;
                continue;
            }
            bool empty = self(self, sd, false);
            if (!empty) all_sub_empty = false;
        }

        if (!is_root && !has_any_file && all_sub_empty) {
            if (portable_delete_object(cur)) {
                out_removed++;
                return true;
            }
            return false;
        }
        return !has_any_file && all_sub_empty;
    };

    rec(rec, src, true);
    return true;
}

// ============================================================
// Cancellable Streaming Transfers
// ============================================================

bool portable_copy_file_to_local(const std::wstring& src_portable_path,
                                 const std::wstring& dst_local_path,
                                 const std::atomic<bool>* cancel_flag,
                                 bool& out_cancelled,
                                 uint64_t& out_bytes,
                                 std::wstring* out_err) {
    ensure_thread_com();
    out_cancelled = false;
    out_bytes = 0;

    std::shared_ptr<WpdDeviceSession> sess;
    std::wstring obj_id;
    if (!get_session_and_object_id(src_portable_path, sess, obj_id, UiLang::ZhCN, out_err)) {
        return false;
    }

    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    ComPtr<IPortableDeviceResources> resources;
    HRESULT hr = sess->content->Transfer(resources.put());
    if (FAILED(hr) || !resources) {
        if (out_err) *out_err = format_wpd_err(L"Cannot access phone transfer interface", hr);
        return false;
    }

    DWORD opt_buf = 0;
    ComPtr<IStream> stream;
    hr = resources->GetStream(obj_id.c_str(), WPD_RESOURCE_DEFAULT, STGM_READ, &opt_buf, stream.put());
    if (FAILED(hr) || !stream) {
        if (is_wpd_disconnect_error(hr)) sess->close_locked();
        if (out_err) *out_err = format_wpd_err(L"Cannot open phone file for reading", hr);
        return false;
    }

    // Query modified time best-effort
    int64_t mtime_ticks = 0;
    ComPtr<IPortableDeviceProperties> props;
    if (SUCCEEDED(sess->content->Properties(props.put())) && props) {
        ComPtr<IPortableDeviceValues> vals;
        if (SUCCEEDED(props->GetValues(obj_id.c_str(), nullptr, vals.put())) && vals) {
            PROPVARIANT pv{};
            PropVariantInit(&pv);
            if (SUCCEEDED(vals->GetValue(WPD_OBJECT_DATE_MODIFIED, &pv))) {
                mtime_ticks = propvariant_to_filetime(pv);
                PropVariantClear(&pv);
            }
        }
    }

    return write_local_file_from_portable_stream(stream.get(), opt_buf, dst_local_path,
                                                 mtime_ticks, cancel_flag, out_cancelled, out_bytes, out_err);
}

bool portable_copy_local_to_file(const std::wstring& src_local_path,
                                 const std::wstring& dst_portable_path,
                                 int64_t src_mtime_ticks,
                                 const std::atomic<bool>* cancel_flag,
                                 bool& out_cancelled,
                                 uint64_t& out_bytes,
                                 std::wstring* out_err) {
    ensure_thread_com();
    out_cancelled = false;
    out_bytes = 0;

    std::wstring norm_dst = normalize_portable_path(dst_portable_path);
    std::wstring dst_dir = parent_portable_path(norm_dst);
    PortablePathParts parts = parse_portable_path(norm_dst);
    if (!parts.valid || parts.storage_name.empty() || parts.sub_segments.empty()) {
        if (out_err) *out_err = L"Invalid target phone file path";
        return false;
    }
    std::wstring filename = parts.sub_segments.back();

    // Ensure parent directory exists
    if (!portable_create_directory(dst_dir, out_err)) {
        return false;
    }

    // Determine local file size
    std::wstring ext_src = src_local_path;
    if (ext_src.rfind(L"\\\\?\\", 0) != 0 && ext_src.size() >= MAX_PATH && ext_src.rfind(L"\\\\", 0) != 0) {
        ext_src = L"\\\\?\\" + ext_src;
    }
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    uint64_t fsize = 0;
    if (GetFileAttributesExW(ext_src.c_str(), GetFileExInfoStandard, &fad)) {
        ULARGE_INTEGER sz{};
        sz.LowPart = fad.nFileSizeLow;
        sz.HighPart = fad.nFileSizeHigh;
        fsize = sz.QuadPart;
    }

    std::shared_ptr<WpdDeviceSession> sess;
    std::wstring parent_obj_id;
    if (!get_session_and_object_id(dst_dir, sess, parent_obj_id, UiLang::ZhCN, out_err)) {
        return false;
    }

    std::lock_guard<std::recursive_mutex> lk(sess->mtx);
    ComPtr<IStream> stream;
    DWORD opt_buf = 0;
    if (!create_file_write_stream_locked(*sess, parent_obj_id, filename, fsize, src_mtime_ticks,
                                         stream, opt_buf, out_err)) {
        return false;
    }

    return write_stream_from_local_file(src_local_path, stream.get(), opt_buf,
                                        cancel_flag, out_cancelled, out_bytes, out_err);
}

bool portable_copy_portable_to_portable(const std::wstring& src_portable_path,
                                        const std::wstring& dst_portable_path,
                                        const std::atomic<bool>* cancel_flag,
                                        bool& out_cancelled,
                                        uint64_t& out_bytes,
                                        std::wstring* out_err) {
    ensure_thread_com();
    out_cancelled = false;
    out_bytes = 0;

    std::wstring norm_src = normalize_portable_path(src_portable_path);
    std::wstring norm_dst = normalize_portable_path(dst_portable_path);
    std::wstring dst_dir = parent_portable_path(norm_dst);
    PortablePathParts dst_parts = parse_portable_path(norm_dst);
    if (!dst_parts.valid || dst_parts.storage_name.empty() || dst_parts.sub_segments.empty()) {
        if (out_err) *out_err = L"Invalid target phone file path";
        return false;
    }
    std::wstring filename = dst_parts.sub_segments.back();

    if (!portable_create_directory(dst_dir, out_err)) {
        return false;
    }

    PortableNodeInfo src_node;
    if (!portable_stat_node(norm_src, src_node) || src_node.is_dir) {
        if (out_err) *out_err = L"Source phone file not found";
        return false;
    }

    // Lock sessions in consistent device_id order to prevent deadlocks if same or two phones
    std::shared_ptr<WpdDeviceSession> src_sess, dst_sess;
    std::wstring src_obj_id, dst_parent_obj_id;
    if (!get_session_and_object_id(norm_src, src_sess, src_obj_id, UiLang::ZhCN, out_err)) return false;
    if (!get_session_and_object_id(dst_dir, dst_sess, dst_parent_obj_id, UiLang::ZhCN, out_err)) return false;

    std::unique_lock<std::recursive_mutex> lk1(src_sess->mtx, std::defer_lock);
    std::unique_lock<std::recursive_mutex> lk2(dst_sess->mtx, std::defer_lock);
    if (src_sess.get() == dst_sess.get()) {
        lk1.lock();
    } else if (lower_w(src_sess->device_id) < lower_w(dst_sess->device_id)) {
        lk1.lock();
        lk2.lock();
    } else {
        lk2.lock();
        lk1.lock();
    }

    ComPtr<IPortableDeviceResources> resources;
    HRESULT hr = src_sess->content->Transfer(resources.put());
    if (FAILED(hr) || !resources) {
        if (out_err) *out_err = format_wpd_err(L"Cannot open source phone stream", hr);
        return false;
    }

    DWORD src_opt = 0;
    ComPtr<IStream> src_stream;
    hr = resources->GetStream(src_obj_id.c_str(), WPD_RESOURCE_DEFAULT, STGM_READ, &src_opt, src_stream.put());
    if (FAILED(hr) || !src_stream) {
        if (out_err) *out_err = format_wpd_err(L"Cannot read source phone file", hr);
        return false;
    }

    ComPtr<IStream> dst_stream;
    DWORD dst_opt = 0;
    if (!create_file_write_stream_locked(*dst_sess, dst_parent_obj_id, filename,
                                         src_node.file_size, src_node.modified_time,
                                         dst_stream, dst_opt, out_err)) {
        return false;
    }

    return write_stream_from_portable_stream(src_stream.get(), src_opt,
                                             dst_stream.get(), dst_opt,
                                             cancel_flag, out_cancelled, out_bytes, out_err);
}

// ============================================================
// Windows Shell Integration (Folder Picker & Explorer)
// ============================================================

std::wstring resolve_shell_parsing_to_portable_path(const std::wstring& parsing_path) {
    ensure_thread_com();
    if (parsing_path.empty()) return L"";

    ComPtr<IShellItem> item;
    HRESULT hr = SHCreateItemFromParsingName(parsing_path.c_str(), nullptr,
                                             IID_IShellItem, reinterpret_cast<void**>(item.put()));
    if (FAILED(hr) || !item) return L"";

    // Check if it is actually a normal filesystem path
    std::wstring fs_path = get_shell_display(item.get(), SIGDN_FILESYSPATH);
    if (!fs_path.empty() && std::filesystem::is_directory(fs_path)) {
        return normalize_dir_path(fs_path);
    }

    // Walk up parent chain to find This PC -> Device -> Storage -> Subfolders
    struct NodeChainItem {
        std::wstring parsing;
        std::wstring display;
    };
    std::vector<NodeChainItem> chain;
    ComPtr<IShellItem> cur;
    item->QueryInterface(IID_IShellItem, reinterpret_cast<void**>(cur.put()));

    for (int depth = 0; depth < 16 && cur; ++depth) {
        NodeChainItem n;
        n.parsing = get_shell_display(cur.get(), SIGDN_DESKTOPABSOLUTEPARSING);
        n.display = get_shell_display(cur.get(), SIGDN_NORMALDISPLAY);
        if (n.parsing.empty()) break;
        chain.push_back(std::move(n));
        if (iequals(chain.back().parsing, kGuidThisPcParsing)) break;

        ComPtr<IShellItem> par;
        if (FAILED(cur->GetParent(par.put())) || !par) break;
        cur = std::move(par);
    }

    if (chain.empty()) return L"";

    // Reverse so index 0 is This PC (or Desktop), index 1 is Device, index 2 is Storage, ...
    std::reverse(chain.begin(), chain.end());

    // Check if user picked "This PC" directly
    if (chain.size() == 1 && iequals(chain[0].parsing, kGuidThisPcParsing)) {
        return L"mtp://";
    }

    // Find device node right under This PC
    size_t this_pc_idx = 0;
    bool has_this_pc = false;
    for (size_t i = 0; i < chain.size(); ++i) {
        if (iequals(chain[i].parsing, kGuidThisPcParsing)) {
            this_pc_idx = i;
            has_this_pc = true;
            break;
        }
    }

    size_t dev_idx = has_this_pc ? (this_pc_idx + 1) : 0;
    if (dev_idx >= chain.size()) return L"";

    const auto& dev_node = chain[dev_idx];
    auto devs = list_portable_devices(false);
    for (const auto& d : devs) {
        // Match by PnP device ID inside Shell parsing name OR by friendly display name
        std::wstring p_low = lower_w(dev_node.parsing);
        std::wstring id_low = lower_w(d.device_id);
        bool id_match = !id_low.empty() && (p_low.find(id_low) != std::wstring::npos);
        // Also match USB VID/PID/Serial substring if WPD device_id has the Win32 device prefix
        if (!id_match && id_low.rfind(L"\\\\?\\", 0) == 0) {
            std::wstring sub = id_low.substr(4);
            id_match = !sub.empty() && (p_low.find(sub) != std::wstring::npos);
        }
        bool name_match = iequals(dev_node.display, d.friendly_name);

        if (id_match || name_match) {
            std::wstring out = join_portable_path(kPortablePrefix, sanitize_portable_segment(d.friendly_name));
            for (size_t k = dev_idx + 1; k < chain.size(); ++k) {
                if (!chain[k].display.empty()) {
                    out = join_portable_path(out, sanitize_portable_segment(chain[k].display));
                }
            }
            return out;
        }
    }

    return L"";
}

bool open_portable_path_in_explorer(const std::wstring& portable_path) {
    ensure_thread_com();
    std::wstring norm = normalize_portable_path(portable_path);
    PortablePathParts parts = parse_portable_path(norm);
    if (!parts.valid) return false;

    if (parts.is_root) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", L"shell:MyComputerFolder", nullptr, SW_SHOWNORMAL);
        return true;
    }

    // Find matching device under Shell "This PC" and build its Shell parsing path
    ComPtr<IShellItem> this_pc;
    HRESULT hr = SHCreateItemFromParsingName(kGuidThisPcParsing, nullptr,
                                             IID_IShellItem, reinterpret_cast<void**>(this_pc.put()));
    if (FAILED(hr) || !this_pc) return false;

    ComPtr<IEnumShellItems> enum_items;
    hr = this_pc->BindToHandler(nullptr, BHID_EnumItems, IID_IEnumShellItems, reinterpret_cast<void**>(enum_items.put()));
    if (FAILED(hr) || !enum_items) return false;

    PortableDeviceInfo dev_info;
    bool have_wpd = find_wpd_device_by_name_or_id(parts.device_name, dev_info);
    std::wstring wpd_low = have_wpd ? lower_w(dev_info.device_id) : L"";
    if (wpd_low.rfind(L"\\\\?\\", 0) == 0) wpd_low = wpd_low.substr(4);

    std::wstring dev_parsing;
    ComPtr<IShellItem> child;
    ULONG fetched = 0;
    while (enum_items->Next(1, child.put(), &fetched) == S_OK && fetched == 1 && child) {
        std::wstring p = get_shell_display(child.get(), SIGDN_DESKTOPABSOLUTEPARSING);
        std::wstring d = get_shell_display(child.get(), SIGDN_NORMALDISPLAY);
        bool matched = iequals(d, parts.device_name) ||
                       iequals(sanitize_portable_segment(d), parts.device_name);
        if (!matched && !wpd_low.empty() && lower_w(p).find(wpd_low) != std::wstring::npos) {
            matched = true;
        }
        if (matched) {
            dev_parsing = p;
            break;
        }
        child.reset();
    }

    if (dev_parsing.empty()) return false;

    // Append storage + subfolder segments to the Shell parsing path
    std::wstring target_parsing = dev_parsing;
    if (!parts.storage_name.empty()) {
        target_parsing += L"\\" + parts.storage_name;
        for (const auto& s : parts.sub_segments) {
            target_parsing += L"\\" + s;
        }
    }

    ComPtr<IShellItem> target_item;
    if (SUCCEEDED(SHCreateItemFromParsingName(target_parsing.c_str(), nullptr,
                                               IID_IShellItem, reinterpret_cast<void**>(target_item.put()))) &&
        target_item) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(SHGetIDListFromObject(target_item.get(), &pidl)) && pidl) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.fMask = SEE_MASK_IDLIST | SEE_MASK_CLASSNAME;
            sei.lpVerb = L"open";
            sei.lpClass = L"folder";
            sei.lpIDList = pidl;
            sei.nShow = SW_SHOWNORMAL;
            BOOL ok = ShellExecuteExW(&sei);
            CoTaskMemFree(pidl);
            if (ok) return true;
        }
    }

    // Fallback: open device root in Explorer
    ShellExecuteW(nullptr, L"open", dev_parsing.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return true;
}

} // namespace fg
