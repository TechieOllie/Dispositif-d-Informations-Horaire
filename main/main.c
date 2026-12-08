#include "app.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_pm.h"
#include "sdkconfig.h"
#include "settings.h"

void app_main(void)
{
#if CONFIG_PM_ENABLE
    // Dynamic frequency scaling; light sleep is entered explicitly while the
    // e-paper is busy, and the device deep-sleeps between refreshes.
    const esp_pm_config_t pm = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = 40,
        .light_sleep_enable = false,
    };
    ESP_ERROR_CHECK(esp_pm_configure(&pm));
#endif
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    app_run();
}
