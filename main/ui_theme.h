// main/ui_theme.h -- shared look of the Remote Hub screens (dark theme + status bar).
// All functions must be called with bsp_lvgl_lock() held.
#pragma once

#include "lvgl.h"

#define UI_BG       0x0F172A   // page background (slate 900)
#define UI_CARD     0x1E293B   // card background (slate 800)
#define UI_CARD_HI  0x2563EB   // selected card / accent (blue 600)
#define UI_TEXT     0xF1F5F9   // main text
#define UI_MUTED    0x94A3B8   // secondary text
#define UI_OK       0x22C55E   // connected
#define UI_WARN     0xF59E0B   // waiting
#define UI_ERR      0xEF4444   // failed
#define UI_PINK     0xFE2C55   // Douyin accent

// Screen with a title on the left and the battery level on the top right.
// The battery timer is deleted together with the screen.
lv_obj_t *ui_screen_create(const char *title);

// Rounded card at (x, y) of size w x h.
lv_obj_t *ui_card_create(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color);
