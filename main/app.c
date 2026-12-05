#include "app.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "planning.h"
#include "rooms.h"
#include "sdkconfig.h"
#include "settings.h"
#include "timekeeping.h"
#include "ui.h"
#include "wifi.h"

static const char *TAG = "app";

#define SECONDS(s)        ((int64_t)(s) * 1000000)
#define REFRESH_US        SECONDS(CONFIG_DIH_REFRESH_MINUTES * 60)
#define RETRY_US          SECONDS(30)  // while there is nothing to show yet
#define REDRAW_US         SECONDS(30)  // re-check which course is current
#define MENU_TIMEOUT_US   SECONDS(CONFIG_DIH_MENU_TIMEOUT_S)
#define BOOT_WIFI_WAIT_MS 20000

#define MAX_BUILDINGS 8
#define MAX_FLOORS    10
#define MAX_ROOMS     32

typedef enum {
    SCREEN_PLANNING,
} screen_t;

static struct {
    QueueHandle_t queue;
    screen_t screen;
    int room_id;  // -1: none

    // Planning of room_id, if have_planning
    planning_t planning;
    bool have_planning;
    bool offline;        // last refresh failed
    char fetched_at[6];  // "HH:MM" of the last successful refresh
    int64_t last_fetch_us, last_draw_us, last_input_us;
} s = {.room_id = -1};

static planning_t s_fetched;  // fetch target, so a failure keeps the old planning

void app_post(app_event_t event)
{
    if (s.queue) {
        xQueueSend(s.queue, &event, 0);
    }
}

// ---- Planning ---------------------------------------------------------------

static void show_planning(void)
{
    const room_t *room = room_by_id(s.room_id);
    const char *name = room ? room->name : "Salle";
    s.last_draw_us = esp_timer_get_time();
    if (!s.have_planning) {
        ui_message(name, wifi_connected() ? "Planning indisponible, nouvel essai bientot" : "Pas de connexion Wi-Fi");
        return;
    }
    char now[20];
    bool clock_ok = timekeeping_now(now);
    ui_planning(name, &s.planning, clock_ok ? now : NULL, s.offline, s.fetched_at);
}

static void refresh_planning(void)
{
    s.last_fetch_us = esp_timer_get_time();
    if (wifi_connected() && planning_fetch(s.room_id, &s_fetched)) {
        timekeeping_set_unix(s_fetched.server_time);
        s.planning = s_fetched;
        s.have_planning = true;
        s.offline = false;
        char now[20];
        if (timekeeping_now(now)) {
            snprintf(s.fetched_at, sizeof s.fetched_at, "%.5s", now + 11);
        }
    } else {
        s.offline = true;
    }
    show_planning();
}

// ---- Events -----------------------------------------------------------------

static void handle(app_event_t event)
{
    if (event == APP_EVENT_SELECT) {
        refresh_planning();  // refresh on demand
    }
}

static void tick(void)
{
    int64_t now = esp_timer_get_time();

    int64_t every = s.have_planning ? REFRESH_US : RETRY_US;
    if (now - s.last_fetch_us > every) {
        refresh_planning();
    } else if (now - s.last_draw_us > REDRAW_US) {
        show_planning();  // a course may have started or ended
    }
}

void app_run(void)
{
    s.queue = xQueueCreate(8, sizeof(app_event_t));
    timekeeping_init();
    ui_init();  // claims SPI2 for the display
    wifi_start();

    s.room_id = settings_get_room();
    const room_t *room = room_by_id(s.room_id);
    if (!room) {
        s.room_id = 195;
    } else {
        ESP_LOGI(TAG, "room %d (%s)", room->id, room->name);
        s.screen = SCREEN_PLANNING;
        wifi_wait_connected(pdMS_TO_TICKS(BOOT_WIFI_WAIT_MS));
        refresh_planning();
    }

    for (;;) {
        app_event_t event;
        if (xQueueReceive(s.queue, &event, pdMS_TO_TICKS(1000))) {
            s.last_input_us = esp_timer_get_time();
            handle(event);
        }
        tick();
    }
}
