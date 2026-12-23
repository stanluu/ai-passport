// main/hid_gesture.h -- turn one remote action into a sequence of HID input reports.
// Pure C, no ESP-IDF/LVGL, so it is covered by host tests (tests/test_hid_gesture.c).
#pragma once

#include <stddef.h>
#include <stdint.h>

// HID report IDs; they must match the report map in ble_hid.c.
#define HID_REPORT_ID_KEYBOARD 1
#define HID_REPORT_ID_MOUSE    2
#define HID_REPORT_ID_TOUCH    3

// Keyboard report: modifiers, reserved, 6 key codes.
#define HID_KEYBOARD_REPORT_LEN 8
// Mouse report: buttons, dx, dy, wheel.
#define HID_MOUSE_REPORT_LEN 4
// Touch report: flags (bit0 tip switch, bit1 in range), X uint16 LE, Y uint16 LE.
#define HID_TOUCH_REPORT_LEN 5
// Touch coordinates run 0..HID_TOUCH_MAX on both axes, mapped to the whole screen.
#define HID_TOUCH_MAX 10000

// HID usage codes for the arrow keys (Keyboard/Keypad page).
#define HID_KEY_DOWN_ARROW 0x51
#define HID_KEY_UP_ARROW   0x52

// How the remote talks to the phone.
typedef enum {
    REMOTE_MODE_SWIPE = 0,   // mouse drag = finger swipe on the touch screen
    REMOTE_MODE_TOUCH,       // touch screen finger swipe, no pointer shown (Android)
    REMOTE_MODE_WHEEL,       // mouse wheel scroll
    REMOTE_MODE_KEYS,        // keyboard up/down arrow keys
    REMOTE_MODE_COUNT,
} remote_mode_t;

typedef enum {
    REMOTE_ACT_NEXT = 0,     // next video: finger swipes up
    REMOTE_ACT_PREV,         // previous video: finger swipes down
} remote_action_t;

// One report to send, then wait delay_ms before the next one.
typedef struct {
    uint8_t report_id;
    uint8_t len;
    uint8_t data[HID_KEYBOARD_REPORT_LEN];
    uint16_t delay_ms;
} hid_step_t;

// Swipe shape: SWIPE_MOVE_STEPS reports of SWIPE_MOVE_DELTA counts each.
#define SWIPE_MOVE_STEPS 12
#define SWIPE_MOVE_DELTA 25

// Touch swipe: from TOUCH_Y_LOW to TOUCH_Y_HIGH (or back) at TOUCH_X in TOUCH_MOVE_STEPS steps.
#define TOUCH_X          5000
#define TOUCH_Y_LOW      3000
#define TOUCH_Y_HIGH     7000
#define TOUCH_MOVE_STEPS 10

// Upper bound of steps any gesture produces; size the caller's buffer with it.
#define HID_GESTURE_MAX_STEPS (2 + SWIPE_MOVE_STEPS * 2)

// Fill out[] with the reports for one action. Returns the number of steps,
// or 0 when the mode is invalid or cap is too small.
size_t hid_gesture_build(remote_mode_t mode, remote_action_t action,
                         hid_step_t *out, size_t cap);

// Next mode in the OK-button cycle.
remote_mode_t remote_mode_next(remote_mode_t mode);

// Short ASCII label for the screen.
const char *remote_mode_name(remote_mode_t mode);
