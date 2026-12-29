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
static const char *corrupt_stage;
static unsigned corrupt_close_at;

static int checked_close(FILE *file) {
    int result = fclose(file);
    ++close_calls;
    if (corrupt_stage && close_calls == corrupt_close_at) {
        FILE *corrupt = fopen(corrupt_stage, "rb+");
        assert(corrupt && fputc(0x5a, corrupt) == 0x5a);
        assert(fclose(corrupt) == 0);
        corrupt_stage = NULL;
    }
    if (close_calls == fail_close_at) {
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
    // A correct-length but corrupted staged write must never be published.
    close_calls = 0;
    corrupt_stage = copy_stage;
    corrupt_close_at = 2;
    assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_VERIFY_ERROR);
    assert(access(copy, F_OK) != 0 && access(copy_stage, F_OK) != 0);
    expect_file(file, data, 512);
    assert(unlink(file) == 0);

    char eep[256], sra[256], previous[256], folder[256], nested[512];
    snprintf(eep, sizeof(eep), "%s/game.eep", root);
    snprintf(sra, sizeof(sra), "%s/game.sra", root);
    snprintf(previous, sizeof(previous), "%s/game.sav.scprev", root);
    snprintf(folder, sizeof(folder), "%s/saves", root);
    snprintf(nested, sizeof(nested), "%s/game.sav", folder);
    assert(mkdir(folder, 0700) == 0);
    char *source = NULL;
    assert(save_converter_find_import(file, file, 512, &actual, &source) == SAVE_CONVERT_MISSING);
    write_file(eep, data, sizeof(data));
    assert(save_converter_find_import(file, file, 512, &actual, &source) == SAVE_CONVERT_READY);
    assert(actual == sizeof(data) && strcmp(source, eep) == 0);
    free(source);
    assert(save_converter_find_import(nested, file, 512, &actual, &source) == SAVE_CONVERT_READY);
    assert(strcmp(source, eep) == 0);
    free(source);
    write_file(sra, data, 512);
    assert(save_converter_find_import(file, file, 512, &actual, &source) == SAVE_CONVERT_AMBIGUOUS);
    assert(source == NULL && unlink(sra) == 0);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_KEEP, true) == SAVE_CONVERT_CONFLICT);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_KEEP, false) == SAVE_CONVERT_OK);
    expect_file(file, data, 512);
    expect_file(eep, data, sizeof(data));
    assert(save_converter_find_import(file, file, 512, &actual, &source) == SAVE_CONVERT_CONFLICT);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_SWAP_BYTES, false) == SAVE_CONVERT_CONFLICT);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_SWAP_BYTES, true) == SAVE_CONVERT_OK);
    for (size_t i = 0; i < 512; i++) converted[i] = data[i ^ 1];
    expect_file(file, converted, 512);
    expect_file(backup, data, 512);
    expect_file(eep, data, sizeof(data));
    char *canonical = save_converter_install_path(eep);
    assert(canonical && strcmp(canonical, file) == 0);
    free(canonical);
    canonical = save_converter_install_path(copy);
    assert(canonical && strcmp(canonical, file) == 0);
    free(canonical);
    renames = 0; fail_at = 2;
    assert(save_converter_restore(backup, 512) == SAVE_CONVERT_IO_ERROR);
    expect_file(file, converted, 512);
    expect_file(backup, data, 512);
    fail_at = 0;
    assert(save_converter_restore(backup, 512) == SAVE_CONVERT_OK);
    expect_file(file, data, 512);
    expect_file(previous, converted, 512);
    assert(access(backup, F_OK) != 0);
    assert(unlink(previous) == 0 && unlink(file) == 0 && unlink(eep) == 0);
    assert(rmdir(folder) == 0);

    // Maximum-length FAT names retain their entire stem in reversible sidecars.
    char name[256], longpath[512];
    memset(name, 'n', 251);
    memcpy(name + 251, ".sav", 5);
    snprintf(longpath, sizeof(longpath), "%s/%s", root, name);
    char *longbackup = sidecar(longpath, SAVE_CONVERTER_BACKUP_SUFFIX);
    char *longstage = sidecar(longpath, STAGING_SUFFIX);
    char *longprevious = sidecar(longpath, ".scprev");
    char *longcopy = save_converter_copy_path(longpath);
    assert(longbackup && longstage && longprevious && longcopy);
    assert(ends_with(longbackup, ".scb") && ends_with(longstage, ".sct"));
    assert(filename_units(basename_of(longcopy)) <= 255);
    assert(save_converter_install_path(longcopy) == NULL);
    canonical = save_converter_backup_destination(longbackup);
    assert(canonical && strcmp(canonical, longpath) == 0);
    free(canonical);
    write_file(longpath, data, sizeof(data));
    assert(save_converter_copy(longpath, sizeof(data), 512, SAVE_ORDER_KEEP) == SAVE_CONVERT_OK);
    expect_file(longcopy, data, 512);
    assert(save_converter_replace(longpath, sizeof(data), 512) == SAVE_CONVERT_OK);
    expect_file(longbackup, data, sizeof(data));
    assert(access(longstage, F_OK) != 0);
    assert(save_converter_restore(longbackup, sizeof(data)) == SAVE_CONVERT_OK);
    expect_file(longpath, data, sizeof(data));
    expect_file(longprevious, data, 512);
    assert(unlink(longpath) == 0 && unlink(longprevious) == 0 && unlink(longcopy) == 0);
    free(longbackup); free(longstage); free(longprevious); free(longcopy);
    assert(rmdir(root) == 0);
    puts("Save converter tests passed");
}
