#include "text.h"

#include <stdint.h>
#include <string.h>

static const char *fold(uint32_t cp)
{
    if (cp >= 0xC0 && cp <= 0xFF) {  // Latin-1 letters
        // clang-format off
        static const char *const latin1[] = {
            "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
            "D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "Th", "ss",
            "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
            "d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "th", "y",
        };
        // clang-format on
        return latin1[cp - 0xC0];
    }
    // clang-format off
    switch (cp) {
        case 0x00A0: case 0x2009: case 0x202F: return " ";
        case 0x00AB: case 0x00BB: case 0x201C: case 0x201D: return "\"";
        case 0x2018: case 0x2019: case 0x00B4: return "'";
        case 0x2013: case 0x2014: return "-";
        case 0x2026: return "...";
        case 0x00B0: return "o";
        case 0x0152: return "OE";
        case 0x0153: return "oe";
        default: return "?";
    }
    // clang-format on
}

void text_to_ascii(const char *utf8, char *out, size_t out_size)
{
    size_t o = 0;
    const unsigned char *p = (const unsigned char *)utf8;
    while (*p && o + 1 < out_size) {
        const char *rep;
        char ascii[2] = {0};
        if (*p < 0x80) {
            ascii[0] = *p >= 0x20 ? (char)*p : ' ';
            rep = ascii;
            p++;
        } else {
            int extra = *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC0 ? 1 : 0;
            uint32_t cp = *p++ & (0x3F >> extra);
            int i = 0;
            for (; i < extra && (*p & 0xC0) == 0x80; i++) {
                cp = (cp << 6) | (*p++ & 0x3F);
            }
            rep = (extra > 0 && i == extra) ? fold(cp) : "?";
        }
        for (; *rep && o + 1 < out_size; rep++) {
            out[o++] = *rep;
        }
    }
    out[o] = '\0';
}

void text_ellipsize(const char *text, size_t width, char *out, size_t out_size)
{
    if (width >= out_size) {
        width = out_size - 1;
    }
    size_t len = strlen(text);
    if (len <= width) {
        memcpy(out, text, len + 1);
    } else if (width <= 3) {
        memcpy(out, text, width);
        out[width] = '\0';
    } else {
        memcpy(out, text, width - 3);
        memcpy(out + width - 3, "...", 4);
    }
}

size_t text_wrap(const char *text, size_t width, char (*lines)[TEXT_LINE_MAX], size_t max_lines)
{
    if (width >= TEXT_LINE_MAX) {
        width = TEXT_LINE_MAX - 1;
    }
    if (max_lines == 0 || width == 0) {
        return 0;
    }

    char line[TEXT_LINE_MAX];
    size_t len = 0, count = 0;
    bool truncated = false;

#define FLUSH()                                \
    do {                                       \
        if (count == max_lines) {              \
            truncated = true;                  \
            goto done;                         \
        }                                      \
        line[len] = '\0';                      \
        memcpy(lines[count++], line, len + 1); \
        len = 0;                               \
    } while (0)

    for (const char *p = text; *p;) {
        while (*p == ' ' || *p == '\n') {
            p++;
        }
        const char *word = p;
        while (*p && *p != ' ' && *p != '\n') {
            p++;
        }
        size_t word_len = (size_t)(p - word);

        while (word_len > 0) {
            if (len > 0 && len + 1 + word_len > width) {
                FLUSH();
            }
            if (len > 0) {
                line[len++] = ' ';
            }
            size_t n = word_len < width - len ? word_len : width - len;  // cut over-long words
            memcpy(line + len, word, n);
            len += n;
            word += n;
            word_len -= n;
            if (word_len > 0) {
                FLUSH();
            }
        }
    }
    if (len > 0) {
        FLUSH();
    }
#undef FLUSH

done:
    if (truncated) {
        char *last = lines[max_lines - 1];
        size_t last_len = strlen(last);
        if (last_len + 3 > width) {
            last_len = width - 3;
        }
        memcpy(last + last_len, "...", 4);
    }
    return count;
}
