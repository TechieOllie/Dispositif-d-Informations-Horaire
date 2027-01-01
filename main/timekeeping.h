#pragma once

#include <stdbool.h>
#include <stdint.h>

// Wall clock in local time. It is set from the planning API's own
// timestamp, so no NTP access is needed on the school network. After a
// Deep-sleep, this also takes the timer's known drift off the clock.
void timekeeping_init(void);

// Sets the clock to the server's time (microseconds since the epoch). The
// clock ran on the Deep-sleep timer since the last sync, so how far off it
// was measures that timer's drift, which timekeeping_sleep_us() corrects.
void timekeeping_sync(int64_t unix_us);

// What to ask the Deep-sleep timer for so that `real_us` actually elapse,
// given the measured drift. Call once, right before esp_deep_sleep_start().
uint64_t timekeeping_sleep_us(uint64_t real_us);

// Whether the drift has been measured since the last reset.
bool timekeeping_drift_known(void);

// "YYYY-MM-DD HH:MM:SS" in local time; false while the clock isn't set.
bool timekeeping_now(char out[20]);
