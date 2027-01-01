#include "app.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "button.h"
#include "epaper.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "planning.h"
#include "rooms.h"
#include "schedule.h"
#include "sdkconfig.h"
#include "settings.h"
#include "setup.h"
#include "timekeeping.h"
#include "ui.h"
#include "web_server.h"
#include "wifi.h"

static const char *TAG = "app";

#define BOOT_WIFI_WAIT_MS 15000

// Kept in RTC memory across Deep-sleep so offline fallback survives sleep cycles.
RTC_DATA_ATTR static planning_t s_planning;
RTC_DATA_ATTR static bool s_have_planning;
RTC_DATA_ATTR static char s_fetched_at[6];
RTC_DATA_ATTR static bool s_offline;       // the last download failed
RTC_DATA_ATTR static unsigned s_failures;  // failed downloads in a row
RTC_DATA_ATTR static time_t s_next_fetch;  // 0 after a reset: download right away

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

// Downloads the planning, with Wi-Fi on for as short as possible. Returns
// whether Wi-Fi connected.
static bool download(int room_id)
{
    wifi_start();
    bool connected = wifi_wait_connected(pdMS_TO_TICKS(BOOT_WIFI_WAIT_MS));
    if (connected) {
        web_server_start();  // logs its own errors; the planning matters more
    }
    if (connected && planning_fetch(room_id, &s_fetched)) {
        timekeeping_sync(s_fetched.server_time_us);
        s_planning = s_fetched;
        s_have_planning = true;
        s_offline = false;
        s_failures = 0;
        char now[20];
        if (timekeeping_now(now)) {
            snprintf(s_fetched_at, sizeof s_fetched_at, "%.5s", now + 11);
        }
    } else {
        s_offline = true;
        s_failures++;
    }
    web_server_stop();
    wifi_stop();
    s_next_fetch = schedule_next_fetch(time(NULL), s_have_planning, s_failures, timekeeping_drift_known());
    return connected;
}

// The default log level is WARN, to keep the Wi-Fi driver quiet; these are ours.
static void log_init(void)
{
    static const char *const tags[] = {"app", "button", "dns", "epaper", "planning", "setup", "time", "ui", "web_server"};
    for (size_t i = 0; i < sizeof tags / sizeof tags[0]; i++) {
        esp_log_level_set(tags[i], ESP_LOG_INFO);
    }
}

void app_run(void)
{
    log_init();
    epaper_wake();
    timekeeping_init();
    ui_init();

    bool setup_requested = button_setup_requested();
    const room_t *room = room_by_id(settings_get_room());
    if (!room || setup_requested) {
        setup_run();  // never returns
    }
    int room_id = room->id;
    ESP_LOGI(TAG, "room %d (%s)", room->id, room->name);

    // 1. Download if it is time to, or if the button asks. Otherwise this wake is for a course that
    // starts or ends: the saved planning is enough, Wi-Fi stays off.
    time_t now = time(NULL);
    bool connected = false;
    if (button_woke() || !s_have_planning || !schedule_clock_valid(now) || schedule_fetch_due(now, s_next_fetch)) {
        connected = download(room_id);
    } else {
        ESP_LOGI(TAG, "using the saved planning, Wi-Fi off");
    }

    // 2. Refresh the display, only if its content changed.
    show_planning(room_id, connected, s_offline);

    // 3. Hold the display pins (and cut its power if it has a switch), then Deep-sleep.
    epaper_power_off();
    button_arm_wake();  // may wait for its release: before the sleep time is computed
    int64_t sleep_s = schedule_sleep_seconds(time(NULL), s_next_fetch, s_have_planning ? &s_planning : NULL);
    ESP_LOGI(TAG, "sleeping %lld s", sleep_s);
    esp_sleep_enable_timer_wakeup(timekeeping_sleep_us((uint64_t)sleep_s * 1000000ULL));
    esp_deep_sleep_start();
}
