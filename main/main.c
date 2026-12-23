// main/main.c -- Remote Hub: board init, app launcher and key dispatch.
//
// Keys:
//   Launcher  UP/DOWN click = move selection, OK click = open app
//   In app    OK long press = back to launcher, every other key goes to the app
#include "app.h"
#include "findmy.h"
#include "key_guard.h"
#include "launcher_nav.h"
#include "ui_theme.h"

#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"

static const char *TAG = "main";

// Installed apps, in launcher order.
static const app_t *const APPS[] = {
    &APP_REMOTE,
    &APP_FINDMY,
};
#define APP_COUNT (sizeof(APPS) / sizeof(APPS[0]))

#define INPUT_QUEUE_DEPTH 8
#define CARD_Y0 52
#define CARD_H  60
#define CARD_GAP 10
#define KEY_GUARD_MAX_US (10LL * 1000 * 1000)

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t event;
} input_event_t;

static lv_obj_t *s_home;
static lv_obj_t *s_cards[APP_COUNT];
static launcher_nav_t s_nav;
static QueueHandle_t s_input_queue;
static volatile bool s_input_ready;
static key_guard_t s_key_guard;

// Highlight the selected card.
static void home_refresh(void)
{
    for (size_t i = 0; i < APP_COUNT; i++) {
        const bool sel = i == s_nav.selected;
        lv_obj_set_style_bg_color(s_cards[i], lv_color_hex(sel ? UI_CARD_HI : UI_CARD), 0);
    }
}

// Build and load the launcher screen.
static void home_show(void)
{
    s_home = ui_screen_create("Remote Hub");

    for (size_t i = 0; i < APP_COUNT; i++) {
        const app_t *app = APPS[i];
        lv_obj_t *card = ui_card_create(s_home, 20, CARD_Y0 + (int)i * (CARD_H + CARD_GAP),
                                        200, CARD_H, UI_CARD);
        lv_obj_t *icon = lv_label_create(card);
        lv_obj_set_style_text_font(icon, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(UI_TEXT), 0);
        lv_label_set_text(icon, app->icon);
        lv_obj_align(icon, LV_ALIGN_LEFT_MID, 16, 0);

        lv_obj_t *name = lv_label_create(card);
        lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(name, lv_color_hex(UI_TEXT), 0);
        lv_label_set_text(name, app->name);
        lv_obj_align(name, LV_ALIGN_TOP_LEFT, 50, 12);

        lv_obj_t *sub = lv_label_create(card);
        lv_obj_set_style_text_font(sub, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(sub, lv_color_hex(UI_MUTED), 0);
        lv_label_set_text(sub, app->subtitle);
        lv_obj_align(sub, LV_ALIGN_TOP_LEFT, 50, 32);
        s_cards[i] = card;
    }

    lv_obj_t *hint = lv_label_create(s_home);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(UI_MUTED), 0);
    lv_label_set_text(hint, LV_SYMBOL_UP LV_SYMBOL_DOWN " select   OK open");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -28);

    home_refresh();
    lv_screen_load(s_home);
}

static nav_input_t to_nav_input(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) return NAV_IN_OK_LONG;
    if (ev != BSP_BTN_CLICK) return NAV_IN_OTHER;
    if (btn == BSP_BTN_UP) return NAV_IN_UP;
    if (btn == BSP_BTN_DOWN) return NAV_IN_DOWN;
    if (btn == BSP_BTN_OK) return NAV_IN_OK;
    return NAV_IN_OTHER;
}

static void open_app(const app_t *app)
{
    // Free the radio for apps that bring their own BLE stack.
    if (app->uses_ble) {
        esp_err_t stop = findmy_stop();
        if (stop != ESP_OK) {
            ESP_LOGE(TAG, "Find My stop failed: %s", esp_err_to_name(stop));
            launcher_nav_closed(&s_nav);
            return;
        }
    }
    if (!bsp_lvgl_lock(500)) return;
    // Load the app screen first, then drop the launcher that is no longer shown.
    app->enter();
    lv_obj_delete(s_home);
    s_home = NULL;
    bsp_lvgl_unlock();

    esp_err_t err = app->start ? app->start() : ESP_OK;
    if (err != ESP_OK) ESP_LOGE(TAG, "%s start failed: %s", app->name, esp_err_to_name(err));
}

static void close_app(const app_t *app)
{
    // Stop producers before the screen goes; stay in the app if that fails.
    esp_err_t err = app->stop ? app->stop() : ESP_OK;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s stop failed: %s", app->name, esp_err_to_name(err));
        return;
    }
    if (!bsp_lvgl_lock(500)) return;
    home_show();
    app->exit();
    launcher_nav_closed(&s_nav);
    bsp_lvgl_unlock();

    // Give the radio back to the beacon.
    if (app->uses_ble) (void)findmy_start();
}

static void process_input(const input_event_t *in)
{
    nav_input_t nav_in = to_nav_input(in->btn, in->event);
    // OK long press only matters inside an app.
    if (s_nav.active < 0 && nav_in == NAV_IN_OTHER) return;

    nav_result_t r = launcher_nav_handle(&s_nav, nav_in);
    switch (r.action) {
    case NAV_ACT_REFRESH:
        if (bsp_lvgl_lock(500)) {
            home_refresh();
            bsp_lvgl_unlock();
        }
        break;
    case NAV_ACT_OPEN:
        open_app(APPS[r.index]);
        break;
    case NAV_ACT_CLOSE:
        close_app(APPS[r.index]);
        break;
    case NAV_ACT_FORWARD:
        APPS[r.index]->key(in->btn, in->event);
        break;
    default:
        break;
    }
}

static void input_task(void *arg)
{
    (void)arg;
    input_event_t in;
    for (;;) {
        if (xQueueReceive(s_input_queue, &in, portMAX_DELAY) == pdTRUE) process_input(&in);
    }
}

// Runs on the shared esp_timer task: only enqueue.
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    // A key held through a deep-sleep wake must not trigger an action.
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) return;
    if (!s_input_ready || !s_input_queue) return;
    const input_event_t in = { .btn = btn, .event = ev };
    (void)xQueueSend(s_input_queue, &in, 0);
}

void app_main(void)
{
    ESP_LOGI(TAG, "Remote Hub start");
    if (esp_sleep_get_wakeup_causes() & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
    }

    bsp_i2c_init();
    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "display/LVGL init failed (MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }
    bsp_display_backlight(100);

    // Battery is optional: the status bar hides the level when it is missing.
    if (bsp_battery_init() != ESP_OK) ESP_LOGW(TAG, "battery gauge not found");

    launcher_nav_init(&s_nav, APP_COUNT);
    s_input_queue = xQueueCreate(INPUT_QUEUE_DEPTH, sizeof(input_event_t));
    if (!s_input_queue || xTaskCreate(input_task, "hub_input", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "input task create failed");
        return;
    }
    esp_err_t err = bsp_button_init(on_key, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "button init failed: %s", esp_err_to_name(err));
    } else if (s_key_guard.armed) {
        key_guard_sync_released(&s_key_guard, bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN);
    }

    if (bsp_lvgl_lock(1000)) {
        home_show();
        bsp_lvgl_unlock();
        s_input_ready = true;
    }

    // Find My beacon runs in the background; without a key it just stays off.
    (void)findmy_start();
}
