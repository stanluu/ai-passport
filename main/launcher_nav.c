// main/launcher_nav.c -- see launcher_nav.h.
#include "launcher_nav.h"

void launcher_nav_init(launcher_nav_t *nav, size_t count)
{
    nav->count = count;
    nav->selected = 0;
    nav->active = -1;
}

nav_result_t launcher_nav_handle(launcher_nav_t *nav, nav_input_t in)
{
    nav_result_t r = { NAV_ACT_NONE, nav->selected };

    // Inside an app: OK long press goes home, every other key belongs to the app.
    if (nav->active >= 0) {
        r.index = (size_t)nav->active;
        r.action = in == NAV_IN_OK_LONG ? NAV_ACT_CLOSE : NAV_ACT_FORWARD;
        return r;
    }

    if (nav->count == 0) return r;

    switch (in) {
    case NAV_IN_UP:
        // Wrap from the first app to the last.
        nav->selected = nav->selected == 0 ? nav->count - 1 : nav->selected - 1;
        r.action = NAV_ACT_REFRESH;
        break;
    case NAV_IN_DOWN:
        nav->selected = (nav->selected + 1) % nav->count;
        r.action = NAV_ACT_REFRESH;
        break;
    case NAV_IN_OK:
        nav->active = (int)nav->selected;
        r.action = NAV_ACT_OPEN;
        break;
    default:
        break;
    }
    r.index = nav->selected;
    return r;
}

void launcher_nav_closed(launcher_nav_t *nav)
{
    nav->active = -1;
}
