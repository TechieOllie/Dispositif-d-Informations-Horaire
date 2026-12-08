#include "wifi.h"

#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "sdkconfig.h"

static const char *TAG = "wifi";

#define CONNECTED_BIT  BIT0
#define RETRY_DELAY_US (5 * 1000 * 1000)

static EventGroupHandle_t s_events;
static esp_timer_handle_t s_retry_timer;
static bool s_scanned;  // networks already listed since the last connection

static void schedule_retry(void)
{
    esp_timer_stop(s_retry_timer);
    esp_timer_start_once(s_retry_timer, RETRY_DELAY_US);
}

// SSID not found: log what the ESP32 does see (2.4 GHz only), once.
static void log_visible_networks(void)
{
    static wifi_ap_record_t aps[20];  // static: the event task's stack is small
    uint16_t count = sizeof aps / sizeof aps[0];
    if (esp_wifi_scan_get_ap_records(&count, aps) != ESP_OK) {
        return;
    }
    ESP_LOGW(TAG, "\"%s\" not found; %u visible network(s):", CONFIG_DIH_WIFI_SSID, count);
    for (int i = 0; i < count; i++) {
        ESP_LOGW(TAG, "  \"%s\" ch %d, %d dBm, %s", (const char *)aps[i].ssid, aps[i].primary,
                 aps[i].rssi, aps[i].authmode == WIFI_AUTH_OPEN ? "open" : "secured");
    }
}

static void retry(void *arg)
{
    (void)arg;
    esp_wifi_connect();
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "connecting to \"%s\" (%s)", CONFIG_DIH_WIFI_SSID,
                 CONFIG_DIH_WIFI_PASSWORD[0] != '\0' ? "secured" : "open");
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        xEventGroupClearBits(s_events, CONNECTED_BIT);
        ESP_LOGW(TAG, "disconnected (reason %d), retrying in %d s", event->reason, RETRY_DELAY_US / 1000000);
        if (event->reason == WIFI_REASON_NO_AP_FOUND && !s_scanned &&
            esp_wifi_scan_start(NULL, false) == ESP_OK) {
            s_scanned = true;  // retry once the scan is done
        } else {
            schedule_retry();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        log_visible_networks();
        schedule_retry();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        ESP_LOGI(TAG, "connected, IP " IPSTR, IP2STR(&event->ip_info.ip));
        s_scanned = false;
        xEventGroupSetBits(s_events, CONNECTED_BIT);
    }
}

void wifi_start(void)
{
    s_events = xEventGroupCreate();
    if (strlen(CONFIG_DIH_WIFI_SSID) == 0) {
        ESP_LOGE(TAG, "no SSID configured: see sdkconfig.defaults.local.example");
        return;
    }

    ESP_ERROR_CHECK(esp_netif_init());
    esp_netif_create_default_wifi_sta();
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    const esp_timer_create_args_t timer = {.callback = retry, .name = "wifi_retry"};
    ESP_ERROR_CHECK(esp_timer_create(&timer, &s_retry_timer));

    wifi_config_t config = {0};
    strlcpy((char *)config.sta.ssid, CONFIG_DIH_WIFI_SSID, sizeof config.sta.ssid);
    if (CONFIG_DIH_WIFI_PASSWORD[0] != '\0') {
        strlcpy((char *)config.sta.password, CONFIG_DIH_WIFI_PASSWORD, sizeof config.sta.password);
        config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        config.sta.threshold.authmode = WIFI_AUTH_OPEN;
    }
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));  // menuconfig is the source of truth
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
    ESP_ERROR_CHECK(esp_wifi_start());
}

bool wifi_connected(void)
{
    return xEventGroupGetBits(s_events) & CONNECTED_BIT;
}

bool wifi_wait_connected(TickType_t timeout)
{
    return xEventGroupWaitBits(s_events, CONNECTED_BIT, pdFALSE, pdTRUE, timeout) & CONNECTED_BIT;
}
