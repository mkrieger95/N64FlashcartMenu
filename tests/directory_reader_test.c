#include <acutest.h>
#include <stdio.h>
#include <string.h>
#include "utils/directory_reader.h"

static unsigned opens, reads, closes, generic_first, generic_next;
static unsigned entry_count;
static bool fail_open, fail_read, fail_close;
static char opened_path[512];

static void reset(void) {
    opens = reads = closes = generic_first = generic_next = 0;
    entry_count = 4;
    fail_open = fail_read = fail_close = false;
    opened_path[0] = 0;
}

FRESULT f_opendir(DIR *dir, const char *path) {
    opens++;
    snprintf(opened_path, sizeof(opened_path), "%s", path);
    dir->index = 0;
    return fail_open ? FR_DISK_ERR : FR_OK;
}

FRESULT f_readdir(DIR *dir, FILINFO *info) {
    reads++;
    if (fail_read) return FR_DISK_ERR;
    memset(info, 0, sizeof(*info));
    if (dir->index == entry_count) return FR_OK;
    unsigned i = dir->index++;
    switch (i % 4) {
        case 0: snprintf(info->fname, sizeof(info->fname), "Ordinary-%u.z64", i); info->fattrib = AM_ARC; break;
        case 1: snprintf(info->fname, sizeof(info->fname), "Hidden-%u.z64", i); info->fattrib = AM_HID | AM_ARC; break;
        case 2: snprintf(info->fname, sizeof(info->fname), "Hidden Dir-%u", i); info->fattrib = AM_DIR | AM_HID; break;
        case 3: snprintf(info->fname, sizeof(info->fname), "System-%u", i); info->fattrib = AM_SYS; break;
    }
    info->fsize = UINT64_C(4294967296) + i;
    return FR_OK;
}

FRESULT f_closedir(DIR *dir) {
    (void)dir;
    closes++;
    return fail_close ? FR_DISK_ERR : FR_OK;
}

int dir_findfirst(const char *path, dir_t *dir) {
    generic_first++;
    snprintf(opened_path, sizeof(opened_path), "%s", path);
    snprintf(dir->d_name, sizeof(dir->d_name), "ordinary");
    dir->d_type = DT_DIR;
    dir->d_size = -1;
    return 0;
}

int dir_findnext(const char *path, dir_t *dir) {
    (void)path;
    (void)dir;
    generic_next++;
    return -1;
}

static void attributes(void) {
    reset();
    directory_reader_t reader;
    directory_entry_t entry;
    const char *path = "sd:/N64 Games/日本語";
    TEST_ASSERT(directory_reader_open(&reader, path) == 0);
    TEST_CHECK(strcmp(opened_path, "0:/N64 Games/日本語") == 0);
    for (unsigned i = 0; i < 4; i++) {
        TEST_ASSERT(directory_reader_next(&reader, path, &entry) == 0);
        TEST_CHECK(entry.is_hidden == (i == 1 || i == 2));
        TEST_CHECK(entry.is_directory == (i == 2));
        TEST_CHECK(entry.size == (int64_t)(UINT64_C(4294967296) + i));
        TEST_CHECK(entry.name[0] != 0);
    }
    TEST_CHECK(directory_reader_next(&reader, path, &entry) == -1);
    TEST_CHECK(directory_reader_close(&reader) == 0);
    TEST_CHECK(opens == 1 && reads == 5 && closes == 1);
}

static void large_directory(void) {
    reset();
    entry_count = 4096;
    directory_reader_t reader;
    directory_entry_t entry;
    TEST_ASSERT(directory_reader_open(&reader, "sd:/") == 0);
    TEST_CHECK(strcmp(opened_path, "0:/") == 0);
    unsigned shown = 0, hidden = 0;
    int result;
    while ((result = directory_reader_next(&reader, "sd:/", &entry)) == 0) {
        if (entry.is_hidden) hidden++;
        else shown++;
    }
    TEST_CHECK(result == -1);
    TEST_CHECK(shown == 2048 && hidden == 2048);
    TEST_CHECK(opens == 1 && reads == entry_count + 1 && closes == 1);
    TEST_CHECK(generic_first == 0 && generic_next == 0);
    /* No f_stat implementation is even linked: a second lookup would fail linking. */
}

static void failures_and_cleanup(void) {
    reset();
    directory_reader_t reader;
    directory_entry_t entry;
    fail_open = true;
    TEST_CHECK(directory_reader_open(&reader, "sd:/") == -2);
    TEST_CHECK(directory_reader_close(&reader) == 0);
    TEST_CHECK(closes == 0);
    fail_open = false;
    TEST_ASSERT(directory_reader_open(&reader, "sd:/") == 0);
    fail_read = true;
    TEST_CHECK(directory_reader_next(&reader, "sd:/", &entry) == -2);
    TEST_CHECK(directory_reader_close(&reader) == 0);
    TEST_CHECK(closes == 1);
    fail_read = false;
    TEST_ASSERT(directory_reader_open(&reader, "sd:/") == 0);
    TEST_CHECK(directory_reader_close(&reader) == 0);
    TEST_CHECK(closes == 2);
    TEST_ASSERT(directory_reader_open(&reader, "sd:/") == 0);
    entry_count = 0;
    fail_close = true;
    TEST_CHECK(directory_reader_next(&reader, "sd:/", &entry) == -2);
    TEST_CHECK(directory_reader_close(&reader) == 0);
    TEST_CHECK(closes == 3);
}

static void empty_directory(void) {
    reset();
    directory_reader_t reader;
    directory_entry_t entry;
    entry_count = 0;
    TEST_ASSERT(directory_reader_open(&reader, "sd:/empty") == 0);
    TEST_CHECK(directory_reader_next(&reader, "sd:/empty", &entry) == -1);
    TEST_CHECK(opens == 1 && reads == 1 && closes == 1);
}

static void other_mounts(void) {
    const char *paths[] = {"rom:/", "bbfs:/", "sd2:/subdir"};
    for (unsigned i = 0; i < sizeof(paths)/sizeof(paths[0]); i++) {
        reset();
        directory_reader_t reader;
        directory_entry_t entry;
        TEST_ASSERT(directory_reader_open(&reader, paths[i]) == 0);
        TEST_ASSERT(directory_reader_next(&reader, paths[i], &entry) == 0);
        TEST_CHECK(strcmp(opened_path, paths[i]) == 0);
        TEST_CHECK(!entry.is_hidden && entry.is_directory && entry.size == -1);
        TEST_CHECK(directory_reader_next(&reader, paths[i], &entry) == -1);
        TEST_CHECK(generic_first == 1 && generic_next == 1);
        TEST_CHECK(opens == 0 && reads == 0 && closes == 0);
    }
}

TEST_LIST = {
    {"FAT attributes and UTF-8 paths", attributes},
    {"4096 entries in one pass", large_directory},
    {"failure and early cleanup", failures_and_cleanup},
    {"empty directory", empty_directory},
    {"non-SD mounts use SDK", other_mounts},
    {NULL, NULL}
};
