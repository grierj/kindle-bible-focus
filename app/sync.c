#include "sync.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint64_t fnv1a_64(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    while (*s) {
        h ^= (unsigned char)(*s++);
        h *= 1099511628211ULL;
    }
    return h;
}

static void append_str(char **buf, size_t *len, size_t *cap, const char *s, size_t n) {
    if (*len + n + 4 >= *cap) {
        while (*len + n + 4 >= *cap) *cap = (*cap == 0) ? 16384 : (*cap * 2);
        *buf = (char *)realloc(*buf, *cap);
    }
    memcpy(*buf + *len, s, n);
    *len += n;
    (*buf)[*len] = '\0';
}

static void append_utf8(char **buf, size_t *len, size_t *cap, uint32_t cp) {
    char tmp[4];
    size_t n = 0;
    if (cp < 0x80) {
        tmp[0] = (char)cp; n = 1;
    } else if (cp < 0x800) {
        tmp[0] = (char)(0xC0 | (cp >> 6));
        tmp[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        tmp[0] = (char)(0xE0 | (cp >> 12));
        tmp[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        tmp[0] = '?'; n = 1;
    }
    append_str(buf, len, cap, tmp, n);
}

static int decode_entity(const char *s, uint32_t *cp_out) {
    if (s[0] != '&') return 0;
    const char *semi = strchr(s, ';');
    if (!semi || (semi - s) > 12) return 0;
    int elen = (int)(semi - s) + 1;
    if (s[1] == '#') {
        unsigned long v = (s[2] == 'x' || s[2] == 'X') ? strtoul(s + 3, NULL, 16) : strtoul(s + 2, NULL, 10);
        if (v > 0 && v < 0x110000) { *cp_out = (uint32_t)v; return elen; }
        return 0;
    }
    if (strncmp(s, "&amp;", 5) == 0)    { *cp_out = '&'; return 5; }
    if (strncmp(s, "&lt;", 4) == 0)     { *cp_out = '<'; return 4; }
    if (strncmp(s, "&gt;", 4) == 0)     { *cp_out = '>'; return 4; }
    if (strncmp(s, "&quot;", 6) == 0)   { *cp_out = '"'; return 6; }
    if (strncmp(s, "&apos;", 6) == 0)   { *cp_out = '\''; return 6; }
    if (strncmp(s, "&nbsp;", 6) == 0)   { *cp_out = ' '; return 6; }
    if (strncmp(s, "&rsquo;", 7) == 0)  { *cp_out = 0x2019; return 7; }
    if (strncmp(s, "&lsquo;", 7) == 0)  { *cp_out = 0x2018; return 7; }
    if (strncmp(s, "&rdquo;", 7) == 0)  { *cp_out = 0x201D; return 7; }
    if (strncmp(s, "&ldquo;", 7) == 0)  { *cp_out = 0x201C; return 7; }
    if (strncmp(s, "&mdash;", 7) == 0)  { *cp_out = 0x2014; return 7; }
    if (strncmp(s, "&ndash;", 7) == 0)  { *cp_out = 0x2013; return 7; }
    if (strncmp(s, "&hellip;", 8) == 0) { *cp_out = 0x2026; return 8; }
    return 0;
}

static int tag_is(const char *p, const char *name) {
    size_t n = strlen(name);
    if (strncasecmp(p, name, n) != 0) return 0;
    char c = p[n];
    return c == '>' || c == ' ' || c == '/' || c == '\t' || c == '\n';
}

/* Extract clean readable title + commentary body from Enduring Word HTML */
static int parse_enduring_word_html(const char *html, char *title_out, size_t title_cap, char **body_out) {
    title_out[0] = '\0';
    *body_out = NULL;

    /* Extract <h1> title */
    const char *h1 = strstr(html, "<h1");
    if (h1) {
        const char *gt = strchr(h1, '>');
        const char *end = gt ? strstr(gt, "</h1>") : NULL;
        if (gt && end) {
            gt++;
            char *tbuf = NULL; size_t tlen = 0, tcap = 0;
            int in_tag = 0;
            for (const char *q = gt; q < end; ) {
                if (*q == '<') { in_tag = 1; q++; continue; }
                if (*q == '>') { in_tag = 0; q++; continue; }
                if (in_tag) { q++; continue; }
                if (*q == '&') {
                    uint32_t cp = 0;
                    int adv = decode_entity(q, &cp);
                    if (adv) { append_utf8(&tbuf, &tlen, &tcap, cp); q += adv; continue; }
                }
                append_str(&tbuf, &tlen, &tcap, q, 1);
                q++;
            }
            if (tbuf) {
                snprintf(title_out, title_cap, "%s", tbuf);
                free(tbuf);
            }
        }
    }

    /* Find main commentary body start */
    const char *start = strstr(html, "class=\"entry-content");
    if (start) {
        const char *gt = strchr(start, '>');
        if (gt) start = gt + 1;
    }
    if (!start) start = strstr(html, "<h3>A.");
    if (!start) start = strstr(html, "<h3");
    if (!start) start = h1 ? h1 : html;

    /* Stop before footer / copyright / share widgets */
    const char *stop = strstr(start, "©");
    const char *s2 = strstr(start, "Copyright");
    if (s2 && (!stop || s2 < stop)) stop = s2;
    const char *s3 = strstr(start, "<footer");
    if (s3 && (!stop || s3 < stop)) stop = s3;
    const char *s4 = strstr(start, "class=\"sharedaddy");
    if (s4 && (!stop || s4 < stop)) stop = s4;
    if (!stop) stop = start + strlen(start);

    char *out = NULL;
    size_t len = 0, cap = 0;
    int skip_depth = 0;
    int in_heading = 0;
    int last_nl = 2;
    int last_space = 1;

    for (const char *p = start; p < stop; ) {
        if (*p == '<') {
            const char *gt = strchr(p, '>');
            if (!gt || gt >= stop) break;
            const char *t = p + 1;
            int closing = 0;
            if (*t == '/') { closing = 1; t++; }

            if (tag_is(t, "script") || tag_is(t, "style") || tag_is(t, "iframe") ||
                tag_is(t, "svg") || tag_is(t, "noscript") || tag_is(t, "nav") || tag_is(t, "button")) {
                if (!closing) skip_depth++;
                else if (skip_depth > 0) skip_depth--;
            } else if (skip_depth == 0) {
                /* Skip audio/video promo widget divs */
                if (!closing && tag_is(t, "div") &&
                    (strstr(p, "ewcm-") && strstr(p, "ewcm-") < gt)) {
                    /* Light skip handled by heading filter below */
                }
                if (tag_is(t, "h2") || tag_is(t, "h3") || tag_is(t, "h4")) {
                    if (!closing) {
                        if (len > 0 && last_nl < 2) {
                            append_str(&out, &len, &cap, "\n\n", 2);
                        }
                        append_str(&out, &len, &cap, "## ", 3);
                        in_heading = 1;
                        last_nl = 0;
                        last_space = 1;
                    } else {
                        append_str(&out, &len, &cap, "\n\n", 2);
                        in_heading = 0;
                        last_nl = 2;
                        last_space = 1;
                    }
                } else if (tag_is(t, "p") || tag_is(t, "li") || tag_is(t, "blockquote")) {
                    if (!closing) {
                        if (len > 0 && last_nl < 2) {
                            append_str(&out, &len, &cap, "\n\n", 2);
                            last_nl = 2;
                        }
                        if (tag_is(t, "li")) {
                            append_str(&out, &len, &cap, "• ", 4);
                        }
                        last_space = 1;
                    } else {
                        if (last_nl < 2) {
                            append_str(&out, &len, &cap, "\n\n", 2);
                            last_nl = 2;
                        }
                        last_space = 1;
                    }
                } else if (tag_is(t, "br")) {
                    append_str(&out, &len, &cap, "\n", 1);
                    last_nl++;
                    last_space = 1;
                } else if (tag_is(t, "div") || tag_is(t, "span")) {
                    if (closing && !last_space && len > 0) {
                        append_str(&out, &len, &cap, " ", 1);
                        last_space = 1;
                    }
                }
            }
            p = gt + 1;
            continue;
        }

        if (skip_depth > 0) { p++; continue; }

        if (*p == '&') {
            uint32_t cp = 0;
            int adv = decode_entity(p, &cp);
            if (adv) {
                if (cp == ' ' || cp == '\t' || cp == '\n') {
                    if (!last_space) { append_str(&out, &len, &cap, " ", 1); last_space = 1; }
                } else {
                    append_utf8(&out, &len, &cap, cp);
                    last_space = 0;
                    last_nl = 0;
                }
                p += adv;
                continue;
            }
        }

        unsigned char ch = (unsigned char)*p;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            if (!last_space && !in_heading) {
                append_str(&out, &len, &cap, " ", 1);
                last_space = 1;
            } else if (!last_space && in_heading) {
                append_str(&out, &len, &cap, " ", 1);
                last_space = 1;
            }
            p++;
            continue;
        }
        append_str(&out, &len, &cap, p, 1);
        last_space = 0;
        last_nl = 0;
        p++;
    }

    if (!out || len < 100) {
        free(out);
        return -1;
    }

    /* Trim boilerplate "Listen or watch" audio/video widget at top */
    const char *marker = strstr(out, "## Summary");
    if (!marker || (marker - out) > 2500) {
        marker = strstr(out, "## A.");
    }
    if (marker && (marker - out) < 3500) {
        size_t keep = strlen(marker);
        memmove(out, marker, keep + 1);
    }

    *body_out = out;
    return 0;
}

SyncResult sync_enduring_word_chapter(int book_id, int chapter, char *status_msg, size_t status_len) {
    BookInfo book;
    if (db_get_book(book_id, &book) != 0) {
        if (status_msg) snprintf(status_msg, status_len, "Unknown book %d", book_id);
        return SYNC_OFFLINE;
    }

    CachedCommentary existing;
    int has_cache = (db_get_ew_cache(book_id, chapter, &existing) == 0);

    char url[256];
    snprintf(url, sizeof(url), "https://enduringword.com/bible-commentary/%s-%d/", book.ew_slug, chapter);

    const char *hdr_file = "/tmp/ew_hdr.txt";
    const char *body_file = "/tmp/ew_body.html";
    unlink(hdr_file);
    unlink(body_file);

    char cmd[1024];
    if (has_cache && existing.etag[0]) {
        snprintf(cmd, sizeof(cmd),
                 "curl -sL --max-time 15 --connect-timeout 6 "
                 "-A 'KindleBibleFocus/1.0 (personal daily study)' "
                 "-H 'If-None-Match: %s' -D '%s' -o '%s' -w '%%{http_code}' '%s'",
                 existing.etag, hdr_file, body_file, url);
    } else {
        snprintf(cmd, sizeof(cmd),
                 "curl -sL --max-time 15 --connect-timeout 6 "
                 "-A 'KindleBibleFocus/1.0 (personal daily study)' "
                 "-D '%s' -o '%s' -w '%%{http_code}' '%s'",
                 hdr_file, body_file, url);
    }

    FILE *fp = popen(cmd, "r");
    if (!fp) {
        db_free_ew_cache(&existing);
        return SYNC_OFFLINE;
    }
    char code_buf[16] = "";
    if (fgets(code_buf, sizeof(code_buf), fp) == NULL) code_buf[0] = '\0';
    pclose(fp);
    int http_code = atoi(code_buf);

    if (http_code == 304 && has_cache) {
        db_put_ew_cache(book_id, chapter, existing.title, existing.body, existing.etag, existing.content_hash, 0);
        if (status_msg) snprintf(status_msg, status_len, "%s %d: up to date (304)", book.name, chapter);
        db_free_ew_cache(&existing);
        unlink(hdr_file);
        unlink(body_file);
        return SYNC_UNCHANGED;
    }

    if (http_code != 200) {
        if (status_msg) snprintf(status_msg, status_len, "%s %d: offline (HTTP %d)", book.name, chapter, http_code);
        db_free_ew_cache(&existing);
        unlink(hdr_file);
        unlink(body_file);
        return SYNC_OFFLINE;
    }

    /* Extract ETag header if present */
    char new_etag[128] = "";
    FILE *hf = fopen(hdr_file, "r");
    if (hf) {
        char line[256];
        while (fgets(line, sizeof(line), hf)) {
            if (strncasecmp(line, "etag:", 5) == 0) {
                char *v = line + 5;
                while (*v == ' ' || *v == '\t') v++;
                char *e = v + strlen(v);
                while (e > v && (e[-1] == '\r' || e[-1] == '\n' || e[-1] == ' ')) *--e = '\0';
                /* Sanitize single quotes for shell safety */
                for (char *q = v; *q; q++) if (*q == '\'') *q = '"';
                snprintf(new_etag, sizeof(new_etag), "%s", v);
            }
        }
        fclose(hf);
    }

    /* Read downloaded HTML */
    FILE *bf = fopen(body_file, "rb");
    if (!bf) {
        db_free_ew_cache(&existing);
        return SYNC_OFFLINE;
    }
    fseek(bf, 0, SEEK_END);
    long fsz = ftell(bf);
    fseek(bf, 0, SEEK_SET);
    if (fsz <= 0 || fsz > 2 * 1024 * 1024) {
        fclose(bf);
        db_free_ew_cache(&existing);
        return SYNC_OFFLINE;
    }
    char *html = (char *)malloc((size_t)fsz + 1);
    size_t nread = fread(html, 1, (size_t)fsz, bf);
    html[nread] = '\0';
    fclose(bf);
    unlink(hdr_file);
    unlink(body_file);

    char title[192] = "";
    char *clean_body = NULL;
    if (parse_enduring_word_html(html, title, sizeof(title), &clean_body) != 0) {
        free(html);
        db_free_ew_cache(&existing);
        if (status_msg) snprintf(status_msg, status_len, "%s %d: parse error", book.name, chapter);
        return SYNC_OFFLINE;
    }
    free(html);

    if (!title[0]) snprintf(title, sizeof(title), "%s %d — Enduring Word", book.name, chapter);

    char hash_hex[32];
    snprintf(hash_hex, sizeof(hash_hex), "%016llx", (unsigned long long)fnv1a_64(clean_body));

    int changed = (!has_cache || strcmp(existing.content_hash, hash_hex) != 0);
    db_put_ew_cache(book_id, chapter, title, clean_body, new_etag, hash_hex, changed);
    free(clean_body);
    db_free_ew_cache(&existing);

    if (changed) {
        if (status_msg) snprintf(status_msg, status_len, "%s %d: %s", book.name, chapter, has_cache ? "updated!" : "cached!");
        return SYNC_UPDATED;
    } else {
        if (status_msg) snprintf(status_msg, status_len, "%s %d: unchanged", book.name, chapter);
        return SYNC_UNCHANGED;
    }
}

static void add_pair_unique(int *books, int *chs, int *n, int max_n, int b, int c) {
    if (b < 1 || b > 66 || c < 1 || *n >= max_n) return;
    for (int i = 0; i < *n; i++) {
        if (books[i] == b && chs[i] == c) return;
    }
    books[*n] = b;
    chs[*n] = c;
    (*n)++;
}

int sync_today_enduring_word(const LectionaryDay *lect, const PlanDay *plan, int psalm_day,
                             int show_psalm, void (*on_progress)(const char *msg)) {
    /* Collect unique (book_id, chapter) pairs for today */
    int books[64], chs[64], n = 0;

    if (lect) {
        for (int i = 0; i < lect->count; i++) {
            const PassageRef *r = &lect->readings[i];
            if (r->seg_count > 0) {
                for (int s = 0; s < r->seg_count; s++) {
                    add_pair_unique(books, chs, &n, 64, r->segs[s].book_id, r->segs[s].ch_start);
                    if (r->segs[s].ch_end != r->segs[s].ch_start)
                        add_pair_unique(books, chs, &n, 64, r->segs[s].book_id, r->segs[s].ch_end);
                }
            } else {
                add_pair_unique(books, chs, &n, 64, r->book_id, r->ch_start);
                if (r->ch_end != r->ch_start)
                    add_pair_unique(books, chs, &n, 64, r->book_id, r->ch_end);
            }
        }
    }
    if (plan) {
        for (int i = 0; i < plan->count; i++) {
            add_pair_unique(books, chs, &n, 64, plan->book_ids[i], plan->chapters[i]);
        }
    }
    if (show_psalm && psalm_day >= 1 && psalm_day <= 150) {
        add_pair_unique(books, chs, &n, 64, 19, psalm_day);
    }

    int updated = 0, offline_streak = 0;
    for (int i = 0; i < n; i++) {
        BookInfo bi;
        char msg[128];
        if (db_get_book(books[i], &bi) == 0 && on_progress) {
            snprintf(msg, sizeof(msg), "Syncing Enduring Word (%d/%d): %s %d...", i + 1, n, bi.name, chs[i]);
            on_progress(msg);
        }
        SyncResult r = sync_enduring_word_chapter(books[i], chs[i], msg, sizeof(msg));
        if (r == SYNC_UPDATED) { updated++; offline_streak = 0; }
        else if (r == SYNC_UNCHANGED) { offline_streak = 0; }
        else {
            offline_streak++;
            if (offline_streak >= 2) return -1; /* Device is offline; stop quickly */
        }
        if (i + 1 < n) usleep(400000); /* Polite 0.4s pause between requests */
    }
    return updated;
}
