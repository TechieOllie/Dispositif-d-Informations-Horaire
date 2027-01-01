#pragma once

#include <stdbool.h>

// The setup button, between DIH_SETUP_BUTTON and GND. Harmless when not wired.

// Call first at each start. True when this start was caused by the button (or
// by power-on or reset) and the button is then held for 2 s.
bool button_setup_requested(void);

// Whether a press of the button ended the last Deep-sleep.
bool button_woke(void);

// Lets a press end the Deep-sleep. Call right before esp_deep_sleep_start().
void button_arm_wake(void);
