// main/app_findmy.c -- status page for the background Find My beacon.
// The beacon itself is started and stopped by the launcher (main.c), not by this page.
#include "app.h"
#include "findmy.h"
#include "ui_theme.h"

#include "bsp_display.h"
#include "lvgl.h"

#define UI_TICK_MS 500

static lv_obj_t *s_scr;
static lv_obj_t *s_dot;
static lv_obj_t *s_state;
static lv_obj_t *s_detail;
static lv_timer_t *s_timer;

// Show the beacon state and the address or setup hint.
static void show_state(void)
{
    uint32_t color = UI_WARN;
    uint8_t a[6];

    switch (findmy_state()) {
    case FINDMY_BEACONING:
        color = UI_OK;
        lv_label_set_text(s_state, "Beaconing");
        findmy_address(a);
        lv_label_set_text_fmt(s_detail, "Address\n%02X:%02X:%02X:%02X:%02X:%02X\n\n"
                              "Nearby iPhones relay\nthe location to Apple.",
                              a[0], a[1], a[2], a[3], a[4], a[5]);
        break;
    case FINDMY_NO_KEY:
        lv_label_set_text(s_state, "No key");
        lv_label_set_text_fmt(s_detail, "Flash PREFIX_keyfile\nto 0x%06X with esptool.",
                              FINDMY_KEY_FLASH_OFFSET);
        break;
    case FINDMY_STARTING:
        lv_label_set_text(s_state, "Starting...");
        lv_label_set_text(s_detail, "");
        break;
    case FINDMY_FAILED:
        color = UI_ERR;
        lv_label_set_text(s_state, "Error");
        lv_label_set_text(s_detail, "Beacon failed to start.\nSee serial log.");
        break;
    case FINDMY_OFF:
    default:
        lv_label_set_text(s_state, "Off");
        lv_label_set_text(s_detail, "");
        break;
    }
    lv_obj_set_style_bg_color(s_dot, lv_color_hex(color), 0);
}

static void ui_tick(lv_timer_t *timer)
{
    (void)timer;
    show_state();
}

static void findmy_enter(void)
{
    s_scr = ui_screen_create("Find My");

    lv_obj_t *card = ui_card_create(s_scr, 20, 52, 200, 190, UI_CARD);
    s_dot = lv_obj_create(card);
    lv_obj_remove_flag(s_dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_dot, 12, 12);
    lv_obj_set_style_radius(s_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_dot, 0, 0);
    lv_obj_set_pos(s_dot, 18, 22);

    s_state = lv_label_create(card);
    lv_obj_set_style_text_font(s_state, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_state, lv_color_hex(UI_TEXT), 0);
    lv_obj_set_pos(s_state, 40, 15);

    s_detail = lv_label_create(card);
    lv_obj_set_width(s_detail, 172);
    lv_obj_set_style_text_font(s_detail, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_detail, lv_color_hex(UI_MUTED), 0);
    lv_obj_set_pos(s_detail, 18, 56);

    lv_obj_t *hint = lv_label_create(s_scr);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(UI_MUTED), 0);
    lv_label_set_text(hint, "Hold OK: home");
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 262);

    show_state();
    s_timer = lv_timer_create(ui_tick, UI_TICK_MS, NULL);
    lv_screen_load(s_scr);
}

static void findmy_exit(void)
{
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    if (s_scr) {
        lv_obj_delete(s_scr);
        s_scr = NULL;
    }
}

static void findmy_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    (void)btn;
    (void)ev;
}

const app_t APP_FINDMY = {
    .name = "Find My",
    .subtitle = "Apple network beacon",
    .icon = LV_SYMBOL_GPS,
    .enter = findmy_enter,
    .key = findmy_key,
    .exit = findmy_exit,
};
