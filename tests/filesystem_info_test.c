#include <string.h>
#include <acutest.h>
#include <fatfs/ff.h>
#include "utils/fs.h"

static FATFS volume;
static DWORD available;
static FRESULT result;
static bool missing;

FRESULT f_getfree (const char *path, DWORD *clusters, FATFS **filesystem) {
    (void)path;
    *clusters = available;
    *filesystem = missing ? NULL : &volume;
    return result;
}

static void reset (void) {
    volume = (FATFS){ .fs_type = FS_FAT32, .n_fatent = 1026, .csize = 8 };
    available = 256;
    result = FR_OK;
    missing = false;
}

static void test_filesystem_types (void) {
    reset();
    filesystem_info_t info;
    const uint8_t types[] = {FS_FAT12, FS_FAT16, FS_FAT32, FS_EXFAT, 0xff};
    const char *names[] = {"FAT12", "FAT16", "FAT32", "exFAT", "Unknown"};
    for (size_t i = 0; i < sizeof(types); i++) {
        volume.fs_type = types[i];
        TEST_ASSERT(filesystem_get_info(&info));
        TEST_CHECK(strcmp(info.type, names[i]) == 0);
        TEST_CHECK(info.total_bytes == 4194304);
        TEST_CHECK(info.free_bytes == 1048576);
    }
}

static void test_large_volume (void) {
    reset();
    volume.fs_type = FS_EXFAT;
    volume.n_fatent = 8388610;
    volume.csize = 256;
    available = 4194304;
    filesystem_info_t info;
    TEST_ASSERT(filesystem_get_info(&info));
    TEST_CHECK(info.total_bytes == (UINT64_C(1) << 40));
    TEST_CHECK(info.free_bytes == (UINT64_C(1) << 39));

    available = 0;
    TEST_ASSERT(filesystem_get_info(&info));
    TEST_CHECK(info.free_bytes == 0);
    available = volume.n_fatent - 2;
    TEST_ASSERT(filesystem_get_info(&info));
    TEST_CHECK(info.free_bytes == info.total_bytes);
}

static void test_failure (void) {
    reset();
    filesystem_info_t info;
    TEST_ASSERT(filesystem_get_info(&info));
    result = FR_DISK_ERR;
    TEST_CHECK(!filesystem_get_info(&info));
    TEST_CHECK(info.type == NULL && info.total_bytes == 0 && info.free_bytes == 0);
    result = FR_OK;
    missing = true;
    TEST_CHECK(!filesystem_get_info(&info));
    missing = false;
    volume.n_fatent = 2;
    TEST_CHECK(!filesystem_get_info(&info));
    volume.n_fatent = 1026;
    volume.csize = 0;
    TEST_CHECK(!filesystem_get_info(&info));
    volume.csize = 8;
    available = 1025;
    TEST_CHECK(!filesystem_get_info(&info));
    TEST_CHECK(!filesystem_get_info(NULL));
}

static void test_legacy_capacity (void) {
    reset();
    uint64_t total, free;
    TEST_ASSERT(filesystem_capacity(&total, &free));
    TEST_CHECK(total == 4194304 && free == 1048576);
    TEST_CHECK(!filesystem_capacity(NULL, &free));
    result = FR_NOT_READY;
    TEST_CHECK(!filesystem_capacity(&total, &free));
}

static void test_capacity_format (void) {
    static const struct {
        uint64_t bytes;
        const char *expected;
    } cases[] = {
        {0, "0 B"},
        {999, "999 B"},
        {1000, "1.0 KB"},
        {1234, "1.2 KB"},
        {999949, "999.9 KB"},
        {999950, "1.0 MB"},
        {UINT64_C(1000000), "1.0 MB"},
        {UINT64_C(125000000), "125.0 MB"},
        {UINT64_C(999950000), "1.0 GB"},
        {UINT64_C(128000000000), "128.0 GB"},
        {UINT64_C(121856) * 1048576, "127.8 GB"},
        {UINT64_C(43868) * 1048576, "46.0 GB"},
        {UINT64_C(77988) * 1048576, "81.8 GB"},
        {UINT64_C(1000000000000), "1.0 TB"},
        {UINT64_C(1500000000000), "1.5 TB"},
        {UINT64_MAX, "18.4 EB"},
    };
    char value[16];
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        filesystem_format_capacity(value, sizeof(value), cases[i].bytes);
        TEST_CHECK(strcmp(value, cases[i].expected) == 0);
        TEST_MSG("Expected %s, got %s", cases[i].expected, value);
    }
}

TEST_LIST = {
    {"automatic decimal capacity units and rounding", test_capacity_format},
    {"filesystem types and sizes", test_filesystem_types},
    {"large, full and empty volumes", test_large_volume},
    {"unavailable and invalid volumes", test_failure},
    {"legacy capacity interface", test_legacy_capacity},
    {NULL, NULL}
};
