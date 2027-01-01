#include "epaper.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "epaper";

#define EPAPER_HOST     SPI2_HOST  // FSPI on the ESP32-S3
#define EPAPER_CLOCK_HZ (4 * 1000 * 1000)
#define EPAPER_CHUNK    4000  // bytes per SPI transaction (DMA limit is 4092)
#define BUSY_TIMEOUT_US (10 * 1000 * 1000)
#define MIN_REFRESH_US  (500 * 1000)  // a real refresh takes seconds: faster means no panel answered
#define POWER_RISE_MS   20            // for the panel's VCC, when it is switched

static spi_device_handle_t s_spi;
// In internal RAM (.bss) so the SPI DMA can read it directly.
static uint8_t s_framebuffer[EPAPER_BUFFER_SIZE] __attribute__((aligned(4)));

// Full-refresh waveforms (LUTs) of the panel: VCOM, WW, BW, WB, BB.
// clang-format off
static const uint8_t lut_vcom[44] = {
    0x40, 0x17, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x17, 0x17, 0x00, 0x00, 0x02,
    0x00, 0x0A, 0x01, 0x00, 0x00, 0x01,
    0x00, 0x0E, 0x0E, 0x00, 0x00, 0x02,
};
static const uint8_t lut_white[42] = {  // WW and BW
    0x40, 0x17, 0x00, 0x00, 0x00, 0x02,
    0x90, 0x17, 0x17, 0x00, 0x00, 0x02,
    0x40, 0x0A, 0x01, 0x00, 0x00, 0x01,
    0xA0, 0x0E, 0x0E, 0x00, 0x00, 0x02,
};
static const uint8_t lut_black[42] = {  // WB and BB
    0x80, 0x17, 0x00, 0x00, 0x00, 0x02,
    0x90, 0x17, 0x17, 0x00, 0x00, 0x02,
    0x80, 0x0A, 0x01, 0x00, 0x00, 0x01,
    0x50, 0x0E, 0x0E, 0x00, 0x00, 0x02,
};
// clang-format on

static void send(const uint8_t *data, size_t len, bool is_command)
{
    gpio_set_level(CONFIG_EPAPER_DC, is_command ? 0 : 1);
    while (len > 0) {
        size_t n = len > EPAPER_CHUNK ? EPAPER_CHUNK : len;
        spi_transaction_t t = {.length = n * 8, .tx_buffer = data};
        ESP_ERROR_CHECK(spi_device_polling_transmit(s_spi, &t));
        data += n;
        len -= n;
    }
}

static void command(uint8_t cmd)
{
    send(&cmd, 1, true);
}

// Most of this controller's settings must be sent one byte per transaction.
static void command_bytes(uint8_t cmd, const uint8_t *data, size_t len)
{
    command(cmd);
    for (size_t i = 0; i < len; i++) {
        send(&data[i], 1, false);
    }
}

#define COMMAND(cmd, ...)                          \
    do {                                           \
        const uint8_t data_[] = {__VA_ARGS__};     \
        command_bytes((cmd), data_, sizeof data_); \
    } while (0)

static esp_err_t wait_busy(const char *what)
{
    // BUSY is low while the controller works. Plain polling: Light-sleep here
    // corrupted the SPI transfers that follow (faint, shifted images), and the
    // panel refreshes too rarely now for it to save anything worthwhile.
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(CONFIG_EPAPER_BUSY) == 0) {
        if (esp_timer_get_time() - start > BUSY_TIMEOUT_US) {
            ESP_LOGW(TAG, "%s: still busy after %d s", what, BUSY_TIMEOUT_US / 1000000);
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return ESP_OK;
}

static void hardware_reset(void)
{
    gpio_set_level(CONFIG_EPAPER_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(CONFIG_EPAPER_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
}

static esp_err_t wake_up(void)
{
    hardware_reset();
    COMMAND(0x01, 0x03, 0x00, 0x2B, 0x2B);  // power setting
    COMMAND(0x06, 0x17, 0x17, 0x17);        // booster soft start
    COMMAND(0x00, 0x3F);                    // panel setting: B/W, LUT from registers
    COMMAND(0x30, 0x3A);                    // PLL: 100 Hz
    COMMAND(0x61, EPAPER_WIDTH >> 8, EPAPER_WIDTH & 0xFF, EPAPER_HEIGHT >> 8, EPAPER_HEIGHT & 0xFF);  // resolution
    COMMAND(0x82, 0x12);                                                                              // VCOM DC: -1.0 V
    COMMAND(0x50, 0xD7);  // VCOM/data interval, floating border
    command(0x04);        // power on
    ESP_RETURN_ON_ERROR(wait_busy("power on"), TAG, "panel did not start");

    command(0x20);
    send(lut_vcom, sizeof lut_vcom, false);
    command(0x21);
    send(lut_white, sizeof lut_white, false);
    command(0x22);
    send(lut_white, sizeof lut_white, false);
    command(0x23);
    send(lut_black, sizeof lut_black, false);
    command(0x24);
    send(lut_black, sizeof lut_black, false);
    return ESP_OK;
}

static esp_err_t refresh(void)
{
    command(0x13);  // new image
    send(s_framebuffer, sizeof s_framebuffer, false);
    int64_t start = esp_timer_get_time();
    command(0x12);                  // refresh
    vTaskDelay(pdMS_TO_TICKS(10));  // BUSY takes a moment to go low
    ESP_RETURN_ON_ERROR(wait_busy("refresh"), TAG, "refresh");
    if (esp_timer_get_time() - start < MIN_REFRESH_US) {
        ESP_LOGE(TAG, "refresh ended at once: is the panel connected?");
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

static esp_err_t deep_sleep(void)
{
    COMMAND(0x50, 0x17);  // floating border
    command(0x02);        // power off
    esp_err_t err = wait_busy("power off");
    COMMAND(0x07, 0xA5);  // deep sleep; only a hardware reset wakes it
    return err;
}

static const gpio_num_t s_hold_pins[] = {
    CONFIG_EPAPER_MOSI,     CONFIG_EPAPER_CLK, CONFIG_EPAPER_CS, CONFIG_EPAPER_DC, CONFIG_EPAPER_RST,
#if CONFIG_EPAPER_PWR_GPIO >= 0
    CONFIG_EPAPER_PWR_GPIO,
#endif
};

// Set while the pins are held from the last Deep-sleep. Cleared by any other reset.
RTC_DATA_ATTR static bool s_pins_held;

static void release_pins(void)
{
    for (size_t i = 0; i < sizeof s_hold_pins / sizeof s_hold_pins[0]; i++) {
        gpio_hold_dis(s_hold_pins[i]);
    }
    s_pins_held = false;
}

#if CONFIG_EPAPER_PWR_GPIO >= 0
static void set_power(bool on)
{
#if CONFIG_EPAPER_PWR_ACTIVE_LOW
    gpio_set_level(CONFIG_EPAPER_PWR_GPIO, on ? 0 : 1);
#else
    gpio_set_level(CONFIG_EPAPER_PWR_GPIO, on ? 1 : 0);
#endif
}
#endif

void epaper_wake(void)
{
    gpio_deep_sleep_hold_dis();
}

esp_err_t epaper_init(void)
{
    if (s_spi) {
        return ESP_OK;  // already up: a second update in the same run
    }
    // Levels first, then outputs, then release the holds: a LOW glitch on RST
    // would wake the controller from its deep sleep.
    gpio_set_level(CONFIG_EPAPER_CS, 1);
    gpio_set_level(CONFIG_EPAPER_DC, 1);
    gpio_set_level(CONFIG_EPAPER_RST, 1);
    const gpio_config_t outputs = {
        .pin_bit_mask = BIT64(CONFIG_EPAPER_CS) | BIT64(CONFIG_EPAPER_DC) | BIT64(CONFIG_EPAPER_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
#if CONFIG_EPAPER_PWR_GPIO >= 0
    // Power first, so the signals don't feed an unpowered panel.
    set_power(true);
    const gpio_config_t power = {
        .pin_bit_mask = BIT64(CONFIG_EPAPER_PWR_GPIO),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&power), TAG, "gpio");
    gpio_hold_dis(CONFIG_EPAPER_PWR_GPIO);
    vTaskDelay(pdMS_TO_TICKS(POWER_RISE_MS));
#endif
    ESP_RETURN_ON_ERROR(gpio_config(&outputs), TAG, "gpio");
    release_pins();
    const gpio_config_t busy = {
        .pin_bit_mask = BIT64(CONFIG_EPAPER_BUSY),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&busy), TAG, "gpio");

    const spi_bus_config_t bus = {
        .mosi_io_num = CONFIG_EPAPER_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = CONFIG_EPAPER_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = EPAPER_CHUNK,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(EPAPER_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");

    const spi_device_interface_config_t dev = {
        .mode = 0,
        .clock_speed_hz = EPAPER_CLOCK_HZ,
        .spics_io_num = CONFIG_EPAPER_CS,
        .flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE,
        .queue_size = 1,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(EPAPER_HOST, &dev, &s_spi), TAG, "spi device");

    // No framebuffer clear here: the UI draws first and only then initializes the
    // display (lazily, when the picture changed), so clearing would blank it.
    return ESP_OK;
}

uint8_t *epaper_framebuffer(void)
{
    return s_framebuffer;
}

esp_err_t epaper_update(void)
{
    int64_t start = esp_timer_get_time();
    // Hold the bus (and with it the APB clock lock under power management) for
    // the whole update, so the SPI clock can't change between transfers.
    ESP_RETURN_ON_ERROR(spi_device_acquire_bus(s_spi, portMAX_DELAY), TAG, "spi acquire");
    esp_err_t err = wake_up();
    if (err == ESP_OK) {
        err = refresh();
    }
    esp_err_t sleep_err = deep_sleep();  // even after an error, so the panel isn't left on
    spi_device_release_bus(s_spi);
    if (err == ESP_OK) {
        err = sleep_err;
    }
    ESP_RETURN_ON_ERROR(err, TAG, "update");
    ESP_LOGI(TAG, "refreshed in %lld ms", (esp_timer_get_time() - start) / 1000);
    return ESP_OK;
}

void epaper_power_off(void)
{
    if (s_pins_held) {
        // No refresh on this wake: the pins never left their sleep state.
        gpio_deep_sleep_hold_en();
        return;
    }
    if (s_spi) {
        spi_bus_remove_device(s_spi);
        spi_bus_free(EPAPER_HOST);
        s_spi = NULL;
    }

    // Disable BUSY pull-up so it cannot back-power an unpowered panel.
    gpio_pullup_dis(CONFIG_EPAPER_BUSY);
    gpio_set_direction(CONFIG_EPAPER_BUSY, GPIO_MODE_INPUT);

    // Levels first, then outputs: see epaper_init().
    gpio_set_level(CONFIG_EPAPER_MOSI, 0);
    gpio_set_level(CONFIG_EPAPER_CLK, 0);
    gpio_set_level(CONFIG_EPAPER_DC, 0);
#if CONFIG_EPAPER_PWR_GPIO >= 0
    // VCC is cut below: every line LOW so nothing back-powers the panel.
    gpio_set_level(CONFIG_EPAPER_CS, 0);
    gpio_set_level(CONFIG_EPAPER_RST, 0);
#else
    // Panel stays powered: keep CS deselected and RST released, so the controller
    // stays in its own deep sleep and no current flows through board pull-ups.
    gpio_set_level(CONFIG_EPAPER_CS, 1);
    gpio_set_level(CONFIG_EPAPER_RST, 1);
#endif
    const gpio_config_t out = {
        .pin_bit_mask = BIT64(CONFIG_EPAPER_MOSI) | BIT64(CONFIG_EPAPER_CLK) | BIT64(CONFIG_EPAPER_CS) |
                        BIT64(CONFIG_EPAPER_DC) | BIT64(CONFIG_EPAPER_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&out);

#if CONFIG_EPAPER_PWR_GPIO >= 0
    set_power(false);
    const gpio_config_t power = {
        .pin_bit_mask = BIT64(CONFIG_EPAPER_PWR_GPIO),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&power);
#endif

    for (size_t i = 0; i < sizeof s_hold_pins / sizeof s_hold_pins[0]; i++) {
        gpio_hold_en(s_hold_pins[i]);
    }
    gpio_deep_sleep_hold_en();
    s_pins_held = true;
}
