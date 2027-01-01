#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "epaper.h"
#include "esp_log.h"
#include "nvs.h"
#include "gfx.h"
#include "qrcode.h"
#include "text.h"

static const char *TAG = "ui";

#define W           EPAPER_WIDTH
#define H           EPAPER_HEIGHT
#define MARGIN      10
#define COLS(scale) ((W - 2 * MARGIN) / (GFX_CHAR_W * (scale)))  // 31 at scale 2

#define LIST_TOP  44
#define LIST_ROW  26
#define LIST_ROWS 9

// Hash of what is on the panel now. The panel keeps its image without power,
// so the hash is kept in NVS: an unchanged screen is left alone after a
// Deep-sleep wake, a reset or a power cut alike. Written only on a refresh.
#define NVS_NAMESPACE "dih"
#define NVS_KEY_SHOWN "shown_hash"

static bool shown_hash_get(uint64_t *hash)
{
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return false;
    }
    bool ok = nvs_get_u64(nvs, NVS_KEY_SHOWN, hash) == ESP_OK;
    nvs_close(nvs);
    return ok;
}

static void shown_hash_set(uint64_t hash, bool valid)
{
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) {
        return;
    }
    esp_err_t err = valid ? nvs_set_u64(nvs, NVS_KEY_SHOWN, hash) : nvs_erase_key(nvs, NVS_KEY_SHOWN);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_commit(nvs);
    }
    nvs_close(nvs);
}

static uint64_t hash_framebuffer(const uint8_t *fb, size_t len)
{
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= fb[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static void present(void)
{
    const uint8_t *fb = epaper_framebuffer();
    uint64_t hash = hash_framebuffer(fb, EPAPER_BUFFER_SIZE);
    uint64_t shown;
    if (shown_hash_get(&shown) && hash == shown) {
        ESP_LOGI(TAG, "screen unchanged, no refresh");
        return;
    }
    if (epaper_init() != ESP_OK || epaper_update() != ESP_OK) {
        ESP_LOGE(TAG, "display update failed");
        shown_hash_set(0, false);  // try again next wake
        return;
    }
    shown_hash_set(hash, true);
}

static void text_fit(int x, int y, const char *text, int scale, size_t cols, gfx_color_t color)
{
    char cut[TEXT_LINE_MAX * 2];
    text_ellipsize(text, cols, cut, sizeof cut);
    gfx_text(x, y, cut, scale, color);
}

static void centered_fit(int y, const char *text, int scale)
{
    char cut[TEXT_LINE_MAX * 2];
    text_ellipsize(text, COLS(scale), cut, sizeof cut);
    gfx_text_centered(y, cut, scale, GFX_BLACK);
}

void ui_init(void)
{
    // SPI is initialized lazily in present() only when the display needs an update.
}

// Version 3 (29 modules) with the setup network's name and password.
#define QR_X     24
#define QR_Y     66
#define QR_SCALE 5  // 1 mm per module on this panel

static void draw_qrcode(esp_qrcode_handle_t code)
{
    int size = esp_qrcode_get_size(code);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            if (esp_qrcode_get_module(code, x, y)) {
                gfx_fill_rect(QR_X + x * QR_SCALE, QR_Y + y * QR_SCALE, QR_SCALE, QR_SCALE, GFX_BLACK);
            }
        }
    }
}

void ui_setup(const char *ssid, const char *password, const char *url)
{
    const int text_x = 200;  // right of the QR code and its margin
    gfx_clear(GFX_WHITE);
    gfx_text_centered(12, "Configuration", 3, GFX_BLACK);
    gfx_hline(0, 44, W, GFX_BLACK);

    // The format phone cameras know. Neither value has characters to escape.
    char join[64];
    snprintf(join, sizeof join, "WIFI:T:WPA;S:%s;P:%s;;", ssid, password);
    esp_log_level_set("QRCODE", ESP_LOG_WARN);  // it logs the text, password included
    esp_qrcode_config_t config = {
        .display_func = draw_qrcode,
        .max_qrcode_version = 3,
        .qrcode_ecc_level = ESP_QRCODE_ECC_MED,
    };
    if (esp_qrcode_generate(&config, join) != ESP_OK) {
        ESP_LOGE(TAG, "no QR code");  // the name and password are enough
    }

    gfx_text(text_x, 66, "1. Scannez ou", 2, GFX_BLACK);
    gfx_text(text_x, 88, "rejoignez :", 2, GFX_BLACK);
    gfx_text(text_x, 112, ssid, 3, GFX_BLACK);
    gfx_text(text_x, 156, "Mot de passe :", 2, GFX_BLACK);
    gfx_text(text_x, 180, password, 3, GFX_BLACK);

    gfx_hline(0, 232, W, GFX_BLACK);
    gfx_text_centered(242, "2. Ouvrez la notification ou :", 2, GFX_BLACK);
    gfx_text_centered(266, url, 3, GFX_BLACK);
    present();
}

void ui_message(const char *title, const char *detail)
{
    gfx_clear(GFX_WHITE);
    centered_fit(110, title, 2);
    char lines[3][TEXT_LINE_MAX];
    size_t n = text_wrap(detail, COLS(2), lines, 3);
    for (size_t i = 0; i < n; i++) {
        gfx_text_centered(150 + 24 * (int)i, lines[i], 2, GFX_BLACK);
    }
    present();
}

void ui_list(const char *title, const char *const *items, size_t count, size_t selected)
{
    gfx_clear(GFX_WHITE);
    text_fit(MARGIN, 12, title, 2, COLS(2), GFX_BLACK);
    gfx_hline(0, 34, W, GFX_BLACK);

    if (count == 0) {
        gfx_text_centered(140, "(vide)", 2, GFX_BLACK);
        present();
        return;
    }
    size_t first = selected >= LIST_ROWS ? selected - LIST_ROWS + 1 : 0;
    for (size_t row = 0; row < LIST_ROWS && first + row < count; row++) {
        size_t i = first + row;
        int y = LIST_TOP + (int)row * LIST_ROW;
        gfx_color_t color = GFX_BLACK;
        if (i == selected) {
            gfx_fill_rect(MARGIN - 4, y - 5, W - 2 * MARGIN, LIST_ROW - 2, GFX_BLACK);
            color = GFX_WHITE;
        }
        text_fit(MARGIN + 4, y, items[i], 2, COLS(2) - 2, color);
    }
    // Scroll hints
    if (first > 0) {
        gfx_text(W - MARGIN - 12, 12, "^", 2, GFX_BLACK);
    }
    if (first + LIST_ROWS < count) {
        gfx_text(W - MARGIN - 12, H - 18, "v", 2, GFX_BLACK);
    }
    present();
}

// "08:00-09:30", prefixed with the date ("03/12 ") when it isn't today.
static void format_slot(const course_t *course, const char *now, char *out, size_t size)
{
    char day[7] = "";
    if (now && strncmp(course->start, now, 10) != 0) {
        snprintf(day, sizeof day, "%.2s/%.2s ", course->start + 8, course->start + 5);
    }
    snprintf(out, size, "%s%.5s-%.5s", day, course->start + 11, course->end + 11);
}

// A course block: header ("EN COURS") with times on the right, the course
// name wrapped on up to `label_lines` lines, then the teachers.
static void draw_course(int y, const char *header, const course_t *course, const char *now, size_t label_lines)
{
    gfx_text(MARGIN, y, header, 2, GFX_BLACK);
    char slot[24];
    format_slot(course, now, slot, sizeof slot);
    gfx_text(W - MARGIN - gfx_text_width(slot, 2), y, slot, 2, GFX_BLACK);

    char lines[4][TEXT_LINE_MAX];
    size_t n = text_wrap(course->label, COLS(2), lines, label_lines);
    y += 26;
    for (size_t i = 0; i < n; i++, y += 22) {
        gfx_text(MARGIN, y, lines[i], 2, GFX_BLACK);
    }
    text_fit(MARGIN, y + 4, course->teachers, 2, COLS(2), GFX_BLACK);
}

void ui_planning(const char *fallback_room_name, const planning_t *planning, const char *now, bool offline,
                 const char *fetched_at)
{
    planning_slots_t slots = planning_slots(planning, now);

    gfx_clear(GFX_WHITE);
    centered_fit(8, planning->room[0] ? planning->room : fallback_room_name, 2);
    gfx_hline(0, 30, W, GFX_BLACK);

    // Top: now
    if (slots.current) {
        draw_course(40, "EN COURS", slots.current, now, 3);
    } else {
        gfx_text_centered(72, "SALLE LIBRE", 3, GFX_BLACK);
        if (slots.next && now && strncmp(slots.next->start, now, 10) == 0) {
            char until[24];
            snprintf(until, sizeof until, "jusqu'a %.5s", slots.next->start + 11);
            gfx_text_centered(112, until, 2, GFX_BLACK);
        }
    }
    gfx_hline(0, 168, W, GFX_BLACK);

    // Bottom: next
    if (slots.next) {
        draw_course(178, "ENSUITE", slots.next, now, 2);
    } else {
        gfx_text_centered(214, "Aucun autre cours prevu", 2, GFX_BLACK);
    }

    // Footer
    if (offline) {
        char note[48];
        snprintf(note, sizeof note, "Hors ligne - donnees de %s", fetched_at);
        gfx_text(MARGIN, H - 10, note, 1, GFX_BLACK);
    }
    if (now) {
        char date[11];
        snprintf(date, sizeof date, "%.2s/%.2s/%.4s", now + 8, now + 5, now);
        gfx_text(W - MARGIN - gfx_text_width(date, 1), H - 10, date, 1, GFX_BLACK);
    }

    ESP_LOGD(TAG, "planning: current=%s next=%s", slots.current ? slots.current->label : "-",
             slots.next ? slots.next->label : "-");
    present();
}
