#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fatfs/ff.h>

static unsigned renames, fail_at, fail_restore, corrupt_rename_at;
static bool short_write, short_read;
static unsigned close_calls, fail_close_at;
static const char *corrupt_stage;
static unsigned corrupt_close_at;
static long corrupt_offset;

static int checked_close(FILE *file) {
    int result = fclose(file);
    ++close_calls;
    if (corrupt_stage && close_calls == corrupt_close_at) {
        FILE *corrupt = fopen(corrupt_stage, "rb+");
        assert(corrupt && fseek(corrupt, corrupt_offset, SEEK_SET) == 0);
        int value = fgetc(corrupt);
        assert(value != EOF && fseek(corrupt, corrupt_offset, SEEK_SET) == 0);
        assert(fputc(value ^ 0xff, corrupt) == (value ^ 0xff));
        assert(fclose(corrupt) == 0);
        corrupt_offset = 0;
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
    if (rename(old_path, new_path) != 0) return FR_DISK_ERR;
    if (renames == corrupt_rename_at) {
        FILE *file = fopen(new_path, "rb+");
        assert(file);
        int byte = fgetc(file);
        assert(byte != EOF && fseek(file, 0, SEEK_SET) == 0);
        assert(fputc(byte ^ 0xff, file) == (byte ^ 0xff) && fclose(file) == 0);
        corrupt_rename_at = 0;
    }
    return FR_OK;
}
static size_t checked_write(const void *ptr, size_t size, size_t count, FILE *file) {
    if (short_write && count) { short_write = false; return fwrite(ptr, size, count - 1, file); }
    return fwrite(ptr, size, count, file);
}
static size_t checked_read(void *ptr, size_t size, size_t count, FILE *file) {
    if (short_read && count) { short_read = false; return fread(ptr, size, count - 1, file); }
    return fread(ptr, size, count, file);
}

static DWORD free_clusters = 4096;
static bool free_space_error;
FRESULT f_getfree(const char *path, DWORD *clusters, FATFS **filesystem) {
    static FATFS fs = {.csize = 1, .n_fatent = 4098};
    (void)path;
    if (free_space_error) return FR_DISK_ERR;
    *clusters = free_clusters; *filesystem = &fs;
    return FR_OK;
}
char *strip_fs_prefix(char *path) { return path; }

#define fclose checked_close
#define fwrite checked_write
#define fread checked_read
#include "../src/menu/save_converter.c"
#undef fclose
#undef fwrite
#undef fread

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

// Independently check every byte of the libretro container, including the
// Controller Pak filesystem invariants, not just the generated file length.
static void expect_retroarch(const char *path, const uint8_t *native, size_t native_size,
    size_t payload_offset, unsigned swap) {
    static uint8_t data[296960];
    FILE *stream = fopen(path, "rb");
    assert(stream && fread(data, 1, sizeof(data), stream) == sizeof(data));
    assert(fgetc(stream) == EOF && !ferror(stream) && fclose(stream) == 0);
    for (size_t i = 0; i < sizeof(data); i++) {
        if (i >= 0x800 && i < 0x20800) continue;
        assert(data[i] == (i >= payload_offset && i - payload_offset < native_size ?
            native[(i - payload_offset) ^ swap] : 0xff));
    }
    for (size_t port = 0; port < 4; port++) {
        const uint8_t *pak = data + 0x800 + port * 0x8000;
        const uint8_t *id = pak + 32;
        assert(id[24] == 0 && id[25] == 1 && id[26] == 1 && id[27] == 0);
        unsigned checksum = 0;
        unsigned inverse = 0;
        for (size_t n = 0; n < 28; n += 2) {
            unsigned word = ((unsigned)id[n] << 8) | id[n + 1];
            checksum += word;
            inverse += word ^ 0xffff;
        }
        assert((checksum & 0xffff) == (((unsigned)id[28] << 8) | id[29]));
        assert((inverse & 0xffff) == (((unsigned)id[30] << 8) | id[31]));
        assert(!memcmp(id, pak + 96, 32) && !memcmp(id, pak + 128, 32) &&
            !memcmp(id, pak + 192, 32));
        for (size_t i = 0; i < 256; i++) {
            size_t block = i / 32;
            if (block != 1 && block != 3 && block != 4 && block != 6) assert(pak[i] == 0);
        }
        assert(!memcmp(pak + 256, pak + 512, 256));
        unsigned inode_sum = 0;
        for (size_t i = 10; i < 256; i += 2) {
            assert(pak[256+i] == 0 && pak[256+i+1] == 3);
            inode_sum += pak[256+i+1];
        }
        assert(pak[257] == (inode_sum & 0xff));
        for (size_t i = 0; i < 10; i++) if (i != 1) assert(pak[256+i] == 0);
        for (size_t i = 768; i < 0x8000; i++) assert(pak[i] == 0);
        if (port) assert(memcmp(id, data + 0x800 + 32, 24) != 0);
    }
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
    assert(save_converter_restore(backup, sizeof(data)) == SAVE_CONVERT_OK);
    char *failed = sidecar(file, ".scfailed");
    assert(failed && unlink(failed) == 0);
    free(failed);
    assert(!save_converter_recovery_pending(file));
    expect_file(backup, data, sizeof(data));
    assert(unlink(backup) == 0);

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
    assert(save_converter_find_import(file, file, 512, SAVE_EXPORT_EEPROM_4K, &actual, &source) == SAVE_CONVERT_MISSING);
    write_file(eep, data, sizeof(data));
    assert(save_converter_find_import(file, file, 512, SAVE_EXPORT_EEPROM_4K, &actual, &source) == SAVE_CONVERT_READY);
    assert(actual == sizeof(data) && strcmp(source, eep) == 0);
    free(source);
    assert(save_converter_find_import(nested, file, 512, SAVE_EXPORT_EEPROM_4K, &actual, &source) == SAVE_CONVERT_READY);
    assert(strcmp(source, eep) == 0);
    free(source);
    write_file(sra, data, 512);
    assert(save_converter_find_import(file, file, 512, SAVE_EXPORT_EEPROM_4K, &actual, &source) == SAVE_CONVERT_AMBIGUOUS);
    assert(source == NULL && unlink(sra) == 0);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_KEEP, true, SAVE_EXPORT_EEPROM_4K) == SAVE_CONVERT_CONFLICT);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_KEEP, false, SAVE_EXPORT_EEPROM_4K) == SAVE_CONVERT_OK);
    expect_file(file, data, 512);
    expect_file(eep, data, sizeof(data));
    assert(save_converter_find_import(file, file, 512, SAVE_EXPORT_EEPROM_4K, &actual, &source) == SAVE_CONVERT_CONFLICT);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_SWAP_BYTES, false, SAVE_EXPORT_EEPROM_4K) == SAVE_CONVERT_CONFLICT);
    assert(save_converter_install(eep, file, sizeof(data), 512, SAVE_ORDER_SWAP_BYTES, true, SAVE_EXPORT_EEPROM_4K) == SAVE_CONVERT_OK);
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
    expect_file(backup, data, 512);
    assert(unlink(backup) == 0 && unlink(previous) == 0 && unlink(file) == 0 && unlink(eep) == 0);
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
    expect_file(longbackup, data, sizeof(data));
    assert(unlink(longbackup) == 0 && unlink(longpath) == 0 && unlink(longprevious) == 0 && unlink(longcopy) == 0);
    free(longbackup); free(longstage); free(longprevious); free(longcopy);
    // Emulator export compatibility matrix. No save-type substitution,
    // arbitrary byte order or trimming is allowed in a named target preset.
    char gopher_dir[512], mupen_dir[512];
    snprintf(gopher_dir, sizeof(gopher_dir), "%s/export-gopher64", root);
    snprintf(mupen_dir, sizeof(mupen_dir), "%s/export-mupen64plus", root);
    assert(mkdir(gopher_dir, 0700) == 0 && mkdir(mupen_dir, 0700) == 0);
    static uint8_t native[131072], expected[131072];
    for (size_t i = 0; i < sizeof(native); i++) native[i] = (uint8_t)(i * 17 + i / 251);
    const size_t sizes[] = {512, 2048, 32768, 98304, 131072, 131072};
    const char *exts[] = {".eep", ".eep", ".sra", ".sra", ".sra", ".fla"};
    for (unsigned type = 0; type < SAVE_EXPORT_TYPE_COUNT; type++) {
        write_file(file, native, sizes[type]);
        for (unsigned profile = 0; profile < SAVE_EXPORT_RETROARCH_LE; profile++) {
            save_export_plan_t plan;
            bool supported = profile != SAVE_EXPORT_MUPEN64PLUS_LE ||
                (type != SAVE_EXPORT_SRAM_BANKED && type != SAVE_EXPORT_SRAM_1M);
            assert(save_converter_export_plan(type, profile, &plan) == supported);
            if (!supported) {
                assert(save_converter_export(file, sizes[type], type, profile) == SAVE_CONVERT_UNSUPPORTED);
                continue;
            }
            size_t output_size = type == SAVE_EXPORT_EEPROM_4K ? 2048 : sizes[type];
            unsigned order = profile == SAVE_EXPORT_MUPEN64PLUS_LE && type >= SAVE_EXPORT_SRAM_256K ? 3 : 0;
            assert(plan.source_size == sizes[type] && plan.output_size == output_size);
            assert(plan.order == order && strcmp(plan.extension, exts[type]) == 0);
            char *exported = save_converter_export_path(file, type, profile);
            char expected_path[640];
            snprintf(expected_path, sizeof(expected_path), "%s/game%s",
                profile == SAVE_EXPORT_GOPHER64 ? gopher_dir : mupen_dir, exts[type]);
            assert(exported && strcmp(exported, expected_path) == 0);
            for (size_t i = 0; i < sizes[type]; i++) expected[i] = native[i ^ order];
            memset(expected + sizes[type], 0xff, output_size - sizes[type]);
            assert(save_converter_export(file, sizes[type] - 1, type, profile) == SAVE_CONVERT_UNSUPPORTED);
            assert(access(exported, F_OK) != 0);
            assert(save_converter_export(file, sizes[type], type, profile) == SAVE_CONVERT_OK);
            expect_file(exported, expected, output_size);
            expect_file(file, native, sizes[type]);
            assert(save_converter_export(file, sizes[type], type, profile) == SAVE_CONVERT_CONFLICT);
            expect_file(exported, expected, output_size);
            assert(unlink(exported) == 0);
            free(exported);
        }
    }
    assert(save_converter_export_path(copy, SAVE_EXPORT_EEPROM_4K, SAVE_EXPORT_GOPHER64) == NULL);
    assert(save_converter_export_path(eep, SAVE_EXPORT_EEPROM_4K, SAVE_EXPORT_GOPHER64) == NULL);
    assert(!save_converter_export_plan(SAVE_EXPORT_TYPE_COUNT, SAVE_EXPORT_GOPHER64, NULL));
    // Read-back corruption of an export must leave neither output nor stage.
    write_file(file, native, 512);
    char *exported = save_converter_export_path(file, SAVE_EXPORT_EEPROM_4K, SAVE_EXPORT_GOPHER64);
    char *export_stage = sidecar(exported, STAGING_SUFFIX);
    assert(exported && export_stage);
    corrupt_stage = export_stage; corrupt_close_at = 2; close_calls = 0;
    assert(save_converter_export(file, 512, SAVE_EXPORT_EEPROM_4K, SAVE_EXPORT_GOPHER64) == SAVE_CONVERT_VERIFY_ERROR);
    expect_file(file, native, 512);
    assert(access(exported, F_OK) != 0 && access(export_stage, F_OK) != 0);
    free(exported); free(export_stage);
    assert(unlink(file) == 0);
    // Long output names preserve the ROM stem, including the 255-unit limit.
    write_file(longpath, native, 32768);
    exported = save_converter_export_path(longpath, SAVE_EXPORT_SRAM_256K, SAVE_EXPORT_GOPHER64);
    assert(exported && filename_units(basename_of(exported)) == 255);
    export_stage = sidecar(exported, STAGING_SUFFIX);
    assert(export_stage && ends_with(export_stage, ".sct"));
    assert(save_converter_export(longpath, 32768, SAVE_EXPORT_SRAM_256K, SAVE_EXPORT_GOPHER64) == SAVE_CONVERT_OK);
    expect_file(exported, native, 32768);
    expect_file(longpath, native, 32768);
    assert(access(export_stage, F_OK) != 0);
    assert(unlink(exported) == 0 && unlink(longpath) == 0);
    free(exported); free(export_stage);
    // RetroArch Mupen64Plus-Next and ParaLLEl N64 share this exact .srm
    // layout on little-endian hosts. Banked and 1 Mbit SRAM cannot fit.
    char retro_dir[512];
    snprintf(retro_dir, sizeof(retro_dir), "%s/export-retroarch", root);
    assert(mkdir(retro_dir, 0700) == 0);
    const size_t offsets[] = {0, 0, 0x20800, 0, 0, 0x28800};
    for (unsigned type = 0; type < SAVE_EXPORT_TYPE_COUNT; type++) {
        write_file(file, native, sizes[type]);
        save_export_plan_t plan;
        bool supported = type != SAVE_EXPORT_SRAM_BANKED && type != SAVE_EXPORT_SRAM_1M;
        assert(save_converter_export_plan(type, SAVE_EXPORT_RETROARCH_LE, &plan) == supported);
        if (!supported) {
            assert(save_converter_export(file, sizes[type], type, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_UNSUPPORTED);
            continue;
        }
        assert(plan.source_size == sizes[type] && plan.output_size == 296960);
        assert(plan.order == (type >= SAVE_EXPORT_SRAM_256K ? SAVE_ORDER_REVERSE_WORD : SAVE_ORDER_KEEP));
        exported = save_converter_export_path(file, type, SAVE_EXPORT_RETROARCH_LE);
        char retro_expected[640];
        snprintf(retro_expected, sizeof(retro_expected), "%s/game.srm", retro_dir);
        assert(exported && !strcmp(exported, retro_expected));
        assert(save_converter_export(file, sizes[type] - 1, type, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_UNSUPPORTED);
        assert(access(exported, F_OK) != 0);
        assert(save_converter_export(file, sizes[type], type, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_OK);
        expect_retroarch(exported, native, sizes[type], offsets[type], plan.order);
        expect_file(file, native, sizes[type]);
        assert(save_converter_export(file, sizes[type], type, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_CONFLICT);
        expect_retroarch(exported, native, sizes[type], offsets[type], plan.order);
        assert(unlink(exported) == 0);
        free(exported);
    }
    // Verification must cover the entire container, not just the selected
    // region. Corrupt EEPROM, a Pak, the SRAM payload and unused FlashRAM.
    write_file(file, native, 32768);
    exported = save_converter_export_path(file, SAVE_EXPORT_SRAM_256K, SAVE_EXPORT_RETROARCH_LE);
    export_stage = sidecar(exported, STAGING_SUFFIX);
    const long faults[] = {0, 0x800 + 32, 0x20800, 0x28800, 296959};
    for (size_t i = 0; i < sizeof(faults) / sizeof(faults[0]); i++) {
        corrupt_stage = export_stage; corrupt_offset = faults[i]; corrupt_close_at = 2; close_calls = 0;
        assert(save_converter_export(file, 32768, SAVE_EXPORT_SRAM_256K, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_VERIFY_ERROR);
        assert(access(exported, F_OK) != 0 && access(export_stage, F_OK) != 0);
        expect_file(file, native, 32768);
    }
    write_file(export_stage, native, 512);
    assert(save_converter_export(file, 32768, SAVE_EXPORT_SRAM_256K, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_CONFLICT);
    expect_file(export_stage, native, 512);
    assert(unlink(export_stage) == 0);
    free(exported); free(export_stage);
    // Recognizable RZIP compressed content must not be exported as raw RAM,
    // even when it happens to be the exact size of a valid EEPROM.
    uint8_t compressed[512] = {'#','R','Z','I','P','v',1,'#'};
    write_file(file, compressed, sizeof(compressed));
    assert(save_converter_export(file, 512, SAVE_EXPORT_EEPROM_4K, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_UNSUPPORTED);
    expect_file(file, compressed, sizeof(compressed));
    assert(unlink(file) == 0);
    write_file(longpath, native, 32768);
    exported = save_converter_export_path(longpath, SAVE_EXPORT_SRAM_256K, SAVE_EXPORT_RETROARCH_LE);
    assert(exported && filename_units(basename_of(exported)) == 255);
    export_stage = sidecar(exported, STAGING_SUFFIX);
    assert(export_stage && ends_with(export_stage, ".sct"));
    assert(save_converter_export(longpath, 32768, SAVE_EXPORT_SRAM_256K, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_OK);
    expect_retroarch(exported, native, 32768, 0x20800, SAVE_ORDER_REVERSE_WORD);
    expect_file(longpath, native, 32768);
    assert(access(export_stage, F_OK) != 0);
    assert(unlink(exported) == 0 && unlink(longpath) == 0);
    free(exported); free(export_stage);
    // Merge an existing, validated .srm. Make the non-selected regions
    // nonblank, including Pak data and the EEPROM tail, and compare every byte.
    char merge_dir[512], template_path[512];
    snprintf(merge_dir, sizeof(merge_dir), "%s/export-retroarch-merged", root);
    snprintf(template_path, sizeof(template_path), "%s/game.srm", root);
    assert(mkdir(merge_dir, 0700) == 0);
    write_file(file, native, 512);
    assert(save_converter_export(file, 512, SAVE_EXPORT_EEPROM_4K, SAVE_EXPORT_RETROARCH_LE) == SAVE_CONVERT_OK);
    exported = save_converter_export_path(file, SAVE_EXPORT_EEPROM_4K, SAVE_EXPORT_RETROARCH_LE);
    static uint8_t template_data[296960], merged_expected[296960];
    FILE *template_file = fopen(exported, "rb");
    assert(template_file && fread(template_data, 1, sizeof(template_data), template_file) == sizeof(template_data));
    assert(fclose(template_file) == 0 && unlink(exported) == 0);
    free(exported);
    template_data[0x800 + 0x600] = 0x42; // existing Pak data
    template_data[0x700] = 0x12; // unused EEPROM tail
    template_data[0x20803] = 0x37; // SRAM
    template_data[0x2880a] = 0x81; // FlashRAM
    write_file(template_path, template_data, sizeof(template_data));
    uint32_t crc;
    assert(save_converter_merge_validate(file, &crc) == SAVE_CONVERT_OK);
    for (unsigned type = 0; type < SAVE_EXPORT_TYPE_COUNT; type++) {
        if (type == SAVE_EXPORT_SRAM_BANKED || type == SAVE_EXPORT_SRAM_1M) continue;
        write_file(file, native, sizes[type]);
        memcpy(merged_expected, template_data, sizeof(merged_expected));
        for (size_t i = 0; i < sizes[type]; i++)
            merged_expected[offsets[type]+i] = native[i ^ (type >= SAVE_EXPORT_SRAM_256K ? 3u : 0u)];
        exported = save_converter_export_path(file, type, SAVE_EXPORT_RETROARCH_MERGE_LE);
        assert(exported && save_converter_export(file, sizes[type], type, SAVE_EXPORT_RETROARCH_MERGE_LE) == SAVE_CONVERT_OK);
        expect_file(exported, merged_expected, sizeof(merged_expected));
        expect_file(file, native, sizes[type]);
        expect_file(template_path, template_data, sizeof(template_data));
        assert(save_converter_export(file, sizes[type], type, SAVE_EXPORT_RETROARCH_MERGE_LE) == SAVE_CONVERT_CONFLICT);
        assert(unlink(exported) == 0);
        free(exported);
    }
    write_file(template_path, template_data, 512);
    assert(save_converter_merge_validate(file, &crc) != SAVE_CONVERT_OK);
    memset(template_data + 0x800, 0, 256);
    write_file(template_path, template_data, sizeof(template_data));
    assert(save_converter_merge_validate(file, &crc) == SAVE_CONVERT_UNSUPPORTED);
    assert(unlink(template_path) == 0 && rmdir(merge_dir) == 0);

    // Free space errors, short writes/reads and data changes are fail-closed.
    write_file(file, native, 512);
    free_clusters = 1;
    assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_NO_SPACE);
    free_clusters = 4096; free_space_error = true;
    assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_IO_ERROR);
    free_space_error = false;
    short_write = true;
    assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_IO_ERROR);
    short_read = true;
    assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_IO_ERROR);
    expect_file(file, native, 512);
    assert(access(copy, F_OK) != 0 && access(copy_stage, F_OK) != 0);
    close_calls = 0; corrupt_stage = file; corrupt_close_at = 4;
    assert(save_converter_copy(file, 512, 2048, SAVE_ORDER_KEEP) == SAVE_CONVERT_CHANGED);
    assert(access(copy, F_OK) != 0 && access(copy_stage, F_OK) != 0);
    write_file(file, data, sizeof(data));
    // A fault during the final publication causes verified rollback.
    renames = 0; corrupt_rename_at = 2;
    assert(save_converter_replace(file, sizeof(data), 512) == SAVE_CONVERT_VERIFY_ERROR);
    expect_file(file, data, sizeof(data));
    assert(!save_converter_recovery_pending(file));
    // If rollback cannot quarantine the corrupted output, the journal
    // prevents the existing canonical path from being booted.
    renames = 0; corrupt_rename_at = 2; fail_at = 3;
    assert(save_converter_replace(file, sizeof(data), 512) == SAVE_CONVERT_RECOVERY);
    assert(save_converter_recovery_pending(file));
    expect_file(backup, data, sizeof(data));
    fail_at = 0;
    assert(save_converter_restore(backup, sizeof(data)) == SAVE_CONVERT_OK);
    expect_file(file, data, sizeof(data));
    expect_file(backup, data, sizeof(data));
    assert(!save_converter_recovery_pending(file));
    assert(unlink(backup) == 0 && unlink(previous) == 0 && unlink(file) == 0);
    // Orphan temporary files and journal markers block even if a .sav exists.
    write_file(stage, native, 512);
    assert(save_converter_recovery_pending(file));
    assert(unlink(stage) == 0);
    char *journal = sidecar(file, JOURNAL_SUFFIX);
    assert(journal);
    write_file(file, native, 512);
    write_file(journal, native, 1);
    assert(save_converter_recovery_pending(file));
    assert(save_converter_probe(file, 512, &actual) == SAVE_CONVERT_RECOVERY);
    assert(unlink(journal) == 0); free(journal);
    // RZIP magic in an exact native-size file must also block direct loading.
    write_file(file, compressed, sizeof(compressed));
    assert(save_converter_validate_native(file, 512) == SAVE_CONVERT_UNSUPPORTED);
    assert(save_converter_probe(file, 512, &actual) == SAVE_CONVERT_UNSUPPORTED);
    assert(unlink(file) == 0);
    write_file(sra, native, 512);
    assert(save_converter_find_import(file, file, 512, SAVE_EXPORT_EEPROM_4K, &actual, &source) == SAVE_CONVERT_UNSUPPORTED);
    assert(unlink(sra) == 0);
    write_file(template_path, native, 512);
    assert(save_converter_find_import(file, file, 512, SAVE_EXPORT_EEPROM_4K, &actual, &source) == SAVE_CONVERT_UNSUPPORTED);
    assert(unlink(template_path) == 0);
    write_file(file, (const uint8_t *)"123456789", 9);
    assert(save_converter_fingerprint(file, 9, &crc) == SAVE_CONVERT_OK && crc == 0xcbf43926u);
    assert(unlink(file) == 0);
    assert(rmdir(retro_dir) == 0 && rmdir(gopher_dir) == 0 && rmdir(mupen_dir) == 0);
    assert(rmdir(root) == 0);
    puts("Save converter tests passed");
}
