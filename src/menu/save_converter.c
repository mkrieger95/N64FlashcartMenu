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
        (ends_with(path, ".eep") || ends_with(path, ".sra") || ends_with(path, ".fla")))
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
    if (result == SAVE_CONVERT_OK && verify && (fgetc(verify) != EOF || ferror(verify)))
        result = SAVE_CONVERT_VERIFY_ERROR;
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

static save_convert_result_t convert(char *source, char *destination, size_t actual,
                                    size_t target, save_convert_order_t order, bool replace) {
    if (!save_converter_source_size(actual) || !save_converter_target_size(target) ||
        (unsigned)order > SAVE_ORDER_REVERSE_WORD) return SAVE_CONVERT_UNSUPPORTED;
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
    result = transform(source, output, NULL, actual, target, order);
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
    result = transform(source, NULL, verify, actual, target, order);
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
    if (profile == SAVE_EXPORT_MUPEN64PLUS_LE &&
        (type == SAVE_EXPORT_SRAM_BANKED || type == SAVE_EXPORT_SRAM_1M)) return false;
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
    // No profile may truncate, replace, or change the source. Expansion is
    // limited to the standard 2 KiB EEPROM container, filled with erased FF.
    save_convert_result_t result = convert(source, destination, actual,
        plan.output_size, plan.order, false);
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
