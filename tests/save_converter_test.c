#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fatfs/ff.h>

static unsigned renames, fail_at, fail_restore;
static unsigned close_calls, fail_close_at;

static int checked_close(FILE *file) {
    int result = fclose(file);
    if (++close_calls == fail_close_at) {
        fail_close_at = 0;
        return EOF;
    }
    return result;
}

FRESULT f_rename(const char *old_path, const char *new_path) {
    struct stat st;
    if (++renames == fail_at || renames == fail_restore) return FR_DISK_ERR;
    if (stat(new_path, &st) == 0 || errno != ENOENT) return FR_DISK_ERR;
    return rename(old_path, new_path) == 0 ? FR_OK : FR_DISK_ERR;
}

char *strip_fs_prefix(char *path) { return path; }

#define fclose checked_close
#include "../src/menu/save_converter.c"
#undef fclose

static void write_file(const char *path, const uint8_t *data, size_t count) {
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(data, 1, count, file) == count);
    assert(fclose(file) == 0);
}

static void expect_file(const char *path, const uint8_t *data, size_t count) {
    FILE *file = fopen(path, "rb");
    assert(file);
    for (size_t i = 0; i < count; i++) assert(fgetc(file) == data[i]);
    assert(fgetc(file) == EOF && !ferror(file));
    assert(fclose(file) == 0);
}

int main(void) {
    char root[] = "/tmp/n64-save-convert-XXXXXX";
    assert(mkdtemp(root));
    char file[256], copy[256], backup[256], stage[256], copy_stage[256];
    assert(snprintf(file, sizeof(file), "%s/game.sav", root) > 0);
    assert(snprintf(copy, sizeof(copy), "%s/game.sav.converted.sav", root) > 0);
    assert(snprintf(backup, sizeof(backup), "%s/game.sav.scbak", root) > 0);
    assert(snprintf(stage, sizeof(stage), "%s/game.sav.sctmp", root) > 0);
    assert(snprintf(copy_stage, sizeof(copy_stage), "%s/game.sav.converted.sav.sctmp", root) > 0);
    uint8_t data[8192], converted[8192];
    for (size_t i = 0; i < 512; i++) data[i] = (uint8_t)i;
    memset(data + 512, 0xff, sizeof(data) - 512);
    write_file(file, data, sizeof(data));
    size_t actual = 0;
    assert(save_converter_probe(file, 512, &actual) == SAVE_CONVERT_READY);
    assert(actual == sizeof(data));

    // Byte order permutations, size trimming and non-destructive output.
    for (unsigned order = 0; order <= 3; order++) {
        for (size_t i = 0; i < 512; i++) converted[i] = data[i ^ order];
        assert(save_converter_copy(file, sizeof(data), 512, order) == SAVE_CONVERT_OK);
        expect_file(copy, converted, 512);
        expect_file(file, data, sizeof(data));
        assert(save_converter_copy(file, sizeof(data), 512, order) == SAVE_CONVERT_CONFLICT);
        expect_file(copy, converted, 512);
        assert(unlink(copy) == 0);
    }
    write_file(copy_stage, data, 512);
    assert(save_converter_copy(file, sizeof(data), 512, SAVE_ORDER_KEEP) == SAVE_CONVERT_CONFLICT);
    expect_file(copy_stage, data, 512);
    assert(unlink(copy_stage) == 0);

    data[sizeof(data)-1] = 0x23;
    write_file(file, data, sizeof(data));
    assert(save_converter_probe(file, 512, &actual) == SAVE_CONVERT_UNSUPPORTED);
    assert(save_converter_replace(file, sizeof(data), 512) == SAVE_CONVERT_UNSUPPORTED);
    assert(access(backup, F_OK) != 0 && access(stage, F_OK) != 0);
    assert(save_converter_copy(file, sizeof(data), 512, SAVE_ORDER_KEEP) == SAVE_CONVERT_UNSUPPORTED);
    assert(access(copy, F_OK) != 0 && access(copy_stage, F_OK) != 0);
    expect_file(file, data, sizeof(data));
    memset(data + 512, 0, sizeof(data) - 512);
    write_file(file, data, sizeof(data));
    assert(save_converter_probe(file, 512, &actual) == SAVE_CONVERT_READY);
    assert(save_converter_replace(file, 4096, 512) == SAVE_CONVERT_IO_ERROR);
    expect_file(file, data, sizeof(data));
    assert(save_converter_replace(file, sizeof(data), 512) == SAVE_CONVERT_OK);
    expect_file(file, data, 512);
    expect_file(backup, data, sizeof(data));
    assert(access(stage, F_OK) != 0);
    assert(save_converter_probe(file, 512, &actual) == SAVE_CONVERT_OK);
    assert(!save_converter_recovery_pending(file));
    // A backup prevents any later second replacement.
    write_file(file, data, sizeof(data));
    assert(save_converter_replace(file, sizeof(data), 512) == SAVE_CONVERT_CONFLICT);
    expect_file(backup, data, sizeof(data));
    assert(unlink(backup) == 0);

    // Publication failure restores the original; double failure keeps recovery.
    renames = 0; fail_at = 2;
    assert(save_converter_replace(file, sizeof(data), 512) == SAVE_CONVERT_IO_ERROR);
    expect_file(file, data, sizeof(data));
    assert(access(backup, F_OK) != 0);
    renames = 0; fail_at = 2; fail_restore = 3;
    assert(save_converter_replace(file, sizeof(data), 512) == SAVE_CONVERT_RECOVERY);
    assert(save_converter_recovery_pending(file));
    assert(save_converter_probe(file, 512, &actual) == SAVE_CONVERT_RECOVERY);
    expect_file(backup, data, sizeof(data));
    fail_at = fail_restore = 0;
    assert(f_rename(backup, file) == FR_OK);
    assert(!save_converter_recovery_pending(file));

    // A short source may only be expanded explicitly, using erased 0xff bytes.
    write_file(file, data, 512);
    assert(save_converter_probe(file, 2048, &actual) == SAVE_CONVERT_UNSUPPORTED);
    memcpy(converted, data, 512);
    memset(converted + 512, 0xff, 2048 - 512);
    for (unsigned failure = 1; failure <= 2; failure++) {
        close_calls = 0;
        fail_close_at = failure;
        assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_IO_ERROR);
        assert(access(copy, F_OK) != 0 && access(copy_stage, F_OK) != 0);
        expect_file(file, data, 512);
    }
    assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_OK);
    expect_file(copy, converted, 2048);
    expect_file(file, data, 512);
    assert(unlink(copy) == 0);
    assert(save_converter_copy(file, 1024, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_IO_ERROR);
    assert(save_converter_copy(file, 512, 1024, SAVE_ORDER_KEEP) == SAVE_CONVERT_UNSUPPORTED);
    assert(save_converter_copy(file, 512, 2048, (save_convert_order_t)4) == SAVE_CONVERT_UNSUPPORTED);
    assert(unlink(file) == 0);
    assert(rmdir(root) == 0);
    puts("Save converter tests passed");
}
