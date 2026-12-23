// main/app_remote.c -- short-video remote: the device pairs as a BLE keyboard+mouse,
// UP = previous video, DOWN = next video, OK = switch mode (swipe / wheel / arrow keys).
#include "app.h"
#include "ble_hid.h"
#include "hid_gesture.h"
#include "ui_theme.h"

#include "bsp_display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"

static const char *TAG = "app_remote";
static const char *DEVICE_NAME = "Folo Remote";

#define UI_TICK_MS       100
#define FLASH_US         (150 * 1000)
#define ACTION_QUEUE_LEN 4
#define WORKER_STOP_MS   1000
#define ACTION_QUIT      0xFF    // queue item that ends the worker

// Screen objects, valid between enter() and exit().
static lv_obj_t *s_scr;
static lv_obj_t *s_dot;
static lv_obj_t *s_status;
static lv_obj_t *s_card_prev;
static lv_obj_t *s_card_next;
static lv_obj_t *s_mode;
static lv_timer_t *s_timer;
static int64_t s_flash_until_us;

// Gesture worker: sends HID reports with delays so the input task never blocks.
static QueueHandle_t s_actions;
static SemaphoreHandle_t s_worker_done;
static TaskHandle_t s_worker;
static volatile remote_mode_t s_mode_value = REMOTE_MODE_SWIPE;

static void worker_task(void *arg)
{
    (void)arg;
    static hid_step_t steps[HID_GESTURE_MAX_STEPS];
    uint8_t item;
    for (;;) {
        if (xQueueReceive(s_actions, &item, portMAX_DELAY) != pdTRUE) continue;
        if (item == ACTION_QUIT) break;

        // Turn the action into reports for the current mode and send them in order.
        size_t n = hid_gesture_build(s_mode_value, (remote_action_t)item, steps, HID_GESTURE_MAX_STEPS);
        for (size_t i = 0; i < n; i++) {
            esp_err_t err = ble_hid_send(steps[i].report_id, steps[i].data, steps[i].len);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "send failed at step %u: %s", (unsigned)i, esp_err_to_name(err));
                break;
            }
            if (steps[i].delay_ms) vTaskDelay(pdMS_TO_TICKS(steps[i].delay_ms));
        }
    }
    xSemaphoreGive(s_worker_done);
    vTaskDelete(NULL);
}

// Status line text and dot color for each BLE state.
static void show_state(void)
{
    uint32_t color = UI_WARN;
    switch (ble_hid_state()) {
    case BLE_HID_OFF:
    case BLE_HID_STARTING:
        lv_label_set_text(s_status, "Starting Bluetooth...");
        break;
    case BLE_HID_ADVERTISING:
        lv_label_set_text_fmt(s_status, "Pair \"%s\" on phone", DEVICE_NAME);
        break;
    case BLE_HID_CONNECTED:
        lv_label_set_text(s_status, "Pairing...");
        break;
    case BLE_HID_READY:
        lv_label_set_text(s_status, "Connected");
        color = UI_OK;
        break;
    case BLE_HID_FAILED:
    default:
        lv_label_set_text_fmt(s_status, "Bluetooth error %d", ble_hid_last_error());
        color = UI_ERR;
        break;
    }
    lv_obj_set_style_bg_color(s_dot, lv_color_hex(color), 0);
}

// LVGL timer: refresh the status and end the arrow flash.
static void ui_tick(lv_timer_t *timer)
{
    (void)timer;
    show_state();
    if (s_flash_until_us && esp_timer_get_time() >= s_flash_until_us) {
        s_flash_until_us = 0;
        lv_obj_set_style_bg_color(s_card_prev, lv_color_hex(UI_CARD), 0);
        lv_obj_set_style_bg_color(s_card_next, lv_color_hex(UI_CARD), 0);
    }
}

static void show_mode(void)
{
    lv_label_set_text_fmt(s_mode, "Mode: %s", remote_mode_name(s_mode_value));
}

// Big arrow card: icon on the left, label on the right.
static lv_obj_t *arrow_card(int y, const char *icon, const char *text)
{
    lv_obj_t *card = ui_card_create(s_scr, 30, y, 180, 64, UI_CARD);
    lv_obj_t *ic = lv_label_create(card);
    lv_obj_set_style_text_font(ic, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(ic, lv_color_hex(UI_TEXT), 0);
    lv_label_set_text(ic, icon);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 22, 0);
    lv_obj_t *t = lv_label_create(card);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(UI_TEXT), 0);
    lv_label_set_text(t, text);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 62, 0);
    return card;
}

static void remote_enter(void)
{
    s_scr = ui_screen_create("Video Remote");

    // Connection status pill.
    lv_obj_t *pill = ui_card_create(s_scr, 20, 46, 200, 32, UI_CARD);
    lv_obj_set_style_radius(pill, 16, 0);
    s_dot = lv_obj_create(pill);
    lv_obj_remove_flag(s_dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_dot, 10, 10);
    lv_obj_set_style_radius(s_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_dot, 0, 0);
    lv_obj_align(s_dot, LV_ALIGN_LEFT_MID, 12, 0);
    s_status = lv_label_create(pill);
    lv_obj_set_style_text_font(s_status, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_status, lv_color_hex(UI_TEXT), 0);
    lv_obj_align(s_status, LV_ALIGN_LEFT_MID, 30, 0);

    s_card_prev = arrow_card(92, LV_SYMBOL_UP, "Previous");
    s_card_next = arrow_card(166, LV_SYMBOL_DOWN, "Next");

    s_mode = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_mode, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_mode, lv_color_hex(UI_PINK), 0);
    lv_obj_align(s_mode, LV_ALIGN_TOP_MID, 0, 244);

    lv_obj_t *hint = lv_label_create(s_scr);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(UI_MUTED), 0);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hint, "OK: mode   Hold OK: home");
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 268);

    show_state();
    show_mode();
    s_timer = lv_timer_create(ui_tick, UI_TICK_MS, NULL);
    lv_screen_load(s_scr);
}

static esp_err_t remote_start(void)
{
    s_actions = xQueueCreate(ACTION_QUEUE_LEN, sizeof(uint8_t));
    s_worker_done = xSemaphoreCreateBinary();
    if (!s_actions || !s_worker_done ||
        xTaskCreate(worker_task, "remote_hid", 3072, NULL, 6, &s_worker) != pdPASS) {
        s_worker = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ble_hid_start(DEVICE_NAME);
}

static esp_err_t remote_stop(void)
{
    // End the worker first so nothing sends while the host goes down.
    if (s_worker) {
        const uint8_t quit = ACTION_QUIT;
        xQueueReset(s_actions);
        (void)xQueueSend(s_actions, &quit, portMAX_DELAY);
        if (xSemaphoreTake(s_worker_done, pdMS_TO_TICKS(WORKER_STOP_MS)) != pdTRUE) {
            ESP_LOGE(TAG, "worker did not stop");
            return ESP_ERR_TIMEOUT;
        }
        s_worker = NULL;
    }
    if (s_actions) {
        vQueueDelete(s_actions);
        s_actions = NULL;
    }
    if (s_worker_done) {
        vSemaphoreDelete(s_worker_done);
        s_worker_done = NULL;
    }
    return ble_hid_stop();
}

static void remote_exit(void)
{
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    if (s_scr) {
        lv_obj_delete(s_scr);
        s_scr = NULL;
    }
    s_flash_until_us = 0;
}

// Light up the card that matches the action.
static void flash(lv_obj_t *card)
{
    if (!bsp_lvgl_lock(100)) return;
    lv_obj_set_style_bg_color(card, lv_color_hex(UI_PINK), 0);
    s_flash_until_us = esp_timer_get_time() + FLASH_US;
    bsp_lvgl_unlock();
}

static void remote_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    // UP/DOWN react on press for low latency.
    if (ev == BSP_BTN_PRESS && (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN)) {
        const bool next = btn == BSP_BTN_DOWN;
        flash(next ? s_card_next : s_card_prev);
        if (ble_hid_state() != BLE_HID_READY || !s_actions) return;
        const uint8_t action = next ? REMOTE_ACT_NEXT : REMOTE_ACT_PREV;
        (void)xQueueSend(s_actions, &action, 0);
        return;
    }

    // OK click cycles the mode.
    if (ev == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
        s_mode_value = remote_mode_next(s_mode_value);
        if (!bsp_lvgl_lock(100)) return;
        show_mode();
        bsp_lvgl_unlock();
    }
}

const app_t APP_REMOTE = {
    .name = "Video Remote",
    .subtitle = "Douyin / TikTok via BLE",
    .icon = LV_SYMBOL_BLUETOOTH,
    .uses_ble = true,
    .enter = remote_enter,
    .start = remote_start,
    .key = remote_key,
    .stop = remote_stop,
    .exit = remote_exit,
};
