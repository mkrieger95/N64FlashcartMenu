#include "text_pages.h"
#include <stdlib.h>
#include <string.h>

/* Bound a probe's temporary storage and work even for huge unbroken input. */
#define PROBE_CODEPOINTS 512

static size_t decode(const unsigned char *p, size_t remaining, uint32_t *cp) {
    unsigned c = p[0];
    *cp = c;
    if (c < 0x80) return 1;
    unsigned n = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (!n || n > remaining) return 0;
    uint32_t value = c & (0x7f >> n);
    for (unsigned i = 1; i < n; ++i) {
        if ((p[i] & 0xc0) != 0x80) return 0;
        value = (value << 6) | (p[i] & 0x3f);
    }
    if ((n == 3 && value < 0x800) || (n == 4 && value < 0x10000) ||
        (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff) return 0;
    *cp = value;
    return n;
}

size_t text_pages_normalize(char *text, size_t length, text_glyph_supported_t supported, void *ctx) {
    size_t read = 0, write = 0;
    /* Skip UTF-8 BOM at the beginning only. */
    if (length >= 3 && memcmp(text, "\xef\xbb\xbf", 3) == 0) read = 3;
    while (read < length) {
        uint32_t cp;
        size_t n = decode((unsigned char *)text + read, length - read, &cp);
        if (!n) { text[write++] = '?'; ++read; continue; }
        if (cp == '\r') {
            text[write++] = '\n';
            read += n;
            if (read < length && text[read] == '\n') ++read;
            continue;
        }
        if (cp != '\n' && cp != '\t' && (cp < 32 || cp == 127 || (supported && !supported(cp, ctx)))) {
            text[write++] = '?';
        } else {
            memmove(text + write, text + read, n);
            write += n;
        }
        read += n;
    }
    text[write] = 0;
    return write;
}

static bool space(char c) { return c == ' ' || c == '\t'; }

bool text_pages_row(const char *text, size_t length, size_t offset, text_row_fits_t fits, void *ctx, text_row_t *row) {
    if (offset >= length || !fits || !row) return false;
    *row = (text_row_t){ .start = offset, .next = offset };
    if (text[offset] == '\n') { row->next++; return true; }

    /* Build codepoint boundaries, never passing a partial UTF-8 sequence to the SDK. */
    uint16_t ends[PROBE_CODEPOINTS + 1];
    size_t count = 0, end = offset;
    ends[0] = 0;
    while (end < length && text[end] != '\n' && count < PROBE_CODEPOINTS) {
        uint32_t cp;
        size_t n = decode((const unsigned char *)text + end, length - end, &cp);
        if (!n) return false; /* caller must normalize first */
        end += n;
        ends[++count] = end - offset;
    }
    /* Exponential then binary search: short lines require one probe, longer
     * lines stay bounded, and all decisions use the exact native font layout. */
    size_t low = 0, high = count < 64 ? count : 64;
    while (fits(text + offset, ends[high], ctx)) {
        low = high;
        if (high == count) break;
        high = high * 2 < count ? high * 2 : count;
    }
    while (low < high && high - low > 1) {
        size_t mid = low + (high - low) / 2;
        if (fits(text + offset, ends[mid], ctx)) low = mid;
        else high = mid;
    }
    if (!low) return false; /* cannot fit even a single glyph: stop safely */
    size_t stop = offset + ends[low];
    bool logical_end = stop == length || text[stop] == '\n';
    if (!logical_end && !space(text[stop])) {
        /* Prefer a preceding word break; never discard any non-space bytes. */
        size_t split = stop;
        while (split > offset && !space(text[split - 1])) --split;
        if (split > offset) {
            size_t nonspace = split;
            while (nonspace > offset && space(text[nonspace - 1])) --nonspace;
            if (nonspace > offset) stop = nonspace;
        }
    }
    size_t visible_end = stop;
    while (visible_end > offset && space(text[visible_end - 1])) --visible_end;
    row->length = visible_end - offset;
    row->next = stop;
    /* Whitespace at a soft break is not carried to the next rendered line. */
    while (row->next < length && space(text[row->next])) ++row->next;
    if (row->next < length && text[row->next] == '\n') ++row->next;
    return row->next > offset;
}

bool text_pages_build(text_pages_t *pages, const char *text, size_t length, size_t rows_per_page,
                      text_row_fits_t fits, void *ctx) {
    if (!pages || !text || !length || !rows_per_page || !fits) return false;
    text_pages_t result = {0};
    size_t capacity = 16;
    result.offsets = malloc(capacity * sizeof(*result.offsets));
    if (!result.offsets) return false;
    size_t offset = 0;
    while (offset < length) {
        if (result.count == capacity - 1) {
            if (capacity > SIZE_MAX / 2 / sizeof(*result.offsets)) goto fail;
            capacity *= 2;
            size_t *grown = realloc(result.offsets, capacity * sizeof(*grown));
            if (!grown) goto fail;
            result.offsets = grown;
        }
        result.offsets[result.count++] = offset;
        for (size_t i = 0; i < rows_per_page && offset < length; ++i) {
            text_row_t row;
            if (!text_pages_row(text, length, offset, fits, ctx, &row)) goto fail;
            offset = row.next;
        }
    }
    result.offsets[result.count] = length;
    *pages = result;
    return true;
fail:
    free(result.offsets);
    return false;
}

void text_pages_free(text_pages_t *pages) {
    free(pages->offsets);
    *pages = (text_pages_t){0};
}

size_t text_pages_move(size_t current, size_t count, int delta) {
    if (!count) return 0;
    if (current >= count) current = count - 1;
    if (delta < 0) {
        size_t steps = (size_t)(-(int64_t)delta);
        return steps > current ? 0 : current - steps;
    }
    size_t steps = (size_t)delta;
    return steps >= count - current ? count - 1 : current + steps;
}

void text_pages_scrollbar(size_t page, size_t count, unsigned track, unsigned *top, unsigned *height) {
    *top = 0;
    *height = track;
    if (!track || count <= 1) return;
    if (page >= count) page = count - 1;
    unsigned thumb = track / count;
    unsigned minimum = track < 4 ? track : 4;
    if (thumb < minimum) thumb = minimum;
    *height = thumb;
    *top = (uint64_t)page * (track - thumb) / (count - 1);
}
