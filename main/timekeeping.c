#include "timekeeping.h"

#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "time";

#define VALID_AFTER 1704067200  // 2024-01-01: anything earlier means "not set"

void timekeeping_init(void)
{
    setenv("TZ", CONFIG_DIH_TIMEZONE, 1);
    tzset();
}

void timekeeping_set_unix(int64_t unix_seconds)
{
    if (unix_seconds < VALID_AFTER) {
        return;
    }
    time_t now = time(NULL);
    if (llabs((long long)now - unix_seconds) <= 2) {
        return;
    }
    struct timeval tv = {.tv_sec = (time_t)unix_seconds};
    settimeofday(&tv, NULL);
    char text[20];
    timekeeping_now(text);
    ESP_LOGI(TAG, "clock set to %s", text);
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
