#include "cli.hpp"

#include "../core/gather.hpp"
#include "../core/i18n_core.hpp"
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

bool parse_cli_lang(const std::wstring& s, UiLang& out) {
    std::wstring l = to_lower_ascii(s);
    if (l == L"zh-cn" || l == L"zh_cn" || l == L"zh-hans" || l == L"zh") { out = UiLang::ZhCN; return true; }
    if (l == L"zh-tw" || l == L"zh_tw" || l == L"zh-hk" || l == L"zh-mo" || l == L"zh-hant") { out = UiLang::ZhTW; return true; }
    if (l == L"en" || l == L"en-us" || l == L"en_us") { out = UiLang::En; return true; }
    if (l == L"ru" || l == L"ru-ru" || l == L"ru_ru") { out = UiLang::Ru; return true; }
    if (l == L"es" || l == L"es-es" || l == L"es_es") { out = UiLang::Es; return true; }
    if (l == L"pt" || l == L"pt-br" || l == L"pt_br" || l == L"pt-pt") { out = UiLang::Pt; return true; }
    if (l == L"fr" || l == L"fr-fr" || l == L"fr_fr") { out = UiLang::Fr; return true; }
    if (l == L"de" || l == L"de-de" || l == L"de_de") { out = UiLang::De; return true; }
    if (l == L"ja" || l == L"ja-jp" || l == L"ja_jp") { out = UiLang::Ja; return true; }
    if (l == L"ko" || l == L"ko-kr" || l == L"ko_kr") { out = UiLang::Ko; return true; }
    return false;
}

UiLang detect_cli_lang() {
    wchar_t loc[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH) > 0 && loc[0] != L'\0') {
        std::wstring low = to_lower_ascii(loc);
        if (low.rfind(L"zh", 0) == 0) {
            if (low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo" || low.rfind(L"zh-hant", 0) == 0) {
                return UiLang::ZhTW;
            }
            return UiLang::ZhCN;
        }
        if (low == L"ru" || low.rfind(L"ru-", 0) == 0) return UiLang::Ru;
        if (low == L"es" || low.rfind(L"es-", 0) == 0) return UiLang::Es;
        if (low == L"pt" || low.rfind(L"pt-", 0) == 0) return UiLang::Pt;
        if (low == L"fr" || low.rfind(L"fr-", 0) == 0) return UiLang::Fr;
        if (low == L"de" || low.rfind(L"de-", 0) == 0) return UiLang::De;
        if (low == L"ja" || low.rfind(L"ja-", 0) == 0) return UiLang::Ja;
        if (low == L"ko" || low.rfind(L"ko-", 0) == 0) return UiLang::Ko;
        if (low == L"en" || low.rfind(L"en-", 0) == 0) return UiLang::En;
    }
    LANGID lid = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(lid) == LANG_CHINESE) {
        WORD sub = SUBLANGID(lid);
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU) {
            return UiLang::ZhTW;
        }
        return UiLang::ZhCN;
    }
    if (PRIMARYLANGID(lid) == LANG_RUSSIAN)    return UiLang::Ru;
    if (PRIMARYLANGID(lid) == LANG_SPANISH)    return UiLang::Es;
    if (PRIMARYLANGID(lid) == LANG_PORTUGUESE) return UiLang::Pt;
    if (PRIMARYLANGID(lid) == LANG_FRENCH)     return UiLang::Fr;
    if (PRIMARYLANGID(lid) == LANG_GERMAN)     return UiLang::De;
    if (PRIMARYLANGID(lid) == LANG_JAPANESE)   return UiLang::Ja;
    if (PRIMARYLANGID(lid) == LANG_KOREAN)     return UiLang::Ko;
    return UiLang::En;
}

UiLang parse_lang_arg_or_default(int argc, wchar_t** argv) {
    UiLang lang = detect_cli_lang();
    if (!argv) return lang;
    for (int i = 2; i < argc; ++i) {
        std::wstring a = argv[i];
        if ((a == L"--lang" || a == L"-l") && i + 1 < argc) {
            parse_cli_lang(argv[++i], lang);
        } else if (a.rfind(L"--lang=", 0) == 0) {
            parse_cli_lang(a.substr(7), lang);
        }
    }
    return lang;
}

void print_help(UiLang lang) {
    std::wstring ver = u8w(kVersionString);
    if (lang == UiLang::ZhTW) {
        cli_out(
            L"檔案歸集器 (FileGather) " + ver + L" (GPLv3)\n"
            L"用法:\n"
            L"  FileGather.exe                                      啟動圖形介面 (GUI)\n"
            L"  FileGather.exe [source_dir]                         開啟 GUI 並指定來源目錄\n"
            L"  FileGather.exe gather -s <來源目錄> -t <目標目錄> -e <副檔名> [選項]\n"
            L"  FileGather.exe scan   -s <來源目錄> [-e <副檔名>] [選項]\n"
            L"  FileGather.exe --version                            顯示版本與架構資訊\n"
            L"  FileGather.exe --help                               顯示本說明資訊\n"
            L"\n"
            L"gather 選項:\n"
            L"  -s, --source <dir>       來源資料夾路徑（必填，支援本機路徑或手機儲存空間 mtp://手機名/儲存名）\n"
            L"  -t, --target <dir>       目標資料夾路徑（可與來源相同，支援本機或手機儲存空間；必填）\n"
            L"  -e, --ext <list>         副檔名清單，如 \".jpg,.png\" 或 \"*.*\"\n"
            L"  --preset <type>          預設類型: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           僅掃描目前資料夾（不含子資料夾）\n"
            L"  --mode <move|copy>       歸集方式: move 移動（預設）| copy 複製\n"
            L"  --conflict <policy>      重名處理: rename（預設）| skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        存放結構: flat 平鋪（預設）| by-ext 按副檔名分子目錄\n"
            L"  --cleanup-empty          移動完成後清理來源子目錄中的空資料夾\n"
            L"  --skip-same-size         跳過目標目錄中已存在同名且同大小的檔案\n"
            L"  --lang <locale>          介面語言: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              簡潔輸出（僅輸出最終統計）\n"
            L"  --json                   以 JSON 格式輸出結果\n"
            L"\n"
            L"scan 選項:\n"
            L"  -s, --source <dir>       來源資料夾路徑（必填，支援本機路徑或手機儲存空間 mtp://手機名/儲存名）\n"
            L"  -e, --ext <list>         副檔名清單，如 \".pdf,.docx\" 或 \"*.*\"\n"
            L"  --preset <type>          預設類型: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           僅掃描目前資料夾（不含子資料夾）\n"
            L"  --lang <locale>          介面語言: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   以 JSON 格式輸出符合檔案清單\n"
        );
        return;
    }
    if (lang == UiLang::En) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Usage:\n"
            L"  FileGather.exe                                      Launch graphical interface (GUI)\n"
            L"  FileGather.exe [source_dir]                         Open GUI with a source folder\n"
            L"  FileGather.exe gather -s <src> -t <dst> -e <ext> [options]\n"
            L"  FileGather.exe scan   -s <src> [-e <ext>] [options]\n"
            L"  FileGather.exe --version                            Show version and architecture\n"
            L"  FileGather.exe --help                               Show this help message\n"
            L"\n"
            L"gather options:\n"
            L"  -s, --source <dir>       Source folder path (local path or mtp://phone/storage)\n"
            L"  -t, --target <dir>       Target folder path (may equal source; local or mtp://...)\n"
            L"  -e, --ext <list>         Extensions such as \".jpg,.png\" or \"*.*\"\n"
            L"  --preset <type>          Preset: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Scan current folder only (exclude subfolders)\n"
            L"  --mode <move|copy>       Action: move (default) | copy\n"
            L"  --conflict <policy>      Duplicates: rename (default) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Layout: flat (default) | by-ext\n"
            L"  --cleanup-empty          Remove empty source subfolders after moving\n"
            L"  --skip-same-size         Skip existing files with identical name and size\n"
            L"  --lang <locale>          Output language: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              Quiet output (final summary only)\n"
            L"  --json                   Output results as JSON\n"
            L"\n"
            L"scan options:\n"
            L"  -s, --source <dir>       Source folder path (local path or mtp://phone/storage)\n"
            L"  -e, --ext <list>         Extensions such as \".pdf,.docx\" or \"*.*\"\n"
            L"  --preset <type>          Preset: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Scan current folder only (exclude subfolders)\n"
            L"  --lang <locale>          Output language: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   Output matched files list as JSON\n"
        );
        return;
    }
    if (lang == UiLang::Ru) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Использование:\n"
            L"  FileGather.exe                                      Запуск графического интерфейса (GUI)\n"
            L"  FileGather.exe [source_dir]                         Открыть GUI с указанной исходной папкой\n"
            L"  FileGather.exe gather -s <источник> -t <цель> -e <расш.> [параметры]\n"
            L"  FileGather.exe scan   -s <источник> [-e <расш.>] [параметры]\n"
            L"  FileGather.exe --version                            Показать версию и архитектуру\n"
            L"  FileGather.exe --help                               Показать эту справку\n"
            L"\n"
            L"Параметры gather:\n"
            L"  -s, --source <dir>       Путь к исходной папке (локальный или mtp://телефон/память)\n"
            L"  -t, --target <dir>       Путь к целевой папке (может совпадать с источником)\n"
            L"  -e, --ext <list>         Расширения, напр. \".jpg,.png\" или \"*.*\"\n"
            L"  --preset <type>          Набор: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Сканировать только текущую папку (без подпапок)\n"
            L"  --mode <move|copy>       Действие: move переместить (по умолч.) | copy копировать\n"
            L"  --conflict <policy>      Совпадения: rename (по умолч.) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Структура: flat (по умолч.) | by-ext по расширениям\n"
            L"  --cleanup-empty          Удалять пустые подпапки источника после перемещения\n"
            L"  --skip-same-size         Пропускать файлы с одинаковым именем и размером\n"
            L"  --lang <locale>          Язык вывода: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              Краткий вывод (только итоговая статистика)\n"
            L"  --json                   Вывод результата в формате JSON\n"
            L"\n"
            L"Параметры scan:\n"
            L"  -s, --source <dir>       Путь к исходной папке (локальный или mtp://телефон/память)\n"
            L"  -e, --ext <list>         Расширения, напр. \".pdf,.docx\" или \"*.*\"\n"
            L"  --preset <type>          Набор: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Сканировать только текущую папку (без подпапок)\n"
            L"  --lang <locale>          Язык вывода: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   Вывод списка найденных файлов в JSON\n"
        );
        return;
    }
    if (lang == UiLang::Es) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Uso:\n"
            L"  FileGather.exe                                      Iniciar interfaz gráfica (GUI)\n"
            L"  FileGather.exe [source_dir]                         Abrir GUI con carpeta de origen\n"
            L"  FileGather.exe gather -s <origen> -t <destino> -e <ext> [opciones]\n"
            L"  FileGather.exe scan   -s <origen> [-e <ext>] [opciones]\n"
            L"  FileGather.exe --version                            Mostrar versión y arquitectura\n"
            L"  FileGather.exe --help                               Mostrar esta ayuda\n"
            L"\n"
            L"Opciones de gather:\n"
            L"  -s, --source <dir>       Ruta de carpeta de origen (local o mtp://telefono/almacen)\n"
            L"  -t, --target <dir>       Ruta de carpeta de destino (local o mtp://...)\n"
            L"  -e, --ext <list>         Extensiones como \".jpg,.png\" o \"*.*\"\n"
            L"  --preset <type>          Preajuste: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Solo carpeta actual (sin subcarpetas)\n"
            L"  --mode <move|copy>       Acción: move mover (predet.) | copy copiar\n"
            L"  --conflict <policy>      Duplicados: rename (predet.) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Estructura: flat (predet.) | by-ext por extensión\n"
            L"  --cleanup-empty          Limpiar subcarpetas vacías tras mover\n"
            L"  --skip-same-size         Omitir archivos con mismo nombre y tamaño\n"
            L"  --lang <locale>          Idioma: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              Salida resumida (solo totales)\n"
            L"  --json                   Salida en formato JSON\n"
            L"\n"
            L"Opciones de scan:\n"
            L"  -s, --source <dir>       Ruta de carpeta de origen (local o mtp://telefono/almacen)\n"
            L"  -e, --ext <list>         Extensiones como \".pdf,.docx\" o \"*.*\"\n"
            L"  --preset <type>          Preajuste: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Solo carpeta actual (sin subcarpetas)\n"
            L"  --lang <locale>          Idioma: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   Lista de archivos en formato JSON\n"
        );
        return;
    }
    if (lang == UiLang::Pt) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Uso:\n"
            L"  FileGather.exe                                      Iniciar interface gráfica (GUI)\n"
            L"  FileGather.exe [source_dir]                         Abrir GUI com pasta de origem\n"
            L"  FileGather.exe gather -s <origem> -t <destino> -e <ext> [opções]\n"
            L"  FileGather.exe scan   -s <origem> [-e <ext>] [opções]\n"
            L"  FileGather.exe --version                            Mostrar versão e arquitetura\n"
            L"  FileGather.exe --help                               Mostrar esta ajuda\n"
            L"\n"
            L"Opções de gather:\n"
            L"  -s, --source <dir>       Caminho da pasta de origem (local ou mtp://telefone/armazenamento)\n"
            L"  -t, --target <dir>       Caminho da pasta de destino (local ou mtp://...)\n"
            L"  -e, --ext <list>         Extensões como \".jpg,.png\" ou \"*.*\"\n"
            L"  --preset <type>          Predefinição: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Apenas pasta atual (sem subpastas)\n"
            L"  --mode <move|copy>       Ação: move mover (padrão) | copy copiar\n"
            L"  --conflict <policy>      Duplicados: rename (padrão) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Estrutura: flat (padrão) | by-ext por extensão\n"
            L"  --cleanup-empty          Limpar subpastas vazias após mover\n"
            L"  --skip-same-size         Ignorar arquivos com mesmo nome e tamanho\n"
            L"  --lang <locale>          Idioma: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              Saída resumida (apenas totais)\n"
            L"  --json                   Saída em formato JSON\n"
            L"\n"
            L"Opções de scan:\n"
            L"  -s, --source <dir>       Caminho da pasta de origem (local ou mtp://telefone/armazenamento)\n"
            L"  -e, --ext <list>         Extensões como \".pdf,.docx\" ou \"*.*\"\n"
            L"  --preset <type>          Predefinição: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Apenas pasta atual (sem subpastas)\n"
            L"  --lang <locale>          Idioma: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   Lista de arquivos em formato JSON\n"
        );
        return;
    }
    if (lang == UiLang::Fr) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Utilisation :\n"
            L"  FileGather.exe                                      Lancer l'interface graphique (GUI)\n"
            L"  FileGather.exe [source_dir]                         Ouvrir la GUI avec un dossier source\n"
            L"  FileGather.exe gather -s <source> -t <cible> -e <ext> [options]\n"
            L"  FileGather.exe scan   -s <source> [-e <ext>] [options]\n"
            L"  FileGather.exe --version                            Afficher la version et l'architecture\n"
            L"  FileGather.exe --help                               Afficher cette aide\n"
            L"\n"
            L"Options de gather :\n"
            L"  -s, --source <dir>       Dossier source (chemin local ou mtp://telephone/stockage)\n"
            L"  -t, --target <dir>       Dossier cible (local ou mtp://...)\n"
            L"  -e, --ext <list>         Extensions telles que \".jpg,.png\" ou \"*.*\"\n"
            L"  --preset <type>          Préréglage : image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Dossier actuel uniquement (sans sous-dossiers)\n"
            L"  --mode <move|copy>       Action : move déplacer (défaut) | copy copier\n"
            L"  --conflict <policy>      Doublons : rename (défaut) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Structure : flat (défaut) | by-ext par extension\n"
            L"  --cleanup-empty          Nettoyer les sous-dossiers vides après déplacement\n"
            L"  --skip-same-size         Ignorer les fichiers de même nom et taille\n"
            L"  --lang <locale>          Langue : zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              Sortie concise (totaux uniquement)\n"
            L"  --json                   Sortie au format JSON\n"
            L"\n"
            L"Options de scan :\n"
            L"  -s, --source <dir>       Dossier source (chemin local ou mtp://telephone/stockage)\n"
            L"  -e, --ext <list>         Extensions telles que \".pdf,.docx\" ou \"*.*\"\n"
            L"  --preset <type>          Préréglage : image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Dossier actuel uniquement (sans sous-dossiers)\n"
            L"  --lang <locale>          Langue : zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   Liste des fichiers au format JSON\n"
        );
        return;
    }
    if (lang == UiLang::De) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"Verwendung:\n"
            L"  FileGather.exe                                      Grafische Oberfläche (GUI) starten\n"
            L"  FileGather.exe [source_dir]                         GUI mit Quellordner öffnen\n"
            L"  FileGather.exe gather -s <Quelle> -t <Ziel> -e <Endung> [Optionen]\n"
            L"  FileGather.exe scan   -s <Quelle> [-e <Endung>] [Optionen]\n"
            L"  FileGather.exe --version                            Version und Architektur anzeigen\n"
            L"  FileGather.exe --help                               Diese Hilfe anzeigen\n"
            L"\n"
            L"gather-Optionen:\n"
            L"  -s, --source <dir>       Quellordner (lokal oder mtp://telefon/speicher)\n"
            L"  -t, --target <dir>       Zielordner (lokal oder mtp://...)\n"
            L"  -e, --ext <list>         Erweiterungen wie \".jpg,.png\" oder \"*.*\"\n"
            L"  --preset <type>          Voreinstellung: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Nur aktueller Ordner (ohne Unterordner)\n"
            L"  --mode <move|copy>       Aktion: move verschieben (Standard) | copy kopieren\n"
            L"  --conflict <policy>      Duplikate: rename (Standard) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        Struktur: flat (Standard) | by-ext nach Erweiterung\n"
            L"  --cleanup-empty          Leere Unterordner nach Verschieben entfernen\n"
            L"  --skip-same-size         Dateien mit gleichem Namen und Größe überspringen\n"
            L"  --lang <locale>          Sprache: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              Kurzausgabe (nur Zusammenfassung)\n"
            L"  --json                   Ausgabe im JSON-Format\n"
            L"\n"
            L"scan-Optionen:\n"
            L"  -s, --source <dir>       Quellordner (lokal oder mtp://telefon/speicher)\n"
            L"  -e, --ext <list>         Erweiterungen wie \".pdf,.docx\" oder \"*.*\"\n"
            L"  --preset <type>          Voreinstellung: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           Nur aktueller Ordner (ohne Unterordner)\n"
            L"  --lang <locale>          Sprache: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   Dateiliste im JSON-Format\n"
        );
        return;
    }
    if (lang == UiLang::Ja) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"使用方法:\n"
            L"  FileGather.exe                                      グラフィカル画面 (GUI) を起動\n"
            L"  FileGather.exe [source_dir]                         ソースフォルダーを指定して GUI を開く\n"
            L"  FileGather.exe gather -s <ソース> -t <ターゲット> -e <拡張子> [オプション]\n"
            L"  FileGather.exe scan   -s <ソース> [-e <拡張子>] [オプション]\n"
            L"  FileGather.exe --version                            バージョンとアーキテクチャを表示\n"
            L"  FileGather.exe --help                               このヘルプを表示\n"
            L"\n"
            L"gather オプション:\n"
            L"  -s, --source <dir>       ソースフォルダーパス（ローカルまたは mtp://端末/ストレージ）\n"
            L"  -t, --target <dir>       ターゲットフォルダーパス（ソースと同一可）\n"
            L"  -e, --ext <list>         拡張子リスト（例: \".jpg,.png\" または \"*.*\"）\n"
            L"  --preset <type>          プリセット: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           現在のフォルダーのみ（サブフォルダー除外）\n"
            L"  --mode <move|copy>       操作: move 移動（既定）| copy コピー\n"
            L"  --conflict <policy>      重複処理: rename（既定）| skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        保存形式: flat（既定）| by-ext 拡張子別\n"
            L"  --cleanup-empty          移動後にソースの空サブフォルダーを削除\n"
            L"  --skip-same-size         同名同サイズの既存ファイルをスキップ\n"
            L"  --lang <locale>          出力言語: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              簡易出力（最終集計のみ）\n"
            L"  --json                   JSON 形式で出力\n"
            L"\n"
            L"scan オプション:\n"
            L"  -s, --source <dir>       ソースフォルダーパス（ローカルまたは mtp://端末/ストレージ）\n"
            L"  -e, --ext <list>         拡張子リスト（例: \".pdf,.docx\" または \"*.*\"）\n"
            L"  --preset <type>          プリセット: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           現在のフォルダーのみ（サブフォルダー除外）\n"
            L"  --lang <locale>          出力言語: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   一致ファイル一覧を JSON で出力\n"
        );
        return;
    }
    if (lang == UiLang::Ko) {
        cli_out(
            L"FileGather " + ver + L" (GPLv3)\n"
            L"사용법:\n"
            L"  FileGather.exe                                      그래픽 인터페이스(GUI) 실행\n"
            L"  FileGather.exe [source_dir]                         원본 폴더를 지정하여 GUI 열기\n"
            L"  FileGather.exe gather -s <원본> -t <대상> -e <확장자> [옵션]\n"
            L"  FileGather.exe scan   -s <원본> [-e <확장자>] [옵션]\n"
            L"  FileGather.exe --version                            버전 및 아키텍처 표시\n"
            L"  FileGather.exe --help                               이 도움말 표시\n"
            L"\n"
            L"gather 옵션:\n"
            L"  -s, --source <dir>       원본 폴더 경로 (로컬 또는 mtp://휴대폰/저장소)\n"
            L"  -t, --target <dir>       대상 폴더 경로 (원본과 동일 가능)\n"
            L"  -e, --ext <list>         확장자 목록 (예: \".jpg,.png\" 또는 \"*.*\")\n"
            L"  --preset <type>          기본 제공: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           현재 폴더만 검색 (하위 폴더 제외)\n"
            L"  --mode <move|copy>       작업: move 이동(기본) | copy 복사\n"
            L"  --conflict <policy>      중복 처리: rename(기본) | skip | overwrite-newer | overwrite\n"
            L"  --organize <mode>        저장 구조: flat(기본) | by-ext 확장자별\n"
            L"  --cleanup-empty          이동 후 원본의 빈 하위 폴더 정리\n"
            L"  --skip-same-size         이름과 크기가 같은 기존 파일 건너뛰기\n"
            L"  --lang <locale>          출력 언어: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  -q, --quiet              간단 출력 (최종 통계만 표시)\n"
            L"  --json                   JSON 형식으로 출력\n"
            L"\n"
            L"scan 옵션:\n"
            L"  -s, --source <dir>       원본 폴더 경로 (로컬 또는 mtp://휴대폰/저장소)\n"
            L"  -e, --ext <list>         확장자 목록 (예: \".pdf,.docx\" 또는 \"*.*\")\n"
            L"  --preset <type>          기본 제공: image|video|audio|doc|archive|app|code|all\n"
            L"  --no-recursive           현재 폴더만 검색 (하위 폴더 제외)\n"
            L"  --lang <locale>          출력 언어: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
            L"  --json                   일치 파일 목록을 JSON으로 출력\n"
        );
        return;
    }
    cli_out(
        L"文件归集器 (FileGather) " + ver + L" (GPLv3)\n"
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
        L"  --lang <locale>          输出语言: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
        L"  -q, --quiet              简洁输出（仅输出最终统计）\n"
        L"  --json                   以 JSON 格式输出结果\n"
        L"\n"
        L"scan 选项 / Options:\n"
        L"  -s, --source <dir>       来源文件夹路径（必填，支持本地路径或手机存储 mtp://手机名/存储名）\n"
        L"  -e, --ext <list>         扩展名列表，如 \".pdf,.docx\" 或 \"*.*\"\n"
        L"  --preset <type>          预设类型: image|video|audio|doc|archive|app|code|all\n"
        L"  --no-recursive           仅扫描当前文件夹（不含子文件夹）\n"
        L"  --lang <locale>          输出语言: zh-CN|zh-TW|en-US|ru-RU|es-ES|pt-BR|fr-FR|de-DE|ja-JP|ko-KR\n"
        L"  --json                   以 JSON 格式输出匹配文件列表\n"
    );
}

int run_gather_cli(int argc, wchar_t** argv) {
    GatherOptions opt;
    opt.ui_lang = detect_cli_lang();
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
        } else if (a == L"--lang" && i + 1 < argc) {
            parse_cli_lang(argv[++i], opt.ui_lang);
        } else if (a.rfind(L"--lang=", 0) == 0) {
            parse_cli_lang(a.substr(7), opt.ui_lang);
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
            if (!rec.dst_path.empty() && rec.kind != FileOpKind::Skipped) {
                line += L" -> " + rec.dst_path;
            }
            if (!rec.detail.empty()) {
                line += L" (" + rec.detail + L")";
            }
            line += L"\n";
            cli_out(line);
        }
    }

    switch (opt.ui_lang) {
        case UiLang::ZhTW:
            cli_out(L"歸集完成: "
                    + std::wstring(opt.action == GatherAction::Move ? L"移動 " : L"複製 ")
                    + to_wstr(res.moved_count + res.copied_count) + L" 個檔案, 跳過 "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", 清理空目錄 "
                    + to_wstr(res.cleaned_empty_dirs) + L", 失敗 " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::En:
            cli_out(L"Done: "
                    + std::wstring(opt.action == GatherAction::Move ? L"Moved " : L"Copied ")
                    + to_wstr(res.moved_count + res.copied_count) + L" file(s), skipped "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", cleaned "
                    + to_wstr(res.cleaned_empty_dirs) + L" empty dir(s), failed " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::Ru:
            cli_out(L"Готово: "
                    + std::wstring(opt.action == GatherAction::Move ? L"перемещено " : L"скопировано ")
                    + to_wstr(res.moved_count + res.copied_count) + L" файл(ов), пропущено "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", очищено папок "
                    + to_wstr(res.cleaned_empty_dirs) + L", ошибок " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::Es:
            cli_out(L"Completado: "
                    + std::wstring(opt.action == GatherAction::Move ? L"movidos " : L"copiados ")
                    + to_wstr(res.moved_count + res.copied_count) + L" archivo(s), omitidos "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", carpetas limpias "
                    + to_wstr(res.cleaned_empty_dirs) + L", errores " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::Pt:
            cli_out(L"Concluído: "
                    + std::wstring(opt.action == GatherAction::Move ? L"movidos " : L"copiados ")
                    + to_wstr(res.moved_count + res.copied_count) + L" arquivo(s), ignorados "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", pastas limpas "
                    + to_wstr(res.cleaned_empty_dirs) + L", falhas " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::Fr:
            cli_out(L"Terminé : "
                    + std::wstring(opt.action == GatherAction::Move ? L"déplacés " : L"copiés ")
                    + to_wstr(res.moved_count + res.copied_count) + L" fichier(s), ignorés "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", dossiers nettoyés "
                    + to_wstr(res.cleaned_empty_dirs) + L", échecs " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::De:
            cli_out(L"Abgeschlossen: "
                    + std::wstring(opt.action == GatherAction::Move ? L"verschoben " : L"kopiert ")
                    + to_wstr(res.moved_count + res.copied_count) + L" Datei(en), übersprungen "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", bereinigte Ordner "
                    + to_wstr(res.cleaned_empty_dirs) + L", Fehler " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::Ja:
            cli_out(L"完了: "
                    + std::wstring(opt.action == GatherAction::Move ? L"移動 " : L"コピー ")
                    + to_wstr(res.moved_count + res.copied_count) + L" 件、スキップ "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L" 件、空フォルダー削除 "
                    + to_wstr(res.cleaned_empty_dirs) + L" 件、失敗 " + to_wstr(res.failed_count)
                    + L" 件 (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::Ko:
            cli_out(L"완료: "
                    + std::wstring(opt.action == GatherAction::Move ? L"이동 " : L"복사 ")
                    + to_wstr(res.moved_count + res.copied_count) + L"개, 건너뜀 "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L"개, 빈 폴더 정리 "
                    + to_wstr(res.cleaned_empty_dirs) + L"개, 실패 " + to_wstr(res.failed_count)
                    + L"개 (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
        case UiLang::ZhCN:
        default:
            cli_out(L"归集完成 / Done: "
                    + std::wstring(opt.action == GatherAction::Move ? L"移动 " : L"复制 ")
                    + to_wstr(res.moved_count + res.copied_count) + L" 个文件, 跳过 "
                    + to_wstr(res.skipped_same_dir + res.skipped_duplicate) + L", 清理空目录 "
                    + to_wstr(res.cleaned_empty_dirs) + L", 失败 " + to_wstr(res.failed_count)
                    + L" (" + format_size_human(res.total_bytes_processed) + L")\n");
            break;
    }
    return res.failed_count == 0 ? 0 : 1;
}

int run_scan_cli(int argc, wchar_t** argv) {
    GatherOptions opt;
    opt.ui_lang = detect_cli_lang();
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
        } else if (a == L"--lang" && i + 1 < argc) {
            parse_cli_lang(argv[++i], opt.ui_lang);
        } else if (a.rfind(L"--lang=", 0) == 0) {
            parse_cli_lang(a.substr(7), opt.ui_lang);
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

    switch (opt.ui_lang) {
        case UiLang::ZhTW:
            cli_out(L"掃描完成: 掃描 " + to_wstr(sum.scanned_total)
                    + L" 個檔案，符合 " + to_wstr(sum.matched_total) + L" 個 ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::En:
            cli_out(L"Scan complete: scanned " + to_wstr(sum.scanned_total)
                    + L" file(s), matched " + to_wstr(sum.matched_total) + L" ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::Ru:
            cli_out(L"Сканирование завершено: проверено " + to_wstr(sum.scanned_total)
                    + L" файл(ов), найдено " + to_wstr(sum.matched_total) + L" ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::Es:
            cli_out(L"Análisis completado: revisados " + to_wstr(sum.scanned_total)
                    + L" archivo(s), coincidentes " + to_wstr(sum.matched_total) + L" ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::Pt:
            cli_out(L"Verificação concluída: analisados " + to_wstr(sum.scanned_total)
                    + L" arquivo(s), correspondentes " + to_wstr(sum.matched_total) + L" ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::Fr:
            cli_out(L"Analyse terminée : " + to_wstr(sum.scanned_total)
                    + L" fichier(s) analysé(s), " + to_wstr(sum.matched_total) + L" correspondant(s) ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::De:
            cli_out(L"Suche abgeschlossen: " + to_wstr(sum.scanned_total)
                    + L" Datei(en) geprüft, " + to_wstr(sum.matched_total) + L" Treffer ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::Ja:
            cli_out(L"スキャン完了: " + to_wstr(sum.scanned_total)
                    + L" 件中 " + to_wstr(sum.matched_total) + L" 件一致 ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::Ko:
            cli_out(L"검색 완료: 파일 " + to_wstr(sum.scanned_total)
                    + L"개 중 " + to_wstr(sum.matched_total) + L"개 일치 ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
        case UiLang::ZhCN:
        default:
            cli_out(L"扫描完成 / Scan complete: 扫描 " + to_wstr(sum.scanned_total)
                    + L" 个文件，匹配 " + to_wstr(sum.matched_total) + L" 个 ("
                    + format_size_human(sum.matched_bytes) + L")\n");
            break;
    }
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
    UiLang lang = parse_lang_arg_or_default(argc, argv);
    if (cmd == L"--version" || cmd == L"-v" || cmd == L"version") {
#ifdef _WIN64
        const wchar_t* arch = L"x64 (64-bit)";
#else
        const wchar_t* arch = L"x86 (32-bit)";
#endif
#ifdef FG_PORTABLE
        const wchar_t* ed = tr10(lang, L"免安装版", L"可攜版", L"Portable", L"Портативная",
                                  L"Portátil", L"Portátil", L"Portable", L"Portabel", L"ポータブル版", L"포터블 버전");
#else
        const wchar_t* ed = tr10(lang, L"安装版", L"安裝版", L"Installed", L"Установленная",
                                  L"Instalada", L"Instalada", L"Installée", L"Installiert", L"インストール版", L"설치 버전");
#endif
        const wchar_t* name = tr10(lang, L"文件归集器 (FileGather)", L"檔案歸集器 (FileGather)", L"FileGather", L"FileGather",
                                    L"FileGather", L"FileGather", L"FileGather", L"FileGather", L"FileGather", L"FileGather");
        cli_out(std::wstring(name) + L" " + u8w(kVersionString)
                + L" | " + arch + L" | " + ed + L" | GPLv3\n");
        return 0;
    }
    if (cmd == L"--help" || cmd == L"-h" || cmd == L"/?" || cmd == L"help") {
        print_help(lang);
        return 0;
    }
    return -1;
}

} // namespace fg
