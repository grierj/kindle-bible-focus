#ifndef SYNC_H
#define SYNC_H

#include "db.h"
#include <stddef.h>

typedef enum {
    SYNC_UNCHANGED = 0,  /* 304 Not Modified or identical content hash */
    SYNC_UPDATED   = 1,  /* Newly downloaded or updated delta saved to cache */
    SYNC_OFFLINE   = -1  /* Network unavailable or HTTP error */
} SyncResult;

/* Politely fetch/check Enduring Word commentary for (book_id, chapter) via curl.
   Uses If-None-Match ETag and FNV-1a content hash to detect deltas cleanly. */
SyncResult sync_enduring_word_chapter(int book_id, int chapter, char *status_msg, size_t status_len);

/* Sync all chapters referenced by today's lectionary + reading plan + daily psalm.
   Returns number of newly updated chapters, or -1 if completely offline. */
int sync_today_enduring_word(const LectionaryDay *lect, const PlanDay *plan, int psalm_day,
                             int show_psalm, void (*on_progress)(const char *msg));

#endif
