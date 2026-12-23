// tests/test_findmy_adv.c -- host tests for main/findmy_adv.c.
#include "findmy_adv.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

int main(void)
{
    // Keyfile with one key 0x81, 0x02, 0x03 ... 0x1C (first byte has its top bit set).
    uint8_t file[1 + FINDMY_KEY_LEN];
    file[0] = 1;
    for (int i = 0; i < FINDMY_KEY_LEN; i++) file[1 + i] = (uint8_t)(i + 1);
    file[1] = 0x81;

    uint8_t key[FINDMY_KEY_LEN];
    CHECK(findmy_key_from_file(file, sizeof(file), key));
    CHECK(key[0] == 0x81 && key[27] == 28);

    uint8_t addr[6], adv[FINDMY_ADV_LEN];
    findmy_build(key, addr, adv);

    // Address MSB = key[0] | 0xC0, stored last (little-endian).
    CHECK(addr[5] == 0xC1);
    CHECK(addr[4] == 0x02 && addr[0] == 0x06);

    // Apple offline finding header.
    CHECK(adv[0] == 0x1E && adv[1] == 0xFF && adv[2] == 0x4C && adv[3] == 0x00);
    CHECK(adv[4] == 0x12 && adv[5] == 0x19 && adv[6] == 0x00);
    // Key bytes 6..27 follow, then the two top bits of key[0].
    CHECK(adv[7] == 7 && adv[28] == 28);
    CHECK(adv[29] == 0x02);
    CHECK(adv[30] == 0x00);

    // Erased, empty and short files are rejected.
    file[0] = 0xFF;
    CHECK(!findmy_key_from_file(file, sizeof(file), key));
    file[0] = 0;
    CHECK(!findmy_key_from_file(file, sizeof(file), key));
    file[0] = 1;
    CHECK(!findmy_key_from_file(file, FINDMY_KEY_LEN, key));
    CHECK(!findmy_key_from_file(NULL, sizeof(file), key));

    puts("test_findmy_adv: PASS");
    return 0;
}
