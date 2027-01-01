#pragma once

#include <stdbool.h>
#include <time.h>

#include "planning.h"

// When to wake up. Downloads (Wi-Fi) and course changes (no Wi-Fi, from the
// saved planning) are scheduled separately. No hardware access in here.

// Whether `now` comes from a clock that has been set.
bool schedule_clock_valid(time_t now);

// When to download next, after an attempt at `now`. `failures`: failed
// attempts in a row, 0 if this one worked. `drift_known`: until the sleep
// timer's drift is measured, which takes two downloads, don't sleep for long.
time_t schedule_next_fetch(time_t now, bool have_planning, unsigned failures, bool drift_known);

// Whether to download on this wake: due now, or soon enough to save a wake.
bool schedule_fetch_due(time_t now, time_t next_fetch);

// How long to sleep: until the next download or the next start or end of a
// course, whichever comes first. `planning` may be NULL.
int64_t schedule_sleep_seconds(time_t now, time_t next_fetch, const planning_t *planning);
