// main/findmy_adv.h -- build an OpenHaystack / Find My offline-finding beacon from a public key.
// Pure C, host-tested (tests/test_findmy_adv.c).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Advertisement key: 28-byte compressed P-224 public key (x coordinate).
#define FINDMY_KEY_LEN 28
// Full legacy advertising payload.
#define FINDMY_ADV_LEN 31

// Read key 0 from a Macless-Haystack PREFIX_keyfile: [count][key0 28 B][key1]...
// Returns false when the buffer holds no complete key.
bool findmy_key_from_file(const uint8_t *buf, size_t len, uint8_t key[FINDMY_KEY_LEN]);

// Fill the static random address and the advertising payload for this key.
// addr_le is in NimBLE (little-endian) byte order: addr_le[5] is the most significant byte.
void findmy_build(const uint8_t key[FINDMY_KEY_LEN], uint8_t addr_le[6], uint8_t adv[FINDMY_ADV_LEN]);
