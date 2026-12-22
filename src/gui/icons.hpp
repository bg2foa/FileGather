#pragma once

#include "theme.hpp"

namespace fg::gui {

// Initialize / shutdown GDI+ once per process for crisp antialiased vector icons
bool init_graphics_runtime();
void shutdown_graphics_runtime();

// Draw a clean black/white/blue flat vector icon centered inside rc
void draw_vector_icon(HDC hdc, const RECT& rc, IconKind kind,
                      COLORREF stroke, COLORREF accent, COLORREF bg_fill, bool disabled, UINT dpi);

} // namespace fg::gui
