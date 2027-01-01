#pragma once

#include <stdbool.h>

#include "freertos/FreeRTOS.h"

// Station mode on the open "IoT" network, or the test network set in menuconfig;
// reconnects by itself.
void wifi_start(void);
void wifi_stop(void);
bool wifi_connected(void);
bool wifi_wait_connected(TickType_t timeout);
