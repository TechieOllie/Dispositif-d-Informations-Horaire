#pragma once

#include "esp_err.h"

// Starts the RC522 on SPI3 (VSPI). Posts APP_EVENT_ADMIN_CARD when a card
// listed in CONFIG_DIH_ADMIN_UIDS (or any card, if that list is empty) is
// presented. Every scanned UID is logged, to fill in that list.
esp_err_t rfid_start(void);
