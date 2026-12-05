#include "app.h"

#include <stdio.h>
#include <string.h>

#include "buttons.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "planning.h"
#include "rfid.h"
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
    SCREEN_MAINTENANCE,  // no room configured
    SCREEN_PLANNING,
    SCREEN_BUILDINGS,  // maintenance menu, 3 levels
    SCREEN_FLOORS,
    SCREEN_ROOMS,
} screen_t;

static struct {
    QueueHandle_t queue;
    screen_t screen;
    int room_id;  // -1: none

    // Menu
    char buildings[MAX_BUILDINGS];
    size_t building_count, building;
    int floors[MAX_FLOORS];
    size_t floor_count, floor;
    const room_t *rooms[MAX_ROOMS];
    size_t room_count, room;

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

static bool in_menu(void)
{
    return s.screen == SCREEN_BUILDINGS || s.screen == SCREEN_FLOORS || s.screen == SCREEN_ROOMS;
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

// ---- Maintenance menu -------------------------------------------------------

static void show_buildings(void)
{
    char labels[MAX_BUILDINGS][16];
    const char *items[MAX_BUILDINGS];
    for (size_t i = 0; i < s.building_count; i++) {
        snprintf(labels[i], sizeof labels[i], "Batiment %c", s.buildings[i]);
        items[i] = labels[i];
    }
    s.screen = SCREEN_BUILDINGS;
    ui_list("Choisir le batiment", items, s.building_count, s.building);
}

static void show_floors(void)
{
    char labels[MAX_FLOORS][20];
    const char *items[MAX_FLOORS];
    for (size_t i = 0; i < s.floor_count; i++) {
        if (s.floors[i] == 0) {
            snprintf(labels[i], sizeof labels[i], "Rez-de-chaussee");
        } else {
            snprintf(labels[i], sizeof labels[i], "Etage %d", s.floors[i]);
        }
        items[i] = labels[i];
    }
    char title[32];
    snprintf(title, sizeof title, "Batiment %c : etage", s.buildings[s.building]);
    s.screen = SCREEN_FLOORS;
    ui_list(title, items, s.floor_count, s.floor);
}

static void show_rooms(void)
{
    const char *items[MAX_ROOMS];
    for (size_t i = 0; i < s.room_count; i++) {
        items[i] = s.rooms[i]->name;
    }
    char title[32];
    snprintf(title, sizeof title, "Batiment %c, etage %d : salle", s.buildings[s.building], s.floors[s.floor]);
    s.screen = SCREEN_ROOMS;
    ui_list(title, items, s.room_count, s.room);
}

// Each level starts on the configured room's entry, when it is there.
static void open_buildings(void)
{
    const room_t *current = room_by_id(s.room_id);
    s.building_count = room_buildings(s.buildings, MAX_BUILDINGS);
    s.building = 0;
    for (size_t i = 0; current && i < s.building_count; i++) {
        if (s.buildings[i] == room_building(current)) {
            s.building = i;
        }
    }
    show_buildings();
}

static void open_floors(void)
{
    const room_t *current = room_by_id(s.room_id);
    char building = s.buildings[s.building];
    s.floor_count = room_floors(building, s.floors, MAX_FLOORS);
    s.floor = 0;
    for (size_t i = 0; current && room_building(current) == building && i < s.floor_count; i++) {
        if (s.floors[i] == room_floor(current)) {
            s.floor = i;
        }
    }
    show_floors();
}

static void open_rooms(void)
{
    s.room_count = rooms_on(s.buildings[s.building], s.floors[s.floor], s.rooms, MAX_ROOMS);
    s.room = 0;
    for (size_t i = 0; i < s.room_count; i++) {
        if (s.rooms[i]->id == s.room_id) {
            s.room = i;
        }
    }
    show_rooms();
}

static void leave_menu(void)
{
    if (s.room_id < 0) {
        s.screen = SCREEN_MAINTENANCE;
        ui_maintenance();
        return;
    }
    s.screen = SCREEN_PLANNING;
    if (s.have_planning) {
        show_planning();
    } else {
        refresh_planning();
    }
}

static void choose_room(const room_t *room)
{
    ESP_LOGI(TAG, "room set to %d (%s)", room->id, room->name);
    if (room->id != s.room_id) {
        s.room_id = room->id;
        s.have_planning = false;
        settings_set_room(room->id);
    }
    s.screen = SCREEN_PLANNING;
    ui_message(room->name, "Chargement du planning...");
    refresh_planning();
}

// ---- Events -----------------------------------------------------------------

static size_t step(size_t index, size_t count, int delta)
{
    return count == 0 ? 0 : (index + count + delta) % count;
}

static void handle(app_event_t event)
{
    if (event == APP_EVENT_ADMIN_CARD) {
        if (!in_menu()) {
            open_buildings();
        }
        return;
    }
    int delta = event == APP_EVENT_UP ? -1 : event == APP_EVENT_DOWN ? 1 : 0;

    switch (s.screen) {
        case SCREEN_MAINTENANCE:
            break;
        case SCREEN_PLANNING:
            if (event == APP_EVENT_SELECT) {
                refresh_planning();  // refresh on demand
            }
            break;
        case SCREEN_BUILDINGS:
            if (delta) {
                s.building = step(s.building, s.building_count, delta);
                show_buildings();
            } else if (event == APP_EVENT_SELECT && s.building_count) {
                open_floors();
            } else if (event == APP_EVENT_BACK) {
                leave_menu();
            }
            break;
        case SCREEN_FLOORS:
            if (delta) {
                s.floor = step(s.floor, s.floor_count, delta);
                show_floors();
            } else if (event == APP_EVENT_SELECT && s.floor_count) {
                open_rooms();
            } else if (event == APP_EVENT_BACK) {
                show_buildings();
            }
            break;
        case SCREEN_ROOMS:
            if (delta) {
                s.room = step(s.room, s.room_count, delta);
                show_rooms();
            } else if (event == APP_EVENT_SELECT && s.room_count) {
                choose_room(s.rooms[s.room]);
            } else if (event == APP_EVENT_BACK) {
                show_floors();
            }
            break;
    }
}

static void tick(void)
{
    int64_t now = esp_timer_get_time();
    if (in_menu()) {
        if (now - s.last_input_us > MENU_TIMEOUT_US) {
            ESP_LOGI(TAG, "menu idle, leaving it");
            leave_menu();
        }
    } else if (s.screen == SCREEN_PLANNING) {
        int64_t every = s.have_planning ? REFRESH_US : RETRY_US;
        if (now - s.last_fetch_us > every) {
            refresh_planning();
        } else if (now - s.last_draw_us > REDRAW_US) {
            show_planning();  // a course may have started or ended
        }
    }
}

void app_run(void)
{
    s.queue = xQueueCreate(8, sizeof(app_event_t));
    timekeeping_init();
    ui_init();  // claims SPI2 for the display
    wifi_start();
    buttons_start();
    if (rfid_start() != ESP_OK) {
        ESP_LOGE(TAG, "RC522 not found: the maintenance menu can't be opened");
    }

    s.room_id = settings_get_room();
    const room_t *room = room_by_id(s.room_id);
    if (!room) {
        s.room_id = -1;
        s.screen = SCREEN_MAINTENANCE;
        ui_maintenance();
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
