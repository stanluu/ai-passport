// main/app.h -- interface every Remote Hub app implements.
// Add an app: implement these hooks in main/app_<name>.c, then list it in APPS[] in main.c.
#pragma once

#include "bsp_button.h"
#include "esp_err.h"
#include <stdbool.h>

typedef struct {
    const char *name;        // launcher title (ASCII, Montserrat has no CJK glyphs)
    const char *subtitle;    // one-line description under the title
    const char *icon;        // LV_SYMBOL_* shown on the launcher card
    bool uses_ble;           // app owns the BLE radio: the Find My beacon pauses while it runs
    void (*enter)(void);     // LVGL lock held: create and load the app screen
    esp_err_t (*start)(void);// optional, no LVGL lock: start radios / worker tasks
    void (*key)(bsp_btn_t btn, bsp_btn_ev_t ev); // input task; take the LVGL lock yourself
    esp_err_t (*stop)(void); // optional, no LVGL lock: stop everything that touches the UI
    void (*exit)(void);      // LVGL lock held: delete the app screen
} app_t;

// Douyin / short-video remote (app_remote.c).
extern const app_t APP_REMOTE;

// Find My beacon status (app_findmy.c).
extern const app_t APP_FINDMY;
