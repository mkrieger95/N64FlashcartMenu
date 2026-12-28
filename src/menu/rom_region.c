#include "rom_region.h"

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
