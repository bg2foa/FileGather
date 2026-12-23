#pragma once

#include "i18n.hpp"
#include "theme.hpp"
#include "../core/types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shobjidl.h>

#include <string>
#include <vector>

namespace fg::gui {

struct GatherOptionsConfig {
    int action_idx = 0;            // 0: 移动文件 (剪切), 1: 复制文件
    int scope_idx = 0;             // 0: 包含所有子文件夹（递归）, 1: 仅当前文件夹（不含子文件夹）
    int conflict_idx = 0;          // 0: 自动编号 (+1), 1: 跳过已存在, 2: 仅覆盖较新, 3: 覆盖目标
    int organize_idx = 0;          // 0: 平铺至目标目录, 1: 按扩展名分子目录
    bool cleanup_empty = false;    // 移动后清理空子目录
    bool skip_same_size = false;   // 跳过同名同大小文件

    // Bitmask for 8 predefined categories (bit 0..7; bit 0 = 图片图像 default)
    uint32_t category_mask = 0x1u;
    // Custom "其他" checkbox + text box
    bool other_ext_checked = false;
    std::wstring other_ext_text;
};

void reset_default_options_config(GatherOptionsConfig& cfg);
bool resolve_config_extensions(const GatherOptionsConfig& cfg,
                               ActiveLang lang,
                               bool& out_match_all,
                               std::vector<std::wstring>& out_exts,
                               std::wstring& out_short_desc,
                               std::wstring* out_error_msg = nullptr);

void ensure_com_initialized();

std::wstring pick_folder_dialog(HWND owner, const wchar_t* title,
                                const std::wstring& initial_dir = L"");
bool pick_storage_folder_dialog(HWND owner, UINT dpi, const std::wstring& title,
                                const std::wstring& initial_dir,
                                bool start_on_phone_tab,
                                std::wstring& out_selected_dir,
                                ActiveLang lang);
void open_folder_in_explorer(const std::wstring& path);
bool open_any_path_in_explorer(HWND owner, const std::wstring& path);

std::wstring get_window_text_str(HWND hwnd);
void set_window_text_str(HWND hwnd, const std::wstring& text);

void draw_flat_button(const DRAWITEMSTRUCT& dis, const FlatButtonState& state, HFONT font);
void draw_icon_button(const DRAWITEMSTRUCT& dis, const FlatButtonState& state, UINT dpi);

void show_about_dialog(HWND owner, UINT dpi, const std::wstring& version,
                       const std::wstring& arch, const std::wstring& edition,
                       ActiveLang lang);

bool show_gather_options_dialog(HWND owner, UINT dpi, GatherOptionsConfig& cfg, ActiveLang lang);

enum class DialogAccent {
    Info,    // Blue accent
    Warning, // Red accent
    Error,   // Red accent
};

void show_flat_message_dialog(HWND owner, UINT dpi, const std::wstring& title,
                              const std::wstring& message, DialogAccent accent,
                              ActiveLang lang);

bool show_flat_confirm_dialog(HWND owner, UINT dpi, const std::wstring& title,
                              const std::wstring& message,
                              const std::wstring& confirm_text,
                              const std::wstring& cancel_text,
                              bool danger_confirm,
                              ActiveLang lang);

bool show_flat_input_dialog(HWND owner, UINT dpi, const std::wstring& title,
                            const std::wstring& prompt, std::wstring& inout_value,
                            ActiveLang lang);

// Deterministic flat monochrome/blue hover tooltip for icon buttons
class HoverTooltip {
public:
    bool create(HINSTANCE hinst, HFONT font, UINT dpi);
    void destroy();
    void set_font(HFONT font, UINT dpi);
    void schedule_show(HWND anchor_btn, const std::wstring& text);
    void cancel_and_hide();

private:
    HWND hwnd_tip_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    HWND pending_btn_ = nullptr;
    std::wstring pending_text_;
    std::wstring visible_text_;
    bool visible_ = false;
    static LRESULT CALLBACK TipWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
};

} // namespace fg::gui
