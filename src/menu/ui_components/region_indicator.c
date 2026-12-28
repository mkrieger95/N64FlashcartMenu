#include "region_indicator.h"
#include "constants.h"
#include "../fonts.h"
#include <string.h>
#include <stdio.h>

#define REVISION_CHIP_WIDTH 80
#define REVISION_CHIP_HEIGHT 24
#define REGION_ITEM_GAP 8

void ui_components_region_indicator_free(component_region_indicator_t *indicator) {
    if (indicator->flag) {
        // Queued RDP commands may still reference the sprite.
        rspq_wait();
        sprite_free(indicator->flag);
        indicator->flag = NULL;
    }
    indicator->label = NULL;
    indicator->revision[0] = '\0';
}

void ui_components_region_indicator_init(component_region_indicator_t *indicator, rom_region_t region, const char game_code[4], uint8_t version) {
    ui_components_region_indicator_free(indicator);
    indicator->label = region.label;
    indicator->flag = sprite_load(region.sprite_path);
    if (rom_region_has_revisions(game_code)) {
        snprintf(indicator->revision, sizeof(indicator->revision), "Rev %u", (unsigned int)version);
    }
}

void ui_components_region_indicator_draw(const component_region_indicator_t *indicator, int y) {
    if (!indicator->label) {
        return;
    }

    int chip_space = indicator->revision[0] ? REVISION_CHIP_WIDTH + REGION_ITEM_GAP : 0;
    int flag_space = indicator->flag ? REGION_FLAG_WIDTH + REGION_ITEM_GAP : 0;
    int nbytes = strlen(indicator->label);
    rdpq_paragraph_t *para = rdpq_paragraph_build(&(rdpq_textparms_t) {
        .style_id = STL_DEFAULT,
        .width = VISIBLE_AREA_WIDTH - flag_space - chip_space,
        .height = REGION_FLAG_HEIGHT,
        .align = ALIGN_LEFT,
        .valign = VALIGN_CENTER,
        .wrap = WRAP_ELLIPSES,
    }, FNT_DEFAULT, indicator->label, &nbytes);
    if (!para) {
        return;
    }

    int label_width = para->bbox.x1 - para->bbox.x0;
    int x = DISPLAY_CENTER_X - (flag_space + label_width + chip_space) / 2;

    if (indicator->flag) {
        // Copy mode preserves native-resolution pixel edges and alpha cutout.
        rdpq_mode_push();
        rdpq_set_mode_copy(true);
        rdpq_sprite_blit(indicator->flag, x, y, NULL);
        rdpq_mode_pop();
    }
    rdpq_paragraph_render(para, x + flag_space - para->bbox.x0, y);
    rdpq_paragraph_free(para);

    if (chip_space) {
        int chip_x = x + flag_space + label_width + REGION_ITEM_GAP;
        int chip_y = y + (REGION_FLAG_HEIGHT - REVISION_CHIP_HEIGHT) / 2;
        rdpq_mode_push();
        rdpq_set_mode_fill(RGBA32(0x37, 0x4B, 0x65, 0xFF));
        rdpq_fill_rectangle(chip_x, chip_y, chip_x + REVISION_CHIP_WIDTH, chip_y + REVISION_CHIP_HEIGHT);
        rdpq_mode_pop();
        rdpq_text_print(&(rdpq_textparms_t) {
            .style_id = STL_DEFAULT,
            .width = REVISION_CHIP_WIDTH,
            .height = REVISION_CHIP_HEIGHT,
            .align = ALIGN_CENTER,
            .valign = VALIGN_CENTER,
            .wrap = WRAP_ELLIPSES,
        }, FNT_DEFAULT, chip_x, chip_y, indicator->revision);
    }
}
