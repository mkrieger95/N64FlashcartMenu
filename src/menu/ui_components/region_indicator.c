#include "region_indicator.h"
#include "constants.h"
#include "../fonts.h"
#include <string.h>

void ui_components_region_indicator_free(component_region_indicator_t *indicator) {
    if (indicator->flag) {
        // Queued RDP commands may still reference the sprite.
        rspq_wait();
        sprite_free(indicator->flag);
        indicator->flag = NULL;
    }
    indicator->label = NULL;
}

void ui_components_region_indicator_init(component_region_indicator_t *indicator, rom_region_t region) {
    ui_components_region_indicator_free(indicator);
    indicator->label = region.label;
    indicator->flag = sprite_load(region.sprite_path);
}

void ui_components_region_indicator_draw(const component_region_indicator_t *indicator, int y) {
    if (!indicator->label) {
        return;
    }

    int nbytes = strlen(indicator->label);
    rdpq_paragraph_t *para = rdpq_paragraph_build(&(rdpq_textparms_t) {
        .style_id = STL_DEFAULT,
        .width = VISIBLE_AREA_WIDTH - REGION_FLAG_WIDTH - 8,
        .height = REGION_FLAG_HEIGHT,
        .align = ALIGN_LEFT,
        .valign = VALIGN_CENTER,
        .wrap = WRAP_ELLIPSES,
    }, FNT_DEFAULT, indicator->label, &nbytes);
    if (!para) {
        return;
    }

    int label_width = para->bbox.x1 - para->bbox.x0;
    int flag_space = indicator->flag ? REGION_FLAG_WIDTH + 8 : 0;
    int x = DISPLAY_CENTER_X - (flag_space + label_width) / 2;

    if (indicator->flag) {
        // Copy mode preserves native-resolution pixel edges and alpha cutout.
        rdpq_mode_push();
        rdpq_set_mode_copy(true);
        rdpq_sprite_blit(indicator->flag, x, y, NULL);
        rdpq_mode_pop();
    }
    rdpq_paragraph_render(para, x + flag_space - para->bbox.x0, y);
    rdpq_paragraph_free(para);
}
