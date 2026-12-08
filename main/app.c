#include "app.h"

#include <stdio.h>
#include <string.h>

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
        timekeeping_set_unix(s_fetched.server_time);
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
    uint64_t sleep_s = s_have_planning ? REFRESH_S : RETRY_S;
    esp_sleep_enable_timer_wakeup(sleep_s * 1000000ULL);
    esp_deep_sleep_start();
}
