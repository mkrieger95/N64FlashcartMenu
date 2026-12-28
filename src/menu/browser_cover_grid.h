#ifndef BROWSER_COVER_GRID_H
#define BROWSER_COVER_GRID_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define COVER_GRID_ROWS 2
#define COVER_GRID_MAX_SLOTS 8
#define COVER_GRID_ART_WIDTH 112
#define COVER_GRID_ART_HEIGHT 120

static inline int cover_grid_columns(bool expanded) {
    return expanded ? 4 : 2;
}

static inline int cover_grid_page_start(int selected, int columns) {
    int slots = columns * COVER_GRID_ROWS;
    return selected < 0 ? 0 : selected / slots * slots;
}

// Keep the row/column position during vertical and page navigation where possible.
// Partial first/last rows clamp to the nearest existing entry.
static inline int cover_grid_move(int selected, int entries, int delta, bool wrap) {
    if (entries <= 0) return -1;
    if (selected < 0 || selected >= entries) return 0;
    int64_t next = (int64_t)selected + delta;
    if (next < 0) return wrap ? entries - 1 : 0;
    if (next >= entries) return wrap ? 0 : entries - 1;
    return (int)next;
}

// Decode only the 64-byte cartridge header; no database lookup, boot-code
// checksum, configuration, embedded ZIP parsing or gameplay side effects.
static inline bool cover_grid_rom_identity(const uint8_t raw[64], char code[5], char title[21]) {
    unsigned mask;
    if (memcmp(raw, "\x80\x37\x12\x40", 4) == 0 ||
        memcmp(raw, "\x80\x27\x07\x40", 4) == 0) mask = 0;
    else if (memcmp(raw, "\x37\x80\x40\x12", 4) == 0) mask = 1;
    else if (memcmp(raw, "\x40\x12\x37\x80", 4) == 0) mask = 3;
    else return false;

    for (unsigned i = 0; i < 4; i++) {
        unsigned char c = raw[(0x3b + i) ^ mask];
        // Metadata paths are built from these characters. Reject separators,
        // control characters and unknown IDs rather than probing other paths.
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9'))) return false;
        code[i] = c;
    }
    code[4] = 0;
    for (unsigned i = 0; i < 20; i++) title[i] = raw[(0x20 + i) ^ mask];
    title[20] = 0;
    if (code[1] == 'E' && code[2] == 'D') {
        if (!title[0] || strcmp(title, ".") == 0 || strcmp(title, "..") == 0) return false;
        for (const unsigned char *p = (const unsigned char *)title; *p; p++) {
            if (*p < 32 || *p == 127 || strchr("/\\:\"<>|?*", *p)) return false;
        }
    }
    return true;
}

#endif
