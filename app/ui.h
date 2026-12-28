#ifndef UI_H
#define UI_H

#include "db.h"
#include "fb.h"
#include "liturgical.h"
#include "kindle_input.h"

typedef enum {
    SCREEN_HOME = 0,
    SCREEN_READER,
    SCREEN_COMMENTARY,
    SCREEN_BROWSER_BOOKS,
    SCREEN_BROWSER_CHAPTERS,
    SCREEN_SETTINGS,
    SCREEN_SLEEP
} ScreenId;

typedef enum {
    READ_LECTIONARY_ONE = 0,
    READ_LECTIONARY_ALL,
    READ_PLAN_DAY,
    READ_PSALM,
    READ_CHAPTER,
    READ_SERMON
} ReaderKind;

typedef enum {
    COMM_ENDURING_WORD = 0,
    COMM_CLARKE,
    COMM_MATTHEW_HENRY,
    COMM_TDAVID
} CommentaryTab;

typedef struct {
    int year, month, day;
    LiturgicalDay lit;
    LectionaryDay lect;
    PlanDay plan;
    Sermon sermon;
    UserSettings settings;
    TranslationInfo translations[MAX_TRANSLATIONS];
    int translation_count;

    ScreenId screen;
    ScreenId return_screen;

    /* Reader state */
    ReaderKind read_kind;
    int read_lect_idx;
    int read_book_id;
    int read_chapter;
    int read_ch_start, read_v_start, read_ch_end, read_v_end;
    int read_is_excerpt;      /* 1 when showing a partial-chapter lectionary reading */
    int trans_dropdown_open;  /* 1 when translation picker dropdown is visible */
    int expanded_from_lect;   /* 1 when expanded from lectionary so user can return */
    ReaderKind prev_read_kind;
    int prev_read_lect_idx;
    int prev_read_page;
    char read_title[128];
    char read_progress_key[64];
    int page_idx;
    int page_count;
    int anchor_book, anchor_ch, anchor_verse;

    /* Commentary state */
    int comm_book_id;
    int comm_chapter;
    CommentaryTab comm_tab;
    int comm_page_idx;
    int comm_page_count;
    char comm_meta[128];

    /* Browser state */
    int browser_nt;           /* 0 = OT, 1 = NT */
    int browser_book_id;

    /* Transient status toast */
    char toast[128];
    int should_exit;
} AppState;

void ui_init(AppState *app);
void ui_free(AppState *app);
void ui_load_date(AppState *app, int year, int month, int day);

/* Render current screen and flush to display */
void ui_render(AppState *app, RefreshMode refresh);

/* Handle one touch / power / idle event */
void ui_handle_event(AppState *app, InputEvent ev);

/* Helpers for desktop preview generation */
void ui_open_lectionary_reading(AppState *app, int idx);
void ui_open_chapter(AppState *app, int book_id, int chapter);
void ui_open_sermon(AppState *app);
void ui_open_commentary(AppState *app, int book_id, int chapter, CommentaryTab tab);

#endif
