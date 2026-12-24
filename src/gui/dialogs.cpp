#include "dialogs.hpp"
#include "icons.hpp"

#include "../core/gather.hpp"
#include "../core/portable_device.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace fg::gui {

namespace {

constexpr UINT_PTR kTooltipTimerId = 9001;

HFONT create_lang_font(ActiveLang lang, int px, UINT dpi, int weight, bool italic = false) {
    auto mk = [&](const wchar_t* face) -> HFONT {
        return CreateFontW(-ScaleDpi(px, dpi ? dpi : 96), 0, 0, 0, weight,
                           FALSE, italic ? TRUE : FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    };
    HFONT f = mk(ui_font_family(lang));
    if (!f && lang == ActiveLang::ZhTW) f = mk(L"Microsoft YaHei UI");
    if (!f && lang == ActiveLang::Ja)   f = mk(L"Meiryo UI");
    if (!f && (lang == ActiveLang::Ja || lang == ActiveLang::Ko)) f = mk(L"Microsoft YaHei UI");
    if (!f) f = mk(L"Segoe UI");
    return f;
}

int measure_hwnd_text_px(HWND hwnd, HFONT fnt, const std::wstring& txt) {
    if (!hwnd || !fnt || txt.empty()) return 0;
    HDC hdc = GetDC(hwnd);
    if (!hdc) return 0;
    HGDIOBJ old = SelectObject(hdc, fnt);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, txt.c_str(), static_cast<int>(txt.size()), &sz);
    if (old) SelectObject(hdc, old);
    ReleaseDC(hwnd, hdc);
    return static_cast<int>(sz.cx);
}

std::vector<std::wstring> split_and_validate_other_exts(const std::wstring& raw, bool& ok) {
    ok = false;
    std::vector<std::wstring> out;
    std::wstring s = trim_ws(raw);
    if (s.empty()) return out;

    // Reject leading/trailing/consecutive commas
    if (s.front() == L',' || s.back() == L',') return out;

    auto push_token = [&](std::wstring tok) -> bool {
        tok = trim_ws(tok);
        if (tok.empty()) return false;
        if (tok.front() == L'.') tok.erase(tok.begin());
        if (tok.empty() || tok.front() == L'.' || tok.back() == L'.') return false;
        for (wchar_t ch : tok) {
            bool valid = (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
                         (ch >= L'0' && ch <= L'9') || ch == L'.';
            if (!valid) return false;
        }
        tok = to_lower_ascii(tok);
        if (std::find(out.begin(), out.end(), tok) == out.end()) {
            out.push_back(std::move(tok));
        }
        return true;
    };

    size_t pos = 0;
    while (pos <= s.size()) {
        size_t comma = s.find(L',', pos);
        std::wstring part = (comma == std::wstring::npos) ? s.substr(pos) : s.substr(pos, comma - pos);
        part = trim_ws(part);
        if (part.empty()) return out; // e.g. ",,"
        size_t sp_pos = 0;
        while (sp_pos < part.size()) {
            while (sp_pos < part.size() && part[sp_pos] == L' ') ++sp_pos;
            if (sp_pos >= part.size()) break;
            size_t sp_end = part.find(L' ', sp_pos);
            std::wstring tok = (sp_end == std::wstring::npos) ? part.substr(sp_pos) : part.substr(sp_pos, sp_end - sp_pos);
            if (!push_token(std::move(tok))) return out;
            if (sp_end == std::wstring::npos) break;
            sp_pos = sp_end + 1;
        }
        if (comma == std::wstring::npos) break;
        pos = comma + 1;
    }
    ok = !out.empty();
    return out;
}

} // namespace

void reset_default_options_config(GatherOptionsConfig& cfg) {
    cfg = GatherOptionsConfig{};
    cfg.category_mask = 0x1u; // 默认勾选「图片图像」
}

bool resolve_config_extensions(const GatherOptionsConfig& cfg,
                               ActiveLang lang,
                               bool& out_match_all,
                               std::vector<std::wstring>& out_exts,
                               std::wstring& out_short_desc,
                               std::wstring* out_error_msg) {
    const auto& S10n = get_strings(lang);
    out_match_all = false;
    out_exts.clear();

    // Bit 7 of category_mask is "所有文件 / All Files (*.*)"
    if ((cfg.category_mask & (1u << 7)) != 0) {
        out_match_all = true;
        out_short_desc = S10n.preset_labels[7];
        return true;
    }

    std::vector<std::wstring> cats_selected;
    std::vector<std::wstring> custom_selected;

    // 1. Predefined categories (bits 0..6)
    for (int i = 0; i < 7; ++i) {
        if ((cfg.category_mask & (1u << i)) != 0) {
            cats_selected.push_back(S10n.preset_labels[i]);
            std::wstring val = S10n.preset_values[i];
            if (!val.empty() && (val.front() == L'（' || val.front() == L'(')) val.erase(val.begin());
            if (!val.empty() && (val.back() == L'）' || val.back() == L')')) val.pop_back();
            ExtParseResult pr = parse_extensions(val);
            if (pr.ok) {
                for (const auto& e : pr.extensions) {
                    if (std::find(out_exts.begin(), out_exts.end(), e) == out_exts.end()) {
                        out_exts.push_back(e);
                    }
                }
            }
            // 为代码与配置补全 hpp/ts/yaml 等同类常见扩展名
            if (i == 6) {
                for (const wchar_t* extra : {L"hpp", L"ts", L"yaml"}) {
                    if (std::find(out_exts.begin(), out_exts.end(), extra) == out_exts.end()) {
                        out_exts.push_back(extra);
                    }
                }
            }
        }
    }

    // 2. "其他 / Other" checkbox + input box
    if (cfg.other_ext_checked) {
        std::wstring trimmed = trim_ws(cfg.other_ext_text);
        if (trimmed.empty()) {
            if (out_error_msg) *out_error_msg = S10n.err_ext_other_empty;
            return false;
        }
        bool ok = false;
        auto custom = split_and_validate_other_exts(trimmed, ok);
        if (!ok) {
            if (out_error_msg) *out_error_msg = S10n.err_ext_other_invalid;
            return false;
        }
        for (const auto& e : custom) {
            std::wstring dot_e = L"." + e;
            custom_selected.push_back(dot_e);
            if (std::find(out_exts.begin(), out_exts.end(), e) == out_exts.end()) {
                out_exts.push_back(e);
            }
        }
    }

    if (cats_selected.empty() && custom_selected.empty()) {
        if (out_error_msg) *out_error_msg = S10n.err_no_type_selected;
        out_short_desc = S10n.opts_summary_empty;
        return false;
    }

    if (!cats_selected.empty() && custom_selected.empty()) {
        out_short_desc.clear();
        for (size_t i = 0; i < cats_selected.size(); ++i) {
            if (i > 0) out_short_desc += L"+";
            out_short_desc += cats_selected[i];
        }
    } else if (cats_selected.empty() && !custom_selected.empty()) {
        out_short_desc.clear();
        size_t limit = std::min<size_t>(custom_selected.size(), 4);
        for (size_t i = 0; i < limit; ++i) {
            if (i > 0) out_short_desc += L", ";
            out_short_desc += custom_selected[i];
        }
        if (custom_selected.size() > limit) {
            out_short_desc += std::wstring(S10n.fmt_ext_more_prefix)
                           + std::to_wstring(custom_selected.size() - limit)
                           + S10n.fmt_ext_more_suffix;
        }
    } else {
        out_short_desc = cats_selected[0];
        if (cats_selected.size() > 1) {
            out_short_desc += std::wstring(S10n.fmt_cat_more_prefix)
                           + std::to_wstring(cats_selected.size())
                           + S10n.fmt_cat_more_suffix;
        }
        out_short_desc += std::wstring(S10n.fmt_custom_ext_mid)
                       + std::to_wstring(custom_selected.size())
                       + S10n.fmt_custom_ext_suffix;
    }
    return !out_exts.empty();
}

void ensure_com_initialized() {
    static bool done = false;
    if (!done) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        done = true;
    }
}

std::wstring get_window_text_str(HWND hwnd) {
    if (!hwnd) return {};
    int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return {};
    std::wstring s(static_cast<size_t>(len), L'\0');
    GetWindowTextW(hwnd, s.data(), len + 1);
    return s;
}

void set_window_text_str(HWND hwnd, const std::wstring& text) {
    if (hwnd) SetWindowTextW(hwnd, text.c_str());
}

std::wstring pick_folder_dialog(HWND owner, const wchar_t* title,
                                const std::wstring& initial_dir) {
    ensure_com_initialized();
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dlg))) || !dlg) {
        return {};
    }
    if (title) dlg->SetTitle(title);
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    // Allow picking both local filesystem folders and Windows portable device (phone MTP) folders
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);

    // Pre-navigate Windows Explorer folder tree dialog to current local directory if valid
    if (!initial_dir.empty() && !is_portable_path(initial_dir)) {
        std::error_code ec;
        if (fs::is_directory(initial_dir, ec)) {
            IShellItem* init_item = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initial_dir.c_str(), nullptr,
                                                      IID_PPV_ARGS(&init_item))) && init_item) {
                dlg->SetFolder(init_item);
                init_item->Release();
            }
        }
    }

    std::wstring result;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                std::wstring fs_path = p;
                CoTaskMemFree(p);
                if (fs::is_directory(fs_path)) {
                    result = normalize_dir_path(fs_path);
                } else {
                    result = resolve_shell_parsing_to_portable_path(fs_path);
                }
            } else if (SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &p)) && p) {
                std::wstring parsing = p;
                CoTaskMemFree(p);
                result = resolve_shell_parsing_to_portable_path(parsing);
            }
            item->Release();
        }
    }
    dlg->Release();
    return result;
}

void open_folder_in_explorer(const std::wstring& path) {
    if (path.empty()) return;
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool open_any_path_in_explorer(HWND owner, const std::wstring& path) {
    if (path.empty()) return false;
    if (is_portable_path(path)) {
        return open_portable_path_in_explorer(path);
    }
    std::error_code ec;
    if (fs::is_directory(path, ec)) {
        ShellExecuteW(owner, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    }
    return false;
}

void draw_flat_button(const DRAWITEMSTRUCT& dis, const FlatButtonState& state, HFONT font) {
    HDC hdc = dis.hDC;
    RECT rc = dis.rcItem;
    const bool disabled = (dis.itemState & ODS_DISABLED) != 0;

    COLORREF bg = Palette::Bg;
    COLORREF border = Palette::Border;
    COLORREF fg = Palette::Text;
    bool draw_border = true;

    if (state.style == FlatBtnStyle::Primary) {
        bg = disabled ? RGB(168, 190, 245) : (state.hovered || state.pressed ? Palette::BlueHover : Palette::Blue);
        border = bg;
        fg = Palette::Bg;
    } else if (state.style == FlatBtnStyle::OutlinePrimary) {
        // White background, crisp 1px Blue border, Blue text (Gather Options button & About OK)
        bg = disabled ? Palette::Surface
                      : (state.pressed ? RGB(219, 234, 254)
                                       : (state.hovered ? Palette::BlueSoft : Palette::Bg));
        border = disabled ? Palette::Border : (state.hovered ? Palette::BlueHover : Palette::Blue);
        fg = disabled ? Palette::Muted : (state.hovered ? Palette::BlueHover : Palette::Blue);
    } else if (state.style == FlatBtnStyle::DangerSolid) {
        bg = state.hovered || state.pressed ? Palette::RedHover : Palette::Red;
        border = bg;
        fg = Palette::Bg;
    } else if (state.style == FlatBtnStyle::Danger) {
        bg = disabled ? Palette::Surface : (state.hovered ? Palette::RedSoft : Palette::Bg);
        border = disabled ? Palette::Border : Palette::Red;
        fg = disabled ? Palette::Muted : Palette::Red;
    } else if (state.style == FlatBtnStyle::Ghost) {
        bg = disabled ? Palette::Bg : (state.hovered || state.pressed ? Palette::SurfaceHover : Palette::Bg);
        border = state.hovered ? Palette::Blue : Palette::Border;
        fg = disabled ? Palette::Muted : Palette::Text;
    } else if (state.style == FlatBtnStyle::TextHover) {
        bg = disabled ? Palette::Bg
                        : (state.pressed ? RGB(232, 232, 236)
                                         : (state.hovered ? RGB(242, 242, 244) : Palette::Bg));
        fg = disabled ? Palette::Muted : RGB(64, 64, 64);
        draw_border = false;
    } else {
        bg = disabled ? Palette::Surface : (state.hovered || state.pressed ? Palette::SurfaceHover : Palette::Bg);
        border = disabled ? Palette::Border : (state.hovered ? Palette::Dark : RGB(176, 176, 184));
        fg = disabled ? Palette::Muted : Palette::Text;
    }

    FillRectColor(hdc, rc, bg);
    if (draw_border) {
        DrawBorderRect(hdc, rc, border, 1);
    }

    if (draw_border && (dis.itemState & ODS_FOCUS) && !disabled) {
        RECT fr = rc;
        InflateRect(&fr, -3, -3);
        DrawBorderRect(hdc, fr,
                       (state.style == FlatBtnStyle::Primary || state.style == FlatBtnStyle::DangerSolid)
                           ? RGB(255, 255, 255) : Palette::Blue, 1);
    }

    wchar_t label[128]{};
    GetWindowTextW(dis.hwndItem, label, 128);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    HGDIOBJ old_font = font ? SelectObject(hdc, font) : nullptr;
    DrawTextW(hdc, label, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (old_font) SelectObject(hdc, old_font);
}

void draw_icon_button(const DRAWITEMSTRUCT& dis, const FlatButtonState& state, UINT dpi) {
    HDC hdc = dis.hDC;
    RECT rc = dis.rcItem;
    const bool disabled = (dis.itemState & ODS_DISABLED) != 0;

    COLORREF bg = Palette::Bg;
    COLORREF border = Palette::Border;
    COLORREF stroke = Palette::Dark;
    COLORREF accent = Palette::Blue;

    if (disabled) {
        bg = Palette::Surface;
        border = Palette::Divider;
        stroke = RGB(168, 168, 176);
        accent = RGB(175, 185, 205);
    } else if (state.active) {
        bg = state.pressed ? RGB(219, 234, 254) : (state.hovered ? RGB(229, 240, 255) : Palette::BlueSoft);
        border = state.hovered ? Palette::Blue : Palette::BlueBorder;
        stroke = Palette::Blue;
        accent = Palette::Blue;
    } else if (state.pressed) {
        bg = Palette::SurfacePress;
        border = Palette::Blue;
        stroke = Palette::Blue;
        accent = Palette::Blue;
    } else if (state.hovered) {
        bg = Palette::SurfaceHover;
        border = Palette::Blue;
        stroke = Palette::Dark;
        accent = Palette::Blue;
    }

    FillRectColor(hdc, rc, bg);
    DrawBorderRect(hdc, rc, border, 1);

    if ((dis.itemState & ODS_FOCUS) && !disabled) {
        RECT fr = rc;
        InflateRect(&fr, -2, -2);
        DrawBorderRect(hdc, fr, Palette::Blue, 1);
    }

    draw_vector_icon(hdc, rc, state.icon, stroke, accent, bg, disabled, dpi);
}

// ============================================================
// Deterministic Minimalist Flat Hover Tooltip (100% Reliable)
// ============================================================
bool HoverTooltip::create(HINSTANCE hinst, HFONT font, UINT dpi) {
    font_ = font;
    dpi_ = dpi ? dpi : 96;
    const wchar_t* cls = L"FileGatherFlatTooltipClass";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &HoverTooltip::TipWndProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);
        registered = true;
    }
    hwnd_tip_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        cls, L"", WS_POPUP,
        0, 0, 10, 10, nullptr, nullptr, hinst, this);
    return hwnd_tip_ != nullptr;
}

void HoverTooltip::destroy() {
    cancel_and_hide();
    if (hwnd_tip_) {
        DestroyWindow(hwnd_tip_);
        hwnd_tip_ = nullptr;
    }
}

void HoverTooltip::set_font(HFONT font, UINT dpi) {
    font_ = font;
    dpi_ = dpi ? dpi : 96;
    if (visible_) cancel_and_hide();
}

void HoverTooltip::cancel_and_hide() {
    if (hwnd_tip_) {
        KillTimer(hwnd_tip_, kTooltipTimerId);
        if (visible_) {
            ShowWindow(hwnd_tip_, SW_HIDE);
        }
    }
    pending_btn_ = nullptr;
    pending_text_.clear();
    visible_text_.clear();
    visible_ = false;
}

void HoverTooltip::schedule_show(HWND anchor_btn, const std::wstring& text) {
    if (!hwnd_tip_ || !anchor_btn || text.empty()) return;
    if (visible_ && pending_btn_ == anchor_btn && visible_text_ == text) return;
    if (pending_btn_ == anchor_btn && pending_text_ == text && !visible_) return;

    cancel_and_hide();
    pending_btn_ = anchor_btn;
    pending_text_ = text;
    SetTimer(hwnd_tip_, kTooltipTimerId, 260, nullptr);
}

LRESULT CALLBACK HoverTooltip::TipWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    HoverTooltip* self = reinterpret_cast<HoverTooltip*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<HoverTooltip*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_TIMER: {
            if (wp == kTooltipTimerId && self) {
                KillTimer(hwnd, kTooltipTimerId);
                if (!self->pending_btn_ || !IsWindow(self->pending_btn_) || self->pending_text_.empty()) {
                    return 0;
                }
                // Confirm cursor is still inside anchor button!
                POINT cur{};
                GetCursorPos(&cur);
                RECT br{};
                GetWindowRect(self->pending_btn_, &br);
                if (!PtInRect(&br, cur)) {
                    self->cancel_and_hide();
                    return 0;
                }
                UINT dpi = self->dpi_ ? self->dpi_ : 96;
                auto S = [&](int px) { return ScaleDpi(px, dpi); };

                HDC hdc = GetDC(hwnd);
                HGDIOBJ old_f = self->font_ ? SelectObject(hdc, self->font_) : nullptr;
                SIZE sz{};
                GetTextExtentPoint32W(hdc, self->pending_text_.c_str(),
                                      static_cast<int>(self->pending_text_.size()), &sz);
                if (old_f) SelectObject(hdc, old_f);
                ReleaseDC(hwnd, hdc);

                int pad_x = S(10);
                int pad_y = S(6);
                int left_accent = S(3);
                int tw = sz.cx + pad_x * 2 + left_accent;
                int th = std::max(S(26), static_cast<int>(sz.cy) + pad_y * 2);

                int tx = br.left + ((br.right - br.left) - tw) / 2;
                int ty = br.bottom + S(6);

                // Keep within monitor work area (flip above button if near bottom edge)
                HMONITOR hmon = MonitorFromWindow(self->pending_btn_, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hmon, &mi)) {
                    if (ty + th > mi.rcWork.bottom) {
                        ty = br.top - th - S(6);
                    }
                    if (tx + tw > mi.rcWork.right - S(4)) {
                        tx = mi.rcWork.right - tw - S(4);
                    }
                    if (tx < mi.rcWork.left + S(4)) {
                        tx = mi.rcWork.left + S(4);
                    }
                }

                self->visible_text_ = self->pending_text_;
                self->visible_ = true;
                SetWindowPos(hwnd, HWND_TOPMOST, tx, ty, tw, th, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRectColor(hdc, rc, Palette::Bg);
            DrawBorderRect(hdc, rc, Palette::Dark, 1);
            UINT dpi = (self && self->dpi_) ? self->dpi_ : 96;
            RECT bar{1, 1, 1 + ScaleDpi(3, dpi), rc.bottom - 1};
            FillRectColor(hdc, bar, Palette::Blue);
            if (self) {
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, Palette::Dark);
                HGDIOBJ old_f = self->font_ ? SelectObject(hdc, self->font_) : nullptr;
                RECT tr{ScaleDpi(10, dpi), 1, rc.right - ScaleDpi(8, dpi), rc.bottom - 1};
                DrawTextW(hdc, self->visible_text_.c_str(), -1, &tr,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                if (old_f) SelectObject(hdc, old_f);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

namespace {

// ============================================================
// About Dialog (SSStorage-style layout; lower lines aligned to icon center axis + GitHub hyperlink)
// ============================================================
constexpr const wchar_t* kGitHubRepoUrl = L"https://github.com/bg2foa/FileGather";

struct AboutDlgState {
    HINSTANCE hinst = nullptr;
    HICON icon_app = nullptr;
    UINT dpi = 96;
    std::wstring version;
    std::wstring arch;
    std::wstring edition;
    ActiveLang lang = ActiveLang::ZhCN;
    HFONT font_ui = nullptr;
    HFONT font_link = nullptr;
    HFONT font_title = nullptr;
    HBRUSH br_bg = nullptr;
    HBRUSH br_footer = nullptr;
    bool btn_hover = false;
    bool link_hover = false;
    bool link_pressed = false;
    bool tracking = false;
    bool done = false;
    RECT rc_link{};
    int client_w = 388;
    int ftr_y = 182;
    int ok_w = 74;

    int S(int px) const { return ScaleDpi(px, dpi); }
};

void update_about_link_rect(HWND hwnd, AboutDlgState* st) {
    if (!st || !st->font_ui || !st->font_link) return;
    HDC hdc = GetDC(hwnd);
    if (!hdc) return;
    const auto& S10n = get_strings(st->lang);
    const int tx = st->S(24 + 42 / 2 - 1); // 软件图标视觉中轴线 (44，与 24..66 图标居中精确对齐)
    const int link_y = st->S(148);

    HGDIOBJ old = SelectObject(hdc, st->font_ui);
    SIZE sz_pre{};
    GetTextExtentPoint32W(hdc, S10n.about_github_prefix,
                          static_cast<int>(std::wcslen(S10n.about_github_prefix)), &sz_pre);
    const int link_x = tx + sz_pre.cx;

    SelectObject(hdc, st->font_link);
    SIZE sz_lnk{};
    GetTextExtentPoint32W(hdc, S10n.about_github_link,
                          static_cast<int>(std::wcslen(S10n.about_github_link)), &sz_lnk);
    if (old) SelectObject(hdc, old);
    ReleaseDC(hwnd, hdc);

    st->rc_link = {
        link_x - st->S(1),
        link_y - st->S(1),
        link_x + sz_lnk.cx + st->S(2),
        link_y + std::max(sz_pre.cy, sz_lnk.cy) + st->S(2)
    };
}

LRESULT CALLBACK AboutWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AboutDlgState* st = reinterpret_cast<AboutDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            st = static_cast<AboutDlgState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CREATE: {
            if (!st) return -1;
            st->hinst = GetModuleHandleW(nullptr);
            st->dpi = GetDpiForWindow(hwnd);
            if (!st->dpi) st->dpi = 96;
            st->icon_app = LoadIconW(st->hinst, MAKEINTRESOURCEW(101));
            st->font_ui    = create_lang_font(st->lang, 13, st->dpi, FW_NORMAL,   false);
            st->font_link  = create_lang_font(st->lang, 13, st->dpi, FW_NORMAL,   true);
            st->font_title = create_lang_font(st->lang, 21, st->dpi, FW_BOLD,     false);
            st->br_bg = CreateSolidBrush(Palette::Bg);
            st->br_footer = CreateSolidBrush(Palette::Surface);

            const auto& S10n = get_strings(st->lang);
            HWND btn = CreateWindowExW(0, L"BUTTON", S10n.about_ok,
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | BS_DEFPUSHBUTTON,
                                       st->S(st->client_w - 20 - st->ok_w), st->S(st->ftr_y + 13),
                                       st->S(st->ok_w), st->S(28),
                                       hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                                       st->hinst, nullptr);
            if (btn) {
                SendMessageW(btn, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                SetWindowTheme(btn, L"", L"");
                SetFocus(btn);
            }
            update_about_link_rect(hwnd, st);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRectColor(hdc, rc, Palette::Bg);

            if (st) {
                RECT ftr{0, st->S(st->ftr_y), rc.right, rc.bottom};
                FillRectColor(hdc, ftr, Palette::Surface);
                RECT div{0, st->S(st->ftr_y), rc.right, st->S(st->ftr_y + 1)};
                FillRectColor(hdc, div, Palette::Border);

                constexpr int kIconX = 24;
                constexpr int kIconY = 20;
                constexpr int kIconSz = 42;
                if (st->icon_app) {
                    DrawIconEx(hdc, st->S(kIconX), st->S(kIconY), st->icon_app,
                               st->S(kIconSz), st->S(kIconSz), 0, nullptr, DI_NORMAL);
                }

                const auto& S10n = get_strings(st->lang);
                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ old = SelectObject(hdc, st->font_title);
                SetTextColor(hdc, Palette::Blue);
                // 标题仅保留蓝色粗体英文名 FileGather，与左侧图标 (y=20..62) 上下居中对齐（参考 SecureShardStorage）
                RECT tr{st->S(82), st->S(kIconY), rc.right - st->S(20), st->S(kIconY + kIconSz)};
                DrawTextW(hdc, L"FileGather", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                // 关于页下方内容左侧对齐到软件图标中轴线 (kIconX + kIconSz / 2 - 1 = 44)
                const int tx = st->S(kIconX + kIconSz / 2 - 1);
                SetTextColor(hdc, Palette::Text);
                SelectObject(hdc, st->font_ui);
                std::wstring lines[3] = {
                    std::wstring(S10n.about_version_prefix) + st->version,
                    std::wstring(S10n.about_arch_prefix) + st->arch,
                    S10n.about_author,
                };
                for (int i = 0; i < 3; ++i) {
                    const int ly = st->S(74 + i * 24);
                    TextOutW(hdc, tx, ly, lines[i].c_str(), static_cast<int>(lines[i].size()));
                }

                // 第 4 行：GitHub仓库：bg2foa/FileGather（bg2foa/FileGather 为可点击超链接）
                const int link_y = st->S(148);
                const std::wstring gh_pre = S10n.about_github_prefix;
                TextOutW(hdc, tx, link_y, gh_pre.c_str(), static_cast<int>(gh_pre.size()));
                SIZE sz_pre{};
                GetTextExtentPoint32W(hdc, gh_pre.c_str(), static_cast<int>(gh_pre.size()), &sz_pre);
                const int link_x = tx + sz_pre.cx;

                SelectObject(hdc, st->font_link);
                SetTextColor(hdc, st->link_hover ? Palette::BlueHover : Palette::Blue);
                const std::wstring gh_lnk = S10n.about_github_link;
                TextOutW(hdc, link_x, link_y, gh_lnk.c_str(), static_cast<int>(gh_lnk.size()));
                SIZE sz_lnk{};
                GetTextExtentPoint32W(hdc, gh_lnk.c_str(), static_cast<int>(gh_lnk.size()), &sz_lnk);
                st->rc_link = {
                    link_x - st->S(1),
                    link_y - st->S(1),
                    link_x + sz_lnk.cx + st->S(2),
                    link_y + std::max(sz_pre.cy, sz_lnk.cy) + st->S(2)
                };

                if (old) SelectObject(hdc, old);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORBTN:
            if (st && st->br_footer) return reinterpret_cast<LRESULT>(st->br_footer);
            break;
        case WM_SETCURSOR: {
            if (st && LOWORD(lp) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                if (PtInRect(&st->rc_link, pt)) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                } else {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                }
                return TRUE;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            if (st && !st->tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                st->tracking = true;
            }
            if (st) {
                POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                bool over_link = PtInRect(&st->rc_link, pt) != FALSE;
                if (over_link != st->link_hover) {
                    st->link_hover = over_link;
                    InvalidateRect(hwnd, &st->rc_link, TRUE);
                }
                HWND btn = GetDlgItem(hwnd, IDOK);
                bool over = false;
                if (btn) {
                    RECT brc{};
                    GetWindowRect(btn, &brc);
                    MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&brc), 2);
                    over = PtInRect(&brc, pt) != FALSE;
                }
                if (over != st->btn_hover) {
                    st->btn_hover = over;
                    if (btn) InvalidateRect(btn, nullptr, TRUE);
                }
            }
            break;
        }
        case WM_MOUSELEAVE:
            if (st) {
                st->tracking = false;
                if (st->link_hover) {
                    st->link_hover = false;
                    InvalidateRect(hwnd, &st->rc_link, TRUE);
                }
                st->link_pressed = false;
                if (st->btn_hover) {
                    st->btn_hover = false;
                    HWND btn = GetDlgItem(hwnd, IDOK);
                    if (btn) InvalidateRect(btn, nullptr, TRUE);
                }
            }
            break;
        case WM_LBUTTONDOWN: {
            if (st) {
                POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                if (PtInRect(&st->rc_link, pt)) {
                    st->link_pressed = true;
                    SetCapture(hwnd);
                    return 0;
                }
            }
            break;
        }
        case WM_LBUTTONUP: {
            if (st && st->link_pressed) {
                POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                st->link_pressed = false;
                if (GetCapture() == hwnd) ReleaseCapture();
                if (PtInRect(&st->rc_link, pt)) {
                    ShellExecuteW(hwnd, L"open", kGitHubRepoUrl, nullptr, nullptr, SW_SHOWNORMAL);
                }
                return 0;
            }
            break;
        }
        case WM_CAPTURECHANGED:
            if (st) st->link_pressed = false;
            break;
        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
            if (mis && mis->CtlType == ODT_BUTTON && st) mis->itemHeight = st->S(28);
            return TRUE;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis && dis->CtlType == ODT_BUTTON && dis->CtlID == IDOK && st) {
                FlatButtonState bs{FlatBtnStyle::OutlinePrimary};
                bs.hovered = st->btn_hover;
                draw_flat_button(*dis, bs, st->font_ui);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDOK) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE || wp == VK_RETURN) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (st) {
                st->done = true;
                if (st->font_ui) { DeleteObject(st->font_ui); st->font_ui = nullptr; }
                if (st->font_link) { DeleteObject(st->font_link); st->font_link = nullptr; }
                if (st->font_title) { DeleteObject(st->font_title); st->font_title = nullptr; }
                if (st->br_bg) { DeleteObject(st->br_bg); st->br_bg = nullptr; }
                if (st->br_footer) { DeleteObject(st->br_footer); st->br_footer = nullptr; }
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ============================================================
// Gather Options Modal Dialog (Flat Black/White/Blue)
// ============================================================
enum OptCtrlId : int {
    ID_OPT_ACTION   = 3001,
    ID_OPT_SCOPE    = 3002,
    ID_OPT_CONFLICT = 3003,
    ID_OPT_ORGANIZE = 3004,
    ID_OPT_CLEANUP  = 3005,
    ID_OPT_SKIPSAME = 3006,

    ID_OPT_CAT_BASE = 3100, // 3100..3107 (8 categories: 复选框+类别名称 + （常见扩展名）)
    ID_OPT_CAT_LBL  = 3120, // 3120..3127 (clickable extension hint labels)
    ID_OPT_OTHER_CB = 3301, // "其他" checkbox
    ID_OPT_OTHER_ED = 3302, // "其他" input box
    ID_OPT_BTN_OK   = 3303,
    ID_OPT_BTN_CAN  = 3304,
};

struct OptionsDlgState {
    HINSTANCE hinst = nullptr;
    HICON icon_app = nullptr;
    UINT dpi = 96;
    ActiveLang lang = ActiveLang::ZhCN;
    GatherOptionsConfig cfg;
    bool accepted = false;
    bool done = false;

    HFONT font_ui = nullptr;
    HFONT font_bold = nullptr;
    HFONT font_small = nullptr;
    HBRUSH br_bg = nullptr;
    HBRUSH br_surface = nullptr;

    HWND h_cmb_action = nullptr;
    HWND h_cmb_scope = nullptr;
    HWND h_cmb_conflict = nullptr;
    HWND h_cmb_organize = nullptr;
    HWND h_chk_cleanup = nullptr;
    HWND h_chk_skipsame = nullptr;
    HWND h_cat_cb[8]{};
    HWND h_cat_lbl[8]{};
    HWND h_chk_other = nullptr;
    HWND h_ed_other = nullptr;
    HWND h_status = nullptr;
    HWND h_btn_cancel = nullptr;
    HWND h_btn_ok = nullptr;

    HWND hov_btn = nullptr;
    bool tracking = false;
    bool ext_filter_warning = false;
    int final_client_w = 556;

    int S(int px) const { return ScaleDpi(px, dpi); }
};

bool is_allowed_other_ext_char(wchar_t ch) {
    if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9')) {
        return true;
    }
    return ch == L'.' || ch == L',' || ch == L' ';
}

bool is_valid_other_ext_paste(const wchar_t* text) {
    if (!text) return true;
    for (size_t i = 0; text[i] != L'\0'; ++i) {
        if (!is_allowed_other_ext_char(text[i])) return false;
    }
    return true;
}

void set_opt_status_text(OptionsDlgState* st, const std::wstring& txt, bool is_err) {
    if (!st || !st->h_status) return;
    st->ext_filter_warning = is_err;
    set_window_text_str(st->h_status, txt);
    InvalidateRect(st->h_status, nullptr, TRUE);
}

LRESULT CALLBACK OtherExtEditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                          UINT_PTR, DWORD_PTR dwRefData) {
    auto* st = reinterpret_cast<OptionsDlgState*>(dwRefData);
    if (!st) return DefSubclassProc(hwnd, msg, wp, lp);
    const auto& S10n = get_strings(st->lang);

    switch (msg) {
        case WM_CHAR: {
            if (wp < 0x20 || wp == 0x7F) break;
            wchar_t ch = static_cast<wchar_t>(wp);
            if (!is_allowed_other_ext_char(ch)) {
                set_opt_status_text(st, S10n.err_ext_chars_only, true);
                MessageBeep(MB_ICONWARNING);
                return 0;
            }
            if (st->ext_filter_warning) {
                set_opt_status_text(st, L"", false);
            }
            break;
        }
        case WM_UNICHAR: {
            if (wp == UNICODE_NOCHAR) return FALSE;
            if (wp < 0x20 || wp == 0x7F) break;
            if (wp > 0xFFFF || !is_allowed_other_ext_char(static_cast<wchar_t>(wp))) {
                set_opt_status_text(st, S10n.err_ext_chars_only, true);
                MessageBeep(MB_ICONWARNING);
                return 0;
            }
            break;
        }
        case WM_IME_CHAR: {
            set_opt_status_text(st, S10n.err_ext_chars_only, true);
            MessageBeep(MB_ICONWARNING);
            return 0;
        }
        case WM_PASTE: {
            bool valid = true;
            if (OpenClipboard(hwnd)) {
                if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
                    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
                    if (hData) {
                        const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(hData));
                        if (p) {
                            valid = is_valid_other_ext_paste(p);
                            GlobalUnlock(hData);
                        }
                    }
                } else if (IsClipboardFormatAvailable(CF_TEXT)) {
                    HANDLE hData = GetClipboardData(CF_TEXT);
                    if (hData) {
                        const char* p = static_cast<const char*>(GlobalLock(hData));
                        if (p) {
                            for (size_t i = 0; p[i] != '\0'; ++i) {
                                if (!is_allowed_other_ext_char(static_cast<wchar_t>(static_cast<unsigned char>(p[i])))) {
                                    valid = false;
                                    break;
                                }
                            }
                            GlobalUnlock(hData);
                        }
                    }
                }
                CloseClipboard();
            }
            if (!valid) {
                set_opt_status_text(st, S10n.err_ext_chars_only, true);
                MessageBeep(MB_ICONWARNING);
                return 0;
            }
            break;
        }
        case WM_PAINT: {
            LRESULT res = DefSubclassProc(hwnd, msg, wp, lp);
            // Single crisp fill + placeholder draw when empty (no EM_SETCUEBANNER overlap!)
            if (get_window_text_str(hwnd).empty()) {
                HDC hdc = GetDC(hwnd);
                if (hdc) {
                    RECT crc{};
                    GetClientRect(hwnd, &crc);
                    bool en = IsWindowEnabled(hwnd) != FALSE;
                    FillRectColor(hdc, crc, en ? Palette::Bg : Palette::Surface);
                    RECT tr = crc;
                    tr.left += st->S(5);
                    tr.right -= st->S(4);
                    SetBkMode(hdc, TRANSPARENT);
                    SetTextColor(hdc, en ? Palette::Muted : RGB(156, 156, 164));
                    HGDIOBJ old = st->font_ui ? SelectObject(hdc, st->font_ui) : nullptr;
                    DrawTextW(hdc, S10n.ext_placeholder, -1, &tr,
                              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    if (old) SelectObject(hdc, old);
                    ReleaseDC(hwnd, hdc);
                }
            }
            return res;
        }
        case WM_SETTEXT:
        case WM_ENABLE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_KEYUP:
        case WM_CUT:
        case WM_CLEAR:
        case WM_UNDO: {
            LRESULT res = DefSubclassProc(hwnd, msg, wp, lp);
            InvalidateRect(hwnd, nullptr, TRUE);
            return res;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, &OtherExtEditSubclassProc, 0);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK OptStatusSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                       UINT_PTR, DWORD_PTR dwRefData) {
    auto* st = reinterpret_cast<OptionsDlgState*>(dwRefData);
    if (!st) return DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRectColor(hdc, rc, Palette::Bg);
        std::wstring txt = get_window_text_str(hwnd);
        if (!txt.empty()) {
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, st->ext_filter_warning ? Palette::Red : Palette::Muted);
            HGDIOBJ old = st->font_small ? SelectObject(hdc, st->font_small) : nullptr;
            DrawTextW(hdc, txt.c_str(), -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            if (old) SelectObject(hdc, old);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &OptStatusSubclassProc, 0);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK OptBtnSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR, DWORD_PTR dwRefData) {
    auto* st = reinterpret_cast<OptionsDlgState*>(dwRefData);
    if (!st) return DefSubclassProc(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_MOUSEMOVE:
            if (st->hov_btn != hwnd && IsWindowEnabled(hwnd)) {
                HWND old = st->hov_btn;
                st->hov_btn = hwnd;
                if (old) InvalidateRect(old, nullptr, TRUE);
                InvalidateRect(hwnd, nullptr, TRUE);
                if (!st->tracking) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                    st->tracking = true;
                }
            }
            break;
        case WM_MOUSELEAVE:
            st->tracking = false;
            if (st->hov_btn == hwnd) {
                st->hov_btn = nullptr;
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, &OptBtnSubclassProc, 0);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void sync_other_edit_enabled(OptionsDlgState* st) {
    bool checked = (SendMessageW(st->h_chk_other, BM_GETCHECK, 0, 0) == BST_CHECKED);
    EnableWindow(st->h_ed_other, checked);
    InvalidateRect(st->h_ed_other, nullptr, TRUE);
    if (checked) {
        SetFocus(st->h_ed_other);
    }
}

LRESULT CALLBACK OptionsWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    OptionsDlgState* st = reinterpret_cast<OptionsDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            st = static_cast<OptionsDlgState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CREATE: {
            if (!st) return -1;
            st->hinst = GetModuleHandleW(nullptr);
            st->dpi = GetDpiForWindow(hwnd);
            if (!st->dpi) st->dpi = 96;
            st->icon_app = LoadIconW(st->hinst, MAKEINTRESOURCEW(101));
            st->font_ui    = create_lang_font(st->lang, 13, st->dpi, FW_NORMAL,   false);
            st->font_bold  = create_lang_font(st->lang, 13, st->dpi, FW_SEMIBOLD, false);
            st->font_small = create_lang_font(st->lang, 12, st->dpi, FW_NORMAL,   false);
            st->br_bg = CreateSolidBrush(Palette::Bg);
            st->br_surface = CreateSolidBrush(Palette::Surface);

            const auto& S10n = get_strings(st->lang);
            const int L = 22;
            int W = 508;
            int lbl_w = 82;
            int cleanup_w = 210;
            int skip_x = L + 226;
            int skip_w = 240;
            int sec_w = 112;
            int hint_x = L + 116;
            int hint_w = 220;
            int cat_lbl_w = 102;
            int can_w = 78;
            int ok_w = 78;

            if (st->lang == ActiveLang::En) {
                W = 536; lbl_w = 96;
                cleanup_w = 226; skip_x = L + 236; skip_w = 254;
                sec_w = 166; hint_x = L + 172; hint_w = 236;
                cat_lbl_w = 140; can_w = 92; ok_w = 84;
            } else if (st->lang == ActiveLang::ZhTW) {
                W = 536; lbl_w = 92;
                cleanup_w = 220; skip_x = L + 232; skip_w = 270;
                sec_w = 126; hint_x = L + 134; hint_w = 250;
                cat_lbl_w = 120; can_w = 78; ok_w = 78;
            } else if (st->lang == ActiveLang::Ru) {
                W = 648; lbl_w = 128;
                cleanup_w = 256; skip_x = L + 268; skip_w = 352;
                sec_w = 208; hint_x = L + 216; hint_w = 396;
                cat_lbl_w = 142; can_w = 108; ok_w = 92;
            } else if (st->lang == ActiveLang::Es || st->lang == ActiveLang::Pt) {
                W = 624; lbl_w = 116;
                cleanup_w = 242; skip_x = L + 252; skip_w = 344;
                sec_w = 214; hint_x = L + 222; hint_w = 364;
                cat_lbl_w = 164; can_w = 104; ok_w = 92;
            } else if (st->lang == ActiveLang::Fr) {
                W = 636; lbl_w = 108;
                cleanup_w = 264; skip_x = L + 274; skip_w = 334;
                sec_w = 218; hint_x = L + 226; hint_w = 372;
                cat_lbl_w = 152; can_w = 104; ok_w = 86;
            } else if (st->lang == ActiveLang::De) {
                W = 668; lbl_w = 138;
                cleanup_w = 264; skip_x = L + 276; skip_w = 366;
                sec_w = 226; hint_x = L + 234; hint_w = 398;
                cat_lbl_w = 156; can_w = 114; ok_w = 92;
            } else if (st->lang == ActiveLang::Ja || st->lang == ActiveLang::Ko) {
                W = 588; lbl_w = 132;
                cleanup_w = 236; skip_x = L + 248; skip_w = 314;
                sec_w = 160; hint_x = L + 168; hint_w = 320;
                cat_lbl_w = 136; can_w = 94; ok_w = 84;
            }

            // Dynamically expand key widths if any localized label exceeds baseline
            int max_lbl_px = std::max({
                measure_hwnd_text_px(hwnd, st->font_ui, S10n.lbl_action),
                measure_hwnd_text_px(hwnd, st->font_ui, S10n.lbl_scope),
                measure_hwnd_text_px(hwnd, st->font_ui, S10n.lbl_conflict),
                measure_hwnd_text_px(hwnd, st->font_ui, S10n.lbl_organize)
            });
            if (max_lbl_px > 0) {
                int need_lbl = MulDiv(max_lbl_px + st->S(14), 96, static_cast<int>(st->dpi));
                if (need_lbl > lbl_w) lbl_w = need_lbl;
            }
            int max_cat_px = 0;
            for (int i = 0; i < 8; ++i) {
                max_cat_px = std::max(max_cat_px, measure_hwnd_text_px(hwnd, st->font_ui, S10n.preset_labels[i]));
            }
            if (max_cat_px > 0) {
                int need_cat = MulDiv(max_cat_px + st->S(34), 96, static_cast<int>(st->dpi));
                if (need_cat > cat_lbl_w) cat_lbl_w = need_cat;
            }
            int cl_px = measure_hwnd_text_px(hwnd, st->font_ui, S10n.chk_cleanup_empty);
            int sk_px = measure_hwnd_text_px(hwnd, st->font_ui, S10n.chk_skip_same_size);
            if (cl_px > 0 && sk_px > 0) {
                int cl_need = MulDiv(cl_px + st->S(30), 96, static_cast<int>(st->dpi));
                int sk_need = MulDiv(sk_px + st->S(30), 96, static_cast<int>(st->dpi));
                if (cl_need > cleanup_w) cleanup_w = cl_need;
                skip_x = L + cleanup_w + 10;
                skip_w = sk_need;
                int need_w_chks = skip_x + skip_w + L;
                if (need_w_chks > W) W = need_w_chks;
            }
            int sec_px = measure_hwnd_text_px(hwnd, st->font_ui, S10n.opts_sec_type_ext);
            int hnt_px = measure_hwnd_text_px(hwnd, st->font_small, S10n.opts_filetype_hint);
            if (sec_px > 0 && hnt_px > 0) {
                int sn = MulDiv(sec_px + st->S(12), 96, static_cast<int>(st->dpi));
                int hn = MulDiv(hnt_px + st->S(12), 96, static_cast<int>(st->dpi));
                if (sn > sec_w) sec_w = sn;
                hint_x = L + sec_w + 8;
                hint_w = hn;
                int need_w_sec = hint_x + hint_w + L;
                if (need_w_sec > W) W = need_w_sec;
            }
            int can_px = measure_hwnd_text_px(hwnd, st->font_ui, S10n.btn_cancel);
            int ok_px  = measure_hwnd_text_px(hwnd, st->font_ui, S10n.btn_ok);
            if (can_px > 0) can_w = std::max(can_w, MulDiv(can_px + st->S(34), 96, static_cast<int>(st->dpi)));
            if (ok_px > 0)  ok_w  = std::max(ok_w,  MulDiv(ok_px  + st->S(34), 96, static_cast<int>(st->dpi)));

            const int cmb_x = L + lbl_w + 4;
            const int cmb_w = W - lbl_w - 4;

            // Sync dialog client width if content expanded beyond initial width (never clip right edge!)
            const int desired_client_w = W + 2 * L;
            if (desired_client_w > st->final_client_w) {
                st->final_client_w = desired_client_w;
                RECT wr{0, 0, st->S(st->final_client_w), st->S(542)};
                AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
                int nw = wr.right - wr.left;
                int nh = wr.bottom - wr.top;
                RECT orc{};
                int nx = 100, ny = 100;
                if (HWND ow = GetWindow(hwnd, GW_OWNER); ow && GetWindowRect(ow, &orc)) {
                    nx = orc.left + ((orc.right - orc.left) - nw) / 2;
                    ny = orc.top + ((orc.bottom - orc.top) - nh) / 2;
                }
                SetWindowPos(hwnd, nullptr, nx, ny, nw, nh, SWP_NOZORDER | SWP_NOACTIVATE);
            }

            auto mk_lbl = [&](const wchar_t* txt, int x, int y, int w, int h, HFONT fnt,
                              int id = 0, DWORD extra_st = 0) -> HWND {
                HWND c = CreateWindowExW(0, L"STATIC", txt,
                                         WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | extra_st,
                                         st->S(x), st->S(y), st->S(w), st->S(h),
                                         hwnd, id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
                                         st->hinst, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(fnt ? fnt : st->font_ui), TRUE);
                return c;
            };
            auto mk_cmb = [&](const wchar_t* const* items, int cnt, int sel, int x, int y, int w, int id) -> HWND {
                HWND c = CreateWindowExW(0, L"COMBOBOX", L"",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                         st->S(x), st->S(y), st->S(w), st->S(180),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), st->hinst, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                SetWindowTheme(c, L"", L"");
                for (int i = 0; i < cnt; ++i) {
                    SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items[i]));
                }
                if (sel >= 0 && sel < cnt) SendMessageW(c, CB_SETCURSEL, sel, 0);
                SendMessageW(c, CB_SETDROPPEDWIDTH, st->S(std::max(w, 270)), 0);
                return c;
            };
            auto mk_chk = [&](const wchar_t* txt, bool checked, int x, int y, int w, int h, int id) -> HWND {
                HWND c = CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                         st->S(x), st->S(y), st->S(w), st->S(h),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), st->hinst, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                SendMessageW(c, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
                return c;
            };

            // 1. 归集方式 / Action (y=18)
            mk_lbl(S10n.lbl_action, L, 18, lbl_w, 26, st->font_ui);
            st->h_cmb_action = mk_cmb(S10n.act_labels, 2, st->cfg.action_idx, cmb_x, 18, cmb_w, ID_OPT_ACTION);

            // 2. 扫描范围 / Scope (y=52)
            mk_lbl(S10n.lbl_scope, L, 52, lbl_w, 26, st->font_ui);
            st->h_cmb_scope = mk_cmb(S10n.scope_labels, 2, st->cfg.scope_idx, cmb_x, 52, cmb_w, ID_OPT_SCOPE);

            // 3. 重名处理 / Duplicates (y=86)
            mk_lbl(S10n.lbl_conflict, L, 86, lbl_w, 26, st->font_ui);
            st->h_cmb_conflict = mk_cmb(S10n.conf_labels, 4, st->cfg.conflict_idx, cmb_x, 86, cmb_w, ID_OPT_CONFLICT);

            // 4. 存放结构 / Layout (y=120)
            mk_lbl(S10n.lbl_organize, L, 120, lbl_w, 26, st->font_ui);
            st->h_cmb_organize = mk_cmb(S10n.org_labels, 2, st->cfg.organize_idx, cmb_x, 120, cmb_w, ID_OPT_ORGANIZE);

            // 附加选项两个复选框 (y=154)
            st->h_chk_cleanup  = mk_chk(S10n.chk_cleanup_empty,  st->cfg.cleanup_empty,  L,      154, cleanup_w, 24, ID_OPT_CLEANUP);
            st->h_chk_skipsame = mk_chk(S10n.chk_skip_same_size, st->cfg.skip_same_size, skip_x, 154, skip_w,    24, ID_OPT_SKIPSAME);

            // 5. 文件类型与扩展名 / File Types and Extensions
            mk_lbl(S10n.opts_sec_type_ext,   L,      192, sec_w,  22, st->font_ui);
            mk_lbl(S10n.opts_filetype_hint,  hint_x, 192, hint_w, 22, st->font_small);
            for (int i = 0; i < 8; ++i) {
                int ry = 218 + i * 26;
                st->h_cat_cb[i] = mk_chk(S10n.preset_labels[i],
                                         (st->cfg.category_mask & (1u << i)) != 0,
                                         L, ry, cat_lbl_w, 24, ID_OPT_CAT_BASE + i);
                st->h_cat_lbl[i] = mk_lbl(S10n.preset_values[i],
                                          L + cat_lbl_w + 4, ry, W - cat_lbl_w - 4, 24,
                                          st->font_small, ID_OPT_CAT_LBL + i, SS_NOTIFY | SS_ENDELLIPSIS);
            }

            // 「其他 / Other」复选框 + 输入框 (y=432)
            st->h_chk_other = mk_chk(S10n.chk_other_ext, st->cfg.other_ext_checked, L, 432, cat_lbl_w, 26, ID_OPT_OTHER_CB);
            st->h_ed_other = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st->cfg.other_ext_text.c_str(),
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                              st->S(L + cat_lbl_w + 4), st->S(433), st->S(W - cat_lbl_w - 4), st->S(25),
                                              hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_OPT_OTHER_ED)),
                                              st->hinst, nullptr);
            if (st->h_ed_other) {
                SendMessageW(st->h_ed_other, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                SendMessageW(st->h_ed_other, EM_LIMITTEXT, 200, 0);
                SetWindowTheme(st->h_ed_other, L"", L"");
                // 注意：不使用 EM_SETCUEBANNER，避免与自绘提示重影
                SetWindowSubclass(st->h_ed_other, &OtherExtEditSubclassProc, 0, reinterpret_cast<DWORD_PTR>(st));
                sync_other_edit_enabled(st);
            }

            // 校验提示栏 (y=466)
            st->h_status = CreateWindowExW(0, L"STATIC", L"",
                                           WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                           st->S(L), st->S(466), st->S(W), st->S(24),
                                           hwnd, nullptr, st->hinst, nullptr);
            if (st->h_status) {
                SendMessageW(st->h_status, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_small), TRUE);
                SetWindowSubclass(st->h_status, &OptStatusSubclassProc, 0, reinterpret_cast<DWORD_PTR>(st));
            }

            // 底部 取消 / 确定 按钮 (y=502)
            auto mk_btn = [&](const wchar_t* txt, int x, int y, int w, int h, int id) -> HWND {
                HWND b = CreateWindowExW(0, L"BUTTON", txt,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | (id == ID_OPT_BTN_OK ? BS_DEFPUSHBUTTON : 0),
                                         st->S(x), st->S(y), st->S(w), st->S(h),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), st->hinst, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                SetWindowTheme(b, L"", L"");
                SetWindowSubclass(b, &OptBtnSubclassProc, 0, reinterpret_cast<DWORD_PTR>(st));
                return b;
            };
            st->h_btn_cancel = mk_btn(S10n.btn_cancel, L + W - ok_w - 8 - can_w, 502, can_w, 30, ID_OPT_BTN_CAN);
            st->h_btn_ok     = mk_btn(S10n.btn_ok,     L + W - ok_w,            502, ok_w,  30, ID_OPT_BTN_OK);
            SetFocus(st->h_cmb_action);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRectColor(hdc, rc, Palette::Bg);

            if (st) {
                // Crisp subtle horizontal section dividers（上方保持纯白，无蓝色横条）
                int divs[2] = {184, 494};
                for (int dy : divs) {
                    RECT dr{st->S(22), st->S(dy), rc.right - st->S(22), st->S(dy + 1)};
                    FillRectColor(hdc, dr, Palette::Divider);
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_SETCURSOR: {
            if (st) {
                HWND cur_hwnd = reinterpret_cast<HWND>(wp);
                for (int i = 0; i < 8; ++i) {
                    if (cur_hwnd == st->h_cat_lbl[i]) {
                        SetCursor(LoadCursorW(nullptr, IDC_HAND));
                        return TRUE;
                    }
                }
            }
            break;
        }

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            if (st && st->br_bg) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                HWND ctl = reinterpret_cast<HWND>(lp);
                if (ctl == st->h_ed_other && !IsWindowEnabled(ctl)) {
                    SetBkColor(hdc, Palette::Surface);
                    SetTextColor(hdc, Palette::Muted);
                    return reinterpret_cast<LRESULT>(st->br_surface);
                }
                SetBkColor(hdc, Palette::Bg);
                SetTextColor(hdc, Palette::Text);
                return reinterpret_cast<LRESULT>(st->br_bg);
            }
            break;
        }

        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
            if (mis && mis->CtlType == ODT_BUTTON && st) mis->itemHeight = st->S(30);
            return TRUE;
        }

        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis && dis->CtlType == ODT_BUTTON && st) {
                FlatButtonState bs;
                const bool is_ok = (dis->CtlID == ID_OPT_BTN_OK);
                bs.style = is_ok ? FlatBtnStyle::Primary : FlatBtnStyle::Secondary;
                bs.hovered = (st->hov_btn == dis->hwndItem);
                draw_flat_button(*dis, bs, st->font_ui);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            const int id = LOWORD(wp);
            const int code = HIWORD(wp);
            if (!st) break;

            // Category checkboxes: bit 7 ("所有文件") mutually clear with specific categories
            if (id >= ID_OPT_CAT_BASE && id < ID_OPT_CAT_BASE + 8 && code == BN_CLICKED) {
                int idx = id - ID_OPT_CAT_BASE;
                if (idx == 7 && SendMessageW(st->h_cat_cb[7], BM_GETCHECK, 0, 0) == BST_CHECKED) {
                    for (int i = 0; i < 7; ++i) SendMessageW(st->h_cat_cb[i], BM_SETCHECK, BST_UNCHECKED, 0);
                } else if (idx < 7 && SendMessageW(st->h_cat_cb[idx], BM_GETCHECK, 0, 0) == BST_CHECKED) {
                    SendMessageW(st->h_cat_cb[7], BM_SETCHECK, BST_UNCHECKED, 0);
                }
                set_opt_status_text(st, L"", false);
                return 0;
            }

            // Clicking extension hint label toggles corresponding category checkbox
            if (id >= ID_OPT_CAT_LBL && id < ID_OPT_CAT_LBL + 8 && code == STN_CLICKED) {
                int idx = id - ID_OPT_CAT_LBL;
                BOOL cur = (SendMessageW(st->h_cat_cb[idx], BM_GETCHECK, 0, 0) == BST_CHECKED);
                SendMessageW(st->h_cat_cb[idx], BM_SETCHECK, cur ? BST_UNCHECKED : BST_CHECKED, 0);
                if (idx == 7 && !cur) {
                    for (int i = 0; i < 7; ++i) SendMessageW(st->h_cat_cb[i], BM_SETCHECK, BST_UNCHECKED, 0);
                } else if (idx < 7 && !cur) {
                    SendMessageW(st->h_cat_cb[7], BM_SETCHECK, BST_UNCHECKED, 0);
                }
                set_opt_status_text(st, L"", false);
                return 0;
            }

            if (id == ID_OPT_OTHER_CB && code == BN_CLICKED) {
                sync_other_edit_enabled(st);
                set_opt_status_text(st, L"", false);
                return 0;
            }

            if (id == ID_OPT_OTHER_ED && code == EN_CHANGE) {
                InvalidateRect(st->h_ed_other, nullptr, TRUE);
                if (st->ext_filter_warning) {
                    set_opt_status_text(st, L"", false);
                }
                return 0;
            }

            if (id == ID_OPT_BTN_CAN) {
                st->accepted = false;
                DestroyWindow(hwnd);
                return 0;
            }

            if (id == ID_OPT_BTN_OK) {
                GatherOptionsConfig next = st->cfg;
                next.action_idx = std::clamp(static_cast<int>(SendMessageW(st->h_cmb_action, CB_GETCURSEL, 0, 0)), 0, 1);
                next.scope_idx  = std::clamp(static_cast<int>(SendMessageW(st->h_cmb_scope, CB_GETCURSEL, 0, 0)), 0, 1);
                next.conflict_idx = std::clamp(static_cast<int>(SendMessageW(st->h_cmb_conflict, CB_GETCURSEL, 0, 0)), 0, 3);
                next.organize_idx = std::clamp(static_cast<int>(SendMessageW(st->h_cmb_organize, CB_GETCURSEL, 0, 0)), 0, 1);
                next.cleanup_empty = (SendMessageW(st->h_chk_cleanup, BM_GETCHECK, 0, 0) == BST_CHECKED);
                next.skip_same_size = (SendMessageW(st->h_chk_skipsame, BM_GETCHECK, 0, 0) == BST_CHECKED);

                uint32_t cmask = 0;
                for (int i = 0; i < 8; ++i) {
                    if (SendMessageW(st->h_cat_cb[i], BM_GETCHECK, 0, 0) == BST_CHECKED) cmask |= (1u << i);
                }
                next.category_mask = cmask;
                next.other_ext_checked = (SendMessageW(st->h_chk_other, BM_GETCHECK, 0, 0) == BST_CHECKED);
                next.other_ext_text = trim_ws(get_window_text_str(st->h_ed_other));

                // Validate extensions rule strictly
                bool match_all = false;
                std::vector<std::wstring> exts;
                std::wstring desc;
                std::wstring err_msg;
                if (!resolve_config_extensions(next, st->lang, match_all, exts, desc, &err_msg)) {
                    set_opt_status_text(st, err_msg, true);
                    MessageBeep(MB_ICONWARNING);
                    if (next.other_ext_checked) SetFocus(st->h_ed_other);
                    return 0;
                }

                st->cfg = next;
                st->accepted = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_KEYDOWN: {
            if (wp == VK_ESCAPE) {
                if (st) { st->accepted = false; DestroyWindow(hwnd); }
                return 0;
            }
            if (wp == VK_RETURN && st) {
                HWND f = GetFocus();
                if (f && GetParent(f) == st->h_ed_other) {
                    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(ID_OPT_BTN_OK, BN_CLICKED), 0);
                    return 0;
                }
            }
            break;
        }
        case WM_CLOSE:
            if (st) { st->accepted = false; DestroyWindow(hwnd); }
            return 0;
        case WM_DESTROY:
            if (st) {
                st->done = true;
                if (st->font_ui) DeleteObject(st->font_ui);
                if (st->font_bold) DeleteObject(st->font_bold);
                if (st->font_small) DeleteObject(st->font_small);
                if (st->br_bg) DeleteObject(st->br_bg);
                if (st->br_surface) DeleteObject(st->br_surface);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ============================================================
// Minimalist Flat Message / Confirm / Input Dialog
// ============================================================
struct FlatPromptState {
    HINSTANCE hinst = nullptr;
    HICON icon_app = nullptr;
    UINT dpi = 96;
    ActiveLang lang = ActiveLang::ZhCN;
    std::wstring title;
    std::wstring message;
    std::wstring confirm_text;
    std::wstring cancel_text;
    std::wstring input_value;
    bool has_input = false;
    bool danger_confirm = false;
    DialogAccent accent = DialogAccent::Info;
    HFONT font_ui = nullptr;
    HFONT font_title = nullptr;
    HBRUSH br_bg = nullptr;
    HWND h_btn_left = nullptr;
    HWND h_btn_right = nullptr;
    HWND h_edit = nullptr;
    int result = 0;
    bool done = false;
    int client_w = 400;

    int S(int px) const { return ScaleDpi(px, dpi); }
};

LRESULT CALLBACK FlatPromptWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FlatPromptState* st = reinterpret_cast<FlatPromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            st = static_cast<FlatPromptState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CREATE: {
            if (!st) return -1;
            st->hinst = GetModuleHandleW(nullptr);
            st->dpi = GetDpiForWindow(hwnd);
            if (!st->dpi) st->dpi = 96;
            st->icon_app = LoadIconW(st->hinst, MAKEINTRESOURCEW(101));
            st->font_ui    = create_lang_font(st->lang, 13, st->dpi, FW_NORMAL, false);
            st->font_title = create_lang_font(st->lang, 14, st->dpi, FW_BOLD,   false);
            st->br_bg = CreateSolidBrush(Palette::Bg);

            const int cw = st->client_w;
            auto mk_btn = [&](const wchar_t* txt, int x, int y, int w, int h, int id) -> HWND {
                HWND b = CreateWindowExW(0, L"BUTTON", txt,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | (id == IDOK ? BS_DEFPUSHBUTTON : 0),
                                         st->S(x), st->S(y), st->S(w), st->S(h),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                         st->hinst, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                SetWindowTheme(b, L"", L"");
                return b;
            };

            int btn_y = st->has_input ? 126 : 116;
            if (st->has_input) {
                st->h_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st->input_value.c_str(),
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                              st->S(24), st->S(88), st->S(cw - 48), st->S(26),
                                              hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(200)),
                                              st->hinst, nullptr);
                if (st->h_edit) {
                    SendMessageW(st->h_edit, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                    SendMessageW(st->h_edit, EM_SETSEL, 0, -1);
                    SetFocus(st->h_edit);
                }
            }

            int single_w = 84;
            int dual_w   = 88;
            int ok_px = measure_hwnd_text_px(hwnd, st->font_ui, st->confirm_text);
            int ca_px = measure_hwnd_text_px(hwnd, st->font_ui, st->cancel_text);
            if (ok_px > 0) single_w = std::max(single_w, MulDiv(ok_px + st->S(40), 96, static_cast<int>(st->dpi)));
            if (ok_px > 0) dual_w   = std::max(dual_w,   MulDiv(ok_px + st->S(40), 96, static_cast<int>(st->dpi)));
            if (ca_px > 0) dual_w   = std::max(dual_w,   MulDiv(ca_px + st->S(40), 96, static_cast<int>(st->dpi)));
            if (st->cancel_text.empty()) {
                st->h_btn_right = mk_btn(st->confirm_text.c_str(), cw - 24 - single_w, btn_y, single_w, 28, IDOK);
                SetFocus(st->h_btn_right);
            } else {
                st->h_btn_left  = mk_btn(st->cancel_text.c_str(),  cw - 24 - dual_w * 2 - 8, btn_y, dual_w, 28, IDCANCEL);
                st->h_btn_right = mk_btn(st->confirm_text.c_str(), cw - 24 - dual_w,            btn_y, dual_w, 28, IDOK);
                if (!st->h_edit) SetFocus(st->h_btn_right);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRectColor(hdc, rc, Palette::Bg);

            if (st) {
                COLORREF bar_c = (st->accent == DialogAccent::Info) ? Palette::Blue : Palette::Red;
                RECT bar{0, 0, rc.right, st->S(3)};
                FillRectColor(hdc, bar, bar_c);

                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ old = SelectObject(hdc, st->font_title);
                SetTextColor(hdc, (st->accent == DialogAccent::Info) ? Palette::Dark : Palette::Red);
                RECT tr{st->S(24), st->S(18), rc.right - st->S(24), st->S(44)};
                DrawTextW(hdc, st->title.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                SelectObject(hdc, st->font_ui);
                SetTextColor(hdc, Palette::Text);
                int msg_bot = st->has_input ? st->S(82) : st->S(102);
                RECT mr{st->S(24), st->S(48), rc.right - st->S(24), msg_bot};
                DrawTextW(hdc, st->message.c_str(), -1, &mr, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

                if (old) SelectObject(hdc, old);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            if (st && st->br_bg) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, Palette::Text);
                SetBkColor(hdc, Palette::Bg);
                return reinterpret_cast<LRESULT>(st->br_bg);
            }
            break;
        }
        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
            if (mis && mis->CtlType == ODT_BUTTON && st) mis->itemHeight = st->S(28);
            return TRUE;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis && dis->CtlType == ODT_BUTTON && st) {
                FlatBtnStyle bst = FlatBtnStyle::Secondary;
                if (dis->CtlID == IDOK) {
                    bst = st->danger_confirm ? FlatBtnStyle::DangerSolid : FlatBtnStyle::Primary;
                }
                FlatButtonState bs{bst};
                draw_flat_button(*dis, bs, st->font_ui);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDOK) {
                if (st && st->has_input && st->h_edit) {
                    st->input_value = get_window_text_str(st->h_edit);
                }
                if (st) st->result = 1;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDCANCEL) {
                if (st) st->result = 0;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_KEYDOWN: {
            if (wp == VK_ESCAPE) {
                if (st) st->result = 0;
                DestroyWindow(hwnd);
                return 0;
            }
            if (wp == VK_RETURN && !(st && st->has_input && GetFocus() == st->h_edit)) {
                HWND f = GetFocus();
                if (st && st->h_btn_left && f == st->h_btn_left) {
                    st->result = 0;
                } else {
                    if (st && st->has_input && st->h_edit) {
                        st->input_value = get_window_text_str(st->h_edit);
                    }
                    st->result = 1;
                }
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) st->result = 0;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (st) {
                st->done = true;
                if (st->font_ui) { DeleteObject(st->font_ui); st->font_ui = nullptr; }
                if (st->font_title) { DeleteObject(st->font_title); st->font_title = nullptr; }
                if (st->br_bg) { DeleteObject(st->br_bg); st->br_bg = nullptr; }
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int run_flat_prompt_modal(HWND owner, FlatPromptState& st) {
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    const wchar_t* cls = L"FileGatherFlatPromptDlg";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &FlatPromptWndProc;
        wc.hInstance = hinst;
        wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);
        registered = true;
    }

    st.dpi = 96;
    if (owner) st.dpi = GetDpiForWindow(owner);
    if (!st.dpi) st.dpi = 96;

    int client_h = st.has_input ? 172 : 160;
    int cw_base = 400;
    if (st.lang == ActiveLang::Ru || st.lang == ActiveLang::De || st.lang == ActiveLang::Fr ||
        st.lang == ActiveLang::Es || st.lang == ActiveLang::Pt) {
        cw_base = 464;
    } else if (st.lang == ActiveLang::Ja || st.lang == ActiveLang::Ko) {
        cw_base = 436;
    }
    st.client_w = cw_base;
    RECT rc{0, 0, ScaleDpi(cw_base, st.dpi), ScaleDpi(client_h, st.dpi)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&rc, style, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    int x = 100, y = 100;
    RECT anchor{};
    if (owner && GetWindowRect(owner, &anchor)) {
        x = anchor.left + ((anchor.right - anchor.left) - w) / 2;
        y = anchor.top + ((anchor.bottom - anchor.top) - h) / 2;
    } else {
        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        x = wa.left + ((wa.right - wa.left) - w) / 2;
        y = wa.top + ((wa.bottom - wa.top) - h) / 2;
    }

    if (owner) EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, cls,
                               st.title.c_str(), style, x, y, w, h, owner, nullptr, hinst, &st);
    if (dlg) {
        ShowWindow(dlg, SW_SHOWNORMAL);
        UpdateWindow(dlg);
        MSG msg{};
        while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(dlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    return st.result;
}

} // namespace

void show_about_dialog(HWND owner, UINT dpi, const std::wstring& version,
                       const std::wstring& arch, const std::wstring& edition,
                       ActiveLang lang) {
    ensure_com_initialized();
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    const wchar_t* cls = L"FileGatherAboutDlgClass";

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &AboutWndProc;
    wc.hInstance = hinst;
    wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);

    AboutDlgState st;
    st.dpi = dpi ? dpi : 96;
    st.version = version;
    st.arch = arch;
    st.edition = edition;
    st.lang = lang;
    if (HDC hdc = GetDC(owner)) {
        HFONT fui = create_lang_font(lang, 13, st.dpi, FW_NORMAL, false);
        HFONT flnk = create_lang_font(lang, 13, st.dpi, FW_NORMAL, true);
        const auto& S10n = get_strings(lang);
        int tx = ScaleDpi(44, st.dpi);
        int max_right = 0;
        auto measure_line = [&](HFONT f, const std::wstring& s) {
            HGDIOBJ old = SelectObject(hdc, f);
            SIZE sz{};
            GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
            if (old) SelectObject(hdc, old);
            return tx + static_cast<int>(sz.cx);
        };
        max_right = std::max(max_right, measure_line(fui, std::wstring(S10n.about_version_prefix) + st.version));
        max_right = std::max(max_right, measure_line(fui, std::wstring(S10n.about_arch_prefix) + st.arch));
        max_right = std::max(max_right, measure_line(fui, S10n.about_author));
        int gh_lnk_x = measure_line(fui, S10n.about_github_prefix);
        int gh_end = gh_lnk_x + (measure_line(flnk, S10n.about_github_link) - tx);
        max_right = std::max(max_right, gh_end);
        if (fui) DeleteObject(fui);
        if (flnk) DeleteObject(flnk);
        ReleaseDC(owner, hdc);
        int needed_w = MulDiv(max_right + ScaleDpi(28, st.dpi), 96, static_cast<int>(st.dpi)) + 4;
        st.client_w = std::max(384, needed_w);
    }
    st.ok_w = (lang == ActiveLang::Ru || lang == ActiveLang::De) ? 88 : 76;

    RECT win_rc{0, 0, st.S(st.client_w), st.S(st.ftr_y + 54)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&win_rc, style, FALSE, WS_EX_DLGMODALFRAME);
    int w = win_rc.right - win_rc.left;
    int h = win_rc.bottom - win_rc.top;

    RECT orc{};
    if (owner && GetWindowRect(owner, &orc)) {
        win_rc.left = orc.left + ((orc.right - orc.left) - w) / 2;
        win_rc.top = orc.top + ((orc.bottom - orc.top) - h) / 2;
    } else {
        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        win_rc.left = wa.left + ((wa.right - wa.left) - w) / 2;
        win_rc.top = wa.top + ((wa.bottom - wa.top) - h) / 2;
    }

    const auto& S10n = get_strings(lang);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls, S10n.about_title, style,
                               win_rc.left, win_rc.top, w, h, owner, nullptr, hinst, &st);
    if (!dlg) return;

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOWNORMAL);
    UpdateWindow(dlg);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
}

bool show_gather_options_dialog(HWND owner, UINT dpi, GatherOptionsConfig& cfg, ActiveLang lang) {
    ensure_com_initialized();
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    const wchar_t* cls = L"FileGatherOptionsDlgClass";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &OptionsWndProc;
        wc.hInstance = hinst;
        wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);
        registered = true;
    }

    OptionsDlgState st;
    st.dpi = dpi ? dpi : 96;
    st.lang = lang;
    st.cfg = cfg;

    int opt_win_w = 556;
    if (lang == ActiveLang::En) opt_win_w = 584;
    else if (lang == ActiveLang::ZhTW) opt_win_w = 580;
    else if (lang == ActiveLang::Ru) opt_win_w = 704;
    else if (lang == ActiveLang::Es || lang == ActiveLang::Pt) opt_win_w = 680;
    else if (lang == ActiveLang::Fr) opt_win_w = 692;
    else if (lang == ActiveLang::De) opt_win_w = 728;
    else if (lang == ActiveLang::Ja || lang == ActiveLang::Ko) opt_win_w = 636;
    st.final_client_w = opt_win_w;
    RECT win_rc{0, 0, st.S(opt_win_w), st.S(542)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&win_rc, style, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
    int w = win_rc.right - win_rc.left;
    int h = win_rc.bottom - win_rc.top;

    RECT orc{};
    if (owner && GetWindowRect(owner, &orc)) {
        win_rc.left = orc.left + ((orc.right - orc.left) - w) / 2;
        win_rc.top = orc.top + ((orc.bottom - orc.top) - h) / 2;
    } else {
        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        win_rc.left = wa.left + ((wa.right - wa.left) - w) / 2;
        win_rc.top = wa.top + ((wa.bottom - wa.top) - h) / 2;
    }

    const auto& S10n = get_strings(lang);
    if (owner) EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, cls, S10n.opts_title, style,
                               win_rc.left, win_rc.top, w, h, owner, nullptr, hinst, &st);
    if (dlg) {
        ShowWindow(dlg, SW_SHOWNORMAL);
        UpdateWindow(dlg);
        MSG msg{};
        while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(dlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (st.accepted) {
        cfg = st.cfg;
        return true;
    }
    return false;
}

void show_flat_message_dialog(HWND owner, UINT, const std::wstring& title,
                              const std::wstring& message, DialogAccent accent,
                              ActiveLang lang) {
    const auto& S10n = get_strings(lang);
    FlatPromptState st;
    st.lang = lang;
    st.title = title;
    st.message = message;
    st.confirm_text = S10n.btn_ok;
    st.accent = accent;
    run_flat_prompt_modal(owner, st);
}

bool show_flat_confirm_dialog(HWND owner, UINT, const std::wstring& title,
                              const std::wstring& message,
                              const std::wstring& confirm_text,
                              const std::wstring& cancel_text,
                              bool danger_confirm,
                              ActiveLang lang) {
    FlatPromptState st;
    st.lang = lang;
    st.title = title;
    st.message = message;
    st.confirm_text = confirm_text;
    st.cancel_text = cancel_text;
    st.danger_confirm = danger_confirm;
    st.accent = danger_confirm ? DialogAccent::Warning : DialogAccent::Info;
    return run_flat_prompt_modal(owner, st) == 1;
}

bool show_flat_input_dialog(HWND owner, UINT, const std::wstring& title,
                            const std::wstring& prompt, std::wstring& inout_value,
                            ActiveLang lang) {
    const auto& S10n = get_strings(lang);
    FlatPromptState st;
    st.lang = lang;
    st.title = title;
    st.message = prompt;
    st.confirm_text = S10n.btn_ok;
    st.cancel_text = S10n.btn_cancel;
    st.has_input = true;
    st.input_value = inout_value;
    st.accent = DialogAccent::Info;
    if (run_flat_prompt_modal(owner, st) == 1) {
        inout_value = st.input_value;
        return true;
    }
    return false;
}

// ============================================================
// Dual-Mode Storage Folder Picker Dialog (Local PC / Phone Storage)
// ============================================================
namespace {

enum PickStorageCtrlId : int {
    ID_SP_TAB_LOCAL   = 4101,
    ID_SP_TAB_PHONE   = 4102,
    ID_SP_BTN_BROWSE  = 4103,
    ID_SP_PATH_EDIT   = 4104,
    ID_SP_BTN_UP      = 4105,
    ID_SP_BTN_NEWDIR  = 4106,
    ID_SP_BTN_REFRESH = 4107,
    ID_SP_LIST        = 4108,
    ID_SP_BTN_OK      = 4109,
    ID_SP_BTN_CANCEL  = 4110,
};

struct PickStorageState {
    HINSTANCE hinst = nullptr;
    HICON icon_app = nullptr;
    UINT dpi = 96;
    std::wstring title;
    ActiveLang lang = ActiveLang::ZhCN;
    bool phone_tab = false;
    std::wstring local_path;
    std::wstring phone_path = L"mtp://";
    std::wstring initial_dir;
    std::wstring selected_dir;
    bool accepted = false;
    bool done = false;
    bool phone_ok = true;
    bool phone_had_error = false;
    bool tabs_sized = false;
    UINT passed_dpi = 96;
    int client_w = 516;

    HFONT font_ui = nullptr;
    HBRUSH br_bg = nullptr;
    HoverTooltip hover_tip;

    HWND h_tab_local = nullptr;
    HWND h_tab_phone = nullptr;
    HWND h_btn_browse = nullptr;
    HWND h_path_edit = nullptr;
    HWND h_btn_up = nullptr;
    HWND h_btn_newdir = nullptr;
    HWND h_btn_refresh = nullptr;
    HWND h_list = nullptr;
    HWND h_btn_cancel = nullptr;
    HWND h_btn_ok = nullptr;

    FlatButtonState btn_states[4112]{};
    std::wstring btn_tooltips[4112]{};
    HWND hov_text_btn = nullptr;

    std::vector<DirEntryInfo> list_entries;
    std::vector<uint8_t> row_flags; // bit0=is_dir, bit1=is_parent_dir
    bool has_parent_row = false;
    std::wstring parent_row_path;

    int S(int px) const { return ScaleDpi(px, dpi); }
};

void align_picker_edit_vcenter(HWND edit, HFONT font_ui, int dpi) {
    if (!edit) return;
    RECT rc{};
    SendMessageW(edit, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&rc));
    RECT wrc{};
    GetClientRect(edit, &wrc);
    int font_h = ScaleDpi(18, dpi);
    if (HDC hdc = GetDC(edit)) {
        HGDIOBJ old = font_ui ? SelectObject(hdc, font_ui) : nullptr;
        TEXTMETRICW tm{};
        if (GetTextMetricsW(hdc, &tm)) font_h = tm.tmHeight;
        if (old) SelectObject(hdc, old);
        ReleaseDC(edit, hdc);
    }
    int pad = (wrc.bottom - wrc.top - font_h) / 2;
    if (pad < 2) pad = 2;
    rc.top = pad;
    rc.bottom = wrc.bottom;
    SendMessageW(edit, EM_SETRECT, 0, reinterpret_cast<LPARAM>(&rc));
}

LRESULT CALLBACK PickerBtnSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                        UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* st = reinterpret_cast<PickStorageState*>(dwRefData);
    const int id = static_cast<int>(uIdSubclass);
    if (!st || id < 0 || id >= 4112) return DefSubclassProc(hwnd, msg, wp, lp);
    auto& bs = st->btn_states[id];

    switch (msg) {
        case WM_MOUSEMOVE:
            if (IsWindowEnabled(hwnd)) {
                if (!bs.hovered) {
                    bs.hovered = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                }
                if (bs.icon != IconKind::None && !st->btn_tooltips[id].empty()) {
                    st->hover_tip.schedule_show(hwnd, st->btn_tooltips[id]);
                }
            }
            break;
        case WM_MOUSELEAVE:
            if (bs.hovered || bs.pressed) {
                bs.hovered = false;
                bs.pressed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            st->hover_tip.cancel_and_hide();
            break;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            st->hover_tip.cancel_and_hide();
            if (!bs.pressed) {
                bs.pressed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            if (bs.pressed) {
                bs.pressed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_ENABLE:
            if (!wp) {
                bs.hovered = false;
                bs.pressed = false;
                st->hover_tip.cancel_and_hide();
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, &PickerBtnSubclassProc, uIdSubclass);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK PickerHeaderSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                          UINT_PTR, DWORD_PTR dwRefData) {
    auto* st = reinterpret_cast<PickStorageState*>(dwRefData);
    if (!st) return DefSubclassProc(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT hrc{};
            GetClientRect(hwnd, &hrc);
            FillRectColor(hdc, hrc, Palette::Bg);

            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, Palette::Dark);
            HFONT fnt = st->font_ui ? st->font_ui : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
            HGDIOBJ old = SelectObject(hdc, fnt);

            int cnt = static_cast<int>(SendMessageW(hwnd, HDM_GETITEMCOUNT, 0, 0));
            for (int i = 0; i < cnt; ++i) {
                RECT irc{};
                SendMessageW(hwnd, HDM_GETITEMRECT, i, reinterpret_cast<LPARAM>(&irc));
                if (IsRectEmpty(&irc)) continue;

                FillRectColor(hdc, irc, Palette::Bg);

                wchar_t text[128]{};
                HDITEMW hdi{};
                hdi.mask = HDI_TEXT;
                hdi.pszText = text;
                hdi.cchTextMax = 128;
                SendMessageW(hwnd, HDM_GETITEMW, i, reinterpret_cast<LPARAM>(&hdi));

                RECT tr{irc.left + st->S(8), irc.top, irc.right - st->S(4), irc.bottom - st->S(1)};
                DrawTextW(hdc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                RECT vr{irc.right - 1, irc.top + st->S(4), irc.right, irc.bottom - st->S(2)};
                FillRectColor(hdc, vr, Palette::Divider);
            }

            RECT br{hrc.left, hrc.bottom - 1, hrc.right, hrc.bottom};
            FillRectColor(hdc, br, Palette::Border);

            if (old) SelectObject(hdc, old);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, &PickerHeaderSubclassProc, 0);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void resize_picker_columns(HWND lv, ActiveLang lang, UINT dpi) {
    if (!lv) return;
    RECT crc{};
    GetClientRect(lv, &crc);
    int total = crc.right;
    if (total <= ScaleDpi(120, dpi)) return;
    bool has_vsb = (GetWindowLongPtrW(lv, GWL_STYLE) & WS_VSCROLL) != 0;
    int sb = has_vsb ? GetSystemMetrics(SM_CXVSCROLL) : 0;
    int usable = std::max(ScaleDpi(180, dpi), total - sb - ScaleDpi(2, dpi));

    int c0 = usable * 36 / 100;
    int c1 = usable * 17 / 100;
    int c2 = usable * 29 / 100;
    int c3_min = ScaleDpi(68, dpi);
    if (lang == ActiveLang::ZhTW || lang == ActiveLang::Ja || lang == ActiveLang::Ko) {
        c3_min = ScaleDpi(100, dpi);
        c2 = usable * 27 / 100;
    } else if (lang == ActiveLang::Ru) {
        c0 = usable * 38 / 100;
        c1 = usable * 14 / 100;
        c2 = usable * 29 / 100;
        c3_min = ScaleDpi(112, dpi);
    } else if (lang == ActiveLang::Es || lang == ActiveLang::Pt || lang == ActiveLang::Fr || lang == ActiveLang::De) {
        c0 = usable * 35 / 100;
        c1 = usable * 15 / 100;
        c2 = usable * 29 / 100;
        c3_min = ScaleDpi(116, dpi);
    }
    int c3 = std::max(c3_min, usable - c0 - c1 - c2);

    SendMessageW(lv, LVM_SETCOLUMNWIDTH, 0, MAKELPARAM(c0, 0));
    SendMessageW(lv, LVM_SETCOLUMNWIDTH, 1, MAKELPARAM(c1, 0));
    SendMessageW(lv, LVM_SETCOLUMNWIDTH, 2, MAKELPARAM(c2, 0));
    SendMessageW(lv, LVM_SETCOLUMNWIDTH, 3, MAKELPARAM(c3, 0));
}

void refresh_picker_phone_list(HWND hwnd, PickStorageState* st) {
    if (!st || !st->h_list) return;
    const auto& S10n = get_strings(st->lang);
    SendMessageW(st->h_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(st->h_list, LVM_DELETEALLITEMS, 0, 0);
    st->list_entries.clear();
    st->row_flags.clear();
    st->has_parent_row = false;
    st->parent_row_path.clear();
    st->phone_had_error = false;

    set_window_text_str(st->h_path_edit, st->phone_path);
    align_picker_edit_vcenter(st->h_path_edit, st->font_ui, st->dpi);
    int row = 0;

    std::wstring par = parent_portable_path(st->phone_path);
    if (!par.empty()) {
        st->has_parent_row = true;
        st->parent_row_path = par;
        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = row;
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<wchar_t*>(S10n.lv_parent_dir);
        lvi.lParam = -1;
        int idx = static_cast<int>(SendMessageW(st->h_list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi)));
        if (idx >= 0) {
            std::wstring up_t = L"<UP>";
            std::wstring mod_t = L"";
            std::wstring par_t = S10n.lv_parent_type;
            ListView_SetItemText(st->h_list, idx, 1, const_cast<wchar_t*>(up_t.c_str()));
            ListView_SetItemText(st->h_list, idx, 2, const_cast<wchar_t*>(mod_t.c_str()));
            ListView_SetItemText(st->h_list, idx, 3, const_cast<wchar_t*>(par_t.c_str()));
        }
        st->row_flags.push_back(0x03); // is_dir | is_parent_dir
        row++;
    } else if (st->phone_path.size() <= 6) {
        // Unified return-to-local row at mtp:// root
        st->has_parent_row = true;
        st->parent_row_path.clear(); // empty sentinel => return to Local PC
        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = row;
        lvi.iSubItem = 0;
        std::wstring back_name = std::wstring(L"[..] ") + S10n.menu_back_to_local;
        lvi.pszText = const_cast<wchar_t*>(back_name.c_str());
        lvi.lParam = -1;
        int idx = static_cast<int>(SendMessageW(st->h_list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi)));
        if (idx >= 0) {
            std::wstring loc_t = L"<LOC>";
            std::wstring mod_t = L"";
            std::wstring par_t = S10n.lv_parent_type;
            ListView_SetItemText(st->h_list, idx, 1, const_cast<wchar_t*>(loc_t.c_str()));
            ListView_SetItemText(st->h_list, idx, 2, const_cast<wchar_t*>(mod_t.c_str()));
            ListView_SetItemText(st->h_list, idx, 3, const_cast<wchar_t*>(par_t.c_str()));
        }
        st->row_flags.push_back(0x03);
        row++;
    }

    HCURSOR old_cur = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    Status st_res = portable_list_entries(st->phone_path, st->list_entries, active_to_core_lang(st->lang));
    if (old_cur) SetCursor(old_cur);

    if (!st_res.ok()) {
        st->phone_had_error = true;
    } else {
        for (size_t i = 0; i < st->list_entries.size(); ++i) {
            const auto& e = st->list_entries[i];
            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT | LVIF_PARAM;
            lvi.iItem = row + static_cast<int>(i);
            lvi.iSubItem = 0;
            lvi.pszText = const_cast<wchar_t*>(e.name.c_str());
            lvi.lParam = static_cast<LPARAM>(i);
            int idx = static_cast<int>(SendMessageW(st->h_list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi)));
            if (idx >= 0) {
                std::wstring sz = e.size_str;
                std::wstring mod = e.modified_str;
                std::wstring tp = e.type_str;
                ListView_SetItemText(st->h_list, idx, 1, const_cast<wchar_t*>(sz.c_str()));
                ListView_SetItemText(st->h_list, idx, 2, const_cast<wchar_t*>(mod.c_str()));
                ListView_SetItemText(st->h_list, idx, 3, const_cast<wchar_t*>(tp.c_str()));
            }
            st->row_flags.push_back(e.is_dir ? 0x01 : 0x00);
        }
    }

    bool can_up = !parent_portable_path(st->phone_path).empty() || st->phone_path.size() <= 6;
    PortablePathParts pp = parse_portable_path(st->phone_path);
    bool can_newdir = pp.valid && !pp.is_root && !pp.storage_name.empty();
    EnableWindow(st->h_btn_up, can_up);
    EnableWindow(st->h_btn_newdir, can_newdir);
    EnableWindow(st->h_btn_ok, st->phone_tab ? (!pp.is_root && !pp.device_name.empty()) : !st->local_path.empty());

    SendMessageW(st->h_list, WM_SETREDRAW, TRUE, 0);
    resize_picker_columns(st->h_list, st->lang, st->dpi);
    InvalidateRect(st->h_list, nullptr, TRUE);
    InvalidateRect(hwnd, nullptr, TRUE);
}

void refresh_picker_local_list(HWND hwnd, PickStorageState* st) {
    if (!st || !st->h_list) return;
    const auto& S10n = get_strings(st->lang);
    SendMessageW(st->h_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(st->h_list, LVM_DELETEALLITEMS, 0, 0);
    st->list_entries.clear();
    st->row_flags.clear();
    st->has_parent_row = false;
    st->parent_row_path.clear();

    if (!st->local_path.empty()) {
        set_window_text_str(st->h_path_edit, st->local_path);
        align_picker_edit_vcenter(st->h_path_edit, st->font_ui, st->dpi);
        std::wstring par;
        std::wstring norm = normalize_dir_path(st->local_path);
        if (norm.size() > 3) {
            fs::path fp(norm);
            std::wstring ps = fp.parent_path().wstring();
            if (!ps.empty() && ps.size() == 2 && ps[1] == L':') ps.push_back(L'\\');
            par = ps;
        }
        int row = 0;
        if (!par.empty()) {
            st->has_parent_row = true;
            st->parent_row_path = par;
            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT | LVIF_PARAM;
            lvi.iItem = row;
            lvi.pszText = const_cast<wchar_t*>(S10n.lv_parent_dir);
            lvi.lParam = -1;
            int idx = static_cast<int>(SendMessageW(st->h_list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi)));
            if (idx >= 0) {
                std::wstring up_t = L"<UP>";
                std::wstring mod_t = L"";
                std::wstring par_t = S10n.lv_parent_type;
                ListView_SetItemText(st->h_list, idx, 1, const_cast<wchar_t*>(up_t.c_str()));
                ListView_SetItemText(st->h_list, idx, 2, const_cast<wchar_t*>(mod_t.c_str()));
                ListView_SetItemText(st->h_list, idx, 3, const_cast<wchar_t*>(par_t.c_str()));
            }
            st->row_flags.push_back(0x03);
            row++;
        }
        std::vector<DirEntryInfo> all_e;
        if (list_directory_entries(norm, all_e, false, active_to_core_lang(st->lang)).ok()) {
            for (const auto& e : all_e) {
                if (e.is_dir) st->list_entries.push_back(e);
            }
        }
        for (size_t i = 0; i < st->list_entries.size(); ++i) {
            const auto& e = st->list_entries[i];
            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT | LVIF_PARAM;
            lvi.iItem = row + static_cast<int>(i);
            lvi.pszText = const_cast<wchar_t*>(e.name.c_str());
            lvi.lParam = static_cast<LPARAM>(i);
            int idx = static_cast<int>(SendMessageW(st->h_list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi)));
            if (idx >= 0) {
                std::wstring sz = e.size_str.empty() ? L"<DIR>" : e.size_str;
                std::wstring mod = e.modified_str;
                std::wstring tp = e.type_str.empty() ? std::wstring(S10n.lv_folder_type) : e.type_str;
                ListView_SetItemText(st->h_list, idx, 1, const_cast<wchar_t*>(sz.c_str()));
                ListView_SetItemText(st->h_list, idx, 2, const_cast<wchar_t*>(mod.c_str()));
                ListView_SetItemText(st->h_list, idx, 3, const_cast<wchar_t*>(tp.c_str()));
            }
            st->row_flags.push_back(0x01);
        }
        EnableWindow(st->h_btn_up, st->has_parent_row);
        EnableWindow(st->h_btn_newdir, fs::is_directory(st->local_path));
        EnableWindow(st->h_btn_ok, !st->local_path.empty());
    } else {
        // Show local drives
        set_window_text_str(st->h_path_edit, S10n.tab_local_pc);
        align_picker_edit_vcenter(st->h_path_edit, st->font_ui, st->dpi);
        DWORD drives = GetLogicalDrives();
        int row = 0;
        for (int i = 0; i < 26; ++i) {
            if ((drives & (1u << i)) == 0) continue;
            wchar_t root[4] = { static_cast<wchar_t>(L'A' + i), L':', L'\\', L'\0' };
            wchar_t vol[MAX_PATH + 1]{};
            GetVolumeInformationW(root, vol, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0);
            std::wstring label = vol[0]
                ? (std::wstring(vol) + L" (" + std::wstring(root, 2) + L")")
                : (std::wstring(S10n.lbl_local_disk_prefix) + std::wstring(root, 2) + L")");
            DirEntryInfo di;
            di.name = label;
            di.full_path = root;
            di.is_dir = true;
            di.size_str = L"<DIR>";
            di.modified_str = L"";
            di.type_str = S10n.lbl_drive_type;
            st->list_entries.push_back(di);

            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT | LVIF_PARAM;
            lvi.iItem = row;
            lvi.pszText = const_cast<wchar_t*>(st->list_entries.back().name.c_str());
            lvi.lParam = static_cast<LPARAM>(st->list_entries.size() - 1);
            int idx = static_cast<int>(SendMessageW(st->h_list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi)));
            if (idx >= 0) {
                std::wstring sz = L"<DIR>";
                std::wstring mod = L"";
                std::wstring tp = st->list_entries.back().type_str;
                ListView_SetItemText(st->h_list, idx, 1, const_cast<wchar_t*>(sz.c_str()));
                ListView_SetItemText(st->h_list, idx, 2, const_cast<wchar_t*>(mod.c_str()));
                ListView_SetItemText(st->h_list, idx, 3, const_cast<wchar_t*>(tp.c_str()));
            }
            st->row_flags.push_back(0x01);
            row++;
        }
        EnableWindow(st->h_btn_up, FALSE);
        EnableWindow(st->h_btn_newdir, FALSE);
        EnableWindow(st->h_btn_ok, FALSE);
    }

    SendMessageW(st->h_list, WM_SETREDRAW, TRUE, 0);
    resize_picker_columns(st->h_list, st->lang, st->dpi);
    InvalidateRect(st->h_list, nullptr, TRUE);
    InvalidateRect(hwnd, nullptr, TRUE);
}

void layout_picker_tabs(PickStorageState* st) {
    if (!st || !st->h_tab_local || !st->h_tab_phone || !st->font_ui) return;
    const auto& S10n = get_strings(st->lang);
    const int pad_x = st->S(16);
    const int tab_y = st->S(12);
    const int tab_h = st->S(26);
    const int tab_gap = st->S(8);
    const int lr_pad_phys = st->S(14); // 所有语言统一：左右留白严格等宽

    auto measure_btn_text = [&](HWND btn, const std::wstring& text) -> int {
        if (text.empty()) return 0;
        HFONT use_fnt = reinterpret_cast<HFONT>(SendMessageW(btn, WM_GETFONT, 0, 0));
        if (!use_fnt) use_fnt = st->font_ui;

        HDC hdc = GetDC(btn);
        bool release_hwnd_dc = (hdc != nullptr);
        if (!hdc) {
            hdc = CreateCompatibleDC(nullptr);
            release_hwnd_dc = false;
        }
        int measured = 0;
        if (hdc) {
            HGDIOBJ old = SelectObject(hdc, use_fnt);
            SetBkMode(hdc, TRANSPARENT);
            RECT rc{0, 0, 0, 0};
            DrawTextW(hdc, text.c_str(), -1, &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            int dt_w = static_cast<int>(rc.right - rc.left);
            SIZE sz{};
            if (GetTextExtentPoint32W(hdc, text.c_str(), static_cast<int>(text.size()), &sz)) {
                measured = std::max(dt_w, static_cast<int>(sz.cx));
            } else {
                measured = dt_w;
            }
            if (old) SelectObject(hdc, old);
            if (release_hwnd_dc) ReleaseDC(btn, hdc);
            else DeleteDC(hdc);
        }
        // 保底估算，确保任何情况下绝不遮挡字符
        int min_safe = static_cast<int>(text.size()) * st->S(st->lang == ActiveLang::ZhCN || st->lang == ActiveLang::ZhTW ? 13 : 9);
        return std::max(measured, min_safe);
    };

    const int w_local = std::max(st->S(64), measure_btn_text(st->h_tab_local, S10n.tab_local_pc) + lr_pad_phys * 2);
    const int w_phone = std::max(st->S(64), measure_btn_text(st->h_tab_phone, S10n.btn_phone_storage) + lr_pad_phys * 2);
    const int need_w = MulDiv(pad_x * 2 + w_local + tab_gap + w_phone, 96, static_cast<int>(st->dpi)) + 4;
    if (need_w > st->client_w) {
        st->client_w = need_w;
        RECT wr{0, 0, st->S(st->client_w), st->S(375)};
        AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
        SetWindowPos(st->h_tab_local ? GetParent(st->h_tab_local) : nullptr, nullptr, 0, 0,
                     wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    MoveWindow(st->h_tab_local, pad_x, tab_y, w_local, tab_h, TRUE);
    MoveWindow(st->h_tab_phone, pad_x + w_local + tab_gap, tab_y, w_phone, tab_h, TRUE);
    InvalidateRect(st->h_tab_local, nullptr, TRUE);
    InvalidateRect(st->h_tab_phone, nullptr, TRUE);
    st->tabs_sized = true;
}

void sync_picker_mode(HWND hwnd, PickStorageState* st) {
    if (!st) return;
    st->hover_tip.cancel_and_hide();
    InvalidateRect(st->h_tab_local, nullptr, TRUE);
    InvalidateRect(st->h_tab_phone, nullptr, TRUE);
    if (st->phone_tab) {
        refresh_picker_phone_list(hwnd, st);
    } else {
        refresh_picker_local_list(hwnd, st);
    }
}

LRESULT CALLBACK PickStorageWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PickStorageState* st = reinterpret_cast<PickStorageState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            st = static_cast<PickStorageState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CREATE: {
            if (!st) return -1;
            st->hinst = GetModuleHandleW(nullptr);
            st->dpi = st->passed_dpi ? st->passed_dpi : GetDpiForWindow(hwnd);
            if (!st->dpi) st->dpi = 96;
            st->icon_app = LoadIconW(st->hinst, MAKEINTRESOURCEW(101));
            st->font_ui = create_lang_font(st->lang, 13, st->dpi, FW_NORMAL, false);
            st->br_bg = CreateSolidBrush(Palette::Bg);
            st->hover_tip.create(st->hinst, st->font_ui, st->dpi);

            const auto& S10n = get_strings(st->lang);
            int W = st->client_w;
            int ok_w = 76;
            int can_w = 76;
            if (st->lang == ActiveLang::En) {
                ok_w = 82; can_w = 88;
            } else if (st->lang == ActiveLang::ZhTW) {
                ok_w = 78; can_w = 78;
            } else if (st->lang == ActiveLang::Ru) {
                ok_w = 94; can_w = 112;
            } else if (st->lang == ActiveLang::Es || st->lang == ActiveLang::Pt || st->lang == ActiveLang::Fr || st->lang == ActiveLang::De) {
                ok_w = 96; can_w = 118;
            } else if (st->lang == ActiveLang::Ja || st->lang == ActiveLang::Ko) {
                ok_w = 88; can_w = 104;
            }
            int ok_px  = measure_hwnd_text_px(hwnd, st->font_ui, S10n.btn_ok);
            int can_px = measure_hwnd_text_px(hwnd, st->font_ui, S10n.btn_cancel);
            if (ok_px > 0)  ok_w  = std::max(ok_w,  MulDiv(ok_px  + st->S(34), 96, static_cast<int>(st->dpi)));
            if (can_px > 0) can_w = std::max(can_w, MulDiv(can_px + st->S(34), 96, static_cast<int>(st->dpi)));
            const int pad = 16;
            int need_w_btns = MulDiv((ok_w + 8 + can_w + pad * 2), 96, static_cast<int>(st->dpi));
            if (need_w_btns > W) {
                W = need_w_btns;
                st->client_w = W;
                RECT wr{0, 0, st->S(W), st->S(375)};
                AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
                SetWindowPos(hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            const int list_w = W - 2 * pad;

            auto mk_text_btn = [&](const wchar_t* txt, int x, int y, int w, int h, int id, DWORD extra = 0) -> HWND {
                st->btn_states[id].style = (id == ID_SP_BTN_OK) ? FlatBtnStyle::Primary : FlatBtnStyle::Secondary;
                st->btn_states[id].icon = IconKind::None;
                st->btn_tooltips[id].clear();
                HWND b = CreateWindowExW(0, L"BUTTON", txt,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | extra,
                                         st->S(x), st->S(y), st->S(w), st->S(h),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                         st->hinst, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                if (b) SetWindowSubclass(b, &PickerBtnSubclassProc, static_cast<UINT_PTR>(id), reinterpret_cast<DWORD_PTR>(st));
                return b;
            };

            auto mk_icon_btn = [&](IconKind icon, const wchar_t* tip, int x, int y, int sz, int id, bool highlight_accent = false) -> HWND {
                st->btn_states[id].style = FlatBtnStyle::Ghost;
                st->btn_states[id].icon = icon;
                st->btn_states[id].active = highlight_accent;
                st->btn_tooltips[id] = tip ? tip : L"";
                HWND b = CreateWindowExW(0, L"BUTTON", tip ? tip : L"",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                         st->S(x), st->S(y), st->S(sz), st->S(sz),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                         st->hinst, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                if (b) SetWindowSubclass(b, &PickerBtnSubclassProc, static_cast<UINT_PTR>(id), reinterpret_cast<DWORD_PTR>(st));
                return b;
            };

            // 1. Tabs: 所有语言统一按左右留白等宽渲染，选中仅变色不变字体/字号
            const int tab_y = st->S(12);
            const int tab_h = st->S(26);
            const int tab_gap = st->S(8);
            auto mk_text_btn_phys = [&](const wchar_t* txt, int x_px, int y_px, int w_px, int h_px, int id) -> HWND {
                st->btn_states[id].style = FlatBtnStyle::Secondary;
                st->btn_states[id].icon = IconKind::None;
                st->btn_tooltips[id].clear();
                HWND b = CreateWindowExW(0, L"BUTTON", txt,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                         x_px, y_px, w_px, h_px,
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                         st->hinst, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                if (b) SetWindowSubclass(b, &PickerBtnSubclassProc, static_cast<UINT_PTR>(id), reinterpret_cast<DWORD_PTR>(st));
                return b;
            };
            st->h_tab_local = mk_text_btn_phys(S10n.tab_local_pc,      st->S(pad),                       tab_y, st->S(80), tab_h, ID_SP_TAB_LOCAL);
            st->h_tab_phone = mk_text_btn_phys(S10n.btn_phone_storage, st->S(pad) + st->S(80) + tab_gap, tab_y, st->S(80), tab_h, ID_SP_TAB_PHONE);
            layout_picker_tabs(st);

            // 2. Path Edit + 4 equal square icon buttons matching main window (Browse / New Folder / Up / Refresh) with hover tooltips
            const int sq = 26;
            const int igap = 4;
            const int icon_group_w = 4 * sq + 3 * igap; // 116
            const int path_y = 46;
            const int path_w = list_w - icon_group_w - 6;

            st->h_path_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                              st->S(pad), st->S(path_y), st->S(path_w), st->S(sq),
                                              hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SP_PATH_EDIT)),
                                              st->hinst, nullptr);
            SendMessageW(st->h_path_edit, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
            SetWindowTheme(st->h_path_edit, L"", L"");
            align_picker_edit_vcenter(st->h_path_edit, st->font_ui, st->dpi);

            int bx = pad + path_w + 6;
            st->h_btn_browse  = mk_icon_btn(IconKind::BrowseFolder, S10n.tip_browse_folder, bx, path_y, sq, ID_SP_BTN_BROWSE, true); bx += sq + igap;
            st->h_btn_newdir  = mk_icon_btn(IconKind::NewFolder,    S10n.tip_new_folder,   bx, path_y, sq, ID_SP_BTN_NEWDIR, false); bx += sq + igap;
            st->h_btn_up      = mk_icon_btn(IconKind::ArrowUp,      S10n.tip_go_up,        bx, path_y, sq, ID_SP_BTN_UP,     false); bx += sq + igap;
            st->h_btn_refresh = mk_icon_btn(IconKind::Refresh,      S10n.tip_refresh,      bx, path_y, sq, ID_SP_BTN_REFRESH, false);

            // 3. ListView (4 columns matching main window: 名称 | 大小 | 修改时间 | 类型)
            st->h_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS,
                                         st->S(pad), st->S(80), st->S(list_w), st->S(242),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SP_LIST)),
                                         st->hinst, nullptr);
            SendMessageW(st->h_list, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
            SetWindowTheme(st->h_list, L"", L"");
            SendMessageW(st->h_list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
                         static_cast<LPARAM>(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES));
            SendMessageW(st->h_list, LVM_SETBKCOLOR, 0, static_cast<LPARAM>(Palette::Bg));
            SendMessageW(st->h_list, LVM_SETTEXTBKCOLOR, 0, static_cast<LPARAM>(Palette::Bg));
            SendMessageW(st->h_list, LVM_SETTEXTCOLOR, 0, static_cast<LPARAM>(Palette::Text));

            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
            col.fmt = LVCFMT_LEFT;
            col.pszText = const_cast<wchar_t*>(S10n.col_name);
            col.cx = st->S(st->lang == ActiveLang::Ru ? 160 : 172);
            SendMessageW(st->h_list, LVM_INSERTCOLUMNW, 0, reinterpret_cast<LPARAM>(&col));
            col.pszText = const_cast<wchar_t*>(S10n.col_size);
            col.cx = st->S(st->lang == ActiveLang::Ru ? 78 : 68);
            SendMessageW(st->h_list, LVM_INSERTCOLUMNW, 1, reinterpret_cast<LPARAM>(&col));
            col.pszText = const_cast<wchar_t*>(S10n.col_modified);
            col.cx = st->S(st->lang == ActiveLang::Ru ? 164 : 132);
            SendMessageW(st->h_list, LVM_INSERTCOLUMNW, 2, reinterpret_cast<LPARAM>(&col));
            col.pszText = const_cast<wchar_t*>(S10n.col_type);
            col.cx = st->S(st->lang == ActiveLang::Ru ? 112 : 74);
            SendMessageW(st->h_list, LVM_INSERTCOLUMNW, 3, reinterpret_cast<LPARAM>(&col));

            if (HWND hdr = reinterpret_cast<HWND>(SendMessageW(st->h_list, LVM_GETHEADER, 0, 0))) {
                SendMessageW(hdr, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                SetWindowTheme(hdr, L"", L"");
                SetWindowSubclass(hdr, &PickerHeaderSubclassProc, 0, reinterpret_cast<DWORD_PTR>(st));
            }

            // 4. Compact bottom bar below divider (divider y=332..333, client bottom y=375 -> 42px bar; 28px buttons centered at y=340)
            const int btn_y = 340;
            const int btn_h = 28;
            st->h_btn_cancel = mk_text_btn(S10n.btn_cancel, pad + list_w - ok_w - 8 - can_w, btn_y, can_w, btn_h, ID_SP_BTN_CANCEL);
            st->h_btn_ok     = mk_text_btn(S10n.btn_ok,     pad + list_w - ok_w,              btn_y, ok_w,  btn_h, ID_SP_BTN_OK, BS_DEFPUSHBUTTON);

            sync_picker_mode(hwnd, st);
            SetFocus(st->h_list);
            return 0;
        }
        case WM_SHOWWINDOW:
            if (st && wp == TRUE && !st->tabs_sized) {
                layout_picker_tabs(st);
            }
            break;
        case WM_ACTIVATE:
            if (st && LOWORD(wp) == WA_INACTIVE) {
                st->hover_tip.cancel_and_hide();
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRectColor(hdc, rc, Palette::Bg);
            if (st) {
                RECT div{0, st->S(332), rc.right, st->S(333)};
                FillRectColor(hdc, div, Palette::Divider);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            if (st && st->br_bg) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, Palette::Text);
                SetBkColor(hdc, Palette::Bg);
                return reinterpret_cast<LRESULT>(st->br_bg);
            }
            break;
        }
        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
            if (mis && mis->CtlType == ODT_BUTTON && st) {
                if (mis->CtlID == ID_SP_TAB_LOCAL || mis->CtlID == ID_SP_TAB_PHONE) {
                    mis->itemHeight = st->S(26);
                } else if (mis->CtlID == ID_SP_BTN_BROWSE || mis->CtlID == ID_SP_BTN_NEWDIR ||
                           mis->CtlID == ID_SP_BTN_UP || mis->CtlID == ID_SP_BTN_REFRESH) {
                    mis->itemHeight = st->S(26);
                } else {
                    mis->itemHeight = st->S(28);
                }
            }
            return TRUE;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis && dis->CtlType == ODT_BUTTON && st) {
                int id = static_cast<int>(dis->CtlID);
                if (id == ID_SP_TAB_LOCAL || id == ID_SP_TAB_PHONE) {
                    bool active = (id == ID_SP_TAB_LOCAL) ? !st->phone_tab : st->phone_tab;
                    bool hov = st->btn_states[id].hovered && IsWindowEnabled(dis->hwndItem);
                    wchar_t label[128]{};
                    GetWindowTextW(dis->hwndItem, label, 128);
                    COLORREF bg = active ? Palette::BlueSoft : (hov ? Palette::SurfaceHover : Palette::Bg);
                    COLORREF border = active ? Palette::Blue : (hov ? Palette::BlueBorder : Palette::Border);
                    COLORREF fg = active ? Palette::Blue : (hov ? Palette::Blue : Palette::Text);
                    FillRectColor(dis->hDC, dis->rcItem, bg);
                    DrawBorderRect(dis->hDC, dis->rcItem, border, 1);
                    if (active) {
                        RECT bar{dis->rcItem.left + 1, dis->rcItem.bottom - 2, dis->rcItem.right - 1, dis->rcItem.bottom};
                        FillRectColor(dis->hDC, bar, Palette::Blue);
                    }
                    SetBkMode(dis->hDC, TRANSPARENT);
                    SetTextColor(dis->hDC, fg);
                    // Font & size ALWAYS identical regardless of active state (color change only)
                    HGDIOBJ old = SelectObject(dis->hDC, st->font_ui);
                    DrawTextW(dis->hDC, label, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    if (old) SelectObject(dis->hDC, old);
                    return TRUE;
                }
                if (id == ID_SP_BTN_BROWSE || id == ID_SP_BTN_NEWDIR || id == ID_SP_BTN_UP || id == ID_SP_BTN_REFRESH) {
                    draw_icon_button(*dis, st->btn_states[id], st->dpi);
                    return TRUE;
                }
                draw_flat_button(*dis, st->btn_states[id], st->font_ui);
                return TRUE;
            }
            break;
        }
        case WM_NOTIFY: {
            auto* nmhdr = reinterpret_cast<LPNMHDR>(lp);
            if (nmhdr && nmhdr->hwndFrom == st->h_list) {
                if (nmhdr->code == NM_CUSTOMDRAW) {
                    auto* cd = reinterpret_cast<LPNMLVCUSTOMDRAW>(lp);
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                        size_t row = static_cast<size_t>(cd->nmcd.dwItemSpec);
                        bool selected = (ListView_GetItemState(st->h_list, static_cast<int>(row), LVIS_SELECTED) & LVIS_SELECTED) != 0;
                        uint8_t fl = (row < st->row_flags.size()) ? st->row_flags[row] : 0;
                        bool is_par = (fl & 0x02) != 0;
                        bool is_dir = (fl & 0x01) != 0;
                        if (selected) {
                            cd->clrTextBk = Palette::BlueSoft;
                            cd->clrText = Palette::Dark;
                        } else if (is_par) {
                            cd->clrTextBk = Palette::Surface;
                            cd->clrText = Palette::Muted;
                        } else if (is_dir) {
                            cd->clrTextBk = Palette::Bg;
                            cd->clrText = Palette::Dark;
                        } else {
                            cd->clrTextBk = Palette::Bg;
                            cd->clrText = Palette::Text;
                        }
                        return CDRF_NEWFONT;
                    }
                }
                if (nmhdr->code == NM_DBLCLK) {
                    auto* nmlv = reinterpret_cast<LPNMITEMACTIVATE>(lp);
                    if (nmlv && nmlv->iItem >= 0) {
                        LVITEMW lvi{};
                        lvi.mask = LVIF_PARAM;
                        lvi.iItem = nmlv->iItem;
                        if (ListView_GetItem(st->h_list, &lvi)) {
                            if (lvi.lParam == -1 && st->has_parent_row) {
                                if (st->phone_tab) {
                                    if (st->parent_row_path.empty()) {
                                        st->phone_tab = false;
                                        sync_picker_mode(hwnd, st);
                                    } else {
                                        st->phone_path = st->parent_row_path;
                                        refresh_picker_phone_list(hwnd, st);
                                    }
                                } else {
                                    st->local_path = st->parent_row_path;
                                    refresh_picker_local_list(hwnd, st);
                                }
                                return 0;
                            }
                            size_t idx = static_cast<size_t>(lvi.lParam);
                            if (idx < st->list_entries.size() && st->list_entries[idx].is_dir) {
                                std::wstring next_p = st->list_entries[idx].full_path;
                                if (st->phone_tab) {
                                    st->phone_path = next_p;
                                    refresh_picker_phone_list(hwnd, st);
                                } else {
                                    st->local_path = next_p;
                                    refresh_picker_local_list(hwnd, st);
                                }
                            }
                        }
                    }
                    return 0;
                }
            }
            break;
        }
        case WM_COMMAND: {
            if (!st) break;
            const int id = LOWORD(wp);
            const auto& S10n = get_strings(st->lang);
            st->hover_tip.cancel_and_hide();

            if (id == ID_SP_TAB_LOCAL) {
                st->phone_tab = false;
                sync_picker_mode(hwnd, st);
                return 0;
            }
            if (id == ID_SP_TAB_PHONE) {
                st->phone_tab = true;
                sync_picker_mode(hwnd, st);
                return 0;
            }
            if (id == ID_SP_BTN_BROWSE) {
                std::wstring init_dir = st->phone_tab ? L"" : st->local_path;
                std::wstring picked = pick_folder_dialog(hwnd, st->title.c_str(), init_dir);
                if (!picked.empty()) {
                    st->selected_dir = picked;
                    st->accepted = true;
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            if (id == ID_SP_BTN_UP) {
                if (st->phone_tab) {
                    if (st->phone_path.size() <= 6) {
                        st->phone_tab = false;
                        sync_picker_mode(hwnd, st);
                    } else {
                        std::wstring par = parent_portable_path(st->phone_path);
                        if (!par.empty()) {
                            st->phone_path = par;
                            refresh_picker_phone_list(hwnd, st);
                        }
                    }
                } else {
                    if (st->has_parent_row) {
                        st->local_path = st->parent_row_path;
                        refresh_picker_local_list(hwnd, st);
                    }
                }
                return 0;
            }
            if (id == ID_SP_BTN_NEWDIR) {
                if (st->phone_tab) {
                    std::wstring name;
                    if (show_flat_input_dialog(hwnd, st->dpi, S10n.dlg_new_folder_title,
                                               S10n.dlg_new_folder_prompt, name, st->lang)) {
                        name = trim_ws(name);
                        if (name.empty() || name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) {
                            show_flat_message_dialog(hwnd, st->dpi, S10n.dlg_err_title, S10n.status_new_folder_fail,
                                                     DialogAccent::Error, st->lang);
                        } else {
                            std::wstring new_p = join_portable_path(st->phone_path, name);
                            std::wstring err;
                            if (portable_create_directory(new_p, &err)) {
                                refresh_picker_phone_list(hwnd, st);
                            } else {
                                show_flat_message_dialog(hwnd, st->dpi, S10n.dlg_err_title,
                                                         err.empty() ? std::wstring(S10n.status_new_folder_fail) : err,
                                                         DialogAccent::Error, st->lang);
                            }
                        }
                    }
                } else if (!st->local_path.empty() && fs::is_directory(st->local_path)) {
                    std::wstring name;
                    if (show_flat_input_dialog(hwnd, st->dpi, S10n.dlg_new_folder_title,
                                               S10n.dlg_new_folder_prompt, name, st->lang)) {
                        name = trim_ws(name);
                        if (!name.empty() && name.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos) {
                            std::error_code ec;
                            fs::create_directory(fs::path(st->local_path) / name, ec);
                            refresh_picker_local_list(hwnd, st);
                        }
                    }
                }
                return 0;
            }
            if (id == ID_SP_BTN_REFRESH) {
                if (st->phone_tab) {
                    invalidate_portable_device_cache();
                    refresh_picker_phone_list(hwnd, st);
                } else {
                    refresh_picker_local_list(hwnd, st);
                }
                return 0;
            }
            if (id == ID_SP_BTN_CANCEL) {
                st->accepted = false;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == ID_SP_BTN_OK) {
                if (st->phone_tab) {
                    std::wstring chosen = st->phone_path;
                    int sel = ListView_GetNextItem(st->h_list, -1, LVNI_SELECTED);
                    if (sel >= 0) {
                        LVITEMW lvi{};
                        lvi.mask = LVIF_PARAM;
                        lvi.iItem = sel;
                        if (ListView_GetItem(st->h_list, &lvi) && lvi.lParam >= 0) {
                            size_t idx = static_cast<size_t>(lvi.lParam);
                            if (idx < st->list_entries.size() && st->list_entries[idx].is_dir) {
                                chosen = st->list_entries[idx].full_path;
                            }
                        }
                    }
                    PortablePathParts pp = parse_portable_path(chosen);
                    if (!pp.valid || pp.is_root || pp.device_name.empty()) {
                        show_flat_message_dialog(hwnd, st->dpi, S10n.dlg_warn_title, S10n.msg_no_phone_connected,
                                                 DialogAccent::Warning, st->lang);
                        return 0;
                    }
                    st->selected_dir = chosen;
                    st->accepted = true;
                    DestroyWindow(hwnd);
                } else {
                    std::wstring chosen = st->local_path;
                    int sel = ListView_GetNextItem(st->h_list, -1, LVNI_SELECTED);
                    if (sel >= 0) {
                        LVITEMW lvi{};
                        lvi.mask = LVIF_PARAM;
                        lvi.iItem = sel;
                        if (ListView_GetItem(st->h_list, &lvi) && lvi.lParam >= 0) {
                            size_t idx = static_cast<size_t>(lvi.lParam);
                            if (idx < st->list_entries.size() && st->list_entries[idx].is_dir) {
                                chosen = st->list_entries[idx].full_path;
                            }
                        }
                    }
                    if (!chosen.empty()) {
                        st->selected_dir = chosen;
                        st->accepted = true;
                        DestroyWindow(hwnd);
                    }
                }
                return 0;
            }
            break;
        }
        case WM_KEYDOWN: {
            if (!st) break;
            if (wp == VK_RETURN && GetFocus() == st->h_path_edit) {
                std::wstring p = trim_ws(get_window_text_str(st->h_path_edit));
                if (st->phone_tab) {
                    if (is_portable_path(p)) {
                        st->phone_path = normalize_portable_path(p);
                        refresh_picker_phone_list(hwnd, st);
                    }
                } else if (!p.empty()) {
                    std::error_code ec;
                    if (fs::is_directory(p, ec)) {
                        st->local_path = normalize_dir_path(p);
                        refresh_picker_local_list(hwnd, st);
                    }
                }
                return 0;
            }
            if (wp == VK_ESCAPE) {
                st->accepted = false;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) { st->accepted = false; DestroyWindow(hwnd); }
            return 0;
        case WM_DESTROY:
            if (st) {
                st->done = true;
                st->hover_tip.destroy();
                if (st->font_ui) DeleteObject(st->font_ui);
                if (st->br_bg) DeleteObject(st->br_bg);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool pick_storage_folder_dialog(HWND owner, UINT dpi, const std::wstring& title,
                                const std::wstring& initial_dir,
                                bool start_on_phone_tab,
                                std::wstring& out_selected_dir,
                                ActiveLang lang) {
    ensure_com_initialized();
    init_portable_devices();
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    const wchar_t* cls = L"FileGatherStoragePickerDlgClass";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &PickStorageWndProc;
        wc.hInstance = hinst;
        wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);
        registered = true;
    }

    PickStorageState st;
    st.dpi = dpi ? dpi : 96;
    st.passed_dpi = st.dpi;
    st.title = title;
    st.lang = lang;
    st.initial_dir = initial_dir;
    if (is_portable_path(initial_dir)) {
        st.phone_path = normalize_portable_path(initial_dir);
        st.phone_tab = true;
    } else if (!initial_dir.empty() && fs::is_directory(initial_dir)) {
        st.local_path = normalize_dir_path(initial_dir);
        st.phone_tab = start_on_phone_tab;
    } else {
        st.phone_tab = start_on_phone_tab;
    }

    int dlg_w_base = 516;
    if (lang == ActiveLang::En) dlg_w_base = 548;
    else if (lang == ActiveLang::ZhTW) dlg_w_base = 552;
    else if (lang == ActiveLang::Ru) dlg_w_base = 624;
    else if (lang == ActiveLang::Es || lang == ActiveLang::Pt || lang == ActiveLang::Fr || lang == ActiveLang::De) dlg_w_base = 624;
    else if (lang == ActiveLang::Ja || lang == ActiveLang::Ko) dlg_w_base = 572;
    st.client_w = dlg_w_base;
    RECT win_rc{0, 0, st.S(dlg_w_base), st.S(375)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&win_rc, style, FALSE, WS_EX_DLGMODALFRAME | WS_EX_TOPMOST);
    int w = win_rc.right - win_rc.left;
    int h = win_rc.bottom - win_rc.top;

    RECT orc{};
    if (owner && GetWindowRect(owner, &orc)) {
        win_rc.left = orc.left + ((orc.right - orc.left) - w) / 2;
        win_rc.top = orc.top + ((orc.bottom - orc.top) - h) / 2;
    } else {
        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        win_rc.left = wa.left + ((wa.right - wa.left) - w) / 2;
        win_rc.top = wa.top + ((wa.bottom - wa.top) - h) / 2;
    }

    if (owner) EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, cls,
                               title.c_str(), style,
                               win_rc.left, win_rc.top, w, h, owner, nullptr, hinst, &st);
    if (dlg) {
        ShowWindow(dlg, SW_SHOWNORMAL);
        UpdateWindow(dlg);
        MSG msg{};
        while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(dlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (st.accepted && !st.selected_dir.empty()) {
        out_selected_dir = st.selected_dir;
        return true;
    }
    return false;
}

} // namespace fg::gui
