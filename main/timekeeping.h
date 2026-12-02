#pragma once

#include <stdbool.h>
#include <stdint.h>

// Wall clock in local time. It is set from the planning API's own
// timestamp, so no NTP access is needed on the school network.
void timekeeping_init(void);
void timekeeping_set_unix(int64_t unix_seconds);

// "YYYY-MM-DD HH:MM:SS" in local time; false while the clock isn't set.
bool timekeeping_now(char out[20]);
