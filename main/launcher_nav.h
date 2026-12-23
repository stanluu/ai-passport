// main/launcher_nav.h -- launcher selection and app lifecycle state. Pure C, host-tested.
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    NAV_IN_UP = 0,      // UP click
    NAV_IN_DOWN,        // DOWN click
    NAV_IN_OK,          // OK click
    NAV_IN_OK_LONG,     // OK long press
    NAV_IN_OTHER,
} nav_input_t;

typedef enum {
    NAV_ACT_NONE = 0,   // ignore the input
    NAV_ACT_REFRESH,    // selection changed, redraw the launcher
    NAV_ACT_OPEN,       // open app `index`
    NAV_ACT_CLOSE,      // close app `index` and return to the launcher
    NAV_ACT_FORWARD,    // pass the raw key to app `index`
} nav_action_t;

typedef struct {
    size_t count;
    size_t selected;
    int active;         // running app index, -1 = launcher shown
} launcher_nav_t;

typedef struct {
    nav_action_t action;
    size_t index;
} nav_result_t;

void launcher_nav_init(launcher_nav_t *nav, size_t count);

// Decide what an input does. OPEN marks the app active; CLOSE does not:
// call launcher_nav_closed() once the app has really stopped.
nav_result_t launcher_nav_handle(launcher_nav_t *nav, nav_input_t in);

void launcher_nav_closed(launcher_nav_t *nav);
