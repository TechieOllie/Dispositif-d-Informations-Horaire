#include "timekeeping.h"

#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "sdkconfig.h"

static const char *TAG = "time";

#define VALID_AFTER 1704067200  // 2024-01-01: anything earlier means "not set"

// The Deep-sleep timer runs on the internal ~150 kHz RC oscillator, which
// drifts with temperature (around 1%). The system clock keeps counting through
// Deep-sleep on that same oscillator, so at the next sync the clock is off by
// exactly the timer's error over the time slept.
#define MIN_SAMPLE_US   (30 * 60 * 1000000LL)  // shorter sleeps: network latency dominates
#define MAX_DRIFT_PPM   100000                 // 10%: beyond that, not drift (reset, bad time...)
#define DRIFT_ALPHA_DIV 2                      // each sample moves the estimate halfway

RTC_DATA_ATTR static int64_t s_slept_us;       // timer time asked for since the last sync
RTC_DATA_ATTR static int64_t s_last_sleep_us;  // the part of it asked for by the last sleep
RTC_DATA_ATTR static int64_t s_sleep_start_us;  // clock when it began
RTC_DATA_ATTR static int64_t s_corrected_us;   // drift already taken off the clock since the last sync
RTC_DATA_ATTR static int32_t s_drift_ppm;      // > 0: the timer is fast (wakes early)
RTC_DATA_ATTR static bool s_drift_known;

static int64_t now_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

// The button can end a sleep before the timer: count only the time that passed.
// The clock runs on the same oscillator as the timer, so it measures just that.
static void shorten_last_sleep(void)
{
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP || esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
        return;
    }
    int64_t slept_us = now_us() - s_sleep_start_us;
    if (slept_us >= 0 && slept_us < s_last_sleep_us) {
        s_slept_us -= s_last_sleep_us - slept_us;
        s_last_sleep_us = slept_us;
    }
}

// Takes the expected drift of the last sleep off the clock: several wakes may
// pass without a sync, and courses must still change on time.
static void correct_clock(void)
{
    int64_t now = now_us();
    if (esp_reset_reason() == ESP_RST_DEEPSLEEP && s_drift_known && now >= VALID_AFTER * 1000000LL) {
        int64_t ahead_us = s_last_sleep_us * s_drift_ppm / 1000000;
        now -= ahead_us;
        struct timeval tv = {.tv_sec = (time_t)(now / 1000000), .tv_usec = (suseconds_t)(now % 1000000)};
        settimeofday(&tv, NULL);
        s_corrected_us += ahead_us;
    }
    s_last_sleep_us = 0;
}

void timekeeping_init(void)
{
    setenv("TZ", CONFIG_DIH_TIMEZONE, 1);
    tzset();
    shorten_last_sleep();
    correct_clock();
}

static void learn_drift(int64_t error_us)
{
    if (s_slept_us < MIN_SAMPLE_US) {
        return;
    }
    int64_t ppm = error_us * 1000000 / s_slept_us;
    if (llabs(ppm) > MAX_DRIFT_PPM) {
        ESP_LOGW(TAG, "ignoring drift sample of %lld ppm", ppm);
        return;
    }
    s_drift_ppm = s_drift_known ? s_drift_ppm + (int32_t)((ppm - s_drift_ppm) / DRIFT_ALPHA_DIV) : (int32_t)ppm;
    s_drift_known = true;
    ESP_LOGI(TAG, "sleep timer %+lld ms over %lld min (%+lld ppm), estimate now %+ld ppm", error_us / 1000,
             s_slept_us / 60000000, ppm, (long)s_drift_ppm);
}

void timekeeping_sync(int64_t unix_us)
{
    if (unix_us < VALID_AFTER * 1000000LL) {
        return;
    }
    int64_t local = now_us();
    int64_t error_us = local - unix_us;  // > 0: clock ahead, so the timer ran fast
    bool was_set = local >= VALID_AFTER * 1000000LL;
    if (was_set) {
        learn_drift(error_us + s_corrected_us);  // the timer's whole error, corrected or not
    }
    s_slept_us = 0;
    s_corrected_us = 0;

    struct timeval tv = {.tv_sec = (time_t)(unix_us / 1000000), .tv_usec = (suseconds_t)(unix_us % 1000000)};
    settimeofday(&tv, NULL);
    char text[20];
    timekeeping_now(text);
    if (!was_set) {
        ESP_LOGI(TAG, "clock set to %s", text);
    } else if (llabs(error_us) > 1000000) {
        ESP_LOGI(TAG, "clock set to %s (was %+lld s off)", text, error_us / 1000000);
    }
}

bool timekeeping_drift_known(void)
{
    return s_drift_known;
}

uint64_t timekeeping_sleep_us(uint64_t real_us)
{
    // The timer counts (1 + drift) times too fast: ask for proportionally more.
    int64_t asked = (int64_t)real_us;
    if (s_drift_known) {
        asked = (int64_t)real_us * 1000000 / (1000000 - s_drift_ppm);
    }
    s_slept_us += asked;
    s_last_sleep_us = asked;
    s_sleep_start_us = now_us();
    return (uint64_t)asked;
}

bool timekeeping_now(char out[20])
{
    time_t now = time(NULL);
    if (now < VALID_AFTER) {
        return false;
    }
    struct tm local;
    localtime_r(&now, &local);
    strftime(out, 20, "%Y-%m-%d %H:%M:%S", &local);
    return true;
}
