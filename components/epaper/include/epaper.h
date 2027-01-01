#pragma once

// Driver for the GoodDisplay GDEW042T2 (4.2", 400x300, black/white,
// UC8176 controller) over SPI. Init sequence and waveforms ported from
// CalEPD's Gdew042t2 (https://github.com/martinberlin/CalEPD, Apache-2.0).

#include <stdint.h>

#include "esp_err.h"

#define EPAPER_WIDTH       400
#define EPAPER_HEIGHT      300
#define EPAPER_BUFFER_SIZE (EPAPER_WIDTH * EPAPER_HEIGHT / 8)

// Call early on every wake. The display pins stay held, and the panel off,
// until epaper_init().
void epaper_wake(void);

// Powers the panel, sets up SPI2 and the control pins. Only needed before an update;
// does nothing when already done.
esp_err_t epaper_init(void);

// 1 bit per pixel, rows of 50 bytes, MSB = leftmost pixel, 1 = white.
uint8_t *epaper_framebuffer(void);

// Full refresh from the framebuffer (~2 s, blocking), then deep sleep. An
// error means the image may not be on the panel.
esp_err_t epaper_update(void);

// Deinit SPI, set every line to its idle level, cut VCC if it is switched, and
// hold the pins for Deep-sleep.
void epaper_power_off(void);
