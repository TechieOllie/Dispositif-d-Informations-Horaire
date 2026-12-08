#pragma once

// Driver for the GoodDisplay GDEW042T2 (4.2", 400x300, black/white,
// UC8176 controller) over SPI. Init sequence and waveforms ported from
// CalEPD's Gdew042t2 (https://github.com/martinberlin/CalEPD, Apache-2.0).

#include <stdint.h>

#include "esp_err.h"

#define EPAPER_WIDTH       400
#define EPAPER_HEIGHT      300
#define EPAPER_BUFFER_SIZE (EPAPER_WIDTH * EPAPER_HEIGHT / 8)

// Release Deep-sleep pin holds and power on display VCC early (call on wake).
void epaper_power_on(void);

// Sets up SPI2 and the control pins. Call before anything else on SPI2.
esp_err_t epaper_init(void);

// 1 bit per pixel, rows of 50 bytes, MSB = leftmost pixel, 1 = white.
uint8_t *epaper_framebuffer(void);

// Full refresh from the framebuffer (~4 s, using Light-sleep on BUSY), then deep sleep.
esp_err_t epaper_update(void);

// Deinit SPI, drive all lines LOW, cut VCC, and hold pins for Deep-sleep.
void epaper_power_off(void);
