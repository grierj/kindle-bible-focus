#include "db.h"
#include "fb.h"
#include "font.h"
#include "kindle_input.h"
#include "sync.h"
#include "ui.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile int g_running = 1;

static void on_sig(int sig) {
    (void)sig;
    g_running = 0;
}

#ifdef KINDLE_BUILD
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    int under_wrapper;
    int volumd_mount_disabled;
    int volumd_stopped_by_us;
    int unloaded_screensaver;
    int unloaded_ad_screensaver;
    int orig_fl_intensity;
    pid_t kaf_pid;
    int kaf_pipe_w;
} KindleEnv;

static void start_direct_kaf_stub(KindleEnv *env) {
    env->kaf_pid = -1;
    env->kaf_pipe_w = -1;
    if (access("/usr/bin/lua", X_OK) != 0) return;
    /* Only publish stub if com.lab126.kaf is not already active */
    if (system("lipc-get-prop com.lab126.kaf frameworkStarted >/dev/null 2>&1") == 0) return;
    int pfd[2];
    if (pipe(pfd) != 0) return;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return;
    }
    if (pid == 0) {
        close(pfd[1]);
        dup2(pfd[0], STDIN_FILENO);
        close(pfd[0]);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        execl("/usr/bin/lua", "lua", "-e",
              "package.cpath='/usr/lib/lua/?.so;'..package.cpath "
              "local ok,lipc=pcall(require,'liblipclua') if not ok then os.exit(1) end "
              "local h=lipc.init('com.lab126.kaf') if not h then os.exit(1) end "
              "local p=h:register_int_property('frameworkStarted','r') p.value=1 io.read('*a')",
              (char *)NULL);
        _exit(127);
    }
    close(pfd[0]);
    fcntl(pfd[1], F_SETFD, FD_CLOEXEC);
    env->kaf_pid = pid;
    env->kaf_pipe_w = pfd[1];
}

static void stop_direct_kaf_stub(KindleEnv *env) {
    if (env->kaf_pipe_w >= 0) {
        close(env->kaf_pipe_w);
        env->kaf_pipe_w = -1;
    }
    if (env->kaf_pid > 0) {
        kill(env->kaf_pid, SIGTERM);
        int st = 0;
        while (waitpid(env->kaf_pid, &st, 0) < 0 && errno == EINTR) {}
        env->kaf_pid = -1;
    }
}

static int read_cmd_str(const char *cmd, char *buf, size_t cap) {
    FILE *fp = popen(cmd, "r");
    if (!fp) return -1;
    buf[0] = '\0';
    if (!fgets(buf, (int)cap, fp)) buf[0] = '\0';
    int rc = pclose(fp);
    size_t len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) {
        buf[--len] = '\0';
    }
    return (rc == 0) ? 0 : -1;
}

static void kindle_direct_enter(KindleEnv *env) {
    memset(env, 0, sizeof(*env));
    env->orig_fl_intensity = -1;
    env->kaf_pid = -1;
    env->kaf_pipe_w = -1;
    env->under_wrapper = (getenv("BIBLE_FOCUS_WRAPPER") != NULL);
    if (env->under_wrapper) return;

    char fl_buf[32];
    if (read_cmd_str("lipc-get-prop com.lab126.powerd flIntensity 2>/dev/null", fl_buf, sizeof(fl_buf)) == 0 && fl_buf[0]) {
        env->orig_fl_intensity = atoi(fl_buf);
    }

    char mods[256];
    if (read_cmd_str("lipc-get-prop com.lab126.blanket load -s 2>/dev/null", mods, sizeof(mods)) == 0) {
        if (strstr(mods, "ad_screensaver")) {
            system("lipc-set-prop com.lab126.blanket unload -s ad_screensaver 2>/dev/null || true");
            env->unloaded_ad_screensaver = 1;
        }
        /* Match standalone "screensaver" token without matching only "ad_screensaver" */
        char padded[264];
        snprintf(padded, sizeof(padded), " %s ", mods);
        if (strstr(padded, " screensaver ")) {
            system("lipc-set-prop com.lab126.blanket unload -s screensaver 2>/dev/null || true");
            env->unloaded_screensaver = 1;
        }
        if (strstr(padded, " splash ")) {
            system("lipc-set-prop com.lab126.blanket unload -s splash 2>/dev/null || true");
        }
    }
    system("lipc-set-prop -i com.lab126.powerd preventScreenSaver 0 2>/dev/null || true");

    if (system("pid=$(pidof volumd 2>/dev/null | awk '{print $1}'); "
               "[ -n \"$pid\" ] && ! grep -q '^State:[[:space:]]*T' \"/proc/$pid/status\" 2>/dev/null") == 0) {
        if (system("lipc-set-prop -i com.lab126.volumd disableMounting 1 2>/dev/null") == 0) {
            env->volumd_mount_disabled = 1;
        } else if (system("killall -STOP volumd 2>/dev/null") == 0) {
            env->volumd_stopped_by_us = 1;
        }
    }
    system("killall -STOP awesome 2>/dev/null || true");
    start_direct_kaf_stub(env);
}

static void kindle_direct_release_usbms(KindleEnv *env) {
    if (env->volumd_mount_disabled) {
        system("lipc-set-prop -i com.lab126.volumd disableMounting 0 2>/dev/null || true");
        env->volumd_mount_disabled = 0;
    }
    if (env->volumd_stopped_by_us) {
        system("killall -CONT volumd 2>/dev/null || true");
        env->volumd_stopped_by_us = 0;
    }
}

static void kindle_direct_leave(KindleEnv *env, int user_requested_exit) {
    if (env->under_wrapper) return;

    stop_direct_kaf_stub(env);
    system("lipc-set-prop -i com.lab126.powerd preventScreenSaver 0 2>/dev/null || true");
    if (env->orig_fl_intensity >= 0) {
        char cmd[96];
        snprintf(cmd, sizeof(cmd), "lipc-set-prop -i com.lab126.powerd flIntensity %d 2>/dev/null || true", env->orig_fl_intensity);
        system(cmd);
    }
    if (env->unloaded_screensaver) {
        system("lipc-set-prop com.lab126.blanket load -s screensaver 2>/dev/null || true");
    }
    if (env->unloaded_ad_screensaver) {
        system("lipc-set-prop com.lab126.blanket load -s ad_screensaver 2>/dev/null || true");
    }
    system("killall -CONT awesome 2>/dev/null || true");

    if (user_requested_exit) {
        int rc = system("cd / && (initctl start lab126_gui 2>/dev/null || initctl start framework 2>/dev/null)");
        if (rc != 0) {
            fprintf(stderr, "Warning: failed to start lab126_gui/framework (rc=%d)\n", rc);
        }
        if (env->volumd_mount_disabled || env->volumd_stopped_by_us) {
            int wait_rc = system(
                "i=0; ok=0; while [ $i -lt 180 ]; do "
                "fs=$(lipc-get-prop com.lab126.kaf frameworkStarted 2>/dev/null); "
                "pubs=$(lipc-probe -l 2>/dev/null); "
                "if [ \"$fs\" = \"1\" ] && echo \"$pubs\" | grep -q '^com\\.lab126\\.pillow$'; then ok=1; break; fi; "
                "usleep 500000; i=$((i+1)); done; "
                "[ $ok -eq 1 ] && sleep 2; [ $ok -eq 1 ]");
            if (wait_rc != 0) {
                fprintf(stderr, "Warning: timed out waiting for frameworkStarted before re-enabling USBMS\n");
            }
            kindle_direct_release_usbms(env);
        }
    } else {
        kindle_direct_release_usbms(env);
    }
}
#endif

int main(int argc, char **argv) {
    const char *content_db = "/mnt/us/bible-focus/broadsheet.db";
    const char *state_db   = "/mnt/us/bible-focus/state.db";
    const char *preview_dir = NULL;
    int test_ew_sync = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--db") == 0 && i + 1 < argc) {
            content_db = argv[++i];
        } else if (strcmp(argv[i], "--state") == 0 && i + 1 < argc) {
            state_db = argv[++i];
        } else if (strcmp(argv[i], "--preview") == 0 && i + 1 < argc) {
            preview_dir = argv[++i];
        } else if (strcmp(argv[i], "--test-sync") == 0) {
            test_ew_sync = 1;
        }
    }

#ifdef KINDLE_BUILD
    KindleEnv kenv;
    memset(&kenv, 0, sizeof(kenv));
    kenv.under_wrapper = 1;
    if (!preview_dir) {
        signal(SIGINT, on_sig);
        signal(SIGTERM, on_sig);
        signal(SIGHUP, on_sig);
        kindle_input_set_running_flag(&g_running);
        /* Pause volumd BEFORE opening /mnt/us SQLite DBs on direct SSH launches */
        kindle_direct_enter(&kenv);
    }
#endif

    if (db_open(content_db, state_db) != 0) {
#ifdef KINDLE_BUILD
        if (!preview_dir) kindle_direct_leave(&kenv, 0);
#endif
        return 1;
    }
    if (fb_init() != 0) {
        db_close();
#ifdef KINDLE_BUILD
        if (!preview_dir) kindle_direct_leave(&kenv, 0);
#endif
        return 1;
    }
    if (font_init() != 0) {
        fb_shutdown();
        db_close();
#ifdef KINDLE_BUILD
        if (!preview_dir) kindle_direct_leave(&kenv, 0);
#endif
        return 1;
    }

    AppState app;
    ui_init(&app);

    if (test_ew_sync) {
        char st[128] = "";
        SyncResult r = sync_enduring_word_chapter(42, 2, st, sizeof(st));
        printf("Enduring Word test sync (Luke 2): rc=%d (%s)\n", (int)r, st);
    }

    if (preview_dir) {
        char path[512];
        /* 1. Front Page */
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/01_home.png", preview_dir);
        fb_save_png(path);

        /* 2. Lectionary Excerpt Reader (showing Expand Full Chapter bar!) */
        ui_open_lectionary_reading(&app, app.lect.count > 3 ? 3 : 0);
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/02_reader_lect.png", preview_dir);
        fb_save_png(path);

        /* 3. Commentary (Enduring Word if synced, + Adam Clarke) */
        ui_open_commentary(&app, 42, 2, COMM_ENDURING_WORD);
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/03_commentary_ew.png", preview_dir);
        fb_save_png(path);

        ui_open_commentary(&app, 42, 2, COMM_CLARKE);
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/04_commentary_clarke.png", preview_dir);
        fb_save_png(path);

        /* 4. Spurgeon Sermon */
        ui_open_sermon(&app);
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/05_sermon.png", preview_dir);
        fb_save_png(path);

        /* 5. Bible Browser */
        app.screen = SCREEN_BROWSER_BOOKS;
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/06_browser.png", preview_dir);
        fb_save_png(path);

        /* 6. Settings */
        app.screen = SCREEN_SETTINGS;
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/07_settings.png", preview_dir);
        fb_save_png(path);

        /* 7. Broadsheet Sleep Cover */
        app.screen = SCREEN_SLEEP;
        ui_render(&app, REFRESH_FULL);
        snprintf(path, sizeof(path), "%s/08_sleep_cover.png", preview_dir);
        fb_save_png(path);

        printf("Saved 8 preview screens to %s/\n", preview_dir);
    } else {
        signal(SIGINT, on_sig);
        signal(SIGTERM, on_sig);
        signal(SIGHUP, on_sig);
        kindle_input_set_running_flag(&g_running);

        if (kindle_input_init() != 0) {
            fprintf(stderr, "Failed to init Kindle input\n");
            ui_free(&app);
            font_shutdown();
            fb_shutdown();
            db_close();
#ifdef KINDLE_BUILD
            kindle_direct_leave(&kenv, 0);
#endif
            return 1;
        }

        ui_render(&app, REFRESH_FULL);

        /* 10-minute idle timeout -> automatic Broadsheet Sleep Cover */
        const int IDLE_MS = 10 * 60 * 1000;
        while (g_running && !app.should_exit) {
            InputEvent ev = kindle_input_wait(IDLE_MS);
            if (!g_running) break;
            ui_handle_event(&app, ev);
        }
        kindle_input_shutdown();

        int user_requested_exit = app.should_exit;
        ui_free(&app);
        font_shutdown();
        fb_shutdown();
        db_close();

#ifdef KINDLE_BUILD
        kindle_direct_leave(&kenv, user_requested_exit);
#else
        (void)user_requested_exit;
#endif
        return 0;
    }

    ui_free(&app);
    font_shutdown();
    fb_shutdown();
    db_close();
    return 0;
}
