#ifndef LITURGICAL_H
#define LITURGICAL_H

#include <time.h>

typedef struct {
    int year;
    int month;      /* 1..12 */
    int day;        /* 1..31 */
    int dow;        /* 0=Sun .. 6=Sat */
    char iso_date[16];     /* "YYYY-MM-DD" */
    char pretty_date[64];  /* "Sunday, December 27, 2026" */
    char lit_year;         /* 'A', 'B', or 'C' */
    char slot_key[32];     /* e.g. "XMAS:SUN1", "EASTER:-46", "PROPER:15:Tue" */
    char season[32];       /* e.g. "Christmas", "Advent", "Lent" */
    char default_label[64];
} LiturgicalDay;

/* Compute exact RCL liturgical slot for any Gregorian date. */
void liturgical_compute(int year, int month, int day, LiturgicalDay *out);

/* Add/subtract delta_days from (year, month, day). */
void date_add_days(int *year, int *month, int *day, int delta_days);

/* Fill (year, month, day) with current local date. */
void date_today(int *year, int *month, int *day);

/* Sync musl libc TZ env from system `date +%z` so localtime() matches Kindle local time. */
void liturgical_sync_tz(void);

#endif
