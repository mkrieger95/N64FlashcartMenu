#ifndef MENU_TEXT_PAGES_H
#define MENU_TEXT_PAGES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Native renderer callback: true if a literal UTF-8 span fits on one row. */
typedef bool (*text_row_fits_t)(const char *, size_t, void *);
typedef bool (*text_glyph_supported_t)(uint32_t, void *);

typedef struct {
    size_t start;
    size_t length;
    size_t next;
} text_row_t;

typedef struct {
    size_t *offsets; /* page starts followed by the terminal byte offset */
    size_t count;
} text_pages_t;

/* Normalize CRLF, CR, malformed UTF-8 and unsupported glyphs in-place.
 * Input must have room for its trailing NUL. Literal $ and ^ are unchanged. */
size_t text_pages_normalize(char *text, size_t length, text_glyph_supported_t supported, void *ctx);

/* Use the renderer's actual width measurements, preferring word boundaries
 * but splitting an oversized word at UTF-8 character boundaries. */
bool text_pages_row(const char *text, size_t length, size_t offset, text_row_fits_t fits, void *ctx, text_row_t *row);

bool text_pages_build(text_pages_t *pages, const char *text, size_t length, size_t rows_per_page,
                      text_row_fits_t fits, void *ctx);
void text_pages_free(text_pages_t *pages);
size_t text_pages_move(size_t current, size_t count, int delta);
/* Return a visible scrollbar thumb, even for very long documents. */
void text_pages_scrollbar(size_t page, size_t count, unsigned track, unsigned *top, unsigned *height);

#endif
