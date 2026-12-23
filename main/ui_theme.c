// main/ui_theme.c -- see ui_theme.h.
#include "ui_theme.h"

#include "bsp_battery.h"

#define BATTERY_REFRESH_MS 5000

// Show the battery percentage, or hide it when the gauge cannot be read.
static void battery_update(lv_obj_t *label)
{
    int soc = bsp_battery_soc();
    if (soc < 0) {
        lv_label_set_text(label, "");
        return;
    }
    const char *icon = soc > 80 ? LV_SYMBOL_BATTERY_FULL
                     : soc > 55 ? LV_SYMBOL_BATTERY_3
                     : soc > 30 ? LV_SYMBOL_BATTERY_2
                     : soc > 10 ? LV_SYMBOL_BATTERY_1
                                : LV_SYMBOL_BATTERY_EMPTY;
    lv_label_set_text_fmt(label, "%d%% %s", soc, icon);
    lv_obj_set_style_text_color(label, lv_color_hex(soc > 15 ? UI_MUTED : UI_ERR), 0);
}

// Runs inside the LVGL task, so no extra lock is needed.
static void battery_tick(lv_timer_t *timer)
{
    battery_update((lv_obj_t *)lv_timer_get_user_data(timer));
}

// Delete the battery timer before the screen goes away.
static void screen_deleted(lv_event_t *e)
{
    lv_timer_t *timer = (lv_timer_t *)lv_event_get_user_data(e);
    lv_timer_delete(timer);
}

lv_obj_t *ui_screen_create(const char *title)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    // Title, kept clear of the rounded screen corners.
    lv_obj_t *t = lv_label_create(scr);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(UI_TEXT), 0);
    lv_label_set_text(t, title);
    lv_obj_set_pos(t, 30, 16);

    // Battery level on the top right.
    lv_obj_t *bat = lv_label_create(scr);
    lv_obj_set_style_text_font(bat, &lv_font_montserrat_14, 0);
    lv_obj_align(bat, LV_ALIGN_TOP_RIGHT, -30, 16);
    battery_update(bat);

    lv_timer_t *timer = lv_timer_create(battery_tick, BATTERY_REFRESH_MS, bat);
    lv_obj_add_event_cb(scr, screen_deleted, LV_EVENT_DELETE, timer);
    return scr;
}

lv_obj_t *ui_card_create(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    return card;
}
