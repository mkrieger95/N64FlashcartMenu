#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <acutest.h>

#include "menu/browser_scroll.h"

/* Run the real settings/INI implementation on the host, with filesystem
 * existence and debug output supplied by the test. */
#define debugf(...) ((void)0)
#define scratch_malloc malloc
#define scratch_free free
#include "../src/menu/ini_parser.c"
#include "../src/menu/settings.c"

bool file_exists(char *path) {
    return access(path, F_OK) == 0;
}

static void expect(browser_scroll_t state, int selected, int first) {
    TEST_CHECK(state.selected == selected);
    TEST_CHECK(state.first_visible == first);
    TEST_MSG("Expected selected=%d, first=%d; got %d, %d",
        selected, first, state.selected, state.first_visible);
}

static void test_edge_navigation(void) {
    browser_scroll_t s = {0, 0};
    // Issue 336's exact example: 20 visible rows, 21st scrolls one row.
    for (int i = 1; i < 20; ++i) {
        s = browser_scroll_move(s, 60, 20, 1, false, true, false);
        expect(s, i, 0);
    }
    s = browser_scroll_move(s, 60, 20, 1, false, true, false);
    expect(s, 20, 1);
    for (int i = 19; i >= 1; --i) {
        s = browser_scroll_move(s, 60, 20, -1, false, true, false);
        expect(s, i, 1);
    }
    s = browser_scroll_move(s, 60, 20, -1, false, true, false);
    expect(s, 0, 0);
}

static void test_full_page_jumps(void) {
    browser_scroll_t s = {0, 0};
    // Actual menu displays 19 rows.
    s = browser_scroll_move(s, 45, 19, 1, true, true, false);
    expect(s, 19, 19);
    s = browser_scroll_move(s, 45, 19, 1, true, true, false);
    expect(s, 38, 26); // final full viewport (partial page remainder)
    s = browser_scroll_move(s, 45, 19, 1, true, true, false);
    expect(s, 44, 26);
    s = browser_scroll_move(s, 45, 19, -1, true, true, false);
    expect(s, 25, 7);
    s = browser_scroll_move(s, 45, 19, -1, true, true, false);
    expect(s, 6, 0);
    s = browser_scroll_move(s, 45, 19, -1, true, true, false);
    expect(s, 0, 0);
    // The selected row is preserved across full pages away from the ends.
    s = browser_scroll_move((browser_scroll_t){7, 0}, 100, 19, 1, true, true, false);
    expect(s, 26, 19);
    s = browser_scroll_move(s, 100, 19, -1, true, true, false);
    expect(s, 7, 0);
}

static void test_wrapping(void) {
    browser_scroll_t s = browser_scroll_move((browser_scroll_t){0, 0}, 45, 19, -1, false, true, true);
    expect(s, 44, 26);
    s = browser_scroll_move(s, 45, 19, 1, false, true, true);
    expect(s, 0, 0);
    s = browser_scroll_move(s, 45, 19, -1, true, true, true);
    expect(s, 26, 26);
    s = browser_scroll_move(s, 45, 19, 1, true, true, true);
    expect(s, 0, 0);
    s = browser_scroll_move((browser_scroll_t){44, 26}, 45, 19, 1, false, true, false);
    expect(s, 44, 26);
}

static void test_centered_compatibility(void) {
    browser_scroll_t s = {0, 0};
    for (int i = 1; i <= 49; ++i) {
        s = browser_scroll_move(s, 50, 19, 1, false, false, false);
        int first = i < 9 ? 0 : (i - 9 > 31 ? 31 : i - 9);
        expect(s, i, first);
    }
    s = browser_scroll_move((browser_scroll_t){0, 0}, 50, 19, 1, true, false, false);
    expect(s, 10, 1);
    s = browser_scroll_move((browser_scroll_t){0, 0}, 50, 19, -1, true, false, true);
    expect(s, 40, 31);
    TEST_CHECK(browser_scroll_first_visible(25, 15, 50, 19, false) == 6);
}

static void test_small_and_empty(void) {
    expect(browser_scroll_move((browser_scroll_t){0, 0}, 0, 19, 1, false, true, true), -1, 0);
    expect(browser_scroll_move((browser_scroll_t){0, 0}, 1, 19, 1, true, true, true), 0, 0);
    expect(browser_scroll_move((browser_scroll_t){4, 0}, 7, 19, 1, true, true, false), 6, 0);
    expect(browser_scroll_move((browser_scroll_t){6, 0}, 7, 19, 1, true, true, true), 0, 0);
    expect(browser_scroll_move((browser_scroll_t){0, 0}, 19, 19, -1, true, true, true), 18, 0);
    TEST_CHECK(browser_scroll_first_visible(100, 0, 0, 19, true) == 0);
    TEST_CHECK(browser_scroll_first_visible(100, 0, 20, 0, true) == 0);
}

static void test_reload_and_external_selection(void) {
    TEST_CHECK(browser_scroll_first_visible(23, 26, 65, 19, true) == 23);
    TEST_CHECK(browser_scroll_first_visible(23, 24, 25, 19, true) == 6);
    TEST_CHECK(browser_scroll_first_visible(23, 5, 65, 19, true) == 5);
    TEST_CHECK(browser_scroll_first_visible(0, 48, 65, 19, true) == 30);
    TEST_CHECK(browser_scroll_first_visible(50, 3, 8, 19, true) == 0);
    // Switch to edge mode using the existing centered viewport.
    int first = browser_scroll_first_visible(0, 28, 65, 19, false);
    TEST_CHECK(first == 19);
    TEST_CHECK(browser_scroll_first_visible(first, 29, 65, 19, true) == first);
}

static void test_navigation_invariants(void) {
    for (int count = 1; count <= 70; ++count) {
        for (int rows = 1; rows <= 22; ++rows) {
            for (int modes = 0; modes < 4; ++modes) {
                bool edge = modes & 1, wrap = modes & 2;
                browser_scroll_t s = {0, 0};
                for (int i = 0; i < 100; ++i) {
                    s = browser_scroll_move(s, count, rows, i % 7 < 4 ? 1 : -1,
                                            i % 3 == 0, edge, wrap);
                    TEST_ASSERT(s.selected >= 0 && s.selected < count);
                    TEST_ASSERT(s.first_visible >= 0);
                    TEST_ASSERT(s.first_visible <= (count > rows ? count - rows : 0));
                    TEST_ASSERT(s.selected >= s.first_visible && s.selected - s.first_visible < rows);
                }
            }
        }
    }
    expect(browser_scroll_move((browser_scroll_t){INT_MAX - 2, INT_MAX - 19},
        INT_MAX, 19, 1, true, true, false), INT_MAX - 1, INT_MAX - 19);
}

static void test_settings_persistence(void) {
    char path[] = "/tmp/n64-scroll-config-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT(fd >= 0);
    FILE *file = fdopen(fd, "w");
    TEST_ASSERT(file != NULL);
    TEST_ASSERT(fputs("[menu]\nwrap_file_list_scrolling=true\n", file) >= 0);
    TEST_ASSERT(fclose(file) == 0);

    settings_init(path);
    settings_t settings = {0};
    settings_load(&settings);
    TEST_CHECK(!settings.edge_file_list_scrolling);
    TEST_CHECK(settings.wrap_file_list_scrolling);
    settings.edge_file_list_scrolling = true;
    settings_save(&settings);
    settings.edge_file_list_scrolling = false;
    settings_load(&settings);
    TEST_CHECK(settings.edge_file_list_scrolling);
    TEST_CHECK(settings.wrap_file_list_scrolling);

    settings.edge_file_list_scrolling = false;
    settings_save(&settings);
    settings.edge_file_list_scrolling = true;
    settings_load(&settings);
    TEST_CHECK(!settings.edge_file_list_scrolling);
    TEST_CHECK(settings.wrap_file_list_scrolling);

    settings_reset_to_defaults();
    settings_load(&settings);
    TEST_CHECK(!settings.edge_file_list_scrolling && !settings.wrap_file_list_scrolling);
    free(settings.default_directory);
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    free(settings.rom_autoload_path);
    free(settings.rom_autoload_filename);
#endif
    settings_reset_to_defaults();
    free(settings_path);
    settings_path = NULL;
}

TEST_LIST = {
    {"edge navigation matches issue 336", test_edge_navigation},
    {"full page jumps and final page", test_full_page_jumps},
    {"wrap independent of mode", test_wrapping},
    {"centered mode unchanged", test_centered_compatibility},
    {"short and empty lists", test_small_and_empty},
    {"reload and external selection", test_reload_and_external_selection},
    {"navigation invariants and integer limits", test_navigation_invariants},
    {"actual settings persistence and defaults", test_settings_persistence},
    {NULL, NULL}
};
