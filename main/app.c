#include "app.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "epaper.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "planning.h"
#include "rooms.h"
#include "sdkconfig.h"
#include "settings.h"
#include "timekeeping.h"
#include "ui.h"
#include "wifi.h"

static const char *TAG = "app";

#define REFRESH_S         (CONFIG_DIH_REFRESH_MINUTES * 60ULL)
#define RETRY_S           60ULL  // while there is nothing to show yet
#define MAX_SLEEP_S       (CONFIG_DIH_MAX_SLEEP_HOURS * 3600LL)
#define MIN_SLEEP_S       30LL
#define BOUNDARY_MARGIN_S 30LL  // wake just after a course starts/ends, despite timer drift
#define CLOCK_VALID_AFTER 1704067200  // 2024-01-01, as in timekeeping.c
#define BOOT_WIFI_WAIT_MS 15000

// Kept in RTC memory across Deep-sleep so offline fallback survives sleep cycles.
RTC_DATA_ATTR static planning_t s_planning;
RTC_DATA_ATTR static bool s_have_planning;
RTC_DATA_ATTR static char s_fetched_at[6];

static planning_t s_fetched;  // fetch target, so a failure keeps the old planning

void app_post(app_event_t event)
{
    (void)event;
}

static void show_planning(int room_id, bool connected, bool offline)
{
    const room_t *room = room_by_id(room_id);
    const char *name = room ? room->name : "Salle";
    if (!s_have_planning) {
        ui_message(name, connected ? "Planning indisponible, nouvel essai bientot" : "Pas de connexion Wi-Fi");
        return;
    }
    char now[20];
    bool clock_ok = timekeeping_now(now);
    ui_planning(name, &s_planning, clock_ok ? now : NULL, offline, s_fetched_at);
}

// ---- Sleep schedule -----------------------------------------------------------

static bool is_class_day(int wday)
{
#if CONFIG_DIH_ACTIVE_WEEKENDS
    (void)wday;
    return true;
#else
    return wday != 0 && wday != 6;  // not Sunday or Saturday
#endif
}

static bool in_class_hours(const struct tm *t)
{
    return is_class_day(t->tm_wday) && t->tm_hour >= CONFIG_DIH_ACTIVE_START_HOUR &&
           t->tm_hour < CONFIG_DIH_ACTIVE_END_HOUR;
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

// "YYYY-MM-DD HH:MM:SS" (local time), or -1.
static time_t parse_local(const char *s)
{
    struct tm t = {.tm_isdst = -1};
    if (sscanf(s, "%d-%d-%d %d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) {
        return -1;
    }
    t.tm_year -= 1900;
    t.tm_mon -= 1;
    return mktime(&t);
}

// During class hours: the usual interval. Outside: until the next class hours,
// capped so the clock and planning are resynced now and then. Either way, wake
// just after a course in the planning starts or ends, so the screen follows.
static uint64_t sleep_seconds(void)
{
    int64_t normal = s_have_planning ? REFRESH_S : RETRY_S;
    time_t now = time(NULL);
    if (now < CLOCK_VALID_AFTER) {
        return normal;  // clock never set: can't tell the time of day
    }
    struct tm t;
    localtime_r(&now, &t);
    time_t wake = in_class_hours(&t) ? now + normal : next_class_hours_start(now);
    if (s_have_planning) {
        for (size_t i = 0; i < s_planning.count; i++) {
            const time_t bounds[] = {parse_local(s_planning.courses[i].start),
                                     parse_local(s_planning.courses[i].end)};
            for (size_t j = 0; j < 2; j++) {
                time_t at = bounds[j] + BOUNDARY_MARGIN_S;
                if (bounds[j] > 0 && at > now && at < wake) {
                    wake = at;
                }
            }
        }
    }
    int64_t seconds = (int64_t)(wake - now);
    if (seconds > MAX_SLEEP_S) {
        seconds = MAX_SLEEP_S;
    }
    if (seconds < MIN_SLEEP_S) {
        seconds = MIN_SLEEP_S;
    }
    return (uint64_t)seconds;
}

void app_run(void)
{
    // 1. Release Deep-sleep pin holds and power display VCC early while Wi-Fi initializes.
    epaper_power_on();
    timekeeping_init();
    ui_init();

    int room_id = settings_get_room();
    const room_t *room = room_by_id(room_id);
    if (!room) {
        room_id = 195;
    } else {
        ESP_LOGI(TAG, "room %d (%s)", room->id, room->name);
    }

    // 2. Fast Wi-Fi connect (cached BSSID/channel + optional Static IP) & fetch payload.
    wifi_start();
    bool connected = wifi_wait_connected(pdMS_TO_TICKS(BOOT_WIFI_WAIT_MS));
    bool offline = false;
    if (connected && planning_fetch(room_id, &s_fetched)) {
        timekeeping_sync(s_fetched.server_time_us);
        s_planning = s_fetched;
        s_have_planning = true;
        char now[20];
        if (timekeeping_now(now)) {
            snprintf(s_fetched_at, sizeof s_fetched_at, "%.5s", now + 11);
        }
    } else {
        offline = true;
    }

    // 3. Kill Wi-Fi immediately before touching the display.
    wifi_stop();

    // 4. Render & refresh display (Light-sleep on BUSY) only if content changed.
    show_planning(room_id, connected, offline);

    // 5. Cut display power, hold all pins LOW to prevent leakage, and Deep-sleep.
    epaper_power_off();
    uint64_t sleep_s = sleep_seconds();
    ESP_LOGI(TAG, "sleeping %llu s", sleep_s);
    esp_sleep_enable_timer_wakeup(timekeeping_sleep_us(sleep_s * 1000000ULL));
    esp_deep_sleep_start();
}
