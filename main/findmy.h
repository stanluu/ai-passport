// main/findmy.h -- background Find My beacon on NimBLE.
// It shares the radio with apps that use BLE: the launcher stops it before such an
// app starts and starts it again after the app stops. Call start/stop from one task.
#pragma once

#include "esp_err.h"
#include <stdint.h>

typedef enum {
    FINDMY_OFF = 0,
    FINDMY_NO_KEY,      // key partition empty: flash PREFIX_keyfile first
    FINDMY_STARTING,
    FINDMY_BEACONING,
    FINDMY_FAILED,
} findmy_state_t;

// Flash offset of the key partition (see partitions.csv), for the screen hint.
#define FINDMY_KEY_FLASH_OFFSET 0x7F0000

// Read the key and start beaconing. Returns ESP_ERR_NOT_FOUND without a key.
esp_err_t findmy_start(void);

// Stop beaconing and free NimBLE.
esp_err_t findmy_stop(void);

findmy_state_t findmy_state(void);

// Beacon address (MSB first, for display). Valid once a key was loaded.
void findmy_address(uint8_t addr_msb_first[6]);
