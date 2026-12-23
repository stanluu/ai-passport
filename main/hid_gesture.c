// main/hid_gesture.c -- remote action -> HID report sequence. See hid_gesture.h.
#include "hid_gesture.h"

#include <string.h>

// Append one mouse report.
static void mouse_step(hid_step_t *s, uint8_t buttons, int8_t dx, int8_t dy,
                       int8_t wheel, uint16_t delay_ms)
{
    memset(s, 0, sizeof(*s));
    s->report_id = HID_REPORT_ID_MOUSE;
    s->len = HID_MOUSE_REPORT_LEN;
    s->data[0] = buttons;
    s->data[1] = (uint8_t)dx;
    s->data[2] = (uint8_t)dy;
    s->data[3] = (uint8_t)wheel;
    s->delay_ms = delay_ms;
}

// Append one keyboard report holding a single key (0 = all keys up).
static void key_step(hid_step_t *s, uint8_t key, uint16_t delay_ms)
{
    memset(s, 0, sizeof(*s));
    s->report_id = HID_REPORT_ID_KEYBOARD;
    s->len = HID_KEYBOARD_REPORT_LEN;
    s->data[2] = key;
    s->delay_ms = delay_ms;
}

// Swipe: press left button, drag vertically, release, then move the pointer
// back without the button so repeated swipes do not walk it off the screen.
static size_t build_swipe(remote_action_t action, hid_step_t *out)
{
    // Next video = finger moves up = negative dy.
    const int8_t dy = action == REMOTE_ACT_NEXT ? -SWIPE_MOVE_DELTA : SWIPE_MOVE_DELTA;
    size_t n = 0;

    // Press at the current pointer position.
    mouse_step(&out[n++], 0x01, 0, 0, 0, 20);
    // Drag with the button held.
    for (int i = 0; i < SWIPE_MOVE_STEPS; i++) {
        mouse_step(&out[n++], 0x01, 0, dy, 0, 8);
    }
    // Release ends the touch.
    mouse_step(&out[n++], 0x00, 0, 0, 0, 30);
    // Return the pointer to where the swipe started.
    for (int i = 0; i < SWIPE_MOVE_STEPS; i++) {
        mouse_step(&out[n++], 0x00, 0, (int8_t)-dy, 0, 4);
    }
    return n;
}

size_t hid_gesture_build(remote_mode_t mode, remote_action_t action,
                         hid_step_t *out, size_t cap)
{
    if (!out || cap < HID_GESTURE_MAX_STEPS) return 0;

    switch (mode) {
    case REMOTE_MODE_SWIPE:
        return build_swipe(action, out);
    case REMOTE_MODE_WHEEL:
        // Wheel down (negative) scrolls to the next video.
        mouse_step(&out[0], 0, 0, 0, action == REMOTE_ACT_NEXT ? -1 : 1, 20);
        mouse_step(&out[1], 0, 0, 0, 0, 0);
        return 2;
    case REMOTE_MODE_KEYS:
        // Press the arrow key, then release all keys.
        key_step(&out[0], action == REMOTE_ACT_NEXT ? HID_KEY_DOWN_ARROW : HID_KEY_UP_ARROW, 30);
        key_step(&out[1], 0, 0);
        return 2;
    default:
        return 0;
    }
}

remote_mode_t remote_mode_next(remote_mode_t mode)
{
    return (remote_mode_t)(((int)mode + 1) % REMOTE_MODE_COUNT);
}

const char *remote_mode_name(remote_mode_t mode)
{
    switch (mode) {
    case REMOTE_MODE_SWIPE: return "SWIPE";
    case REMOTE_MODE_WHEEL: return "WHEEL";
    case REMOTE_MODE_KEYS:  return "ARROW KEYS";
    default:                return "?";
    }
}
