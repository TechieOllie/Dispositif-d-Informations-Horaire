#include "button.h"

#include "sdkconfig.h"

#if CONFIG_DIH_SETUP_BUTTON >= 0

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "button";

#define PIN             CONFIG_DIH_SETUP_BUTTON
#define HOLD_MS         2000
#define RELEASE_WAIT_MS 10000
#define POLL_MS         20

static bool pressed(void)
{
    return gpio_get_level(PIN) == 0;
}

// Still pressed after `ms`?
static bool pressed_for(int ms)
{
    for (int t = 0; t < ms && pressed(); t += POLL_MS) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
    return pressed();
}

bool button_woke(void)
{
    return esp_reset_reason() == ESP_RST_DEEPSLEEP && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
}

bool button_setup_requested(void)
{
    // Back from the sleep setup of button_arm_wake().
    rtc_gpio_hold_dis(PIN);
    rtc_gpio_deinit(PIN);
    const gpio_config_t input = {
        .pin_bit_mask = BIT64(PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&input));
    esp_rom_delay_us(100);  // let the pull-up raise the line

    // Not after a timer wake or setup's own restart: a stuck button would
    // reopen setup again and again, and drain the battery.
    esp_reset_reason_t reason = esp_reset_reason();
    if (reason == ESP_RST_SW || (reason == ESP_RST_DEEPSLEEP && !button_woke())) {
        return false;
    }
    return pressed_for(HOLD_MS);
}

void button_arm_wake(void)
{
    // The wake-up is on a level: armed while pressed, it would fire at once.
    if (pressed_for(RELEASE_WAIT_MS)) {
        ESP_LOGW(TAG, "GPIO %d stays low, button ignored during this sleep", PIN);
        return;
    }
    // The pull-up is kept through Deep-sleep by the hold that ext1 sets up.
    ESP_ERROR_CHECK(rtc_gpio_init(PIN));
    ESP_ERROR_CHECK(rtc_gpio_set_direction(PIN, RTC_GPIO_MODE_INPUT_ONLY));
    ESP_ERROR_CHECK(rtc_gpio_pulldown_dis(PIN));
    ESP_ERROR_CHECK(rtc_gpio_pullup_en(PIN));
    ESP_ERROR_CHECK(esp_sleep_enable_ext1_wakeup_io(BIT64(PIN), ESP_EXT1_WAKEUP_ANY_LOW));
}

#else

bool button_woke(void)
{
    return false;
}

bool button_setup_requested(void)
{
    return false;
}

void button_arm_wake(void)
{
}

#endif
