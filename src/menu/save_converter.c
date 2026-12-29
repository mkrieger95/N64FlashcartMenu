#include "save_converter.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fatfs/ff.h>
#include "utils/fs.h"

#define STAGING_SUFFIX ".sctmp"
#define CHUNK_SIZE 4096u

bool save_converter_source_size(size_t size) {
    return size >= 512 && size <= SAVE_CONVERTER_MAX_SIZE && size % 512 == 0;
}

bool save_converter_target_size(size_t size) {
    return size == 512 || size == 2048 || size == 32768 ||
           size == 98304 || size == 131072;
}

static const char *basename_of(const char *path) {
    const char *name = strrchr(path, '/');
    return name ? name + 1 : path;
}

static bool ends_with(const char *path, const char *suffix) {
    size_t n = strlen(path), m = strlen(suffix);
    return n >= m && strcasecmp(path + n - m, suffix) == 0;
}

// FatFs limits filenames to 255 UTF-16 units, not UTF-8 bytes.
static size_t filename_units(const char *name) {
    size_t units = 0;
    const unsigned char *p = (const unsigned char *)name;
    while (*p) {
        if (*p < 0x80) units++;
        else if (*p >= 0xc2 && *p <= 0xf4) {
            unsigned count = *p < 0xe0 ? 1 : *p < 0xf0 ? 2 : 3;
            units += count == 3 ? 2 : 1;
            unsigned char lead = *p;
            for (unsigned i = 0; i < count; i++) {
                p++;
                if ((*p & 0xc0) != 0x80 ||
                    (i == 0 && ((lead == 0xe0 && *p < 0xa0) ||
                    (lead == 0xed && *p >= 0xa0) || (lead == 0xf0 && *p < 0x90) ||
                    (lead == 0xf4 && *p >= 0x90)))) return SIZE_MAX;
            }
        } else return SIZE_MAX;
        p++;
    }
    return units;
}

static char *with_suffix(const char *path, size_t prefix, const char *suffix) {
    size_t extra = strlen(suffix);
    if (prefix > SIZE_MAX - extra - 1) return NULL;
    char *out = malloc(prefix + extra + 1);
    if (out) {
        memcpy(out, path, prefix);
        memcpy(out + prefix, suffix, extra + 1);
    }
    return out;
}

static char *replace_extension(const char *path, const char *suffix) {
    const char *extension = strrchr(basename_of(path), '.');
    if (!extension) return NULL;
    char *out = with_suffix(path, (size_t)(extension - path), suffix);
    if (out && filename_units(basename_of(out)) > 255) {
        free(out);
        return NULL;
    }
    return out;
}

// Preserve the complete .sav stem for long filenames, replacing only the
// extension with a reserved same-length sidecar. This mapping is reversible.
static char *sidecar(const char *path, const char *suffix) {
    size_t units = filename_units(basename_of(path));
    if (units <= 255 && strlen(suffix) <= 255 - units)
        return with_suffix(path, strlen(path), suffix);
    if (units > 255) return NULL;
    // Export targets use these extensions; preserve full stems for their
    // staging files too. Only native .sav destinations have backup sidecars.
    if (strcmp(suffix, STAGING_SUFFIX) == 0 &&
        (ends_with(path, ".eep") || ends_with(path, ".sra") || ends_with(path, ".fla") || ends_with(path, ".srm")))
        return replace_extension(path, ".sct");
    if (!ends_with(path, ".sav")) return NULL;
    if (strcmp(suffix, SAVE_CONVERTER_BACKUP_SUFFIX) == 0)
        return replace_extension(path, ".scb");
    if (strcmp(suffix, STAGING_SUFFIX) == 0)
        return replace_extension(path, ".sct");
    if (strcmp(suffix, ".scprev") == 0)
        return replace_extension(path, ".scp");
    return NULL;
}

char *save_converter_copy_path(const char *source) {
    size_t units = filename_units(basename_of(source));
    size_t extra = strlen(SAVE_CONVERTER_COPY_SUFFIX);
    if (units > 255) return NULL;
    if (extra <= 255 - units)
        return with_suffix(source, strlen(source), SAVE_CONVERTER_COPY_SUFFIX);
    // A separate export can use a shortened, fingerprinted filename. Never
    // truncate a UTF-8 code point or overwrite another export on collision.
    const char *name = basename_of(source);
    uint32_t hash = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++)
        hash = (hash ^ *p) * 16777619u;
    char suffix[32];
    snprintf(suffix, sizeof(suffix), "-%08lx%s", (unsigned long)hash, SAVE_CONVERTER_COPY_SUFFIX);
    size_t keep = 255 - strlen(suffix);
    if (keep > strlen(name)) keep = strlen(name);
    while (keep && ((unsigned char)name[keep] & 0xc0) == 0x80) keep--;
    return with_suffix(source, (size_t)(name - source) + keep, suffix);
}

char *save_converter_install_path(const char *source) {
    if (ends_with(source, SAVE_CONVERTER_COPY_SUFFIX)) {
        size_t length = strlen(source) - strlen(SAVE_CONVERTER_COPY_SUFFIX);
        char *original = with_suffix(source, length, "");
        if (!original) return NULL;
        // A fingerprinted shortened export cannot reconstruct its ROM name.
        if (!ends_with(original, ".sav") && !ends_with(original, ".eep") &&
            !ends_with(original, ".sra") && !ends_with(original, ".srm") &&
            !ends_with(original, ".fla")) {
            free(original);
            return NULL;
        }
        char *destination = replace_extension(original, ".sav");
        free(original);
        return destination;
    }
    if (ends_with(source, ".sav")) return strdup(source);
    if (ends_with(source, ".eep") || ends_with(source, ".sra") ||
        ends_with(source, ".srm") || ends_with(source, ".fla"))
        return replace_extension(source, ".sav");
    return NULL;
}

char *save_converter_backup_destination(const char *backup) {
    char *destination = NULL;
    if (ends_with(backup, ".sav" SAVE_CONVERTER_BACKUP_SUFFIX))
        destination = with_suffix(backup, strlen(backup) - strlen(SAVE_CONVERTER_BACKUP_SUFFIX), "");
    else if (ends_with(backup, ".scb"))
        destination = replace_extension(backup, ".sav");
    if (!destination) return NULL;
    char *expected = sidecar(destination, SAVE_CONVERTER_BACKUP_SUFFIX);
    bool matches = expected && strcasecmp(expected, backup) == 0;
    free(expected);
    if (!matches) { free(destination); return NULL; }
    return destination;
}

// 0 = confirmed absent, 1 = present (including non-regular entries), -1 = error.
static int path_status(const char *path, struct stat *st) {
    if (stat(path, st) == 0) return 1;
    return errno == ENOENT ? 0 : -1;
}

bool save_converter_recovery_pending(char *path) {
    struct stat st;
    int status = path_status(path, &st);
    if (status != 0) return status < 0;
    char *backup = sidecar(path, SAVE_CONVERTER_BACKUP_SUFFIX);
    if (!backup) return true;
    bool pending = path_status(backup, &st) != 0;
    free(backup);
    return pending;
}

// Read every source byte. Only trim a uniform trailing run of 0x00 or 0xff;
// reject any other data, and verify EOF/close before committing any output.
static bool stream_matches(FILE *file, const uint8_t *expected, size_t count) {
    uint8_t check[512];
    while (count) {
        size_t size = count < sizeof(check) ? count : sizeof(check);
        if (fread(check, 1, size, file) != size || memcmp(check, expected, size) != 0) return false;
        expected += size;
        count -= size;
    }
    return true;
}

static save_convert_result_t transform(char *source, FILE *output, FILE *verify, size_t actual,
                                       size_t target, save_convert_order_t order) {
    struct stat st;
    if (path_status(source, &st) != 1 || !S_ISREG(st.st_mode) ||
        st.st_size != (off_t)actual) return SAVE_CONVERT_IO_ERROR;
    FILE *input = fopen(source, "rb");
    if (!input) return SAVE_CONVERT_IO_ERROR;

    uint8_t buffer[CHUNK_SIZE];
    save_convert_result_t result = SAVE_CONVERT_OK;
    int padding = -1;
    for (size_t offset = 0; offset < actual;) {
        size_t count = actual - offset < sizeof(buffer) ? actual - offset : sizeof(buffer);
        if (fread(buffer, 1, count, input) != count) {
            result = SAVE_CONVERT_IO_ERROR;
            break;
        }
        // RetroArch RZIP has a fixed magic, including a binary version byte.
        // Never treat a recognizable compressed container as raw cartridge RAM,
        // even if its compressed length happens to match a supported size.
        if (offset == 0 && count >= 8 && memcmp(buffer, "#RZIPv", 6) == 0 && buffer[7] == '#') {
            result = SAVE_CONVERT_UNSUPPORTED;
            break;
        }
        size_t keep = offset < target ? target - offset : 0;
        if (keep > count) keep = count;
        for (size_t i = keep; i < count; i++) {
            if (padding == -1) padding = buffer[i];
            if ((padding != 0 && padding != 255) || buffer[i] != padding) {
                result = SAVE_CONVERT_UNSUPPORTED;
                break;
            }
        }
        if (result != SAVE_CONVERT_OK) break;
        if ((output || verify) && keep) {
            // All supported sizes and chunks are multiples of four.
            if (order != SAVE_ORDER_KEEP) {
                for (size_t i = 0; i < keep; i += 4) {
                    uint8_t word[4];
                    memcpy(word, buffer + i, sizeof(word));
                    for (size_t j = 0; j < 4; j++) buffer[i + j] = word[j ^ (unsigned)order];
                }
            }
            if (output && fwrite(buffer, 1, keep, output) != keep) {
                result = SAVE_CONVERT_IO_ERROR;
                break;
            }
            if (verify && !stream_matches(verify, buffer, keep)) {
                result = SAVE_CONVERT_VERIFY_ERROR;
                break;
            }
        }
        offset += count;
    }
    if (result == SAVE_CONVERT_OK && (fgetc(input) != EOF || ferror(input)))
        result = SAVE_CONVERT_IO_ERROR;
    if (fclose(input) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (result == SAVE_CONVERT_OK && (output || verify) && target > actual) {
        memset(buffer, 0xff, sizeof(buffer));
        for (size_t remaining = target - actual; remaining;) {
            size_t count = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
            if (output && fwrite(buffer, 1, count, output) != count) return SAVE_CONVERT_IO_ERROR;
            if (verify && !stream_matches(verify, buffer, count)) return SAVE_CONVERT_VERIFY_ERROR;
            remaining -= count;
        }
    }
    return result;
}

save_convert_result_t save_converter_probe(char *path, size_t target, size_t *actual) {
    struct stat st;
    if (!save_converter_target_size(target)) return SAVE_CONVERT_UNSUPPORTED;
    int status = path_status(path, &st);
    if (status == 0) return save_converter_recovery_pending(path) ? SAVE_CONVERT_RECOVERY : SAVE_CONVERT_MISSING;
    if (status < 0 || !S_ISREG(st.st_mode)) return SAVE_CONVERT_IO_ERROR;
    if (st.st_size < 0 || st.st_size > (off_t)SAVE_CONVERTER_MAX_SIZE) return SAVE_CONVERT_UNSUPPORTED;
    *actual = (size_t)st.st_size;
    if (*actual == target) return SAVE_CONVERT_OK;
    if (*actual < target || !save_converter_source_size(*actual)) return SAVE_CONVERT_UNSUPPORTED;

    char *backup = sidecar(path, SAVE_CONVERTER_BACKUP_SUFFIX);
    char *stage = sidecar(path, STAGING_SUFFIX);
    if (!backup || !stage) {
        free(backup); free(stage);
        return SAVE_CONVERT_UNSUPPORTED;
    }
    bool clear = path_status(backup, &st) == 0 && path_status(stage, &st) == 0;
    free(backup); free(stage);
    if (!clear) return SAVE_CONVERT_CONFLICT;
    save_convert_result_t result = transform(path, NULL, NULL, *actual, target, SAVE_ORDER_KEEP);
    return result == SAVE_CONVERT_OK ? SAVE_CONVERT_READY : result;
}

// Both libretro N64 cores expose 0x48800 bytes in this order:
// EEPROM (0x800), four 32 KiB Controller Paks, SRAM (0x8000), FlashRAM
// (0x20000). The cartridge bytes are word-swapped on little-endian hosts
// except EEPROM. See the cores' libretro_memory.h and cartridge backends.
enum {
    RETRO_EEPROM_SIZE = 0x800,
    RETRO_PAK_SIZE = 0x8000,
    RETRO_SRAM_SIZE = 0x8000,
    RETRO_FLASH_SIZE = 0x20000,
    RETRO_PAGE_SIZE = 256
};
_Static_assert(RETRO_EEPROM_SIZE + 4 * RETRO_PAK_SIZE + RETRO_SRAM_SIZE + RETRO_FLASH_SIZE
    == SAVE_CONVERTER_RETROARCH_SIZE, "RetroArch N64 SaveRAM layout");

static save_convert_result_t emit_bytes(FILE *output, FILE *verify,
    const uint8_t *bytes, size_t count) {
    if (output && fwrite(bytes, 1, count, output) != count) return SAVE_CONVERT_IO_ERROR;
    if (verify && !stream_matches(verify, bytes, count)) return SAVE_CONVERT_VERIFY_ERROR;
    return SAVE_CONVERT_OK;
}

static save_convert_result_t emit_fill(FILE *output, FILE *verify, uint8_t value, size_t count) {
    uint8_t block[512];
    memset(block, value, sizeof(block));
    while (count) {
        size_t chunk = count < sizeof(block) ? count : sizeof(block);
        save_convert_result_t result = emit_bytes(output, verify, block, chunk);
        if (result != SAVE_CONVERT_OK) return result;
        count -= chunk;
    }
    return SAVE_CONVERT_OK;
}

// A new, empty one-bank Controller Pak: mirrored ID and allocation table,
// all 123 data pages marked free, empty directory and data. Deterministic
// per-ROM/per-port serials allow the entire container to be regenerated for
// verification without allocating a full Pak or touching physical Paks.
static save_convert_result_t emit_empty_pak(FILE *output, FILE *verify,
    const char *source, unsigned port) {
    uint8_t id[32] = {0};
    uint32_t serial = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)basename_of(source); *p; p++)
        serial = (serial ^ *p) * 16777619u;
    // This is an identifier, not a cryptographic random number.
    serial ^= (uint32_t)(port + 1) * 0x9e3779b9u;
    for (size_t i = 0; i < 24; i++) {
        serial = serial * 1664525u + 1013904223u;
        id[i] = (uint8_t)(serial >> 24);
    }
    id[25] = 1; // device ID 0x0001 (Controller Pak)
    id[26] = 1; // one bank, version 0
    uint16_t sum = 0;
    for (size_t i = 0; i < 28; i += 2)
        sum = (uint16_t)(sum + ((uint16_t)id[i] << 8) + id[i + 1]);
    uint16_t inverse = (uint16_t)(0xfff2u - sum);
    id[28] = (uint8_t)(sum >> 8);
    id[29] = (uint8_t)sum;
    id[30] = (uint8_t)(inverse >> 8);
    id[31] = (uint8_t)inverse;
    uint8_t page[RETRO_PAGE_SIZE] = {0};
    // ID and its three redundant copies occupy blocks 1, 3, 4 and 6.
    const unsigned copies[] = {1, 3, 4, 6};
    for (size_t i = 0; i < sizeof(copies) / sizeof(copies[0]); i++)
        memcpy(page + copies[i] * sizeof(id), id, sizeof(id));
    save_convert_result_t result = emit_bytes(output, verify, page, sizeof(page));
    if (result != SAVE_CONVERT_OK) return result;
    memset(page, 0, sizeof(page));
    for (size_t i = 5; i < 128; i++) page[i * 2 + 1] = 3;
    page[1] = (uint8_t)(123 * 3); // checksum over the ordinary inode entries
    for (unsigned copy = 0; copy < 2; copy++) {
        result = emit_bytes(output, verify, page, sizeof(page));
        if (result != SAVE_CONVERT_OK) return result;
    }
    return emit_fill(output, verify, 0, RETRO_PAK_SIZE - 3 * RETRO_PAGE_SIZE);
}

static save_convert_result_t render_retroarch(char *source, FILE *output, FILE *verify,
    size_t actual, save_export_type_t type, save_convert_order_t order) {
    bool eeprom = type == SAVE_EXPORT_EEPROM_4K || type == SAVE_EXPORT_EEPROM_16K;
    save_convert_result_t result = eeprom ?
        transform(source, output, verify, actual, RETRO_EEPROM_SIZE, order) :
        emit_fill(output, verify, 0xff, RETRO_EEPROM_SIZE);
    if (result != SAVE_CONVERT_OK) return result;
    for (unsigned port = 0; port < 4; port++) {
        result = emit_empty_pak(output, verify, source, port);
        if (result != SAVE_CONVERT_OK) return result;
    }
    result = type == SAVE_EXPORT_SRAM_256K ?
        transform(source, output, verify, actual, RETRO_SRAM_SIZE, order) :
        emit_fill(output, verify, 0xff, RETRO_SRAM_SIZE);
    if (result != SAVE_CONVERT_OK) return result;
    return type == SAVE_EXPORT_FLASHRAM ?
        transform(source, output, verify, actual, RETRO_FLASH_SIZE, order) :
        emit_fill(output, verify, 0xff, RETRO_FLASH_SIZE);
}

static save_convert_result_t convert_impl(char *source, char *destination, size_t actual,
    size_t target, save_convert_order_t order, bool replace, save_export_type_t retro_type) {
    bool retroarch = retro_type != SAVE_EXPORT_TYPE_COUNT;
    if (!save_converter_source_size(actual) || (unsigned)order > SAVE_ORDER_REVERSE_WORD)
        return SAVE_CONVERT_UNSUPPORTED;
    if (retroarch) {
        save_export_plan_t plan;
        if (replace || !save_converter_export_plan(retro_type, SAVE_EXPORT_RETROARCH_LE, &plan) ||
            actual != plan.source_size || target != plan.output_size || order != plan.order)
            return SAVE_CONVERT_UNSUPPORTED;
    } else if (!save_converter_target_size(target)) return SAVE_CONVERT_UNSUPPORTED;
    char *stage = sidecar(destination, STAGING_SUFFIX);
    char *backup = replace ? sidecar(destination, SAVE_CONVERTER_BACKUP_SUFFIX) : NULL;
    save_convert_result_t result = SAVE_CONVERT_UNSUPPORTED;
    if (!stage || (replace && !backup)) goto done;
    struct stat st;
    int dest_status = path_status(destination, &st);
    if ((!replace && dest_status != 0) ||
        (replace && (dest_status != 1 || !S_ISREG(st.st_mode) || path_status(backup, &st) != 0))) {
        result = SAVE_CONVERT_CONFLICT;
        goto done;
    }

    // FatFs O_EXCL maps to create-new: never touch someone else's staging file.
    int fd = open(stage, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        result = errno == EEXIST ? SAVE_CONVERT_CONFLICT : SAVE_CONVERT_IO_ERROR;
        goto done;
    }
    FILE *output = fdopen(fd, "wb");
    if (!output) {
        close(fd);
        result = SAVE_CONVERT_IO_ERROR;
        goto discard;
    }
    result = retroarch ? render_retroarch(source, output, NULL, actual, retro_type, order) :
        transform(source, output, NULL, actual, target, order);
    if (fclose(output) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (result != SAVE_CONVERT_OK) goto discard;
    if (path_status(stage, &st) != 1 || !S_ISREG(st.st_mode) || st.st_size != (off_t)target) {
        result = SAVE_CONVERT_IO_ERROR;
        goto discard;
    }

    FILE *verify = fopen(stage, "rb");
    if (!verify) {
        result = SAVE_CONVERT_VERIFY_ERROR;
        goto discard;
    }
    result = retroarch ? render_retroarch(source, NULL, verify, actual, retro_type, order) :
        transform(source, NULL, verify, actual, target, order);
    if (result == SAVE_CONVERT_OK && (fgetc(verify) != EOF || ferror(verify)))
        result = SAVE_CONVERT_VERIFY_ERROR;
    if (fclose(verify) != 0) result = SAVE_CONVERT_VERIFY_ERROR;
    if (result != SAVE_CONVERT_OK) goto discard;

    // FatFs rename never overwrites an existing destination. On replacement
    // failure, try restoring the original; if that fails, retain the backup.
    if (replace && f_rename(strip_fs_prefix(destination), strip_fs_prefix(backup)) != FR_OK) {
        result = SAVE_CONVERT_IO_ERROR;
        goto discard;
    }
    if (f_rename(strip_fs_prefix(stage), strip_fs_prefix(destination)) != FR_OK) {
        result = SAVE_CONVERT_IO_ERROR;
        if (replace && f_rename(strip_fs_prefix(backup), strip_fs_prefix(destination)) != FR_OK)
            result = SAVE_CONVERT_RECOVERY;
        goto discard;
    }
    goto done;

discard:
    unlink(stage);
done:
    free(stage);
    free(backup);
    return result;
}

static save_convert_result_t convert(char *source, char *destination, size_t actual,
    size_t target, save_convert_order_t order, bool replace) {
    return convert_impl(source, destination, actual, target, order, replace, SAVE_EXPORT_TYPE_COUNT);
}

save_convert_result_t save_converter_replace(char *path, size_t actual, size_t target) {
    // Revalidate the exact confirmed size and padding in the staged write.
    // Do not expand or apply a byte swap on the automatic launch path.
    if (actual <= target) return SAVE_CONVERT_UNSUPPORTED;
    return convert(path, path, actual, target, SAVE_ORDER_KEEP, true);
}

save_convert_result_t save_converter_copy(char *path, size_t actual, size_t target, save_convert_order_t order) {
    char *destination = save_converter_copy_path(path);
    if (!destination) return SAVE_CONVERT_UNSUPPORTED;
    save_convert_result_t result = convert(path, destination, actual, target, order, false);
    free(destination);
    return result;
}

// Verified against the standalone Mupen64Plus cartridge storage implementation
// (main.c, cart/eeprom.c, cart/sram.c, cart/flashram.c) and Gopher64's
// ui/storage.rs and cart/sram.rs. Mupen64Plus on little-endian hosts stores
// word-swapped SRAM/FlashRAM, and both emulators allocate 2 KiB EEPROM.
bool save_converter_export_plan(save_export_type_t type, save_export_profile_t profile,
    save_export_plan_t *plan) {
    if (!plan || (unsigned)type >= SAVE_EXPORT_TYPE_COUNT ||
        (unsigned)profile >= SAVE_EXPORT_PROFILE_COUNT) return false;
    static const size_t sizes[] = {512, 2048, 32768, 98304, 131072, 131072};
    bool eeprom = type == SAVE_EXPORT_EEPROM_4K || type == SAVE_EXPORT_EEPROM_16K;
    bool flash = type == SAVE_EXPORT_FLASHRAM;
    if (profile != SAVE_EXPORT_GOPHER64 &&
        (type == SAVE_EXPORT_SRAM_BANKED || type == SAVE_EXPORT_SRAM_1M)) return false;
    if (profile == SAVE_EXPORT_RETROARCH_LE) {
        *plan = (save_export_plan_t){
            .source_size = sizes[type],
            .output_size = SAVE_CONVERTER_RETROARCH_SIZE,
            .order = eeprom ? SAVE_ORDER_KEEP : SAVE_ORDER_REVERSE_WORD,
            .extension = ".srm",
            .folder = "export-retroarch",
            .name = "RetroArch N64 (LE)"
        };
        return true;
    }
    *plan = (save_export_plan_t){
        .source_size = sizes[type],
        .output_size = eeprom ? 2048 : sizes[type],
        .order = !eeprom && profile == SAVE_EXPORT_MUPEN64PLUS_LE ?
            SAVE_ORDER_REVERSE_WORD : SAVE_ORDER_KEEP,
        .extension = eeprom ? ".eep" : flash ? ".fla" : ".sra",
        .folder = profile == SAVE_EXPORT_GOPHER64 ? "export-gopher64" : "export-mupen64plus",
        .name = profile == SAVE_EXPORT_GOPHER64 ? "Gopher64" : "Mupen64Plus (LE)"
    };
    return true;
}

char *save_converter_export_path(const char *source, save_export_type_t type,
    save_export_profile_t profile) {
    save_export_plan_t plan;
    if (!source || !save_converter_export_plan(type, profile, &plan) ||
        !ends_with(source, ".sav") || ends_with(source, SAVE_CONVERTER_COPY_SUFFIX) ||
        filename_units(basename_of(source)) > 255) return NULL;
    const char *name = basename_of(source);
    if (strlen(name) <= 4) return NULL;
    size_t prefix = (size_t)(name - source);
    char *directory = with_suffix(source, prefix, plan.folder);
    if (!directory) return NULL;
    char *base = with_suffix(directory, strlen(directory), "/");
    free(directory);
    if (!base) return NULL;
    char *destination = with_suffix(base, strlen(base), name);
    free(base);
    if (!destination) return NULL;
    char *output = replace_extension(destination, plan.extension);
    free(destination);
    return output;
}

save_convert_result_t save_converter_export(char *source, size_t actual,
    save_export_type_t type, save_export_profile_t profile) {
    save_export_plan_t plan;
    if (!save_converter_export_plan(type, profile, &plan) || actual != plan.source_size)
        return SAVE_CONVERT_UNSUPPORTED;
    char *destination = save_converter_export_path(source, type, profile);
    if (!destination) return SAVE_CONVERT_UNSUPPORTED;
    // No profile may truncate, replace, or change the source. RetroArch's
    // combined layout adds only initialized blank memory around the source.
    save_convert_result_t result = convert_impl(source, destination, actual,
        plan.output_size, plan.order, false,
        profile == SAVE_EXPORT_RETROARCH_LE ? type : SAVE_EXPORT_TYPE_COUNT);
    free(destination);
    return result;
}

save_convert_result_t save_converter_install(char *source, char *destination, size_t actual,
    size_t target, save_convert_order_t order, bool allow_replace) {
    struct stat st;
    if (!ends_with(destination, ".sav")) return SAVE_CONVERT_UNSUPPORTED;
    int status = path_status(destination, &st);
    if (status < 0 || (status == 1 && !S_ISREG(st.st_mode))) return SAVE_CONVERT_IO_ERROR;
    if (status == 0 && save_converter_recovery_pending(destination)) return SAVE_CONVERT_RECOVERY;
    if ((status == 1) != allow_replace) return SAVE_CONVERT_CONFLICT;
    return convert(source, destination, actual, target, order, status == 1);
}

save_convert_result_t save_converter_find_import(char *destination, const char *sibling,
    size_t target, size_t *actual, char **source) {
    static const char *extensions[] = {".eep", ".sra", ".srm", ".fla", ".sav"};
    *source = NULL;
    struct stat st;
    if (!save_converter_target_size(target)) return SAVE_CONVERT_UNSUPPORTED;
    if (path_status(destination, &st) != 0) return SAVE_CONVERT_CONFLICT;
    if (save_converter_recovery_pending(destination)) return SAVE_CONVERT_RECOVERY;
    const char *bases[] = {destination, sibling};
    save_convert_result_t result = SAVE_CONVERT_MISSING;
    for (size_t location = 0; location < 2; location++) {
        if (!bases[location] || (location && strcasecmp(bases[0], bases[1]) == 0)) continue;
        for (size_t i = 0; i < sizeof(extensions)/sizeof(extensions[0]); i++) {
            if (location == 0 && i == 4) continue;
            char *candidate = replace_extension(bases[location], extensions[i]);
            if (!candidate) { result = SAVE_CONVERT_IO_ERROR; goto fail; }
            int status = path_status(candidate, &st);
            if (status == 0) { free(candidate); continue; }
            if (status < 0 || !S_ISREG(st.st_mode)) {
                free(candidate); result = SAVE_CONVERT_IO_ERROR; goto fail;
            }
            if (*source) { free(candidate); result = SAVE_CONVERT_AMBIGUOUS; goto fail; }
            *source = candidate;
            if (st.st_size < 0 || st.st_size > (off_t)SAVE_CONVERTER_MAX_SIZE ||
                !save_converter_source_size((size_t)st.st_size)) {
                result = SAVE_CONVERT_UNSUPPORTED; goto fail;
            }
            *actual = (size_t)st.st_size;
        }
    }
    if (*source) {
        result = transform(*source, NULL, NULL, *actual, target, SAVE_ORDER_KEEP);
        if (result == SAVE_CONVERT_OK) return SAVE_CONVERT_READY;
    }
fail:
    free(*source);
    *source = NULL;
    return result;
}

save_convert_result_t save_converter_restore(char *backup, size_t actual) {
    char *destination = save_converter_backup_destination(backup);
    if (!destination) return SAVE_CONVERT_UNSUPPORTED;
    char *previous = sidecar(destination, ".scprev");
    struct stat st;
    save_convert_result_t result = SAVE_CONVERT_IO_ERROR;
    if (!previous || path_status(backup, &st) != 1 || !S_ISREG(st.st_mode) ||
        st.st_size != (off_t)actual || !save_converter_source_size(actual)) goto done;
    int status = path_status(destination, &st);
    if (status < 0 || (status == 1 && !S_ISREG(st.st_mode))) goto done;
    if (status == 1) {
        if (path_status(previous, &st) != 0) {
            result = SAVE_CONVERT_CONFLICT; goto done;
        }
        if (f_rename(strip_fs_prefix(destination), strip_fs_prefix(previous)) != FR_OK) goto done;
    }
    if (f_rename(strip_fs_prefix(backup), strip_fs_prefix(destination)) != FR_OK) {
        if (status == 1 && f_rename(strip_fs_prefix(previous), strip_fs_prefix(destination)) != FR_OK)
            result = SAVE_CONVERT_RECOVERY;
        goto done;
    }
    result = SAVE_CONVERT_OK;
done:
    free(previous);
    free(destination);
    return result;
}

const char *save_converter_order_name(save_convert_order_t order) {
    switch (order) {
        case SAVE_ORDER_SWAP_BYTES: return "Swap adjacent bytes";
        case SAVE_ORDER_SWAP_HALVES: return "Swap 16-bit halves";
        case SAVE_ORDER_REVERSE_WORD: return "Reverse 32-bit words";
        default: return "Keep byte order";
    }
}

char *save_converter_error(save_convert_result_t result) {
    switch (result) {
        case SAVE_CONVERT_OK: return "Converted successfully";
        case SAVE_CONVERT_MISSING: return "Save file is missing";
        case SAVE_CONVERT_UNSUPPORTED: return "Unsupported size or non-padding data";
        case SAVE_CONVERT_CONFLICT: return "Output, backup or temporary file exists";
        case SAVE_CONVERT_RECOVERY: return "Restore the conversion backup before retrying";
        case SAVE_CONVERT_AMBIGUOUS: return "Multiple matching saves; use file properties";
        case SAVE_CONVERT_VERIFY_ERROR: return "Read-back verification failed; original kept";
        default: return "Save conversion failed (storage error)";
    }
}
