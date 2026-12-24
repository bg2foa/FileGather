#pragma once

#include "../core/types.hpp"

#include <string>
#include <vector>

namespace fg::gui {

enum class LangMode {
    ZhCN   = 0, // 简体中文（默认）
    ZhTW   = 1, // 繁體中文
    EnUS   = 2, // English
    RuRU   = 3, // Русский
    EsES   = 4, // Español
    PtBR   = 5, // Português
    FrFR   = 6, // Français
    DeDE   = 7, // Deutsch
    JaJP   = 8, // 日本語
    KoKR   = 9, // 한국어
    System = 10, // 跟随系统 / Follow System
};

enum class ActiveLang {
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

struct LangMenuOption {
    LangMode mode = LangMode::ZhCN;
    const wchar_t* label = L"";
    const char* en_sort_key = "";
};

struct LangStrings {
    ActiveLang lang = ActiveLang::ZhCN;

    // Brand & Header
    const wchar_t* app_title_main;
    const wchar_t* app_brand;
    const wchar_t* app_subtitle;
    const wchar_t* btn_language;
    const wchar_t* btn_about;
    const wchar_t* btn_options;
    const wchar_t* btn_start_gather;
    const wchar_t* btn_stop_gather;
    const wchar_t* lang_system;
    const wchar_t* lang_zh_cn;
    const wchar_t* lang_zh_tw;
    const wchar_t* lang_en_us;
    const wchar_t* lang_ru_ru;
    const wchar_t* lang_es_es;
    const wchar_t* lang_pt_br;
    const wchar_t* lang_fr_fr;
    const wchar_t* lang_de_de;
    const wchar_t* lang_ja_jp;
    const wchar_t* lang_ko_kr;

    // About dialog
    const wchar_t* about_title;
    const wchar_t* about_title_main;
    const wchar_t* about_subtitle;
    const wchar_t* about_version_prefix;
    const wchar_t* about_arch_prefix;
    const wchar_t* about_author;
    const wchar_t* about_github_prefix;
    const wchar_t* about_github_link;
    const wchar_t* about_ok;
    const wchar_t* edition_installed;
    const wchar_t* edition_portable;

    // Gather options button & modal dialog
    const wchar_t* opts_title;
    const wchar_t* lbl_action;
    const wchar_t* act_labels[2];
    const wchar_t* act_short[2];
    const wchar_t* lbl_scope;
    const wchar_t* scope_labels[2];
    const wchar_t* scope_short[2];
    const wchar_t* lbl_conflict;
    const wchar_t* conf_labels[4];
    const wchar_t* lbl_organize;
    const wchar_t* org_labels[2];
    const wchar_t* chk_cleanup_empty;
    const wchar_t* chk_skip_same_size;

    // Unified section: 文件类型与扩展名 / File Types and Extensions
    const wchar_t* opts_sec_type_ext;
    const wchar_t* opts_filetype_hint;
    const wchar_t* preset_labels[8];
    const wchar_t* preset_values[8]; // 带括号的常见扩展名展示文本

    const wchar_t* chk_other_ext;
    const wchar_t* ext_placeholder;
    const wchar_t* err_ext_chars_only;
    const wchar_t* err_ext_other_empty;
    const wchar_t* err_ext_other_invalid;
    const wchar_t* err_no_type_selected;
    const wchar_t* opts_summary_empty;
    const wchar_t* fmt_ext_more_prefix;
    const wchar_t* fmt_ext_more_suffix;
    const wchar_t* fmt_cat_more_prefix;
    const wchar_t* fmt_cat_more_suffix;
    const wchar_t* fmt_custom_ext_mid;
    const wchar_t* fmt_custom_ext_suffix;

    // Upper toolbar icon tooltips
    const wchar_t* tip_scan;
    const wchar_t* tip_filter_match;
    const wchar_t* tip_pick_ext;
    const wchar_t* tip_swap;
    const wchar_t* tip_same_dir;
    const wchar_t* tip_new_target_dir;
    const wchar_t* tip_open_target;
    const wchar_t* tip_export_log;
    const wchar_t* tip_reset_clear;
    const wchar_t* tip_options;

    // Dual panes & middle vertical rail
    const wchar_t* pane_source_title;
    const wchar_t* pane_target_title;
    const wchar_t* btn_phone_storage;
    const wchar_t* tip_browse_folder;
    const wchar_t* tip_new_folder;
    const wchar_t* tip_open_explorer;
    const wchar_t* tip_nav_back;
    const wchar_t* tip_nav_forward;
    const wchar_t* tip_go_up;
    const wchar_t* tip_refresh;
    const wchar_t* tip_send_left_to_right;
    const wchar_t* tip_send_right_to_left;
    const wchar_t* tip_same_dir_rail;
    const wchar_t* tip_refresh_both;

    // Portable phone storage menu & picker
    const wchar_t* menu_phone_connected_header;
    const wchar_t* menu_phone_none_detected;
    const wchar_t* menu_removable_drives_header;
    const wchar_t* menu_back_to_local;
    const wchar_t* menu_browse_phone_folders;
    const wchar_t* menu_refresh_devices;
    const wchar_t* menu_phone_prefix;
    const wchar_t* menu_drive_prefix;
    const wchar_t* dlg_storage_picker_title;
    const wchar_t* tab_local_pc;
    const wchar_t* tab_phone_storage;
    const wchar_t* btn_pick_windows_folder;
    const wchar_t* lbl_local_disk_prefix;
    const wchar_t* lbl_drive_type;
    const wchar_t* lbl_removable_drive_type;
    const wchar_t* lbl_phone_select_prompt;
    const wchar_t* msg_no_phone_connected;
    const wchar_t* msg_phone_open_failed;
    const wchar_t* status_reading_phone;
    const wchar_t* status_phone_connected;
    const wchar_t* status_phone_disconnected_fallback;
    const wchar_t* status_phone_dir_set;
    const wchar_t* status_phone_created_dir;
    const wchar_t* err_phone_create_in_root;
    const wchar_t* lv_phone_device;
    const wchar_t* lv_phone_storage;
    const wchar_t* lv_connected_devices;
    const wchar_t* tip_open_phone_in_explorer;

    // ListView columns & item type labels
    const wchar_t* col_name;
    const wchar_t* col_size;
    const wchar_t* col_modified;
    const wchar_t* col_type;
    const wchar_t* lv_parent_dir;
    const wchar_t* lv_parent_type;
    const wchar_t* lv_folder_type;
    const wchar_t* lv_file_suffix;
    const wchar_t* lv_file_fallback;
    const wchar_t* lv_scan_preview_prefix;

    // Dialog titles
    const wchar_t* dlg_pick_source;
    const wchar_t* dlg_pick_target;
    const wchar_t* dlg_new_folder_title;
    const wchar_t* dlg_new_folder_prompt;
    const wchar_t* dlg_export_log;
    const wchar_t* dlg_log_filter;
    const wchar_t* dlg_log_no_history;
    const wchar_t* log_header_title;
    const wchar_t* log_time_prefix;
    const wchar_t* log_src_prefix;
    const wchar_t* log_dst_prefix;
    const wchar_t* log_action_prefix;
    const wchar_t* log_scope_prefix;
    const wchar_t* log_layout_prefix;
    const wchar_t* log_stats_prefix;
    const wchar_t* log_stat_moved;
    const wchar_t* log_stat_copied;
    const wchar_t* log_stat_skipped;
    const wchar_t* log_stat_cleaned;
    const wchar_t* log_stat_failed;
    const wchar_t* log_stat_bytes;
    const wchar_t* log_rec_moved;
    const wchar_t* log_rec_copied;
    const wchar_t* log_rec_skipped;
    const wchar_t* log_rec_failed;

    // Status & messages
    const wchar_t* status_ready;
    const wchar_t* status_scanning;
    const wchar_t* status_cancelled;
    const wchar_t* status_need_source;
    const wchar_t* status_need_target;
    const wchar_t* status_source_missing;
    const wchar_t* status_target_created_fail;
    const wchar_t* status_invalid_ext;
    const wchar_t* status_no_match;
    const wchar_t* status_pick_file_first;
    const wchar_t* status_same_dir_set;
    const wchar_t* status_swapped;
    const wchar_t* status_sent_to_target;
    const wchar_t* status_sent_to_source;
    const wchar_t* status_dir_refreshed;
    const wchar_t* status_new_folder_ok;
    const wchar_t* status_new_folder_fail;
    const wchar_t* status_open_target_fail;
    const wchar_t* status_log_exported;
    const wchar_t* status_log_export_fail;
    const wchar_t* status_filter_on;
    const wchar_t* status_filter_off;
    const wchar_t* status_ext_picked;
    const wchar_t* status_cleared;
    const wchar_t* status_opts_updated;
    const wchar_t* status_all_in_target;
    const wchar_t* status_gathering_wait_cancel;
    const wchar_t* status_prep_move;
    const wchar_t* status_prep_copy;
    const wchar_t* status_error_generic;
    const wchar_t* status_error_io;

    // Dynamic formatting fragments
    const wchar_t* fmt_scan_prefix;
    const wchar_t* fmt_scan_mid;
    const wchar_t* fmt_scan_suffix;
    const wchar_t* fmt_scan_already_in_target_prefix;
    const wchar_t* fmt_scan_already_in_target_suffix;
    const wchar_t* fmt_done_count_unit;
    const wchar_t* fmt_done_skipped;
    const wchar_t* fmt_done_skipped_unit;
    const wchar_t* fmt_done_empty_cleaned;
    const wchar_t* fmt_done_empty_unit;
    const wchar_t* fmt_done_failed;
    const wchar_t* fmt_done_failed_unit;
    const wchar_t* fmt_pane_items_prefix;
    const wchar_t* fmt_pane_items_suffix;
    const wchar_t* fmt_pane_matched_prefix;
    const wchar_t* fmt_pane_matched_suffix;
    const wchar_t* fmt_pane_last_gathered;
    const wchar_t* fmt_path_missing;
    const wchar_t* fmt_gathering_confirm_cancel;
    const wchar_t* dlg_warn_title;
    const wchar_t* dlg_err_title;
    const wchar_t* dlg_done_title;
    const wchar_t* dlg_info_title;
    const wchar_t* btn_ok;
    const wchar_t* btn_cancel;
};

// Defined across i18n_zh_en_ru.cpp, i18n_eu.cpp, i18n_cjk.cpp
extern const LangStrings kZhCNStrings;
extern const LangStrings kZhTWStrings;
extern const LangStrings kEnStrings;
extern const LangStrings kRuStrings;
extern const LangStrings kEsStrings;
extern const LangStrings kPtStrings;
extern const LangStrings kFrStrings;
extern const LangStrings kDeStrings;
extern const LangStrings kJaStrings;
extern const LangStrings kKoStrings;

LangMode load_lang_mode();
void save_lang_mode(LangMode mode);
ActiveLang detect_system_lang();
ActiveLang locale_name_to_lang(const std::wstring& locale_name);
ActiveLang lang_id_to_active_lang(unsigned short lang_id);
ActiveLang resolve_lang(LangMode mode);
const LangStrings& get_strings(ActiveLang lang);
std::vector<LangMenuOption> get_ordered_language_options();
const wchar_t* ui_font_family(ActiveLang lang);
UiLang active_to_core_lang(ActiveLang lang);

} // namespace fg::gui
