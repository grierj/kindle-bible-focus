#include "liturgical.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Civil date <-> Julian Day Number (Howard Hinnant's exact algorithm) */
static int days_from_civil(int y, int m, int d) {
    y -= (m <= 2);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int)doe - 719468;
}

static void civil_from_days(int z, int *y_out, int *m_out, int *d_out) {
    z += 719468;
    int era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int y = (int)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1;
    unsigned m = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2);
    *y_out = y;
    *m_out = (int)m;
    *d_out = (int)d;
}

/* 0=Sun, 1=Mon, ..., 6=Sat (1970-01-01 was Thursday = 4) */
static int dow_from_days(int z) {
    int r = (z + 4) % 7;
    return r < 0 ? r + 7 : r;
}

static int easter_days(int year) {
    int a = year % 19;
    int b = year / 100;
    int c = year % 100;
    int d = b / 4;
    int e = b % 4;
    int f = (b + 8) / 25;
    int g = (b - f + 1) / 3;
    int h = (19 * a + b - d - g + 15) % 30;
    int i = c / 4;
    int k = c % 4;
    int l = (32 + 2 * e + 2 * i - h - k) % 7;
    int m = (a + 11 * h + 22 * l) / 451;
    int month = (h + l - 7 * m + 114) / 31;
    int day = ((h + l - 7 * m + 114) % 31) + 1;
    return days_from_civil(year, month, day);
}

static int advent1_days(int year) {
    int nov30 = days_from_civil(year, 11, 30);
    int dow = dow_from_days(nov30);
    if (dow <= 3) return nov30 - dow;
    return nov30 + (7 - dow);
}

static int baptism_days(int year) {
    int jan6 = days_from_civil(year, 1, 6);
    int dow = dow_from_days(jan6);
    int ahead = (dow != 0) ? (7 - dow) : 7;
    return jan6 + ahead;
}

void date_add_days(int *year, int *month, int *day, int delta_days) {
    int z = days_from_civil(*year, *month, *day) + delta_days;
    civil_from_days(z, year, month, day);
}

void liturgical_sync_tz(void) {
    /* Static musl binaries on Kindle don't always find Amazon's custom /etc/localtime,
       so derive the exact local UTC offset by comparing native `date` (which uses
       Kindle's system timezone & DST) against gmtime(). Works even on BusyBox date. */
    FILE *fp = popen("date '+%Y %m %d %H %M' 2>/dev/null", "r");
    if (!fp) return;
    int ly = 0, lm = 0, ld = 0, lH = 0, lM = 0;
    int ok = (fscanf(fp, "%d %d %d %d %d", &ly, &lm, &ld, &lH, &lM) == 5);
    pclose(fp);
    if (!ok || ly < 2000) return;

    time_t now = time(NULL);
    struct tm *gm = gmtime(&now);
    int gy = gm->tm_year + 1900, gm_m = gm->tm_mon + 1, gd = gm->tm_mday;
    int gH = gm->tm_hour, gM = gm->tm_min;

    int diff_min = (days_from_civil(ly, lm, ld) - days_from_civil(gy, gm_m, gd)) * 1440
                 + (lH * 60 + lM) - (gH * 60 + gM);
    /* Round to nearest 15 minutes in case the minute rolled over between popen and gmtime */
    int rounded = ((diff_min + (diff_min >= 0 ? 7 : -7)) / 15) * 15;
    if (rounded < -14 * 60 || rounded > 14 * 60) return;

    /* POSIX TZ sign is inverted: UTC-7 (rounded=-420) => "LOC07:00"; UTC+2 => "LOC-02:00" */
    int abs_m = rounded < 0 ? -rounded : rounded;
    char posix_tz[32];
    snprintf(posix_tz, sizeof(posix_tz), "LOC%s%02d:%02d",
             rounded <= 0 ? "" : "-", abs_m / 60, abs_m % 60);
    setenv("TZ", posix_tz, 1);
    tzset();
}

void date_today(int *year, int *month, int *day) {
    liturgical_sync_tz();
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    *year = lt->tm_year + 1900;
    *month = lt->tm_mon + 1;
    *day = lt->tm_mday;
}

void liturgical_compute(int year, int month, int day, LiturgicalDay *out) {
    static const char *DOW_SHORT[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *DOW_LONG[7]  = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char *MON_LONG[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    static const char *MON_SHORT[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    static const char *ORDINAL[9] = {
        "", "First", "Second", "Third", "Fourth", "Fifth", "Sixth", "Seventh", "Eighth"
    };

    memset(out, 0, sizeof(*out));
    int z = days_from_civil(year, month, day);
    int dow = dow_from_days(z);
    const char *dow_s = DOW_SHORT[dow];

    out->year = year;
    out->month = month;
    out->day = day;
    out->dow = dow;
    snprintf(out->iso_date, sizeof(out->iso_date), "%04d-%02d-%02d", year, month, day);
    snprintf(out->pretty_date, sizeof(out->pretty_date), "%s, %s %d, %d",
             DOW_LONG[dow], MON_LONG[month - 1], day, year);

    int adv_this = advent1_days(year);
    int lit_year_num, adv_start, next_adv;
    if (z >= adv_this - 3) {
        lit_year_num = year + 1;
        adv_start = adv_this;
        next_adv = advent1_days(year + 1);
    } else {
        lit_year_num = year;
        adv_start = advent1_days(year - 1);
        next_adv = adv_this;
    }

    int mod3 = lit_year_num % 3;
    out->lit_year = (mod3 == 1) ? 'A' : ((mod3 == 2) ? 'B' : 'C');

    int easter = easter_days(lit_year_num);

    /* Fixed dates */
    if (month == 12 && day == 24) {
        strcpy(out->slot_key, "FIXED:12-24");
        strcpy(out->season, "Christmas");
        strcpy(out->default_label, "Christmas Eve");
        return;
    }
    if (month == 12 && day == 25) {
        strcpy(out->slot_key, "FIXED:12-25");
        strcpy(out->season, "Christmas");
        strcpy(out->default_label, "Nativity of the Lord");
        return;
    }
    if (month == 1 && day == 1) {
        strcpy(out->slot_key, "FIXED:01-01");
        strcpy(out->season, "Christmas");
        strcpy(out->default_label, "New Year's Day / Holy Name");
        return;
    }
    if (month == 1 && day == 6) {
        strcpy(out->slot_key, "FIXED:01-06");
        strcpy(out->season, "Epiphany");
        strcpy(out->default_label, "Epiphany of the Lord");
        return;
    }

    /* Advent (Thu before Advent 1 through Dec 23) */
    int adv_y, adv_m, adv_d;
    civil_from_days(adv_start, &adv_y, &adv_m, &adv_d);
    int dec24_adv = days_from_civil(adv_y, 12, 24);
    int days_from_adv = z - adv_start;
    if (days_from_adv >= -3 && days_from_adv <= 27 && z < dec24_adv) {
        int wk = (days_from_adv + 3) / 7 + 1;
        if (wk >= 1 && wk <= 4) {
            snprintf(out->slot_key, sizeof(out->slot_key), "ADV:%d:%s", wk, dow_s);
            strcpy(out->season, "Advent");
            if (dow == 0)
                snprintf(out->default_label, sizeof(out->default_label), "%s Sunday of Advent", ORDINAL[wk]);
            else
                snprintf(out->default_label, sizeof(out->default_label), "%s · Advent Week %d", dow_s, wk);
            return;
        }
    }

    /* Christmas season (Dec 26 .. Jan 5) */
    if ((month == 12 && day >= 26) || (month == 1 && day <= 5)) {
        strcpy(out->season, "Christmas");
        if (dow == 0) {
            int which = (month == 12) ? 1 : 2;
            snprintf(out->slot_key, sizeof(out->slot_key), "XMAS:SUN%d", which);
            snprintf(out->default_label, sizeof(out->default_label), "%s Sunday after Christmas", ORDINAL[which]);
        } else {
            snprintf(out->slot_key, sizeof(out->slot_key), "FIXED:%02d-%02d", month, day);
            snprintf(out->default_label, sizeof(out->default_label), "Christmas · %s %d", MON_SHORT[month - 1], day);
        }
        return;
    }

    /* Easter-anchored window: Transfiguration Thu (-52) through Trinity Wed (+59) */
    int rel = z - easter;
    if (rel >= -52 && rel <= 59) {
        snprintf(out->slot_key, sizeof(out->slot_key), "EASTER:%d", rel);
        if (rel <= -47) {
            strcpy(out->season, "Epiphany");
            if (rel == -49) strcpy(out->default_label, "Transfiguration Sunday");
            else snprintf(out->default_label, sizeof(out->default_label), "%s · Transfiguration", dow_s);
        } else if (rel == -46) {
            strcpy(out->season, "Lent");
            strcpy(out->default_label, "Ash Wednesday");
        } else if (rel <= -8) {
            strcpy(out->season, "Lent");
            int wk = (rel + 45) / 7 + 1;
            if (wk < 1) wk = 1;
            if (wk > 5) wk = 5;
            if (dow == 0) snprintf(out->default_label, sizeof(out->default_label), "%s Sunday in Lent", ORDINAL[wk]);
            else snprintf(out->default_label, sizeof(out->default_label), "%s · Lent Week %d", dow_s, wk);
        } else if (rel == -7) {
            strcpy(out->season, "Holy Week");
            strcpy(out->default_label, "Palm / Passion Sunday");
        } else if (rel <= -1) {
            static const char *HW[6] = {
                "Monday of Holy Week", "Tuesday of Holy Week", "Wednesday of Holy Week",
                "Maundy Thursday", "Good Friday", "Holy Saturday"
            };
            strcpy(out->season, "Holy Week");
            strcpy(out->default_label, HW[rel + 6]);
        } else if (rel == 0) {
            strcpy(out->season, "Easter");
            strcpy(out->default_label, "Resurrection of the Lord");
        } else if (rel <= 48) {
            strcpy(out->season, "Easter");
            if (rel == 39) {
                strcpy(out->default_label, "Ascension of the Lord");
            } else {
                int wk = (rel + 3) / 7 + 1;
                if (wk > 7) wk = 7;
                if (dow == 0) snprintf(out->default_label, sizeof(out->default_label), "%s Sunday of Easter", ORDINAL[wk]);
                else snprintf(out->default_label, sizeof(out->default_label), "%s · Easter Week %d", dow_s, wk);
            }
        } else if (rel == 49) {
            strcpy(out->season, "Pentecost");
            strcpy(out->default_label, "Day of Pentecost");
        } else if (rel <= 52) {
            strcpy(out->season, "Pentecost");
            snprintf(out->default_label, sizeof(out->default_label), "%s after Pentecost", dow_s);
        } else {
            strcpy(out->season, "Pentecost");
            if (rel == 56) strcpy(out->default_label, "Trinity Sunday");
            else snprintf(out->default_label, sizeof(out->default_label), "%s · Trinity", dow_s);
        }
        return;
    }

    /* Epiphany season (Jan 7 .. Transfiguration Thu - 1) */
    if (z < easter - 52) {
        strcpy(out->season, "Epiphany");
        int bap = baptism_days(lit_year_num);
        int dfb = z - bap;
        if (dfb < -3) {
            snprintf(out->slot_key, sizeof(out->slot_key), "FIXED:%02d-%02d", month, day);
            snprintf(out->default_label, sizeof(out->default_label), "After Epiphany · %s %d", MON_SHORT[month - 1], day);
        } else {
            int wk = (dfb + 3) / 7 + 1;
            snprintf(out->slot_key, sizeof(out->slot_key), "EPIPH:%d:%s", wk, dow_s);
            if (wk == 1) {
                if (dow == 0) strcpy(out->default_label, "Baptism of the Lord");
                else snprintf(out->default_label, sizeof(out->default_label), "%s · Baptism of the Lord", dow_s);
            } else {
                const char *ord = (wk >= 2 && wk <= 8) ? ORDINAL[wk] : "Ninth";
                if (dow == 0) snprintf(out->default_label, sizeof(out->default_label), "%s Sunday after Epiphany", ord);
                else snprintf(out->default_label, sizeof(out->default_label), "%s · Epiphany Week %d", dow_s, wk);
            }
        }
        return;
    }

    /* Ordinary Time (Proper 3 .. Proper 29) anchored backward from next Advent 1 */
    strcpy(out->season, "Ordinary Time");
    int reign = next_adv - 7;
    int nearest_sun = z + (dow >= 4 ? (7 - dow) : -dow);
    int weeks_before = (reign - nearest_sun) / 7;
    int proper = 29 - weeks_before;
    snprintf(out->slot_key, sizeof(out->slot_key), "PROPER:%d:%s", proper, dow_s);
    if (proper == 29) {
        if (dow == 0) strcpy(out->default_label, "Reign of Christ (Proper 29)");
        else snprintf(out->default_label, sizeof(out->default_label), "%s · Proper 29", dow_s);
    } else {
        if (dow == 0) snprintf(out->default_label, sizeof(out->default_label), "Proper %d", proper);
        else snprintf(out->default_label, sizeof(out->default_label), "%s · Proper %d", dow_s, proper);
    }
}
