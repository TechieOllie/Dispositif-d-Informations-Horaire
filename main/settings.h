#pragma once

#include "esp_err.h"

// Persistent settings in NVS: survive reboots and power cuts.
esp_err_t settings_init(void);

// API id of the room this display is in, or -1 when not set up yet.
int settings_get_room(void);
esp_err_t settings_set_room(int room_id);
