// tests/test_launcher_nav.c -- host tests for main/launcher_nav.c.
#include "launcher_nav.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

int main(void)
{
    launcher_nav_t nav;
    launcher_nav_init(&nav, 3);
    CHECK(nav.active == -1 && nav.selected == 0);

    // Selection wraps both ways.
    nav_result_t r = launcher_nav_handle(&nav, NAV_IN_UP);
    CHECK(r.action == NAV_ACT_REFRESH && nav.selected == 2);
    r = launcher_nav_handle(&nav, NAV_IN_DOWN);
    CHECK(r.action == NAV_ACT_REFRESH && nav.selected == 0);

    // OK long press does nothing on the launcher.
    r = launcher_nav_handle(&nav, NAV_IN_OK_LONG);
    CHECK(r.action == NAV_ACT_NONE);

    // Open app 1; keys are forwarded, long press closes it.
    launcher_nav_handle(&nav, NAV_IN_DOWN);
    r = launcher_nav_handle(&nav, NAV_IN_OK);
    CHECK(r.action == NAV_ACT_OPEN && r.index == 1 && nav.active == 1);
    r = launcher_nav_handle(&nav, NAV_IN_UP);
    CHECK(r.action == NAV_ACT_FORWARD && r.index == 1 && nav.selected == 1);
    r = launcher_nav_handle(&nav, NAV_IN_OTHER);
    CHECK(r.action == NAV_ACT_FORWARD);
    r = launcher_nav_handle(&nav, NAV_IN_OK_LONG);
    CHECK(r.action == NAV_ACT_CLOSE && r.index == 1);
    // Still active until the app reports it stopped.
    CHECK(nav.active == 1);
    launcher_nav_closed(&nav);
    CHECK(nav.active == -1 && nav.selected == 1);

    // Single app: UP/DOWN stay on it.
    launcher_nav_init(&nav, 1);
    launcher_nav_handle(&nav, NAV_IN_DOWN);
    CHECK(nav.selected == 0);
    launcher_nav_handle(&nav, NAV_IN_UP);
    CHECK(nav.selected == 0);

    // Empty launcher ignores input.
    launcher_nav_init(&nav, 0);
    CHECK(launcher_nav_handle(&nav, NAV_IN_OK).action == NAV_ACT_NONE);

    puts("test_launcher_nav: PASS");
    return 0;
}
