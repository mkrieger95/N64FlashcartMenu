#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "menu/rom_region.h"

static void expect_region(rom_destination_type_t code, bool region_free, const char *label, const char *flag) {
    const rom_region_t region = rom_region_get(code, region_free);
    char path[64];
    snprintf(path, sizeof(path), "rom:/menu/sprites/region-%s.sprite", flag);
    assert(strcmp(region.label, label) == 0);
    assert(strcmp(region.sprite_path, path) == 0);
}

int main(void) {
    expect_region(MARKET_JAPANESE_MULTI, false, "Japanese / English", "jp");
    expect_region(MARKET_BRAZILIAN, false, "Brazil", "br");
    expect_region(MARKET_CHINESE, false, "China", "cn");
    expect_region(MARKET_GERMAN, false, "Germany", "de");
    expect_region(MARKET_NORTH_AMERICA, false, "North America", "us");
    expect_region(MARKET_FRENCH, false, "France", "fr");
    expect_region(MARKET_DUTCH, false, "Netherlands", "nl");
    expect_region(MARKET_ITALIAN, false, "Italy", "it");
    expect_region(MARKET_JAPANESE, false, "Japan", "jp");
    expect_region(MARKET_KOREAN, false, "Korea", "kr");
    expect_region(MARKET_CANADIAN, false, "Canada", "ca");
    expect_region(MARKET_EUROPEAN_BASIC, false, "Europe / other markets", "eu");
    expect_region(MARKET_SPANISH, false, "Spain", "es");
    expect_region(MARKET_AUSTRALIAN, false, "Australia", "au");
    expect_region(MARKET_OTHER_Y, false, "Europe", "eu");
    expect_region(MARKET_SCANDINAVIAN, false, "Scandinavia", "unknown");
    expect_region(MARKET_GATEWAY64_NTSC, false, "Gateway / LodgeNet", "unknown");
    expect_region(MARKET_GATEWAY64_PAL, false, "Gateway / LodgeNet", "unknown");
    expect_region(MARKET_OTHER_X, false, "Unspecified market", "unknown");
    expect_region(MARKET_OTHER_Z, false, "Unspecified market", "unknown");
    expect_region((rom_destination_type_t)0, false, "Unknown market", "unknown");
    expect_region((rom_destination_type_t)255, false, "Unknown market", "unknown");
    // An explicit region-free homebrew header takes precedence, regardless of
    // its destination code; there is no dependency on the effective TV type.
    expect_region(MARKET_NORTH_AMERICA, true, "Region-free", "global");
    expect_region(MARKET_JAPANESE, true, "Region-free", "global");
    expect_region((rom_destination_type_t)0, true, "Region-free", "global");
    // Regional codes must match all four bytes, independently of filenames.
    assert(rom_region_has_revisions("CZLE")); // Ocarina of Time (USA)
    assert(rom_region_has_revisions("NZLP")); // Ocarina of Time (Europe)
    assert(rom_region_has_revisions("NSMJ")); // Super Mario 64 (Japan)
    assert(!rom_region_has_revisions("NSME")); // Super Mario 64 (USA)
    assert(!rom_region_has_revisions("NTHP")); // Prototype-only revision excluded
    assert(!rom_region_has_revisions("XXXX"));
    const char raw_code[4] = {'N', 'K', '4', 'J'};
    assert(rom_region_has_revisions(raw_code));
    puts("ROM region tests passed");
    return 0;
}
