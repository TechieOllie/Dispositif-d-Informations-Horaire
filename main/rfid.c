#include "rfid.h"

#include <ctype.h>
#include <stdbool.h>
#include <string.h>

#include "app.h"
#include "driver/rc522_spi.h"
#include "esp_check.h"
#include "esp_log.h"
#include "rc522.h"
#include "rc522_picc.h"
#include "sdkconfig.h"

static const char *TAG = "rfid";

#define MAX_ADMIN_CARDS 16
#define UID_HEX_MAX     (RC522_PICC_UID_SIZE_MAX * 2 + 1)

static char s_admin[MAX_ADMIN_CARDS][UID_HEX_MAX];
static size_t s_admin_count;

// Kept alive for the driver, which holds on to them.
static spi_bus_config_t s_bus;
static rc522_spi_config_t s_driver_config;
static rc522_driver_handle_t s_driver;
static rc522_handle_t s_scanner;

// Keeps hex digits only, upper case: "06:35:23:d4" -> "063523D4".
static void normalize_uid(const char *in, size_t in_len, char out[UID_HEX_MAX])
{
    size_t o = 0;
    for (size_t i = 0; i < in_len && o + 1 < UID_HEX_MAX; i++) {
        if (isxdigit((unsigned char)in[i])) {
            out[o++] = (char)toupper((unsigned char)in[i]);
        }
    }
    out[o] = '\0';
}

static void load_admin_cards(void)
{
    const char *p = CONFIG_DIH_ADMIN_UIDS;
    while (*p && s_admin_count < MAX_ADMIN_CARDS) {
        const char *end = strchr(p, ',');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        normalize_uid(p, len, s_admin[s_admin_count]);
        if (s_admin[s_admin_count][0]) {
            s_admin_count++;
        }
        p += len + (end ? 1 : 0);
    }
    if (s_admin_count == 0) {
        ESP_LOGW(TAG, "CONFIG_DIH_ADMIN_UIDS is empty: ANY card opens the maintenance menu");
    } else {
        ESP_LOGI(TAG, "%u admin card(s) configured", (unsigned)s_admin_count);
    }
}

static bool is_admin(const char *uid)
{
    if (s_admin_count == 0) {
        return true;
    }
    for (size_t i = 0; i < s_admin_count; i++) {
        if (strcmp(s_admin[i], uid) == 0) {
            return true;
        }
    }
    return false;
}

static void on_picc_state_changed(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)id;
    const rc522_picc_state_changed_event_t *event = data;
    if (event->picc->state != RC522_PICC_STATE_ACTIVE) {
        return;
    }

    char printable[RC522_PICC_UID_STR_BUFFER_SIZE_MAX];
    if (rc522_picc_uid_to_str(&event->picc->uid, printable, sizeof printable) != ESP_OK) {
        return;
    }
    char uid[UID_HEX_MAX];
    normalize_uid(printable, strlen(printable), uid);

    bool allowed = is_admin(uid);
    ESP_LOGI(TAG, "card %s: %s", printable, allowed ? "admin" : "refused");
    if (allowed) {
        app_post(APP_EVENT_ADMIN_CARD);
    }
}

esp_err_t rfid_start(void)
{
    load_admin_cards();

    s_bus = (spi_bus_config_t){
        .mosi_io_num = CONFIG_DIH_RC522_MOSI,
        .miso_io_num = CONFIG_DIH_RC522_MISO,
        .sclk_io_num = CONFIG_DIH_RC522_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
    };
    s_driver_config = (rc522_spi_config_t){
        .host_id = SPI3_HOST,
        .bus_config = &s_bus,
        .dev_config = {.spics_io_num = CONFIG_DIH_RC522_SDA},
        .dma_chan = SPI_DMA_CH_AUTO,
        .rst_io_num = CONFIG_DIH_RC522_RST,
    };
    ESP_RETURN_ON_ERROR(rc522_spi_create(&s_driver_config, &s_driver), TAG, "spi driver");
    ESP_RETURN_ON_ERROR(rc522_driver_install(s_driver), TAG, "driver install");

    const rc522_config_t config = {.driver = s_driver};
    ESP_RETURN_ON_ERROR(rc522_create(&config, &s_scanner), TAG, "scanner");
    ESP_RETURN_ON_ERROR(rc522_register_events(s_scanner, RC522_EVENT_PICC_STATE_CHANGED, on_picc_state_changed, NULL),
                        TAG, "events");
    return rc522_start(s_scanner);
}
