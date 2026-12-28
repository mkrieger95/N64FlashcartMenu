#include <acutest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "utils/hardware_info.h"

static uint8_t image[32768];
static int fail_at;
static unsigned reads;

static bool read_image(void *context, uint16_t address, void *data, size_t length) {
    (void)context;
    reads++;
    if ((int)address == fail_at || address + length > sizeof(image))
        return false;
    memcpy(data, image + address, length);
    return true;
}

static void checksum(uint8_t *fat, unsigned first) {
    fat[1] = 0;
    for (unsigned i = first * 2; i < 256; i++)
        fat[1] += fat[i];
}

static void set_id(unsigned banks) {
    uint8_t *id = image + 0x20;
    id[25] = 1;
    id[26] = banks;
    unsigned sum = 1 + banks * 256;
    id[28] = sum >> 8;
    id[29] = sum;
    unsigned inverse = 0xfff2 - sum;
    id[30] = inverse >> 8;
    id[31] = inverse;
}

static void prepare(unsigned banks) {
    memset(image, 0, sizeof(image));
    fail_at = -1;
    reads = 0;
    set_id(banks);
    for (unsigned bank = 0; bank < banks; bank++) {
        uint8_t *fat = image + 256 * (bank + 1);
        unsigned first = bank ? 1 : 3 + 2 * banks;
        for (unsigned p = first; p < 128; p++)
            fat[2 * p + 1] = 3;
        checksum(fat, first);
        memcpy(fat + banks * 256, fat, 256);
    }
}

static void standard_pak(void) {
    prepare(1);
    hardware_pak_usage_t stats;
    TEST_CHECK(hardware_pak_usage(read_image, NULL, &stats));
    TEST_CHECK(stats.total_pages == 123);
    TEST_CHECK(stats.free_pages == 123);
    TEST_CHECK(stats.total_notes == 16);
    TEST_CHECK(stats.used_notes == 0);
    TEST_CHECK(reads == 3);

    image[256 + 2 * 5 + 1] = 6;
    image[256 + 2 * 6 + 1] = 1;
    image[768 + 8] = 2;
    checksum(image + 256, 5);
    TEST_CHECK(hardware_pak_usage(read_image, NULL, &stats));
    TEST_CHECK(stats.free_pages == 121);
    TEST_CHECK(stats.used_notes == 1);
}

static void multi_bank(void) {
    prepare(2);
    image[512 + 2 * 1 + 1] = 1;
    checksum(image + 512, 1);
    image[1280 + 8] = 2;
    TEST_CHECK(hardware_pak_usage(read_image, NULL, &(hardware_pak_usage_t){0}));
    hardware_pak_usage_t stats;
    TEST_CHECK(hardware_pak_usage(read_image, NULL, &stats));
    TEST_CHECK(stats.total_pages == 248);
    TEST_CHECK(stats.free_pages == 247);
    TEST_CHECK(stats.used_notes == 1);
}

static void invalid_or_removed(void) {
    hardware_pak_usage_t stats;
    prepare(1);
    image[257] ^= 1;
    TEST_CHECK(hardware_pak_usage(read_image, NULL, &stats));
    TEST_CHECK(stats.free_pages == 123);
    image[513] ^= 1;
    TEST_CHECK(!hardware_pak_usage(read_image, NULL, &stats));
    TEST_CHECK(stats.total_pages == 0);
    prepare(1);
    fail_at = 768;
    TEST_CHECK(!hardware_pak_usage(read_image, NULL, &stats));
    TEST_CHECK(stats.free_pages == 0);
    prepare(1);
    fail_at = 256;
    TEST_CHECK(!hardware_pak_usage(read_image, NULL, &stats));
    prepare(1);
    image[256 + 10] = 63;
    checksum(image + 256, 5);
    TEST_CHECK(!hardware_pak_usage(read_image, NULL, &stats));
    prepare(1);
    memset(image, 0, 256);
    set_id(0);
    TEST_CHECK(!hardware_pak_usage(read_image, NULL, &stats));
    set_id(63);
    TEST_CHECK(!hardware_pak_usage(read_image, NULL, &stats));
}

static void thresholds(void) {
    TEST_CHECK(hardware_usage_percent(0, 100) == 0);
    TEST_CHECK(hardware_usage_percent(795, 1000) == 80);
    TEST_CHECK(hardware_usage_percent(UINT64_MAX, UINT64_MAX) == 100);
    TEST_CHECK(hardware_usage_percent(0, 0) == 0);
    TEST_CHECK(hardware_usage_level(79) == HARDWARE_USAGE_NORMAL);
    TEST_CHECK(hardware_usage_level(80) == HARDWARE_USAGE_WARNING);
    TEST_CHECK(hardware_usage_level(94) == HARDWARE_USAGE_WARNING);
    TEST_CHECK(hardware_usage_level(95) == HARDWARE_USAGE_CRITICAL);
    TEST_CHECK(hardware_usage_level(100) == HARDWARE_USAGE_CRITICAL);
}

static void report_files(void) {
    char directory[] = "/tmp/n64-hardware-info-XXXXXX";
    TEST_ASSERT(mkdtemp(directory) != NULL);
    char first[128], second[128];
    TEST_CHECK(hardware_report_write(directory, "First report", first, sizeof(first)));
    TEST_CHECK(hardware_report_write(directory, "Second report", second, sizeof(second)));
    TEST_CHECK(strcmp(first, second) != 0);
    TEST_CHECK(strstr(second, "hardware-info-001.txt") != NULL);
    FILE *f = fopen(first, "r");
    TEST_ASSERT(f != NULL);
    char buffer[32] = "";
    TEST_CHECK(fgets(buffer, sizeof(buffer), f) != NULL);
    TEST_CHECK(strcmp(buffer, "First report") == 0);
    fclose(f);
    TEST_CHECK(!hardware_report_write(directory, "No room", buffer, 4));
    unlink(first);
    unlink(second);
    rmdir(directory);
    TEST_CHECK(!hardware_report_write(directory, "Missing directory", first, sizeof(first)));
}

TEST_LIST = {
    {"standard_pak", standard_pak},
    {"multi_bank", multi_bank},
    {"invalid_or_removed", invalid_or_removed},
    {"thresholds", thresholds},
    {"report_files", report_files},
    {NULL, NULL}
};
