#include "app.h"
#include "esp_err.h"
#include "esp_event.h"
#include "settings.h"

void app_main(void)
{
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    app_run();
}
