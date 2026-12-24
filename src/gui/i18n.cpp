#include "i18n.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>

namespace fg::gui {

namespace {

constexpr const wchar_t* kRegPrefsKey = L"Software\\FileGather";
constexpr const wchar_t* kRegLangVal  = L"Language";

bool eq_ascii(const wchar_t* a, const wchar_t* b) {
    return a && b && _wcsicmp(a, b) == 0;
}

bool starts_with_ci(const std::wstring& s, const wchar_t* prefix) {
    size_t n = std::wcslen(prefix);
    return s.size() >= n && _wcsnicmp(s.c_str(), prefix, n) == 0;
}

} // namespace

LangMode load_lang_mode() {
    // 默认简体中文（未保存用户偏好时）
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPrefsKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t buf[32]{};
        DWORD sz = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, kRegLangVal, nullptr, &type,
                             reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS &&
            type == REG_SZ) {
            RegCloseKey(hKey);
            if (eq_ascii(buf, L"zh-TW") || eq_ascii(buf, L"zh-HK") ||
                eq_ascii(buf, L"zh-MO") || eq_ascii(buf, L"zh-Hant")) return LangMode::ZhTW;
            if (eq_ascii(buf, L"en-US") || eq_ascii(buf, L"en")) return LangMode::EnUS;
            if (eq_ascii(buf, L"ru-RU") || eq_ascii(buf, L"ru")) return LangMode::RuRU;
            if (eq_ascii(buf, L"es-ES") || eq_ascii(buf, L"es")) return LangMode::EsES;
            if (eq_ascii(buf, L"pt-BR") || eq_ascii(buf, L"pt-PT") || eq_ascii(buf, L"pt")) return LangMode::PtBR;
            if (eq_ascii(buf, L"fr-FR") || eq_ascii(buf, L"fr")) return LangMode::FrFR;
            if (eq_ascii(buf, L"de-DE") || eq_ascii(buf, L"de")) return LangMode::DeDE;
            if (eq_ascii(buf, L"ja-JP") || eq_ascii(buf, L"ja")) return LangMode::JaJP;
            if (eq_ascii(buf, L"ko-KR") || eq_ascii(buf, L"ko")) return LangMode::KoKR;
            if (eq_ascii(buf, L"system")) return LangMode::System;
            return LangMode::ZhCN;
        }
        RegCloseKey(hKey);
    }
    return LangMode::ZhCN;
}

void save_lang_mode(LangMode mode) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegPrefsKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return;
    }
    const wchar_t* val = L"zh-CN";
    switch (mode) {
        case LangMode::ZhTW:   val = L"zh-TW"; break;
        case LangMode::EnUS:   val = L"en-US"; break;
        case LangMode::RuRU:   val = L"ru-RU"; break;
        case LangMode::EsES:   val = L"es-ES"; break;
        case LangMode::PtBR:   val = L"pt-BR"; break;
        case LangMode::FrFR:   val = L"fr-FR"; break;
        case LangMode::DeDE:   val = L"de-DE"; break;
        case LangMode::JaJP:   val = L"ja-JP"; break;
        case LangMode::KoKR:   val = L"ko-KR"; break;
        case LangMode::System: val = L"system"; break;
        case LangMode::ZhCN:
        default:               val = L"zh-CN"; break;
    }
    RegSetValueExW(hKey, kRegLangVal, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(val),
                   static_cast<DWORD>((std::wcslen(val) + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
}

ActiveLang locale_name_to_lang(const std::wstring& locale_name) {
    if (locale_name.size() >= 2) {
        std::wstring low = locale_name;
        for (auto& ch : low) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (low.rfind(L"zh", 0) == 0) {
            if (low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo" ||
                low.rfind(L"zh-hant", 0) == 0) {
                return ActiveLang::ZhTW;
            }
            return ActiveLang::ZhCN;
        }
        if (low == L"ru" || low.rfind(L"ru-", 0) == 0) return ActiveLang::Ru;
        if (low == L"es" || low.rfind(L"es-", 0) == 0) return ActiveLang::Es;
        if (low == L"pt" || low.rfind(L"pt-", 0) == 0) return ActiveLang::Pt;
        if (low == L"fr" || low.rfind(L"fr-", 0) == 0) return ActiveLang::Fr;
        if (low == L"de" || low.rfind(L"de-", 0) == 0) return ActiveLang::De;
        if (low == L"ja" || low.rfind(L"ja-", 0) == 0) return ActiveLang::Ja;
        if (low == L"ko" || low.rfind(L"ko-", 0) == 0) return ActiveLang::Ko;
        if (low == L"en" || low.rfind(L"en-", 0) == 0) return ActiveLang::En;
    }
    return ActiveLang::En;
}

ActiveLang lang_id_to_active_lang(unsigned short lang_id) {
    WORD prim = PRIMARYLANGID(lang_id);
    WORD sub  = SUBLANGID(lang_id);
    if (prim == LANG_CHINESE) {
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG ||
            sub == SUBLANG_CHINESE_MACAU) {
            return ActiveLang::ZhTW;
        }
        return ActiveLang::ZhCN;
    }
    if (prim == LANG_RUSSIAN)    return ActiveLang::Ru;
    if (prim == LANG_SPANISH)    return ActiveLang::Es;
    if (prim == LANG_PORTUGUESE) return ActiveLang::Pt;
    if (prim == LANG_FRENCH)     return ActiveLang::Fr;
    if (prim == LANG_GERMAN)     return ActiveLang::De;
    if (prim == LANG_JAPANESE)   return ActiveLang::Ja;
    if (prim == LANG_KOREAN)     return ActiveLang::Ko;
    return ActiveLang::En;
}

ActiveLang detect_system_lang() {
    wchar_t loc[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH) > 0 && loc[0] != L'\0') {
        std::wstring low = loc;
        for (auto& ch : low) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (starts_with_ci(low, L"zh") || starts_with_ci(low, L"ru") || starts_with_ci(low, L"es") ||
            starts_with_ci(low, L"pt") || starts_with_ci(low, L"fr") || starts_with_ci(low, L"de") ||
            starts_with_ci(low, L"ja") || starts_with_ci(low, L"ko") || starts_with_ci(low, L"en")) {
            return locale_name_to_lang(low);
        }
    }
    return lang_id_to_active_lang(GetUserDefaultUILanguage());
}

ActiveLang resolve_lang(LangMode mode) {
    switch (mode) {
        case LangMode::ZhCN: return ActiveLang::ZhCN;
        case LangMode::ZhTW: return ActiveLang::ZhTW;
        case LangMode::EnUS: return ActiveLang::En;
        case LangMode::RuRU: return ActiveLang::Ru;
        case LangMode::EsES: return ActiveLang::Es;
        case LangMode::PtBR: return ActiveLang::Pt;
        case LangMode::FrFR: return ActiveLang::Fr;
        case LangMode::DeDE: return ActiveLang::De;
        case LangMode::JaJP: return ActiveLang::Ja;
        case LangMode::KoKR: return ActiveLang::Ko;
        case LangMode::System:
        default:             return detect_system_lang();
    }
}

const LangStrings& get_strings(ActiveLang lang) {
    switch (lang) {
        case ActiveLang::ZhTW: return kZhTWStrings;
        case ActiveLang::En:   return kEnStrings;
        case ActiveLang::Ru:   return kRuStrings;
        case ActiveLang::Es:   return kEsStrings;
        case ActiveLang::Pt:   return kPtStrings;
        case ActiveLang::Fr:   return kFrStrings;
        case ActiveLang::De:   return kDeStrings;
        case ActiveLang::Ja:   return kJaStrings;
        case ActiveLang::Ko:   return kKoStrings;
        case ActiveLang::ZhCN:
        default:               return kZhCNStrings;
    }
}

std::vector<LangMenuOption> get_ordered_language_options() {
    // 规则：简中第一、繁中第二，其余语言按英文名称首字母升序排列
    std::vector<LangMenuOption> opts = {
        { LangMode::ZhCN, kZhCNStrings.lang_zh_cn, "Chinese (Simplified)" },
        { LangMode::ZhTW, kZhTWStrings.lang_zh_tw, "Chinese (Traditional)" },
        { LangMode::EnUS, kEnStrings.lang_en_us,   "English" },
        { LangMode::FrFR, kFrStrings.lang_fr_fr,   "French" },
        { LangMode::DeDE, kDeStrings.lang_de_de,   "German" },
        { LangMode::JaJP, kJaStrings.lang_ja_jp,   "Japanese" },
        { LangMode::KoKR, kKoStrings.lang_ko_kr,   "Korean" },
        { LangMode::PtBR, kPtStrings.lang_pt_br,   "Portuguese" },
        { LangMode::RuRU, kRuStrings.lang_ru_ru,   "Russian" },
        { LangMode::EsES, kEsStrings.lang_es_es,   "Spanish" },
    };
    std::stable_sort(opts.begin(), opts.end(), [](const LangMenuOption& a, const LangMenuOption& b) {
        auto rank = [](LangMode m) -> int {
            if (m == LangMode::ZhCN) return 0;
            if (m == LangMode::ZhTW) return 1;
            return 2;
        };
        int ra = rank(a.mode);
        int rb = rank(b.mode);
        if (ra != rb) return ra < rb;
        if (ra == 2) {
            const unsigned char* pa = reinterpret_cast<const unsigned char*>(a.en_sort_key);
            const unsigned char* pb = reinterpret_cast<const unsigned char*>(b.en_sort_key);
            while (*pa && *pb) {
                unsigned char ca = *pa;
                unsigned char cb = *pb;
                if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
                if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
                if (ca != cb) return ca < cb;
                ++pa;
                ++pb;
            }
            return *pa < *pb;
        }
        return false;
    });
    return opts;
}

const wchar_t* ui_font_family(ActiveLang lang) {
    switch (lang) {
        case ActiveLang::ZhCN: return L"Microsoft YaHei UI";
        case ActiveLang::ZhTW: return L"Microsoft JhengHei UI";
        case ActiveLang::Ja:   return L"Yu Gothic UI";
        case ActiveLang::Ko:   return L"Malgun Gothic";
        case ActiveLang::En:
        case ActiveLang::Ru:
        case ActiveLang::Es:
        case ActiveLang::Pt:
        case ActiveLang::Fr:
        case ActiveLang::De:
        default:               return L"Segoe UI";
    }
}

UiLang active_to_core_lang(ActiveLang lang) {
    switch (lang) {
        case ActiveLang::ZhTW: return UiLang::ZhTW;
        case ActiveLang::En:   return UiLang::En;
        case ActiveLang::Ru:   return UiLang::Ru;
        case ActiveLang::Es:   return UiLang::Es;
        case ActiveLang::Pt:   return UiLang::Pt;
        case ActiveLang::Fr:   return UiLang::Fr;
        case ActiveLang::De:   return UiLang::De;
        case ActiveLang::Ja:   return UiLang::Ja;
        case ActiveLang::Ko:   return UiLang::Ko;
        case ActiveLang::ZhCN:
        default:               return UiLang::ZhCN;
    }
}

} // namespace fg::gui
