// main/findmy_adv.c -- see findmy_adv.h. Layout follows the macless-haystack ESP32 firmware.
#include "findmy_adv.h"

#include <string.h>

bool findmy_key_from_file(const uint8_t *buf, size_t len, uint8_t key[FINDMY_KEY_LEN])
{
    // First byte is the key count; an erased partition reads 0xFF.
    if (!buf || len < 1 + FINDMY_KEY_LEN || buf[0] == 0 || buf[0] == 0xFF) return false;
    memcpy(key, &buf[1], FINDMY_KEY_LEN);
    return true;
}

void findmy_build(const uint8_t key[FINDMY_KEY_LEN], uint8_t addr_le[6], uint8_t adv[FINDMY_ADV_LEN])
{
    // Address = first 6 key bytes, top two bits forced to 11 (static random address).
    // NimBLE stores addresses LSB first, so reverse the order.
    addr_le[5] = key[0] | 0xC0;
    for (int i = 1; i < 6; i++) addr_le[5 - i] = key[i];

    memset(adv, 0, FINDMY_ADV_LEN);
    adv[0] = 0x1E;                       // length 30
    adv[1] = 0xFF;                       // manufacturer specific data
    adv[2] = 0x4C;                       // company ID: Apple
    adv[3] = 0x00;
    adv[4] = 0x12;                       // offline finding type
    adv[5] = 0x19;                       // offline finding length
    adv[6] = 0x00;                       // status
    memcpy(&adv[7], &key[6], 22);        // remaining 22 key bytes
    adv[29] = key[0] >> 6;               // the two bits lost from the address
    adv[30] = 0x00;                      // hint
}
