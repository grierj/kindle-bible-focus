#include "db.h"
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static sqlite3 *g_content = NULL;
static sqlite3 *g_state = NULL;

static const char *STATE_SCHEMA =
    "CREATE TABLE IF NOT EXISTS settings ("
    "  key TEXT PRIMARY KEY,"
    "  value TEXT NOT NULL"
    ");"
    "CREATE TABLE IF NOT EXISTS progress ("
    "  item_key TEXT PRIMARY KEY,"
    "  completed_at TEXT NOT NULL"
    ");"
    "CREATE TABLE IF NOT EXISTS seen_sermons ("
    "  sermon_id INTEGER PRIMARY KEY,"
    "  shown_date TEXT NOT NULL"
    ");"
    "CREATE TABLE IF NOT EXISTS daily_sermon_map ("
    "  iso_date TEXT PRIMARY KEY,"
    "  sermon_id INTEGER NOT NULL"
    ");"
    "CREATE TABLE IF NOT EXISTS enduring_word_cache ("
    "  book_id INTEGER NOT NULL,"
    "  chapter INTEGER NOT NULL,"
    "  title TEXT NOT NULL,"
    "  body TEXT NOT NULL,"
    "  etag TEXT DEFAULT '',"
    "  content_hash TEXT DEFAULT '',"
    "  fetched_at TEXT DEFAULT '',"
    "  updated_at TEXT DEFAULT '',"
    "  PRIMARY KEY (book_id, chapter)"
    ");";

static void now_iso(char *buf, size_t n) {
    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    strftime(buf, n, "%Y-%m-%d %H:%M", lt);
}

static char *xstrdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *p = (char *)malloc(len + 1);
    if (p) memcpy(p, s, len + 1);
    return p;
}

int db_open(const char *content_db_path, const char *state_db_path) {
    if (sqlite3_open_v2(content_db_path, &g_content, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        fprintf(stderr, "Failed to open content DB %s: %s\n", content_db_path, sqlite3_errmsg(g_content));
        return -1;
    }
    if (sqlite3_open_v2(state_db_path, &g_state, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) != SQLITE_OK) {
        fprintf(stderr, "Failed to open state DB %s: %s\n", state_db_path, sqlite3_errmsg(g_state));
        return -1;
    }
    sqlite3_exec(g_state, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;", NULL, NULL, NULL);
    char *err = NULL;
    if (sqlite3_exec(g_state, STATE_SCHEMA, NULL, NULL, &err) != SQLITE_OK) {
        fprintf(stderr, "State schema error: %s\n", err ? err : "");
        sqlite3_free(err);
        return -1;
    }
    return 0;
}

void db_close(void) {
    if (g_content) { sqlite3_close(g_content); g_content = NULL; }
    if (g_state) {
        sqlite3_wal_checkpoint_v2(g_state, NULL, SQLITE_CHECKPOINT_TRUNCATE, NULL, NULL);
        sqlite3_close(g_state);
        g_state = NULL;
    }
}

int db_get_book(int book_id, BookInfo *out) {
    memset(out, 0, sizeof(*out));
    sqlite3_stmt *st = NULL;
    const char *sql = "SELECT id, name, code, ew_slug, testament, chapters FROM books WHERE id=?";
    if (sqlite3_prepare_v2(g_content, sql, -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, book_id);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out->id = sqlite3_column_int(st, 0);
        snprintf(out->name, sizeof(out->name), "%s", (const char *)sqlite3_column_text(st, 1));
        snprintf(out->code, sizeof(out->code), "%s", (const char *)sqlite3_column_text(st, 2));
        snprintf(out->ew_slug, sizeof(out->ew_slug), "%s", (const char *)sqlite3_column_text(st, 3));
        snprintf(out->testament, sizeof(out->testament), "%s", (const char *)sqlite3_column_text(st, 4));
        out->chapters = sqlite3_column_int(st, 5);
        rc = 0;
    }
    sqlite3_finalize(st);
    return rc;
}

int db_get_translations(TranslationInfo *out, int max_out) {
    sqlite3_stmt *st = NULL;
    const char *sql = "SELECT code, name FROM translations ORDER BY sort_order ASC";
    if (sqlite3_prepare_v2(g_content, sql, -1, &st, NULL) != SQLITE_OK) return 0;
    int n = 0;
    while (n < max_out && sqlite3_step(st) == SQLITE_ROW) {
        snprintf(out[n].code, sizeof(out[n].code), "%s", (const char *)sqlite3_column_text(st, 0));
        snprintf(out[n].name, sizeof(out[n].name), "%s", (const char *)sqlite3_column_text(st, 1));
        n++;
    }
    sqlite3_finalize(st);
    return n;
}

static int get_setting_str(const char *key, char *buf, size_t n, const char *def) {
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_state, "SELECT value FROM settings WHERE key=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0)) {
            snprintf(buf, n, "%s", (const char *)sqlite3_column_text(st, 0));
            sqlite3_finalize(st);
            return 0;
        }
        sqlite3_finalize(st);
    }
    snprintf(buf, n, "%s", def);
    return 1;
}

static int get_setting_int(const char *key, int def) {
    char buf[32];
    if (get_setting_str(key, buf, sizeof(buf), "") == 0 && buf[0]) {
        return atoi(buf);
    }
    return def;
}

void db_load_settings(UserSettings *s) {
    get_setting_str("translation", s->translation, sizeof(s->translation), "BSB");
    get_setting_str("plan_id", s->plan_id, sizeof(s->plan_id), "gen_rev");
    s->plan_day     = get_setting_int("plan_day", 1);
    s->psalm_day    = get_setting_int("psalm_day", 1);
    s->show_psalm   = get_setting_int("show_psalm", 1);
    s->font_size    = get_setting_int("font_size", 34);
    s->frontlight   = get_setting_int("frontlight", 600);
    s->ew_auto_sync = get_setting_int("ew_auto_sync", 1);
    if (s->plan_day < 1) s->plan_day = 1;
    if (s->plan_day > 365) s->plan_day = 365;
    if (s->psalm_day < 1) s->psalm_day = 1;
    if (s->psalm_day > 150) s->psalm_day = 150;
}

void db_save_setting_str(const char *key, const char *val) {
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_state, "INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        sqlite3_bind_text(st, 2, val, -1, SQLITE_STATIC);
        sqlite3_step(st);
        sqlite3_finalize(st);
    }
}

void db_save_setting_int(const char *key, int val) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", val);
    db_save_setting_str(key, buf);
}

int db_is_done(const char *item_key) {
    sqlite3_stmt *st = NULL;
    int done = 0;
    if (sqlite3_prepare_v2(g_state, "SELECT 1 FROM progress WHERE item_key=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, item_key, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) done = 1;
        sqlite3_finalize(st);
    }
    return done;
}

int db_set_done(const char *item_key, int done) {
    sqlite3_stmt *st = NULL;
    int rc = -1;
    if (done) {
        char ts[32];
        now_iso(ts, sizeof(ts));
        if (sqlite3_prepare_v2(g_state, "INSERT OR REPLACE INTO progress(item_key, completed_at) VALUES(?, ?)", -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, item_key, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 2, ts, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_DONE) rc = 0;
            sqlite3_finalize(st);
        }
    } else {
        if (sqlite3_prepare_v2(g_state, "DELETE FROM progress WHERE item_key=?", -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, item_key, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_DONE) rc = 0;
            sqlite3_finalize(st);
        }
    }
    return rc;
}

int db_set_done_many(const char *const *item_keys, int count, int done) {
    if (count <= 0) return 0;
    if (sqlite3_exec(g_state, "BEGIN IMMEDIATE;", NULL, NULL, NULL) != SQLITE_OK) return -1;
    for (int i = 0; i < count; i++) {
        if (db_set_done(item_keys[i], done) != 0) {
            sqlite3_exec(g_state, "ROLLBACK;", NULL, NULL, NULL);
            return -1;
        }
    }
    if (sqlite3_exec(g_state, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_exec(g_state, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }
    return 0;
}

int db_get_lectionary(char lit_year, const char *slot_key, LectionaryDay *out) {
    memset(out, 0, sizeof(*out));
    out->lit_year = lit_year;
    snprintf(out->slot_key, sizeof(out->slot_key), "%s", slot_key);

    char yr[2] = {lit_year, '\0'};
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_content,
            "SELECT season, title FROM lectionary_slots WHERE lit_year=? AND slot_key=?",
            -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, yr, -1, SQLITE_STATIC);
        sqlite3_bind_text(st, 2, slot_key, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) {
            snprintf(out->season, sizeof(out->season), "%s", (const char *)sqlite3_column_text(st, 0));
            snprintf(out->title, sizeof(out->title), "%s", (const char *)sqlite3_column_text(st, 1));
        }
        sqlite3_finalize(st);
    }

    int has_alt_idx = 1;
    if (sqlite3_prepare_v2(g_content,
            "SELECT citation, book_id, ch_start, v_start, ch_end, v_end, alt_idx "
            "FROM lectionary_readings WHERE lit_year=? AND slot_key=? ORDER BY seq ASC",
            -1, &st, NULL) != SQLITE_OK) {
        has_alt_idx = 0;
        if (sqlite3_prepare_v2(g_content,
                "SELECT citation, book_id, ch_start, v_start, ch_end, v_end "
                "FROM lectionary_readings WHERE lit_year=? AND slot_key=? ORDER BY seq ASC",
                -1, &st, NULL) != SQLITE_OK) return -1;
    }

    sqlite3_bind_text(st, 1, yr, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, slot_key, -1, SQLITE_STATIC);

    /* Group consecutive rows sharing the exact same citation into one PassageRef
       while preserving every distinct segment (including 'A or B' alternatives
       and non-contiguous verse ranges like '1-2, 12-17'). */
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char *cit = (const char *)sqlite3_column_text(st, 0);
        if (!cit) continue;
        int bid = sqlite3_column_int(st, 1);
        int c1  = sqlite3_column_int(st, 2);
        int v1  = sqlite3_column_int(st, 3);
        int c2  = sqlite3_column_int(st, 4);
        int v2  = sqlite3_column_int(st, 5);
        int alt = has_alt_idx ? sqlite3_column_int(st, 6) : 0;

        PassageRef *r = NULL;
        if (out->count > 0 && strcmp(out->readings[out->count - 1].citation, cit) == 0) {
            r = &out->readings[out->count - 1];
        } else {
            if (out->count >= MAX_LECT_READINGS) break;
            r = &out->readings[out->count++];
            snprintf(r->citation, sizeof(r->citation), "%s", cit);
            r->book_id  = bid;
            r->ch_start = c1;
            r->v_start  = v1;
            r->ch_end   = c2;
            r->v_end    = v2;
        }
        if (r->seg_count < MAX_PASSAGE_SEGS) {
            PassageSeg *seg = &r->segs[r->seg_count++];
            seg->book_id  = bid;
            seg->ch_start = c1;
            seg->v_start  = v1;
            seg->ch_end   = c2;
            seg->v_end    = v2;
            seg->alt_idx  = alt;
        }
    }
    sqlite3_finalize(st);
    return out->count > 0 ? 0 : -1;
}

int db_get_plan_day(const char *plan_id, int day_num, PlanDay *out) {
    memset(out, 0, sizeof(*out));
    out->day_num = day_num;
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_content,
            "SELECT label, chapters_json FROM reading_plans WHERE plan_id=? AND day_num=?",
            -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_text(st, 1, plan_id, -1, SQLITE_STATIC);
    sqlite3_bind_int(st, 2, day_num);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        snprintf(out->label, sizeof(out->label), "%s", (const char *)sqlite3_column_text(st, 0));
        const char *js = (const char *)sqlite3_column_text(st, 1);
        /* Parse simple JSON array of [book_id, ch] pairs */
        const char *p = js;
        while (p && *p && out->count < MAX_PLAN_CHAPTERS) {
            p = strchr(p, '[');
            if (!p) break;
            p++;
            if (*p == '[') { p++; } /* outer array */
            int b = 0, c = 0;
            if (sscanf(p, "%d , %d", &b, &c) == 2 && b >= 1 && b <= 66) {
                out->book_ids[out->count] = b;
                out->chapters[out->count] = c;
                out->count++;
            }
            p = strchr(p, ']');
            if (!p) break;
            p++;
        }
        rc = 0;
    }
    sqlite3_finalize(st);
    return rc;
}

int db_get_passage(const char *translation, int book_id, int ch_start, int v_start, int ch_end, int v_end, VerseList *out) {
    memset(out, 0, sizeof(*out));
    if (ch_end < ch_start) ch_end = ch_start;

    int start_key = ch_start * 1000 + (v_start > 0 ? v_start : 1);
    int end_key   = ch_end * 1000 + (v_end > 0 ? v_end : 999);

    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT book_id, chapter, verse, text FROM verses "
        "WHERE translation=? AND book_id=? AND (chapter*1000 + verse) BETWEEN ? AND ? "
        "ORDER BY chapter ASC, verse ASC";
    if (sqlite3_prepare_v2(g_content, sql, -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_text(st, 1, translation, -1, SQLITE_STATIC);
    sqlite3_bind_int(st, 2, book_id);
    sqlite3_bind_int(st, 3, start_key);
    sqlite3_bind_int(st, 4, end_key);

    int cap = 64;
    out->rows = (VerseRow *)malloc((size_t)cap * sizeof(VerseRow));
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (out->count >= cap) {
            cap *= 2;
            out->rows = (VerseRow *)realloc(out->rows, (size_t)cap * sizeof(VerseRow));
        }
        VerseRow *r = &out->rows[out->count++];
        r->book_id = sqlite3_column_int(st, 0);
        r->chapter = sqlite3_column_int(st, 1);
        r->verse   = sqlite3_column_int(st, 2);
        r->text    = xstrdup((const char *)sqlite3_column_text(st, 3));
    }
    sqlite3_finalize(st);
    return 0;
}

int db_get_chapter(const char *translation, int book_id, int chapter, VerseList *out) {
    return db_get_passage(translation, book_id, chapter, 0, chapter, 0, out);
}

void db_free_verses(VerseList *vl) {
    if (!vl) return;
    for (int i = 0; i < vl->count; i++) free(vl->rows[i].text);
    free(vl->rows);
    vl->rows = NULL;
    vl->count = 0;
}

int db_get_sermon_by_id(int sermon_id, Sermon *out) {
    memset(out, 0, sizeof(*out));
    sqlite3_stmt *st = NULL;
    const char *sql = "SELECT id, author, title, scripture, delivered, series, body FROM sermons WHERE id=?";
    if (sqlite3_prepare_v2(g_content, sql, -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, sermon_id);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        out->id = sqlite3_column_int(st, 0);
        snprintf(out->author,    sizeof(out->author),    "%s", (const char *)sqlite3_column_text(st, 1));
        snprintf(out->title,     sizeof(out->title),     "%s", (const char *)sqlite3_column_text(st, 2));
        snprintf(out->scripture, sizeof(out->scripture), "%s", (const char *)sqlite3_column_text(st, 3));
        snprintf(out->delivered, sizeof(out->delivered), "%s", (const char *)sqlite3_column_text(st, 4));
        snprintf(out->series,    sizeof(out->series),    "%s", (const char *)sqlite3_column_text(st, 5));
        out->body = xstrdup((const char *)sqlite3_column_text(st, 6));
        rc = 0;
    }
    sqlite3_finalize(st);
    return rc;
}

void db_free_sermon(Sermon *s) {
    if (!s) return;
    free(s->body);
    s->body = NULL;
}

static int is_sermon_seen(int sermon_id) {
    sqlite3_stmt *st = NULL;
    int seen = 0;
    if (sqlite3_prepare_v2(g_state, "SELECT 1 FROM seen_sermons WHERE sermon_id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, sermon_id);
        if (sqlite3_step(st) == SQLITE_ROW) seen = 1;
        sqlite3_finalize(st);
    }
    return seen;
}

/* Collect all exact-verse matching Spurgeon sermons for a single passage into ids[] */
static void collect_exact_sermons(int book_id, int ch_start, int v_start, int ch_end, int v_end,
                                  int *ids, int *count, int max_ids) {
    if (ch_end < ch_start) ch_end = ch_start;
    int ls = ch_start * 1000 + (v_start > 0 ? v_start : 1);
    int le = ch_end   * 1000 + (v_end   > 0 ? v_end   : 999);
    int whole_ch = (v_start == 0 && v_end == 0);

    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT sermon_id, chapter, verse_start, verse_end FROM sermon_scriptures "
        "WHERE book_id=? AND chapter BETWEEN ? AND ? ORDER BY sermon_id ASC";
    if (sqlite3_prepare_v2(g_content, sql, -1, &st, NULL) != SQLITE_OK) return;
    sqlite3_bind_int(st, 1, book_id);
    sqlite3_bind_int(st, 2, ch_start);
    sqlite3_bind_int(st, 3, ch_end);

    while (sqlite3_step(st) == SQLITE_ROW && *count < max_ids) {
        int sid = sqlite3_column_int(st, 0);
        int ch  = sqlite3_column_int(st, 1);
        int vs  = sqlite3_column_int(st, 2);
        int ve  = sqlite3_column_int(st, 3);

        int match = 0;
        if (vs > 0) {
            int ss = ch * 1000 + vs;
            int se = ch * 1000 + (ve > 0 ? ve : vs);
            /* Strict endpoint inclusion avoids false matches like "31:14, 25" on "31:15-17" */
            if ((ss >= ls && ss <= le) || (se >= ls && se <= le)) {
                match = 1;
            }
        } else if (whole_ch) {
            match = 1;
        }
        if (!match) continue;

        /* Deduplicate */
        int dup = 0;
        for (int i = 0; i < *count; i++) {
            if (ids[i] == sid) { dup = 1; break; }
        }
        if (!dup) ids[(*count)++] = sid;
    }
    sqlite3_finalize(st);
}

/* Collect same-chapter sermons as a last-resort fallback */
static void collect_chapter_sermons(int book_id, int ch_start, int ch_end,
                                    int *ids, int *count, int max_ids) {
    if (ch_end < ch_start) ch_end = ch_start;
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT DISTINCT sermon_id FROM sermon_scriptures "
        "WHERE book_id=? AND chapter BETWEEN ? AND ? ORDER BY sermon_id ASC";
    if (sqlite3_prepare_v2(g_content, sql, -1, &st, NULL) != SQLITE_OK) return;
    sqlite3_bind_int(st, 1, book_id);
    sqlite3_bind_int(st, 2, ch_start);
    sqlite3_bind_int(st, 3, ch_end);
    while (sqlite3_step(st) == SQLITE_ROW && *count < max_ids) {
        int sid = sqlite3_column_int(st, 0);
        int dup = 0;
        for (int i = 0; i < *count; i++) {
            if (ids[i] == sid) { dup = 1; break; }
        }
        if (!dup) ids[(*count)++] = sid;
    }
    sqlite3_finalize(st);
}

/* Pick next candidate from pool: prefers unseen sermons, cycles cleanly when pick_another=1 */
static int pick_from_pool(const int *ids, int count, int current_id, int pick_another) {
    if (count <= 0) return 0;
    int cur_idx = -1;
    for (int i = 0; i < count; i++) {
        if (ids[i] == current_id) { cur_idx = i; break; }
    }
    int start = (pick_another && cur_idx >= 0) ? (cur_idx + 1) % count : 0;

    /* Pass 1: prefer unseen sermon (skipping current_id if possible) */
    for (int step = 0; step < count; step++) {
        int sid = ids[(start + step) % count];
        if (pick_another && count > 1 && sid == current_id) continue;
        if (!is_sermon_seen(sid)) return sid;
    }
    /* Pass 2: all in pool seen; cycle cleanly to next one */
    for (int step = 0; step < count; step++) {
        int sid = ids[(start + step) % count];
        if (pick_another && count > 1 && sid == current_id) continue;
        return sid;
    }
    return ids[0];
}

int db_get_daily_sermon(const char *iso_date, const LectionaryDay *lect, const PlanDay *plan,
                        int psalm_day, int pick_another, Sermon *out) {
    memset(out, 0, sizeof(*out));
    int current_id = 0;
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(g_state, "SELECT sermon_id FROM daily_sermon_map WHERE iso_date=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, iso_date, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) current_id = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }

    if (current_id > 0 && !pick_another) {
        if (db_get_sermon_by_id(current_id, out) == 0) return 0;
    }

    int pool[128];
    int n = 0;
    int chosen = 0;

    /* Tier 1: Exact verse-range matches across ALL of today's lectionary readings */
    if (lect) {
        for (int i = lect->count - 1; i >= 0; i--) {
            const PassageRef *r = &lect->readings[i];
            if (r->seg_count > 0) {
                for (int s = 0; s < r->seg_count; s++) {
                    const PassageSeg *seg = &r->segs[s];
                    collect_exact_sermons(seg->book_id, seg->ch_start, seg->v_start, seg->ch_end, seg->v_end, pool, &n, 128);
                }
            } else {
                collect_exact_sermons(r->book_id, r->ch_start, r->v_start, r->ch_end, r->v_end, pool, &n, 128);
            }
        }
        chosen = pick_from_pool(pool, n, current_id, pick_another);
    }

    /* Tier 2: Exact chapter matches on today's Bible-in-a-Year chapters (if lectionary had 0 exact matches) */
    if (!chosen && plan) {
        n = 0;
        for (int i = 0; i < plan->count; i++) {
            collect_exact_sermons(plan->book_ids[i], plan->chapters[i], 0, plan->chapters[i], 0, pool, &n, 128);
        }
        chosen = pick_from_pool(pool, n, current_id, pick_another);
    }

    /* Tier 3: Exact match on today's Daily Psalm */
    if (!chosen && psalm_day >= 1 && psalm_day <= 150) {
        n = 0;
        collect_exact_sermons(19, psalm_day, 0, psalm_day, 0, pool, &n, 128);
        chosen = pick_from_pool(pool, n, current_id, pick_another);
    }

    /* Tier 4: Last-resort same-chapter lectionary match */
    if (!chosen && lect) {
        n = 0;
        for (int i = lect->count - 1; i >= 0; i--) {
            const PassageRef *r = &lect->readings[i];
            if (r->seg_count > 0) {
                for (int s = 0; s < r->seg_count; s++) {
                    collect_chapter_sermons(r->segs[s].book_id, r->segs[s].ch_start, r->segs[s].ch_end, pool, &n, 128);
                }
            } else {
                collect_chapter_sermons(r->book_id, r->ch_start, r->ch_end, pool, &n, 128);
            }
        }
        chosen = pick_from_pool(pool, n, current_id, pick_another);
    }

    if (!chosen) chosen = 1;

    /* Pin sermon to iso_date and record in seen_sermons */
    if (sqlite3_prepare_v2(g_state, "INSERT OR REPLACE INTO daily_sermon_map(iso_date, sermon_id) VALUES(?, ?)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, iso_date, -1, SQLITE_STATIC);
        sqlite3_bind_int(st, 2, chosen);
        sqlite3_step(st);
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(g_state, "INSERT OR REPLACE INTO seen_sermons(sermon_id, shown_date) VALUES(?, ?)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, chosen);
        sqlite3_bind_text(st, 2, iso_date, -1, SQLITE_STATIC);
        sqlite3_step(st);
        sqlite3_finalize(st);
    }
    return db_get_sermon_by_id(chosen, out);
}

char *db_get_pd_commentary(const char *source, int book_id, int chapter) {
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT verse, body FROM commentaries "
        "WHERE source=? AND book_id=? AND chapter=? ORDER BY verse ASC";
    if (sqlite3_prepare_v2(g_content, sql, -1, &st, NULL) != SQLITE_OK) return NULL;
    sqlite3_bind_text(st, 1, source, -1, SQLITE_STATIC);
    sqlite3_bind_int(st, 2, book_id);
    sqlite3_bind_int(st, 3, chapter);

    size_t cap = 16384, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) { sqlite3_finalize(st); return NULL; }
    buf[0] = '\0';

    int rows = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        int v = sqlite3_column_int(st, 0);
        const char *txt = (const char *)sqlite3_column_text(st, 1);
        if (!txt || !*txt) continue;
        char hdr[48] = "";
        if (strcmp(source, "clarke") == 0 && v > 0 && strncmp(txt, "Verse ", 6) != 0) {
            snprintf(hdr, sizeof(hdr), "Verse %d\n", v);
        }
        size_t need = len + strlen(hdr) + strlen(txt) + 8;
        if (need > cap) {
            while (cap < need) cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) break;
            buf = nb;
        }
        if (rows > 0) {
            buf[len++] = '\n';
            buf[len++] = '\n';
        }
        if (hdr[0]) {
            size_t hl = strlen(hdr);
            memcpy(buf + len, hdr, hl);
            len += hl;
        }
        size_t tl = strlen(txt);
        memcpy(buf + len, txt, tl);
        len += tl;
        buf[len] = '\0';
        rows++;
    }
    sqlite3_finalize(st);
    if (rows == 0) {
        free(buf);
        return NULL;
    }
    return buf;
}

int db_get_ew_cache(int book_id, int chapter, CachedCommentary *out) {
    memset(out, 0, sizeof(*out));
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT title, body, etag, content_hash, fetched_at, updated_at "
        "FROM enduring_word_cache WHERE book_id=? AND chapter=?";
    if (sqlite3_prepare_v2(g_state, sql, -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, book_id);
    sqlite3_bind_int(st, 2, chapter);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        snprintf(out->title, sizeof(out->title), "%s", (const char *)sqlite3_column_text(st, 0));
        out->body = xstrdup((const char *)sqlite3_column_text(st, 1));
        snprintf(out->etag, sizeof(out->etag), "%s", (const char *)sqlite3_column_text(st, 2));
        snprintf(out->content_hash, sizeof(out->content_hash), "%s", (const char *)sqlite3_column_text(st, 3));
        snprintf(out->fetched_at, sizeof(out->fetched_at), "%s", (const char *)sqlite3_column_text(st, 4));
        snprintf(out->updated_at, sizeof(out->updated_at), "%s", (const char *)sqlite3_column_text(st, 5));
        rc = 0;
    }
    sqlite3_finalize(st);
    return rc;
}

int db_put_ew_cache(int book_id, int chapter, const char *title, const char *body,
                    const char *etag, const char *content_hash, int content_changed) {
    char ts[32];
    now_iso(ts, sizeof(ts));
    sqlite3_stmt *st = NULL;
    if (!content_changed) {
        /* Just update fetched_at timestamp */
        if (sqlite3_prepare_v2(g_state,
                "UPDATE enduring_word_cache SET fetched_at=?, etag=? WHERE book_id=? AND chapter=?",
                -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, ts, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 2, etag ? etag : "", -1, SQLITE_STATIC);
            sqlite3_bind_int(st, 3, book_id);
            sqlite3_bind_int(st, 4, chapter);
            sqlite3_step(st);
            sqlite3_finalize(st);
            return 0;
        }
        return -1;
    }
    const char *sql =
        "INSERT OR REPLACE INTO enduring_word_cache "
        "(book_id, chapter, title, body, etag, content_hash, fetched_at, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?)";
    if (sqlite3_prepare_v2(g_state, sql, -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_int(st, 1, book_id);
    sqlite3_bind_int(st, 2, chapter);
    sqlite3_bind_text(st, 3, title ? title : "", -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 4, body ? body : "", -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 5, etag ? etag : "", -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 6, content_hash ? content_hash : "", -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 7, ts, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 8, ts, -1, SQLITE_STATIC);
    int rc = (sqlite3_step(st) == SQLITE_DONE) ? 0 : -1;
    sqlite3_finalize(st);
    return rc;
}

int db_count_ew_cached(void) {
    sqlite3_stmt *st = NULL;
    int n = 0;
    if (sqlite3_prepare_v2(g_state, "SELECT COUNT(*) FROM enduring_word_cache", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    return n;
}

void db_free_ew_cache(CachedCommentary *c) {
    if (!c) return;
    free(c->body);
    c->body = NULL;
}
