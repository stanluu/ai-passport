// main/ble_hid.c -- BLE HID over GATT (HOGP) peripheral: keyboard (report 1), mouse (report 2), touch (report 3).
// Report 3 is a single-finger touch screen, so Android swipes without a pointer.
// The phone pairs with Just Works; bonds are kept in NVS so it reconnects by itself.
#include "ble_hid.h"
#include "hid_gesture.h"

#include "bsp_battery.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nvs_flash.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <string.h>

// Provided by NimBLE's NVS store; ESP-IDF headers do not declare it.
void ble_store_config_init(void);

static const char *TAG = "ble_hid";

#define BLE_STOP_TIMEOUT_MS   2000
#define BLE_APPEARANCE_HID    0x03C0    // Generic HID
// Preferred connection interval 15-30 ms (1.25 ms units) for quick gestures.
#define CONN_ITVL_MIN         12
#define CONN_ITVL_MAX         24
#define CONN_SUPERVISION_10MS 400

// Which attribute an access callback is serving.
enum {
    ATTR_REPORT_MAP = 1,
    ATTR_HID_INFO,
    ATTR_CONTROL_POINT,
    ATTR_PROTOCOL_MODE,
    ATTR_REPORT_KBD,
    ATTR_REPORT_MOUSE,
    ATTR_REF_KBD,
    ATTR_REF_MOUSE,
    ATTR_REPORT_TOUCH,
    ATTR_REF_TOUCH,
    ATTR_BATTERY,
    ATTR_PNP_ID,
    ATTR_MANUFACTURER,
};

// Report map: keyboard with report ID 1, mouse (3 buttons, X, Y, wheel) with report ID 2.
static const uint8_t REPORT_MAP[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,             // Usage Page (Desktop), Usage (Keyboard), Collection (App)
    0x85, HID_REPORT_ID_KEYBOARD,                   //   Report ID 1
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,             //   Usage Page (Keys), modifiers E0..E7
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08,
    0x81, 0x02,                                     //   Input: 8 modifier bits
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,             //   Input: reserved byte
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65,
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, //   Input: 6 key codes
    0xC0,                                           // End Collection
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,             // Usage Page (Desktop), Usage (Mouse), Collection (App)
    0x85, HID_REPORT_ID_MOUSE,                      //   Report ID 2
    0x09, 0x01, 0xA1, 0x00,                         //   Usage (Pointer), Collection (Physical)
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03,             //     Buttons 1..3
    0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02,                                     //     Input: 3 button bits
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01,             //     Input: 5 padding bits
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, //     X, Y, Wheel
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06,                                     //     Input: 3 relative bytes
    0xC0, 0xC0,                                     //   End Collection x2
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01,             // Usage Page (Digitizer), Usage (Touch Screen), Collection (App)
    0x85, HID_REPORT_ID_TOUCH,                      //   Report ID 3
    0x09, 0x22, 0xA1, 0x02,                         //   Usage (Finger), Collection (Logical)
    0x09, 0x42, 0x09, 0x32,                         //     Tip Switch, In Range
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02,
    0x81, 0x02,                                     //     Input: 2 bits
    0x95, 0x06, 0x81, 0x03,                         //     Input: 6 padding bits
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31,             //     X, Y
    0x15, 0x00, 0x26, HID_TOUCH_MAX & 0xFF, HID_TOUCH_MAX >> 8,
    0x75, 0x10, 0x95, 0x02, 0x81, 0x02,             //     Input: 2 absolute uint16
    0xC0, 0xC0,                                     //   End Collection x2
};

// bcdHID 1.11, country 0, flags: normally connectable.
static const uint8_t HID_INFO[] = { 0x11, 0x01, 0x00, 0x02 };
// Vendor ID source = USB, VID 0x303A (Espressif), PID 0x8001, version 1.0.
static const uint8_t PNP_ID[] = { 0x02, 0x3A, 0x30, 0x01, 0x80, 0x00, 0x01 };
static const char MANUFACTURER[] = "FoloToy";

static const uint8_t REF_KBD[] = { HID_REPORT_ID_KEYBOARD, 0x01 };   // input report
static const uint8_t REF_MOUSE[] = { HID_REPORT_ID_MOUSE, 0x01 };
static const uint8_t REF_TOUCH[] = { HID_REPORT_ID_TOUCH, 0x01 };

static uint8_t s_protocol_mode = 1;                     // report protocol
static uint8_t s_kbd_report[HID_KEYBOARD_REPORT_LEN];   // last sent values, for reads
static uint8_t s_mouse_report[HID_MOUSE_REPORT_LEN];
static uint8_t s_touch_report[HID_TOUCH_REPORT_LEN];

static uint16_t s_kbd_handle;
static uint16_t s_mouse_handle;
static uint16_t s_touch_handle;

static volatile ble_hid_state_t s_state;
static volatile int s_error;
static volatile uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static const char *s_name;
static uint8_t s_addr_type;
static volatile bool s_running;
static bool s_nvs_ready;
static bool s_initialized;
static bool s_stop_in_progress;
static bool s_host_done;
static SemaphoreHandle_t s_host_stopped;
static TaskHandle_t s_host_task;

static int gap_event(struct ble_gap_event *event, void *arg);

static void set_failed(int err)
{
    s_error = err;
    s_state = BLE_HID_FAILED;
}

// Copy a constant value into a read response.
static int append(struct ble_gatt_access_ctxt *ctxt, const void *data, size_t len)
{
    return os_mbuf_append(ctxt->om, data, len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static int attr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    const bool is_read = ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR ||
                         ctxt->op == BLE_GATT_ACCESS_OP_READ_DSC;

    switch ((int)(intptr_t)arg) {
    case ATTR_REPORT_MAP:   return append(ctxt, REPORT_MAP, sizeof(REPORT_MAP));
    case ATTR_HID_INFO:     return append(ctxt, HID_INFO, sizeof(HID_INFO));
    case ATTR_REPORT_KBD:   return append(ctxt, s_kbd_report, sizeof(s_kbd_report));
    case ATTR_REPORT_MOUSE: return append(ctxt, s_mouse_report, sizeof(s_mouse_report));
    case ATTR_REF_KBD:      return append(ctxt, REF_KBD, sizeof(REF_KBD));
    case ATTR_REF_MOUSE:    return append(ctxt, REF_MOUSE, sizeof(REF_MOUSE));
    case ATTR_REPORT_TOUCH: return append(ctxt, s_touch_report, sizeof(s_touch_report));
    case ATTR_REF_TOUCH:    return append(ctxt, REF_TOUCH, sizeof(REF_TOUCH));
    case ATTR_PNP_ID:       return append(ctxt, PNP_ID, sizeof(PNP_ID));
    case ATTR_MANUFACTURER: return append(ctxt, MANUFACTURER, strlen(MANUFACTURER));
    case ATTR_BATTERY: {
        int soc = bsp_battery_soc();
        uint8_t level = soc < 0 ? 100 : (uint8_t)soc;
        return append(ctxt, &level, 1);
    }
    case ATTR_PROTOCOL_MODE:
        if (is_read) return append(ctxt, &s_protocol_mode, 1);
        // Host switches boot/report protocol; remember it, reports stay the same.
        if (OS_MBUF_PKTLEN(ctxt->om) == 1) {
            (void)ble_hs_mbuf_to_flat(ctxt->om, &s_protocol_mode, 1, NULL);
        }
        return 0;
    case ATTR_CONTROL_POINT:
        // Suspend / exit suspend: nothing to do.
        return 0;
    default:
        return BLE_ATT_ERR_UNLIKELY;
    }
}

#define ARG(tag) ((void *)(intptr_t)(tag))

static const struct ble_gatt_svc_def GATT_SERVICES[] = {
    {
        // HID service
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0x1812),
        .characteristics = (struct ble_gatt_chr_def[]) {
            { .uuid = BLE_UUID16_DECLARE(0x2A4A), .access_cb = attr_access,
              .arg = ARG(ATTR_HID_INFO), .flags = BLE_GATT_CHR_F_READ },
            { .uuid = BLE_UUID16_DECLARE(0x2A4B), .access_cb = attr_access,
              .arg = ARG(ATTR_REPORT_MAP),
              .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC },
            { .uuid = BLE_UUID16_DECLARE(0x2A4C), .access_cb = attr_access,
              .arg = ARG(ATTR_CONTROL_POINT), .flags = BLE_GATT_CHR_F_WRITE_NO_RSP },
            { .uuid = BLE_UUID16_DECLARE(0x2A4E), .access_cb = attr_access,
              .arg = ARG(ATTR_PROTOCOL_MODE),
              .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP },
            {
                // Keyboard input report
                .uuid = BLE_UUID16_DECLARE(0x2A4D), .access_cb = attr_access,
                .arg = ARG(ATTR_REPORT_KBD), .val_handle = &s_kbd_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_NOTIFY,
                .descriptors = (struct ble_gatt_dsc_def[]) {
                    { .uuid = BLE_UUID16_DECLARE(0x2908), .att_flags = BLE_ATT_F_READ,
                      .access_cb = attr_access, .arg = ARG(ATTR_REF_KBD) },
                    { 0 },
                },
            },
            {
                // Mouse input report
                .uuid = BLE_UUID16_DECLARE(0x2A4D), .access_cb = attr_access,
                .arg = ARG(ATTR_REPORT_MOUSE), .val_handle = &s_mouse_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_NOTIFY,
                .descriptors = (struct ble_gatt_dsc_def[]) {
                    { .uuid = BLE_UUID16_DECLARE(0x2908), .att_flags = BLE_ATT_F_READ,
                      .access_cb = attr_access, .arg = ARG(ATTR_REF_MOUSE) },
                    { 0 },
                },
            },
            {
                // Touch screen input report
                .uuid = BLE_UUID16_DECLARE(0x2A4D), .access_cb = attr_access,
                .arg = ARG(ATTR_REPORT_TOUCH), .val_handle = &s_touch_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_NOTIFY,
                .descriptors = (struct ble_gatt_dsc_def[]) {
                    { .uuid = BLE_UUID16_DECLARE(0x2908), .att_flags = BLE_ATT_F_READ,
                      .access_cb = attr_access, .arg = ARG(ATTR_REF_TOUCH) },
                    { 0 },
                },
            },
            { 0 },
        },
    },
    {
        // Battery service
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0x180F),
        .characteristics = (struct ble_gatt_chr_def[]) {
            { .uuid = BLE_UUID16_DECLARE(0x2A19), .access_cb = attr_access,
              .arg = ARG(ATTR_BATTERY), .flags = BLE_GATT_CHR_F_READ },
            { 0 },
        },
    },
    {
        // Device information service
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(0x180A),
        .characteristics = (struct ble_gatt_chr_def[]) {
            { .uuid = BLE_UUID16_DECLARE(0x2A50), .access_cb = attr_access,
              .arg = ARG(ATTR_PNP_ID), .flags = BLE_GATT_CHR_F_READ },
            { .uuid = BLE_UUID16_DECLARE(0x2A29), .access_cb = attr_access,
              .arg = ARG(ATTR_MANUFACTURER), .flags = BLE_GATT_CHR_F_READ },
            { 0 },
        },
    },
    { 0 },
};

// Connectable advertising with the HID service UUID so phones list it as an input device.
static int advertise(void)
{
    static const ble_uuid16_t HID_UUID = BLE_UUID16_INIT(0x1812);
    struct ble_hs_adv_fields fields = { 0 };
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.appearance = BLE_APPEARANCE_HID;
    fields.appearance_is_present = 1;
    fields.uuids16 = &HID_UUID;
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;
    fields.name = (const uint8_t *)s_name;
    fields.name_len = strlen(s_name);
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) return rc;

    struct ble_gap_adv_params params = { 0 };
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (rc == 0) s_state = BLE_HID_ADVERTISING;
    return rc;
}

// Restart advertising after a disconnect or failed connect.
static void readvertise(void)
{
    if (!s_running) return;
    int rc = advertise();
    if (rc != 0) set_failed(rc);
}

// Ask for a short connection interval so a swipe arrives as one smooth motion.
static void request_fast_link(uint16_t conn)
{
    struct ble_gap_upd_params p = {
        .itvl_min = CONN_ITVL_MIN,
        .itvl_max = CONN_ITVL_MAX,
        .latency = 0,
        .supervision_timeout = CONN_SUPERVISION_10MS,
    };
    int rc = ble_gap_update_params(conn, &p);
    if (rc != 0) ESP_LOGW(TAG, "connection param update rc=%d", rc);
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            readvertise();
            break;
        }
        s_conn = event->connect.conn_handle;
        s_state = BLE_HID_CONNECTED;
        // Start pairing (or encryption with the stored bond) right away.
        (void)ble_gap_security_initiate(s_conn);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected, reason=%d", event->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        readvertise();
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.status == 0) {
            ESP_LOGI(TAG, "link encrypted, HID ready");
            s_state = BLE_HID_READY;
            request_fast_link(event->enc_change.conn_handle);
        } else {
            ESP_LOGW(TAG, "encryption failed, status=%d", event->enc_change.status);
        }
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        // The phone forgot us but we still hold its old bond: drop it and pair again.
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (s_conn == BLE_HS_CONN_HANDLE_NONE) readvertise();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        ESP_LOGI(TAG, "subscribe handle=%d notify=%d",
                 event->subscribe.attr_handle, event->subscribe.cur_notify);
        break;
    default:
        break;
    }
    return 0;
}

static void on_reset(int reason)
{
    s_conn = BLE_HS_CONN_HANDLE_NONE;
    set_failed(reason);
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) rc = ble_hs_id_infer_auto(0, &s_addr_type);
    if (rc == 0 && s_running) rc = advertise();
    if (rc != 0) set_failed(rc);
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    // This file owns the task: signal the stop, then wait to be deleted.
    xSemaphoreGive(s_host_stopped);
    for (;;) vTaskSuspend(NULL);
}

// Register GAP name/appearance and our GATT services.
static int register_services(void)
{
    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_gatts_count_cfg(GATT_SERVICES);
    if (rc == 0) rc = ble_gatts_add_svcs(GATT_SERVICES);
    if (rc == 0) rc = ble_svc_gap_device_name_set(s_name);
    if (rc == 0) rc = ble_svc_gap_device_appearance_set(BLE_APPEARANCE_HID);
    return rc;
}

esp_err_t ble_hid_start(const char *device_name)
{
    if (s_initialized) return ESP_ERR_INVALID_STATE;
    s_name = device_name;
    s_state = BLE_HID_STARTING;
    s_stop_in_progress = false;
    s_host_done = false;
    s_conn = BLE_HS_CONN_HANDLE_NONE;

    // NimBLE keeps bonds in NVS. Never erase the partition on failure.
    if (!s_nvs_ready) {
        esp_err_t nvs = nvs_flash_init();
        if (nvs != ESP_OK) {
            ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(nvs));
            set_failed(nvs);
            return nvs;
        }
        s_nvs_ready = true;
    }

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        set_failed(err);
        return err;
    }
    s_initialized = true;

    s_host_stopped = xSemaphoreCreateBinary();
    if (!s_host_stopped) {
        err = ESP_ERR_NO_MEM;
        goto failed;
    }

    int rc = register_services();
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT register failed: %d", rc);
        err = ESP_FAIL;
        goto failed;
    }

    // Just Works pairing with bonding; Secure Connections when the phone supports it.
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();

    s_running = true;
    if (xTaskCreatePinnedToCore(host_task, "nimble_host", NIMBLE_HS_STACK_SIZE,
                                NULL, configMAX_PRIORITIES - 4, &s_host_task,
                                NIMBLE_CORE) != pdPASS) {
        err = ESP_ERR_NO_MEM;
        goto failed;
    }
    return ESP_OK;

failed:
    // No host task yet, so ble_hid_stop() goes straight to deinit.
    s_running = false;
    if (ble_hid_stop() != ESP_OK) ESP_LOGE(TAG, "startup cleanup failed");
    set_failed(err);
    return err;
}

esp_err_t ble_hid_stop(void)
{
    s_running = false;
    if (!s_initialized) return ESP_OK;

    // Ask the host to stop once; it terminates the connection on its way out.
    if (s_host_task && !s_stop_in_progress) {
        (void)ble_gap_adv_stop();
        int rc = nimble_port_stop();
        if (rc != 0) {
            ESP_LOGE(TAG, "nimble_port_stop failed: %d", rc);
            set_failed(rc);
            return ESP_FAIL;
        }
        s_stop_in_progress = true;
    }

    // Wait until nimble_port_run() has returned.
    if (s_host_task && !s_host_done) {
        if (!s_host_stopped ||
            xSemaphoreTake(s_host_stopped, pdMS_TO_TICKS(BLE_STOP_TIMEOUT_MS)) != pdTRUE) {
            ESP_LOGE(TAG, "timed out waiting for NimBLE host");
            set_failed(ESP_ERR_TIMEOUT);
            return ESP_ERR_TIMEOUT;
        }
        s_host_done = true;
    }

    if (s_host_task) {
        vTaskDelete(s_host_task);
        s_host_task = NULL;
    }

    esp_err_t err = nimble_port_deinit();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_deinit failed: %s", esp_err_to_name(err));
        set_failed(err);
        return err;
    }
    s_initialized = false;
    s_stop_in_progress = false;
    s_host_done = false;
    s_conn = BLE_HS_CONN_HANDLE_NONE;
    if (s_host_stopped) {
        vSemaphoreDelete(s_host_stopped);
        s_host_stopped = NULL;
    }
    s_state = BLE_HID_OFF;
    return ESP_OK;
}

ble_hid_state_t ble_hid_state(void)
{
    return s_state;
}

int ble_hid_last_error(void)
{
    return s_error;
}

esp_err_t ble_hid_send(uint8_t report_id, const uint8_t *data, size_t len)
{
    const uint16_t conn = s_conn;
    if (s_state != BLE_HID_READY || conn == BLE_HS_CONN_HANDLE_NONE) {
        return ESP_ERR_INVALID_STATE;
    }

    // Pick the characteristic and remember the value for later reads.
    uint16_t handle;
    if (report_id == HID_REPORT_ID_KEYBOARD && len == sizeof(s_kbd_report)) {
        handle = s_kbd_handle;
        memcpy(s_kbd_report, data, len);
    } else if (report_id == HID_REPORT_ID_MOUSE && len == sizeof(s_mouse_report)) {
        handle = s_mouse_handle;
        memcpy(s_mouse_report, data, len);
    } else if (report_id == HID_REPORT_ID_TOUCH && len == sizeof(s_touch_report)) {
        handle = s_touch_handle;
        memcpy(s_touch_report, data, len);
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    if (!om) return ESP_ERR_NO_MEM;
    // notify_custom takes ownership of om, also on error.
    int rc = ble_gatts_notify_custom(conn, handle, om);
    return rc == 0 ? ESP_OK : ESP_FAIL;
}
