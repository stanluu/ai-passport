// main/findmy.c -- non-connectable Find My beacon: static random address + Apple
// offline-finding payload derived from the public key in the "findmy" partition.
#include "findmy.h"
#include "findmy_adv.h"

#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nvs_flash.h"
#include <string.h>

static const char *TAG = "findmy";

#define FINDMY_PARTITION_SUBTYPE 0x40   // custom data subtype, see partitions.csv
#define BEACON_ITVL              3200   // 2 s in 0.625 ms units
#define STOP_TIMEOUT_MS          2000

static volatile findmy_state_t s_state;
static uint8_t s_addr_le[6];
static uint8_t s_adv[FINDMY_ADV_LEN];
static bool s_initialized;
static bool s_stop_in_progress;
static bool s_host_done;
static SemaphoreHandle_t s_host_stopped;
static TaskHandle_t s_host_task;

// Read key 0 from the key partition and build address + payload.
static esp_err_t load_key(void)
{
    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)FINDMY_PARTITION_SUBTYPE, "findmy");
    if (!part) return ESP_ERR_NOT_FOUND;

    uint8_t buf[1 + FINDMY_KEY_LEN];
    esp_err_t err = esp_partition_read(part, 0, buf, sizeof(buf));
    if (err != ESP_OK) return err;

    uint8_t key[FINDMY_KEY_LEN];
    if (!findmy_key_from_file(buf, sizeof(buf), key)) return ESP_ERR_NOT_FOUND;
    findmy_build(key, s_addr_le, s_adv);
    return ESP_OK;
}

// Host is ready: set the key-derived address and start advertising.
static void on_sync(void)
{
    int rc = ble_hs_id_set_rnd(s_addr_le);
    if (rc == 0) rc = ble_gap_adv_set_data(s_adv, sizeof(s_adv));
    if (rc == 0) {
        struct ble_gap_adv_params p = { 0 };
        p.conn_mode = BLE_GAP_CONN_MODE_NON;
        p.disc_mode = BLE_GAP_DISC_MODE_NON;
        p.itvl_min = BEACON_ITVL;
        p.itvl_max = BEACON_ITVL;
        rc = ble_gap_adv_start(BLE_OWN_ADDR_RANDOM, NULL, BLE_HS_FOREVER, &p, NULL, NULL);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "beacon start failed: %d", rc);
        s_state = FINDMY_FAILED;
        return;
    }
    s_state = FINDMY_BEACONING;
    ESP_LOGI(TAG, "beaconing as %02X:%02X:%02X:%02X:%02X:%02X", s_addr_le[5], s_addr_le[4],
             s_addr_le[3], s_addr_le[2], s_addr_le[1], s_addr_le[0]);
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "host reset: %d", reason);
    s_state = FINDMY_FAILED;
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    xSemaphoreGive(s_host_stopped);
    for (;;) vTaskSuspend(NULL);
}

esp_err_t findmy_start(void)
{
    if (s_initialized) return ESP_OK;

    esp_err_t err = load_key();
    if (err != ESP_OK) {
        s_state = err == ESP_ERR_NOT_FOUND ? FINDMY_NO_KEY : FINDMY_FAILED;
        if (err == ESP_ERR_NOT_FOUND) ESP_LOGW(TAG, "no key in findmy partition");
        return err;
    }

    s_state = FINDMY_STARTING;
    s_stop_in_progress = false;
    s_host_done = false;
    // NimBLE needs NVS (bond store); never erase it here.
    err = nvs_flash_init();
    if (err == ESP_OK) err = nimble_port_init();
    if (err != ESP_OK) {
        s_state = FINDMY_FAILED;
        return err;
    }
    s_initialized = true;

    s_host_stopped = xSemaphoreCreateBinary();
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    if (!s_host_stopped ||
        xTaskCreatePinnedToCore(host_task, "findmy_host", NIMBLE_HS_STACK_SIZE, NULL,
                                configMAX_PRIORITIES - 4, &s_host_task, NIMBLE_CORE) != pdPASS) {
        s_host_task = NULL;
        (void)findmy_stop();
        s_state = FINDMY_FAILED;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t findmy_stop(void)
{
    if (!s_initialized) {
        if (s_state != FINDMY_NO_KEY) s_state = FINDMY_OFF;
        return ESP_OK;
    }

    // Stop the host once, then wait for nimble_port_run() to return.
    if (s_host_task && !s_stop_in_progress) {
        (void)ble_gap_adv_stop();
        int rc = nimble_port_stop();
        if (rc != 0) {
            ESP_LOGE(TAG, "nimble_port_stop failed: %d", rc);
            return ESP_FAIL;
        }
        s_stop_in_progress = true;
    }
    if (s_host_task && !s_host_done) {
        if (xSemaphoreTake(s_host_stopped, pdMS_TO_TICKS(STOP_TIMEOUT_MS)) != pdTRUE) {
            ESP_LOGE(TAG, "timed out waiting for NimBLE host");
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
        return err;
    }
    s_initialized = false;
    if (s_host_stopped) {
        vSemaphoreDelete(s_host_stopped);
        s_host_stopped = NULL;
    }
    s_state = FINDMY_OFF;
    return ESP_OK;
}

findmy_state_t findmy_state(void)
{
    return s_state;
}

void findmy_address(uint8_t addr_msb_first[6])
{
    for (int i = 0; i < 6; i++) addr_msb_first[i] = s_addr_le[5 - i];
}
