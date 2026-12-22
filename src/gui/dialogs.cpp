#include "dialogs.hpp"
#include "icons.hpp"

#include "../core/gather.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <algorithm>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace fg::gui {

namespace {

constexpr UINT_PTR kTooltipTimerId = 9001;

std::vector<std::wstring> split_and_validate_other_exts(const std::wstring& raw, bool& ok) {
    ok = false;
    std::vector<std::wstring> out;
    std::wstring s = trim_ws(raw);
    if (s.empty()) return out;

    // Reject leading/trailing/consecutive commas or spaces inside tokens
    if (s.front() == L',' || s.back() == L',') return out;

    size_t pos = 0;
    while (pos <= s.size()) {
        size_t comma = s.find(L',', pos);
        std::wstring tok = (comma == std::wstring::npos) ? s.substr(pos) : s.substr(pos, comma - pos);
        tok = trim_ws(tok);
        if (tok.empty()) return out; // e.g. ",,"
        if (tok.front() != L'.' && tok.size() > 0) {
            // Allow both ".jpg" and "jpg"? Prompt says 输入".扩展名"，用英文逗号隔开 -> require valid .ext or ext, validate chars strictly
        }
        std::wstring clean = tok;
        if (clean.front() == L'.') clean.erase(clean.begin());
        if (clean.empty() || clean.front() == L'.' || clean.back() == L'.') return out;
        for (wchar_t ch : clean) {
            bool valid = (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
                         (ch >= L'0' && ch <= L'9') || ch == L'.';
            if (!valid) return out;
        }
        clean = to_lower_ascii(clean);
        if (std::find(out.begin(), out.end(), clean) == out.end()) {
            out.push_back(std::move(clean));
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
            out_short_desc += (lang == ActiveLang::En)
                ? (L" (+" + std::to_wstring(custom_selected.size() - limit) + L")")
                : (L" 等" + std::to_wstring(custom_selected.size()) + L"项");
        }
    } else {
        out_short_desc = cats_selected[0];
        if (cats_selected.size() > 1) {
            out_short_desc += (lang == ActiveLang::En)
                ? (L" (+" + std::to_wstring(cats_selected.size() - 1) + L")")
                : (L"等" + std::to_wstring(cats_selected.size()) + L"类");
        }
        out_short_desc += (lang == ActiveLang::En)
            ? (L" + " + std::to_wstring(custom_selected.size()) + L" ext")
            : (L" + " + std::to_wstring(custom_selected.size()) + L"项扩展名");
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
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);

    // Pre-navigate Windows Explorer folder tree dialog to current directory if valid
    if (!initial_dir.empty()) {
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
                result = p;
                CoTaskMemFree(p);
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
    ActiveLang lang = ActiveLang::Zh;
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
    int client_w = 380;
    int ftr_y = 190;
    int ok_w = 72;

    int S(int px) const { return ScaleDpi(px, dpi); }
};

void update_about_link_rect(HWND hwnd, AboutDlgState* st) {
    if (!st || !st->font_ui || !st->font_link) return;
    HDC hdc = GetDC(hwnd);
    if (!hdc) return;
    const auto& S10n = get_strings(st->lang);
    const int tx = st->S(24 + 42 / 2 - 1); // 软件图标视觉中轴线 (44，与 24..66 图标居中精确对齐)
    const int link_y = st->S(150);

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
            st->font_ui = CreateFontW(-st->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->font_link = CreateFontW(-st->S(13), 0, 0, 0, FW_NORMAL, FALSE, TRUE, FALSE,
                                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->font_title = CreateFontW(-st->S(20), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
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
                RECT tr{st->S(82), st->S(16), rc.right - st->S(18), st->S(44)};
                DrawTextW(hdc, S10n.about_title_main, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                SelectObject(hdc, st->font_ui);
                SetTextColor(hdc, Palette::Muted);
                RECT tr_en{st->S(82), st->S(44), rc.right - st->S(18), st->S(68)};
                DrawTextW(hdc, S10n.about_subtitle, -1, &tr_en, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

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
                    const int ly = st->S(78 + i * 24);
                    TextOutW(hdc, tx, ly, lines[i].c_str(), static_cast<int>(lines[i].size()));
                }

                // 第 4 行：GitHub仓库：bg2foa/FileGather（bg2foa/FileGather 为可点击超链接）
                const int link_y = st->S(150);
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
    ActiveLang lang = ActiveLang::Zh;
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

    int S(int px) const { return ScaleDpi(px, dpi); }
};

bool is_allowed_other_ext_char(wchar_t ch) {
    if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9')) {
        return true;
    }
    return ch == L'.' || ch == L',';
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
            st->font_ui = CreateFontW(-st->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->font_bold = CreateFontW(-st->S(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->font_small = CreateFontW(-st->S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->br_bg = CreateSolidBrush(Palette::Bg);
            st->br_surface = CreateSolidBrush(Palette::Surface);

            const bool is_en = (st->lang == ActiveLang::En);
            const auto& S10n = get_strings(st->lang);
            const int L = 22;
            const int W = is_en ? 528 : 508;
            const int lbl_w = is_en ? 94 : 82;
            const int cmb_x = L + lbl_w + 4;
            const int cmb_w = W - lbl_w - 4;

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
            st->h_chk_cleanup  = mk_chk(S10n.chk_cleanup_empty,  st->cfg.cleanup_empty,  L,       154, is_en ? 226 : 210, 24, ID_OPT_CLEANUP);
            st->h_chk_skipsame = mk_chk(S10n.chk_skip_same_size, st->cfg.skip_same_size, L + (is_en ? 234 : 226), 154, is_en ? 240 : 240, 24, ID_OPT_SKIPSAME);

            // 5. 文件类型与扩展名 / File Types and Extensions
            mk_lbl(S10n.opts_sec_type_ext, L, 192, is_en ? 166 : 112, 22, st->font_ui);
            mk_lbl(S10n.opts_filetype_hint, L + (is_en ? 170 : 116), 192, 220, 22, st->font_small);

            const int cat_lbl_w = is_en ? 136 : 102;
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
            const int can_w = is_en ? 92 : 78;
            const int ok_w  = is_en ? 84 : 78;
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
                const bool is_en = (st->lang == ActiveLang::En);
                const bool is_ok = (dis->CtlID == ID_OPT_BTN_OK);
                bs.style = is_ok ? FlatBtnStyle::Primary : FlatBtnStyle::Secondary;
                bs.hovered = (st->hov_btn == dis->hwndItem);
                if (is_ok) {
                    draw_flat_button(*dis, bs, st->font_ui);
                } else {
                    // Cancel button hovered state
                    draw_flat_button(*dis, bs, st->font_ui);
                }
                (void)is_en;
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
            st->font_ui = CreateFontW(-st->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->font_title = CreateFontW(-st->S(14), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->br_bg = CreateSolidBrush(Palette::Bg);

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
                                              st->S(24), st->S(88), st->S(352), st->S(26),
                                              hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(200)),
                                              st->hinst, nullptr);
                if (st->h_edit) {
                    SendMessageW(st->h_edit, WM_SETFONT, reinterpret_cast<WPARAM>(st->font_ui), TRUE);
                    SendMessageW(st->h_edit, EM_SETSEL, 0, -1);
                    SetFocus(st->h_edit);
                }
            }

            if (st->cancel_text.empty()) {
                st->h_btn_right = mk_btn(st->confirm_text.c_str(), 296, btn_y, 80, 28, IDOK);
                SetFocus(st->h_btn_right);
            } else {
                st->h_btn_left  = mk_btn(st->cancel_text.c_str(), 200, btn_y, 84, 28, IDCANCEL);
                st->h_btn_right = mk_btn(st->confirm_text.c_str(), 292, btn_y, 84, 28, IDOK);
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
    RECT rc{0, 0, ScaleDpi(400, st.dpi), ScaleDpi(client_h, st.dpi)};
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

    const bool is_en = (lang == ActiveLang::En);
    RECT win_rc{0, 0, st.S(is_en ? 572 : 552), st.S(542)};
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
                              ActiveLang) {
    FlatPromptState st;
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

} // namespace fg::gui
