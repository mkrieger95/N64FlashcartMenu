/**
 * @file rom_region.h
 * @brief Display-only ROM destination market metadata.
 */
#ifndef ROM_REGION_H__
#define ROM_REGION_H__

#include "rom_info.h"

typedef struct {
    const char *label;
    const char *sprite_path;
} rom_region_t;

/** Resolve the header's declared destination, independently of TV settings. */
rom_region_t rom_region_get(rom_destination_type_t destination, bool region_free);

/** Whether the declared four-byte game code has multiple catalogued revisions. */
bool rom_region_has_revisions(const char game_code[4]);

#endif
