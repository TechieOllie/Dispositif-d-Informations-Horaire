#pragma once

// Picking the room, when none is set or the setup button was held: the module
// creates its own Wi-Fi network, shows how to join it on the screen, and serves
// a page to pick the room. Restarts once a room is saved. After
// DIH_SETUP_TIMEOUT_MIN, goes back to the current room if there is one, else
// sleeps until the button is pressed or the module reset. Never returns.
//
// Call after epaper_wake() and before wifi_start().
void setup_run(void) __attribute__((noreturn));
