/**
 * Time, date and weather text for the Aura screens. LVGL-thread helpers only:
 * nothing here blocks or takes a lock. Weather values are the clock module's
 * lock-free globals (clock_screen.h), written by clockBgTask; a torn read is
 * cosmetic, which is the same contract every clock face already lives with.
 */
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "aura.h"
#include "i18n.h"
#include "aura_ui.h"
#include "clock_screen.h"

bool auraNow(struct tm* out) {
    // Never blocks, and never fails once the clock is set. getLocalTime(out, 0)
    // did both wrong: its loop is `while (millis() - start <= ms)`, so with
    // ms = 0 it returns false WITHOUT reading the time whenever a 1 ms tick
    // (or a pre-emption) lands between its two millis() reads. The player's
    // clock caption took that false as "no time" and swapped to the Next-up
    // line for a second, at random. Same "synced" test as getLocalTime.
    time_t now = time(nullptr);
    localtime_r(&now, out);
    return out->tm_year > (2016 - 1900);
}

void auraTimeParts(const struct tm* t, char* hh, size_t hn, char* mm, size_t mn) {
    int h = t->tm_hour;
    if (clock_12h) {
        h %= 12;
        if (h == 0) h = 12;
        snprintf(hh, hn, "%d", h);           // 12-hour: "6", not "06"
    } else {
        snprintf(hh, hn, "%02d", h);         // 24-hour keeps it: "08" reads as a time
    }
    snprintf(mm, mn, "%02d", t->tm_min);
}

bool auraTimeText(const struct tm* t, char* hhmm, size_t n, char* ampm, size_t an) {
    char hh[4], mm[4];
    auraTimeParts(t, hh, sizeof(hh), mm, sizeof(mm));
    snprintf(hhmm, n, "%s:%s", hh, mm);
    if (ampm && an) {
        if (clock_12h) snprintf(ampm, an, "%s", t->tm_hour < 12 ? "AM" : "PM");
        else ampm[0] = 0;
    }
    return true;
}

void auraDateText(const struct tm* t, char* out, size_t n) {
    static const char* const DAYS[] = { TR_N("Sunday"), TR_N("Monday"), TR_N("Tuesday"), TR_N("Wednesday"),
                                        TR_N("Thursday"), TR_N("Friday"), TR_N("Saturday") };
    static const char* const MONTHS[] = { TR_N("January"), TR_N("February"), TR_N("March"), TR_N("April"), TR_N("May"), TR_N("June"),
                                          TR_N("July"), TR_N("August"), TR_N("September"), TR_N("October"), TR_N("November"),
                                          TR_N("December") };
    int wd = (t->tm_wday >= 0 && t->tm_wday < 7) ? t->tm_wday : 0;
    int mo = (t->tm_mon >= 0 && t->tm_mon < 12) ? t->tm_mon : 0;
    snprintf(out, n, tr("%s %d %s"), tr(DAYS[wd]), t->tm_mday, tr(MONTHS[mo]));
}

bool auraWeatherValid(void) {
    return clock_weather_enabled && clock_wx_valid;
}

const char* auraWxGlyph(int wmo, bool night) {
    if (wmo <= 1)  return night ? AU_IC_MOON : AU_IC_SUN;
    if (wmo == 2)  return night ? AU_IC_CLOUD : AU_IC_CLOUD_SUN;
    if (wmo == 3)  return AU_IC_CLOUD;
    if (wmo == 45 || wmo == 48) return AU_IC_FOG;
    if (wmo >= 51 && wmo <= 67) return AU_IC_RAIN;
    if (wmo >= 71 && wmo <= 77) return AU_IC_SNOW;
    if (wmo >= 80 && wmo <= 82) return AU_IC_RAIN;
    if (wmo == 85 || wmo == 86) return AU_IC_SNOW;
    if (wmo >= 95) return AU_IC_STORM;
    return AU_IC_CLOUD;
}

const char* auraWxCondition(int wmo) {
    if (wmo == 0)  return trc("weather", "Clear");
    if (wmo == 1)  return tr("Mostly clear");
    if (wmo == 2)  return tr("Partly cloudy");
    if (wmo == 3)  return tr("Overcast");
    if (wmo == 45 || wmo == 48) return tr("Fog");
    if (wmo >= 51 && wmo <= 57) return tr("Drizzle");
    if (wmo >= 61 && wmo <= 67) return tr("Rain");
    if (wmo >= 71 && wmo <= 77) return tr("Snow");
    if (wmo >= 80 && wmo <= 82) return tr("Showers");
    if (wmo == 85 || wmo == 86) return tr("Snow showers");
    if (wmo >= 95) return tr("Thunderstorm");
    return "";
}

static int hhmmToMin(const char* s) {
    int h, m;
    if (!s || sscanf(s, "%d:%d", &h, &m) != 2) return -1;
    if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
    return h * 60 + m;
}

bool auraIsNightHour(int hour) {
    int rise = hhmmToMin(clock_wx_sunrise), set = hhmmToMin(clock_wx_sunset);
    if (rise < 0 || set < 0) return hour < 7 || hour >= 20;   // no sun times yet
    int m = hour * 60 + 30;                                   // the middle of the hour
    return m < rise || m >= set;
}

bool auraStopTimeText(int secs_left, char* out, size_t n) {
    time_t now = time(nullptr);
    struct tm t;
    if (!auraNow(&t)) return false;
    time_t end = now + (secs_left > 0 ? secs_left : 0);
    struct tm e;
    localtime_r(&end, &e);
    char hhmm[8], ap[4];
    auraTimeText(&e, hhmm, sizeof(hhmm), ap, sizeof(ap));
    if (ap[0]) snprintf(out, n, "%s %s", hhmm, ap);
    else       snprintf(out, n, "%s", hhmm);
    return true;
}
