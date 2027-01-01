#include "kindle_input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef KINDLE_BUILD
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/input.h>

static int g_touch_fd = -1;
static int g_power_fd = -1;
static int g_lipc_fd  = -1;
static pid_t g_lipc_pid = -1;
static char g_lipc_buf[512];
static size_t g_lipc_len = 0;
static time_t g_last_t1_reset = 0;
static time_t g_last_lipc_restart = 0;
static const volatile int *g_running_flag = NULL;

static int is_stopping(void) {
    return (g_running_flag && !(*g_running_flag));
}

void kindle_input_set_running_flag(const volatile int *running) {
    g_running_flag = running;
}

static time_t monotonic_sec(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) return ts.tv_sec;
    return time(NULL);
}

static int run_cmd_quiet(const char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

static void powerd_set_int(const char *prop, int val) {
    char vbuf[24];
    snprintf(vbuf, sizeof(vbuf), "%d", val);
    const char *argv[] = {"lipc-set-prop", "-i", "com.lab126.powerd", prop, vbuf, NULL};
    run_cmd_quiet(argv);
}

/* Returns 1 if powerd state is "active", 0 if sleeping/screensaver, -1 on error. */
static int powerd_is_active(void) {
    int pfd[2];
    if (pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return -1;
    }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        execlp("lipc-get-prop", "lipc-get-prop", "com.lab126.powerd", "state", (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    char buf[64];
    size_t off = 0;
    while (off + 1 < sizeof(buf)) {
        ssize_t n = read(pfd[0], buf + off, sizeof(buf) - 1 - off);
        if (n > 0) off += (size_t)n;
        else if (n < 0 && errno == EINTR) continue;
        else break;
    }
    buf[off] = '\0';
    close(pfd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) return -1;

    while (off > 0 && (buf[off - 1] == '\n' || buf[off - 1] == '\r' || buf[off - 1] == ' ')) {
        buf[--off] = '\0';
    }
    if (off == 0) return -1;
    return (strcmp(buf, "active") == 0) ? 1 : 0;
}

/* Tell powerd the user is actively reading (throttled to at most once every 60s). */
static void powerd_touch_idle_timer(void) {
    time_t now = monotonic_sec();
    if (g_last_t1_reset != 0 && (now - g_last_t1_reset) < 60) return;
    g_last_t1_reset = now;
    powerd_set_int("touchScreenSaverTimeout", 1);
}

static void start_powerd_listener(void) {
    int pfd[2];
    if (pipe(pfd) != 0) return;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return;
    }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        execlp("lipc-wait-event", "lipc-wait-event", "-m",
               "com.lab126.powerd", "goingToScreenSaver,outOfScreenSaver", (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    int flags = fcntl(pfd[0], F_GETFL, 0);
    if (flags >= 0) fcntl(pfd[0], F_SETFL, flags | O_NONBLOCK);
    fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
    g_lipc_fd = pfd[0];
    g_lipc_pid = pid;
    g_lipc_len = 0;
}

static void stop_powerd_listener(void) {
    if (g_lipc_fd >= 0) {
        close(g_lipc_fd);
        g_lipc_fd = -1;
    }
    if (g_lipc_pid > 0) {
        kill(g_lipc_pid, SIGTERM);
        int status = 0;
        for (int i = 0; i < 10; i++) {
            pid_t r = waitpid(g_lipc_pid, &status, WNOHANG);
            if (r == g_lipc_pid || (r < 0 && errno == ECHILD)) {
                g_lipc_pid = -1;
                break;
            }
            usleep(10000);
        }
        if (g_lipc_pid > 0) {
            kill(g_lipc_pid, SIGKILL);
            while (waitpid(g_lipc_pid, &status, 0) < 0 && errno == EINTR) {}
            g_lipc_pid = -1;
        }
    }
    g_lipc_len = 0;
}

/* Extract one complete newline-terminated line from g_lipc_fd.
   Returns 1 if a line was placed in line_out, 0 if no complete line yet, -1 on EOF/error. */
static int lipc_read_next_line(char *line_out, size_t cap) {
    for (;;) {
        char *nl = (char *)memchr(g_lipc_buf, '\n', g_lipc_len);
        if (nl) {
            size_t linelen = (size_t)(nl - g_lipc_buf);
            size_t copy = (linelen < cap - 1) ? linelen : (cap - 1);
            memcpy(line_out, g_lipc_buf, copy);
            line_out[copy] = '\0';
            size_t rem = g_lipc_len - (linelen + 1);
            memmove(g_lipc_buf, nl + 1, rem);
            g_lipc_len = rem;
            return 1;
        }
        if (g_lipc_fd < 0) return -1;
        if (g_lipc_len >= sizeof(g_lipc_buf) - 1) {
            /* Overlong line: flush buffer and keep reading */
            g_lipc_len = 0;
        }
        ssize_t n = read(g_lipc_fd, g_lipc_buf + g_lipc_len, sizeof(g_lipc_buf) - 1 - g_lipc_len);
        if (n > 0) {
            g_lipc_len += (size_t)n;
            continue;
        }
        if (n == 0) return -1;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        if (errno == EINTR) return 0;
        return -1;
    }
}

int kindle_input_init(void) {
    g_power_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    g_touch_fd = open("/dev/input/event1", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (g_touch_fd < 0) {
        perror("open /dev/input/event1");
        if (g_power_fd >= 0) { close(g_power_fd); g_power_fd = -1; }
        return -1;
    }
#ifdef EVIOCGRAB
    /* Exclusive grab of touchscreen so taps never leak to Xorg/Kindle UI underneath */
    if (ioctl(g_touch_fd, EVIOCGRAB, 1) != 0) {
        perror("EVIOCGRAB /dev/input/event1");
    }
#endif
    start_powerd_listener();
    g_last_t1_reset = 0;
    return 0;
}

void kindle_input_shutdown(void) {
    stop_powerd_listener();
    if (g_touch_fd >= 0) {
#ifdef EVIOCGRAB
        ioctl(g_touch_fd, EVIOCGRAB, 0);
#endif
        close(g_touch_fd);
        g_touch_fd = -1;
    }
    if (g_power_fd >= 0) { close(g_power_fd); g_power_fd = -1; }
}

InputEvent kindle_input_wait(int timeout_ms) {
    InputEvent out = {EV_NONE, 0, 0};

    int down = 0;
    int start_x = 0, start_y = 0;
    int cur_x = 0, cur_y = 0;
    int got_x = 0, got_y = 0;

    while (1) {
        /* Drain any already-buffered powerd events before blocking in poll() */
        if (g_lipc_fd < 0) {
            time_t now = monotonic_sec();
            if (g_last_lipc_restart == 0 || (now - g_last_lipc_restart) >= 5) {
                g_last_lipc_restart = now;
                start_powerd_listener();
            }
        }
        if (g_lipc_fd >= 0) {
            char line[256];
            int r;
            while ((r = lipc_read_next_line(line, sizeof(line))) == 1) {
                if (strstr(line, "goingToScreenSaver") != NULL) {
                    out.type = EV_POWER_BUTTON;
                    return out;
                }
            }
            if (r < 0) stop_powerd_listener();
        }

        struct pollfd pfds[3];
        int nfds = 0;
        int touch_idx = -1, lipc_idx = -1, power_idx = -1;

        if (g_touch_fd >= 0) {
            touch_idx = nfds;
            pfds[nfds].fd = g_touch_fd;
            pfds[nfds].events = POLLIN;
            nfds++;
        }
        if (g_lipc_fd >= 0) {
            lipc_idx = nfds;
            pfds[nfds].fd = g_lipc_fd;
            pfds[nfds].events = POLLIN;
            nfds++;
        } else if (g_power_fd >= 0) {
            /* Fallback: poll power key directly only if lipc-wait-event is unavailable */
            power_idx = nfds;
            pfds[nfds].fd = g_power_fd;
            pfds[nfds].events = POLLIN;
            nfds++;
        }

        int rc = poll(pfds, (nfds_t)nfds, timeout_ms);
        if (rc == 0) {
            out.type = EV_IDLE_SLEEP;
            return out;
        }
        if (rc < 0) {
            if (errno == EINTR) return out;
            continue;
        }

        if (lipc_idx >= 0 && (pfds[lipc_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
            char line[256];
            int r;
            while ((r = lipc_read_next_line(line, sizeof(line))) == 1) {
                if (strstr(line, "goingToScreenSaver") != NULL) {
                    out.type = EV_POWER_BUTTON;
                    return out;
                }
            }
            if (r < 0) stop_powerd_listener();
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
                                powerd_touch_idle_timer();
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
                        powerd_touch_idle_timer();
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
    if (level == 0) {
        /* Tell powerd frontlight is off so it won't flash it back on after suspend */
        powerd_set_int("flIntensity", 0);
    }
    FILE *f = fopen("/sys/class/backlight/max77696-bl/brightness", "w");
    if (!f) return;
    fprintf(f, "%d\n", level);
    fclose(f);
}

static void drain_input_fds(void) {
    struct input_event ev;
    if (g_power_fd >= 0) {
        while (read(g_power_fd, &ev, sizeof(ev)) == sizeof(ev)) {}
    }
    if (g_touch_fd >= 0) {
        while (read(g_touch_fd, &ev, sizeof(ev)) == sizeof(ev)) {}
    }
}

int kindle_enter_sleep(int saved_frontlight, int app_initiated) {
    if (is_stopping()) return -1;

    kindle_set_frontlight(0);

    /* Ensure powerd is allowed to enter real Screen Saver -> Suspended (mem) */
    powerd_set_int("preventScreenSaver", 0);

    int woke_early = 0;
    int st = powerd_is_active();
    if (app_initiated && st == 1) {
        /* App-initiated sleep (Settings -> Sleep or idle timeout): ask powerd to sleep */
        powerd_set_int("powerButton", 1);
        for (int i = 0; i < 12; i++) {
            if (is_stopping()) return -1;
            if (g_lipc_fd >= 0) {
                char line[256];
                while (lipc_read_next_line(line, sizeof(line)) == 1) {
                    if (strstr(line, "outOfScreenSaver") != NULL) {
                        woke_early = 1;
                    }
                }
                if (woke_early) break;
            }
            st = powerd_is_active();
            if (st == 0) break;
            usleep(50000);
        }
        if (st == 1 && !woke_early) {
            fprintf(stderr, "Warning: powerd remained active after powerButton toggle; falling back to key wait\n");
        }
    } else if (!app_initiated && st == 1) {
        /* Externally initiated sleep (cover/button), but user already woke the device
           while we were rendering the sleep cover. Drain any queued outOfScreenSaver
           and return immediately without toggling powerButton back to sleep! */
        if (g_lipc_fd >= 0) {
            char line[256];
            while (lipc_read_next_line(line, sizeof(line)) == 1) {}
        }
        woke_early = 1;
    }

    int interrupted = 0;
    if (!woke_early) {
        if (g_lipc_fd >= 0 && st == 0) {
            /* Wait with 0% CPU until powerd wakes (power button or magnetic cover) */
            int woke = 0;
            while (!woke) {
                if (is_stopping()) { interrupted = 1; break; }
                char line[256];
                int r;
                while ((r = lipc_read_next_line(line, sizeof(line))) == 1) {
                    if (strstr(line, "outOfScreenSaver") != NULL) {
                        woke = 1;
                        break;
                    }
                }
                if (woke) break;
                if (r < 0) {
                    stop_powerd_listener();
                    break;
                }
                struct pollfd pfd = { g_lipc_fd, POLLIN, 0 };
                int rc = poll(&pfd, 1, -1);
                if (rc < 0) {
                    if (errno == EINTR && is_stopping()) { interrupted = 1; break; }
                    continue;
                }
            }
        }
        /* Fallback: if lipc-wait-event wasn't running, died while sleeping, or powerd
           refused app-initiated sleep (st == 1) */
        if (!interrupted && g_power_fd >= 0 && ((g_lipc_fd < 0 && powerd_is_active() != 1) || (app_initiated && st == 1))) {
            drain_input_fds();
            struct pollfd pfd = { g_power_fd, POLLIN, 0 };
            int woke = 0;
            while (!woke) {
                if (is_stopping()) { interrupted = 1; break; }
                int rc = poll(&pfd, 1, -1);
                if (rc < 0) {
                    if (errno == EINTR && is_stopping()) { interrupted = 1; break; }
                    continue;
                }
                if (rc > 0) {
                    struct input_event ev;
                    while (read(g_power_fd, &ev, sizeof(ev)) == sizeof(ev)) {
                        if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value == 0) {
                            woke = 1;
                        }
                    }
                }
            }
        }
    }

    if (interrupted || is_stopping()) return -1;

    /* Let powerd finish its post-resume hook, then apply our exact frontlight */
    usleep(150000);
    drain_input_fds();
    kindle_set_frontlight(saved_frontlight);
    g_last_t1_reset = 0;
    return 0;
}

#else
int kindle_input_init(void) { return 0; }
void kindle_input_shutdown(void) {}
void kindle_input_set_running_flag(const volatile int *running) { (void)running; }
InputEvent kindle_input_wait(int timeout_ms) { (void)timeout_ms; InputEvent e = {EV_NONE, 0, 0}; return e; }
int kindle_get_battery(void) { return 94; }
int kindle_get_frontlight(void) { return 600; }
void kindle_set_frontlight(int level) { (void)level; }
int kindle_enter_sleep(int saved_frontlight, int app_initiated) { (void)saved_frontlight; (void)app_initiated; return 0; }
#endif
