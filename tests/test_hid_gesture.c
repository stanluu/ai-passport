// tests/test_hid_gesture.c -- host tests for main/hid_gesture.c.
#include "hid_gesture.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

static hid_step_t steps[HID_GESTURE_MAX_STEPS];

// Sum dy over steps where the left button is held / released.
static void sum_dy(size_t n, int *held, int *free_move)
{
    *held = 0;
    *free_move = 0;
    for (size_t i = 0; i < n; i++) {
        CHECK(steps[i].report_id == HID_REPORT_ID_MOUSE);
        CHECK(steps[i].len == HID_MOUSE_REPORT_LEN);
        int dy = (int8_t)steps[i].data[2];
        if (steps[i].data[0] & 1) *held += dy; else *free_move += dy;
    }
}

static void test_swipe(void)
{
    int held, free_move;
    size_t n = hid_gesture_build(REMOTE_MODE_SWIPE, REMOTE_ACT_NEXT, steps, HID_GESTURE_MAX_STEPS);
    CHECK(n > 3 && n <= HID_GESTURE_MAX_STEPS);
    // Starts with a press, the drag goes up, and the pointer ends where it began.
    CHECK(steps[0].data[0] == 1);
    sum_dy(n, &held, &free_move);
    CHECK(held == -SWIPE_MOVE_STEPS * SWIPE_MOVE_DELTA);
    CHECK(held + free_move == 0);
    // The release happens right after the drag.
    CHECK(steps[1 + SWIPE_MOVE_STEPS].data[0] == 0);

    n = hid_gesture_build(REMOTE_MODE_SWIPE, REMOTE_ACT_PREV, steps, HID_GESTURE_MAX_STEPS);
    sum_dy(n, &held, &free_move);
    CHECK(held == SWIPE_MOVE_STEPS * SWIPE_MOVE_DELTA);
    CHECK(held + free_move == 0);
    // Button released at the end.
    CHECK(steps[n - 1].data[0] == 0);
}

// Read the Y coordinate of a touch report.
static int touch_y(const hid_step_t *st)
{
    return st->data[3] | (st->data[4] << 8);
}

static void test_touch(void)
{
    size_t n = hid_gesture_build(REMOTE_MODE_TOUCH, REMOTE_ACT_NEXT, steps, HID_GESTURE_MAX_STEPS);
    CHECK(n == (size_t)TOUCH_MOVE_STEPS + 2);
    for (size_t i = 0; i < n; i++) {
        CHECK(steps[i].report_id == HID_REPORT_ID_TOUCH);
        CHECK(steps[i].len == HID_TOUCH_REPORT_LEN);
        CHECK((steps[i].data[1] | (steps[i].data[2] << 8)) == TOUCH_X);
        // Finger down on every step except the last.
        CHECK(steps[i].data[0] == (i + 1 < n ? 0x03 : 0x00));
        // Y only moves one way.
        if (i > 0) CHECK(touch_y(&steps[i]) <= touch_y(&steps[i - 1]));
    }
    // Next video: finger moves up from high to low Y.
    CHECK(touch_y(&steps[0]) == TOUCH_Y_HIGH);
    CHECK(touch_y(&steps[n - 1]) == TOUCH_Y_LOW);

    n = hid_gesture_build(REMOTE_MODE_TOUCH, REMOTE_ACT_PREV, steps, HID_GESTURE_MAX_STEPS);
    CHECK(touch_y(&steps[0]) == TOUCH_Y_LOW);
    CHECK(touch_y(&steps[n - 1]) == TOUCH_Y_HIGH);
    CHECK(TOUCH_Y_HIGH <= HID_TOUCH_MAX);
}

static void test_wheel(void)
{
    size_t n = hid_gesture_build(REMOTE_MODE_WHEEL, REMOTE_ACT_NEXT, steps, HID_GESTURE_MAX_STEPS);
    CHECK(n == 2);
    CHECK((int8_t)steps[0].data[3] == -1);
    CHECK(steps[1].data[3] == 0);
    n = hid_gesture_build(REMOTE_MODE_WHEEL, REMOTE_ACT_PREV, steps, HID_GESTURE_MAX_STEPS);
    CHECK((int8_t)steps[0].data[3] == 1);
}

static void test_keys(void)
{
    size_t n = hid_gesture_build(REMOTE_MODE_KEYS, REMOTE_ACT_NEXT, steps, HID_GESTURE_MAX_STEPS);
    CHECK(n == 2);
    CHECK(steps[0].report_id == HID_REPORT_ID_KEYBOARD);
    CHECK(steps[0].len == HID_KEYBOARD_REPORT_LEN);
    CHECK(steps[0].data[2] == HID_KEY_DOWN_ARROW);
    CHECK(steps[1].data[2] == 0);
    n = hid_gesture_build(REMOTE_MODE_KEYS, REMOTE_ACT_PREV, steps, HID_GESTURE_MAX_STEPS);
    CHECK(steps[0].data[2] == HID_KEY_UP_ARROW);
}

static void test_bad_input(void)
{
    CHECK(hid_gesture_build(REMOTE_MODE_COUNT, REMOTE_ACT_NEXT, steps, HID_GESTURE_MAX_STEPS) == 0);
    CHECK(hid_gesture_build(REMOTE_MODE_SWIPE, REMOTE_ACT_NEXT, steps, 2) == 0);
    CHECK(hid_gesture_build(REMOTE_MODE_SWIPE, REMOTE_ACT_NEXT, NULL, HID_GESTURE_MAX_STEPS) == 0);
}

static void test_mode_cycle(void)
{
    CHECK(remote_mode_next(REMOTE_MODE_SWIPE) == REMOTE_MODE_TOUCH);
    CHECK(remote_mode_next(REMOTE_MODE_TOUCH) == REMOTE_MODE_WHEEL);
    CHECK(remote_mode_next(REMOTE_MODE_WHEEL) == REMOTE_MODE_KEYS);
    CHECK(remote_mode_next(REMOTE_MODE_KEYS) == REMOTE_MODE_SWIPE);
}

int main(void)
{
    test_swipe();
    test_touch();
    test_wheel();
    test_keys();
    test_bad_input();
    test_mode_cycle();
    puts("test_hid_gesture: PASS");
    return 0;
}
