#pragma once

#include "types.hpp"

#include <string>

namespace fg {

inline const wchar_t* tr10(UiLang lang,
                           const wchar_t* zh_cn,
                           const wchar_t* zh_tw,
                           const wchar_t* en,
                           const wchar_t* ru,
                           const wchar_t* es,
                           const wchar_t* pt,
                           const wchar_t* fr,
                           const wchar_t* de,
                           const wchar_t* ja,
                           const wchar_t* ko) {
    switch (lang) {
        case UiLang::ZhTW: return zh_tw;
        case UiLang::En:   return en;
        case UiLang::Ru:   return ru;
        case UiLang::Es:   return es;
        case UiLang::Pt:   return pt;
        case UiLang::Fr:   return fr;
        case UiLang::De:   return de;
        case UiLang::Ja:   return ja;
        case UiLang::Ko:   return ko;
        case UiLang::ZhCN:
        default:           return zh_cn;
    }
}

inline std::wstring format_entry_type_label(UiLang lang, bool is_dir, const std::wstring& ext_clean) {
    if (is_dir) {
        return tr10(lang,
                    L"文件夹", L"資料夾", L"Folder", L"Папка",
                    L"Carpeta", L"Pasta", L"Dossier", L"Ordner", L"フォルダー", L"폴더");
    }
    if (ext_clean.empty()) {
        return tr10(lang,
                    L"文件", L"檔案", L"File", L"Файл",
                    L"Archivo", L"Arquivo", L"Fichier", L"Datei", L"ファイル", L"파일");
    }
    std::wstring up;
    up.reserve(ext_clean.size());
    for (wchar_t ch : ext_clean) {
        if (ch >= L'a' && ch <= L'z') up.push_back(static_cast<wchar_t>(ch - L'a' + L'A'));
        else up.push_back(ch);
    }
    switch (lang) {
        case UiLang::En:   return up + L" File";
        case UiLang::Ru:   return up + L" файл";
        case UiLang::Es:   return up + L" archivo";
        case UiLang::Pt:   return up + L" arquivo";
        case UiLang::Fr:   return up + L" fichier";
        case UiLang::De:   return up + L" Datei";
        case UiLang::Ja:   return up + L" ファイル";
        case UiLang::Ko:   return up + L" 파일";
        case UiLang::ZhTW: return up + L" 檔案";
        case UiLang::ZhCN:
        default:           return up + L" 文件";
    }
}

} // namespace fg
