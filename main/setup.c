#include "setup.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bootloader_random.h"
#include "button.h"
#include "captive_dns.h"
#include "epaper.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "rooms.h"
#include "sdkconfig.h"
#include "settings.h"
#include "ui.h"

static const char *TAG = "setup";

// Not a private address (192.168.x.x...): Android never offers the page of a
// portal whose DNS answers with one. Nothing is hidden by using a public
// address here, the setup network has no Internet access.
#define SETUP_IP        "4.3.2.1"
#define SETUP_URL       "http://" SETUP_IP
#define PASSWORD_LEN    10
#define SAVED_BIT       BIT0
#define REPLY_DELAY_MS  1500  // lets the confirmation page reach the browser
#define MAX_BUILDINGS   16
#define MAX_FLOORS      10
#define MAX_FLOOR_ROOMS 48

static EventGroupHandle_t s_events;

// ---- Web page ------------------------------------------------------------------

#define PAGE_HEAD                                                                          \
    "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"                      \
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"              \
    "<title>Configuration de l'afficheur</title><style>"                                   \
    "body{font:18px system-ui,sans-serif;max-width:28rem;margin:2rem auto;padding:0 1rem}" \
    "label,select,button{display:block;width:100%;box-sizing:border-box;font-size:1rem}"   \
    "select,button{margin-top:.5rem;padding:.8rem}button{margin-top:1.5rem}"               \
    "</style></head><body>"
#define PAGE_TAIL "</body></html>"

static esp_err_t send_rooms(httpd_req_t *request)
{
    static const room_t *rooms[MAX_FLOOR_ROOMS];  // static: the server task's stack is small
    char buildings[MAX_BUILDINGS];
    size_t building_count = room_buildings(buildings, MAX_BUILDINGS);
    for (size_t b = 0; b < building_count; b++) {
        int floors[MAX_FLOORS];
        size_t floor_count = room_floors(buildings[b], floors, MAX_FLOORS);
        for (size_t f = 0; f < floor_count; f++) {
            char line[128];
            snprintf(line, sizeof line, "<optgroup label=\"Bâtiment %c, étage %d\">", buildings[b], floors[f]);
            esp_err_t err = httpd_resp_sendstr_chunk(request, line);
            size_t room_count = rooms_on(buildings[b], floors[f], rooms, MAX_FLOOR_ROOMS);
            for (size_t r = 0; r < room_count && err == ESP_OK; r++) {
                // Names come from rooms.c and hold no HTML special characters.
                snprintf(line, sizeof line, "<option value=\"%d\">%s</option>", rooms[r]->id, rooms[r]->name);
                err = httpd_resp_sendstr_chunk(request, line);
            }
            if (err == ESP_OK) {
                err = httpd_resp_sendstr_chunk(request, "</optgroup>");
            }
            if (err != ESP_OK) {
                return err;
            }
        }
    }
    return ESP_OK;
}

static esp_err_t page_get_handler(httpd_req_t *request)
{
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr_chunk(request, PAGE_HEAD
                                             "<h1>Choisir la salle</h1><form method=\"post\" action=\"/room\">"
                                             "<label for=\"room\">Salle devant laquelle se trouve l'afficheur</label>"
                                             "<select id=\"room\" name=\"room\" required>"
                                             "<option value=\"\">Choisir...</option>");
    if (err == ESP_OK) {
        err = send_rooms(request);
    }
    if (err == ESP_OK) {
        err = httpd_resp_sendstr_chunk(request, "</select><button>Enregistrer</button></form>" PAGE_TAIL);
    }
    if (err == ESP_OK) {
        err = httpd_resp_sendstr_chunk(request, NULL);  // end of the response
    }
    return err;
}

// The room named by a "room=<id>" form body, or NULL.
static const room_t *parse_room(const char *body)
{
    char value[12];
    if (httpd_query_key_value(body, "room", value, sizeof value) != ESP_OK) {
        return NULL;
    }
    char *end;
    long id = strtol(value, &end, 10);
    return end != value && *end == '\0' && id == (int)id ? room_by_id((int)id) : NULL;
}

static esp_err_t room_post_handler(httpd_req_t *request)
{
    char body[64];
    if (request->content_len >= sizeof body) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Requete trop longue");
    }
    size_t len = 0;
    while (len < request->content_len) {
        int n = httpd_req_recv(request, body + len, request->content_len - len);
        if (n <= 0) {
            return ESP_FAIL;  // closes the connection
        }
        len += (size_t)n;
    }
    body[len] = '\0';

    const room_t *room = parse_room(body);
    if (!room) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Salle inconnue");
    }
    if (settings_set_room(room->id) != ESP_OK) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Enregistrement impossible");
    }
    ESP_LOGI(TAG, "room %d (%s) saved", room->id, room->name);

    char page[1024];
    snprintf(page, sizeof page, "%s<h1>Salle enregistrée</h1><p>%s</p><p>L'afficheur redémarre.</p>%s", PAGE_HEAD,
             room->name, PAGE_TAIL);
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    esp_err_t err = httpd_resp_sendstr(request, page);
    xEventGroupSetBits(s_events, SAVED_BIT);  // the room is saved even if the reply got lost
    return err;
}

// Any other address, such as the ones phones try to check for Internet access:
// a redirect makes them open the setup page by themselves.
static esp_err_t redirect_handler(httpd_req_t *request, httpd_err_code_t error)
{
    (void)error;
    httpd_resp_set_status(request, "302 Found");
    httpd_resp_set_hdr(request, "Location", SETUP_URL "/");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    // iOS only detects a portal when the reply has a body.
    return httpd_resp_sendstr(request, "Configuration : " SETUP_URL);
}

static httpd_handle_t start_server(void)
{
    static const httpd_uri_t page = {.uri = "/", .method = HTTP_GET, .handler = page_get_handler};
    static const httpd_uri_t room = {.uri = "/room", .method = HTTP_POST, .handler = room_post_handler};

    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 6144;         // page buffers
    config.lru_purge_enable = true;  // phones leave idle connections open
    config.max_open_sockets = 5;     // of LWIP_MAX_SOCKETS (10): 3 more for the server, 1 for DNS
    ESP_ERROR_CHECK(httpd_start(&server, &config));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &page));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &room));
    ESP_ERROR_CHECK(httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, redirect_handler));
    return server;
}

// ---- Access point --------------------------------------------------------------

// New at each start, and only on the screen and in the serial log: joining takes
// being there.
// Call while Wi-Fi is off (the entropy source uses the same hardware).
static void make_password(char out[PASSWORD_LEN + 1])
{
    static const char ALPHABET[] = "abcdefghjkmnpqrstuvwxyz23456789+";  // 32, without 0/o, 1/l/i
    _Static_assert(sizeof ALPHABET - 1 == 32, "a power of two, so every character is as likely");
    uint8_t random[PASSWORD_LEN];
    bootloader_random_enable();
    esp_fill_random(random, sizeof random);
    bootloader_random_disable();
    for (size_t i = 0; i < PASSWORD_LEN; i++) {
        out[i] = ALPHABET[random[i] % 32];
    }
    out[PASSWORD_LEN] = '\0';
}

static void start_access_point(const char *ssid, const char *password)
{
    ESP_ERROR_CHECK(esp_netif_init());
    esp_netif_t *netif = esp_netif_create_default_wifi_ap();
    esp_netif_ip_info_t ip = {0};
    ESP_ERROR_CHECK(esp_netif_str_to_ip4(SETUP_IP, &ip.ip));
    ESP_ERROR_CHECK(esp_netif_str_to_ip4("255.255.255.0", &ip.netmask));
    ip.gw = ip.ip;
    ESP_ERROR_CHECK(esp_netif_dhcps_stop(netif));  // needed to change the address
    ESP_ERROR_CHECK(esp_netif_set_ip_info(netif, &ip));
    ESP_ERROR_CHECK(esp_netif_dhcps_start(netif));

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));

    wifi_config_t config = {
        .ap = {.channel = 1, .max_connection = 2, .authmode = WIFI_AUTH_WPA2_PSK},
    };
    strlcpy((char *)config.ap.ssid, ssid, sizeof config.ap.ssid);
    strlcpy((char *)config.ap.password, password, sizeof config.ap.password);
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &config));
    ESP_ERROR_CHECK(esp_wifi_start());
    captive_dns_start(ip.ip.addr);
}

void setup_run(void)
{
    s_events = xEventGroupCreate();

    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP));
    char ssid[16];
    snprintf(ssid, sizeof ssid, "DIH-%02X%02X", mac[4], mac[5]);
    char password[PASSWORD_LEN + 1];
    make_password(password);

    // Draw first: the refresh takes seconds and needs no radio.
    ui_setup(ssid, password, SETUP_URL);
    start_access_point(ssid, password);
    httpd_handle_t server = start_server();
    ESP_LOGI(TAG, "join \"%s\", password \"%s\", and open " SETUP_URL, ssid, password);

    // A fixed limit: a phone left connected must not keep the radio on.
    bool saved = xEventGroupWaitBits(s_events, SAVED_BIT, pdFALSE, pdTRUE,
                                     pdMS_TO_TICKS(CONFIG_DIH_SETUP_TIMEOUT_MIN * 60 * 1000)) &
                 SAVED_BIT;
    if (saved) {
        vTaskDelay(pdMS_TO_TICKS(REPLY_DELAY_MS));
    }
    httpd_stop(server);
    esp_wifi_stop();
    esp_wifi_deinit();
    if (room_by_id(settings_get_room())) {
        esp_restart();  // show the planning: of the new room, or of the old one if none was picked
    }

    ESP_LOGW(TAG, "no room picked, sleeping until the button or a reset");
    ui_message("Configuration en pause", "Appuyez sur le bouton ou redemarrez le module");
    epaper_power_off();
    button_arm_wake();
    esp_deep_sleep_start();  // no timer: an unset module must not drain the battery
}
