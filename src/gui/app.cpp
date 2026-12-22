#include "app.hpp"
#include "dialogs.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "theme.hpp"

#include "../core/gather.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <algorithm>
#include <atomic>
#include <commdlg.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace fg::gui {

namespace {

constexpr int kFixedClientW = 960;
constexpr int kFixedClientH = 640; // Fixed 3:2 aspect ratio (960 / 640 == 3 / 2)

constexpr UINT WM_APP_SCAN_DONE   = WM_APP + 20;
constexpr UINT WM_APP_GATHER_PROG = WM_APP + 21;
constexpr UINT WM_APP_GATHER_DONE = WM_APP + 22;

enum ControlId : int {
    IDC_BTN_LANG         = 1001,
    IDC_BTN_ABOUT        = 1002,
    IDC_BTN_OPTIONS      = 1003,
    IDC_BTN_START        = 1004,

    // Upper toolbar icon buttons
    IDC_ICO_SCAN         = 1101,
    IDC_ICO_FILTER       = 1102,
    IDC_ICO_PICK_EXT     = 1103,
    IDC_ICO_SWAP         = 1104,
    IDC_ICO_SAME         = 1105,
    IDC_ICO_NEW_TARGET   = 1106,
    IDC_ICO_OPEN_TARGET  = 1107,
    IDC_ICO_EXPORT_LOG   = 1108,
    IDC_ICO_RESET        = 1109,

    // Left pane (Source) — 路径输入框右侧 6 个等大正方形按钮：浏览、新建、打开、返回到、前进到、返回上一级
    IDC_L_PATH           = 1402,
    IDC_L_BROWSE         = 1403,
    IDC_L_NEWDIR         = 1404,
    IDC_L_OPEN           = 1405,
    IDC_L_BACK           = 1406,
    IDC_L_FWD            = 1407,
    IDC_L_UP             = 1408,
    IDC_L_LIST           = 1409,

    // Right pane (Target) — 路径输入框右侧 6 个等大正方形按钮：浏览、新建、打开、返回到、前进到、返回上一级
    IDC_R_PATH           = 1502,
    IDC_R_BROWSE         = 1503,
    IDC_R_NEWDIR         = 1504,
    IDC_R_OPEN           = 1505,
    IDC_R_BACK           = 1506,
    IDC_R_FWD            = 1507,
    IDC_R_UP             = 1508,
    IDC_R_LIST           = 1509,

    // Middle vertical rail icon buttons
    IDC_RAIL_L2R         = 1601,
    IDC_RAIL_R2L         = 1602,
    IDC_RAIL_SWAP        = 1603,
    IDC_RAIL_REFRESH     = 1606,
};

struct PaneItem {
    bool is_parent_dir = false;
    bool is_dir = false;
    bool is_matched_highlight = false;
    std::wstring name;
    std::wstring full_path;
    std::wstring size_str;
    std::wstring modified_str;
    std::wstring type_str;
    std::wstring ext_clean;
    uint64_t file_size = 0;
    int64_t modified_time = 0;
};

struct ScanDoneMsg {
    bool ok = false;
    bool cancelled = false;
    std::wstring error_msg;
    ScanSummary summary;
    bool populate_left_preview = false;
};

struct GatherProgMsg {
    std::wstring text;
    int percent = 0;
};

struct GatherDoneMsg {
    Status status;
    GatherResult result;
    GatherOptions opt;
};

void strip_theme(HWND hwnd) {
    SetWindowTheme(hwnd, L"", L"");
}

void get_window_frame_dpi(DWORD style, DWORD ex_style, UINT dpi, int& frame_w, int& frame_h) {
    RECT r{0, 0, 100, 100};
    using FnAdjust = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    static auto pAdj = reinterpret_cast<FnAdjust>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi")));
    if (pAdj) {
        pAdj(&r, style, FALSE, ex_style, dpi ? dpi : 96u);
    } else {
        AdjustWindowRectEx(&r, style, FALSE, ex_style);
    }
    frame_w = (r.right - r.left) - 100;
    frame_h = (r.bottom - r.top) - 100;
}

std::wstring get_known_folder_path(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        out = p;
        CoTaskMemFree(p);
    }
    return out;
}

std::wstring get_exe_directory() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf)) return fs::current_path().wstring();
    return fs::path(std::wstring(buf, len)).parent_path().wstring();
}

} // namespace

class MainWindow {
public:
    MainWindow(HINSTANCE hinst, const LaunchArgs& args)
        : hinst_(hinst), launch_args_(args) {}

    int run(int n_cmd_show) {
        ensure_com_initialized();
        init_graphics_runtime();
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
        InitCommonControlsEx(&icc);

        lang_mode_ = load_lang_mode();
        active_lang_ = resolve_lang(lang_mode_);
        reset_default_options_config(opts_cfg_);
        update_options_summary_cache();
        status_text_ = L10n().status_ready;

        dpi_ = 96;
        if (HDC hdc = GetDC(nullptr)) {
            dpi_ = static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX));
            ReleaseDC(nullptr, hdc);
        }
        if (!dpi_) dpi_ = 96;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &MainWindow::WndProcThunk;
        wc.hInstance = hinst_;
        wc.hIcon = LoadIconW(hinst_, MAKEINTRESOURCEW(101));
        wc.hIconSm = wc.hIcon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"FileGatherMainWindowClass";
        RegisterClassExW(&wc);

        // Fixed-size 3:2 window (no resize border, no Maximize button, Minimize enabled)
        const DWORD win_style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        const DWORD ex_style = 0;

        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int frame_w = 0, frame_h = 0;
        get_window_frame_dpi(win_style, ex_style, dpi_, frame_w, frame_h);

        int client_w = ScaleDpi(kFixedClientW, dpi_);
        int client_h = ScaleDpi(kFixedClientH, dpi_);
        const int max_avail_w = (wa.right - wa.left) - ScaleDpi(24, dpi_) - frame_w;
        const int max_avail_h = (wa.bottom - wa.top) - ScaleDpi(36, dpi_) - frame_h;
        if (client_w > max_avail_w && max_avail_w > 0) {
            client_w = max_avail_w;
            client_h = MulDiv(client_w, 2, 3);
        }
        if (client_h > max_avail_h && max_avail_h > 0) {
            client_h = max_avail_h;
            client_w = MulDiv(client_h, 3, 2);
        }

        int win_w = client_w + frame_w;
        int win_h = client_h + frame_h;
        const int x = wa.left + ((wa.right - wa.left) - win_w) / 2;
        const int y = wa.top + ((wa.bottom - wa.top) - win_h) / 2;

        hwnd_ = CreateWindowExW(
            ex_style, wc.lpszClassName, L10n().app_title_main, win_style,
            x, y, win_w, win_h, nullptr, nullptr, hinst_, this);

        if (!hwnd_) {
            shutdown_graphics_runtime();
            return 1;
        }

        ShowWindow(hwnd_, n_cmd_show);
        UpdateWindow(hwnd_);
        apply_launch_args();

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(hwnd_, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        shutdown_graphics_runtime();
        return static_cast<int>(msg.wParam);
    }

private:
    HINSTANCE hinst_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    LaunchArgs launch_args_;
    LangMode lang_mode_ = LangMode::ZhCN;
    ActiveLang active_lang_ = ActiveLang::Zh;

    HFONT font_ui_ = nullptr;
    HFONT font_bold_ = nullptr;
    HFONT font_title_ = nullptr;
    HFONT font_small_ = nullptr;
    HBRUSH brush_bg_ = nullptr;
    HICON icon_app_ = nullptr;
    HoverTooltip hover_tooltip_;

    std::vector<FlatButtonState> btn_states_;
    std::vector<std::wstring> btn_tooltips_;

    // Header controls
    HWND h_btn_lang_    = nullptr;
    HWND h_btn_about_   = nullptr;
    HWND h_btn_options_ = nullptr;
    HWND h_btn_start_   = nullptr;

    // Upper toolbar icon buttons (5 buttons: 扫描、匹配过滤、提取扩展名、导出日志、清空)
    HWND h_ico_scan_       = nullptr;
    HWND h_ico_filter_     = nullptr;
    HWND h_ico_pick_ext_   = nullptr;
    HWND h_ico_export_log_ = nullptr;
    HWND h_ico_reset_      = nullptr;

    // Left pane (Source) — 路径输入框右侧 6 个等大正方形按钮
    HWND h_l_path_    = nullptr;
    HWND h_l_browse_  = nullptr;
    HWND h_l_newdir_  = nullptr;
    HWND h_l_open_    = nullptr;
    HWND h_l_back_    = nullptr;
    HWND h_l_fwd_     = nullptr;
    HWND h_l_up_      = nullptr;
    HWND h_l_list_    = nullptr;

    // Right pane (Target) — 路径输入框右侧 6 个等大正方形按钮
    HWND h_r_path_    = nullptr;
    HWND h_r_browse_  = nullptr;
    HWND h_r_newdir_  = nullptr;
    HWND h_r_open_    = nullptr;
    HWND h_r_back_    = nullptr;
    HWND h_r_fwd_     = nullptr;
    HWND h_r_up_      = nullptr;
    HWND h_r_list_    = nullptr;

    // Middle vertical rail icon buttons (4 buttons: →、←、⇄、↻)
    HWND h_rail_l2r_     = nullptr;
    HWND h_rail_r2l_     = nullptr;
    HWND h_rail_swap_    = nullptr;
    HWND h_rail_refresh_ = nullptr;

    // Folder navigation history per pane
    std::vector<std::wstring> left_history_;
    int left_hist_idx_ = -1;
    std::vector<std::wstring> right_history_;
    int right_hist_idx_ = -1;

    // ListView column sort state per pane (Windows Explorer style)
    struct PaneSortState {
        int col = 0;      // 0:名称 1:大小 2:修改时间 3:类型
        bool asc = true;
        bool active = false; // false = initial default (folders first), true = user clicked a column header
        bool pressed = false;
    };
    PaneSortState left_sort_{};
    PaneSortState right_sort_{};

    // Gather options state
    GatherOptionsConfig opts_cfg_;
    bool opts_match_all_ = false;
    std::vector<std::wstring> opts_exts_;
    std::wstring opts_summary_text_;

    // Runtime state
    std::wstring source_dir_;
    std::wstring target_dir_;
    std::vector<PaneItem> left_items_;
    std::vector<PaneItem> right_items_;

    bool left_show_matched_only_ = false;
    int active_pane_ = 0; // 0 = left (source), 1 = right (target)
    int left_matched_in_view_ = 0;
    int right_last_gathered_ = 0;
    std::wstring left_footer_extra_;
    std::wstring right_footer_extra_;

    bool scanning_ = false;
    bool gathering_ = false;
    std::atomic<bool> cancel_flag_{false};
    std::thread worker_thread_;
    int progress_pct_ = 0;

    std::wstring status_text_;
    bool status_is_error_ = false;
    bool status_is_warning_ = false;

    GatherResult last_gather_result_;
    GatherOptions last_gather_opt_;
    bool has_last_gather_ = false;

    int S(int px) const { return ScaleDpi(px, dpi_); }
    const LangStrings& L10n() const { return get_strings(active_lang_); }

    static LRESULT CALLBACK WndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        MainWindow* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<MainWindow*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd_ = hwnd;
        } else {
            self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        return self ? self->wnd_proc(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }

    // --------------------------------------------------------
    // Control Creation & Custom Hover Tooltip Subclass
    // --------------------------------------------------------
    HWND make_ctrl(DWORD ex, const wchar_t* cls, const wchar_t* text, DWORD style,
                   int x_px, int y_px, int w_px, int h_px, int id, bool remove_theme = true) {
        HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style,
                                 x_px, y_px, w_px, h_px, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 hinst_, nullptr);
        if (c) {
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font_ui_), TRUE);
            if (remove_theme) strip_theme(c);
        }
        return c;
    }

    HWND make_flat_btn(const wchar_t* text, int x_px, int y_px, int w_px, int h_px,
                       int id, FlatBtnStyle st, const wchar_t* tip = nullptr) {
        while (btn_states_.size() <= static_cast<size_t>(id)) btn_states_.push_back({});
        while (btn_tooltips_.size() <= static_cast<size_t>(id)) btn_tooltips_.emplace_back();
        btn_states_[id].style = st;
        btn_states_[id].icon = IconKind::None;
        btn_tooltips_[id] = tip ? tip : L"";
        HWND btn = make_ctrl(0, L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, x_px, y_px, w_px, h_px, id, false);
        if (btn) {
            SetWindowSubclass(btn, &MainWindow::HoverBtnSubclassProc,
                              static_cast<UINT_PTR>(id), reinterpret_cast<DWORD_PTR>(this));
        }
        return btn;
    }

    HWND make_icon_btn(IconKind icon, const wchar_t* tooltip_text,
                       int x_px, int y_px, int w_px, int h_px, int id, bool highlight_accent = false) {
        while (btn_states_.size() <= static_cast<size_t>(id)) btn_states_.push_back({});
        while (btn_tooltips_.size() <= static_cast<size_t>(id)) btn_tooltips_.emplace_back();
        btn_states_[id].style = FlatBtnStyle::Ghost;
        btn_states_[id].icon = icon;
        btn_states_[id].active = highlight_accent;
        btn_tooltips_[id] = tooltip_text ? tooltip_text : L"";
        HWND btn = make_ctrl(0, L"BUTTON", tooltip_text ? tooltip_text : L"", BS_OWNERDRAW | WS_TABSTOP,
                             x_px, y_px, w_px, h_px, id, false);
        if (btn) {
            SetWindowSubclass(btn, &MainWindow::HoverBtnSubclassProc,
                              static_cast<UINT_PTR>(id), reinterpret_cast<DWORD_PTR>(this));
        }
        return btn;
    }

    static LRESULT CALLBACK HoverBtnSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                 UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
        auto* self = reinterpret_cast<MainWindow*>(dwRefData);
        const int id = static_cast<int>(uIdSubclass);
        if (!self || id < 0 || static_cast<size_t>(id) >= self->btn_states_.size()) {
            return DefSubclassProc(hwnd, msg, wp, lp);
        }
        auto& st = self->btn_states_[id];

        switch (msg) {
            case WM_MOUSEMOVE: {
                if (IsWindowEnabled(hwnd)) {
                    if (!st.hovered) {
                        st.hovered = true;
                        InvalidateRect(hwnd, nullptr, FALSE);
                        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                        TrackMouseEvent(&tme);
                    }
                    if (st.icon != IconKind::None &&
                        static_cast<size_t>(id) < self->btn_tooltips_.size() && !self->btn_tooltips_[id].empty()) {
                        self->hover_tooltip_.schedule_show(hwnd, self->btn_tooltips_[id]);
                    }
                }
                break;
            }
            case WM_MOUSELEAVE:
                if (st.hovered || st.pressed) {
                    st.hovered = false;
                    st.pressed = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                self->hover_tooltip_.cancel_and_hide();
                break;
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK:
                self->hover_tooltip_.cancel_and_hide();
                if (!st.pressed) {
                    st.pressed = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                break;
            case WM_LBUTTONUP:
            case WM_CAPTURECHANGED:
                if (st.pressed) {
                    st.pressed = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                break;
            case WM_ENABLE:
                if (!wp) {
                    st.hovered = false;
                    st.pressed = false;
                    self->hover_tooltip_.cancel_and_hide();
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                break;
            case WM_NCDESTROY:
                RemoveWindowSubclass(hwnd, &MainWindow::HoverBtnSubclassProc, uIdSubclass);
                break;
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    void align_edit_vcenter(HWND edit) {
        if (!edit) return;
        RECT rc{};
        SendMessageW(edit, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&rc));
        RECT wrc{};
        GetClientRect(edit, &wrc);
        int font_h = S(18);
        if (HDC hdc = GetDC(edit)) {
            HGDIOBJ old = SelectObject(hdc, font_ui_);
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

    // 纯白底自绘双栏列标题（彻底去除灰底、统一使用常规字体 font_ui_、左对齐并绘制 Windows 风格蓝色排序箭头）
    static LRESULT CALLBACK HeaderSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                               UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
        auto* self = reinterpret_cast<MainWindow*>(dwRefData);
        const int pane_id = static_cast<int>(uIdSubclass); // 0=left, 1=right
        if (!self) return DefSubclassProc(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_ERASEBKGND:
                return 1;
            case WM_LBUTTONDOWN: {
                auto& ss = (pane_id == 0) ? self->left_sort_ : self->right_sort_;
                ss.pressed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                break;
            }
            case WM_LBUTTONUP: {
                auto& ss = (pane_id == 0) ? self->left_sort_ : self->right_sort_;
                if (ss.pressed) {
                    ss.pressed = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                break;
            }
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd, &ps);
                RECT hrc{};
                GetClientRect(hwnd, &hrc);
                FillRectColor(hdc, hrc, Palette::Bg);

                const auto& ss = (pane_id == 0) ? self->left_sort_ : self->right_sort_;
                POINT cur{};
                GetCursorPos(&cur);
                ScreenToClient(hwnd, &cur);

                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, Palette::Dark);
                HFONT fnt = self->font_ui_ ? self->font_ui_ : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
                HGDIOBJ old = SelectObject(hdc, fnt);

                int cnt = static_cast<int>(SendMessageW(hwnd, HDM_GETITEMCOUNT, 0, 0));
                for (int i = 0; i < cnt; ++i) {
                    RECT irc{};
                    SendMessageW(hwnd, HDM_GETITEMRECT, i, reinterpret_cast<LPARAM>(&irc));
                    if (IsRectEmpty(&irc)) continue;

                    bool hot = PtInRect(&irc, cur) != FALSE;
                    if (hot) {
                        FillRectColor(hdc, irc, ss.pressed ? Palette::SurfacePress : Palette::SurfaceHover);
                    } else {
                        FillRectColor(hdc, irc, Palette::Bg);
                    }

                    wchar_t text[128]{};
                    HDITEMW hdi{};
                    hdi.mask = HDI_TEXT;
                    hdi.pszText = text;
                    hdi.cchTextMax = 128;
                    SendMessageW(hwnd, HDM_GETITEMW, i, reinterpret_cast<LPARAM>(&hdi));

                    bool draw_arrow = ss.active && (ss.col == i);
                    int arrow_reserve = draw_arrow ? ScaleDpi(18, self->dpi_) : 0;
                    RECT tr{irc.left + ScaleDpi(8, self->dpi_), irc.top, irc.right - ScaleDpi(4, self->dpi_) - arrow_reserve, irc.bottom};
                    DrawTextW(hdc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                    // 蓝色 ▲ / ▼ 排序方向指示标
                    if (draw_arrow) {
                        int cx = irc.right - ScaleDpi(12, self->dpi_);
                        int cy = (irc.top + irc.bottom) / 2;
                        int aw = ScaleDpi(4, self->dpi_);
                        int ah = ScaleDpi(3, self->dpi_);
                        HPEN pen = CreatePen(PS_SOLID, 1, Palette::Blue);
                        HBRUSH br  = CreateSolidBrush(Palette::Blue);
                        HGDIOBJ op = SelectObject(hdc, pen);
                        HGDIOBJ ob = SelectObject(hdc, br);
                        POINT tri[3]{};
                        if (ss.asc) {
                            tri[0] = {cx, cy - ah};
                            tri[1] = {cx - aw, cy + ah};
                            tri[2] = {cx + aw, cy + ah};
                        } else {
                            tri[0] = {cx - aw, cy - ah};
                            tri[1] = {cx + aw, cy - ah};
                            tri[2] = {cx, cy + ah};
                        }
                        Polygon(hdc, tri, 3);
                        SelectObject(hdc, op);
                        SelectObject(hdc, ob);
                        DeleteObject(pen);
                        DeleteObject(br);
                    }

                    // 细右分隔线
                    RECT vr{irc.right - 1, irc.top + ScaleDpi(4, self->dpi_), irc.right, irc.bottom - ScaleDpi(2, self->dpi_)};
                    FillRectColor(hdc, vr, Palette::Divider);
                }

                // 底部 1px 分隔线
                RECT br{hrc.left, hrc.bottom - 1, hrc.right, hrc.bottom};
                FillRectColor(hdc, br, Palette::Border);

                if (old) SelectObject(hdc, old);
                EndPaint(hwnd, &ps);
                return 0;
            }
            case WM_NCDESTROY:
                RemoveWindowSubclass(hwnd, &HeaderSubclassProc, uIdSubclass);
                break;
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    HWND make_listview(int x_px, int y_px, int w_px, int h_px, int id, int pane_id) {
        HWND lv = make_ctrl(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP,
                            x_px, y_px, w_px, h_px, id, true);
        if (!lv) return nullptr;
        DWORD ex = LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES;
        SendMessageW(lv, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, static_cast<LPARAM>(ex));
        SendMessageW(lv, LVM_SETBKCOLOR, 0, static_cast<LPARAM>(Palette::Bg));
        SendMessageW(lv, LVM_SETTEXTBKCOLOR, 0, static_cast<LPARAM>(Palette::Bg));
        SendMessageW(lv, LVM_SETTEXTCOLOR, 0, static_cast<LPARAM>(Palette::Text));

        const auto& S10n = L10n();
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        col.fmt = LVCFMT_LEFT;

        col.pszText = const_cast<wchar_t*>(S10n.col_name);
        col.cx = ScaleDpi(180, dpi_);
        SendMessageW(lv, LVM_INSERTCOLUMNW, 0, reinterpret_cast<LPARAM>(&col));

        // “大小”与其他标题一样左对齐
        col.pszText = const_cast<wchar_t*>(S10n.col_size);
        col.cx = ScaleDpi(74, dpi_);
        col.fmt = LVCFMT_LEFT;
        SendMessageW(lv, LVM_INSERTCOLUMNW, 1, reinterpret_cast<LPARAM>(&col));

        col.pszText = const_cast<wchar_t*>(S10n.col_modified);
        col.cx = ScaleDpi(124, dpi_);
        col.fmt = LVCFMT_LEFT;
        SendMessageW(lv, LVM_INSERTCOLUMNW, 2, reinterpret_cast<LPARAM>(&col));

        col.pszText = const_cast<wchar_t*>(S10n.col_type);
        col.cx = ScaleDpi(76, dpi_);
        col.fmt = LVCFMT_LEFT;
        SendMessageW(lv, LVM_INSERTCOLUMNW, 3, reinterpret_cast<LPARAM>(&col));

        // 双栏列表标题栏：统一使用与“归集方式”相同的常规字体 font_ui_、纯白底自绘、支持点击排序
        HWND hdr = reinterpret_cast<HWND>(SendMessageW(lv, LVM_GETHEADER, 0, 0));
        if (hdr) {
            SendMessageW(hdr, WM_SETFONT, reinterpret_cast<WPARAM>(font_ui_), TRUE);
            strip_theme(hdr);
            SetWindowSubclass(hdr, &HeaderSubclassProc,
                              static_cast<UINT_PTR>(pane_id), reinterpret_cast<DWORD_PTR>(this));
        }
        return lv;
    }

    void resize_listview_columns(HWND lv, int total_w_px) {
        if (!lv || total_w_px <= S(120)) return;
        RECT crc{};
        GetClientRect(lv, &crc);
        int client_w = (crc.right > S(100)) ? crc.right : total_w_px;
        int sb = GetSystemMetrics(SM_CXVSCROLL);
        bool has_vsb = (GetWindowLongPtrW(lv, GWL_STYLE) & WS_VSCROLL) != 0;
        int usable = std::max(S(120), client_w - (has_vsb ? sb : 0) - S(2));
        int w_type = std::max(S(74), usable * 16 / 100);
        int w_size = std::max(S(68), usable * 14 / 100);
        int w_mod  = std::max(S(124), usable * 30 / 100);
        int w_name = std::max(S(96), usable - w_type - w_mod - w_size);
        int sum = w_name + w_size + w_mod + w_type;
        if (sum > usable) {
            w_name = std::max(S(80), w_name - (sum - usable));
        }
        SendMessageW(lv, LVM_SETCOLUMNWIDTH, 0, MAKELPARAM(w_name, 0));
        SendMessageW(lv, LVM_SETCOLUMNWIDTH, 1, MAKELPARAM(w_size, 0));
        SendMessageW(lv, LVM_SETCOLUMNWIDTH, 2, MAKELPARAM(w_mod, 0));
        SendMessageW(lv, LVM_SETCOLUMNWIDTH, 3, MAKELPARAM(w_type, 0));
    }

    // --------------------------------------------------------
    // Build UI Controls
    // --------------------------------------------------------
    void create_fonts() {
        if (font_ui_) DeleteObject(font_ui_);
        if (font_bold_) DeleteObject(font_bold_);
        if (font_title_) DeleteObject(font_title_);
        if (font_small_) DeleteObject(font_small_);

        font_ui_    = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        font_bold_  = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        font_title_ = CreateFontW(-S(16), 0, 0, 0, FW_BOLD,     FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        font_small_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        hover_tooltip_.set_font(font_ui_, dpi_);
    }

    void build_controls() {
        create_fonts();
        brush_bg_ = CreateSolidBrush(Palette::Bg);
        icon_app_ = LoadIconW(hinst_, MAKEINTRESOURCEW(101));
        hover_tooltip_.create(hinst_, font_ui_, dpi_);

        const auto& S10n = L10n();

        // 1. Header top-right: [语言] [关于] [文件归集选项(白底蓝框蓝字)] [开始文件归集(实心蓝)] — 选项与开始归集严格等大 (108x32)，文字按钮不显示悬停提示
        h_btn_lang_    = make_flat_btn(S10n.btn_language,     0, 0, S(56),  S(30), IDC_BTN_LANG,    FlatBtnStyle::TextHover,      nullptr);
        h_btn_about_   = make_flat_btn(S10n.btn_about,        0, 0, S(56),  S(30), IDC_BTN_ABOUT,   FlatBtnStyle::TextHover,      nullptr);
        h_btn_options_ = make_flat_btn(S10n.btn_options,      0, 0, S(108), S(32), IDC_BTN_OPTIONS, FlatBtnStyle::OutlinePrimary, nullptr);
        h_btn_start_   = make_flat_btn(S10n.btn_start_gather, 0, 0, S(108), S(32), IDC_BTN_START,   FlatBtnStyle::Primary,        nullptr);
        SendMessageW(h_btn_start_, WM_SETFONT, reinterpret_cast<WPARAM>(font_bold_), TRUE);

        // 2. Upper toolbar icon-only buttons (保留5个：扫描、匹配过滤、提取扩展名、导出日志、清空)
        h_ico_scan_       = make_icon_btn(IconKind::Scan,        S10n.tip_scan,        0, 0, S(30), S(30), IDC_ICO_SCAN);
        h_ico_filter_     = make_icon_btn(IconKind::FilterMatch, S10n.tip_filter_match, 0, 0, S(30), S(30), IDC_ICO_FILTER);
        h_ico_pick_ext_   = make_icon_btn(IconKind::PickExt,     S10n.tip_pick_ext,     0, 0, S(30), S(30), IDC_ICO_PICK_EXT);
        h_ico_export_log_ = make_icon_btn(IconKind::ExportLog,   S10n.tip_export_log,   0, 0, S(30), S(30), IDC_ICO_EXPORT_LOG);
        h_ico_reset_      = make_icon_btn(IconKind::ResetClear,  S10n.tip_reset_clear,  0, 0, S(30), S(30), IDC_ICO_RESET);

        // 3. Left Pane (Source) — 输入框 + 右侧 6 个等大正方形按钮（浏览、新建、打开、返回到、前进到、返回上一级）
        h_l_path_    = make_ctrl(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 0, S(260), S(28), IDC_L_PATH);
        h_l_browse_  = make_icon_btn(IconKind::BrowseFolder, S10n.tip_browse_folder,  0, 0, S(28), S(28), IDC_L_BROWSE, true);
        h_l_newdir_  = make_icon_btn(IconKind::NewFolder,    S10n.tip_new_folder,     0, 0, S(28), S(28), IDC_L_NEWDIR);
        h_l_open_    = make_icon_btn(IconKind::OpenFolder,   S10n.tip_open_explorer,  0, 0, S(28), S(28), IDC_L_OPEN);
        h_l_back_    = make_icon_btn(IconKind::NavBack,      S10n.tip_nav_back,       0, 0, S(28), S(28), IDC_L_BACK);
        h_l_fwd_     = make_icon_btn(IconKind::NavForward,   S10n.tip_nav_forward,    0, 0, S(28), S(28), IDC_L_FWD);
        h_l_up_      = make_icon_btn(IconKind::ArrowUp,      S10n.tip_go_up,          0, 0, S(28), S(28), IDC_L_UP);
        h_l_list_    = make_listview(0, 0, S(420), S(340), IDC_L_LIST, 0);

        // 4. Right Pane (Target) — 输入框 + 右侧 6 个等大正方形按钮（浏览、新建、打开、返回到、前进到、返回上一级）
        h_r_path_    = make_ctrl(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 0, S(260), S(28), IDC_R_PATH);
        h_r_browse_  = make_icon_btn(IconKind::BrowseFolder, S10n.tip_browse_folder,  0, 0, S(28), S(28), IDC_R_BROWSE, true);
        h_r_newdir_  = make_icon_btn(IconKind::NewFolder,    S10n.tip_new_folder,     0, 0, S(28), S(28), IDC_R_NEWDIR);
        h_r_open_    = make_icon_btn(IconKind::OpenFolder,   S10n.tip_open_explorer,  0, 0, S(28), S(28), IDC_R_OPEN);
        h_r_back_    = make_icon_btn(IconKind::NavBack,      S10n.tip_nav_back,       0, 0, S(28), S(28), IDC_R_BACK);
        h_r_fwd_     = make_icon_btn(IconKind::NavForward,   S10n.tip_nav_forward,    0, 0, S(28), S(28), IDC_R_FWD);
        h_r_up_      = make_icon_btn(IconKind::ArrowUp,      S10n.tip_go_up,          0, 0, S(28), S(28), IDC_R_UP);
        h_r_list_    = make_listview(0, 0, S(420), S(340), IDC_R_LIST, 1);

        // 5. Middle Vertical Icon Rail (删除从上至下第4、第5个，保留4个：→、←、⇄、↻)
        h_rail_l2r_     = make_icon_btn(IconKind::ArrowRight, S10n.tip_send_left_to_right, 0, 0, S(34), S(32), IDC_RAIL_L2R);
        h_rail_r2l_     = make_icon_btn(IconKind::ArrowLeft,  S10n.tip_send_right_to_left, 0, 0, S(34), S(32), IDC_RAIL_R2L);
        h_rail_swap_    = make_icon_btn(IconKind::Swap,       S10n.tip_swap,              0, 0, S(34), S(32), IDC_RAIL_SWAP);
        h_rail_refresh_ = make_icon_btn(IconKind::Refresh,    S10n.tip_refresh_both,      0, 0, S(34), S(32), IDC_RAIL_REFRESH);

        DragAcceptFiles(hwnd_, TRUE);

        // Default initial source path if none passed via CLI: Pictures -> Desktop -> Documents -> CWD
        std::wstring init_src;
        const KNOWNFOLDERID prefs[3] = {FOLDERID_Pictures, FOLDERID_Desktop, FOLDERID_Documents};
        for (const auto& fid : prefs) {
            std::wstring p = get_known_folder_path(fid);
            if (!p.empty() && fs::is_directory(p)) {
                init_src = p;
                break;
            }
        }
        if (init_src.empty()) {
            std::error_code ec;
            init_src = fs::current_path(ec).wstring();
        }
        if (!init_src.empty()) {
            navigate_source(init_src);
        }
        if (h_r_list_) {
            refresh_right_pane();
        }
        update_nav_buttons_state();

        RECT crc{};
        GetClientRect(hwnd_, &crc);
        layout_controls(crc.right, crc.bottom);
    }

    void set_icon_tooltip(HWND btn, int id, const wchar_t* tip) {
        if (id < 0) return;
        while (btn_states_.size() <= static_cast<size_t>(id)) btn_states_.push_back({});
        while (btn_tooltips_.size() <= static_cast<size_t>(id)) btn_tooltips_.emplace_back();
        btn_tooltips_[id] = tip ? tip : L"";
        if (btn) SetWindowTextW(btn, btn_tooltips_[id].c_str());
    }

    void apply_language() {
        active_lang_ = resolve_lang(lang_mode_);
        const auto& S10n = L10n();

        SetWindowTextW(hwnd_, S10n.app_title_main);
        set_window_text_str(h_btn_lang_, S10n.btn_language);
        set_window_text_str(h_btn_about_, S10n.btn_about);
        set_window_text_str(h_btn_options_, S10n.btn_options);
        set_window_text_str(h_btn_start_, gathering_ ? S10n.btn_stop_gather : S10n.btn_start_gather);

        // Update icon button hover tooltips & accessible names
        set_icon_tooltip(h_ico_scan_,      IDC_ICO_SCAN,        S10n.tip_scan);
        set_icon_tooltip(h_ico_filter_,    IDC_ICO_FILTER,      S10n.tip_filter_match);
        set_icon_tooltip(h_ico_pick_ext_,  IDC_ICO_PICK_EXT,    S10n.tip_pick_ext);
        set_icon_tooltip(h_ico_export_log_,IDC_ICO_EXPORT_LOG,  S10n.tip_export_log);
        set_icon_tooltip(h_ico_reset_,     IDC_ICO_RESET,       S10n.tip_reset_clear);

        set_icon_tooltip(h_l_browse_,      IDC_L_BROWSE,        S10n.tip_browse_folder);
        set_icon_tooltip(h_l_newdir_,      IDC_L_NEWDIR,        S10n.tip_new_folder);
        set_icon_tooltip(h_l_open_,        IDC_L_OPEN,          S10n.tip_open_explorer);
        set_icon_tooltip(h_l_back_,        IDC_L_BACK,          S10n.tip_nav_back);
        set_icon_tooltip(h_l_fwd_,         IDC_L_FWD,           S10n.tip_nav_forward);
        set_icon_tooltip(h_l_up_,          IDC_L_UP,            S10n.tip_go_up);

        set_icon_tooltip(h_r_browse_,      IDC_R_BROWSE,        S10n.tip_browse_folder);
        set_icon_tooltip(h_r_newdir_,      IDC_R_NEWDIR,        S10n.tip_new_folder);
        set_icon_tooltip(h_r_open_,        IDC_R_OPEN,          S10n.tip_open_explorer);
        set_icon_tooltip(h_r_back_,        IDC_R_BACK,          S10n.tip_nav_back);
        set_icon_tooltip(h_r_fwd_,         IDC_R_FWD,           S10n.tip_nav_forward);
        set_icon_tooltip(h_r_up_,          IDC_R_UP,            S10n.tip_go_up);

        set_icon_tooltip(h_rail_l2r_,      IDC_RAIL_L2R,        S10n.tip_send_left_to_right);
        set_icon_tooltip(h_rail_r2l_,      IDC_RAIL_R2L,        S10n.tip_send_right_to_left);
        set_icon_tooltip(h_rail_swap_,     IDC_RAIL_SWAP,       S10n.tip_swap);
        set_icon_tooltip(h_rail_refresh_,  IDC_RAIL_REFRESH,    S10n.tip_refresh_both);

        // Update ListView column headers
        auto update_lv_cols = [&](HWND lv) {
            if (!lv) return;
            const wchar_t* names[4] = { S10n.col_name, S10n.col_size, S10n.col_modified, S10n.col_type };
            for (int c = 0; c < 4; ++c) {
                LVCOLUMNW col{};
                col.mask = LVCF_TEXT;
                col.pszText = const_cast<wchar_t*>(names[c]);
                SendMessageW(lv, LVM_SETCOLUMNW, c, reinterpret_cast<LPARAM>(&col));
            }
            HWND hdr = reinterpret_cast<HWND>(SendMessageW(lv, LVM_GETHEADER, 0, 0));
            if (hdr) InvalidateRect(hdr, nullptr, TRUE);
        };
        update_lv_cols(h_l_list_);
        update_lv_cols(h_r_list_);

        update_options_summary_cache();
        refresh_left_pane();
        refresh_right_pane();

        if (!gathering_ && !scanning_) {
            if (status_is_error_ || status_is_warning_) {
                set_status(S10n.status_ready, false, false);
            } else {
                status_text_ = S10n.status_ready;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }

        RECT crc{};
        GetClientRect(hwnd_, &crc);
        layout_controls(crc.right, crc.bottom);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }

    // --------------------------------------------------------
    // Fixed 3:2 Window Layout Engine (960 x 640 logical)
    // --------------------------------------------------------
    void layout_controls(int cw, int ch) {
        if (cw <= 0 || ch <= 0) return;
        const bool is_en = (active_lang_ == ActiveLang::En);
        const int pad = S(14);
        const int top_h = S(48);
        const int bar1_y = top_h;
        const int bar1_h = S(42);
        const int pane_hdr_y = bar1_y + bar1_h + S(6);
        const int pane_hdr_h = S(22);
        const int path_y = pane_hdr_y + pane_hdr_h + S(3);
        const int path_h = S(26);
        const int list_y = path_y + path_h + S(6);
        const int bottom_h = S(54);
        const int pane_ftr_h = S(24);
        const int list_h = std::max(S(100), ch - bottom_h - pane_ftr_h - list_y);

        // 1. Top Bar right: [语言/Language] [关于/About] [文件归集选项/Options] [开始文件归集/Start Gather] — 选项与开始归集严格等大
        const int opt_w   = S(is_en ? 132 : 108);
        const int opt_h   = S(32);
        const int start_w = opt_w;
        const int start_h = opt_h;
        const int start_x = cw - pad - start_w;
        MoveWindow(h_btn_start_, start_x, (top_h - start_h) / 2, start_w, start_h, TRUE);

        const int opt_x = start_x - S(8) - opt_w;
        MoveWindow(h_btn_options_, opt_x, (top_h - opt_h) / 2, opt_w, opt_h, TRUE);

        const int about_w = S(is_en ? 64 : 56);
        const int about_h = S(30);
        const int about_x = opt_x - S(8) - about_w;
        MoveWindow(h_btn_about_, about_x, (top_h - about_h) / 2, about_w, about_h, TRUE);

        const int lang_w = S(is_en ? 74 : 56);
        const int lang_x = about_x - S(4) - lang_w;
        MoveWindow(h_btn_lang_, lang_x, (top_h - about_h) / 2, lang_w, about_h, TRUE);

        // 2. Upper Toolbar Strip (bar1_y .. bar1_y + bar1_h)
        const int ico_y = bar1_y + (bar1_h - S(30)) / 2;
        const int ico_w = S(30);
        const int ico_h = S(30);
        const int ico_gap = S(4);
        HWND tool_icons[] = {
            h_ico_scan_, h_ico_filter_, h_ico_pick_ext_, h_ico_export_log_, h_ico_reset_
        };
        int ix = pad;
        for (HWND b : tool_icons) {
            MoveWindow(b, ix, ico_y, ico_w, ico_h, TRUE);
            ix += ico_w + ico_gap;
        }

        // 3. Dual Panes + Middle Vertical Icon Rail
        const int rail_w = S(42);
        const int rail_gap = S(8);
        const int total_inner = cw - 2 * pad;
        const int pane_w = std::max(S(280), (total_inner - rail_w - 2 * rail_gap) / 2);
        const int left_x = pad;
        const int rail_x = left_x + pane_w + rail_gap;
        const int right_x_pane = rail_x + rail_w + rail_gap;

        // 路径输入框右侧 6 个等大正方形按钮（顺序：浏览、新建、打开、返回到、前进到、返回上一级）
        auto layout_pane = [&](HWND ed, HWND br, HWND nw, HWND op, HWND bk, HWND fw, HWND up, HWND lv, int px) {
            const int sq = S(28); // 严格等大正方形
            const int igap = S(2);
            const int total_btns = 6 * sq + 5 * igap;
            int bx = px + pane_w - total_btns;
            int ew = std::max(S(100), bx - S(6) - px);
            MoveWindow(ed, px, path_y, ew, sq, TRUE);
            align_edit_vcenter(ed);

            MoveWindow(br, bx, path_y, sq, sq, TRUE); bx += sq + igap;
            MoveWindow(nw, bx, path_y, sq, sq, TRUE); bx += sq + igap;
            MoveWindow(op, bx, path_y, sq, sq, TRUE); bx += sq + igap;
            MoveWindow(bk, bx, path_y, sq, sq, TRUE); bx += sq + igap;
            MoveWindow(fw, bx, path_y, sq, sq, TRUE); bx += sq + igap;
            MoveWindow(up, bx, path_y, sq, sq, TRUE);

            MoveWindow(lv, px, list_y, pane_w, list_h, TRUE);
            resize_listview_columns(lv, pane_w);
        };

        layout_pane(h_l_path_, h_l_browse_, h_l_newdir_, h_l_open_, h_l_back_, h_l_fwd_, h_l_up_, h_l_list_, left_x);
        layout_pane(h_r_path_, h_r_browse_, h_r_newdir_, h_r_open_, h_r_back_, h_r_fwd_, h_r_up_, h_r_list_, right_x_pane);

        // Middle Vertical Icon Rail (4 icon buttons centered vertically in list area: →、←、⇄、↻)
        HWND rail_btns[] = {
            h_rail_l2r_, h_rail_r2l_, h_rail_swap_, h_rail_refresh_
        };
        const int rb_w = S(34);
        const int rb_h = S(32);
        const int rb_gap = S(10);
        const int total_rail_h = 4 * rb_h + 3 * rb_gap;
        int ry = list_y + std::max(S(8), (list_h - total_rail_h) / 2);
        const int rbx = rail_x + (rail_w - rb_w) / 2;
        for (HWND rb : rail_btns) {
            MoveWindow(rb, rbx, ry, rb_w, rb_h, TRUE);
            ry += rb_h + rb_gap;
        }
    }

    // --------------------------------------------------------
    // Options Summary & Directory Browsing
    // --------------------------------------------------------
    void update_options_summary_cache() {
        const auto& S10n = L10n();
        resolve_config_extensions(opts_cfg_, active_lang_, opts_match_all_, opts_exts_, opts_summary_text_);
        const wchar_t* act_short = S10n.act_short[std::clamp(opts_cfg_.action_idx, 0, 1)];
        const wchar_t* scope_short = S10n.scope_short[std::clamp(opts_cfg_.scope_idx, 0, 1)];
        opts_summary_full_ = std::wstring(S10n.lbl_action) + L": " + act_short
                           + L"  ·  " + S10n.lbl_scope + L": " + scope_short
                           + L"  ·  " + opts_summary_text_;
    }

    std::wstring opts_summary_full_;

    std::wstring current_parsed_exts_display() const {
        return opts_summary_text_;
    }

    SubfolderMode current_subfolder_mode() const {
        return opts_cfg_.scope_idx == 1 ? SubfolderMode::CurrentOnly : SubfolderMode::Recursive;
    }

    bool is_path_root(const std::wstring& p) const {
        if (p.size() == 3 && p[1] == L':' && p[2] == L'\\') return true;
        if (p.size() == 2 && p[1] == L':') return true;
        return false;
    }

    std::wstring parent_dir_of(const std::wstring& p) const {
        std::wstring norm = fg::normalize_dir_path(p);
        if (norm.empty() || is_path_root(norm)) return {};
        fs::path par = fs::path(norm).parent_path();
        std::wstring ps = par.wstring();
        if (!ps.empty() && ps.size() == 2 && ps[1] == L':') ps.push_back(L'\\');
        return ps;
    }

    void set_status(const std::wstring& text, bool is_err = false, bool is_warn = false) {
        status_text_ = text;
        status_is_error_ = is_err;
        status_is_warning_ = is_warn;
        if (is_err) MessageBeep(MB_ICONERROR);
        else if (is_warn) MessageBeep(MB_ICONWARNING);
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        RECT st_rc{0, rc.bottom - S(54), rc.right, rc.bottom};
        InvalidateRect(hwnd_, &st_rc, FALSE);
    }

    bool item_matches_current_options(const std::wstring& filename) const {
        if (opts_match_all_) return true;
        if (opts_exts_.empty()) return false;
        return fg::matches_extension(filename, opts_exts_, false);
    }

    static int compare_win_str(const std::wstring& a, const std::wstring& b) {
        int r = CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()),
                                     b.c_str(), static_cast<int>(b.size()), TRUE);
        if (r == CSTR_LESS_THAN) return -1;
        if (r == CSTR_GREATER_THAN) return 1;
        return 0;
    }

    void sort_pane_items(std::vector<PaneItem>& items, const PaneSortState& ss) {
        if (items.size() <= 1) return;
        std::stable_sort(items.begin(), items.end(), [&](const PaneItem& a, const PaneItem& b) {
            // [..] 返回上一级 始终置顶
            if (a.is_parent_dir != b.is_parent_dir) return a.is_parent_dir;
            if (a.is_parent_dir && b.is_parent_dir) return false;

            // 未点击列标题时默认按“文件夹优先 + 名称升序”排列（与 Windows 资源管理器默认视图一致）
            if (!ss.active) {
                if (a.is_dir != b.is_dir) return a.is_dir;
                return compare_win_str(a.name, b.name) < 0;
            }

            int cmp = 0;
            switch (ss.col) {
                case 0: { // 名称：文件夹类别置顶，同类内按名称排序
                    if (a.is_dir != b.is_dir) return a.is_dir;
                    cmp = compare_win_str(a.name, b.name);
                    break;
                }
                case 1: { // 大小：文件夹类别置顶，文件按实际字节大小排序
                    if (a.is_dir != b.is_dir) return a.is_dir;
                    if (!a.is_dir && a.file_size != b.file_size) {
                        cmp = (a.file_size < b.file_size) ? -1 : 1;
                    } else {
                        cmp = compare_win_str(a.name, b.name);
                    }
                    break;
                }
                case 2: { // 修改时间
                    if (a.modified_time != b.modified_time) {
                        cmp = (a.modified_time < b.modified_time) ? -1 : 1;
                    }
                    if (cmp == 0) cmp = compare_win_str(a.name, b.name);
                    break;
                }
                case 3: { // 类型
                    cmp = compare_win_str(a.type_str, b.type_str);
                    if (cmp == 0) cmp = compare_win_str(a.name, b.name);
                    break;
                }
                default:
                    cmp = compare_win_str(a.name, b.name);
                    break;
            }
            return ss.asc ? (cmp < 0) : (cmp > 0);
        });
    }

    void on_column_clicked(bool is_left, int col) {
        if (col < 0 || col > 3) return;
        auto& ss = is_left ? left_sort_ : right_sort_;
        if (ss.active && ss.col == col) {
            ss.asc = !ss.asc;
        } else {
            ss.col = col;
            // Windows 资源管理器习惯：首次点击“大小/修改时间”降序（大/新在前），“名称/类型”升序
            ss.asc = (col == 0 || col == 3);
            ss.active = true;
        }
        auto& items = is_left ? left_items_ : right_items_;
        HWND lv = is_left ? h_l_list_ : h_r_list_;
        sort_pane_items(items, ss);
        populate_listview(lv, items);
        HWND hdr = reinterpret_cast<HWND>(SendMessageW(lv, LVM_GETHEADER, 0, 0));
        if (hdr) InvalidateRect(hdr, nullptr, TRUE);
    }

    void populate_listview(HWND lv, std::vector<PaneItem>& items) {
        PaneSortState ss = (lv == h_l_list_) ? left_sort_ : right_sort_;
        sort_pane_items(items, ss);

        SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
        SendMessageW(lv, LVM_DELETEALLITEMS, 0, 0);

        for (size_t i = 0; i < items.size(); ++i) {
            const auto& it = items[i];
            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT | LVIF_PARAM;
            lvi.iItem = static_cast<int>(i);
            lvi.iSubItem = 0;
            lvi.pszText = const_cast<wchar_t*>(it.name.c_str());
            lvi.lParam = static_cast<LPARAM>(i);
            int idx = static_cast<int>(SendMessageW(lv, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi)));
            if (idx >= 0) {
                ListView_SetItemText(lv, idx, 1, const_cast<wchar_t*>(it.size_str.c_str()));
                ListView_SetItemText(lv, idx, 2, const_cast<wchar_t*>(it.modified_str.c_str()));
                ListView_SetItemText(lv, idx, 3, const_cast<wchar_t*>(it.type_str.c_str()));
            }
        }
        SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
        if (lv == h_l_list_ || lv == h_r_list_) {
            RECT lrc{};
            GetClientRect(lv, &lrc);
            resize_listview_columns(lv, lrc.right);
            HWND hdr = reinterpret_cast<HWND>(SendMessageW(lv, LVM_GETHEADER, 0, 0));
            if (hdr) InvalidateRect(hdr, nullptr, TRUE);
        }
        InvalidateRect(lv, nullptr, TRUE);
    }

    void refresh_left_pane() {
        left_items_.clear();
        left_matched_in_view_ = 0;
        const auto& S10n = L10n();

        std::wstring norm = fg::normalize_dir_path(source_dir_);
        set_window_text_str(h_l_path_, source_dir_);

        std::error_code ec;
        if (norm.empty() || !fs::is_directory(norm, ec)) {
            left_footer_extra_ = S10n.fmt_path_missing;
            if (!left_show_matched_only_) {
                populate_listview(h_l_list_, left_items_);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        if (left_show_matched_only_) {
            run_scan_worker(true);
            return;
        }

        std::wstring par = parent_dir_of(norm);
        if (!par.empty()) {
            PaneItem up;
            up.is_parent_dir = true;
            up.is_dir = true;
            up.name = S10n.lv_parent_dir;
            up.full_path = par;
            up.size_str = L"<UP>";
            up.modified_str = L"";
            up.type_str = S10n.lv_parent_type;
            left_items_.push_back(std::move(up));
        }

        std::vector<DirEntryInfo> entries;
        const UiLang core_lang = (active_lang_ == ActiveLang::En) ? UiLang::En : UiLang::Zh;
        Status st = list_directory_entries(norm, entries, false, core_lang);
        uint64_t matched_bytes = 0;

        for (const auto& e : entries) {
            PaneItem pi;
            pi.is_dir = e.is_dir;
            pi.name = e.name;
            pi.full_path = e.full_path;
            pi.size_str = e.size_str;
            pi.modified_str = e.modified_str;
            pi.type_str = e.type_str;
            pi.ext_clean = e.ext_clean;
            pi.file_size = e.file_size;
            pi.modified_time = e.modified_time;
            if (!e.is_dir) {
                if (item_matches_current_options(e.name)) {
                    pi.is_matched_highlight = true;
                    left_matched_in_view_++;
                    matched_bytes += e.file_size;
                }
            }
            left_items_.push_back(std::move(pi));
        }
        (void)st;
        left_footer_extra_ = std::wstring(S10n.fmt_pane_items_prefix) + std::to_wstring(entries.size()) + S10n.fmt_pane_items_suffix
                           + S10n.fmt_pane_matched_prefix + std::to_wstring(left_matched_in_view_)
                           + S10n.fmt_pane_matched_suffix
                           + L" (" + format_size_human(matched_bytes) + L")";
        populate_listview(h_l_list_, left_items_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void refresh_right_pane() {
        right_items_.clear();
        const auto& S10n = L10n();
        std::wstring norm = fg::normalize_dir_path(target_dir_);
        set_window_text_str(h_r_path_, target_dir_);

        std::error_code ec;
        if (norm.empty() || !fs::is_directory(norm, ec)) {
            right_footer_extra_ = target_dir_.empty() ? L"" : std::wstring(S10n.fmt_path_missing);
            populate_listview(h_r_list_, right_items_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        std::wstring par = parent_dir_of(norm);
        if (!par.empty()) {
            PaneItem up;
            up.is_parent_dir = true;
            up.is_dir = true;
            up.name = S10n.lv_parent_dir;
            up.full_path = par;
            up.size_str = L"<UP>";
            up.modified_str = L"";
            up.type_str = S10n.lv_parent_type;
            right_items_.push_back(std::move(up));
        }

        std::vector<DirEntryInfo> entries;
        const UiLang core_lang = (active_lang_ == ActiveLang::En) ? UiLang::En : UiLang::Zh;
        Status st = list_directory_entries(norm, entries, false, core_lang);
        for (const auto& e : entries) {
            PaneItem pi;
            pi.is_dir = e.is_dir;
            pi.name = e.name;
            pi.full_path = e.full_path;
            pi.size_str = e.size_str;
            pi.modified_str = e.modified_str;
            pi.type_str = e.type_str;
            pi.ext_clean = e.ext_clean;
            pi.file_size = e.file_size;
            pi.modified_time = e.modified_time;
            right_items_.push_back(std::move(pi));
        }
        (void)st;
        right_footer_extra_ = std::wstring(S10n.fmt_pane_items_prefix) + std::to_wstring(entries.size()) + S10n.fmt_pane_items_suffix;
        if (right_last_gathered_ > 0) {
            right_footer_extra_ += std::wstring(S10n.fmt_pane_last_gathered) + std::to_wstring(right_last_gathered_);
        }
        populate_listview(h_r_list_, right_items_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void push_history(std::vector<std::wstring>& hist, int& idx, const std::wstring& path) {
        if (path.empty()) return;
        if (idx >= 0 && idx < static_cast<int>(hist.size()) && fg::is_same_path(hist[idx], path)) {
            return;
        }
        if (idx + 1 < static_cast<int>(hist.size())) {
            hist.erase(hist.begin() + (idx + 1), hist.end());
        }
        hist.push_back(path);
        idx = static_cast<int>(hist.size()) - 1;
        if (hist.size() > 64) {
            hist.erase(hist.begin());
            idx--;
        }
    }

    void update_nav_buttons_state() {
        if (!gathering_ && !scanning_) {
            bool l_valid = !source_dir_.empty() && fs::is_directory(source_dir_);
            bool l_has_par = l_valid && !parent_dir_of(source_dir_).empty();
            bool l_can_back = left_hist_idx_ > 0 && left_hist_idx_ < static_cast<int>(left_history_.size());
            bool l_can_fwd  = left_hist_idx_ >= 0 && (left_hist_idx_ + 1) < static_cast<int>(left_history_.size());
            EnableWindow(h_l_browse_, TRUE);
            EnableWindow(h_l_newdir_, l_valid);
            EnableWindow(h_l_open_,   l_valid);
            EnableWindow(h_l_back_,   l_can_back);
            EnableWindow(h_l_fwd_,    l_can_fwd);
            EnableWindow(h_l_up_,     l_has_par);

            bool r_valid = !target_dir_.empty() && fs::is_directory(target_dir_);
            bool r_has_par = r_valid && !parent_dir_of(target_dir_).empty();
            bool r_can_back = right_hist_idx_ > 0 && right_hist_idx_ < static_cast<int>(right_history_.size());
            bool r_can_fwd  = right_hist_idx_ >= 0 && (right_hist_idx_ + 1) < static_cast<int>(right_history_.size());
            EnableWindow(h_r_browse_, TRUE);
            EnableWindow(h_r_newdir_, r_valid);
            EnableWindow(h_r_open_,   r_valid);
            EnableWindow(h_r_back_,   r_can_back);
            EnableWindow(h_r_fwd_,    r_can_fwd);
            EnableWindow(h_r_up_,     r_has_par);
        }
    }

    void navigate_source(const std::wstring& path, bool record_history = true) {
        std::wstring norm = fg::normalize_dir_path(path);
        std::error_code ec;
        if (norm.empty() || !fs::is_directory(norm, ec)) {
            set_status(L10n().status_source_missing, true);
            return;
        }
        source_dir_ = norm;
        if (record_history) push_history(left_history_, left_hist_idx_, norm);
        set_window_text_str(h_l_path_, source_dir_);
        if (left_show_matched_only_) {
            run_scan_worker(true);
        } else {
            refresh_left_pane();
        }
        update_nav_buttons_state();
    }

    void navigate_target(const std::wstring& path, bool record_history = true) {
        std::wstring norm = fg::normalize_dir_path(path);
        std::error_code ec;
        if (norm.empty() || !fs::is_directory(norm, ec)) {
            target_dir_ = path;
            set_window_text_str(h_r_path_, target_dir_);
            set_status(L10n().status_target_created_fail, true);
            update_nav_buttons_state();
            return;
        }
        target_dir_ = norm;
        if (record_history) push_history(right_history_, right_hist_idx_, norm);
        set_window_text_str(h_r_path_, target_dir_);
        refresh_right_pane();
        update_nav_buttons_state();
    }

    void nav_left_back() {
        if (left_hist_idx_ <= 0 || left_hist_idx_ >= static_cast<int>(left_history_.size())) return;
        int target_idx = left_hist_idx_ - 1;
        while (target_idx >= 0) {
            std::error_code ec;
            if (fs::is_directory(left_history_[target_idx], ec)) {
                left_hist_idx_ = target_idx;
                navigate_source(left_history_[target_idx], false);
                return;
            }
            target_idx--;
        }
        update_nav_buttons_state();
    }

    void nav_left_forward() {
        if (left_hist_idx_ < 0 || (left_hist_idx_ + 1) >= static_cast<int>(left_history_.size())) return;
        int target_idx = left_hist_idx_ + 1;
        while (target_idx < static_cast<int>(left_history_.size())) {
            std::error_code ec;
            if (fs::is_directory(left_history_[target_idx], ec)) {
                left_hist_idx_ = target_idx;
                navigate_source(left_history_[target_idx], false);
                return;
            }
            target_idx++;
        }
        update_nav_buttons_state();
    }

    void nav_right_back() {
        if (right_hist_idx_ <= 0 || right_hist_idx_ >= static_cast<int>(right_history_.size())) return;
        int target_idx = right_hist_idx_ - 1;
        while (target_idx >= 0) {
            std::error_code ec;
            if (fs::is_directory(right_history_[target_idx], ec)) {
                right_hist_idx_ = target_idx;
                navigate_target(right_history_[target_idx], false);
                return;
            }
            target_idx--;
        }
        update_nav_buttons_state();
    }

    void nav_right_forward() {
        if (right_hist_idx_ < 0 || (right_hist_idx_ + 1) >= static_cast<int>(right_history_.size())) return;
        int target_idx = right_hist_idx_ + 1;
        while (target_idx < static_cast<int>(right_history_.size())) {
            std::error_code ec;
            if (fs::is_directory(right_history_[target_idx], ec)) {
                right_hist_idx_ = target_idx;
                navigate_target(right_history_[target_idx], false);
                return;
            }
            target_idx++;
        }
        update_nav_buttons_state();
    }

    void open_gather_options_modal() {
        hover_tooltip_.cancel_and_hide();
        GatherOptionsConfig copy = opts_cfg_;
        if (show_gather_options_dialog(hwnd_, dpi_, copy, active_lang_)) {
            opts_cfg_ = copy;
            update_options_summary_cache();
            set_status(L10n().status_opts_updated);
            if (left_show_matched_only_) {
                run_scan_worker(true);
            } else {
                refresh_left_pane();
            }
            InvalidateRect(hwnd_, nullptr, TRUE);
        }
    }

    void set_busy_ui(bool busy) {
        EnableWindow(h_btn_start_, TRUE);
        EnableWindow(h_btn_options_, !busy);
        EnableWindow(h_ico_scan_, !busy);
        EnableWindow(h_l_path_, !busy);
        EnableWindow(h_r_path_, !busy);
        if (busy) {
            for (HWND b : {h_l_browse_, h_l_newdir_, h_l_open_, h_l_back_, h_l_fwd_, h_l_up_,
                           h_r_browse_, h_r_newdir_, h_r_open_, h_r_back_, h_r_fwd_, h_r_up_}) {
                EnableWindow(b, FALSE);
            }
        } else {
            update_nav_buttons_state();
        }

        const auto& S10n = L10n();
        int sid = IDC_BTN_START;
        if (gathering_) {
            set_window_text_str(h_btn_start_, S10n.btn_stop_gather);
            btn_states_[sid].style = FlatBtnStyle::DangerSolid;
            progress_pct_ = 0;
        } else {
            set_window_text_str(h_btn_start_, S10n.btn_start_gather);
            btn_states_[sid].style = FlatBtnStyle::Primary;
        }
        InvalidateRect(h_btn_start_, nullptr, TRUE);
        (void)busy;
    }

    // --------------------------------------------------------
    // Background Scan & Gather Workers
    // --------------------------------------------------------
    void run_scan_worker(bool populate_left_preview) {
        if (scanning_ || gathering_) return;
        const auto& S10n = L10n();

        std::wstring src = trim_ws(get_window_text_str(h_l_path_));
        std::wstring dst = trim_ws(get_window_text_str(h_r_path_));
        source_dir_ = src;
        target_dir_ = dst;

        if (src.empty()) {
            set_status(S10n.status_need_source, true);
            return;
        }

        std::wstring err_msg;
        if (!resolve_config_extensions(opts_cfg_, active_lang_, opts_match_all_, opts_exts_, opts_summary_text_, &err_msg)) {
            update_options_summary_cache();
            set_status(err_msg.empty() ? S10n.status_invalid_ext : err_msg, true);
            open_gather_options_modal();
            return;
        }

        GatherOptions opt;
        opt.source_dir = src;
        opt.target_dir = dst;
        opt.extensions = opts_exts_;
        opt.match_all = opts_match_all_;
        opt.subfolder_mode = current_subfolder_mode();
        opt.organize_mode = (opts_cfg_.organize_idx == 1) ? OrganizeMode::ByExtension : OrganizeMode::Flat;
        opt.ui_lang = (active_lang_ == ActiveLang::En) ? UiLang::En : UiLang::Zh;

        if (worker_thread_.joinable()) worker_thread_.join();
        scanning_ = true;
        cancel_flag_ = false;
        set_busy_ui(true);
        set_status(S10n.status_scanning);

        worker_thread_ = std::thread([this, opt = std::move(opt), populate_left_preview]() {
            ScanSummary sum;
            Status st = scan_matched_files(opt, sum, nullptr, &cancel_flag_);
            auto* msg = new ScanDoneMsg();
            msg->ok = st.ok();
            msg->cancelled = sum.cancelled || (st.code == StatusCode::Cancelled);
            msg->summary = std::move(sum);
            msg->populate_left_preview = populate_left_preview;
            if (!st.ok() && !msg->cancelled) {
                if (st.code == StatusCode::SourceNotFound) msg->error_msg = L10n().status_source_missing;
                else msg->error_msg = L10n().status_error_io;
            }
            if (!PostMessageW(hwnd_, WM_APP_SCAN_DONE, 0, reinterpret_cast<LPARAM>(msg))) {
                delete msg;
            }
        });
    }

    void on_scan_done(ScanDoneMsg* msg) {
        std::unique_ptr<ScanDoneMsg> guard(msg);
        if (worker_thread_.joinable()) worker_thread_.join();
        scanning_ = false;
        set_busy_ui(false);

        const auto& S10n = L10n();
        if (!msg) return;
        if (msg->cancelled) {
            set_status(S10n.status_cancelled, false, true);
            return;
        }
        if (!msg->ok) {
            set_status(msg->error_msg.empty() ? S10n.status_error_generic : msg->error_msg, true);
            return;
        }

        const auto& sum = msg->summary;
        if (msg->populate_left_preview) {
            left_items_.clear();
            for (const auto& f : sum.files) {
                PaneItem pi;
                pi.is_dir = false;
                pi.is_matched_highlight = true;
                pi.name = f.relative_path;
                pi.full_path = f.full_path;
                pi.size_str = format_size_human(f.file_size);
                pi.modified_str = format_filetime_local(f.modified_time);
                pi.type_str = f.extension.empty()
                    ? S10n.lv_file_fallback
                    : (to_lower_ascii(f.extension) + S10n.lv_file_suffix);
                pi.file_size = f.file_size;
                pi.modified_time = f.modified_time;
                left_items_.push_back(std::move(pi));
            }
            left_matched_in_view_ = sum.matched_total;
            left_footer_extra_ = std::wstring(S10n.lv_scan_preview_prefix) + L" · "
                               + S10n.fmt_pane_matched_prefix
                               + std::to_wstring(sum.matched_total) + S10n.fmt_pane_matched_suffix
                               + L" (" + format_size_human(sum.matched_bytes) + L")";
            populate_listview(h_l_list_, left_items_);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }

        if (sum.matched_total == 0) {
            set_status(S10n.status_no_match, false, true);
        } else {
            std::wstring s = std::wstring(S10n.fmt_scan_prefix) + std::to_wstring(sum.matched_total)
                           + S10n.fmt_scan_mid + format_size_human(sum.matched_bytes) + S10n.fmt_scan_suffix;
            if (sum.skipped_already_in_target > 0) {
                s += std::wstring(S10n.fmt_scan_already_in_target_prefix)
                   + std::to_wstring(sum.skipped_already_in_target)
                   + S10n.fmt_scan_already_in_target_suffix;
            }
            set_status(s);
        }
    }

    void start_gather_worker() {
        if (scanning_) return;
        const auto& S10n = L10n();

        if (gathering_) {
            hover_tooltip_.cancel_and_hide();
            if (show_flat_confirm_dialog(hwnd_, dpi_, S10n.dlg_warn_title,
                                         S10n.fmt_gathering_confirm_cancel,
                                         S10n.btn_ok, S10n.btn_cancel, true, active_lang_)) {
                cancel_flag_ = true;
                set_status(S10n.status_gathering_wait_cancel, false, true);
                EnableWindow(h_btn_start_, FALSE);
            }
            return;
        }

        std::wstring src = trim_ws(get_window_text_str(h_l_path_));
        std::wstring dst = trim_ws(get_window_text_str(h_r_path_));
        source_dir_ = src;
        target_dir_ = dst;

        if (src.empty()) {
            set_status(S10n.status_need_source, true);
            return;
        }
        if (dst.empty()) {
            set_status(S10n.status_need_target, true);
            return;
        }

        std::wstring err_msg;
        if (!resolve_config_extensions(opts_cfg_, active_lang_, opts_match_all_, opts_exts_, opts_summary_text_, &err_msg)) {
            update_options_summary_cache();
            set_status(err_msg.empty() ? S10n.status_invalid_ext : err_msg, true);
            open_gather_options_modal();
            return;
        }

        std::error_code ec;
        if (!fs::is_directory(src, ec)) {
            set_status(S10n.status_source_missing, true);
            return;
        }

        GatherOptions opt;
        opt.source_dir = src;
        opt.target_dir = dst;
        opt.extensions = opts_exts_;
        opt.match_all = opts_match_all_;
        opt.subfolder_mode = current_subfolder_mode();
        opt.action = (opts_cfg_.action_idx == 1) ? GatherAction::Copy : GatherAction::Move;
        switch (opts_cfg_.conflict_idx) {
            case 1: opt.duplicate_policy = DuplicatePolicy::Skip; break;
            case 2: opt.duplicate_policy = DuplicatePolicy::OverwriteNewer; break;
            case 3: opt.duplicate_policy = DuplicatePolicy::Overwrite; break;
            default: opt.duplicate_policy = DuplicatePolicy::AutoRename; break;
        }
        opt.organize_mode = (opts_cfg_.organize_idx == 1) ? OrganizeMode::ByExtension : OrganizeMode::Flat;
        opt.ui_lang = (active_lang_ == ActiveLang::En) ? UiLang::En : UiLang::Zh;
        opt.cleanup_empty_subdirs = opts_cfg_.cleanup_empty;
        opt.skip_same_size = opts_cfg_.skip_same_size;

        if (worker_thread_.joinable()) worker_thread_.join();
        gathering_ = true;
        cancel_flag_ = false;
        progress_pct_ = 0;
        set_busy_ui(true);
        set_status(opt.action == GatherAction::Move ? S10n.status_prep_move : S10n.status_prep_copy);
        InvalidateRect(hwnd_, nullptr, FALSE);

        worker_thread_ = std::thread([this, opt = std::move(opt)]() {
            GatherResult res;
            ProgressCallback cb = [this](const ProgressInfo& pi) -> bool {
                if (cancel_flag_) return false;
                auto* pm = new GatherProgMsg();
                pm->percent = std::clamp(pi.percent, 0, 100);
                std::wstring txt = pi.stage;
                if (!pi.current_file.empty()) {
                    txt += L" [" + std::to_wstring(pi.processed + 1) + L"/" + std::to_wstring(pi.total) + L"] "
                         + pi.current_file;
                }
                pm->text = std::move(txt);
                if (!PostMessageW(hwnd_, WM_APP_GATHER_PROG, 0, reinterpret_cast<LPARAM>(pm))) {
                    delete pm;
                }
                return true;
            };
            Status st = gather_files(opt, res, cb, &cancel_flag_);
            auto* dm = new GatherDoneMsg{st, std::move(res), opt};
            if (!PostMessageW(hwnd_, WM_APP_GATHER_DONE, 0, reinterpret_cast<LPARAM>(dm))) {
                delete dm;
            }
        });
    }

    void on_gather_done(GatherDoneMsg* dm) {
        std::unique_ptr<GatherDoneMsg> guard(dm);
        if (worker_thread_.joinable()) worker_thread_.join();
        gathering_ = false;
        set_busy_ui(true);

        const auto& S10n = L10n();
        if (!dm) return;

        if (dm->result.cancelled || dm->status.code == StatusCode::Cancelled) {
            progress_pct_ = 0;
            set_status(S10n.status_cancelled, false, true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        if (dm->status.code == StatusCode::NoFilesMatched) {
            progress_pct_ = 0;
            set_status(S10n.status_no_match, false, true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        if (!dm->status.ok()) {
            progress_pct_ = 0;
            std::wstring err = S10n.status_error_generic;
            if (dm->status.code == StatusCode::TargetCreateFailed) err = S10n.status_target_created_fail;
            else if (dm->status.code == StatusCode::IoError) err = S10n.status_error_io;
            else if (dm->status.code == StatusCode::SourceNotFound) err = S10n.status_source_missing;
            set_status(err, true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        last_gather_result_ = dm->result;
        last_gather_opt_ = dm->opt;
        has_last_gather_ = true;

        const auto& r = dm->result;
        if (r.moved_count == 0 && r.copied_count == 0 && r.skipped_same_dir > 0 && r.failed_count == 0) {
            progress_pct_ = 100;
            set_status(S10n.status_all_in_target);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        right_last_gathered_ = static_cast<int>(r.moved_count + r.copied_count);
        progress_pct_ = 100;

        std::wstring summary = std::wstring(dm->opt.action == GatherAction::Move ? S10n.act_short[0] : S10n.act_short[1])
                             + L" " + std::to_wstring(r.moved_count + r.copied_count) + S10n.fmt_done_count_unit
                             + format_size_human(r.total_bytes_processed) + S10n.fmt_scan_suffix;
        if (r.skipped_duplicate > 0 || r.skipped_same_dir > 0) {
            summary += std::wstring(S10n.fmt_done_skipped) + std::to_wstring(r.skipped_duplicate + r.skipped_same_dir) + S10n.fmt_done_skipped_unit;
        }
        if (r.cleaned_empty_dirs > 0) {
            summary += std::wstring(S10n.fmt_done_empty_cleaned) + std::to_wstring(r.cleaned_empty_dirs) + S10n.fmt_done_empty_unit;
        }
        if (r.failed_count > 0) {
            summary += std::wstring(S10n.fmt_done_failed) + std::to_wstring(r.failed_count) + S10n.fmt_done_failed_unit;
            set_status(summary, true);
        } else {
            set_status(summary);
        }

        refresh_left_pane();
        refresh_right_pane();
    }

    // --------------------------------------------------------
    // Actions & Utilities
    // --------------------------------------------------------
    void show_language_menu() {
        hover_tooltip_.cancel_and_hide();
        const auto& S10n = L10n();
        HMENU hMenu = CreatePopupMenu();
        if (!hMenu) return;

        // 参考 SecureShardStorage 完善“语言”下拉菜单：跟随系统 + 分隔线 + 简体中文 + English
        constexpr UINT kCmdSystem = 1;
        constexpr UINT kCmdZhCN   = 2;
        constexpr UINT kCmdEnUS   = 3;

        AppendMenuW(hMenu, MF_STRING | (lang_mode_ == LangMode::System ? MF_CHECKED : 0),
                    kCmdSystem, S10n.lang_system);
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (lang_mode_ == LangMode::ZhCN ? MF_CHECKED : 0),
                    kCmdZhCN, S10n.lang_zh_cn);
        AppendMenuW(hMenu, MF_STRING | (lang_mode_ == LangMode::EnUS ? MF_CHECKED : 0),
                    kCmdEnUS, S10n.lang_en_us);

        RECT br{};
        GetWindowRect(h_btn_lang_, &br);
        UINT cmd = TrackPopupMenuEx(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                    br.left, br.bottom + S(2), hwnd_, nullptr);
        DestroyMenu(hMenu);

        if (cmd == kCmdSystem) {
            lang_mode_ = LangMode::System;
            save_lang_mode(lang_mode_);
            apply_language();
        } else if (cmd == kCmdZhCN) {
            lang_mode_ = LangMode::ZhCN;
            save_lang_mode(lang_mode_);
            apply_language();
        } else if (cmd == kCmdEnUS) {
            lang_mode_ = LangMode::EnUS;
            save_lang_mode(lang_mode_);
            apply_language();
        }
    }

    void pick_extension_from_left_selection() {
        const auto& S10n = L10n();
        int sel = ListView_GetNextItem(h_l_list_, -1, LVNI_SELECTED);
        if (sel < 0 || sel >= static_cast<int>(left_items_.size())) {
            set_status(S10n.status_pick_file_first, false, true);
            return;
        }
        const auto& item = left_items_[sel];
        if (item.is_dir || item.ext_clean.empty()) {
            set_status(S10n.status_pick_file_first, false, true);
            return;
        }
        std::wstring dot_ext = L"." + item.ext_clean;
        // Append to "其他" custom extensions & enable it
        if (opts_cfg_.other_ext_text.empty()) {
            opts_cfg_.other_ext_text = dot_ext;
        } else if (to_lower_ascii(opts_cfg_.other_ext_text).find(to_lower_ascii(dot_ext)) == std::wstring::npos) {
            opts_cfg_.other_ext_text += L", " + dot_ext;
        }
        opts_cfg_.other_ext_checked = true;
        update_options_summary_cache();
        if (left_show_matched_only_) run_scan_worker(true);
        else refresh_left_pane();
        set_status(std::wstring(S10n.status_ext_picked) + dot_ext);
    }

    void export_last_log() {
        const auto& S10n = L10n();
        if (!has_last_gather_) {
            set_status(S10n.dlg_log_no_history, false, true);
            return;
        }

        wchar_t path_buf[MAX_PATH * 2]{};
        SYSTEMTIME st{};
        GetLocalTime(&st);
        swprintf(path_buf, std::size(path_buf), L"FileGather_Log_%04u%02u%02u_%02u%02u%02u.txt",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

        std::wstring init_dir = !target_dir_.empty() && fs::is_directory(target_dir_)
                                    ? target_dir_
                                    : (!source_dir_.empty() && fs::is_directory(source_dir_) ? source_dir_ : get_exe_directory());

        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd_;
        ofn.lpstrFilter = (active_lang_ == ActiveLang::En)
                              ? L"Text Log Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0"
                              : L"文本日志文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0";
        ofn.lpstrFile = path_buf;
        ofn.nMaxFile = static_cast<DWORD>(std::size(path_buf));
        std::wstring init_dir_z = init_dir;
        ofn.lpstrInitialDir = init_dir_z.c_str();
        ofn.lpstrTitle = S10n.dlg_export_log;
        ofn.lpstrDefExt = L"txt";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&ofn)) return;

        std::ofstream ofs(path_buf, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            set_status(S10n.status_log_export_fail, true);
            return;
        }
        const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
        ofs.write(reinterpret_cast<const char*>(bom), 3);

        std::wostringstream oss;
        oss << L"============================================================\r\n"
            << S10n.log_header_title << L"\r\n"
            << L"============================================================\r\n"
            << S10n.log_time_prefix << st.wYear << L"-" << st.wMonth << L"-" << st.wDay << L" "
            << st.wHour << L":" << st.wMinute << L":" << st.wSecond << L"\r\n"
            << S10n.log_src_prefix << last_gather_opt_.source_dir << L"\r\n"
            << S10n.log_dst_prefix << last_gather_opt_.target_dir << L"\r\n"
            << S10n.log_action_prefix << S10n.act_labels[last_gather_opt_.action == GatherAction::Move ? 0 : 1] << L"\r\n"
            << S10n.log_scope_prefix << S10n.scope_labels[last_gather_opt_.subfolder_mode == SubfolderMode::Recursive ? 0 : 1] << L"\r\n"
            << S10n.log_layout_prefix << S10n.org_labels[last_gather_opt_.organize_mode == OrganizeMode::Flat ? 0 : 1] << L"\r\n"
            << S10n.log_stats_prefix << S10n.log_stat_moved << last_gather_result_.moved_count
            << S10n.log_stat_copied << last_gather_result_.copied_count
            << S10n.log_stat_skipped << (last_gather_result_.skipped_duplicate + last_gather_result_.skipped_same_dir)
            << S10n.log_stat_cleaned << last_gather_result_.cleaned_empty_dirs
            << S10n.log_stat_failed << last_gather_result_.failed_count
            << S10n.log_stat_bytes << format_size_human(last_gather_result_.total_bytes_processed) << L"\r\n"
            << L"------------------------------------------------------------\r\n";

        for (size_t i = 0; i < last_gather_result_.records.size(); ++i) {
            const auto& rec = last_gather_result_.records[i];
            const bool was_skip = (rec.action_str == L"已跳过" || rec.action_str == L"Skipped");
            const bool was_copy = (rec.action_str == L"已复制" || rec.action_str == L"Copied");
            const bool was_fail = (rec.action_str == L"失败" || rec.action_str == L"Failed");
            std::wstring act_lbl = S10n.log_rec_moved;
            if (was_copy) act_lbl = S10n.log_rec_copied;
            else if (was_skip) act_lbl = S10n.log_rec_skipped;
            else if (was_fail) act_lbl = S10n.log_rec_failed;

            oss << L"[" << (i + 1) << L"] [" << act_lbl << L"] " << rec.src_path;
            if (!rec.dst_path.empty() && !was_skip) {
                oss << L"  -->  " << rec.dst_path;
            }
            if (!rec.detail.empty()) {
                oss << L"  (" << rec.detail << L")";
            }
            oss << L"\r\n";
        }

        std::string u8 = wide_to_utf8(oss.str());
        ofs.write(u8.data(), static_cast<std::streamsize>(u8.size()));
        ofs.close();
        set_status(std::wstring(S10n.status_log_exported) + path_buf);
    }

    void create_new_folder_in(const std::wstring& base_dir) {
        hover_tooltip_.cancel_and_hide();
        const auto& S10n = L10n();
        std::wstring dir = trim_ws(base_dir);
        if (dir.empty() || !fs::is_directory(dir)) {
            show_flat_message_dialog(hwnd_, dpi_, S10n.dlg_err_title, S10n.status_target_created_fail,
                                     DialogAccent::Error, active_lang_);
            return;
        }
        std::wstring name;
        if (!show_flat_input_dialog(hwnd_, dpi_, S10n.dlg_new_folder_title,
                                    S10n.dlg_new_folder_prompt, name, active_lang_)) {
            return;
        }
        name = trim_ws(name);
        if (name.empty() || name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) {
            show_flat_message_dialog(hwnd_, dpi_, S10n.dlg_err_title, S10n.status_new_folder_fail,
                                     DialogAccent::Error, active_lang_);
            return;
        }
        fs::path np = fs::path(dir) / name;
        std::error_code ec;
        if (fs::create_directory(np, ec) && !ec) {
            set_status(std::wstring(S10n.status_new_folder_ok) + np.wstring());
        } else {
            show_flat_message_dialog(hwnd_, dpi_, S10n.dlg_err_title, S10n.status_new_folder_fail,
                                     DialogAccent::Error, active_lang_);
        }
    }

    void apply_launch_args() {
        if (!launch_args_.initial_source.empty()) {
            if (fs::is_directory(launch_args_.initial_source)) {
                navigate_source(launch_args_.initial_source);
            } else if (fs::is_regular_file(launch_args_.initial_source)) {
                fs::path p(launch_args_.initial_source);
                navigate_source(p.parent_path().wstring());
                std::wstring ext = fg::get_file_extension_clean(p.filename().wstring());
                if (!ext.empty()) {
                    opts_cfg_.other_ext_text = L"." + ext;
                    opts_cfg_.other_ext_checked = true;
                    update_options_summary_cache();
                }
            }
        }
        if (!launch_args_.initial_target.empty()) {
            navigate_target(launch_args_.initial_target);
        }
        if (!launch_args_.initial_ext.empty()) {
            opts_cfg_.other_ext_text = launch_args_.initial_ext;
            opts_cfg_.other_ext_checked = true;
            opts_cfg_.category_mask = 0;
            update_options_summary_cache();
        }
    }

    // --------------------------------------------------------
    // Custom Painting (Double-Buffered, Zero Flicker!)
    // --------------------------------------------------------
    void paint_window(HDC hdc) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);

        FillRectColor(hdc, rc, Palette::Bg);

        const int cw = rc.right;
        const int ch = rc.bottom;
        const int pad = S(14);
        const int top_h = S(48);
        const int bar1_y = top_h;
        const int bar1_h = S(42);
        const int pane_hdr_y = bar1_y + bar1_h + S(6);
        const int pane_hdr_h = S(22);
        const int path_y = pane_hdr_y + pane_hdr_h + S(3);
        const int path_h = S(26);
        const int list_y = path_y + path_h + S(6);
        const int bottom_h = S(54);
        const int pane_ftr_h = S(24);
        const int list_h = std::max(S(100), ch - bottom_h - pane_ftr_h - list_y);
        const int list_bot = list_y + list_h;

        // 1. Top Header Bar (0 .. 48)
        RECT hdr_line{0, top_h - 1, cw, top_h};
        FillRectColor(hdc, hdr_line, Palette::Divider);

        if (icon_app_) {
            DrawIconEx(hdc, pad + S(2), (top_h - S(24)) / 2, icon_app_, S(24), S(24), 0, nullptr, DI_NORMAL);
        }

        const auto& S10n = L10n();
        SetBkMode(hdc, TRANSPARENT);
        HGDIOBJ old_f = SelectObject(hdc, font_title_);
        SetTextColor(hdc, Palette::Dark);
        RECT t_brand{pad + S(34), 0, pad + S(160), top_h};
        DrawTextW(hdc, S10n.app_brand, -1, &t_brand, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SIZE bsz{};
        SelectObject(hdc, font_title_);
        GetTextExtentPoint32W(hdc, S10n.app_brand, static_cast<int>(wcslen(S10n.app_brand)), &bsz);
        SelectObject(hdc, font_small_);
        SetTextColor(hdc, Palette::Muted);
        RECT t_sub{pad + S(42) + bsz.cx, 0, pad + S(300), top_h};
        std::wstring sub_txt = std::wstring(S10n.app_subtitle) + L"  " + utf8_to_wide(kVersionString);
        DrawTextW(hdc, sub_txt.c_str(), -1, &t_sub, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // 2. Upper Toolbar Strip (Surface tint) + Active Gather Options Summary Badge
        RECT tb_rc{0, bar1_y, cw, bar1_y + bar1_h};
        FillRectColor(hdc, tb_rc, Palette::Surface);
        RECT tb_div{0, bar1_y + bar1_h - 1, cw, bar1_y + bar1_h};
        FillRectColor(hdc, tb_div, Palette::Divider);

        // Vertical separator after 5 icon buttons
        const int sep_x = pad + 5 * (S(30) + S(4)) - S(4) + S(6);
        RECT icon_sep{sep_x, bar1_y + S(8), sep_x + 1, bar1_y + bar1_h - S(8)};
        FillRectColor(hdc, icon_sep, Palette::Border);

        // Crisp flat active rule summary pill
        const int sum_x = sep_x + S(14);
        RECT sum_dot{sum_x, bar1_y + (bar1_h - S(6)) / 2, sum_x + S(6), bar1_y + (bar1_h + S(6)) / 2};
        FillRectColor(hdc, sum_dot, Palette::Blue);

        SelectObject(hdc, font_ui_);
        SetTextColor(hdc, Palette::Dark);
        RECT sum_rc{sum_x + S(12), bar1_y, cw - pad, bar1_y + bar1_h};
        DrawTextW(hdc, opts_summary_full_.c_str(), -1, &sum_rc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // 3. Dual-Pane Headers, Active Blue Accent Bars, Borders & Footers
        const int rail_w = S(42);
        const int rail_gap = S(8);
        const int total_inner = cw - 2 * pad;
        const int pane_w = std::max(S(280), (total_inner - rail_w - 2 * rail_gap) / 2);
        const int left_x = pad;
        const int right_x_pane = left_x + pane_w + rail_w + 2 * rail_gap;

        auto draw_pane_header = [&](int px, const wchar_t* title, bool active) {
            RECT ind{px, pane_hdr_y, px + pane_w, pane_hdr_y + (active ? S(2) : 1)};
            FillRectColor(hdc, ind, active ? Palette::Blue : Palette::Border);

            int dot_sz = S(7);
            RECT dot{px + S(2), pane_hdr_y + S(8), px + S(2) + dot_sz, pane_hdr_y + S(8) + dot_sz};
            FillRectColor(hdc, dot, active ? Palette::Blue : Palette::Muted);

            SelectObject(hdc, font_ui_);
            SetTextColor(hdc, active ? Palette::Dark : Palette::Text);
            RECT tr{px + S(15), pane_hdr_y + S(3), px + pane_w, pane_hdr_y + pane_hdr_h};
            DrawTextW(hdc, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        };

        draw_pane_header(left_x,       L10n().pane_source_title, active_pane_ == 0);
        draw_pane_header(right_x_pane, L10n().pane_target_title, active_pane_ == 1);

        RECT l_frame{left_x, list_y, left_x + pane_w, list_bot};
        RECT r_frame{right_x_pane, list_y, right_x_pane + pane_w, list_bot};
        DrawBorderRect(hdc, l_frame, active_pane_ == 0 ? Palette::BlueBorder : Palette::Border, 1);
        DrawBorderRect(hdc, r_frame, active_pane_ == 1 ? Palette::BlueBorder : Palette::Border, 1);

        auto draw_pane_footer = [&](int px, const std::wstring& ftxt) {
            RECT fr{px, list_bot + S(2), px + pane_w, list_bot + pane_ftr_h};
            FillRectColor(hdc, fr, Palette::Surface);
            DrawBorderRect(hdc, fr, Palette::Divider, 1);
            SelectObject(hdc, font_small_);
            SetTextColor(hdc, Palette::Muted);
            RECT tr{fr.left + S(8), fr.top, fr.right - S(8), fr.bottom};
            DrawTextW(hdc, ftxt.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        };
        draw_pane_footer(left_x,       left_footer_extra_);
        draw_pane_footer(right_x_pane, right_footer_extra_);

        int rcx = left_x + pane_w + rail_gap + rail_w / 2;
        RECT rail_line{rcx, list_y + S(8), rcx + 1, list_bot - S(8)};
        FillRectColor(hdc, rail_line, Palette::Divider);

        // 4. Bottom Status Bar (Left) & Progress Bar (Right)
        const int bot_y = ch - bottom_h;
        RECT bot_bg{0, bot_y, cw, ch};
        FillRectColor(hdc, bot_bg, Palette::Bg);
        RECT bot_div{0, bot_y, cw, bot_y + 1};
        FillRectColor(hdc, bot_div, Palette::Divider);

        SelectObject(hdc, font_ui_);
        SetTextColor(hdc, status_is_error_ ? Palette::Red : Palette::Text);
        RECT st_rc{pad, bot_y + S(2), cw - pad - S(276), ch - S(2)};
        DrawTextW(hdc, status_text_.c_str(), -1, &st_rc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        const int pb_w = S(222);
        const int pb_h = S(14);
        const int pb_x = cw - pad - S(46) - pb_w;
        const int pb_y = bot_y + (bottom_h - pb_h) / 2;
        RECT pb_rc{pb_x, pb_y, pb_x + pb_w, pb_y + pb_h};
        FillRectColor(hdc, pb_rc, Palette::Surface);
        if (progress_pct_ > 0) {
            int fill_w = MulDiv(pb_w, std::clamp(progress_pct_, 0, 100), 100);
            if (fill_w > 0) {
                RECT pf{pb_rc.left + 1, pb_rc.top + 1, std::min(pb_rc.right - 1, pb_rc.left + fill_w), pb_rc.bottom - 1};
                if (pf.right > pf.left) {
                    FillRectColor(hdc, pf, Palette::Blue);
                }
            }
        }
        DrawBorderRect(hdc, pb_rc, Palette::Border, 1);

        wchar_t pct_buf[16]{};
        swprintf(pct_buf, 16, L"%d%%", std::clamp(progress_pct_, 0, 100));
        SelectObject(hdc, font_bold_);
        SetTextColor(hdc, progress_pct_ > 0 ? Palette::Blue : Palette::Muted);
        RECT pct_rc{cw - pad - S(42), bot_y + S(2), cw - pad, ch - S(2)};
        DrawTextW(hdc, pct_buf, -1, &pct_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        if (old_f) SelectObject(hdc, old_f);
    }

    // --------------------------------------------------------
    // Main Window Procedure
    // --------------------------------------------------------
    LRESULT wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_CREATE:
                dpi_ = GetDpiForWindow(hwnd);
                if (!dpi_) dpi_ = GetDpiForSystem();
                if (!dpi_) dpi_ = 96;
                build_controls();
                return 0;

            case WM_ERASEBKGND:
                return 1;

            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd, &ps);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                HDC mem = CreateCompatibleDC(hdc);
                HBITMAP bmp = CreateCompatibleBitmap(hdc, std::max(1L, rc.right), std::max(1L, rc.bottom));
                HGDIOBJ old_bmp = SelectObject(mem, bmp);
                paint_window(mem);
                BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old_bmp);
                DeleteObject(bmp);
                DeleteDC(mem);
                EndPaint(hwnd, &ps);
                return 0;
            }

            case WM_SIZE: {
                if (wp != SIZE_MINIMIZED) {
                    RECT crc{};
                    GetClientRect(hwnd, &crc);
                    layout_controls(crc.right, crc.bottom);
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
                return 0;
            }

            case WM_DPICHANGED: {
                dpi_ = HIWORD(wp);
                if (!dpi_) dpi_ = 96;
                create_fonts();
                for (HWND c : {h_btn_lang_, h_btn_about_, h_l_list_, h_r_list_, h_l_path_, h_r_path_}) {
                    if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font_ui_), TRUE);
                }
                for (HWND lv : {h_l_list_, h_r_list_}) {
                    if (lv) {
                        HWND hdr = reinterpret_cast<HWND>(SendMessageW(lv, LVM_GETHEADER, 0, 0));
                        if (hdr) {
                            SendMessageW(hdr, WM_SETFONT, reinterpret_cast<WPARAM>(font_ui_), TRUE);
                            InvalidateRect(hdr, nullptr, TRUE);
                        }
                    }
                }
                if (h_btn_start_) SendMessageW(h_btn_start_, WM_SETFONT, reinterpret_cast<WPARAM>(font_bold_), TRUE);
                RECT wa{};
                SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
                int frame_w = 0, frame_h = 0;
                get_window_frame_dpi(static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)), 0, dpi_, frame_w, frame_h);
                int cw_new = ScaleDpi(kFixedClientW, dpi_);
                int ch_new = ScaleDpi(kFixedClientH, dpi_);
                const int max_avail_h = (wa.bottom - wa.top) - ScaleDpi(36, dpi_) - frame_h;
                if (ch_new > max_avail_h && max_avail_h > 0) {
                    ch_new = max_avail_h;
                    cw_new = MulDiv(ch_new, 3, 2);
                }
                SetWindowPos(hwnd, nullptr, 0, 0, cw_new + frame_w, ch_new + frame_h,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }

            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORLISTBOX: {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, Palette::Text);
                SetBkColor(hdc, Palette::Bg);
                return reinterpret_cast<LRESULT>(brush_bg_);
            }

            case WM_MEASUREITEM: {
                auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
                if (mis && mis->CtlType == ODT_BUTTON) {
                    mis->itemHeight = S(30);
                }
                return TRUE;
            }

            case WM_DRAWITEM: {
                auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
                if (dis && dis->CtlType == ODT_BUTTON) {
                    if (dis->CtlID >= 0 && static_cast<size_t>(dis->CtlID) < btn_states_.size()) {
                        const auto& st = btn_states_[dis->CtlID];
                        if (st.icon != IconKind::None) {
                            draw_icon_button(*dis, st, dpi_);
                        } else {
                            HFONT fnt = (dis->CtlID == IDC_BTN_START) ? font_bold_ : font_ui_;
                            draw_flat_button(*dis, st, fnt);
                        }
                        return TRUE;
                    }
                }
                break;
            }

            case WM_NOTIFY: {
                auto* nmhdr = reinterpret_cast<LPNMHDR>(lp);
                if (!nmhdr) break;

                // 点击列表各列标题按当前列内容排序（Windows 资源管理器风格）
                if (nmhdr->code == LVN_COLUMNCLICK &&
                    (nmhdr->hwndFrom == h_l_list_ || nmhdr->hwndFrom == h_r_list_)) {
                    auto* nmlv = reinterpret_cast<LPNMLISTVIEW>(lp);
                    if (nmlv) {
                        on_column_clicked(nmhdr->hwndFrom == h_l_list_, nmlv->iSubItem);
                    }
                    return 0;
                }

                if (nmhdr->code == NM_CUSTOMDRAW &&
                    (nmhdr->hwndFrom == h_l_list_ || nmhdr->hwndFrom == h_r_list_)) {
                    auto* cd = reinterpret_cast<LPNMLVCUSTOMDRAW>(lp);
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                        const bool is_left = (nmhdr->hwndFrom == h_l_list_);
                        const size_t idx = static_cast<size_t>(cd->nmcd.dwItemSpec);
                        const auto& vec = is_left ? left_items_ : right_items_;
                        const bool selected = (ListView_GetItemState(nmhdr->hwndFrom, static_cast<int>(idx), LVIS_SELECTED) & LVIS_SELECTED) != 0;
                        if (selected) {
                            cd->clrTextBk = Palette::BlueSoft;
                            cd->clrText = Palette::Dark;
                        } else if (idx < vec.size()) {
                            if (vec[idx].is_parent_dir) {
                                cd->clrTextBk = Palette::Surface;
                                cd->clrText = Palette::Muted;
                            } else if (vec[idx].is_dir) {
                                cd->clrTextBk = Palette::Bg;
                                cd->clrText = Palette::Dark;
                            } else if (vec[idx].is_matched_highlight) {
                                cd->clrTextBk = Palette::Bg;
                                cd->clrText = Palette::Blue;
                            } else {
                                cd->clrTextBk = Palette::Bg;
                                cd->clrText = Palette::Text;
                            }
                        }
                        return CDRF_NEWFONT;
                    }
                }

                if (nmhdr->code == NM_DBLCLK && (nmhdr->hwndFrom == h_l_list_ || nmhdr->hwndFrom == h_r_list_)) {
                    auto* nmlv = reinterpret_cast<LPNMITEMACTIVATE>(lp);
                    if (nmlv && nmlv->iItem >= 0) {
                        const bool is_left = (nmhdr->hwndFrom == h_l_list_);
                        const auto& vec = is_left ? left_items_ : right_items_;
                        if (nmlv->iItem < static_cast<int>(vec.size())) {
                            const auto& it = vec[nmlv->iItem];
                            if (it.is_dir) {
                                if (is_left) navigate_source(it.full_path);
                                else navigate_target(it.full_path);
                            }
                        }
                    }
                    return 0;
                }

                if (nmhdr->code == NM_SETFOCUS && (nmhdr->hwndFrom == h_l_list_ || nmhdr->hwndFrom == h_r_list_)) {
                    active_pane_ = (nmhdr->hwndFrom == h_l_list_) ? 0 : 1;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                break;
            }

            case WM_COMMAND: {
                const int id = LOWORD(wp);
                const int code = HIWORD(wp);
                const auto& S10n = L10n();

                hover_tooltip_.cancel_and_hide();

                // Header buttons
                if (id == IDC_BTN_LANG && code == BN_CLICKED) {
                    show_language_menu();
                    return 0;
                }
                if (id == IDC_BTN_ABOUT && code == BN_CLICKED) {
#ifdef _WIN64
                    const wchar_t* arch_str = L"x64 (64-bit)";
#else
                    const wchar_t* arch_str = L"x86 (32-bit)";
#endif
                    show_about_dialog(hwnd, dpi_, utf8_to_wide(kVersionString), arch_str, L"", active_lang_);
                    return 0;
                }
                if (id == IDC_BTN_OPTIONS && code == BN_CLICKED) {
                    open_gather_options_modal();
                    return 0;
                }
                if (id == IDC_BTN_START && code == BN_CLICKED) {
                    start_gather_worker();
                    return 0;
                }

                // Upper toolbar icon buttons
                if (id == IDC_ICO_SCAN && code == BN_CLICKED) {
                    run_scan_worker(left_show_matched_only_);
                    return 0;
                }
                if (id == IDC_ICO_FILTER && code == BN_CLICKED) {
                    left_show_matched_only_ = !left_show_matched_only_;
                    btn_states_[IDC_ICO_FILTER].active = left_show_matched_only_;
                    InvalidateRect(h_ico_filter_, nullptr, TRUE);
                    set_status(left_show_matched_only_ ? S10n.status_filter_on : S10n.status_filter_off);
                    refresh_left_pane();
                    return 0;
                }
                if (id == IDC_ICO_PICK_EXT && code == BN_CLICKED) {
                    pick_extension_from_left_selection();
                    return 0;
                }
                if (id == IDC_ICO_EXPORT_LOG && code == BN_CLICKED) {
                    export_last_log();
                    return 0;
                }
                if (id == IDC_ICO_RESET && code == BN_CLICKED) {
                    source_dir_.clear();
                    target_dir_.clear();
                    left_history_.clear();
                    left_hist_idx_ = -1;
                    right_history_.clear();
                    right_hist_idx_ = -1;
                    left_show_matched_only_ = false;
                    btn_states_[IDC_ICO_FILTER].active = false;
                    InvalidateRect(h_ico_filter_, nullptr, TRUE);
                    reset_default_options_config(opts_cfg_);
                    update_options_summary_cache();
                    left_items_.clear();
                    right_items_.clear();
                    right_last_gathered_ = 0;
                    progress_pct_ = 0;
                    set_window_text_str(h_l_path_, L"");
                    set_window_text_str(h_r_path_, L"");
                    SendMessageW(h_l_list_, LVM_DELETEALLITEMS, 0, 0);
                    SendMessageW(h_r_list_, LVM_DELETEALLITEMS, 0, 0);
                    left_footer_extra_.clear();
                    right_footer_extra_.clear();
                    update_nav_buttons_state();
                    set_status(S10n.status_cleared);
                    InvalidateRect(hwnd, nullptr, TRUE);
                    return 0;
                }

                // Left pane controls (Source) — 浏览、新建、打开、返回到、前进到、返回上一级
                if (id == IDC_L_BROWSE && code == BN_CLICKED) {
                    std::wstring cur = trim_ws(get_window_text_str(h_l_path_));
                    std::wstring d = pick_folder_dialog(hwnd, S10n.dlg_pick_source, cur);
                    if (!d.empty()) navigate_source(d);
                    return 0;
                }
                if (id == IDC_L_NEWDIR && code == BN_CLICKED) {
                    create_new_folder_in(get_window_text_str(h_l_path_));
                    refresh_left_pane();
                    return 0;
                }
                if (id == IDC_L_OPEN && code == BN_CLICKED) {
                    std::wstring p = trim_ws(get_window_text_str(h_l_path_));
                    if (!p.empty() && fs::is_directory(p)) open_folder_in_explorer(p);
                    else set_status(S10n.status_source_missing, false, true);
                    return 0;
                }
                if (id == IDC_L_BACK && code == BN_CLICKED) {
                    nav_left_back();
                    return 0;
                }
                if (id == IDC_L_FWD && code == BN_CLICKED) {
                    nav_left_forward();
                    return 0;
                }
                if (id == IDC_L_UP && code == BN_CLICKED) {
                    std::wstring p = parent_dir_of(get_window_text_str(h_l_path_));
                    if (!p.empty()) navigate_source(p);
                    return 0;
                }

                // Right pane controls (Target) — 浏览、新建、打开、返回到、前进到、返回上一级
                if (id == IDC_R_BROWSE && code == BN_CLICKED) {
                    std::wstring cur = trim_ws(get_window_text_str(h_r_path_));
                    std::wstring d = pick_folder_dialog(hwnd, S10n.dlg_pick_target, cur);
                    if (!d.empty()) navigate_target(d);
                    return 0;
                }
                if (id == IDC_R_NEWDIR && code == BN_CLICKED) {
                    create_new_folder_in(get_window_text_str(h_r_path_));
                    refresh_right_pane();
                    return 0;
                }
                if (id == IDC_R_OPEN && code == BN_CLICKED) {
                    std::wstring p = trim_ws(get_window_text_str(h_r_path_));
                    if (!p.empty() && fs::is_directory(p)) open_folder_in_explorer(p);
                    else set_status(S10n.status_open_target_fail, false, true);
                    return 0;
                }
                if (id == IDC_R_BACK && code == BN_CLICKED) {
                    nav_right_back();
                    return 0;
                }
                if (id == IDC_R_FWD && code == BN_CLICKED) {
                    nav_right_forward();
                    return 0;
                }
                if (id == IDC_R_UP && code == BN_CLICKED) {
                    std::wstring p = parent_dir_of(get_window_text_str(h_r_path_));
                    if (!p.empty()) navigate_target(p);
                    return 0;
                }

                // Middle vertical rail: →、←、⇄、↻
                if (id == IDC_RAIL_REFRESH && code == BN_CLICKED) {
                    source_dir_ = get_window_text_str(h_l_path_);
                    target_dir_ = get_window_text_str(h_r_path_);
                    refresh_left_pane();
                    refresh_right_pane();
                    update_nav_buttons_state();
                    set_status(S10n.status_dir_refreshed);
                    return 0;
                }
                if (id == IDC_RAIL_SWAP && code == BN_CLICKED) {
                    std::wstring ls = trim_ws(get_window_text_str(h_l_path_));
                    std::wstring rs = trim_ws(get_window_text_str(h_r_path_));
                    source_dir_ = rs;
                    target_dir_ = ls;
                    if (!rs.empty()) push_history(left_history_, left_hist_idx_, rs);
                    if (!ls.empty()) push_history(right_history_, right_hist_idx_, ls);
                    right_last_gathered_ = 0;
                    refresh_left_pane();
                    refresh_right_pane();
                    update_nav_buttons_state();
                    set_status(S10n.status_swapped);
                    return 0;
                }
                if (id == IDC_RAIL_L2R && code == BN_CLICKED) {
                    std::wstring chosen;
                    int sel = ListView_GetNextItem(h_l_list_, -1, LVNI_SELECTED);
                    if (sel >= 0 && sel < static_cast<int>(left_items_.size()) && left_items_[sel].is_dir) {
                        chosen = left_items_[sel].full_path;
                    } else {
                        chosen = get_window_text_str(h_l_path_);
                    }
                    if (!chosen.empty()) {
                        navigate_target(chosen);
                        set_status(S10n.status_sent_to_target);
                    }
                    return 0;
                }
                if (id == IDC_RAIL_R2L && code == BN_CLICKED) {
                    std::wstring chosen;
                    int sel = ListView_GetNextItem(h_r_list_, -1, LVNI_SELECTED);
                    if (sel >= 0 && sel < static_cast<int>(right_items_.size()) && right_items_[sel].is_dir) {
                        chosen = right_items_[sel].full_path;
                    } else {
                        chosen = get_window_text_str(h_r_path_);
                    }
                    if (!chosen.empty()) {
                        navigate_source(chosen);
                        set_status(S10n.status_sent_to_source);
                    }
                    return 0;
                }

                // Path Edit focus & commit
                if (id == IDC_L_PATH && code == EN_SETFOCUS) { active_pane_ = 0; InvalidateRect(hwnd, nullptr, FALSE); }
                if (id == IDC_R_PATH && code == EN_SETFOCUS) { active_pane_ = 1; InvalidateRect(hwnd, nullptr, FALSE); }
                if (id == IDC_L_PATH && code == EN_KILLFOCUS) {
                    std::wstring p = trim_ws(get_window_text_str(h_l_path_));
                    if (!p.empty() && !is_same_path(p, source_dir_) && fs::is_directory(p)) {
                        navigate_source(p);
                    }
                    return 0;
                }
                if (id == IDC_R_PATH && code == EN_KILLFOCUS) {
                    std::wstring p = trim_ws(get_window_text_str(h_r_path_));
                    if (!p.empty() && !is_same_path(p, target_dir_) && fs::is_directory(p)) {
                        navigate_target(p);
                    }
                    return 0;
                }
                break;
            }

            case WM_ACTIVATE:
                if (LOWORD(wp) == WA_INACTIVE) {
                    hover_tooltip_.cancel_and_hide();
                }
                break;

            case WM_KEYDOWN: {
                HWND f = GetFocus();
                if (wp == VK_BACK && (f == h_l_list_ || f == h_r_list_)) {
                    if (f == h_l_list_) {
                        std::wstring p = parent_dir_of(get_window_text_str(h_l_path_));
                        if (!p.empty()) navigate_source(p);
                    } else {
                        std::wstring p = parent_dir_of(get_window_text_str(h_r_path_));
                        if (!p.empty()) navigate_target(p);
                    }
                    return 0;
                }
                if (wp == VK_RETURN && f == h_l_path_) {
                    navigate_source(get_window_text_str(h_l_path_));
                    return 0;
                }
                if (wp == VK_RETURN && f == h_r_path_) {
                    navigate_target(get_window_text_str(h_r_path_));
                    return 0;
                }
                break;
            }

            case WM_DROPFILES: {
                HDROP hDrop = reinterpret_cast<HDROP>(wp);
                POINT pt{};
                DragQueryPoint(hDrop, &pt);
                RECT crc{};
                GetClientRect(hwnd, &crc);
                bool drop_right = (pt.x > crc.right / 2);

                wchar_t buf[MAX_PATH * 2]{};
                if (DragQueryFileW(hDrop, 0, buf, static_cast<UINT>(std::size(buf))) > 0) {
                    std::error_code ec;
                    fs::path p(buf);
                    std::wstring dir = fs::is_directory(p, ec) ? p.wstring() : p.parent_path().wstring();
                    if (!drop_right) {
                        navigate_source(dir);
                        if (!fs::is_directory(p, ec)) {
                            pick_extension_from_left_selection();
                        }
                    } else {
                        navigate_target(dir);
                    }
                }
                DragFinish(hDrop);
                return 0;
            }

            case WM_APP_SCAN_DONE:
                on_scan_done(reinterpret_cast<ScanDoneMsg*>(lp));
                return 0;

            case WM_APP_GATHER_PROG: {
                std::unique_ptr<GatherProgMsg> pm(reinterpret_cast<GatherProgMsg*>(lp));
                if (pm) {
                    progress_pct_ = pm->percent;
                    set_status(pm->text);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }

            case WM_APP_GATHER_DONE:
                on_gather_done(reinterpret_cast<GatherDoneMsg*>(lp));
                return 0;

            case WM_CLOSE:
                cancel_flag_ = true;
                if (worker_thread_.joinable()) worker_thread_.join();
                DestroyWindow(hwnd);
                return 0;

            case WM_DESTROY:
                hover_tooltip_.destroy();
                if (font_ui_) DeleteObject(font_ui_);
                if (font_bold_) DeleteObject(font_bold_);
                if (font_title_) DeleteObject(font_title_);
                if (font_small_) DeleteObject(font_small_);
                if (brush_bg_) DeleteObject(brush_bg_);
                if (icon_app_) DestroyIcon(icon_app_);
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

int run_gui_window(HINSTANCE hinst, const LaunchArgs& args) {
    MainWindow app(hinst, args);
    return app.run(SW_SHOWNORMAL);
}

} // namespace fg::gui
