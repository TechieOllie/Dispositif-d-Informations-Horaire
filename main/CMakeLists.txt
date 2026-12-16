idf_component_register(
    SRCS
        "main.c"
        "app.c"
       
        "planning.c"
        "rooms.c"
        "schedule.c"
        "settings.c"
        "text.c"
        "timekeeping.c"
        "ui.c"
        "web_server.c"
        "wifi.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        epaper
        esp_driver_gpio
        esp_event
        esp_http_client
        esp_http_server
        esp_netif
        esp_pm
        esp_timer
        esp_wifi
        json
        nvs_flash
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
