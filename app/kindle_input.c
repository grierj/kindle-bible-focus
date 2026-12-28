#include "kindle_input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef KINDLE_BUILD
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <linux/input.h>

static int g_touch_fd = -1;
static int g_power_fd = -1;

int kindle_input_init(void) {
    g_power_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    g_touch_fd = open("/dev/input/event1", O_RDONLY | O_NONBLOCK);
    if (g_touch_fd < 0) {
        perror("open /dev/input/event1");
        return -1;
    }
    return 0;
}

void kindle_input_shutdown(void) {
    if (g_touch_fd >= 0) { close(g_touch_fd); g_touch_fd = -1; }
    if (g_power_fd >= 0) { close(g_power_fd); g_power_fd = -1; }
}

InputEvent kindle_input_wait(int timeout_ms) {
    InputEvent out = {EV_NONE, 0, 0};
    struct pollfd pfds[2];
    int nfds = 0;
    int touch_idx = -1, power_idx = -1;

    if (g_touch_fd >= 0) {
        touch_idx = nfds;
        pfds[nfds].fd = g_touch_fd;
        pfds[nfds].events = POLLIN;
        nfds++;
    }
    if (g_power_fd >= 0) {
        power_idx = nfds;
        pfds[nfds].fd = g_power_fd;
        pfds[nfds].events = POLLIN;
        nfds++;
    }

    int down = 0;
    int start_x = 0, start_y = 0;
    int cur_x = 0, cur_y = 0;
    int got_x = 0, got_y = 0;

    while (1) {
        int rc = poll(pfds, (nfds_t)nfds, timeout_ms);
        if (rc == 0) {
            out.type = EV_IDLE_SLEEP;
            return out;
        }
        if (rc < 0) {
            if (errno == EINTR) return out;
            continue;
        }

        if (power_idx >= 0 && (pfds[power_idx].revents & POLLIN)) {
            struct input_event ev;
            while (read(g_power_fd, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value == 0) {
                    out.type = EV_POWER_BUTTON;
                    return out;
                }
            }
        }

        if (touch_idx >= 0 && (pfds[touch_idx].revents & POLLIN)) {
            struct input_event ev;
            while (read(g_touch_fd, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type == EV_ABS) {
                    if (ev.code == ABS_MT_POSITION_X) { cur_x = ev.value; got_x = 1; }
                    else if (ev.code == ABS_MT_POSITION_Y) { cur_y = ev.value; got_y = 1; }
                    else if (ev.code == ABS_MT_TRACKING_ID) {
                        if (ev.value >= 0) {
                            down = 1;
                            got_x = got_y = 0;
                        } else {
                            /* Finger lifted! */
                            if (down) {
                                int dx = cur_x - start_x;
                                int dy = cur_y - start_y;
                                down = 0;
                                if (abs(dx) > 90 && abs(dx) > abs(dy) * 2) {
                                    out.type = (dx < 0) ? EV_SWIPE_LEFT : EV_SWIPE_RIGHT;
                                    out.x = cur_x;
                                    out.y = cur_y;
                                    return out;
                                } else {
                                    out.type = EV_TAP;
                                    out.x = cur_x;
                                    out.y = cur_y;
                                    return out;
                                }
                            }
                        }
                    }
                } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
                    if (ev.value == 1) { down = 1; }
                    else if (ev.value == 0 && down) {
                        int dx = cur_x - start_x;
                        int dy = cur_y - start_y;
                        down = 0;
                        if (abs(dx) > 90 && abs(dx) > abs(dy) * 2) {
                            out.type = (dx < 0) ? EV_SWIPE_LEFT : EV_SWIPE_RIGHT;
                        } else {
                            out.type = EV_TAP;
                        }
                        out.x = cur_x;
                        out.y = cur_y;
                        return out;
                    }
                } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                    if (down && got_x && got_y && start_x == 0 && start_y == 0) {
                        start_x = cur_x;
                        start_y = cur_y;
                    }
                }
            }
        }
    }
}

int kindle_get_battery(void) {
    FILE *f = fopen("/sys/class/power_supply/max77696-battery/capacity", "r");
    if (!f) return 100;
    int pct = 100;
    if (fscanf(f, "%d", &pct) != 1) pct = 100;
    fclose(f);
    return pct;
}

int kindle_get_frontlight(void) {
    FILE *f = fopen("/sys/class/backlight/max77696-bl/brightness", "r");
    if (!f) return 600;
    int v = 600;
    if (fscanf(f, "%d", &v) != 1) v = 600;
    fclose(f);
    return v;
}

void kindle_set_frontlight(int level) {
    if (level < 0) level = 0;
    if (level > 4095) level = 4095;
    FILE *f = fopen("/sys/class/backlight/max77696-bl/brightness", "w");
    if (!f) return;
    fprintf(f, "%d\n", level);
    fclose(f);
}

void kindle_enter_sleep(int saved_frontlight) {
    kindle_set_frontlight(0);
    /* Wait quietly for power button press (and allow powerd/kernel suspend if active) */
    if (g_power_fd >= 0) {
        /* Drain any pending events */
        struct input_event ev;
        while (read(g_power_fd, &ev, sizeof(ev)) == sizeof(ev)) {}
        /* Wait for power button release */
        struct pollfd pfd = { g_power_fd, POLLIN, 0 };
        while (1) {
            if (poll(&pfd, 1, -1) > 0) {
                int woke = 0;
                while (read(g_power_fd, &ev, sizeof(ev)) == sizeof(ev)) {
                    if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value == 0) {
                        woke = 1;
                    }
                }
                if (woke) break;
            }
        }
        /* Drain stray touch events on wake */
        if (g_touch_fd >= 0) {
            while (read(g_touch_fd, &ev, sizeof(ev)) == sizeof(ev)) {}
        }
    }
    kindle_set_frontlight(saved_frontlight);
}

#else
int kindle_input_init(void) { return 0; }
void kindle_input_shutdown(void) {}
InputEvent kindle_input_wait(int timeout_ms) { (void)timeout_ms; InputEvent e = {EV_NONE, 0, 0}; return e; }
int kindle_get_battery(void) { return 94; }
int kindle_get_frontlight(void) { return 600; }
void kindle_set_frontlight(int level) { (void)level; }
void kindle_enter_sleep(int saved_frontlight) { (void)saved_frontlight; }
#endif
