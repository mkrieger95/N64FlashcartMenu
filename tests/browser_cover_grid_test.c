#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "menu/browser_cover_grid.h"

static void test_navigation(void) {
    assert(cover_grid_columns(false) == 2);
    assert(cover_grid_columns(true) == 4);
    assert(cover_grid_page_start(-1, 4) == 0);
    assert(cover_grid_page_start(7, 4) == 0);
    assert(cover_grid_page_start(8, 4) == 8);
    assert(cover_grid_page_start(5, 2) == 4);
    assert(cover_grid_move(-1, 0, 1, true) == -1);
    assert(cover_grid_move(-1, 1, 1, true) == 0);
    assert(cover_grid_move(2, 9, 4, false) == 6);
    assert(cover_grid_move(6, 9, 4, false) == 8);
    assert(cover_grid_move(8, 9, 8, false) == 8);
    assert(cover_grid_move(8, 9, 8, true) == 0);
    assert(cover_grid_move(0, 9, -4, false) == 0);
    assert(cover_grid_move(0, 9, -4, true) == 8);
    assert(cover_grid_move(INT_MAX - 2, INT_MAX, 8, false) == INT_MAX - 1);
    for (int n = 1; n <= 65; n++) {
        for (int i = 0; i < n; i++) {
            for (int d = -8; d <= 8; d++) {
                for (int wrap = 0; wrap < 2; wrap++) {
                    int result = cover_grid_move(i, n, d, wrap);
                    assert(result >= 0 && result < n);
                    for (int columns = 2; columns <= 4; columns += 2) {
                        int page = cover_grid_page_start(result, columns);
                        assert(page <= result && result < page + columns * COVER_GRID_ROWS);
                    }
                }
            }
        }
    }
}

static void test_identity(void) {
    uint8_t header[64] = { 0x80, 0x37, 0x12, 0x40 };
    char code[5], title[21];
    memcpy(header + 0x20, "SYNTHETIC TEST TITLE", 20);
    memcpy(header + 0x3b, "NXXE", 4);
    unsigned masks[] = { 0, 1, 3 };
    for (unsigned k = 0; k < sizeof(masks) / sizeof(masks[0]); k++) {
        uint8_t encoded[64];
        for (unsigned i = 0; i < 64; i++) encoded[i ^ masks[k]] = header[i];
        assert(cover_grid_rom_identity(encoded, code, title));
        assert(strcmp(code, "NXXE") == 0);
        assert(strcmp(title, "SYNTHETIC TEST TITLE") == 0);
    }
    header[0] = 0;
    assert(!cover_grid_rom_identity(header, code, title));
    header[0] = 0x80;
    header[0x3b] = '/';
    assert(!cover_grid_rom_identity(header, code, title));
    memcpy(header + 0x3b, "NEDE", 4);
    memset(header + 0x20, 0, 20);
    memcpy(header + 0x20, "../bad", 6);
    assert(!cover_grid_rom_identity(header, code, title));
    memset(header + 0x20, 0, 20);
    memcpy(header + 0x20, "Homebrew", 8);
    assert(cover_grid_rom_identity(header, code, title));
    assert(strcmp(title, "Homebrew") == 0);
}

int main(void) {
    test_navigation();
    test_identity();
    puts("Cover grid navigation and ROM identity tests passed.");
    return 0;
}
