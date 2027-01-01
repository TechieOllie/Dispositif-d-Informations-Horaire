#include "wifi.h"

#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "sdkconfig.h"

static const char *TAG = "wifi";

// Every module sits on the school's open "IoT" network, unless menuconfig names
// another one (bench tests).
#define WIFI_DEFAULT_SSID "IoT"
#define WIFI_SSID         (CONFIG_DIH_WIFI_SSID[0] ? CONFIG_DIH_WIFI_SSID : WIFI_DEFAULT_SSID)
#define WIFI_PASSWORD     (CONFIG_DIH_WIFI_SSID[0] ? CONFIG_DIH_WIFI_PASSWORD : "")

// Checked here because an over-long value would otherwise be cut silently.
_Static_assert(sizeof CONFIG_DIH_WIFI_SSID - 1 <= 32, "Wi-Fi SSID: 32 bytes at most");
_Static_assert(sizeof CONFIG_DIH_WIFI_PASSWORD - 1 <= 63, "Wi-Fi password: 63 characters at most");

#define CONNECTED_BIT  BIT0
#define RETRY_DELAY_US (5 * 1000 * 1000)

static EventGroupHandle_t s_events;
static esp_timer_handle_t s_retry_timer;
static bool s_scanned;         // networks already listed since the last connection
static bool s_used_cached_ap;  // current attempt used RTC-cached BSSID/channel
static bool s_stopping;

// Cached AP info survives Deep-sleep to skip full-channel scans (~1-2 s saved).
RTC_DATA_ATTR static uint8_t s_cached_bssid[6];
RTC_DATA_ATTR static uint8_t s_cached_channel;
RTC_DATA_ATTR static bool s_has_cached_ap;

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
    ESP_LOGW(TAG, "\"%s\" not found; %u visible network(s):", WIFI_SSID, count);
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

static void build_sta_config(wifi_config_t *config, bool use_cache)
{
    memset(config, 0, sizeof *config);
    // Not strlcpy: a 32-byte SSID fills the field, without a terminator.
    memcpy(config->sta.ssid, WIFI_SSID, strlen(WIFI_SSID));
    strlcpy((char *)config->sta.password, WIFI_PASSWORD, sizeof config->sta.password);
    config->sta.threshold.authmode = WIFI_PASSWORD[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    if (use_cache && s_has_cached_ap) {
        config->sta.bssid_set = true;
        memcpy(config->sta.bssid, s_cached_bssid, sizeof config->sta.bssid);
        config->sta.channel = s_cached_channel;
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "connecting to \"%s\"%s", WIFI_SSID, s_used_cached_ap ? " (cached AP)" : "");
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        xEventGroupClearBits(s_events, CONNECTED_BIT);
        if (s_stopping) {
            return;
        }
        ESP_LOGW(TAG, "disconnected (reason %d), retrying in %d s", event->reason, RETRY_DELAY_US / 1000000);
        if (s_used_cached_ap) {
            // Cached BSSID/channel failed (AP moved/changed); fall back to full scan immediately.
            s_used_cached_ap = false;
            s_has_cached_ap = false;
            wifi_config_t config;
            build_sta_config(&config, false);
            esp_wifi_set_config(WIFI_IF_STA, &config);
            esp_wifi_connect();
        } else if (event->reason == WIFI_REASON_NO_AP_FOUND && !s_scanned &&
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
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            memcpy(s_cached_bssid, ap.bssid, sizeof s_cached_bssid);
            s_cached_channel = ap.primary;
            s_has_cached_ap = true;
        }
        s_scanned = false;
        s_used_cached_ap = false;  // this attempt worked; later drops keep the cache
        xEventGroupSetBits(s_events, CONNECTED_BIT);
    }
}

#if CONFIG_DIH_WIFI_STATIC_IP
static void apply_static_ip(esp_netif_t *netif)
{
    esp_netif_dhcpc_stop(netif);
    esp_netif_ip_info_t ip = {0};
    esp_netif_str_to_ip4(CONFIG_DIH_WIFI_IP, &ip.ip);
    esp_netif_str_to_ip4(CONFIG_DIH_WIFI_NETMASK, &ip.netmask);
    esp_netif_str_to_ip4(CONFIG_DIH_WIFI_GATEWAY, &ip.gw);
    ESP_ERROR_CHECK(esp_netif_set_ip_info(netif, &ip));

    esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4};
    esp_netif_str_to_ip4(CONFIG_DIH_WIFI_DNS, &dns.ip.u_addr.ip4);
    ESP_ERROR_CHECK(esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns));
}
#endif

void wifi_start(void)
{
    s_events = xEventGroupCreate();
    s_stopping = false;
    ESP_ERROR_CHECK(esp_netif_init());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
#if CONFIG_DIH_WIFI_STATIC_IP
    apply_static_ip(netif);
#else
    (void)netif;
#endif
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    const esp_timer_create_args_t timer = {.callback = retry, .name = "wifi_retry"};
    ESP_ERROR_CHECK(esp_timer_create(&timer, &s_retry_timer));

    s_used_cached_ap = s_has_cached_ap;
    wifi_config_t config;
    build_sta_config(&config, s_used_cached_ap);
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));  // menuconfig is the source of truth
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
    ESP_ERROR_CHECK(esp_wifi_start());
    // Short burst then esp_wifi_stop(): finishing fast beats modem sleep, which
    // would delay every HTTP round trip and keep the radio on longer.
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
}

void wifi_stop(void)
{
    s_stopping = true;
    if (s_retry_timer) {
        esp_timer_stop(s_retry_timer);
        esp_timer_delete(s_retry_timer);
        s_retry_timer = NULL;
    }
    esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event);
    esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event);
    esp_wifi_disconnect();
    esp_wifi_stop();
    esp_wifi_deinit();
    if (s_events) {
        xEventGroupClearBits(s_events, CONNECTED_BIT);
    }
}

bool wifi_connected(void)
{
    return xEventGroupGetBits(s_events) & CONNECTED_BIT;
}

bool wifi_wait_connected(TickType_t timeout)
{
    return xEventGroupWaitBits(s_events, CONNECTED_BIT, pdFALSE, pdTRUE, timeout) & CONNECTED_BIT;
}
