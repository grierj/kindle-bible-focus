#ifndef DB_H
#define DB_H

#include <stdint.h>

#define MAX_LECT_READINGS 32
#define MAX_PASSAGE_SEGS  12
#define MAX_PLAN_CHAPTERS 12
#define MAX_TRANSLATIONS  8

typedef struct {
    int id;
    char name[32];
    char code[8];
    char ew_slug[32];
    char testament[4];
    int chapters;
} BookInfo;

typedef struct {
    char code[12];
    char name[64];
} TranslationInfo;

typedef struct {
    int book_id;
    int ch_start;
    int v_start; /* 0 = whole chapter */
    int ch_end;
    int v_end;
    int alt_idx; /* 0 for first 'or' alternative, 1 for second, etc. */
} PassageSeg;

typedef struct {
    char citation[96];
    int book_id;
    int ch_start;
    int v_start; /* 0 = whole chapter */
    int ch_end;
    int v_end;
    int seg_count;
    PassageSeg segs[MAX_PASSAGE_SEGS];
} PassageRef;

typedef struct {
    char lit_year;
    char slot_key[32];
    char season[32];
    char title[96];
    int count;
    PassageRef readings[MAX_LECT_READINGS];
} LectionaryDay;

typedef struct {
    int day_num;
    char label[96];
    int count;
    int book_ids[MAX_PLAN_CHAPTERS];
    int chapters[MAX_PLAN_CHAPTERS];
} PlanDay;

typedef struct {
    int id;
    char author[64];
    char title[192];
    char scripture[128];
    char delivered[128];
    char series[64];
    char *body; /* heap-allocated, free with free() */
} Sermon;

typedef struct {
    int book_id;
    int chapter;
    int verse;
    char *text; /* heap-allocated */
} VerseRow;

typedef struct {
    int count;
    VerseRow *rows;
} VerseList;

typedef struct {
    char title[192];
    char etag[128];
    char content_hash[32];
    char fetched_at[32];
    char updated_at[32];
    char *body; /* heap-allocated, NULL if not cached */
} CachedCommentary;

typedef struct {
    char translation[12];  /* "BSB" */
    char plan_id[24];      /* "gen_rev" or "chronological" */
    int  plan_day;         /* 1..365 */
    int  psalm_day;        /* 1..150 */
    int  show_psalm;       /* 0 or 1 */
    int  font_size;        /* 28, 33, 38, 44 */
    int  frontlight;       /* 0..4095 */
    int  ew_auto_sync;     /* 0 or 1 */
} UserSettings;

int  db_open(const char *content_db_path, const char *state_db_path);
void db_close(void);

int  db_get_book(int book_id, BookInfo *out);
int  db_get_translations(TranslationInfo *out, int max_out);

/* Load user settings from state.db (or defaults) and save back */
void db_load_settings(UserSettings *s);
void db_save_setting_str(const char *key, const char *val);
void db_save_setting_int(const char *key, int val);

/* Progress tracking (checkmarks) */
int  db_is_done(const char *item_key);
int  db_set_done(const char *item_key, int done);
int  db_set_done_many(const char *const *item_keys, int count, int done);

/* Lectionary lookup by (lit_year, slot_key) */
int  db_get_lectionary(char lit_year, const char *slot_key, LectionaryDay *out);

/* Reading plan lookup */
int  db_get_plan_day(const char *plan_id, int day_num, PlanDay *out);

/* Bible verses lookup */
int  db_get_passage(const char *translation, int book_id, int ch_start, int v_start, int ch_end, int v_end, VerseList *out);
int  db_get_chapter(const char *translation, int book_id, int chapter, VerseList *out);
void db_free_verses(VerseList *vl);

/* Spurgeon sermon matcher for a given date + lectionary/plan */
int  db_get_daily_sermon(const char *iso_date, const LectionaryDay *lect, const PlanDay *plan, int psalm_day, int pick_another, Sermon *out);
int  db_get_sermon_by_id(int sermon_id, Sermon *out);
void db_free_sermon(Sermon *s);

/* Public-domain commentaries from broadsheet.db ("clarke", "tdavid") */
char *db_get_pd_commentary(const char *source, int book_id, int chapter);

/* Enduring Word local cache in state.db */
int  db_get_ew_cache(int book_id, int chapter, CachedCommentary *out);
int  db_put_ew_cache(int book_id, int chapter, const char *title, const char *body,
                     const char *etag, const char *content_hash, int content_changed);
int  db_count_ew_cached(void);
void db_free_ew_cache(CachedCommentary *c);

#endif
