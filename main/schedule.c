#include "schedule.h"

#include <stdio.h>

#include "sdkconfig.h"

#define VALID_AFTER     1704067200  // 2024-01-01, as in timekeeping.c
#define REFRESH_S       (CONFIG_DIH_REFRESH_MINUTES * 60)
#define MAX_SLEEP_S     (CONFIG_DIH_MAX_SLEEP_HOURS * 3600)
#define MIN_SLEEP_S     30
#define CALIBRATE_S     (60 * 60)
#define FETCH_EARLY_S   (5 * 60)  // download this early rather than wake twice
#define CHANGE_MARGIN_S 10        // wake just after a course change, not just before

// Waits after failed downloads: a network that stays down must not drain the battery.
static const int RETRY_MINUTES[] = {1, 2, 5, 15, 30};
#define RETRY_COUNT (sizeof RETRY_MINUTES / sizeof RETRY_MINUTES[0])

bool schedule_clock_valid(time_t now)
{
    return now >= VALID_AFTER;
}

static bool is_class_day(int wday)
{
#if CONFIG_DIH_ACTIVE_WEEKENDS
    (void)wday;
    return true;
#else
    return wday != 0 && wday != 6;  // not Sunday or Saturday
#endif
}

static bool in_class_hours(time_t when)
{
    struct tm t;
    localtime_r(&when, &t);
    return is_class_day(t.tm_wday) && t.tm_hour >= CONFIG_DIH_ACTIVE_START_HOUR &&
           t.tm_hour < CONFIG_DIH_ACTIVE_END_HOUR;
}

// Start of the next class hours strictly after `now`.
static time_t next_class_hours_start(time_t now)
{
    struct tm t;
    localtime_r(&now, &t);
    for (int day = 0; day < 8; day++) {
        struct tm c = t;
        c.tm_mday += day;
        c.tm_hour = CONFIG_DIH_ACTIVE_START_HOUR;
        c.tm_min = c.tm_sec = 0;
        c.tm_isdst = -1;
        time_t start = mktime(&c);  // normalizes the date and fills tm_wday
        if (start > now && is_class_day(c.tm_wday)) {
            return start;
        }
    }
    return now + MAX_SLEEP_S;
}

time_t schedule_next_fetch(time_t now, bool have_planning, unsigned failures, bool drift_known)
{
    int wait = REFRESH_S;
    if (!have_planning || failures > 0) {
        size_t step = failures > 0 ? failures - 1 : 0;
        if (have_planning || step >= RETRY_COUNT) {
            step = RETRY_COUNT - 1;  // the saved planning is on screen: no hurry
        }
        int retry = RETRY_MINUTES[step] * 60;
        wait = !have_planning || retry < REFRESH_S ? retry : REFRESH_S;
    }
    time_t next = now + wait;
    if (!schedule_clock_valid(now)) {
        return next;  // can't tell the time of day
    }
    if (!in_class_hours(now) || !in_class_hours(next)) {
        next = next_class_hours_start(now);
    }
    if (failures == 0 && !drift_known && next > now + CALIBRATE_S) {
        next = now + CALIBRATE_S;  // a 2% drift would make a whole night end 15 min off
    }
    return next > now + MAX_SLEEP_S ? now + MAX_SLEEP_S : next;
}

bool schedule_fetch_due(time_t now, time_t next_fetch)
{
    return now + FETCH_EARLY_S >= next_fetch;
}

// "YYYY-MM-DD HH:MM:SS" in local time, or -1 if it doesn't parse.
static time_t parse_local(const char *text)
{
    struct tm t = {.tm_isdst = -1};
    if (sscanf(text, "%d-%d-%d %d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) {
        return -1;
    }
    t.tm_year -= 1900;
    t.tm_mon -= 1;
    return mktime(&t);
}

int64_t schedule_sleep_seconds(time_t now, time_t next_fetch, const planning_t *planning)
{
    time_t wake = next_fetch;
    if (planning && schedule_clock_valid(now)) {
        for (size_t i = 0; i < planning->count; i++) {
            const time_t changes[] = {parse_local(planning->courses[i].start), parse_local(planning->courses[i].end)};
            for (size_t j = 0; j < 2; j++) {
                if (changes[j] > now && changes[j] + CHANGE_MARGIN_S < wake) {
                    wake = changes[j] + CHANGE_MARGIN_S;
                }
            }
        }
    }
    int64_t seconds = (int64_t)(wake - now);
    if (seconds > MAX_SLEEP_S) {
        seconds = MAX_SLEEP_S;
    }
    return seconds < MIN_SLEEP_S ? MIN_SLEEP_S : seconds;
}
