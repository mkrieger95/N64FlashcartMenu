#include <acutest.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "../src/menu/text_pages.h"

/* A deterministic variable-width layout oracle. The real target delegates
 * this callback to the pinned libdragon paragraph builder. */
static bool fits(const char *s, size_t n, void *ctx) {
    size_t width = 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = s[i];
        if ((c & 0xc0) == 0x80) continue;
        width += c == 'W' || c >= 0x80 ? 2 : c == '\t' ? 4 : 1;
    }
    return width <= *(size_t *)ctx;
}

static bool supported(uint32_t cp, void *ctx) {
    (void)ctx;
    return cp != 0x1f600;
}

static void normalizes_utf8(void) {
    char s[] = "\xef\xbb\xbf" "a\r\nb\rc\t^$\xc3\xa9\xf0\x9f\x98\x80\xc0\xaf\xe2\x82\0z";
    size_t n = text_pages_normalize(s, sizeof(s)-1, supported, NULL);
    const char expected[] = "a\nb\nc\t^$\xc3\xa9??????z";
    TEST_CHECK(n == strlen(expected));
    TEST_CHECK(strcmp(s, expected) == 0);
    char illegal[] = "\xed\xa0\x80\xf4\x90\x80\x80";
    TEST_CHECK(text_pages_normalize(illegal, sizeof(illegal)-1, NULL, NULL) == 7);
    TEST_CHECK(strcmp(illegal, "???????") == 0);
}

static void wrapped_paragraph(void) {
    const char s[] = "alpha beta gamma delta epsilon zeta";
    size_t width = 10;
    text_pages_t p = {0};
    TEST_ASSERT(text_pages_build(&p, s, strlen(s), 2, fits, &width));
    TEST_CHECK(p.count == 3);
    TEST_CHECK(p.offsets[0] == 0);
    TEST_CHECK(p.offsets[1] == 17);
    TEST_CHECK(p.offsets[p.count] == strlen(s));
    TEST_CHECK(text_pages_move(0, p.count, -1) == 0);
    TEST_CHECK(text_pages_move(0, p.count, 10) == p.count - 1);
    TEST_CHECK(text_pages_move(p.count - 1, p.count, -10) == 0);
    TEST_CHECK(text_pages_move(1, p.count, INT_MIN) == 0);
    TEST_CHECK(text_pages_move(1, p.count, INT_MAX) == p.count - 1);
    text_pages_free(&p);
    TEST_CHECK(!p.offsets && !p.count);
}

static void verify_no_lost_glyphs(const char *s, size_t width, size_t rows) {
    size_t len = strlen(s);
    text_pages_t p = {0};
    TEST_ASSERT(text_pages_build(&p, s, len, rows, fits, &width));
    char *actual = malloc(len+1), *expected = malloc(len+1);
    TEST_ASSERT(actual && expected);
    size_t a = 0, e = 0;
    for (size_t i = 0; i < len; ++i)
        if (s[i] != ' ' && s[i] != '\t' && s[i] != '\n') expected[e++] = s[i];
    for (size_t i = 0; i < p.count; ++i) {
        size_t off = p.offsets[i], count = 0;
        TEST_CHECK(p.offsets[i+1] > off);
        while (off < p.offsets[i+1]) {
            text_row_t row;
            TEST_ASSERT(text_pages_row(s, len, off, fits, &width, &row));
            TEST_CHECK(row.next > off);
            TEST_CHECK(fits(s + row.start, row.length, &width));
            for (size_t k = 0; k < row.length; ++k)
                if (s[row.start+k] != ' ' && s[row.start+k] != '\t') actual[a++] = s[row.start+k];
            off = row.next;
            ++count;
        }
        TEST_CHECK(off == p.offsets[i+1]);
        TEST_CHECK(count <= rows);
    }
    TEST_CHECK(a == e);
    TEST_CHECK(memcmp(actual, expected, e) == 0);
    text_pages_free(&p); free(actual); free(expected);
}

static void unusual_lines(void) {
    verify_no_lost_glyphs("abc\n\n\n\n\nxyz\n", 3, 2);
    verify_no_lost_glyphs("\t\t   alpha   beta\n\n^99 $FF literal\n", 6, 2);
    verify_no_lost_glyphs("WWWWWWWWWWWWWWWWWW" "éé日本語é" "aaaaaaaaaaaa", 5, 3);
    verify_no_lost_glyphs("     \n\n\n\n  ", 1, 1);
    verify_no_lost_glyphs("a\n\nb", 1, 1);
    size_t width = 4;
    text_pages_t p = {0};
    TEST_ASSERT(text_pages_build(&p, "\n\n\n\n\n", 5, 2, fits, &width));
    TEST_CHECK(p.count == 3);
    TEST_CHECK(p.offsets[1] == 2);
    TEST_CHECK(p.offsets[2] == 4);
    TEST_CHECK(p.offsets[3] == 5);
    text_pages_free(&p);
}

static void bounded_large_document(void) {
    const size_t len = 128 * 1024;
    char *s = malloc(len+1);
    TEST_ASSERT(s != NULL);
    memset(s, 'a', len); s[len] = 0;
    verify_no_lost_glyphs(s, 55, 18);
    memset(s, '\n', len);
    size_t width = 55;
    text_pages_t p = {0};
    TEST_ASSERT(text_pages_build(&p, s, len, 18, fits, &width));
    TEST_CHECK(p.count == (len + 17) / 18);
    TEST_CHECK(p.offsets[p.count] == len);
    text_pages_free(&p); free(s);
}

static void fails_safely(void) {
    size_t width = 0;
    text_pages_t p = {0};
    TEST_CHECK(!text_pages_build(&p, "abc", 3, 2, fits, &width));
    TEST_CHECK(!p.offsets);
    TEST_CHECK(!text_pages_build(&p, "abc", 3, 0, fits, &width));
    TEST_CHECK(!text_pages_build(&p, "", 0, 2, fits, &width));
    TEST_CHECK(text_pages_move(0, 0, 1) == 0);
    unsigned top, height;
    text_pages_scrollbar(0, 1, 372, &top, &height);
    TEST_CHECK(top == 0 && height == 372);
    text_pages_scrollbar(9999, 10000, 372, &top, &height);
    TEST_CHECK(top == 368 && height == 4);
    text_pages_scrollbar(5000, 10000, 372, &top, &height);
    TEST_CHECK(top > 180 && top < 188 && height == 4);
    text_pages_scrollbar(0, 10000, 372, &top, &height);
    TEST_CHECK(top == 0 && height == 4);
}

TEST_LIST = {
    {"UTF-8 and text normalization", normalizes_utf8},
    {"long paragraph without newlines and page boundaries", wrapped_paragraph},
    {"blank lines, long words, literal markup and UTF-8 coverage", unusual_lines},
    {"128 KiB documents and offset growth", bounded_large_document},
    {"invalid layout and navigation bounds", fails_safely},
    {NULL, NULL}
};
