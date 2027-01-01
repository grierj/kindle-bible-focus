#include "ui.h"
#include "fb.h"
#include "font.h"
#include "sync.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================================
   Hit-target registry (rebuilt every render for zero UI/touch drift)
   ========================================================================= */
typedef enum {
    ACT_NONE = 0,
    ACT_PREV_DAY,
    ACT_TODAY,
    ACT_NEXT_DAY,
    ACT_OPEN_BROWSER,
    ACT_SYNC_TODAY,
    ACT_OPEN_SETTINGS,
    ACT_OPEN_LECT_ONE,
    ACT_OPEN_LECT_ALL,
    ACT_TOGGLE_LECT_DONE,
    ACT_OPEN_PLAN,
    ACT_COMPLETE_PLAN_NEXT,
    ACT_OPEN_PSALM,
    ACT_OPEN_PSALM_TDAVID,
    ACT_NEXT_PSALM,
    ACT_OPEN_SERMON,
    ACT_ANOTHER_SERMON,
    ACT_TOGGLE_SERMON_DONE,

    /* Reader / Commentary */
    ACT_GO_HOME,
    ACT_PAGE_PREV,
    ACT_PAGE_NEXT,
    ACT_TOGGLE_TRANS_MENU,
    ACT_PICK_TRANSLATION,
    ACT_CLOSE_TRANS_MENU,
    ACT_OPEN_NOTES,
    ACT_EXPAND_CHAPTER,
    ACT_EXPAND_TO,
    ACT_BACK_TO_LECT,
    ACT_CHAPTER_PREV,
    ACT_CHAPTER_NEXT,
    ACT_MARK_CURRENT_DONE,
    ACT_READER_RESTART,
    ACT_READER_FINISH,
    ACT_COMM_BACK,
    ACT_COMM_TAB,
    ACT_COMM_REFRESH_EW,

    /* Browser */
    ACT_BROWSER_TESTAMENT,
    ACT_BROWSER_BOOK,
    ACT_BROWSER_CHAPTER,

    /* Settings */
    ACT_SET_TRANSLATION,
    ACT_SET_PLAN,
    ACT_SET_PLAN_DAY,
    ACT_SET_PSALM_TOGGLE,
    ACT_SET_PSALM_DAY,
    ACT_SET_FONT_SIZE,
    ACT_SET_FRONTLIGHT,
    ACT_SLEEP_NOW,
    ACT_EXIT_APP
} ActionId;

typedef struct {
    int x, y, w, h;
    ActionId action;
    int p1;
    int p2;
} HitZone;

#define MAX_ZONES 128
static HitZone g_zones[MAX_ZONES];
static int g_zone_count = 0;

static void zones_clear(void) { g_zone_count = 0; }

static void zone_add(int x, int y, int w, int h, ActionId act, int p1, int p2) {
    if (g_zone_count >= MAX_ZONES) return;
    g_zones[g_zone_count++] = (HitZone){x, y, w, h, act, p1, p2};
}

static HitZone *zone_hit(int x, int y) {
    /* Reverse scan so foreground buttons win over background page zones */
    for (int i = g_zone_count - 1; i >= 0; i--) {
        HitZone *z = &g_zones[i];
        if (x >= z->x && x < z->x + z->w && y >= z->y && y < z->y + z->h) {
            return z;
        }
    }
    return NULL;
}

/* =========================================================================
   Paginated Document Engine (shared by Reader & Commentary screens)
   ========================================================================= */
typedef enum {
    LTYPE_TEXT = 0,
    LTYPE_HEADING,
    LTYPE_TITLE,
    LTYPE_SUBTITLE,
    LTYPE_RULE,
    LTYPE_GAP
} LineType;

typedef struct {
    LineType type;
    FontStyle font;
    int px;
    int line_h;
    int indent;
    int book_id;
    int chapter;
    int verse;      /* >0 on first line of a verse */
    int can_expand; /* 1 on passage heading lines to render inline [Expand] button */
    char vnum[10];  /* rendered as crisp bold superscript/prefix on first line */
    char *text;
} DocLine;

typedef struct {
    DocLine *lines;
    int count;
    int cap;
    int *page_starts; /* line index of start of each page */
    int page_count;
} LayoutDoc;

static LayoutDoc g_doc;
static LayoutDoc g_comm_doc;

static void doc_free(LayoutDoc *d) {
    for (int i = 0; i < d->count; i++) free(d->lines[i].text);
    free(d->lines);
    free(d->page_starts);
    memset(d, 0, sizeof(*d));
}

static void doc_push_line(LayoutDoc *d, LineType type, FontStyle font, int px, int line_h,
                          int indent, int book_id, int chapter, int verse,
                          const char *vnum, const char *txt, int len) {
    if (d->count >= d->cap) {
        d->cap = d->cap ? d->cap * 2 : 256;
        d->lines = (DocLine *)realloc(d->lines, (size_t)d->cap * sizeof(DocLine));
    }
    DocLine *ln = &d->lines[d->count++];
    memset(ln, 0, sizeof(*ln));
    ln->type = type;
    ln->font = font;
    ln->px = px;
    ln->line_h = line_h;
    ln->indent = indent;
    ln->book_id = book_id;
    ln->chapter = chapter;
    ln->verse = verse;
    if (vnum && *vnum) snprintf(ln->vnum, sizeof(ln->vnum), "%s", vnum);
    if (txt && len > 0) {
        ln->text = (char *)malloc((size_t)len + 1);
        memcpy(ln->text, txt, (size_t)len);
        ln->text[len] = '\0';
    }
}

static void doc_add_wrapped(LayoutDoc *d, LineType type, FontStyle font, int px, int line_h,
                            int max_w, int indent, int book_id, int chapter, int verse,
                            const char *vnum, const char *utf8) {
    if (!utf8 || !*utf8) return;
    int vnum_w = (vnum && *vnum) ? (font_measure(FONT_SANS_BOLD, px * 68 / 100, vnum) + 12) : 0;
    const char *p = utf8;
    int first = 1;

    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;

        int avail = max_w - indent - (first ? vnum_w : 0);
        if (avail < 120) avail = 120;

        const char *start = p;
        const char *last_sp = NULL;
        const char *q = p;

        while (*q && *q != '\n') {
            /* Advance one UTF-8 character */
            const char *next = q + 1;
            while ((*next & 0xC0) == 0x80) next++;
            if (*q == ' ') last_sp = q;

            int w = font_measure_n(font, px, start, (int)(next - start));
            if (w > avail && q > start) {
                if (last_sp && last_sp > start) q = last_sp;
                break;
            }
            q = next;
        }
        int len = (int)(q - start);
        while (len > 0 && start[len - 1] == ' ') len--;
        doc_push_line(d, type, font, px, line_h, indent, book_id, chapter, verse,
                      first ? vnum : "", start, len);
        first = 0;
        p = q;
        if (*p == '\n') p++;
    }
}

static void doc_add_prose(LayoutDoc *d, const char *body, int body_px, int max_w, int book_id, int chapter) {
    if (!body) return;
    int line_h = body_px * 142 / 100;
    const char *p = body;
    while (*p) {
        while (*p == '\n' || *p == '\r') p++;
        if (!*p) break;
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        char *para = (char *)malloc(len + 1);
        memcpy(para, p, len);
        para[len] = '\0';

        /* Trim trailing CR/space */
        while (len > 0 && (para[len - 1] == '\r' || para[len - 1] == ' ')) para[--len] = '\0';

        if (len > 0) {
            if (strncmp(para, "## ", 3) == 0) {
                doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, body_px / 2, 0, book_id, chapter, 0, "", "", 0);
                doc_add_wrapped(d, LTYPE_HEADING, FONT_SERIF_BOLD, body_px + 2, (body_px + 2) * 135 / 100,
                                max_w, 0, book_id, chapter, 0, "", para + 3);
                doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, body_px / 3, 0, book_id, chapter, 0, "", "", 0);
            } else if (strncmp(para, "Verse ", 6) == 0 && len < 20) {
                doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, body_px / 2, 0, book_id, chapter, 0, "", "", 0);
                doc_add_wrapped(d, LTYPE_HEADING, FONT_SANS_BOLD, body_px - 2, (body_px - 2) * 135 / 100,
                                max_w, 0, book_id, chapter, 0, "", para);
            } else {
                doc_add_wrapped(d, LTYPE_TEXT, FONT_SERIF_REG, body_px, line_h,
                                max_w, 0, book_id, chapter, 0, "", para);
                doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, body_px * 45 / 100, 0, book_id, chapter, 0, "", "", 0);
            }
        }
        free(para);
        if (!end) break;
        p = end + 1;
    }
}

static void doc_paginate(LayoutDoc *d, int page_height) {
    free(d->page_starts);
    d->page_starts = NULL;
    d->page_count = 0;
    if (d->count == 0) return;

    int cap = 32;
    d->page_starts = (int *)malloc((size_t)cap * sizeof(int));
    int i = 0;
    while (i < d->count) {
        /* Skip leading blank gaps at the top of a page */
        while (i < d->count && d->lines[i].type == LTYPE_GAP) i++;
        if (i >= d->count) break;

        if (d->page_count >= cap) {
            cap *= 2;
            d->page_starts = (int *)realloc(d->page_starts, (size_t)cap * sizeof(int));
        }
        d->page_starts[d->page_count++] = i;

        int y = 0;
        while (i < d->count) {
            int lh = d->lines[i].line_h;
            if (y > 0 && y + lh > page_height) break;
            y += lh;
            i++;
        }
    }
    if (d->page_count == 0) {
        d->page_starts[0] = 0;
        d->page_count = 1;
    }
}

static int doc_find_page_for_anchor(const LayoutDoc *d, int book_id, int chapter, int verse) {
    if (d->page_count <= 1 || book_id <= 0) return 0;
    int target_line = 0;
    for (int i = 0; i < d->count; i++) {
        if (d->lines[i].book_id == book_id && d->lines[i].chapter == chapter &&
            d->lines[i].verse >= verse && d->lines[i].verse > 0) {
            target_line = i;
            break;
        }
    }
    for (int p = d->page_count - 1; p >= 0; p--) {
        if (d->page_starts[p] <= target_line) return p;
    }
    return 0;
}

static void doc_draw_page(const LayoutDoc *d, int page_idx, int x0, int y0, int max_w) {
    if (page_idx < 0 || page_idx >= d->page_count) return;
    int start = d->page_starts[page_idx];
    int end = (page_idx + 1 < d->page_count) ? d->page_starts[page_idx + 1] : d->count;
    int y = y0;

    for (int i = start; i < end; i++) {
        const DocLine *ln = &d->lines[i];
        int baseline = y + ln->px;
        if (ln->type == LTYPE_GAP) {
            y += ln->line_h;
            continue;
        }
        if (ln->type == LTYPE_RULE) {
            fb_hline(x0 + 120, y + ln->line_h / 2, max_w - 240, 2, COL_LIGHT);
            y += ln->line_h;
            continue;
        }
        if (ln->type == LTYPE_TITLE) {
            font_draw_centered(ln->font, ln->px, x0, x0 + max_w, baseline, COL_BLACK, ln->text ? ln->text : "");
        } else if (ln->type == LTYPE_SUBTITLE) {
            font_draw_centered(ln->font, ln->px, x0, x0 + max_w, baseline, COL_GRAY, ln->text ? ln->text : "");
        } else if (ln->can_expand && ln->book_id > 0 && ln->chapter > 0) {
            int btn_w = 148;
            int btn_h = 46;
            int bx = x0 + max_w - btn_w;
            int by = y + (ln->line_h - btn_h) / 2 - 4;
            if (ln->text) {
                font_draw_ellipsize(ln->font, ln->px, x0 + ln->indent, baseline, max_w - btn_w - 18, COL_BLACK, ln->text);
            }
            fb_draw_rounded_rect(bx, by, btn_w, btn_h, 8, COL_FAINT, COL_BLACK);
            font_draw_centered(FONT_SANS_BOLD, 23, bx + 4, bx + btn_w - 4, by + btn_h / 2 + 8, COL_BLACK, "Expand");
            /* Pack (book_id, chapter) into p1, verse into p2 */
            zone_add(bx - 8, by - 8, btn_w + 16, btn_h + 16, ACT_EXPAND_TO,
                     (ln->book_id << 16) | (ln->chapter & 0xFFFF), ln->verse);
        } else {
            int tx = x0 + ln->indent;
            if (ln->vnum[0]) {
                int vpx = ln->px * 68 / 100;
                int adv = font_draw(FONT_SANS_BOLD, vpx, tx, baseline - ln->px * 22 / 100, COL_GRAY, ln->vnum, x0 + max_w);
                tx = adv + 10;
            }
            if (ln->text) {
                font_draw(ln->font, ln->px, tx, baseline, COL_BLACK, ln->text, x0 + max_w + 8);
            }
        }
        y += ln->line_h;
    }
}

/* =========================================================================
   Layout builders for Reader & Commentary
   ========================================================================= */
#define READER_MARGIN_X 68
#define READER_CONTENT_W (SCREEN_W - READER_MARGIN_X * 2)
#define READER_TOP_Y 126
#define READER_BOTTOM_Y 1338

static void add_verses_to_doc(LayoutDoc *d, const char *heading, const VerseList *vl, int body_px, int show_expand) {
    if (heading && *heading) {
        int b = vl->count > 0 ? vl->rows[0].book_id : 0;
        int c = vl->count > 0 ? vl->rows[0].chapter : 0;
        int v = vl->count > 0 ? vl->rows[0].verse : 1;
        if (show_expand && b > 0 && c > 0) {
            doc_push_line(d, LTYPE_HEADING, FONT_SERIF_BOLD, body_px + 6, (body_px + 6) * 145 / 100,
                          0, b, c, v, "", heading, (int)strlen(heading));
            d->lines[d->count - 1].can_expand = 1;
        } else {
            doc_add_wrapped(d, LTYPE_HEADING, FONT_SERIF_BOLD, body_px + 6, (body_px + 6) * 140 / 100,
                            READER_CONTENT_W, 0, b, c, 0, "", heading);
        }
        doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, 14, 0, 0, 0, 0, "", "", 0);
    }
    int line_h = body_px * 145 / 100;
    int prev_ch = -1;
    for (int i = 0; i < vl->count; i++) {
        const VerseRow *r = &vl->rows[i];
        if (prev_ch != -1 && r->chapter != prev_ch) {
            char ch_hdr[48];
            BookInfo bi;
            db_get_book(r->book_id, &bi);
            snprintf(ch_hdr, sizeof(ch_hdr), "%s %d", bi.name, r->chapter);
            doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, 18, 0, r->book_id, r->chapter, 0, "", "", 0);
            doc_add_wrapped(d, LTYPE_HEADING, FONT_SERIF_BOLD, body_px + 4, (body_px + 4) * 140 / 100,
                            READER_CONTENT_W, 0, r->book_id, r->chapter, 0, "", ch_hdr);
            doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, 10, 0, r->book_id, r->chapter, 0, "", "", 0);
        }
        prev_ch = r->chapter;
        char vnum[10];
        snprintf(vnum, sizeof(vnum), "%d", r->verse);
        doc_add_wrapped(d, LTYPE_TEXT, FONT_SERIF_REG, body_px, line_h,
                        READER_CONTENT_W, 0, r->book_id, r->chapter, r->verse, vnum, r->text);
        doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, body_px, body_px * 32 / 100, 0, r->book_id, r->chapter, r->verse, "", "", 0);
    }
}

static void extract_alt_label(const char *citation, int alt_idx, char *out, size_t out_sz) {
    if (!citation || !*citation) {
        if (out_sz > 0) out[0] = '\0';
        return;
    }
    const char *seg_start = citation;
    int cur = 0;
    const char *p = citation;
    while (*p) {
        if (isspace((unsigned char)p[0]) &&
            (p[1] == 'o' || p[1] == 'O') &&
            (p[2] == 'r' || p[2] == 'R') &&
            isspace((unsigned char)p[3])) {
            if (cur == alt_idx) {
                const char *s = seg_start;
                const char *e = p;
                while (s < e && isspace((unsigned char)*s)) s++;
                while (e > s && isspace((unsigned char)e[-1])) e--;
                size_t len = (size_t)(e - s);
                if (len >= out_sz) len = out_sz - 1;
                memcpy(out, s, len);
                out[len] = '\0';
                return;
            }
            cur++;
            p += 4;
            while (*p && isspace((unsigned char)*p)) p++;
            seg_start = p;
            continue;
        }
        p++;
    }
    if (cur == alt_idx) {
        const char *s = seg_start;
        while (*s && isspace((unsigned char)*s)) s++;
        const char *e = s + strlen(s);
        while (e > s && isspace((unsigned char)e[-1])) e--;
        size_t len = (size_t)(e - s);
        if (len >= out_sz) len = out_sz - 1;
        memcpy(out, s, len);
        out[len] = '\0';
        return;
    }
    snprintf(out, out_sz, "%s", citation);
}

static void add_passage_ref_to_doc(LayoutDoc *d, const PassageRef *r, const char *translation, int px) {
    int count = r->seg_count > 0 ? r->seg_count : 1;
    int groups_rendered = 0;
    int prev_alt = -1;
    int prev_book = -1;
    int prev_ch = -1;

    for (int s = 0; s < count; s++) {
        PassageSeg seg;
        if (r->seg_count > 0) {
            seg = r->segs[s];
        } else {
            seg.book_id  = r->book_id;
            seg.ch_start = r->ch_start;
            seg.v_start  = r->v_start;
            seg.ch_end   = r->ch_end;
            seg.v_end    = r->v_end;
            seg.alt_idx  = 0;
        }

        VerseList vl;
        db_get_passage(translation, seg.book_id, seg.ch_start, seg.v_start, seg.ch_end, seg.v_end, &vl);
        if (vl.count == 0) {
            db_free_verses(&vl);
            continue;
        }

        if (seg.alt_idx != prev_alt) {
            if (groups_rendered > 0) {
                doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, px, 12, 0, seg.book_id, seg.ch_start, 0, "", "", 0);
                doc_add_wrapped(d, LTYPE_SUBTITLE, FONT_SERIF_ITALIC, px - 2, (px - 2) * 140 / 100,
                                READER_CONTENT_W, 0, seg.book_id, seg.ch_start, 0, "", "— or —");
                doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, px, 12, 0, seg.book_id, seg.ch_start, 0, "", "", 0);
            }
            char heading[96];
            extract_alt_label(r->citation, seg.alt_idx, heading, sizeof(heading));
            add_verses_to_doc(d, heading, &vl, px, 1);
            groups_rendered++;
            prev_alt = seg.alt_idx;
        } else if (seg.book_id == prev_book && seg.ch_start == prev_ch) {
            /* Non-contiguous verses in the same chapter (e.g. "2:1-2, 12-17") */
            doc_add_wrapped(d, LTYPE_SUBTITLE, FONT_SANS_REG, px - 6, (px - 6) * 130 / 100,
                            READER_CONTENT_W, 0, seg.book_id, seg.ch_start, 0, "", "•  •  •");
            doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, px, 8, 0, seg.book_id, seg.ch_start, 0, "", "", 0);
            add_verses_to_doc(d, NULL, &vl, px, 0);
        } else {
            /* Continuation in another chapter or book within the same alternative */
            BookInfo bi;
            char ch_hdr[64];
            if (db_get_book(seg.book_id, &bi) == 0) {
                snprintf(ch_hdr, sizeof(ch_hdr), "%s %d", bi.name, seg.ch_start);
            } else {
                snprintf(ch_hdr, sizeof(ch_hdr), "Chapter %d", seg.ch_start);
            }
            doc_push_line(d, LTYPE_GAP, FONT_SERIF_REG, px, 16, 0, seg.book_id, seg.ch_start, 0, "", "", 0);
            add_verses_to_doc(d, ch_hdr, &vl, px, 1);
        }

        prev_book = seg.book_id;
        prev_ch = vl.rows[vl.count - 1].chapter;
        db_free_verses(&vl);
    }
}

static void rebuild_reader_doc(AppState *app, int preserve_anchor) {
    int saved_b = app->anchor_book, saved_c = app->anchor_ch, saved_v = app->anchor_verse;
    int old_pages = g_doc.page_count > 0 ? g_doc.page_count : 1;
    int old_idx = app->page_idx;

    doc_free(&g_doc);
    int px = app->settings.font_size;
    int body_top = READER_TOP_Y;
    int page_h = READER_BOTTOM_Y - body_top;

    if (app->read_kind == READ_SERMON) {
        doc_add_wrapped(&g_doc, LTYPE_TITLE, FONT_DISPLAY_BOLD, px + 10, (px + 10) * 130 / 100,
                        READER_CONTENT_W, 0, 0, 0, 0, "", app->sermon.title);
        doc_push_line(&g_doc, LTYPE_GAP, FONT_SERIF_REG, px, 10, 0, 0, 0, 0, "", "", 0);
        char sub[256];
        snprintf(sub, sizeof(sub), "%s  ·  %s", app->sermon.author, app->sermon.scripture);
        doc_add_wrapped(&g_doc, LTYPE_SUBTITLE, FONT_SERIF_ITALIC, px - 4, (px - 4) * 135 / 100,
                        READER_CONTENT_W, 0, 0, 0, 0, "", sub);
        if (app->sermon.delivered[0]) {
            doc_add_wrapped(&g_doc, LTYPE_SUBTITLE, FONT_SANS_REG, px - 8, (px - 8) * 135 / 100,
                            READER_CONTENT_W, 0, 0, 0, 0, "", app->sermon.delivered);
        }
        doc_push_line(&g_doc, LTYPE_RULE, FONT_SERIF_REG, px, 28, 0, 0, 0, 0, "", "", 0);
        doc_add_prose(&g_doc, app->sermon.body, px, READER_CONTENT_W, 0, 0);
    } else if (app->read_kind == READ_LECTIONARY_ONE) {
        if (app->read_lect_idx >= 0 && app->read_lect_idx < app->lect.count) {
            add_passage_ref_to_doc(&g_doc, &app->lect.readings[app->read_lect_idx], app->settings.translation, px);
        } else {
            VerseList vl;
            db_get_passage(app->settings.translation, app->read_book_id,
                           app->read_ch_start, app->read_v_start, app->read_ch_end, app->read_v_end, &vl);
            add_verses_to_doc(&g_doc, app->read_title, &vl, px, 1);
            db_free_verses(&vl);
        }
    } else if (app->read_kind == READ_LECTIONARY_ALL) {
        for (int i = 0; i < app->lect.count; i++) {
            const PassageRef *r = &app->lect.readings[i];
            if (i > 0) doc_push_line(&g_doc, LTYPE_RULE, FONT_SERIF_REG, px, 36, 0, r->book_id, r->ch_start, 0, "", "", 0);
            add_passage_ref_to_doc(&g_doc, r, app->settings.translation, px);
        }
    } else if (app->read_kind == READ_PLAN_DAY) {
        for (int i = 0; i < app->plan.count; i++) {
            BookInfo bi;
            db_get_book(app->plan.book_ids[i], &bi);
            char hdr[64];
            snprintf(hdr, sizeof(hdr), "%s %d", bi.name, app->plan.chapters[i]);
            VerseList vl;
            db_get_chapter(app->settings.translation, app->plan.book_ids[i], app->plan.chapters[i], &vl);
            if (i > 0) doc_push_line(&g_doc, LTYPE_RULE, FONT_SERIF_REG, px, 36, 0, bi.id, app->plan.chapters[i], 0, "", "", 0);
            add_verses_to_doc(&g_doc, hdr, &vl, px, 0);
            db_free_verses(&vl);
        }
    } else { /* READ_CHAPTER or READ_PSALM */
        BookInfo bi;
        db_get_book(app->read_book_id, &bi);
        char hdr[64];
        snprintf(hdr, sizeof(hdr), "%s %d", bi.name, app->read_chapter);
        VerseList vl;
        db_get_chapter(app->settings.translation, app->read_book_id, app->read_chapter, &vl);
        add_verses_to_doc(&g_doc, hdr, &vl, px, 0);
        db_free_verses(&vl);
    }

    doc_paginate(&g_doc, page_h);
    app->page_count = g_doc.page_count;
    if (preserve_anchor) {
        if (saved_b > 0 && saved_v > 0) {
            app->page_idx = doc_find_page_for_anchor(&g_doc, saved_b, saved_c, saved_v);
        } else {
            app->page_idx = (old_idx * app->page_count) / old_pages;
        }
    } else {
        app->page_idx = 0;
    }
    if (app->page_idx >= app->page_count) app->page_idx = app->page_count - 1;
    if (app->page_idx < 0) app->page_idx = 0;
}

static void update_reader_anchor(AppState *app) {
    if (app->page_idx < 0 || app->page_idx >= g_doc.page_count) return;
    int start = g_doc.page_starts[app->page_idx];
    int end = (app->page_idx + 1 < g_doc.page_count) ? g_doc.page_starts[app->page_idx + 1] : g_doc.count;
    for (int i = start; i < end; i++) {
        if (g_doc.lines[i].book_id > 0) {
            app->anchor_book  = g_doc.lines[i].book_id;
            app->anchor_ch    = g_doc.lines[i].chapter;
            app->anchor_verse = g_doc.lines[i].verse;
            return;
        }
    }
}

static void rebuild_commentary_doc(AppState *app) {
    doc_free(&g_comm_doc);
    int px = app->settings.font_size - 2;
    if (px < 26) px = 26;
    BookInfo bi;
    db_get_book(app->comm_book_id, &bi);
    app->comm_meta[0] = '\0';

    if (app->comm_tab == COMM_ENDURING_WORD) {
        CachedCommentary cc;
        if (db_get_ew_cache(app->comm_book_id, app->comm_chapter, &cc) == 0 && cc.body) {
            snprintf(app->comm_meta, sizeof(app->comm_meta), "Enduring Word · Cached %s", cc.fetched_at);
            doc_add_wrapped(&g_comm_doc, LTYPE_TITLE, FONT_DISPLAY_BOLD, px + 6, (px + 6) * 130 / 100,
                            READER_CONTENT_W, 0, bi.id, app->comm_chapter, 0, "", cc.title);
            doc_push_line(&g_comm_doc, LTYPE_RULE, FONT_SERIF_REG, px, 24, 0, bi.id, app->comm_chapter, 0, "", "", 0);
            doc_add_prose(&g_comm_doc, cc.body, px, READER_CONTENT_W, bi.id, app->comm_chapter);
            db_free_ew_cache(&cc);
        } else {
            snprintf(app->comm_meta, sizeof(app->comm_meta), "Not cached yet · Connect Wi-Fi & tap Refresh");
            char msg[512];
            snprintf(msg, sizeof(msg),
                     "Enduring Word commentary for %s %d is not in your local cache yet.\n\n"
                     "Tap 'Refresh' above while connected to Wi-Fi to download and cache it permanently.\n\n"
                     "Meanwhile, Adam Clarke and Matthew Henry's full commentaries%s are already stored locally — tap their tabs above!",
                     bi.name, app->comm_chapter,
                     app->comm_book_id == 19 ? " (plus Spurgeon's Treasury of David)" : "");
            doc_add_prose(&g_comm_doc, msg, px, READER_CONTENT_W, bi.id, app->comm_chapter);
        }
    } else if (app->comm_tab == COMM_CLARKE) {
        snprintf(app->comm_meta, sizeof(app->comm_meta), "Adam Clarke's Commentary (Public Domain · Local)");
        char *txt = db_get_pd_commentary("clarke", app->comm_book_id, app->comm_chapter);
        if (txt) {
            char hdr[96];
            snprintf(hdr, sizeof(hdr), "Adam Clarke on %s %d", bi.name, app->comm_chapter);
            doc_add_wrapped(&g_comm_doc, LTYPE_TITLE, FONT_DISPLAY_BOLD, px + 6, (px + 6) * 130 / 100,
                            READER_CONTENT_W, 0, bi.id, app->comm_chapter, 0, "", hdr);
            doc_push_line(&g_comm_doc, LTYPE_RULE, FONT_SERIF_REG, px, 24, 0, bi.id, app->comm_chapter, 0, "", "", 0);
            doc_add_prose(&g_comm_doc, txt, px, READER_CONTENT_W, bi.id, app->comm_chapter);
            free(txt);
        } else {
            doc_add_prose(&g_comm_doc, "No Adam Clarke notes found for this chapter.", px, READER_CONTENT_W, bi.id, app->comm_chapter);
        }
    } else if (app->comm_tab == COMM_MATTHEW_HENRY) {
        snprintf(app->comm_meta, sizeof(app->comm_meta), "Matthew Henry's Complete Commentary (Public Domain · Local)");
        char *txt = db_get_pd_commentary("mhc", app->comm_book_id, app->comm_chapter);
        if (txt) {
            char hdr[96];
            snprintf(hdr, sizeof(hdr), "Matthew Henry on %s %d", bi.name, app->comm_chapter);
            doc_add_wrapped(&g_comm_doc, LTYPE_TITLE, FONT_DISPLAY_BOLD, px + 6, (px + 6) * 130 / 100,
                            READER_CONTENT_W, 0, bi.id, app->comm_chapter, 0, "", hdr);
            doc_push_line(&g_comm_doc, LTYPE_RULE, FONT_SERIF_REG, px, 24, 0, bi.id, app->comm_chapter, 0, "", "", 0);
            doc_add_prose(&g_comm_doc, txt, px, READER_CONTENT_W, bi.id, app->comm_chapter);
            free(txt);
        } else {
            doc_add_prose(&g_comm_doc, "No Matthew Henry notes found for this chapter.", px, READER_CONTENT_W, bi.id, app->comm_chapter);
        }
    } else {
        snprintf(app->comm_meta, sizeof(app->comm_meta), "Spurgeon's Treasury of David (Public Domain · Local)");
        char *txt = db_get_pd_commentary("tdavid", app->comm_book_id, app->comm_chapter);
        if (txt) {
            char hdr[96];
            snprintf(hdr, sizeof(hdr), "Treasury of David · Psalm %d", app->comm_chapter);
            doc_add_wrapped(&g_comm_doc, LTYPE_TITLE, FONT_DISPLAY_BOLD, px + 6, (px + 6) * 130 / 100,
                            READER_CONTENT_W, 0, bi.id, app->comm_chapter, 0, "", hdr);
            doc_push_line(&g_comm_doc, LTYPE_RULE, FONT_SERIF_REG, px, 24, 0, bi.id, app->comm_chapter, 0, "", "", 0);
            doc_add_prose(&g_comm_doc, txt, px, READER_CONTENT_W, bi.id, app->comm_chapter);
            free(txt);
        } else {
            doc_add_prose(&g_comm_doc, "Treasury of David covers the 150 Psalms.", px, READER_CONTENT_W, bi.id, app->comm_chapter);
        }
    }

    doc_paginate(&g_comm_doc, READER_BOTTOM_Y - (READER_TOP_Y + 76));
    app->comm_page_count = g_comm_doc.page_count;
    app->comm_page_idx = 0;
}

/* =========================================================================
   Public navigation helpers
   ========================================================================= */
void ui_load_date(AppState *app, int year, int month, int day) {
    app->year = year;
    app->month = month;
    app->day = day;
    liturgical_compute(year, month, day, &app->lit);
    db_get_lectionary(app->lit.lit_year, app->lit.slot_key, &app->lect);
    db_get_plan_day(app->settings.plan_id, app->settings.plan_day, &app->plan);
    db_free_sermon(&app->sermon);
    db_get_daily_sermon(app->lit.iso_date, &app->lect, &app->plan, app->settings.psalm_day, 0, &app->sermon);
}

void ui_init(AppState *app) {
    memset(app, 0, sizeof(*app));
    db_load_settings(&app->settings);
    app->translation_count = db_get_translations(app->translations, MAX_TRANSLATIONS);
    kindle_set_frontlight(app->settings.frontlight);

    int y, m, d;
    date_today(&y, &m, &d);
    ui_load_date(app, y, m, d);
    app->screen = SCREEN_HOME;
}

void ui_free(AppState *app) {
    doc_free(&g_doc);
    doc_free(&g_comm_doc);
    db_free_sermon(&app->sermon);
}

void ui_open_lectionary_reading(AppState *app, int idx) {
    if (idx < 0 || idx >= app->lect.count) return;
    const PassageRef *r = &app->lect.readings[idx];
    app->screen = SCREEN_READER;
    app->read_kind = READ_LECTIONARY_ONE;
    app->read_lect_idx = idx;
    app->read_book_id = r->book_id;
    app->read_chapter = r->ch_start;
    app->read_ch_start = r->ch_start;
    app->read_v_start  = r->v_start;
    app->read_ch_end   = r->ch_end;
    app->read_v_end    = r->v_end;
    app->read_is_excerpt = (r->v_start > 0 || r->v_end > 0) ? 1 : 0;
    app->expanded_from_lect = 0;
    app->trans_dropdown_open = 0;
    snprintf(app->read_title, sizeof(app->read_title), "%s", r->citation);
    snprintf(app->read_progress_key, sizeof(app->read_progress_key), "lect:%s:%d", app->lit.iso_date, idx);
    app->anchor_book = r->book_id;
    app->anchor_ch = r->ch_start;
    app->anchor_verse = r->v_start > 0 ? r->v_start : 1;
    rebuild_reader_doc(app, 0);
}

void ui_open_chapter(AppState *app, int book_id, int chapter) {
    BookInfo bi;
    if (db_get_book(book_id, &bi) != 0) return;
    if (chapter < 1) chapter = 1;
    if (chapter > bi.chapters) chapter = bi.chapters;
    app->screen = SCREEN_READER;
    app->read_kind = READ_CHAPTER;
    app->read_book_id = book_id;
    app->read_chapter = chapter;
    app->read_ch_start = chapter;
    app->read_v_start = 0;
    app->read_ch_end = chapter;
    app->read_v_end = 0;
    app->read_is_excerpt = 0;
    app->expanded_from_lect = 0;
    app->trans_dropdown_open = 0;
    snprintf(app->read_title, sizeof(app->read_title), "%s %d", bi.name, chapter);
    app->read_progress_key[0] = '\0';
    app->anchor_book = book_id;
    app->anchor_ch = chapter;
    app->anchor_verse = 1;
    rebuild_reader_doc(app, 0);
}

void ui_open_sermon(AppState *app) {
    app->screen = SCREEN_READER;
    app->read_kind = READ_SERMON;
    app->read_book_id = 0;
    app->read_chapter = 0;
    app->read_is_excerpt = 0;
    snprintf(app->read_title, sizeof(app->read_title), "Spurgeon · %.110s", app->sermon.scripture);
    snprintf(app->read_progress_key, sizeof(app->read_progress_key), "sermon:%s", app->lit.iso_date);
    rebuild_reader_doc(app, 0);
}

void ui_open_commentary(AppState *app, int book_id, int chapter, CommentaryTab tab) {
    if (app->screen != SCREEN_COMMENTARY) {
        app->return_screen = app->screen;
    }
    app->trans_dropdown_open = 0;
    app->screen = SCREEN_COMMENTARY;
    app->comm_book_id = book_id;
    app->comm_chapter = chapter;
    app->comm_tab = tab;

    /* On Enduring Word tab, if not cached yet, try an immediate polite fetch! */
    if (tab == COMM_ENDURING_WORD) {
        CachedCommentary cc;
        if (db_get_ew_cache(book_id, chapter, &cc) != 0) {
            /* Show quick status banner while fetching */
            BookInfo bi;
            db_get_book(book_id, &bi);
            char msg[128];
            snprintf(msg, sizeof(msg), "Fetching Enduring Word (%s %d)...", bi.name, chapter);
            fb_fill_rect(120, 660, SCREEN_W - 240, 110, COL_WHITE);
            fb_draw_rect(120, 660, SCREEN_W - 240, 110, 3, COL_BLACK);
            font_draw_centered(FONT_SANS_BOLD, 28, 130, SCREEN_W - 130, 725, COL_BLACK, msg);
            fb_flush_region(120, 660, SCREEN_W - 240, 110, REFRESH_FAST);

            char st[128] = "";
            sync_enduring_word_chapter(book_id, chapter, st, sizeof(st));
            snprintf(app->toast, sizeof(app->toast), "%s", st);
        } else {
            db_free_ew_cache(&cc);
        }
    }
    rebuild_commentary_doc(app);
}

/* =========================================================================
   Screen Renderers
   ========================================================================= */
static void draw_button(int x, int y, int w, int h, const char *label, int filled, ActionId act, int p1, int p2) {
    fb_draw_rounded_rect(x, y, w, h, 10, filled ? COL_BLACK : COL_WHITE, COL_BLACK);
    font_draw_centered(FONT_SANS_BOLD, 25, x + 6, x + w - 6, y + h / 2 + 9,
                       filled ? COL_WHITE : COL_BLACK, label);
    if (act != ACT_NONE) zone_add(x, y, w, h, act, p1, p2);
}

static void render_home(AppState *app) {
    fb_clear(COL_WHITE);
    const int M = 56;
    const int W = SCREEN_W - M * 2;

    /* Top utility strip: Liturgical Year, Battery, Frontlight */
    int batt = kindle_get_battery();
    char meta_l[64], meta_r[64];
    snprintf(meta_l, sizeof(meta_l), "RCL YEAR %c  ·  %s", app->lit.lit_year, app->lit.season);
    snprintf(meta_r, sizeof(meta_r), "%s  ·  Bat %d%%", app->settings.translation, batt);
    font_draw(FONT_SANS_BOLD, 22, M, 48, COL_GRAY, meta_l, SCREEN_W / 2 + 120);
    font_draw_right(FONT_SANS_REG, 22, SCREEN_W - M, 48, COL_GRAY, meta_r);

    /* Classic Broadsheet Masthead */
    fb_hline(M, 66, W, 4, COL_BLACK);
    fb_hline(M, 74, W, 1, COL_BLACK);
    font_draw_centered(FONT_DISPLAY_BOLD, 62, M, SCREEN_W - M, 146, COL_BLACK, "THE DAILY WORD");
    font_draw_centered(FONT_SERIF_ITALIC, 28, M, SCREEN_W - M, 188, COL_DARK, app->lit.pretty_date);

    const char *day_title = app->lect.title[0] ? app->lect.title : app->lit.default_label;
    font_draw_centered(FONT_SANS_BOLD, 24, M, SCREEN_W - M, 224, COL_GRAY, day_title);
    fb_hline(M, 244, W, 2, COL_BLACK);
    fb_hline(M, 250, W, 1, COL_GRAY);

    int y = 278;

    /* ---- SECTION 1: DAILY LECTIONARY ---- */
    font_draw(FONT_SANS_BOLD, 22, M, y + 24, COL_GRAY, "I.  DAILY LECTIONARY", M + 450);
    draw_button(SCREEN_W - M - 165, y - 4, 165, 44, "Read All", 0, ACT_OPEN_LECT_ALL, 0, 0);
    y += 52;

    int lect_rows = app->lect.count > 5 ? 5 : app->lect.count;
    for (int i = 0; i < lect_rows; i++) {
        char pkey[64];
        snprintf(pkey, sizeof(pkey), "lect:%s:%d", app->lit.iso_date, i);
        int done = db_is_done(pkey);

        fb_draw_rounded_rect(M, y, W, 68, 8, COL_WHITE, COL_LIGHT);
        fb_draw_checkbox(M + 18, y + 17, 34, done);
        zone_add(M, y, 76, 68, ACT_TOGGLE_LECT_DONE, i, 0);

        font_draw_ellipsize(FONT_SERIF_BOLD, 31, M + 74, y + 44, W - 210, done ? COL_GRAY : COL_BLACK,
                            app->lect.readings[i].citation);
        font_draw_right(FONT_SANS_REG, 22, SCREEN_W - M - 22, y + 42, COL_GRAY, "Read  ›");
        zone_add(M + 76, y, W - 76, 68, ACT_OPEN_LECT_ONE, i, 0);
        y += 76;
    }

    y += 14;
    fb_hline(M, y, W, 1, COL_LIGHT);
    y += 22;

    /* ---- SECTION 2: BIBLE IN A YEAR ---- */
    const char *plan_name = (strcmp(app->settings.plan_id, "chronological") == 0)
        ? "Chronological Plan" : "Genesis to Revelation";
    char plan_hdr[96];
    snprintf(plan_hdr, sizeof(plan_hdr), "II.  BIBLE IN A YEAR  ·  DAY %d OF 365", app->settings.plan_day);
    font_draw(FONT_SANS_BOLD, 22, M, y + 24, COL_GRAY, plan_hdr, SCREEN_W - M);
    y += 42;

    fb_draw_rounded_rect(M, y, W, 114, 10, COL_FAINT, COL_BLACK);
    font_draw_ellipsize(FONT_SERIF_BOLD, 34, M + 24, y + 48, W - 260, COL_BLACK, app->plan.label);
    font_draw(FONT_SANS_REG, 23, M + 24, y + 86, COL_GRAY, plan_name, M + W - 250);
    zone_add(M, y, W - 220, 114, ACT_OPEN_PLAN, 0, 0);
    draw_button(SCREEN_W - M - 208, y + 27, 190, 60, "Done · Next", 1, ACT_COMPLETE_PLAN_NEXT, 0, 0);
    y += 134;

    /* ---- SECTION 3: DAILY PSALM (optional) ---- */
    if (app->settings.show_psalm) {
        fb_hline(M, y, W, 1, COL_LIGHT);
        y += 20;
        font_draw(FONT_SANS_BOLD, 22, M, y + 22, COL_GRAY, "III.  DAILY PSALM", M + 400);
        y += 38;

        fb_draw_rounded_rect(M, y, W, 86, 10, COL_WHITE, COL_BLACK);
        char ps_lbl[64];
        snprintf(ps_lbl, sizeof(ps_lbl), "Psalm %d", app->settings.psalm_day);
        font_draw(FONT_SERIF_BOLD, 34, M + 24, y + 54, COL_BLACK, ps_lbl, M + 320);
        zone_add(M, y, W - 380, 86, ACT_OPEN_PSALM, 0, 0);

        draw_button(SCREEN_W - M - 365, y + 17, 235, 52, "Treasury of David", 0, ACT_OPEN_PSALM_TDAVID, 0, 0);
        draw_button(SCREEN_W - M - 118, y + 17, 104, 52, "Next", 0, ACT_NEXT_PSALM, 0, 0);
        y += 104;
    }

    fb_hline(M, y, W, 1, COL_LIGHT);
    y += 20;

    /* ---- SECTION 4: HISTORICAL SERMON (SPURGEON) ---- */
    const char *sec_num = app->settings.show_psalm ? "IV." : "III.";
    char s_hdr[96];
    snprintf(s_hdr, sizeof(s_hdr), "%s  HISTORICAL SERMON  ·  C. H. SPURGEON", sec_num);
    font_draw(FONT_SANS_BOLD, 22, M, y + 22, COL_GRAY, s_hdr, SCREEN_W - M - 160);
    draw_button(SCREEN_W - M - 148, y - 4, 148, 42, "Another", 0, ACT_ANOTHER_SERMON, 0, 0);
    y += 46;

    char skey[64];
    snprintf(skey, sizeof(skey), "sermon:%s", app->lit.iso_date);
    int sdone = db_is_done(skey);
    int card_h = 1324 - y;
    if (card_h > 176) card_h = 176;
    if (card_h < 110) card_h = 110;

    fb_draw_rounded_rect(M, y, W, card_h, 10, COL_WHITE, COL_BLACK);
    fb_draw_checkbox(M + 18, y + 22, 34, sdone);
    zone_add(M, y, 72, card_h, ACT_TOGGLE_SERMON_DONE, 0, 0);

    font_draw_wrapped(FONT_SERIF_BOLD, 30, M + 74, y + 44, W - 104, 38, 2, sdone ? COL_GRAY : COL_BLACK,
                      app->sermon.title);
    char smeta[192];
    snprintf(smeta, sizeof(smeta), "Text: %s", app->sermon.scripture);
    font_draw_ellipsize(FONT_SERIF_ITALIC, 25, M + 74, y + card_h - 22, W - 104, COL_GRAY, smeta);
    zone_add(M + 72, y, W - 72, card_h, ACT_OPEN_SERMON, 0, 0);

    /* Status toast if any */
    if (app->toast[0]) {
        font_draw_centered(FONT_SANS_REG, 22, M, SCREEN_W - M, 1326, COL_GRAY, app->toast);
    }

    /* ---- BOTTOM NAVIGATION BAR ---- */
    fb_hline(0, 1344, SCREEN_W, 2, COL_BLACK);
    fb_fill_rect(0, 1346, SCREEN_W, 102, COL_FAINT);
    const char *labels[6] = {"‹ Prev", "Today", "Next ›", "Bible", "Sync EW", "Settings"};
    ActionId acts[6] = {ACT_PREV_DAY, ACT_TODAY, ACT_NEXT_DAY, ACT_OPEN_BROWSER, ACT_SYNC_TODAY, ACT_OPEN_SETTINGS};
    int bw = (SCREEN_W - 28) / 6;
    for (int i = 0; i < 6; i++) {
        int bx = 14 + i * bw + 4;
        draw_button(bx, 1360, bw - 8, 72, labels[i], 0, acts[i], 0, 0);
    }
}

static void render_reader(AppState *app) {
    fb_clear(COL_WHITE);
    update_reader_anchor(app);

    /* Top bar */
    fb_fill_rect(0, 0, SCREEN_W, 96, COL_FAINT);
    fb_hline(0, 96, SCREEN_W, 2, COL_BLACK);

    if (app->expanded_from_lect) {
        draw_button(20, 18, 184, 60, "‹ Lectionary", 0, ACT_BACK_TO_LECT, 0, 0);
        font_draw_ellipsize(FONT_SERIF_BOLD, 30, 220, 58, 490, COL_BLACK, app->read_title);
    } else {
        draw_button(20, 18, 136, 60, "‹ Home", 0, ACT_GO_HOME, 0, 0);
        font_draw_ellipsize(FONT_SERIF_BOLD, 30, 174, 58, 520, COL_BLACK, app->read_title);
    }

    if (app->read_kind != READ_SERMON) {
        char tbtn[24];
        snprintf(tbtn, sizeof(tbtn), "%s v", app->settings.translation);
        draw_button(SCREEN_W - 322, 18, 132, 60, tbtn, app->trans_dropdown_open, ACT_TOGGLE_TRANS_MENU, 0, 0);
        draw_button(SCREEN_W - 176, 18, 156, 60, "Notes", 1, ACT_OPEN_NOTES, 0, 0);
    } else {
        draw_button(SCREEN_W - 196, 18, 176, 60, "Another", 0, ACT_ANOTHER_SERMON, 0, 0);
    }

    int body_top = READER_TOP_Y;

    /* Register background page-turn tap zones BEFORE doc_draw_page so inline [Expand] buttons win! */
    zone_add(0, body_top, SCREEN_W * 35 / 100, READER_BOTTOM_Y - body_top, ACT_PAGE_PREV, 0, 0);
    zone_add(SCREEN_W * 35 / 100, body_top, SCREEN_W * 65 / 100, READER_BOTTOM_Y - body_top, ACT_PAGE_NEXT, 0, 0);

    /* Draw current page of document (and register any inline [Expand] buttons on top) */
    doc_draw_page(&g_doc, app->page_idx, READER_MARGIN_X, body_top, READER_CONTENT_W);

    /* Footer bar */
    fb_hline(0, 1348, SCREEN_W, 2, COL_LIGHT);
    char pg[48];
    int total_pages = app->page_count > 0 ? app->page_count : 1;
    snprintf(pg, sizeof(pg), "Page %d of %d", app->page_idx + 1, total_pages);

    int has_finish_restart =
        (app->read_kind == READ_LECTIONARY_ALL && app->lect.count > 0) ||
        (app->read_kind == READ_PLAN_DAY && app->plan.count > 0) ||
        (app->read_kind == READ_PSALM);

    if (app->read_kind == READ_CHAPTER) {
        font_draw_centered(FONT_SANS_REG, 24, 360, SCREEN_W - 220, 1406, COL_GRAY, pg);
        draw_button(24, 1364, 175, 64, "‹ Prev Ch", 0, ACT_CHAPTER_PREV, 0, 0);
        draw_button(210, 1364, 135, 64, "Books", 0, ACT_OPEN_BROWSER, 0, 0);
        draw_button(SCREEN_W - 199, 1364, 175, 64, "Next Ch ›", 0, ACT_CHAPTER_NEXT, 0, 0);
    } else if (has_finish_restart && app->page_idx + 1 >= total_pages) {
        font_draw_centered(FONT_SANS_REG, 24, 190, SCREEN_W - 380, 1406, COL_GRAY, pg);
        draw_button(24, 1364, 155, 64, "‹ Prev", 0, ACT_PAGE_PREV, 0, 0);
        draw_button(SCREEN_W - 364, 1364, 166, 64, "Restart", 0, ACT_READER_RESTART, 0, 0);
        draw_button(SCREEN_W - 186, 1364, 162, 64, "Finish", 1, ACT_READER_FINISH, 0, 0);
    } else {
        int pg_right = app->read_progress_key[0] ? (SCREEN_W - 380) : (SCREEN_W - 200);
        font_draw_centered(FONT_SANS_REG, 24, 190, pg_right, 1406, COL_GRAY, pg);
        draw_button(24, 1364, 155, 64, "‹ Prev", 0, ACT_PAGE_PREV, 0, 0);
        if (app->read_progress_key[0]) {
            int done = db_is_done(app->read_progress_key);
            draw_button(SCREEN_W - 360, 1364, 170, 64, done ? "✓ Done" : "Mark Done", done, ACT_MARK_CURRENT_DONE, 0, 0);
        }
        draw_button(SCREEN_W - 179, 1364, 155, 64, "Next ›", 0, ACT_PAGE_NEXT, 0, 0);
    }

    /* Translation Picker Dropdown Overlay (drawn last so its hit zones win over everything!) */
    if (app->trans_dropdown_open && app->translation_count > 0) {
        /* Tap anywhere outside dropdown closes it cleanly */
        zone_add(0, 96, SCREEN_W, SCREEN_H - 96, ACT_CLOSE_TRANS_MENU, 0, 0);

        int row_h = 74;
        int menu_w = 560;
        int menu_h = app->translation_count * row_h + 24;
        int mx = SCREEN_W - menu_w - 24;
        int my = 90;

        /* Crisp shadow + framed white dropdown panel */
        fb_fill_rect(mx + 8, my + 8, menu_w, menu_h, COL_GRAY);
        fb_draw_rounded_rect(mx, my, menu_w, menu_h, 12, COL_WHITE, COL_BLACK);

        for (int i = 0; i < app->translation_count; i++) {
            int ry = my + 12 + i * row_h;
            int sel = (strcmp(app->settings.translation, app->translations[i].code) == 0);
            if (sel) {
                fb_draw_rounded_rect(mx + 12, ry + 4, menu_w - 24, row_h - 8, 8, COL_BLACK, COL_BLACK);
            } else if (i > 0) {
                fb_hline(mx + 20, ry, menu_w - 40, 1, COL_LIGHT);
            }
            font_draw(FONT_SANS_BOLD, 27, mx + 28, ry + 46, sel ? COL_WHITE : COL_BLACK,
                      app->translations[i].code, mx + 140);
            font_draw_ellipsize(FONT_SERIF_REG, 26, mx + 130, ry + 46, menu_w - 154,
                                sel ? COL_WHITE : COL_DARK, app->translations[i].name);
            zone_add(mx + 8, ry, menu_w - 16, row_h, ACT_PICK_TRANSLATION, i, 0);
        }
    }
}

static void render_commentary(AppState *app) {
    fb_clear(COL_WHITE);
    BookInfo bi;
    db_get_book(app->comm_book_id, &bi);

    /* Top bar */
    fb_fill_rect(0, 0, SCREEN_W, 96, COL_FAINT);
    fb_hline(0, 96, SCREEN_W, 2, COL_BLACK);
    draw_button(20, 18, 156, 60, "‹ Back", 0, ACT_COMM_BACK, 0, 0);

    char title[96];
    snprintf(title, sizeof(title), "Notes · %s %d", bi.name, app->comm_chapter);
    font_draw_ellipsize(FONT_SERIF_BOLD, 30, 194, 58, 660, COL_BLACK, title);

    if (app->comm_tab == COMM_ENDURING_WORD) {
        draw_button(SCREEN_W - 186, 18, 166, 60, "Refresh", 0, ACT_COMM_REFRESH_EW, 0, 0);
    }

    /* Tabs bar */
    int is_psalm = (app->comm_book_id == 19);
    int ntabs = is_psalm ? 4 : 3;
    int gap = 12;
    int tw = (SCREEN_W - 48 - (ntabs - 1) * gap) / ntabs;
    const char *tnames[4] = {"Enduring Word", "Adam Clarke", "Matthew Henry", "Treasury of David"};
    int tpx = (ntabs == 4) ? 21 : 24;
    for (int i = 0; i < ntabs; i++) {
        int tx = 24 + i * (tw + gap);
        int sel = ((int)app->comm_tab == i);
        fb_draw_rounded_rect(tx, 110, tw, 52, 10, sel ? COL_BLACK : COL_WHITE, COL_BLACK);
        font_draw_centered(FONT_SANS_BOLD, tpx, tx + 4, tx + tw - 4, 110 + 52 / 2 + tpx / 3,
                           sel ? COL_WHITE : COL_BLACK, tnames[i]);
        zone_add(tx, 110, tw, 52, ACT_COMM_TAB, i, 0);
    }
    font_draw_centered(FONT_SANS_REG, 21, 24, SCREEN_W - 24, 190, COL_GRAY, app->comm_meta);
    fb_hline(READER_MARGIN_X, 200, READER_CONTENT_W, 1, COL_LIGHT);

    int body_top = READER_TOP_Y + 86;
    doc_draw_page(&g_comm_doc, app->comm_page_idx, READER_MARGIN_X, body_top, READER_CONTENT_W);

    zone_add(0, body_top, SCREEN_W * 35 / 100, READER_BOTTOM_Y - body_top, ACT_PAGE_PREV, 0, 0);
    zone_add(SCREEN_W * 35 / 100, body_top, SCREEN_W * 65 / 100, READER_BOTTOM_Y - body_top, ACT_PAGE_NEXT, 0, 0);

    /* Footer */
    fb_hline(0, 1348, SCREEN_W, 2, COL_LIGHT);
    char pg[48];
    snprintf(pg, sizeof(pg), "Page %d of %d", app->comm_page_idx + 1, app->comm_page_count > 0 ? app->comm_page_count : 1);
    font_draw_centered(FONT_SANS_REG, 24, 240, SCREEN_W - 240, 1406, COL_GRAY, pg);
    draw_button(24, 1364, 155, 64, "‹ Prev", 0, ACT_PAGE_PREV, 0, 0);
    draw_button(SCREEN_W - 179, 1364, 155, 64, "Next ›", 0, ACT_PAGE_NEXT, 0, 0);
}

static void render_browser_books(AppState *app) {
    fb_clear(COL_WHITE);
    fb_fill_rect(0, 0, SCREEN_W, 96, COL_FAINT);
    fb_hline(0, 96, SCREEN_W, 2, COL_BLACK);
    draw_button(20, 18, 140, 60, "‹ Home", 0, ACT_GO_HOME, 0, 0);
    font_draw_centered(FONT_DISPLAY_BOLD, 36, 180, SCREEN_W - 180, 62, COL_BLACK, "Browse Scripture");

    draw_button(40, 114, 486, 62, "Old Testament (39)", app->browser_nt == 0, ACT_BROWSER_TESTAMENT, 0, 0);
    draw_button(546, 114, 486, 62, "New Testament (27)", app->browser_nt == 1, ACT_BROWSER_TESTAMENT, 1, 0);

    int start_b = app->browser_nt ? 40 : 1;
    int end_b   = app->browser_nt ? 66 : 39;
    int cols = 3;
    int bw = (SCREEN_W - 80 - (cols - 1) * 16) / cols;
    int bh = 74;
    int idx = 0;

    for (int b = start_b; b <= end_b; b++, idx++) {
        BookInfo bi;
        db_get_book(b, &bi);
        int col = idx % cols;
        int row = idx / cols;
        int x = 40 + col * (bw + 16);
        int y = 200 + row * (bh + 14);
        fb_draw_rounded_rect(x, y, bw, bh, 8, COL_WHITE, COL_BLACK);
        font_draw_ellipsize(FONT_SERIF_BOLD, 27, x + 16, y + 47, bw - 32, COL_BLACK, bi.name);
        zone_add(x, y, bw, bh, ACT_BROWSER_BOOK, b, 0);
    }
}

static void render_browser_chapters(AppState *app) {
    fb_clear(COL_WHITE);
    BookInfo bi;
    db_get_book(app->browser_book_id, &bi);

    fb_fill_rect(0, 0, SCREEN_W, 96, COL_FAINT);
    fb_hline(0, 96, SCREEN_W, 2, COL_BLACK);
    draw_button(20, 18, 150, 60, "‹ Books", 0, ACT_OPEN_BROWSER, 0, 0);
    font_draw_centered(FONT_DISPLAY_BOLD, 36, 180, SCREEN_W - 180, 62, COL_BLACK, bi.name);

    int cols = (bi.chapters > 60) ? 10 : 7;
    int gap = (bi.chapters > 60) ? 10 : 14;
    int cw = (SCREEN_W - 80 - (cols - 1) * gap) / cols;
    int ch_h = (bi.chapters > 60) ? 72 : 90;
    int fpx = (bi.chapters > 60) ? 26 : 32;

    for (int c = 1; c <= bi.chapters; c++) {
        int col = (c - 1) % cols;
        int row = (c - 1) / cols;
        int x = 40 + col * (cw + gap);
        int y = 124 + row * (ch_h + gap);
        if (y + ch_h > SCREEN_H - 20) break;
        char num[16];
        snprintf(num, sizeof(num), "%d", c);
        fb_draw_rounded_rect(x, y, cw, ch_h, 8, COL_WHITE, COL_BLACK);
        font_draw_centered(FONT_SANS_BOLD, fpx, x, x + cw, y + ch_h / 2 + fpx / 3, COL_BLACK, num);
        zone_add(x, y, cw, ch_h, ACT_BROWSER_CHAPTER, app->browser_book_id, c);
    }
}

static void render_settings(AppState *app) {
    fb_clear(COL_WHITE);
    const int M = 52;
    const int W = SCREEN_W - M * 2;

    fb_fill_rect(0, 0, SCREEN_W, 96, COL_FAINT);
    fb_hline(0, 96, SCREEN_W, 2, COL_BLACK);
    draw_button(20, 18, 140, 60, "‹ Home", 0, ACT_GO_HOME, 0, 0);
    font_draw_centered(FONT_DISPLAY_BOLD, 36, 180, SCREEN_W - 180, 62, COL_BLACK, "Settings");

    int y = 132;

    /* 1. Translation */
    font_draw(FONT_SANS_BOLD, 24, M, y + 24, COL_GRAY, "BIBLE TRANSLATION (LOCAL)", M + 500);
    y += 42;
    int ntr = app->translation_count > 6 ? 6 : app->translation_count;
    int tw = (W - (ntr - 1) * 12) / (ntr > 0 ? ntr : 1);
    for (int i = 0; i < ntr; i++) {
        int sel = (strcmp(app->settings.translation, app->translations[i].code) == 0);
        draw_button(M + i * (tw + 12), y, tw, 64, app->translations[i].code, sel, ACT_SET_TRANSLATION, i, 0);
    }
    y += 96;

    /* 2. Bible-in-a-Year Plan */
    font_draw(FONT_SANS_BOLD, 24, M, y + 24, COL_GRAY, "BIBLE-IN-A-YEAR READING PLAN", M + 600);
    y += 42;
    int is_chrono = (strcmp(app->settings.plan_id, "chronological") == 0);
    draw_button(M, y, W / 2 - 10, 64, "Genesis – Revelation", !is_chrono, ACT_SET_PLAN, 0, 0);
    draw_button(M + W / 2 + 10, y, W / 2 - 10, 64, "Chronological", is_chrono, ACT_SET_PLAN, 1, 0);
    y += 82;

    char pday[64];
    snprintf(pday, sizeof(pday), "Current Plan Day:  %d / 365", app->settings.plan_day);
    font_draw(FONT_SERIF_BOLD, 28, M, y + 40, COL_BLACK, pday, M + 520);
    draw_button(SCREEN_W - M - 310, y, 145, 58, "-1 Day", 0, ACT_SET_PLAN_DAY, -1, 0);
    draw_button(SCREEN_W - M - 150, y, 150, 58, "+1 Day", 0, ACT_SET_PLAN_DAY, +1, 0);
    y += 96;

    /* 3. Daily Psalm */
    font_draw(FONT_SANS_BOLD, 24, M, y + 24, COL_GRAY, "DAILY PSALM", M + 400);
    y += 42;
    char ps_s[64];
    snprintf(ps_s, sizeof(ps_s), "Daily Psalm:  Psalm %d", app->settings.psalm_day);
    font_draw(FONT_SERIF_BOLD, 28, M, y + 40, COL_BLACK, ps_s, M + 400);
    draw_button(SCREEN_W - M - 470, y, 145, 58, app->settings.show_psalm ? "Shown" : "Hidden",
                app->settings.show_psalm, ACT_SET_PSALM_TOGGLE, 0, 0);
    draw_button(SCREEN_W - M - 310, y, 145, 58, "-1", 0, ACT_SET_PSALM_DAY, -1, 0);
    draw_button(SCREEN_W - M - 150, y, 150, 58, "+1", 0, ACT_SET_PSALM_DAY, +1, 0);
    y += 96;

    /* 4. Font Size */
    font_draw(FONT_SANS_BOLD, 24, M, y + 24, COL_GRAY, "READING FONT SIZE", M + 400);
    y += 42;
    const int sizes[4] = {28, 34, 40, 46};
    const char *slabels[4] = {"Small", "Medium", "Large", "X-Large"};
    int sw = (W - 36) / 4;
    for (int i = 0; i < 4; i++) {
        draw_button(M + i * (sw + 12), y, sw, 64, slabels[i], app->settings.font_size == sizes[i],
                    ACT_SET_FONT_SIZE, sizes[i], 0);
    }
    y += 96;

    /* 5. Frontlight */
    char fl_hdr[64];
    snprintf(fl_hdr, sizeof(fl_hdr), "FRONTLIGHT  (%d%%)", app->settings.frontlight * 100 / 4095);
    font_draw(FONT_SANS_BOLD, 24, M, y + 24, COL_GRAY, fl_hdr, M + 450);
    y += 42;
    const int fls[5] = {0, 350, 900, 1800, 3200};
    const char *fll[5] = {"Off", "Low", "Warm", "Med", "Bright"};
    int fw = (W - 48) / 5;
    for (int i = 0; i < 5; i++) {
        int sel = abs(app->settings.frontlight - fls[i]) < 200;
        draw_button(M + i * (fw + 12), y, fw, 64, fll[i], sel, ACT_SET_FRONTLIGHT, fls[i], 0);
    }
    y += 104;

    /* 6. Enduring Word Cache Stats & System Controls */
    fb_hline(M, y, W, 1, COL_LIGHT);
    y += 28;
    char ew_info[128];
    snprintf(ew_info, sizeof(ew_info), "Enduring Word Cache:  %d / 1,189 chapters saved locally", db_count_ew_cached());
    font_draw(FONT_SANS_REG, 25, M, y + 24, COL_DARK, ew_info, SCREEN_W - M);
    y += 58;

    draw_button(M, y, W, 68, "Sync Today's Enduring Word Chapters (Wi-Fi)", 0, ACT_SYNC_TODAY, 0, 0);
    y += 88;
    draw_button(M, y, W / 2 - 12, 68, "Sleep (Broadsheet Cover)", 1, ACT_SLEEP_NOW, 0, 0);
    draw_button(M + W / 2 + 12, y, W / 2 - 12, 68, "Exit to Kindle", 0, ACT_EXIT_APP, 0, 0);
}

static void render_sleep_cover(AppState *app) {
    fb_clear(COL_WHITE);
    /* Elegant double-bordered broadsheet cover for the sleep screen */
    fb_draw_rect(36, 36, SCREEN_W - 72, SCREEN_H - 72, 4, COL_BLACK);
    fb_draw_rect(48, 48, SCREEN_W - 96, SCREEN_H - 96, 1, COL_BLACK);

    const int M = 90;
    const int W = SCREEN_W - M * 2;

    font_draw_centered(FONT_SANS_BOLD, 24, M, SCREEN_W - M, 128, COL_GRAY, "DAILY DEVOTIONAL BROADSHEET");
    fb_hline(M, 148, W, 3, COL_BLACK);
    font_draw_centered(FONT_DISPLAY_BOLD, 66, M, SCREEN_W - M, 232, COL_BLACK, "THE DAILY WORD");
    font_draw_centered(FONT_SERIF_ITALIC, 32, M, SCREEN_W - M, 286, COL_DARK, app->lit.pretty_date);
    char lit_line[128];
    snprintf(lit_line, sizeof(lit_line), "%s  ·  Year %c",
             app->lect.title[0] ? app->lect.title : app->lit.default_label, app->lit.lit_year);
    font_draw_centered(FONT_SANS_BOLD, 24, M, SCREEN_W - M, 328, COL_GRAY, lit_line);
    fb_hline(M, 354, W, 2, COL_BLACK);

    /* Pull first 2-3 verses of today's primary lectionary passage as Cover Quote */
    int y = 416;
    if (app->lect.count > 0) {
        const PassageRef *r = &app->lect.readings[0];
        VerseList vl;
        db_get_passage(app->settings.translation, r->book_id, r->ch_start, r->v_start, r->ch_end, r->v_end, &vl);
        if (vl.count > 0) {
            char quote[512] = "“";
            int take = (vl.count > 1 && strlen(vl.rows[0].text) < 150) ? 2 : 1;
            for (int i = 0; i < take; i++) {
                if (i > 0) strncat(quote, " ", sizeof(quote) - strlen(quote) - 1);
                strncat(quote, vl.rows[i].text, sizeof(quote) - strlen(quote) - 1);
            }
            strncat(quote, "”", sizeof(quote) - strlen(quote) - 1);
            int lines = font_draw_wrapped(FONT_SERIF_ITALIC, 33, M + 20, y, W - 40, 46, 7, COL_BLACK, quote);
            y += lines * 46 + 18;
            char qref[128];
            snprintf(qref, sizeof(qref), "— %s (%s)", r->citation, app->settings.translation);
            font_draw_right(FONT_SANS_BOLD, 24, SCREEN_W - M - 20, y, COL_GRAY, qref);
            y += 56;
        }
        db_free_verses(&vl);
    }

    fb_hline(M + 100, y, W - 200, 1, COL_LIGHT);
    y += 48;

    /* Today's Reading Summary */
    font_draw(FONT_SANS_BOLD, 23, M, y, COL_GRAY, "TODAY'S LECTIONARY", SCREEN_W - M);
    y += 40;
    for (int i = 0; i < app->lect.count && i < 5; i++) {
        char line[128];
        snprintf(line, sizeof(line), "•  %s", app->lect.readings[i].citation);
        font_draw(FONT_SERIF_REG, 30, M + 16, y, COL_BLACK, line, SCREEN_W - M);
        y += 42;
    }

    y += 22;
    font_draw(FONT_SANS_BOLD, 23, M, y, COL_GRAY, "BIBLE IN A YEAR", SCREEN_W - M);
    y += 40;
    char pline[140];
    snprintf(pline, sizeof(pline), "Day %d:  %s", app->settings.plan_day, app->plan.label);
    font_draw(FONT_SERIF_REG, 30, M + 16, y, COL_BLACK, pline, SCREEN_W - M);
    y += 56;

    font_draw(FONT_SANS_BOLD, 23, M, y, COL_GRAY, "C. H. SPURGEON SERMON", SCREEN_W - M);
    y += 40;
    font_draw_wrapped(FONT_SERIF_BOLD, 29, M + 16, y, W - 32, 38, 2, COL_BLACK, app->sermon.title);

    font_draw_centered(FONT_SANS_REG, 22, M, SCREEN_W - M, SCREEN_H - 86, COL_MUTED,
                       "Press power button to wake and read");
}

void ui_render(AppState *app, RefreshMode refresh) {
    zones_clear();
    switch (app->screen) {
        case SCREEN_HOME:             render_home(app); break;
        case SCREEN_READER:           render_reader(app); break;
        case SCREEN_COMMENTARY:       render_commentary(app); break;
        case SCREEN_BROWSER_BOOKS:    render_browser_books(app); break;
        case SCREEN_BROWSER_CHAPTERS: render_browser_chapters(app); break;
        case SCREEN_SETTINGS:         render_settings(app); break;
        case SCREEN_SLEEP:            render_sleep_cover(app); break;
    }
    fb_flush(refresh);
}

/* =========================================================================
   Event Handling
   ========================================================================= */
static void show_sync_progress(const char *msg) {
    fb_fill_rect(80, 660, SCREEN_W - 160, 110, COL_WHITE);
    fb_draw_rect(80, 660, SCREEN_W - 160, 110, 3, COL_BLACK);
    font_draw_centered(FONT_SANS_BOLD, 25, 96, SCREEN_W - 96, 724, COL_BLACK, msg);
    fb_flush_region(80, 660, SCREEN_W - 160, 110, REFRESH_FAST);
}

static void do_sleep_cycle(AppState *app, int app_initiated) {
    ScreenId prev = app->screen;
    app->screen = SCREEN_SLEEP;
    ui_render(app, REFRESH_FULL);
    fb_wait_complete();
    if (kindle_enter_sleep(app->settings.frontlight, app_initiated) != 0) {
        app->screen = prev;
        return;
    }
    /* Refresh date on wake in case it's a new morning! */
    int y, m, d;
    date_today(&y, &m, &d);
    if (y != app->year || m != app->month || d != app->day) {
        ui_load_date(app, y, m, d);
        app->screen = SCREEN_HOME;
    } else {
        app->screen = prev;
    }
    ui_render(app, REFRESH_FULL);
}

void ui_handle_event(AppState *app, InputEvent ev) {
    if (ev.type == EV_POWER_BUTTON || ev.type == EV_IDLE_SLEEP) {
        do_sleep_cycle(app, ev.type == EV_IDLE_SLEEP ? 1 : 0);
        return;
    }

    /* Swipe left/right turns pages naturally in Reader & Commentary */
    if (ev.type == EV_SWIPE_LEFT || ev.type == EV_SWIPE_RIGHT) {
        int dir = (ev.type == EV_SWIPE_LEFT) ? +1 : -1;
        if (app->screen == SCREEN_READER) {
            int np = app->page_idx + dir;
            if (np >= 0 && np < app->page_count) {
                app->page_idx = np;
                ui_render(app, REFRESH_PARTIAL);
            }
        } else if (app->screen == SCREEN_COMMENTARY) {
            int np = app->comm_page_idx + dir;
            if (np >= 0 && np < app->comm_page_count) {
                app->comm_page_idx = np;
                ui_render(app, REFRESH_PARTIAL);
            }
        }
        return;
    }

    if (ev.type != EV_TAP) return;
    HitZone *z = zone_hit(ev.x, ev.y);
    if (!z) return;

    app->toast[0] = '\0';

    switch (z->action) {
        case ACT_PREV_DAY:
            date_add_days(&app->year, &app->month, &app->day, -1);
            ui_load_date(app, app->year, app->month, app->day);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_NEXT_DAY:
            date_add_days(&app->year, &app->month, &app->day, +1);
            ui_load_date(app, app->year, app->month, app->day);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_TODAY: {
            int y, m, d;
            date_today(&y, &m, &d);
            ui_load_date(app, y, m, d);
            ui_render(app, REFRESH_PARTIAL);
            break;
        }

        case ACT_OPEN_BROWSER:
            app->screen = SCREEN_BROWSER_BOOKS;
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_OPEN_SETTINGS:
            app->screen = SCREEN_SETTINGS;
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_GO_HOME:
            app->screen = SCREEN_HOME;
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_TOGGLE_LECT_DONE: {
            char pkey[64];
            snprintf(pkey, sizeof(pkey), "lect:%s:%d", app->lit.iso_date, z->p1);
            db_set_done(pkey, !db_is_done(pkey));
            ui_render(app, REFRESH_PARTIAL);
            break;
        }

        case ACT_OPEN_LECT_ONE:
            ui_open_lectionary_reading(app, z->p1);
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_OPEN_LECT_ALL:
            app->screen = SCREEN_READER;
            app->read_kind = READ_LECTIONARY_ALL;
            app->read_is_excerpt = 0;
            app->expanded_from_lect = 0;
            app->trans_dropdown_open = 0;
            app->read_book_id = app->lect.count > 0 ? app->lect.readings[0].book_id : 1;
            app->read_chapter = app->lect.count > 0 ? app->lect.readings[0].ch_start : 1;
            snprintf(app->read_title, sizeof(app->read_title), "Lectionary · %s", app->lit.iso_date);
            app->read_progress_key[0] = '\0';
            rebuild_reader_doc(app, 0);
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_OPEN_PLAN:
            app->screen = SCREEN_READER;
            app->read_kind = READ_PLAN_DAY;
            app->read_is_excerpt = 0;
            app->expanded_from_lect = 0;
            app->trans_dropdown_open = 0;
            app->read_book_id = app->plan.count > 0 ? app->plan.book_ids[0] : 1;
            app->read_chapter = app->plan.count > 0 ? app->plan.chapters[0] : 1;
            snprintf(app->read_title, sizeof(app->read_title), "Day %d · %s", app->settings.plan_day, app->plan.label);
            app->read_progress_key[0] = '\0';
            rebuild_reader_doc(app, 0);
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_COMPLETE_PLAN_NEXT:
            app->settings.plan_day = (app->settings.plan_day % 365) + 1;
            db_save_setting_int("plan_day", app->settings.plan_day);
            db_get_plan_day(app->settings.plan_id, app->settings.plan_day, &app->plan);
            snprintf(app->toast, sizeof(app->toast), "Advanced to Day %d (%s)", app->settings.plan_day, app->plan.label);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_OPEN_PSALM:
            ui_open_chapter(app, 19, app->settings.psalm_day);
            app->read_kind = READ_PSALM;
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_OPEN_PSALM_TDAVID:
            ui_open_commentary(app, 19, app->settings.psalm_day, COMM_TDAVID);
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_NEXT_PSALM:
            app->settings.psalm_day = (app->settings.psalm_day % 150) + 1;
            db_save_setting_int("psalm_day", app->settings.psalm_day);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_OPEN_SERMON:
            ui_open_sermon(app);
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_ANOTHER_SERMON:
            db_free_sermon(&app->sermon);
            db_get_daily_sermon(app->lit.iso_date, &app->lect, &app->plan, app->settings.psalm_day, 1, &app->sermon);
            if (app->screen == SCREEN_READER && app->read_kind == READ_SERMON) {
                ui_open_sermon(app);
            }
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_TOGGLE_SERMON_DONE: {
            char skey[64];
            snprintf(skey, sizeof(skey), "sermon:%s", app->lit.iso_date);
            db_set_done(skey, !db_is_done(skey));
            ui_render(app, REFRESH_PARTIAL);
            break;
        }

        case ACT_PAGE_PREV:
            if (app->screen == SCREEN_READER && app->page_idx > 0) {
                app->page_idx--;
                ui_render(app, REFRESH_PARTIAL);
            } else if (app->screen == SCREEN_COMMENTARY && app->comm_page_idx > 0) {
                app->comm_page_idx--;
                ui_render(app, REFRESH_PARTIAL);
            }
            break;

        case ACT_PAGE_NEXT:
            if (app->screen == SCREEN_READER && app->page_idx + 1 < app->page_count) {
                app->page_idx++;
                ui_render(app, REFRESH_PARTIAL);
            } else if (app->screen == SCREEN_COMMENTARY && app->comm_page_idx + 1 < app->comm_page_count) {
                app->comm_page_idx++;
                ui_render(app, REFRESH_PARTIAL);
            }
            break;

        case ACT_TOGGLE_TRANS_MENU:
            app->trans_dropdown_open = !app->trans_dropdown_open;
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_CLOSE_TRANS_MENU:
            app->trans_dropdown_open = 0;
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_PICK_TRANSLATION:
            app->trans_dropdown_open = 0;
            if (z->p1 >= 0 && z->p1 < app->translation_count) {
                snprintf(app->settings.translation, sizeof(app->settings.translation), "%s", app->translations[z->p1].code);
                db_save_setting_str("translation", app->settings.translation);
                rebuild_reader_doc(app, 1);
                ui_render(app, REFRESH_PARTIAL);
            }
            break;

        case ACT_EXPAND_CHAPTER:
            if (app->read_book_id > 0) {
                int saved_v = app->anchor_verse > 0 ? app->anchor_verse : app->read_v_start;
                int b = app->read_book_id, c = app->read_chapter;
                ReaderKind pk = app->read_kind;
                int pl = app->read_lect_idx;
                int pp = app->page_idx;
                ui_open_chapter(app, b, c);
                app->expanded_from_lect = 1;
                app->prev_read_kind = pk;
                app->prev_read_lect_idx = pl;
                app->prev_read_page = pp;
                app->anchor_book = b; app->anchor_ch = c; app->anchor_verse = saved_v;
                app->page_idx = doc_find_page_for_anchor(&g_doc, b, c, saved_v);
                ui_render(app, REFRESH_FULL);
            }
            break;

        case ACT_EXPAND_TO: {
            int b = (z->p1 >> 16) & 0xFFFF;
            int c = z->p1 & 0xFFFF;
            int v = z->p2 > 0 ? z->p2 : 1;
            if (b >= 1 && b <= 66 && c >= 1) {
                ReaderKind pk = app->read_kind;
                int pl = app->read_lect_idx;
                int pp = app->page_idx;
                ui_open_chapter(app, b, c);
                app->expanded_from_lect = 1;
                app->prev_read_kind = pk;
                app->prev_read_lect_idx = pl;
                app->prev_read_page = pp;
                app->anchor_book = b; app->anchor_ch = c; app->anchor_verse = v;
                app->page_idx = doc_find_page_for_anchor(&g_doc, b, c, v);
                ui_render(app, REFRESH_FULL);
            }
            break;
        }

        case ACT_BACK_TO_LECT:
            app->expanded_from_lect = 0;
            app->trans_dropdown_open = 0;
            if (app->prev_read_kind == READ_LECTIONARY_ONE) {
                ui_open_lectionary_reading(app, app->prev_read_lect_idx);
            } else {
                app->screen = SCREEN_READER;
                app->read_kind = READ_LECTIONARY_ALL;
                app->read_is_excerpt = 0;
                app->read_book_id = app->lect.count > 0 ? app->lect.readings[0].book_id : 1;
                app->read_chapter = app->lect.count > 0 ? app->lect.readings[0].ch_start : 1;
                snprintf(app->read_title, sizeof(app->read_title), "Lectionary · %s", app->lit.iso_date);
                app->read_progress_key[0] = '\0';
                rebuild_reader_doc(app, 0);
            }
            if (app->prev_read_page >= 0 && app->prev_read_page < app->page_count) {
                app->page_idx = app->prev_read_page;
            }
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_CHAPTER_PREV: {
            BookInfo bi;
            int b = app->read_book_id, c = app->read_chapter - 1;
            int keep_lect = app->expanded_from_lect;
            if (c < 1 && b > 1) {
                b--;
                db_get_book(b, &bi);
                c = bi.chapters;
            }
            if (c >= 1) {
                ui_open_chapter(app, b, c);
                app->expanded_from_lect = keep_lect;
                ui_render(app, REFRESH_PARTIAL);
            }
            break;
        }

        case ACT_CHAPTER_NEXT: {
            BookInfo bi;
            db_get_book(app->read_book_id, &bi);
            int b = app->read_book_id, c = app->read_chapter + 1;
            int keep_lect = app->expanded_from_lect;
            if (c > bi.chapters && b < 66) {
                b++;
                c = 1;
            }
            if (c <= bi.chapters || b != app->read_book_id) {
                ui_open_chapter(app, b, c);
                app->expanded_from_lect = keep_lect;
                ui_render(app, REFRESH_PARTIAL);
            }
            break;
        }

        case ACT_MARK_CURRENT_DONE:
            if (app->read_progress_key[0]) {
                db_set_done(app->read_progress_key, !db_is_done(app->read_progress_key));
                ui_render(app, REFRESH_PARTIAL);
            }
            break;

        case ACT_READER_RESTART:
            app->page_idx = 0;
            update_reader_anchor(app);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_READER_FINISH:
            if (app->read_kind == READ_LECTIONARY_ALL) {
                if (app->lect.count > 0) {
                    char key_bufs[MAX_LECT_READINGS][64];
                    const char *key_ptrs[MAX_LECT_READINGS];
                    int n = app->lect.count > MAX_LECT_READINGS ? MAX_LECT_READINGS : app->lect.count;
                    for (int i = 0; i < n; i++) {
                        snprintf(key_bufs[i], sizeof(key_bufs[i]), "lect:%s:%d", app->lit.iso_date, i);
                        key_ptrs[i] = key_bufs[i];
                    }
                    if (db_set_done_many(key_ptrs, n, 1) == 0) {
                        snprintf(app->toast, sizeof(app->toast), "All lectionary readings marked as read");
                    } else {
                        snprintf(app->toast, sizeof(app->toast), "Could not save reading progress");
                    }
                }
            } else if (app->read_kind == READ_PLAN_DAY) {
                app->settings.plan_day = (app->settings.plan_day % 365) + 1;
                db_save_setting_int("plan_day", app->settings.plan_day);
                db_get_plan_day(app->settings.plan_id, app->settings.plan_day, &app->plan);
                snprintf(app->toast, sizeof(app->toast), "Advanced to Day %d (%s)", app->settings.plan_day, app->plan.label);
            } else if (app->read_kind == READ_PSALM) {
                app->settings.psalm_day = (app->settings.psalm_day % 150) + 1;
                db_save_setting_int("psalm_day", app->settings.psalm_day);
                snprintf(app->toast, sizeof(app->toast), "Advanced to Psalm %d", app->settings.psalm_day);
            }
            app->screen = SCREEN_HOME;
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_OPEN_NOTES: {
            int b = app->anchor_book > 0 ? app->anchor_book : app->read_book_id;
            int c = app->anchor_ch > 0 ? app->anchor_ch : app->read_chapter;
            if (b > 0 && c > 0) {
                ui_open_commentary(app, b, c, COMM_ENDURING_WORD);
                ui_render(app, REFRESH_FULL);
            }
            break;
        }

        case ACT_COMM_BACK:
            app->screen = app->return_screen;
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_COMM_TAB:
            ui_open_commentary(app, app->comm_book_id, app->comm_chapter, (CommentaryTab)z->p1);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_COMM_REFRESH_EW: {
            char st[128] = "";
            show_sync_progress("Checking Enduring Word for updates...");
            sync_enduring_word_chapter(app->comm_book_id, app->comm_chapter, st, sizeof(st));
            snprintf(app->toast, sizeof(app->toast), "%s", st);
            rebuild_commentary_doc(app);
            ui_render(app, REFRESH_FULL);
            break;
        }

        case ACT_SYNC_TODAY: {
            int res = sync_today_enduring_word(&app->lect, &app->plan, app->settings.psalm_day,
                                               app->settings.show_psalm, show_sync_progress);
            if (res < 0) snprintf(app->toast, sizeof(app->toast), "Offline — check Wi-Fi to sync Enduring Word");
            else if (res == 0) snprintf(app->toast, sizeof(app->toast), "Today's Enduring Word notes are up to date (%d cached)", db_count_ew_cached());
            else snprintf(app->toast, sizeof(app->toast), "Cached %d new/updated Enduring Word chapter%s (%d total)", res, res == 1 ? "" : "s", db_count_ew_cached());
            ui_render(app, REFRESH_FULL);
            break;
        }

        case ACT_BROWSER_TESTAMENT:
            app->browser_nt = z->p1;
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_BROWSER_BOOK:
            app->browser_book_id = z->p1;
            app->screen = SCREEN_BROWSER_CHAPTERS;
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_BROWSER_CHAPTER:
            ui_open_chapter(app, z->p1, z->p2);
            ui_render(app, REFRESH_FULL);
            break;

        case ACT_SET_TRANSLATION:
            if (z->p1 >= 0 && z->p1 < app->translation_count) {
                snprintf(app->settings.translation, sizeof(app->settings.translation), "%s", app->translations[z->p1].code);
                db_save_setting_str("translation", app->settings.translation);
                ui_render(app, REFRESH_PARTIAL);
            }
            break;

        case ACT_SET_PLAN:
            snprintf(app->settings.plan_id, sizeof(app->settings.plan_id), "%s", z->p1 ? "chronological" : "gen_rev");
            db_save_setting_str("plan_id", app->settings.plan_id);
            db_get_plan_day(app->settings.plan_id, app->settings.plan_day, &app->plan);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_SET_PLAN_DAY:
            app->settings.plan_day += z->p1;
            if (app->settings.plan_day < 1) app->settings.plan_day = 365;
            if (app->settings.plan_day > 365) app->settings.plan_day = 1;
            db_save_setting_int("plan_day", app->settings.plan_day);
            db_get_plan_day(app->settings.plan_id, app->settings.plan_day, &app->plan);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_SET_PSALM_TOGGLE:
            app->settings.show_psalm = !app->settings.show_psalm;
            db_save_setting_int("show_psalm", app->settings.show_psalm);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_SET_PSALM_DAY:
            app->settings.psalm_day += z->p1;
            if (app->settings.psalm_day < 1) app->settings.psalm_day = 150;
            if (app->settings.psalm_day > 150) app->settings.psalm_day = 1;
            db_save_setting_int("psalm_day", app->settings.psalm_day);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_SET_FONT_SIZE:
            app->settings.font_size = z->p1;
            db_save_setting_int("font_size", app->settings.font_size);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_SET_FRONTLIGHT:
            app->settings.frontlight = z->p1;
            db_save_setting_int("frontlight", app->settings.frontlight);
            kindle_set_frontlight(app->settings.frontlight);
            ui_render(app, REFRESH_PARTIAL);
            break;

        case ACT_SLEEP_NOW:
            do_sleep_cycle(app, 1);
            break;

        case ACT_EXIT_APP:
            app->should_exit = 1;
            break;

        default:
            break;
    }
}
