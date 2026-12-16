#include "web_server.h"

#include "esp_http_server.h"
#include "esp_log.h"

static const char *TAG = "web_server";
static httpd_handle_t s_server;

static esp_err_t health_get_handler(httpd_req_t *request)
{
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_send(request, "{\"status\":\"ok\"}", HTTPD_RESP_USE_STRLEN);
}

static const httpd_uri_t s_health_uri = {
    .uri = "/health",
    .method = HTTP_GET,
    .handler = health_get_handler,
};

esp_err_t web_server_start(void)
{
    if (s_server) {
        return ESP_ERR_INVALID_STATE;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "starting HTTP server: %s", esp_err_to_name(err));
        return err;
    }

    err = httpd_register_uri_handler(s_server, &s_health_uri);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "registering /health: %s", esp_err_to_name(err));
        httpd_stop(s_server);
        s_server = NULL;
        return err;
    }

    ESP_LOGI(TAG, "diagnostic endpoint ready on port %d", config.server_port);
    return ESP_OK;
}

esp_err_t web_server_stop(void)
{
    if (!s_server) {
        return ESP_OK;
    }

    esp_err_t err = httpd_stop(s_server);
    if (err == ESP_OK) {
        s_server = NULL;
    } else {
        ESP_LOGE(TAG, "stopping HTTP server: %s", esp_err_to_name(err));
    }
    return err;
}
