#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>

namespace fg::gui {

// Minimalist flat monochrome palette (Black & White primary, Blue accent, Red warning/error only)
struct Palette {
    static constexpr COLORREF Bg           = RGB(255, 255, 255); // Pure white canvas
    static constexpr COLORREF Surface      = RGB(247, 247, 248); // Toolbar / header / statusbar tint
    static constexpr COLORREF SurfaceHover = RGB(236, 236, 240); // Hover fill
    static constexpr COLORREF SurfacePress = RGB(224, 224, 230); // Pressed fill
    static constexpr COLORREF Border       = RGB(204, 204, 210); // Crisp 1px neutral border
    static constexpr COLORREF Divider      = RGB(226, 226, 231); // Subtle 1px separator line
    static constexpr COLORREF Dark         = RGB(18, 18, 22);    // Near-black primary text / icon stroke
    static constexpr COLORREF Text         = RGB(24, 24, 27);    // Body text
    static constexpr COLORREF Muted        = RGB(113, 113, 122); // Secondary hint text
    static constexpr COLORREF Blue         = RGB(37, 99, 235);   // Primary accent
    static constexpr COLORREF BlueHover    = RGB(29, 78, 216);   // Primary accent hover
    static constexpr COLORREF BlueSoft     = RGB(239, 246, 255); // Active panel / selected tint
    static constexpr COLORREF BlueBorder   = RGB(147, 197, 253); // Active panel border
    static constexpr COLORREF Red          = RGB(220, 38, 38);   // Error / warning / stop
    static constexpr COLORREF RedHover     = RGB(185, 28, 28);   // Stop hover
    static constexpr COLORREF RedSoft      = RGB(254, 242, 242); // Error banner / warning tint
};

inline int ScaleDpi(int px, UINT dpi) {
    return MulDiv(px, static_cast<int>(dpi ? dpi : 96u), 96);
}

inline RECT ScaleRect(int x, int y, int w, int h, UINT dpi) {
    return {ScaleDpi(x, dpi), ScaleDpi(y, dpi), ScaleDpi(x + w, dpi), ScaleDpi(y + h, dpi)};
}

inline void FillRectColor(HDC hdc, const RECT& rc, COLORREF color) {
    HBRUSH br = CreateSolidBrush(color);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}

inline void DrawBorderRect(HDC hdc, const RECT& rc, COLORREF color, int thickness = 1) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    HBRUSH br = CreateSolidBrush(color);
    RECT top{rc.left, rc.top, rc.right, rc.top + thickness};
    RECT bot{rc.left, rc.bottom - thickness, rc.right, rc.bottom};
    RECT lft{rc.left, rc.top, rc.left + thickness, rc.bottom};
    RECT rgt{rc.right - thickness, rc.top, rc.right, rc.bottom};
    FillRect(hdc, &top, br);
    FillRect(hdc, &bot, br);
    FillRect(hdc, &lft, br);
    FillRect(hdc, &rgt, br);
    DeleteObject(br);
}

enum class FlatBtnStyle {
    Primary,       // Solid flat Blue with white text (Start Gathering)
    OutlinePrimary,// White background, crisp 1px Blue border, Blue text (Gather Options button, About OK)
    DangerSolid,   // Solid flat Red with white text (Stop Gathering while running)
    Secondary,     // White background with crisp 1px border & black text
    Danger,        // White background with crisp Red border & Red text
    Ghost,         // Subtle flat button
    TextHover,     // Borderless 75% black text with subtle light-gray hover (About / Language, matching SSStorage 0.3.0)
};

enum class IconKind : int {
    None = 0,
    Scan,         // 扫描来源匹配文件
    FilterMatch,  // 仅显示匹配文件开关
    PickExt,      // 提取选中文件扩展名
    Swap,         // 互换来源与目标
    SameDir,      // 设为同源目录
    NewFolder,    // 新建文件夹
    OpenFolder,   // 在资源管理器中打开文件夹
    ExportLog,    // 导出归集日志
    ResetClear,   // 清空路径与状态
    ArrowUp,      // 返回上一级目录
    Refresh,      // 刷新目录
    BrowseFolder, // 浏览文件夹
    ArrowRight,   // 将左栏选中项设为目标目录
    ArrowLeft,    // 将右栏选中项设为来源目录
    NavBack,      // 返回到（历史后退）
    NavForward,   // 前进到（历史前进）
};

struct FlatButtonState {
    FlatBtnStyle style = FlatBtnStyle::Secondary;
    IconKind icon = IconKind::None;
    bool hovered = false;
    bool pressed = false;
    bool active = false; // Toggled-on state (e.g. FilterMatch active)
};

} // namespace fg::gui
