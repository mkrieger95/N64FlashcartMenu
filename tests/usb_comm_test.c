/* Exercise the actual USB dispatcher against simulated USB and FatFs I/O.
 * Legacy send-file uses real temporary host files; modern commands use an
 * in-memory filesystem model with counters for potentially destructive calls. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <acutest.h>
#include <fatfs/ff.h>
#include <usb.h>
#include "menu/path.h"

/* Only the menu fields used by usb_comm.c are needed on the host. */
#define SOUND_H__
#define USB_COMM_H__
#define VIEWS_H__
enum { MENU_MODE_BOOT, BOOT_DEVICE_TYPE_ROM, BOOT_TV_TYPE_PASSTHROUGH };
typedef struct {
    int device_type, tv_type;
    bool detect_cic_seed, clear_rdram;
    void *cheat_list;
} boot_params_t;
typedef struct {
    struct { bool archive, reload; } browser;
    const char *storage_prefix;
    int next_mode;
    boot_params_t *boot_params;
} menu_t;
static void sound_deinit(void) {}

#include "../src/menu/usb_comm.c"

static const unsigned char *packet;
static size_t packet_size, packet_pos;
static char response[256], cart;
static unsigned raw_packets, polls;
static FATFS volume;
static unsigned opens, writes, seeks, unlinks, renames, closes, dir_opens;
static unsigned char contents[64];
static FSIZE_t stored_size;
static bool existing, read_only_dir, seek_short;
static unsigned tree_children, tree_index;
static menu_t menu;

unsigned long usb_poll(void) {
    ++polls;
    return packet_pos < packet_size
        ? ((unsigned long) DATATYPE_TEXT << 24) | (packet_size - packet_pos) : 0;
}
void usb_read(void *buffer, int size) {
    TEST_ASSERT(size >= 0 && (size_t) size <= packet_size - packet_pos);
    memcpy(buffer, packet + packet_pos, size);
    packet_pos += size;
}
void usb_skip(int size) {
    TEST_ASSERT(size >= 0 && (size_t) size <= packet_size - packet_pos);
    packet_pos += size;
}
void usb_rewind(int size) {
    TEST_ASSERT(size >= 0 && (size_t) size <= packet_pos);
    packet_pos -= size;
}
void usb_purge(void) { packet_pos = packet_size; }
char usb_getcart(void) { return cart; }
char usb_write(int datatype, const void *data, int size) {
    if (datatype == DATATYPE_TEXT) {
        TEST_ASSERT(size >= 0 && (size_t) size < sizeof(response));
        memcpy(response, data, size);
        response[size] = '\0';
    } else {
        ++raw_packets;
    }
    return 1;
}

FRESULT f_open(FIL *file, const TCHAR *path, BYTE mode) {
    ++opens;
    if (!existing && !(mode & FA_CREATE_ALWAYS)) return FR_NO_FILE;
    if (mode & FA_CREATE_ALWAYS) {
        existing = true;
        stored_size = 0;
    }
    memset(file, 0, sizeof(*file));
    file->obj.fs = &volume;
    file->obj.objsize = stored_size;
    return FR_OK;
}
FRESULT f_close(FIL *file) { ++closes; return FR_OK; }
FRESULT f_lseek(FIL *file, FSIZE_t offset) {
    ++seeks;
    if (seek_short && offset) --offset;
    file->fptr = offset;
    if (offset > stored_size) stored_size = offset; /* model potential growth */
    return FR_OK;
}
FRESULT f_write(FIL *file, const void *data, UINT size, UINT *written) {
    ++writes;
    TEST_ASSERT(file->fptr <= sizeof(contents) && size <= sizeof(contents) - file->fptr);
    memcpy(contents + file->fptr, data, size);
    file->fptr += size;
    if (file->fptr > stored_size) stored_size = file->fptr;
    *written = size;
    return FR_OK;
}
FRESULT f_read(FIL *file, void *data, UINT size, UINT *read) {
    *read = file->fptr >= stored_size ? 0 : MIN(size, stored_size - file->fptr);
    TEST_ASSERT(file->fptr + *read <= sizeof(contents));
    memcpy(data, contents + file->fptr, *read);
    file->fptr += *read;
    return FR_OK;
}
FRESULT f_unlink(const TCHAR *path) {
    ++unlinks;
    if (!strcmp(path, "/folder")) return (read_only_dir || tree_children) ? FR_DENIED : FR_OK;
    if (!strcmp(path, "/folder/game")) { --tree_children; return FR_OK; }
    existing = false;
    return FR_OK;
}
FRESULT f_rename(const TCHAR *old_path, const TCHAR *new_path) { ++renames; return FR_OK; }
FRESULT f_mkdir(const TCHAR *path) { return FR_OK; }
FRESULT f_stat(const TCHAR *path, FILINFO *info) {
    memset(info, 0, sizeof(*info));
    if (!strcmp(path, "/folder")) info->fattrib = AM_DIR | (read_only_dir ? AM_RDO : 0);
    else if (!existing) return FR_NO_FILE;
    else info->fsize = stored_size;
    return FR_OK;
}
FRESULT f_opendir(DIR *dir, const TCHAR *path) {
    ++dir_opens;
    tree_index = 0;
    return FR_OK;
}
FRESULT f_readdir(DIR *dir, FILINFO *info) {
    memset(info, 0, sizeof(*info));
    if (tree_index++ == 0 && tree_children) strcpy(info->fname, "game");
    return FR_OK;
}
FRESULT f_closedir(DIR *dir) { return FR_OK; }
FRESULT f_getfree(const TCHAR *path, DWORD *count, FATFS **fs) {
    *count = 10; *fs = &volume; return FR_OK;
}

static void reset(void) {
    memset(&menu, 0, sizeof(menu));
    memset(&volume, 0, sizeof(volume));
    volume.fs_type = FS_EXFAT;
    existing = true;
    read_only_dir = seek_short = false;
    tree_children = tree_index = 0;
    opens = writes = seeks = unlinks = renames = closes = dir_opens = raw_packets = 0;
    stored_size = 4;
    memset(contents, 0, sizeof(contents));
    memcpy(contents, "KEEP", 4);
    cart = CART_SC64;
}

static void command(const char *data, size_t size) {
    packet = (const unsigned char *) data;
    packet_size = size;
    packet_pos = 0;
    response[0] = '\0';
    polls = 0;
    usb_comm_poll(&menu);
    TEST_CHECK(packet_pos == packet_size);
    TEST_CHECK(polls == 1);
}
#define CMD(s) command(s, sizeof(s) - 1)
static void expect_result(const char *id, FRESULT result) {
    char expected[128];
    if (result == FR_OK) snprintf(expected, sizeof(expected), "%s:ok\n", id);
    else snprintf(expected, sizeof(expected), "%s:error:%d\n", id, (int) result);
    TEST_CHECK(strcmp(response, expected) == 0);
    TEST_MSG("expected %s, got %s", expected, response);
}
static void unchanged(void) {
    TEST_CHECK(stored_size == 4);
    TEST_CHECK(memcmp(contents, "KEEP", 4) == 0);
    TEST_CHECK(writes == 0 && unlinks == 0 && renames == 0);
}

static void test_stream_and_archive_lock(void) {
    reset();
    char path[] = "/tmp/n64-usb-lock-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT(fd >= 0);
    TEST_ASSERT(close(fd) == 0);
    FILE *stream = stream_file_open(path);
    TEST_ASSERT(stream != NULL);

    CMD("put-file:5 0 /game\0BAD"); expect_result("put-file:5", FR_LOCKED);
    CMD("delete /folder\0"); expect_result("delete", FR_LOCKED);
    CMD("rename /game\0/new\0"); expect_result("rename", FR_LOCKED);
    TEST_CHECK(opens == 0 && dir_opens == 0);
    unchanged();
    CMD("get-file 0 4 /game\0"); expect_result("get-file", FR_OK);
    TEST_CHECK(raw_packets == 1);
    stream_file_close(&stream);
    TEST_CHECK(unlink(path) == 0);
    menu.browser.archive = true;
    CMD("delete /game\0"); expect_result("delete", FR_LOCKED);
    unchanged();
    menu.browser.archive = false;
    CMD("put-file 4 /game\0!"); expect_result("put-file", FR_OK);
    TEST_CHECK(stored_size == 5 && memcmp(contents, "KEEP!", 5) == 0);
}

static void test_put_offsets(void) {
    reset();
    CMD("put-file -1 /game\0X"); expect_result("put-file", FR_INVALID_PARAMETER);
    CMD("put-file +1 /game\0X"); expect_result("put-file", FR_INVALID_PARAMETER);
    CMD("put-file 18446744073709551616 /game\0X"); expect_result("put-file", FR_INVALID_PARAMETER);
    CMD("put-file 18446744073709551615 /game\0X"); expect_result("put-file", FR_INVALID_PARAMETER);
    CMD("put-file 0\0/game\0X"); expect_result("put-file", FR_INVALID_PARAMETER);
    CMD("put-file 0 /game"); expect_result("put-file", FR_INVALID_PARAMETER);
    TEST_CHECK(opens == 0);
    unchanged();
    CMD("put-file 5 /game\0X"); expect_result("put-file", FR_INVALID_PARAMETER);
    TEST_CHECK(seeks == 0 && opens == 1 && closes == 1);
    unchanged();
    seek_short = true;
    CMD("put-file 4 /game\0X"); expect_result("put-file", FR_DENIED);
    unchanged();
    seek_short = false;
    CMD("put-file 2 /game\0XY"); expect_result("put-file", FR_OK);
    TEST_CHECK(memcmp(contents, "KEXY", 4) == 0);
    CMD("put-file 0 /game\0"); expect_result("put-file", FR_OK);
    TEST_CHECK(stored_size == 0);
}

static void test_fat32_limit(void) {
    reset();
    volume.fs_type = FS_FAT32;
    stored_size = UINT32_MAX;
    CMD("put-file 4294967295 /game\0X"); expect_result("put-file", FR_INVALID_PARAMETER);
    TEST_CHECK(seeks == 0 && writes == 0 && closes == 1);
    TEST_CHECK(stored_size == UINT32_MAX);
}

static void test_delete_paths(void) {
    reset();
    const char *paths[] = { "", "/", "///", "\\", "0:", "0:/", "0:\\", "/.", "/..",
                            "/folder/..", "/folder/.", "/folder/.. ", "/folder. ",
                            "/folder/   ", "/folder\x01/game", "/folder/..." };
    for (size_t i = 0; i < sizeof(paths)/sizeof(paths[0]); ++i) {
        char request[128];
        int len = snprintf(request, sizeof(request), "delete %s", paths[i]);
        command(request, (size_t) len + 1);
        expect_result("delete", FR_INVALID_PARAMETER);
        TEST_MSG("path: %s", paths[i]);
    }
    TEST_CHECK(unlinks == 0 && dir_opens == 0);
    unchanged();
    CMD("rename /game\0/\0"); expect_result("rename", FR_INVALID_PARAMETER);
    CMD("put-file 0 /folder/..\0BAD"); expect_result("put-file", FR_INVALID_PARAMETER);
    TEST_CHECK(opens == 0 && renames == 0);
    CMD("delete 0:/game\0"); expect_result("delete", FR_OK);
    TEST_CHECK(unlinks == 1 && menu.browser.reload);
    CMD("delete /Pok\xc3\xa9mon\0"); expect_result("delete", FR_OK);
    TEST_CHECK(unlinks == 2);
}

static void test_recursive_delete(void) {
    reset();
    read_only_dir = true;
    tree_children = 1;
    CMD("delete /folder\0"); expect_result("delete", FR_DENIED);
    TEST_CHECK(dir_opens == 0 && tree_children == 1);
    read_only_dir = false;
    CMD("delete /folder\0"); expect_result("delete", FR_OK);
    TEST_CHECK(dir_opens == 1 && tree_children == 0 && unlinks == 4);
}

static void check_disk_file(const char *path, const char *expected) {
    char data[16] = {0};
    FILE *f = fopen(path, "rb");
    TEST_ASSERT(f != NULL);
    size_t count = fread(data, 1, sizeof(data), f);
    TEST_CHECK(fclose(f) == 0);
    TEST_CHECK(count == strlen(expected) && memcmp(data, expected, count) == 0);
}

static void test_legacy_validation(void) {
    reset();
    char dir[] = "/tmp/n64-usb-test-XXXXXX";
    TEST_ASSERT(mkdtemp(dir) != NULL);
    char path[128];
    snprintf(path, sizeof(path), "%s/game", dir);
    FILE *f = fopen(path, "wb");
    TEST_ASSERT(f != NULL);
    TEST_ASSERT(fwrite("KEEP", 1, 4, f) == 4);
    TEST_ASSERT(fclose(f) == 0);
    menu.storage_prefix = dir;
    CMD("send-file game @4194305@X\0");
    TEST_CHECK(strstr(response, "too big") != NULL); check_disk_file(path, "KEEP");
    CMD("send-file game @-1@\0");
    TEST_CHECK(strstr(response, "length") != NULL); check_disk_file(path, "KEEP");
    CMD("send-file game @18446744073709551616@X\0");
    TEST_CHECK(strstr(response, "length") != NULL); check_disk_file(path, "KEEP");
    CMD("send-file game @3@X\0");
    TEST_CHECK(strstr(response, "Incomplete") != NULL); check_disk_file(path, "KEEP");
    CMD("send-file game @1@XX");
    TEST_CHECK(strstr(response, "Invalid token") != NULL); check_disk_file(path, "KEEP");
    CMD("send-file game @1\0X\0");
    TEST_CHECK(strstr(response, "length") != NULL); check_disk_file(path, "KEEP");
    FILE *stream = stream_file_open(path);
    TEST_ASSERT(stream != NULL);
    CMD("send-file game @1@X\0");
    TEST_CHECK(strstr(response, "busy") != NULL); check_disk_file(path, "KEEP");
    stream_file_close(&stream);
    CMD("send-file game @3@NEW\0");
    TEST_CHECK(response[0] == '\0'); check_disk_file(path, "NEW");
    cart = CART_64DRIVE;
    CMD("send-file game @2@OK\0");
    TEST_CHECK(response[0] == '\0'); check_disk_file(path, "OK");
    CMD("send-file game @0@\0");
    TEST_CHECK(response[0] == '\0'); check_disk_file(path, "");
    TEST_CHECK(unlink(path) == 0 && rmdir(dir) == 0);
}

TEST_LIST = {
    {"active stream and archive block mutations", test_stream_and_archive_lock},
    {"write offsets and malformed arguments", test_put_offsets},
    {"FAT32 boundary", test_fat32_limit},
    {"root aliases and ambiguous paths", test_delete_paths},
    {"recursive deletion and read-only directories", test_recursive_delete},
    {"legacy transfer validation preserves file", test_legacy_validation},
    {NULL, NULL}
};
