#include "planning.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "text.h"

static const char *TAG = "planning";

#define MAX_RESPONSE (64 * 1024)

typedef struct {
    char *data;
    size_t len;
    bool overflow;
} body_t;

static esp_err_t on_http_event(esp_http_client_event_t *evt)
{
    body_t *body = evt->user_data;
    if (evt->event_id != HTTP_EVENT_ON_DATA || body->overflow) {
        return ESP_OK;
    }
    if (body->len + evt->data_len > MAX_RESPONSE) {
        body->overflow = true;
        return ESP_OK;
    }
    char *grown = realloc(body->data, body->len + evt->data_len + 1);
    if (!grown) {
        body->overflow = true;
        return ESP_OK;
    }
    body->data = grown;
    memcpy(body->data + body->len, evt->data, evt->data_len);
    body->len += evt->data_len;
    body->data[body->len] = '\0';
    return ESP_OK;
}

bool planning_fetch(int room_id, planning_t *out)
{
    char url[160];
    snprintf(url, sizeof url, CONFIG_DIH_API_URL, room_id);

    body_t body = {0};
    const esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = 10000,
        .event_handler = on_http_event,
        .user_data = &body,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return false;
    }
    esp_http_client_set_header(client, "Accept", "application/json");
    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    bool ok = false;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GET %s: %s", url, esp_err_to_name(err));
    } else if (status != 200) {
        ESP_LOGE(TAG, "GET %s: HTTP %d", url, status);
    } else if (body.overflow || !body.data) {
        ESP_LOGE(TAG, "GET %s: empty or larger than %d bytes", url, MAX_RESPONSE);
    } else {
        ESP_LOGI(TAG, "GET %s: %u bytes", url, (unsigned)body.len);
        ESP_LOGD(TAG, "%s", body.data);
        ok = planning_parse(body.data, out);
    }
    free(body.data);
    return ok;
}

static void copy_field(const cJSON *object, const char *key, char *out, size_t size)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    text_to_ascii(cJSON_IsString(item) && item->valuestring ? item->valuestring : "", out, size);
}

static void copy_datetime(const cJSON *object, const char *key, char out[20])
{
    copy_field(object, key, out, 20);  // "2026-12-02T08:00:00" -> "2026-12-02 08:00:00"
    if (out[10] == 'T') {
        out[10] = ' ';
    }
}

static int cmp_start(const void *a, const void *b)
{
    return strcmp(((const course_t *)a)->start, ((const course_t *)b)->start);
}

bool planning_parse(const char *json, planning_t *out)
{
    cJSON *root = cJSON_Parse(json);
    if (!cJSON_IsObject(root)) {
        ESP_LOGE(TAG, "response is not a JSON object");
        cJSON_Delete(root);
        return false;
    }

    const cJSON *code = cJSON_GetObjectItemCaseSensitive(root, "Code");
    if (cJSON_IsString(code) && strcmp(code->valuestring, "OK") != 0) {
        const cJSON *error = cJSON_GetObjectItemCaseSensitive(root, "Erreur");
        ESP_LOGE(TAG, "API error %s: %s", code->valuestring, cJSON_IsString(error) ? error->valuestring : "");
        cJSON_Delete(root);
        return false;
    }

    memset(out, 0, sizeof *out);
    copy_field(root, "Salle", out->room, sizeof out->room);
    const cJSON *timestamp = cJSON_GetObjectItemCaseSensitive(root, "UnixTimeStamp");
    if (cJSON_IsNumber(timestamp)) {
        out->server_time = (int64_t)timestamp->valuedouble;
    }

    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "LesCours"))
    {
        if (out->count == PLANNING_MAX_COURSES) {
            ESP_LOGW(TAG, "more than %d courses, ignoring the rest", PLANNING_MAX_COURSES);
            break;
        }
        course_t *course = &out->courses[out->count++];
        copy_field(item, "Libelle", course->label, sizeof course->label);
        copy_field(item, "Professeurs", course->teachers, sizeof course->teachers);
        copy_datetime(item, "Debut", course->start);
        copy_datetime(item, "Fin", course->end);
    }
    cJSON_Delete(root);

    qsort(out->courses, out->count, sizeof out->courses[0], cmp_start);
    return true;
}

planning_slots_t planning_slots(const planning_t *planning, const char *now)
{
    planning_slots_t slots = {0};
    if (!now) {
        if (planning->count > 0) {
            slots.current = &planning->courses[0];
        }
        if (planning->count > 1) {
            slots.next = &planning->courses[1];
        }
        return slots;
    }
    for (size_t i = 0; i < planning->count; i++) {
        const course_t *c = &planning->courses[i];
        if (!slots.current && strcmp(c->start, now) <= 0 && strcmp(now, c->end) < 0) {
            slots.current = c;
        } else if (!slots.next && strcmp(c->start, now) > 0) {
            slots.next = c;
        }
    }
    return slots;
}
