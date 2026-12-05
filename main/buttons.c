#include "buttons.h"

#include "app.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define POLL_MS        10
#define DEBOUNCE_POLLS 3  // a level must hold 30 ms to count

static const struct {
    int gpio;
    app_event_t event;
} BUTTONS[] = {
    {CONFIG_DIH_BUTTON_UP, APP_EVENT_UP},
    {CONFIG_DIH_BUTTON_DOWN, APP_EVENT_DOWN},
    {CONFIG_DIH_BUTTON_SELECT, APP_EVENT_SELECT},
    {CONFIG_DIH_BUTTON_BACK, APP_EVENT_BACK},
};
#define COUNT (sizeof BUTTONS / sizeof BUTTONS[0])

static void buttons_task(void *arg)
{
    (void)arg;
    int stable[COUNT];
    int changed_for[COUNT] = {0};
    for (size_t i = 0; i < COUNT; i++) {
        stable[i] = 1;
    }

    for (;;) {
        for (size_t i = 0; i < COUNT; i++) {
            int level = gpio_get_level(BUTTONS[i].gpio);
            if (level == stable[i]) {
                changed_for[i] = 0;
            } else if (++changed_for[i] >= DEBOUNCE_POLLS) {
                stable[i] = level;
                changed_for[i] = 0;
                if (level == 0) {
                    app_post(BUTTONS[i].event);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void buttons_start(void)
{
    gpio_config_t config = {
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    for (size_t i = 0; i < COUNT; i++) {
        config.pin_bit_mask |= BIT64(BUTTONS[i].gpio);
    }
    ESP_ERROR_CHECK(gpio_config(&config));
    xTaskCreate(buttons_task, "buttons", 2048, NULL, 5, NULL);
}
