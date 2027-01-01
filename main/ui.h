#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "planning.h"

// Screens. Each one draws into the framebuffer and refreshes the e-paper
// only if the image differs from what is already on the panel, so redrawing
// an unchanged screen costs nothing (and doesn't flash).
void ui_init(void);

// How to reach the setup page, with a QR code to join the Wi-Fi network.
void ui_setup(const char *ssid, const char *password, const char *url);
void ui_message(const char *title, const char *detail);
void ui_list(const char *title, const char *const *items, size_t count, size_t selected);

// `now` as for planning_slots(). `offline`: the data is from `fetched_at`
// ("HH:MM") because the last refresh failed.
void ui_planning(const char *fallback_room_name, const planning_t *planning, const char *now, bool offline,
                 const char *fetched_at);
