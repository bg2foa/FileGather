#include "icons.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>

namespace fg::gui {

namespace {

ULONG_PTR g_gdiplus_token = 0;

inline Gdiplus::Color ToGdipColor(COLORREF c) {
    return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
}

} // namespace

bool init_graphics_runtime() {
    if (g_gdiplus_token != 0) return true;
    Gdiplus::GdiplusStartupInput si;
    if (Gdiplus::GdiplusStartup(&g_gdiplus_token, &si, nullptr) != Gdiplus::Ok) {
        g_gdiplus_token = 0;
        return false;
    }
    return true;
}

void shutdown_graphics_runtime() {
    if (g_gdiplus_token != 0) {
        Gdiplus::GdiplusShutdown(g_gdiplus_token);
        g_gdiplus_token = 0;
    }
}

void draw_vector_icon(HDC hdc, const RECT& rc, IconKind kind,
                      COLORREF stroke, COLORREF accent, COLORREF bg_fill, bool disabled, UINT dpi) {
    if (!hdc || kind == IconKind::None) return;

    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 4 || h <= 4) return;

    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    const float icon_px = static_cast<float>(ScaleDpi(17, dpi));
    const float scale = std::min(icon_px, static_cast<float>(std::min(w, h) - 4));
    if (scale <= 2.0f) return;

    const float ox = rc.left + (w - scale) * 0.5f;
    const float oy = rc.top + (h - scale) * 0.5f;

    auto P = [&](float nx, float ny) -> Gdiplus::PointF {
        return Gdiplus::PointF(ox + nx * (scale / 16.0f), oy + ny * (scale / 16.0f));
    };
    auto R = [&](float nx, float ny, float nw, float nh) -> Gdiplus::RectF {
        float u = scale / 16.0f;
        return Gdiplus::RectF(ox + nx * u, oy + ny * u, nw * u, nh * u);
    };

    const float pen_w = std::max(1.25f, scale * (1.65f / 16.0f));
    Gdiplus::Color c_stroke = ToGdipColor(disabled ? RGB(168, 168, 176) : stroke);
    Gdiplus::Color c_accent = ToGdipColor(disabled ? RGB(175, 185, 205) : accent);
    Gdiplus::Color c_bg     = ToGdipColor(bg_fill);
    Gdiplus::Pen pen_s(c_stroke, pen_w);
    pen_s.SetStartCap(Gdiplus::LineCapRound);
    pen_s.SetEndCap(Gdiplus::LineCapRound);
    pen_s.SetLineJoin(Gdiplus::LineJoinRound);

    Gdiplus::Pen pen_a(c_accent, pen_w);
    pen_a.SetStartCap(Gdiplus::LineCapRound);
    pen_a.SetEndCap(Gdiplus::LineCapRound);
    pen_a.SetLineJoin(Gdiplus::LineJoinRound);

    Gdiplus::SolidBrush br_a(c_accent);
    Gdiplus::SolidBrush br_s(c_stroke);
    Gdiplus::SolidBrush br_bg(c_bg);

    auto draw_folder = [&](float x, float y, float fw, float fh, const Gdiplus::Pen& pen, bool fold_line = false) {
        Gdiplus::GraphicsPath path;
        path.AddLine(P(x, y + fh), P(x, y + 2.7f));
        path.AddLine(P(x, y + 2.7f), P(x, y + 1.2f));
        path.AddLine(P(x, y + 1.2f), P(x + 5.4f, y + 1.2f));
        path.AddLine(P(x + 5.4f, y + 1.2f), P(x + 7.0f, y + 3.2f));
        path.AddLine(P(x + 7.0f, y + 3.2f), P(x + fw, y + 3.2f));
        path.AddLine(P(x + fw, y + 3.2f), P(x + fw, y + fh));
        path.AddLine(P(x + fw, y + fh), P(x, y + fh));
        path.CloseFigure();
        g.DrawPath(&pen, &path);
        if (fold_line) {
            g.DrawLine(&pen, P(x + 0.2f, y + 4.8f), P(x + fw - 0.2f, y + 4.8f));
        }
    };

    auto draw_large_folder_with_badge_cutout = [&]() {
        // 统一加大文件夹轮廓（x=1.0..13.4, y=2.0..13.6）
        draw_folder(1.0f, 2.0f, 12.4f, 11.6f, pen_s, true);
        // 右下角干净圆形镂空区，使蓝色动作标识清晰叠加在文件夹右下角且不与黑线相撞
        g.FillEllipse(&br_bg, R(7.5f, 7.7f, 7.4f, 7.4f));
    };

    switch (kind) {
        case IconKind::Scan: {
            // Magnifying glass + blue center dot
            g.DrawEllipse(&pen_s, R(1.8f, 1.8f, 9.0f, 9.0f));
            g.DrawLine(&pen_s, P(9.6f, 9.6f), P(14.0f, 14.0f));
            g.FillEllipse(&br_a, R(5.1f, 5.1f, 2.4f, 2.4f));
            break;
        }
        case IconKind::FilterMatch: {
            // Funnel
            Gdiplus::PointF pts[6] = {
                P(2.0f, 2.8f), P(14.0f, 2.8f), P(9.6f, 8.2f),
                P(9.6f, 13.4f), P(6.4f, 11.8f), P(6.4f, 8.2f)
            };
            const Gdiplus::Pen& p = (stroke == Palette::Blue) ? pen_a : pen_s;
            g.DrawPolygon(&p, pts, 6);
            if (stroke == Palette::Blue) {
                g.FillPolygon(&br_a, pts, 6);
            }
            break;
        }
        case IconKind::PickExt: {
            // Crisp tag / ".E" badge
            Gdiplus::PointF pts[6] = {
                P(2.2f, 3.2f), P(9.8f, 3.2f), P(13.8f, 8.0f),
                P(9.8f, 12.8f), P(2.2f, 12.8f), P(2.2f, 3.2f)
            };
            g.DrawPolygon(&pen_s, pts, 6);
            g.FillEllipse(&br_a, R(4.4f, 6.7f, 2.6f, 2.6f));
            break;
        }
        case IconKind::Swap: {
            // Two opposing horizontal arrows
            g.DrawLine(&pen_s, P(2.0f, 5.2f), P(13.6f, 5.2f));
            g.DrawLine(&pen_a, P(10.6f, 2.6f), P(13.8f, 5.2f));
            g.DrawLine(&pen_a, P(13.8f, 5.2f), P(10.6f, 7.8f));

            g.DrawLine(&pen_s, P(14.0f, 10.8f), P(2.4f, 10.8f));
            g.DrawLine(&pen_a, P(5.4f, 8.2f), P(2.2f, 10.8f));
            g.DrawLine(&pen_a, P(2.2f, 10.8f), P(5.4f, 13.4f));
            break;
        }
        case IconKind::SameDir: {
            // Two equal horizontal bars with linked circles
            g.DrawLine(&pen_s, P(3.0f, 6.0f), P(13.0f, 6.0f));
            g.DrawLine(&pen_s, P(3.0f, 10.0f), P(13.0f, 10.0f));
            g.FillEllipse(&br_a, R(1.2f, 4.4f, 3.2f, 3.2f));
            g.FillEllipse(&br_a, R(11.6f, 8.4f, 3.2f, 3.2f));
            break;
        }
        case IconKind::NewFolder: {
            // 新建文件夹：统一大文件夹 + 右下角镂空叠加蓝色加号
            draw_large_folder_with_badge_cutout();
            g.DrawLine(&pen_a, P(9.1f, 11.6f), P(13.5f, 11.6f));
            g.DrawLine(&pen_a, P(11.3f, 9.4f), P(11.3f, 13.8f));
            break;
        }
        case IconKind::OpenFolder: {
            // 在 Windows 资源管理器中打开：与前两个完全统一的大文件夹 + 右下角镂空叠加蓝色外指箭头
            draw_large_folder_with_badge_cutout();
            g.DrawLine(&pen_a, P(9.3f, 13.2f), P(13.1f, 9.4f));
            g.DrawLine(&pen_a, P(10.5f, 9.4f), P(13.1f, 9.4f));
            g.DrawLine(&pen_a, P(13.1f, 9.4f), P(13.1f, 12.0f));
            break;
        }
        case IconKind::ExportLog: {
            // Document + downward arrow
            Gdiplus::PointF pts[5] = {
                P(3.0f, 1.8f), P(10.2f, 1.8f), P(13.0f, 4.6f),
                P(13.0f, 14.2f), P(3.0f, 14.2f)
            };
            g.DrawPolygon(&pen_s, pts, 5);
            g.DrawLine(&pen_s, P(10.2f, 1.8f), P(10.2f, 4.8f));
            g.DrawLine(&pen_s, P(10.2f, 4.8f), P(13.0f, 4.8f));
            g.DrawLine(&pen_a, P(8.0f, 6.8f), P(8.0f, 11.8f));
            g.DrawLine(&pen_a, P(5.8f, 9.8f), P(8.0f, 12.0f));
            g.DrawLine(&pen_a, P(8.0f, 12.0f), P(10.2f, 9.8f));
            break;
        }
        case IconKind::ResetClear: {
            // Crisp X
            g.DrawLine(&pen_s, P(3.8f, 3.8f), P(12.2f, 12.2f));
            g.DrawLine(&pen_a, P(12.2f, 3.8f), P(3.8f, 12.2f));
            break;
        }
        case IconKind::ArrowUp: {
            // 返回上一级：简洁向上箭头 + 底线
            g.DrawLine(&pen_s, P(8.0f, 12.2f), P(8.0f, 3.0f));
            g.DrawLine(&pen_a, P(4.4f, 6.6f),  P(8.0f, 3.0f));
            g.DrawLine(&pen_a, P(8.0f, 3.0f),  P(11.6f, 6.6f));
            g.DrawLine(&pen_s, P(3.4f, 13.6f), P(12.6f, 13.6f));
            break;
        }
        case IconKind::Refresh: {
            // Circular arrow
            g.DrawArc(&pen_s, R(2.5f, 2.5f, 11.0f, 11.0f), 35.0f, 295.0f);
            g.DrawLine(&pen_a, P(11.6f, 1.8f), P(13.8f, 4.6f));
            g.DrawLine(&pen_a, P(13.8f, 4.6f), P(10.4f, 5.8f));
            break;
        }
        case IconKind::BrowseFolder: {
            // 浏览文件夹：统一大文件夹 + 右下角镂空叠加蓝色放大镜
            draw_large_folder_with_badge_cutout();
            g.DrawEllipse(&pen_a, R(8.5f, 8.7f, 4.2f, 4.2f));
            g.DrawLine(&pen_a, P(12.2f, 12.4f), P(13.9f, 14.1f));
            break;
        }
        case IconKind::NavBack: {
            // 返回到：简洁左箭头
            g.DrawLine(&pen_s, P(13.2f, 8.0f), P(3.2f, 8.0f));
            g.DrawLine(&pen_a, P(7.0f, 4.2f),  P(3.0f, 8.0f));
            g.DrawLine(&pen_a, P(3.0f, 8.0f),  P(7.0f, 11.8f));
            break;
        }
        case IconKind::NavForward: {
            // 前进到：简洁右箭头
            g.DrawLine(&pen_s, P(2.8f, 8.0f),  P(12.8f, 8.0f));
            g.DrawLine(&pen_a, P(9.0f, 4.2f),  P(13.0f, 8.0f));
            g.DrawLine(&pen_a, P(13.0f, 8.0f), P(9.0f, 11.8f));
            break;
        }
        case IconKind::ArrowRight: {
            g.DrawLine(&pen_s, P(2.4f, 8.0f), P(13.2f, 8.0f));
            g.DrawLine(&pen_a, P(9.0f, 3.8f), P(13.6f, 8.0f));
            g.DrawLine(&pen_a, P(13.6f, 8.0f), P(9.0f, 12.2f));
            break;
        }
        case IconKind::ArrowLeft: {
            g.DrawLine(&pen_s, P(13.6f, 8.0f), P(2.8f, 8.0f));
            g.DrawLine(&pen_a, P(7.0f, 3.8f), P(2.4f, 8.0f));
            g.DrawLine(&pen_a, P(2.4f, 8.0f), P(7.0f, 12.2f));
            break;
        }
        default:
            break;
    }
}

} // namespace fg::gui
