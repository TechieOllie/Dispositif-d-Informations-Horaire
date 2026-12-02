#pragma once

#include <stdbool.h>
#include <stddef.h>

#define TEXT_LINE_MAX 40  // buffer size of one wrapped line, '\0' included

// The display font only has ASCII: fold accents ("é" -> "e", "œ" -> "oe"),
// typographic quotes and dashes to their ASCII forms; anything else -> '?'.
void text_to_ascii(const char *utf8, char *out, size_t out_size);

// Copy `text`, cut to `width` characters ending with "..." when too long.
void text_ellipsize(const char *text, size_t width, char *out, size_t out_size);

// Word-wrap `text` into at most `max_lines` lines of `width` (< TEXT_LINE_MAX)
// characters. Words longer than a line are cut; when the text doesn't fit,
// the last line ends with "...". Returns the number of lines.
size_t text_wrap(const char *text, size_t width, char (*lines)[TEXT_LINE_MAX], size_t max_lines);
