/**
 * @file region_indicator.h
 * @brief Embedded ROM destination-market flag and label.
 */
#ifndef REGION_INDICATOR_H__
#define REGION_INDICATOR_H__

#include <libdragon.h>
#include "../rom_region.h"

#define REGION_FLAG_WIDTH 48
#define REGION_FLAG_HEIGHT 32

typedef struct {
    const char *label;
    sprite_t *flag;
    char revision[8]; /* Empty for games without catalogued revisions. */
} component_region_indicator_t;

/** Load the selected sprite, releasing any previously selected sprite. */
void ui_components_region_indicator_init(component_region_indicator_t *indicator, rom_region_t region, const char game_code[4], uint8_t version);
/** Draw the flag, label and optional revision chip centered within the screen, at the given top Y. */
void ui_components_region_indicator_draw(const component_region_indicator_t *indicator, int y);
/** Release the selected sprite once it is no longer being drawn. */
void ui_components_region_indicator_free(component_region_indicator_t *indicator);

#endif
