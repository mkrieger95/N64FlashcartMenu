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
static const char multi_revision_codes[][4] = {
    "CZLE", "CZLJ", "N9ME", "NAYE", "NBCE", "NBIE",
    "NBKE", "NCTE", "NCUE", "NCWP", "ND3E", "NDME",
    "NDYE", "NDYP", "NEPE", "NFXE", "NFXJ", "NG5J",
    "NGSJ", "NISE", "NJ5J", "NK4J", "NKIE", "NKMJ",
    "NKTJ", "NKTP", "NMFJ", "NMIS", "NMKE", "NMXE",
    "NOBE", "NP4J", "NP6J", "NPAJ", "NPDE", "NPEJ",
    "NPFJ", "NPOE", "NPOP", "NPSJ", "NREE", "NRSE",
    "NRSP", "NRWE", "NSFE", "NSJJ", "NSMJ", "NSVE",
    "NSWE", "NSYE", "NT2E", "NTFE", "NTHD", "NTHE",
    "NTME", "NTUD", "NTUE", "NTUP", "NUTJ", "NW4E",
    "NW4P", "NWDJ", "NWGE", "NWLE", "NWLP", "NWNE",
    "NWRE", "NWRJ", "NWSJ", "NYWJ", "NZLP", "NZSJ",
    "NZSP",
};

bool rom_region_has_revisions(const char game_code[4]) {
    for (size_t i = 0; i < sizeof(multi_revision_codes) / sizeof(multi_revision_codes[0]); ++i) {
        if (memcmp(game_code, multi_revision_codes[i], 4) == 0) {
            return true;
        }
    }
    return false;
}
