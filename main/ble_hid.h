// main/ble_hid.h -- BLE HID peripheral (keyboard + mouse + touch screen) on NimBLE.
// Start/stop from one task (the app lifecycle). ble_hid_send() may be called
// from any task while the host runs.
#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

typedef enum {
    BLE_HID_OFF = 0,
    BLE_HID_STARTING,
    BLE_HID_ADVERTISING,    // waiting for a phone
    BLE_HID_CONNECTED,      // link up, not encrypted yet
    BLE_HID_READY,          // paired + encrypted, reports go through
    BLE_HID_FAILED,
} ble_hid_state_t;

// Init NVS + NimBLE, register HID/battery/device-info services, start advertising.
esp_err_t ble_hid_start(const char *device_name);

// Disconnect, stop the host and free NimBLE. Bonds stay in NVS.
esp_err_t ble_hid_stop(void);

ble_hid_state_t ble_hid_state(void);

// Last NimBLE/ESP error code, for the screen.
int ble_hid_last_error(void);

// Notify one input report. Returns ESP_ERR_INVALID_STATE when not READY.
esp_err_t ble_hid_send(uint8_t report_id, const uint8_t *data, size_t len);
