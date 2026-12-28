/**
 * @file text_viewer.c
 * @brief Text Viewer component implementation
 * @ingroup ui_components
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/stat.h>

#include "../ui_components/constants.h"
#include "../fonts.h"
#include "../sound.h"
#include "../text_pages.h"
#include "utils/utils.h"
#include "views.h"

#define MAX_FILE_SIZE KiB(128)

/* Reserve a gutter on every page, including a single-page document, so
 * measuring and rendering never disagree about the wrapping width. */
static const rdpq_textparms_t page_parms = {
    .style_id = STL_DEFAULT,
    .width = VISIBLE_AREA_WIDTH - 2 * TEXT_MARGIN_HORIZONTAL - LIST_SCROLLBAR_WIDTH,
    .height = LAYOUT_ACTIONS_SEPARATOR_Y - OVERSCAN_HEIGHT - 2 * TEXT_MARGIN_VERTICAL,
    .align = ALIGN_LEFT,
    .valign = VALIGN_TOP,
    .wrap = WRAP_CHAR,
    .line_spacing = TEXT_LINE_SPACING_ADJUST,
};

typedef struct {
    FILE *f;
    char *contents;
    bool owns_contents;
    size_t length;
    size_t page;
    size_t rows_per_page;
    text_pages_t pages;
    rdpq_paragraph_t *layout;
    const rdpq_font_t *font;
    float space_width;
} text_file_t;

static text_file_t *text;

static bool glyph_supported(uint32_t codepoint, void *ctx) {
    text_file_t *file = ctx;
    if (codepoint == ' ') return true;
    rdpq_font_gmetrics_t metrics;
    return rdpq_font_get_glyph_metrics(file->font, codepoint, &metrics) && metrics.x1 != 0;
}

/* Use native paragraph layout for every fit decision. The separate sentinel
 * on the next row makes the layout nonempty even for whitespace-only input.
 * It also avoids the pinned SDK's WRAP_WORD ellipsis-on-long-word behavior
 * and its ambiguous consumed-byte count for newlines and multibyte text.
 *
 * Span input is literal: unlike paragraph_build's markup parser, arbitrary
 * file contents ($, ^) can never switch fonts or styles or trigger assertions.
 */
static bool native_row_fits(const char *span, size_t length, void *ctx) {
    text_file_t *file = ctx;
    float whitespace = 0;
    for (size_t i = 0; i < length; ++i) {
        if (span[i] == ' ' || span[i] == '\t') {
            whitespace += file->space_width + (span[i] == '\t' ? 32 : 0);
            // SDK tests width on drawable glyphs, not spaces. Bound a long
            // whitespace run before it can overflow its 12-bit coordinates.
            if (whitespace > page_parms.width) return false;
        } else {
            whitespace = 0;
        }
    }

    rdpq_textparms_t probe = page_parms;
    probe.height = 1000; // enough for the sentinel; safely below SDK coordinate limits
    probe.preserve_overlap = true;
    rdpq_paragraph_builder_begin(&probe, FNT_DEFAULT, NULL);
    rdpq_paragraph_builder_span(span, (int)length);
    rdpq_paragraph_builder_newline();
    rdpq_paragraph_builder_style(STL_GREEN); // sentinel, never rendered
    rdpq_paragraph_builder_span("?", 1);
    rdpq_paragraph_t *layout = rdpq_paragraph_builder_end();
    bool fits = layout->nlines == 2 && layout->nchars > 0 &&
        layout->chars[layout->nchars - 1].style_id == STL_GREEN;
    rdpq_paragraph_free(layout);
    return fits;
}

/* The same font, viewport and line spacing as the actual page. The renderer
 * decides how many lines fit; file-list row count is unrelated. */
static size_t native_rows_per_page(void) {
    char probe[1024];
    for (size_t i = 0; i < sizeof(probe); i += 2) {
        probe[i] = '?';
        probe[i + 1] = '\n';
    }
    int length = sizeof(probe);
    rdpq_paragraph_t *layout = rdpq_paragraph_build(&page_parms, FNT_DEFAULT, probe, &length);
    size_t rows = layout->nlines > 0 ? (size_t)layout->nlines : 0;
    rdpq_paragraph_free(layout);
    return rows;
}

/* Build only the selected page. All row boundaries must be collected before
 * starting the paragraph builder (the SDK builder has global state). */
static bool prepare_page(size_t page) {
    text_row_t *rows = malloc(text->rows_per_page * sizeof(*rows));
    if (!rows) return false;
    size_t offset = text->pages.offsets[page];
    size_t end = text->pages.offsets[page + 1];
    size_t count = 0;
    bool nonempty = false;
    while (offset < end && count < text->rows_per_page) {
        if (!text_pages_row(text->contents, text->length, offset, native_row_fits, text, &rows[count])) {
            free(rows);
            return false;
        }
        nonempty |= rows[count].length != 0;
        offset = rows[count++].next;
    }
    if (offset != end) { free(rows); return false; }

    rdpq_paragraph_t *layout = NULL;
    // The pinned builder's empty-layout metrics are undefined. A blank page
    // needs no paragraph at all; its page number and scrollbar still work.
    if (nonempty) {
        rdpq_paragraph_builder_begin(&page_parms, FNT_DEFAULT, NULL);
        for (size_t i = 0; i < count; ++i) {
            if (i) rdpq_paragraph_builder_newline();
            if (rows[i].length)
                rdpq_paragraph_builder_span(text->contents + rows[i].start, (int)rows[i].length);
        }
        layout = rdpq_paragraph_builder_end();
    }
    free(rows);
    if (text->layout) rdpq_paragraph_free(text->layout);
    text->layout = layout;
    text->page = page;
    return true;
}

static void process(menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = menu->text_viewer.return_mode;
    } else if (text) {
        int delta = menu->actions.go_up ? -1 : menu->actions.go_down ? 1 : 0;
        if (menu->actions.go_fast) delta *= 10;
        size_t target = text_pages_move(text->page, text->pages.count, delta);
        if (target != text->page && !prepare_page(target))
            menu_show_error(menu, "Couldn't prepare text page");
    }
}

static void draw(menu_t *menu, surface_t *d) {
    (void)menu;
    rdpq_attach(d, NULL);
    ui_components_background_draw();
    ui_components_layout_draw();
    if (text->layout) {
        rdpq_paragraph_render(text->layout,
            VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL,
            VISIBLE_AREA_Y0 + TEXT_MARGIN_VERTICAL + TEXT_OFFSET_VERTICAL);
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "B: Back");
    if (text->pages.count > 1) {
        unsigned top, height;
        text_pages_scrollbar(text->page, text->pages.count, CONTENT_SCROLLBAR_HEIGHT, &top, &height);
        ui_components_box_draw(LIST_SCROLLBAR_X, CONTENT_SCROLLBAR_Y,
            VISIBLE_AREA_X1, CONTENT_SCROLLBAR_Y + CONTENT_SCROLLBAR_HEIGHT, SCROLLBAR_BG_COLOR);
        ui_components_box_draw(LIST_SCROLLBAR_X, CONTENT_SCROLLBAR_Y + top,
            VISIBLE_AREA_X1, CONTENT_SCROLLBAR_Y + top + height, SCROLLBAR_POSITION_COLOR);
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_TOP,
            "▼/▲ Page | C▼/▲ Fast");
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
        "Page %u/%u", (unsigned)text->page + 1, (unsigned)text->pages.count);
    rdpq_detach_show();
}

static void deinit(void) {
    if (!text) return;
    if (text->f) fclose(text->f);
    if (text->owns_contents) free(text->contents);
    if (text->layout) rdpq_paragraph_free(text->layout);
    text_pages_free(&text->pages);
    free(text);
    text = NULL;
}

/**
 * @brief Initialize the text viewer.
 * 
 * @param menu Pointer to the menu structure.
 */
void view_text_viewer_init (menu_t *menu) {
    if ((text = calloc(1, sizeof(text_file_t))) == NULL) {
        // Content ownership was already transferred to this view by the caller; free it
        // here too, since nothing else will reclaim it on this early failure path.
        free(menu->text_viewer.content);
        menu->text_viewer.content = NULL;
        return menu_show_error(menu, "Couldn't allocate memory for the text file");
    }

    if (menu->text_viewer.content != NULL) {
        // Pre-loaded content supplied by the caller; ownership transfers to this view.
        text->contents = menu->text_viewer.content;
        text->owns_contents = true;
        text->length = strlen(text->contents);
        menu->text_viewer.content = NULL;

        if (text->length <= 0) {
            deinit();
            return menu_show_error(menu, "Text is empty");
        }
    } else {
        path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
        text->f = fopen(path_get(path), "r");
        path_free(path);

        if (text->f == NULL) {
            deinit();
            return menu_show_error(menu, "Couldn't open text file");
        }

        struct stat st;
        if (fstat(fileno(text->f), &st)) {
            deinit();
            return menu_show_error(menu, "Couldn't get text file size");
        }
        if (st.st_size <= 0) {
            deinit();
            return menu_show_error(menu, "Text file is empty");
        }

        if (st.st_size > MAX_FILE_SIZE) {
            deinit();
            return menu_show_error(menu, "Text file is too big to be displayed");
        }

        text->length = (size_t)st.st_size;
        if ((text->contents = malloc((text->length + 1) * sizeof(char))) == NULL) {
            deinit();
            return menu_show_error(menu, "Couldn't allocate memory for the text file contents");
        }
        text->owns_contents = true;

        if (fread(text->contents, text->length, 1, text->f) != 1) {
            deinit();
            return menu_show_error(menu, "Couldn't read text file contents");
        }
        text->contents[text->length] = '\0';

        int close_result = fclose(text->f);
        text->f = NULL;
        if (close_result) {
            deinit();
            return menu_show_error(menu, "Couldn't close text file");
        }
    }

    if (text->length > MAX_FILE_SIZE) {
        deinit();
        return menu_show_error(menu, "Text is too big to be displayed");
    }
    text->font = rdpq_text_get_font(FNT_DEFAULT);
    rdpq_font_gmetrics_t metrics;
    if (!text->font || !rdpq_font_get_glyph_metrics(text->font, '?', &metrics) || metrics.x1 == 0 || metrics.xadvance >= page_parms.width || metrics.y1 - metrics.y0 >= page_parms.height) {
        deinit();
        return menu_show_error(menu, "Text font is unavailable");
    }
    text->space_width = rdpq_font_get_glyph_metrics(text->font, ' ', &metrics) && metrics.xadvance > 0
        ? metrics.xadvance : 1;
    text->length = text_pages_normalize(text->contents, text->length, glyph_supported, text);
    if (!text->length) {
        deinit();
        return menu_show_error(menu, "Text is empty");
    }
    text->rows_per_page = native_rows_per_page();
    if (!text_pages_build(&text->pages, text->contents, text->length, text->rows_per_page, native_row_fits, text) ||
        !prepare_page(0)) {
        deinit();
        return menu_show_error(menu, "Couldn't prepare text pages");
    }
}

/**
 * @brief Display the text viewer.
 * 
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_text_viewer_display (menu_t *menu, surface_t *display) {
    if (!text) return;
    process(menu);

    draw(menu, display);

    if (menu->next_mode != MENU_MODE_TEXT_VIEWER) {
        deinit();
    }
}
