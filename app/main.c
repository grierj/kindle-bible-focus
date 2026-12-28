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

    if (db_open(content_db, state_db) != 0) return 1;
    if (fb_init() != 0) { db_close(); return 1; }
    if (font_init() != 0) { fb_shutdown(); db_close(); return 1; }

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
#ifdef KINDLE_BUILD
        /* Pause Amazon's awesome WM so its status bar clock never repaints over /dev/fb0 */
        system("killall -STOP awesome 2>/dev/null || true");
#endif
        if (kindle_input_init() != 0) {
            fprintf(stderr, "Failed to init Kindle input\n");
            ui_free(&app);
            font_shutdown();
            fb_shutdown();
            db_close();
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
    }

    int user_requested_exit = app.should_exit;
    ui_free(&app);
    font_shutdown();
    fb_shutdown();
    db_close();

#ifdef KINDLE_BUILD
    if (user_requested_exit) {
        /* Restore Kindle UI cleanly whether launched from BibleFocus.sh or SSH */
        system("lipc-set-prop com.lab126.powerd preventScreenSaver 0 2>/dev/null || true");
        system("killall -CONT awesome 2>/dev/null || true");
        system("cd / && (initctl start lab126_gui 2>/dev/null || initctl start framework 2>/dev/null || true)");
    }
#else
    (void)user_requested_exit;
#endif
    return 0;
}
