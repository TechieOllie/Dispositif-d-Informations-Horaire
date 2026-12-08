#include "app.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_pm.h"
#include "settings.h"

void app_main(void)
{
    const esp_pm_config_t pm = {
        .max_freq_mhz = 80,
        .min_freq_mhz = 40,
        .light_sleep_enable = false,
    };
    ESP_ERROR_CHECK(esp_pm_configure(&pm));
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    app_run();
}
