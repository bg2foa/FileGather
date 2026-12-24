#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <filesystem>
#include <string>

namespace fg::setup_path {

enum class SetupLang {
    ZhCN = 0,
    ZhTW = 1,
    En   = 2,
    Ru   = 3,
    Es   = 4,
    Pt   = 5,
    Fr   = 6,
    De   = 7,
    Ja   = 8,
    Ko   = 9,
};

inline SetupLang locale_name_to_setup_lang(const std::wstring& locale_name) {
    if (locale_name.size() >= 2) {
        std::wstring low = locale_name;
        for (auto& ch : low) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (low.rfind(L"zh", 0) == 0) {
            if (low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo" ||
                low.rfind(L"zh-hant", 0) == 0) {
                return SetupLang::ZhTW;
            }
            return SetupLang::ZhCN;
        }
        if (low == L"ru" || low.rfind(L"ru-", 0) == 0) return SetupLang::Ru;
        if (low == L"es" || low.rfind(L"es-", 0) == 0) return SetupLang::Es;
        if (low == L"pt" || low.rfind(L"pt-", 0) == 0) return SetupLang::Pt;
        if (low == L"fr" || low.rfind(L"fr-", 0) == 0) return SetupLang::Fr;
        if (low == L"de" || low.rfind(L"de-", 0) == 0) return SetupLang::De;
        if (low == L"ja" || low.rfind(L"ja-", 0) == 0) return SetupLang::Ja;
        if (low == L"ko" || low.rfind(L"ko-", 0) == 0) return SetupLang::Ko;
        if (low == L"en" || low.rfind(L"en-", 0) == 0) return SetupLang::En;
    }
    return SetupLang::En;
}

inline SetupLang lang_id_to_setup_lang(unsigned short lang_id) {
    WORD prim = PRIMARYLANGID(lang_id);
    WORD sub  = SUBLANGID(lang_id);
    if (prim == LANG_CHINESE) {
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG ||
            sub == SUBLANG_CHINESE_MACAU) {
            return SetupLang::ZhTW;
        }
        return SetupLang::ZhCN;
    }
    if (prim == LANG_RUSSIAN)    return SetupLang::Ru;
    if (prim == LANG_SPANISH)    return SetupLang::Es;
    if (prim == LANG_PORTUGUESE) return SetupLang::Pt;
    if (prim == LANG_FRENCH)     return SetupLang::Fr;
    if (prim == LANG_GERMAN)     return SetupLang::De;
    if (prim == LANG_JAPANESE)   return SetupLang::Ja;
    if (prim == LANG_KOREAN)     return SetupLang::Ko;
    return SetupLang::En;
}

inline SetupLang detect_system_setup_lang() {
    wchar_t loc[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH) > 0 && loc[0] != L'\0') {
        std::wstring low = loc;
        for (auto& ch : low) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (low.rfind(L"zh", 0) == 0 || low.rfind(L"ru", 0) == 0 || low.rfind(L"es", 0) == 0 ||
            low.rfind(L"pt", 0) == 0 || low.rfind(L"fr", 0) == 0 || low.rfind(L"de", 0) == 0 ||
            low.rfind(L"ja", 0) == 0 || low.rfind(L"ko", 0) == 0 || low.rfind(L"en", 0) == 0) {
            return locale_name_to_setup_lang(low);
        }
    }
    return lang_id_to_setup_lang(GetUserDefaultUILanguage());
}

inline constexpr const wchar_t* kSuiteDirName = L"bg2foa-tools";
inline constexpr const wchar_t* kAppDirName   = L"FileGather";
inline constexpr const wchar_t* kDefaultProgramFilesFallback = L"C:\\Program Files";

inline std::wstring trim_ws(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

inline bool parse_setup_lang_override(const std::wstring& raw, SetupLang& out) {
    std::wstring s = trim_ws(raw);
    for (auto& ch : s) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    if (s == L"zh-cn" || s == L"zh_cn" || s == L"zh-hans" || s == L"zh") { out = SetupLang::ZhCN; return true; }
    if (s == L"zh-tw" || s == L"zh_tw" || s == L"zh-hk" || s == L"zh-mo" || s == L"zh-hant") { out = SetupLang::ZhTW; return true; }
    if (s == L"en" || s == L"en-us" || s == L"en_us") { out = SetupLang::En; return true; }
    if (s == L"ru" || s == L"ru-ru" || s == L"ru_ru") { out = SetupLang::Ru; return true; }
    if (s == L"es" || s == L"es-es" || s == L"es_es") { out = SetupLang::Es; return true; }
    if (s == L"pt" || s == L"pt-br" || s == L"pt_br" || s == L"pt-pt") { out = SetupLang::Pt; return true; }
    if (s == L"fr" || s == L"fr-fr" || s == L"fr_fr") { out = SetupLang::Fr; return true; }
    if (s == L"de" || s == L"de-de" || s == L"de_de") { out = SetupLang::De; return true; }
    if (s == L"ja" || s == L"ja-jp" || s == L"ja_jp") { out = SetupLang::Ja; return true; }
    if (s == L"ko" || s == L"ko-kr" || s == L"ko_kr") { out = SetupLang::Ko; return true; }
    return false;
}

inline std::wstring to_lower_ascii(std::wstring s) {
    for (auto& ch : s) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return s;
}

inline std::wstring normalize_seps(std::wstring s) {
    for (auto& ch : s) {
        if (ch == L'/') ch = L'\\';
    }
    return s;
}

inline bool is_drive_root(const std::wstring& p) {
    return p.size() == 3 &&
           ((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) &&
           p[1] == L':' && p[2] == L'\\';
}

inline std::wstring strip_trailing_sep(std::wstring p) {
    if (p.empty()) return p;
    while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) {
        if (is_drive_root(p)) return p;
        p.pop_back();
    }
    return p;
}

inline std::wstring make_default_install_dir(const std::wstring& program_files_dir) {
    std::wstring base = trim_ws(program_files_dir);
    if (base.empty()) {
        base = kDefaultProgramFilesFallback;
    } else {
        base = normalize_seps(std::move(base));
        base = strip_trailing_sep(std::move(base));
        if (base.empty()) base = kDefaultProgramFilesFallback;
    }
    if (is_drive_root(base)) {
        return base + kSuiteDirName + L"\\" + kAppDirName;
    }
    return base + L"\\" + kSuiteDirName + L"\\" + kAppDirName;
}

inline bool ends_with_component(const std::wstring& path_no_trail, const wchar_t* comp) {
    if (path_no_trail.empty() || !comp || !*comp) return false;
    std::wstring low_path = to_lower_ascii(path_no_trail);
    std::wstring low_comp = to_lower_ascii(comp);
    if (low_path.size() < low_comp.size()) return false;
    if (low_path.compare(low_path.size() - low_comp.size(), low_comp.size(), low_comp) != 0) {
        return false;
    }
    if (low_path.size() == low_comp.size()) return true;
    return low_path[low_path.size() - low_comp.size() - 1] == L'\\';
}

inline bool ends_with_suite_and_app(const std::wstring& path_no_trail) {
    std::wstring suffix = std::wstring(kSuiteDirName) + L"\\" + kAppDirName;
    std::wstring low_path = to_lower_ascii(path_no_trail);
    std::wstring low_suf  = to_lower_ascii(suffix);
    if (low_path.size() < low_suf.size()) return false;
    if (low_path.compare(low_path.size() - low_suf.size(), low_suf.size(), low_suf) != 0) {
        return false;
    }
    if (low_path.size() == low_suf.size()) return true;
    return low_path[low_path.size() - low_suf.size() - 1] == L'\\';
}

inline std::wstring build_browse_install_dir(const std::wstring& selected_dir) {
    std::wstring s = trim_ws(selected_dir);
    if (s.empty()) return {};
    s = normalize_seps(std::move(s));
    s = strip_trailing_sep(std::move(s));
    if (s.empty() || (s.size() == 2 && s[0] == L'\\' && s[1] == L'\\')) return {};

    if (ends_with_suite_and_app(s)) {
        return s;
    }
    if (ends_with_component(s, kSuiteDirName)) {
        return is_drive_root(s) ? (s + kAppDirName) : (s + L"\\" + kAppDirName);
    }
    if (is_drive_root(s)) {
        return s + kSuiteDirName + L"\\" + kAppDirName;
    }
    return s + L"\\" + kSuiteDirName + L"\\" + kAppDirName;
}

// Direct input-box install path: preserve user's path without appending or rewriting.
inline std::wstring resolve_manual_install_dir(const std::wstring& input_text) {
    return trim_ws(input_text);
}

inline bool is_legacy_default_install_dir(const std::wstring& dir,
                                          const std::wstring& program_files_dir,
                                          const std::wstring& program_files_x86_dir) {
    std::wstring cleaned = to_lower_ascii(strip_trailing_sep(normalize_seps(trim_ws(dir))));
    if (cleaned.empty()) return false;

    auto matches_pf_app = [&](const std::wstring& pf) -> bool {
        std::wstring b = to_lower_ascii(strip_trailing_sep(normalize_seps(trim_ws(pf))));
        if (b.empty()) return false;
        std::wstring legacy = is_drive_root(b) ? (b + to_lower_ascii(kAppDirName))
                                               : (b + L"\\" + to_lower_ascii(kAppDirName));
        return cleaned == legacy;
    };

    if (matches_pf_app(program_files_dir)) return true;
    if (matches_pf_app(program_files_x86_dir)) return true;
    if (cleaned == L"c:\\program files\\filegather") return true;
    if (cleaned == L"c:\\program files (x86)\\filegather") return true;
    return false;
}

inline std::wstring normalize_for_compare(std::wstring s) {
    s = normalize_seps(trim_ws(std::move(s)));
    if (s.empty()) return {};
    std::error_code ec;
    std::filesystem::path p(s);
    std::filesystem::path abs_p = std::filesystem::absolute(p, ec);
    if (ec || abs_p.empty()) abs_p = p;
    std::wstring res = strip_trailing_sep(abs_p.lexically_normal().wstring());
    return to_lower_ascii(std::move(res));
}

inline bool is_same_install_path(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return false;
    return normalize_for_compare(a) == normalize_for_compare(b);
}

// Returns the parent directory if and only if it is a bg2foa-tools folder.
inline std::wstring bg2foa_suite_parent_dir(const std::wstring& install_dir) {
    std::wstring cleaned = strip_trailing_sep(normalize_seps(trim_ws(install_dir)));
    if (cleaned.empty()) return {};
    size_t pos = cleaned.find_last_of(L'\\');
    if (pos == std::wstring::npos) return {};
    std::wstring parent = (pos == 2 && cleaned[1] == L':') ? cleaned.substr(0, 3) : cleaned.substr(0, pos);
    if (parent.empty()) return {};
    std::wstring parent_no_trail = strip_trailing_sep(parent);
    if (ends_with_component(parent_no_trail, kSuiteDirName)) {
        return parent_no_trail;
    }
    return {};
}

} // namespace fg::setup_path
