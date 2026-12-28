#include "rom_region.h"
#include <string.h>

#define REGION(label, flag) ((rom_region_t){ label, "rom:/menu/sprites/region-" flag ".sprite" })

rom_region_t rom_region_get(rom_destination_type_t destination, bool region_free) {
    if (region_free) {
        return REGION("Region-free", "global");
    }

    // These codes describe a destination/language market, not necessarily a
    // country of release. Use conventional market flags only where meaningful.
    switch (destination) {
        case MARKET_JAPANESE_MULTI: return REGION("Japanese / English", "jp");
        case MARKET_BRAZILIAN: return REGION("Brazil", "br");
        case MARKET_CHINESE: return REGION("China", "cn");
        case MARKET_GERMAN: return REGION("Germany", "de");
        case MARKET_NORTH_AMERICA: return REGION("North America", "us");
        case MARKET_FRENCH: return REGION("France", "fr");
        case MARKET_DUTCH: return REGION("Netherlands", "nl");
        case MARKET_ITALIAN: return REGION("Italy", "it");
        case MARKET_JAPANESE: return REGION("Japan", "jp");
        case MARKET_KOREAN: return REGION("Korea", "kr");
        case MARKET_CANADIAN: return REGION("Canada", "ca");
        // P is the basic European market code, also found on some releases
        // outside Europe. The European flag is a market shorthand, not proof
        // of the country of release.
        case MARKET_EUROPEAN_BASIC: return REGION("Europe / other markets", "eu");
        case MARKET_SPANISH: return REGION("Spain", "es");
        case MARKET_AUSTRALIAN: return REGION("Australia", "au");
        case MARKET_OTHER_Y: return REGION("Europe", "eu");
        case MARKET_SCANDINAVIAN: return REGION("Scandinavia", "unknown");
        case MARKET_GATEWAY64_NTSC: return REGION("Gateway / LodgeNet", "unknown");
        case MARKET_GATEWAY64_PAL: return REGION("Gateway / LodgeNet", "unknown");
        case MARKET_OTHER_X:
        case MARKET_OTHER_Z: return REGION("Unspecified market", "unknown");
        default: return REGION("Unknown market", "unknown");
    }
}

#undef REGION

/* Static regional game codes with multiple distinct catalogued revisions.
 * Source: Libretro / No-Intro Nintendo - Nintendo 64 DAT, 2026.11.14.
 * Group big-endian (.z64) records by four-character serial; untagged releases
 * count as revision 0. Exclude prototype, beta, debug, demo, sample and test
 * entries. Only retain groups with more than one distinct revision number.
 * This is advisory metadata, not a checksum/identity verification.
 */
/* Raw four-byte header codes, not NUL-terminated strings. */
static const char multi_revision_codes[][4] = {
    {'C', 'Z', 'L', 'E'}, {'C', 'Z', 'L', 'J'}, {'N', '9', 'M', 'E'},
    {'N', 'A', 'Y', 'E'}, {'N', 'B', 'C', 'E'}, {'N', 'B', 'I', 'E'},
    {'N', 'B', 'K', 'E'}, {'N', 'C', 'T', 'E'}, {'N', 'C', 'U', 'E'},
    {'N', 'C', 'W', 'P'}, {'N', 'D', '3', 'E'}, {'N', 'D', 'M', 'E'},
    {'N', 'D', 'Y', 'E'}, {'N', 'D', 'Y', 'P'}, {'N', 'E', 'P', 'E'},
    {'N', 'F', 'X', 'E'}, {'N', 'F', 'X', 'J'}, {'N', 'G', '5', 'J'},
    {'N', 'G', 'S', 'J'}, {'N', 'I', 'S', 'E'}, {'N', 'J', '5', 'J'},
    {'N', 'K', '4', 'J'}, {'N', 'K', 'I', 'E'}, {'N', 'K', 'M', 'J'},
    {'N', 'K', 'T', 'J'}, {'N', 'K', 'T', 'P'}, {'N', 'M', 'F', 'J'},
    {'N', 'M', 'I', 'S'}, {'N', 'M', 'K', 'E'}, {'N', 'M', 'X', 'E'},
    {'N', 'O', 'B', 'E'}, {'N', 'P', '4', 'J'}, {'N', 'P', '6', 'J'},
    {'N', 'P', 'A', 'J'}, {'N', 'P', 'D', 'E'}, {'N', 'P', 'E', 'J'},
    {'N', 'P', 'F', 'J'}, {'N', 'P', 'O', 'E'}, {'N', 'P', 'O', 'P'},
    {'N', 'P', 'S', 'J'}, {'N', 'R', 'E', 'E'}, {'N', 'R', 'S', 'E'},
    {'N', 'R', 'S', 'P'}, {'N', 'R', 'W', 'E'}, {'N', 'S', 'F', 'E'},
    {'N', 'S', 'J', 'J'}, {'N', 'S', 'M', 'J'}, {'N', 'S', 'V', 'E'},
    {'N', 'S', 'W', 'E'}, {'N', 'S', 'Y', 'E'}, {'N', 'T', '2', 'E'},
    {'N', 'T', 'F', 'E'}, {'N', 'T', 'H', 'D'}, {'N', 'T', 'H', 'E'},
    {'N', 'T', 'M', 'E'}, {'N', 'T', 'U', 'D'}, {'N', 'T', 'U', 'E'},
    {'N', 'T', 'U', 'P'}, {'N', 'U', 'T', 'J'}, {'N', 'W', '4', 'E'},
    {'N', 'W', '4', 'P'}, {'N', 'W', 'D', 'J'}, {'N', 'W', 'G', 'E'},
    {'N', 'W', 'L', 'E'}, {'N', 'W', 'L', 'P'}, {'N', 'W', 'N', 'E'},
    {'N', 'W', 'R', 'E'}, {'N', 'W', 'R', 'J'}, {'N', 'W', 'S', 'J'},
    {'N', 'Y', 'W', 'J'}, {'N', 'Z', 'L', 'P'}, {'N', 'Z', 'S', 'J'},
    {'N', 'Z', 'S', 'P'},
};

bool rom_region_has_revisions(const char game_code[4]) {
    for (size_t i = 0; i < sizeof(multi_revision_codes) / sizeof(multi_revision_codes[0]); ++i) {
        if (memcmp(game_code, multi_revision_codes[i], 4) == 0) {
            return true;
        }
    }
    return false;
}
