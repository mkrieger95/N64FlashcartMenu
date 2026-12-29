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
#define JOURNAL_SUFFIX ".scjournal"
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
    if (!strcmp(suffix, JOURNAL_SUFFIX)) return replace_extension(path, ".scj");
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
    if (strcmp(suffix, ".scfailed") == 0)
        return replace_extension(path, ".scf");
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
            !ends_with(original, ".sra") &&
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
        ends_with(source, ".fla"))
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

static bool sidecar_present(const char *path, const char *suffix) {
    struct stat st;
    char *name = sidecar(path, suffix);
    if (!name) return true;
    bool present = path_status(name, &st) != 0;
    free(name);
    return present;
}

bool save_converter_recovery_pending(char *path) {
    struct stat st;
    int status = path_status(path, &st);
    if (status < 0) return true;
    // Only an active transaction or orphan staging file blocks an existing
    // save; a retained backup alone is normal after successful publication.
    return sidecar_present(path, JOURNAL_SUFFIX) || sidecar_present(path, STAGING_SUFFIX) ||
        (status == 0 && (sidecar_present(path, SAVE_CONVERTER_BACKUP_SUFFIX) ||
                         sidecar_present(path, ".scprev")));
}

static bool compressed_header(const uint8_t *bytes, size_t count) {
    return count >= 8 && !memcmp(bytes, "#RZIPv", 6) && bytes[7] == '#';
}

save_convert_result_t save_converter_fingerprint(const char *path, size_t size, uint32_t *crc) {
    struct stat st;
    if (!crc || path_status(path, &st) != 1 || !S_ISREG(st.st_mode) ||
        st.st_size != (off_t)size) return SAVE_CONVERT_IO_ERROR;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return SAVE_CONVERT_IO_ERROR;
    uint8_t buffer[CHUNK_SIZE];
    uint32_t sum = UINT32_MAX;
    size_t remaining = size;
    save_convert_result_t result = SAVE_CONVERT_OK;
    while (remaining) {
        size_t count = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        ssize_t got = read(fd, buffer, count);
        if (got <= 0 || (size_t)got > count) { result = SAVE_CONVERT_IO_ERROR; break; }
        for (ssize_t i = 0; i < got; i++) {
            sum ^= buffer[i];
            for (unsigned bit = 0; bit < 8; bit++)
                sum = (sum >> 1) ^ (0xedb88320u & (0u - (sum & 1u)));
        }
        remaining -= (size_t)got;
    }
    if (result == SAVE_CONVERT_OK && read(fd, buffer, 1) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (close(fd) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (result == SAVE_CONVERT_OK) *crc = ~sum;
    return result;
}

static bool fingerprint_matches(const char *path, size_t size, uint32_t expected) {
    uint32_t crc;
    return save_converter_fingerprint(path, size, &crc) == SAVE_CONVERT_OK && crc == expected;
}

static save_convert_result_t check_space(size_t bytes) {
    DWORD clusters = 0;
    FATFS *fs = NULL;
    if (f_getfree("", &clusters, &fs) != FR_OK || !fs || !fs->csize)
        return SAVE_CONVERT_IO_ERROR;
    // FAT sector size is fixed by this project's FatFs configuration.
    uint64_t cluster_size = (uint64_t)fs->csize * FF_MAX_SS;
    uint64_t needed = ((uint64_t)bytes + cluster_size - 1) / cluster_size;
    // Original and backup are renamed, not copied; reserve eight clusters for
    // the journal and long-name directory growth in addition to the full staged output.
    return (uint64_t)clusters >= needed + 8 ? SAVE_CONVERT_OK : SAVE_CONVERT_NO_SPACE;
}

save_convert_result_t save_converter_validate_native(char *path, size_t target) {
    struct stat st;
    if (!save_converter_target_size(target)) return SAVE_CONVERT_UNSUPPORTED;
    int status = path_status(path, &st);
    if (status == 0) return SAVE_CONVERT_MISSING;
    if (status < 0 || !S_ISREG(st.st_mode)) return SAVE_CONVERT_IO_ERROR;
    if (st.st_size != (off_t)target) return SAVE_CONVERT_UNSUPPORTED;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return SAVE_CONVERT_IO_ERROR;
    uint8_t bytes[8];
    ssize_t count = read(fd, bytes, sizeof(bytes));
    if (close(fd) != 0 || count != (ssize_t)sizeof(bytes)) return SAVE_CONVERT_IO_ERROR;
    return compressed_header(bytes, sizeof(bytes)) ? SAVE_CONVERT_UNSUPPORTED : SAVE_CONVERT_OK;
}

bool save_converter_source_compatible(const char *path, size_t target, save_export_type_t type) {
    if (!save_converter_target_size(target)) return false;
    if (type != SAVE_EXPORT_TYPE_COUNT) {
        save_export_plan_t plan;
        if (!save_converter_export_plan(type, SAVE_EXPORT_GOPHER64, &plan) || plan.source_size != target) return false;
    }
    if (ends_with(path, ".srm") || ends_with(path, ".srm" SAVE_CONVERTER_COPY_SUFFIX)) return false;
    if (ends_with(path, ".eep") || ends_with(path, ".eep" SAVE_CONVERTER_COPY_SUFFIX))
        return (target == 512 || target == 2048) &&
            (type == SAVE_EXPORT_EEPROM_4K || type == SAVE_EXPORT_EEPROM_16K || type == SAVE_EXPORT_TYPE_COUNT);
    if (ends_with(path, ".sra") || ends_with(path, ".sra" SAVE_CONVERTER_COPY_SUFFIX))
        return (target == 32768 || target == 98304 || target == 131072) &&
            (type == SAVE_EXPORT_SRAM_256K || type == SAVE_EXPORT_SRAM_BANKED ||
             type == SAVE_EXPORT_SRAM_1M || type == SAVE_EXPORT_TYPE_COUNT);
    if (ends_with(path, ".fla") || ends_with(path, ".fla" SAVE_CONVERTER_COPY_SUFFIX))
        return target == 131072 && (type == SAVE_EXPORT_FLASHRAM || type == SAVE_EXPORT_TYPE_COUNT);
    return ends_with(path, ".sav");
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
        if (offset == 0 && compressed_header(buffer, count)) {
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
    if (save_converter_recovery_pending(path)) return SAVE_CONVERT_RECOVERY;
    if (*actual == target) return save_converter_validate_native(path, target);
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

char *save_converter_merge_template(const char *source) {
    if (!source || !ends_with(source, ".sav") || ends_with(source, SAVE_CONVERTER_COPY_SUFFIX)) return NULL;
    return replace_extension(source, ".srm");
}

static bool valid_pak_header(const uint8_t *page) {
    const unsigned copies[] = {1, 3, 4, 6};
    bool valid = false;
    for (size_t i = 0; i < sizeof(copies) / sizeof(copies[0]); i++) {
        const uint8_t *id = page + copies[i] * 32;
        uint16_t sum = 0;
        for (unsigned j = 0; j < 28; j += 2)
            sum = (uint16_t)(sum + ((uint16_t)id[j] << 8) + id[j + 1]);
        if (id[26] == 1 && sum == (((uint16_t)id[28] << 8) | id[29]) &&
            (uint16_t)(0xfff2u - sum) == (((uint16_t)id[30] << 8) | id[31])) valid = true;
    }
    return valid;
}

static bool valid_pak_table(const uint8_t *page) {
    unsigned sum = 0;
    for (unsigned i = 10; i < 256; i++) sum += page[i];
    return (uint8_t)sum == page[1];
}

save_convert_result_t save_converter_merge_validate(const char *source, uint32_t *crc) {
    char *template = save_converter_merge_template(source);
    if (!template) return SAVE_CONVERT_UNSUPPORTED;
    if (sidecar_present(template, JOURNAL_SUFFIX) || sidecar_present(template, STAGING_SUFFIX)) {
        free(template); return SAVE_CONVERT_RECOVERY;
    }
    save_convert_result_t result = save_converter_fingerprint(template, SAVE_CONVERTER_RETROARCH_SIZE, crc);
    if (result != SAVE_CONVERT_OK) { free(template); return result; }
    int fd = open(template, O_RDONLY);
    free(template);
    if (fd < 0) return SAVE_CONVERT_IO_ERROR;
    uint8_t pages[3 * RETRO_PAGE_SIZE];
    uint8_t magic[8];
    result = read(fd, magic, sizeof(magic)) == (ssize_t)sizeof(magic) &&
        !compressed_header(magic, sizeof(magic)) ? SAVE_CONVERT_OK : SAVE_CONVERT_UNSUPPORTED;
    // Validate at least one intact ID and allocation table per Pak. Never
    // repair, format or reinterpret the user's existing directory/data bytes.
    for (unsigned i = 0; i < 4 && result == SAVE_CONVERT_OK; i++) {
        off_t offset = RETRO_EEPROM_SIZE + i * RETRO_PAK_SIZE;
        if (lseek(fd, offset, SEEK_SET) != offset || read(fd, pages, sizeof(pages)) != (ssize_t)sizeof(pages)) {
            result = SAVE_CONVERT_IO_ERROR; break;
        }
        if (!valid_pak_header(pages) ||
            (!valid_pak_table(pages + RETRO_PAGE_SIZE) && !valid_pak_table(pages + 2 * RETRO_PAGE_SIZE))) {
            result = SAVE_CONVERT_UNSUPPORTED; break;
        }
    }
    if (close(fd) != 0) result = SAVE_CONVERT_IO_ERROR;
    return result;
}

// Copy the entire valid template verbatim except the exact cartridge span.
static save_convert_result_t render_merged(char *source, char *template, FILE *output,
    FILE *verify, size_t actual, save_export_type_t type, save_convert_order_t order) {
    size_t offset = type == SAVE_EXPORT_SRAM_256K ? 0x20800u :
        type == SAVE_EXPORT_FLASHRAM ? 0x28800u : 0u;
    FILE *input = fopen(template, "rb");
    if (!input) return SAVE_CONVERT_IO_ERROR;
    uint8_t block[512];
    save_convert_result_t result = SAVE_CONVERT_OK;
    for (size_t pos = 0; pos < SAVE_CONVERTER_RETROARCH_SIZE;) {
        if (pos == offset) {
            result = transform(source, output, verify, actual, actual, order);
            if (result != SAVE_CONVERT_OK || fseek(input, (long)actual, SEEK_CUR) != 0) {
                if (result == SAVE_CONVERT_OK) result = SAVE_CONVERT_IO_ERROR;
                break;
            }
            pos += actual;
        } else {
            size_t count = sizeof(block);
            if (fread(block, 1, count, input) != count) { result = SAVE_CONVERT_IO_ERROR; break; }
            result = emit_bytes(output, verify, block, count);
            if (result != SAVE_CONVERT_OK) break;
            pos += count;
        }
    }
    if (result == SAVE_CONVERT_OK && (fgetc(input) != EOF || ferror(input))) result = SAVE_CONVERT_IO_ERROR;
    if (fclose(input) != 0) result = SAVE_CONVERT_IO_ERROR;
    return result;
}

static save_convert_result_t render_output(char *source, char *template, FILE *output, FILE *verify,
    size_t actual, size_t target, save_export_type_t type, save_convert_order_t order) {
    if (template) return render_merged(source, template, output, verify, actual, type, order);
    return type != SAVE_EXPORT_TYPE_COUNT ? render_retroarch(source, output, verify, actual, type, order) :
        transform(source, output, verify, actual, target, order);
}

static bool start_journal(const char *path) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) return false;
    // A persistent presence marker is sufficient: recovery never assumes
    // that a partially completed rename or publication is safe to boot.
    bool ok = write(fd, "1", 1) == 1;
    if (close(fd) != 0) ok = false;
    return ok;
}

static save_convert_result_t convert_impl(char *source, char *destination, size_t actual,
    size_t target, save_convert_order_t order, bool replace, save_export_type_t retro_type, char *template) {
    bool retroarch = retro_type != SAVE_EXPORT_TYPE_COUNT;
    if (!save_converter_source_size(actual) || (unsigned)order > SAVE_ORDER_REVERSE_WORD)
        return SAVE_CONVERT_UNSUPPORTED;
    if (retroarch) {
        save_export_plan_t plan;
        if (replace || !save_converter_export_plan(retro_type,
            template ? SAVE_EXPORT_RETROARCH_MERGE_LE : SAVE_EXPORT_RETROARCH_LE, &plan) ||
            actual != plan.source_size || target != plan.output_size || order != plan.order)
            return SAVE_CONVERT_UNSUPPORTED;
    } else if (!save_converter_source_compatible(source, target, SAVE_EXPORT_TYPE_COUNT)) return SAVE_CONVERT_UNSUPPORTED;
    if (!retroarch && !save_converter_target_size(target)) return SAVE_CONVERT_UNSUPPORTED;

    char *stage = sidecar(destination, STAGING_SUFFIX);
    char *journal = sidecar(destination, JOURNAL_SUFFIX);
    char *backup = replace ? sidecar(destination, SAVE_CONVERTER_BACKUP_SUFFIX) : NULL;
    save_convert_result_t result = SAVE_CONVERT_UNSUPPORTED;
    if (!stage || !journal || (replace && !backup)) goto done;
    struct stat st;
    int dest_status = path_status(destination, &st);
    if ((!replace && dest_status != 0) ||
        (replace && (dest_status != 1 || !S_ISREG(st.st_mode) || path_status(backup, &st) != 0)) ||
        path_status(stage, &st) != 0 || path_status(journal, &st) != 0) {
        result = SAVE_CONVERT_CONFLICT; goto done;
    }
    uint32_t original_crc, template_crc = 0, dest_crc = 0, staged_crc;
    size_t dest_size = 0;
    result = check_space(target);
    if (result != SAVE_CONVERT_OK) goto done;
    result = save_converter_fingerprint(source, actual, &original_crc);
    if (result != SAVE_CONVERT_OK) goto done;
    if (template) {
        result = save_converter_merge_validate(source, &template_crc);
        if (result != SAVE_CONVERT_OK) goto done;
    }
    if (replace) {
        if (path_status(destination, &st) != 1 || st.st_size < 0 ||
            st.st_size > (off_t)SAVE_CONVERTER_MAX_SIZE) { result = SAVE_CONVERT_CONFLICT; goto done; }
        dest_size = (size_t)st.st_size;
        result = save_converter_fingerprint(destination, dest_size, &dest_crc);
        if (result != SAVE_CONVERT_OK) goto done;
    }

    int fd = open(stage, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) { result = errno == EEXIST ? SAVE_CONVERT_CONFLICT : SAVE_CONVERT_IO_ERROR; goto done; }
    FILE *output = fdopen(fd, "wb");
    if (!output) { close(fd); result = SAVE_CONVERT_IO_ERROR; goto discard; }
    result = render_output(source, template, output, NULL, actual, target, retro_type, order);
    if (fclose(output) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (result != SAVE_CONVERT_OK) goto discard;
    result = save_converter_fingerprint(stage, target, &staged_crc);
    if (result != SAVE_CONVERT_OK) goto discard;
    FILE *verify = fopen(stage, "rb");
    if (!verify) { result = SAVE_CONVERT_VERIFY_ERROR; goto discard; }
    result = render_output(source, template, NULL, verify, actual, target, retro_type, order);
    if (result == SAVE_CONVERT_OK && (fgetc(verify) != EOF || ferror(verify))) result = SAVE_CONVERT_VERIFY_ERROR;
    if (fclose(verify) != 0) result = SAVE_CONVERT_VERIFY_ERROR;
    if (result != SAVE_CONVERT_OK) goto discard;
    if (!fingerprint_matches(source, actual, original_crc) ||
        (template && !fingerprint_matches(template, SAVE_CONVERTER_RETROARCH_SIZE, template_crc)) ||
        (replace && !fingerprint_matches(destination, dest_size, dest_crc))) {
        result = SAVE_CONVERT_CHANGED; goto discard;
    }
    if (!fingerprint_matches(stage, target, staged_crc)) {
        result = SAVE_CONVERT_VERIFY_ERROR; goto discard;
    }

    // Durable-as-FAT-allows marker before changing the canonical filename.
    // If any following operation fails ambiguously, leave it for recovery.
    if (!start_journal(journal)) {
        result = path_status(journal, &st) == 0 ? SAVE_CONVERT_IO_ERROR : SAVE_CONVERT_RECOVERY;
        goto discard;
    }
    if (replace && f_rename(strip_fs_prefix(destination), strip_fs_prefix(backup)) != FR_OK) {
        result = SAVE_CONVERT_IO_ERROR;
        if (!fingerprint_matches(destination, dest_size, dest_crc) || path_status(backup, &st) != 0) {
            result = SAVE_CONVERT_RECOVERY; goto done;
        }
        if (unlink(journal) != 0) result = SAVE_CONVERT_RECOVERY;
        goto discard;
    }
    if (f_rename(strip_fs_prefix(stage), strip_fs_prefix(destination)) != FR_OK) {
        result = SAVE_CONVERT_IO_ERROR;
        if (path_status(destination, &st) != 0) { result = SAVE_CONVERT_RECOVERY; goto done; }
        if (replace && (f_rename(strip_fs_prefix(backup), strip_fs_prefix(destination)) != FR_OK ||
            !fingerprint_matches(destination, dest_size, dest_crc))) {
            result = SAVE_CONVERT_RECOVERY; goto done;
        }
        if (unlink(journal) != 0) result = SAVE_CONVERT_RECOVERY;
        goto discard;
    }
    // Verify final filename and, for replacing transactions, retained original.
    if (!fingerprint_matches(destination, target, staged_crc) ||
        (replace && !fingerprint_matches(backup, dest_size, dest_crc))) {
        result = SAVE_CONVERT_VERIFY_ERROR;
        if (f_rename(strip_fs_prefix(destination), strip_fs_prefix(stage)) != FR_OK) {
            result = SAVE_CONVERT_RECOVERY; goto done;
        }
        if (replace) {
            if (!fingerprint_matches(backup, dest_size, dest_crc) ||
                f_rename(strip_fs_prefix(backup), strip_fs_prefix(destination)) != FR_OK ||
                !fingerprint_matches(destination, dest_size, dest_crc)) {
                result = SAVE_CONVERT_RECOVERY; goto done;
            }
        }
        if (unlink(journal) != 0) result = SAVE_CONVERT_RECOVERY;
        goto discard;
    }
    result = unlink(journal) == 0 ? SAVE_CONVERT_OK : SAVE_CONVERT_RECOVERY;
    goto done;

discard:
    if (unlink(stage) != 0) result = SAVE_CONVERT_RECOVERY;
done:
    free(stage); free(backup); free(journal);
    return result;
}

static save_convert_result_t convert(char *source, char *destination, size_t actual,
    size_t target, save_convert_order_t order, bool replace) {
    return convert_impl(source, destination, actual, target, order, replace, SAVE_EXPORT_TYPE_COUNT, NULL);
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
    if (profile == SAVE_EXPORT_RETROARCH_LE || profile == SAVE_EXPORT_RETROARCH_MERGE_LE) {
        *plan = (save_export_plan_t){
            .source_size = sizes[type],
            .output_size = SAVE_CONVERTER_RETROARCH_SIZE,
            .order = eeprom ? SAVE_ORDER_KEEP : SAVE_ORDER_REVERSE_WORD,
            .extension = ".srm",
            .folder = profile == SAVE_EXPORT_RETROARCH_MERGE_LE ? "export-retroarch-merged" : "export-retroarch",
            .name = profile == SAVE_EXPORT_RETROARCH_MERGE_LE ? "RetroArch merge (LE)" : "RetroArch N64 (LE)"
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
    bool merge = profile == SAVE_EXPORT_RETROARCH_MERGE_LE;
    char *template = merge ? save_converter_merge_template(source) : NULL;
    save_convert_result_t result = merge && !template ? SAVE_CONVERT_UNSUPPORTED :
        convert_impl(source, destination, actual, plan.output_size, plan.order, false,
            (merge || profile == SAVE_EXPORT_RETROARCH_LE) ? type : SAVE_EXPORT_TYPE_COUNT, template);
    free(template);
    free(destination);
    return result;
}

save_convert_result_t save_converter_install(char *source, char *destination, size_t actual,
    size_t target, save_convert_order_t order, bool allow_replace, save_export_type_t type) {
    struct stat st;
    if (!save_converter_source_compatible(source, target, type)) return SAVE_CONVERT_UNSUPPORTED;
    if (!ends_with(destination, ".sav")) return SAVE_CONVERT_UNSUPPORTED;
    int status = path_status(destination, &st);
    if (status < 0 || (status == 1 && !S_ISREG(st.st_mode))) return SAVE_CONVERT_IO_ERROR;
    if (status == 0 && save_converter_recovery_pending(destination)) return SAVE_CONVERT_RECOVERY;
    if ((status == 1) != allow_replace) return SAVE_CONVERT_CONFLICT;
    return convert(source, destination, actual, target, order, status == 1);
}

save_convert_result_t save_converter_find_import(char *destination, const char *sibling,
    size_t target, save_export_type_t type, size_t *actual, char **source) {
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
        if ((type == SAVE_EXPORT_TYPE_COUNT && !ends_with(*source, ".sav")) ||
            !save_converter_source_compatible(*source, target, type)) {
            result = SAVE_CONVERT_UNSUPPORTED; goto fail;
        }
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
    char *journal = sidecar(destination, JOURNAL_SUFFIX);
    char *stage = sidecar(destination, STAGING_SUFFIX);
    char *failed = sidecar(destination, ".scfailed");
    struct stat st;
    save_convert_result_t result = SAVE_CONVERT_IO_ERROR;
    uint32_t original_crc, previous_crc = 0;
    size_t previous_size = 0;
    if (!previous || !journal || !stage || !failed || !save_converter_source_size(actual) ||
        save_converter_fingerprint(backup, actual, &original_crc) != SAVE_CONVERT_OK) goto done;
    int status = path_status(destination, &st);
    if (status < 0 || (status == 1 && !S_ISREG(st.st_mode))) goto done;
    if (status == 1) {
        if (st.st_size < 0 || st.st_size > (off_t)SAVE_CONVERTER_MAX_SIZE ||
            path_status(previous, &st) != 0) { result = SAVE_CONVERT_CONFLICT; goto done; }
        if (path_status(destination, &st) != 1) goto done;
        previous_size = (size_t)st.st_size;
        if (save_converter_fingerprint(destination, previous_size, &previous_crc) != SAVE_CONVERT_OK) goto done;
    }
    int staged = path_status(stage, &st);
    if (staged < 0 || (staged == 1 && (!S_ISREG(st.st_mode) || path_status(failed, &st) != 0))) {
        result = SAVE_CONVERT_CONFLICT; goto done;
    }
    int marked = path_status(journal, &st);
    if (marked < 0 || (marked == 1 && !S_ISREG(st.st_mode))) goto done;
    result = check_space(actual);
    if (result != SAVE_CONVERT_OK) goto done;
    if (!marked && !start_journal(journal)) { result = SAVE_CONVERT_RECOVERY; goto done; }
    // Preserve an interrupted output before reusing the staging pathname.
    if (staged == 1 && f_rename(strip_fs_prefix(stage), strip_fs_prefix(failed)) != FR_OK) {
        result = SAVE_CONVERT_RECOVERY; goto done;
    }
    // Copy the backup, never consume it: even corruption of the final
    // rename cannot destroy the only remaining copy of the original.
    int fd = open(stage, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) { result = SAVE_CONVERT_RECOVERY; goto done; }
    FILE *output = fdopen(fd, "wb");
    if (!output) { close(fd); result = SAVE_CONVERT_RECOVERY; goto done; }
    result = transform(backup, output, NULL, actual, actual, SAVE_ORDER_KEEP);
    if (fclose(output) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (result != SAVE_CONVERT_OK || !fingerprint_matches(stage, actual, original_crc) ||
        !fingerprint_matches(backup, actual, original_crc) ||
        (status == 1 && !fingerprint_matches(destination, previous_size, previous_crc))) {
        result = SAVE_CONVERT_RECOVERY; goto done;
    }
    if (status == 1 && f_rename(strip_fs_prefix(destination), strip_fs_prefix(previous)) != FR_OK) {
        result = SAVE_CONVERT_RECOVERY; goto done;
    }
    if (f_rename(strip_fs_prefix(stage), strip_fs_prefix(destination)) != FR_OK) {
        result = SAVE_CONVERT_RECOVERY;
        if (status == 1 && path_status(destination, &st) == 0 &&
            f_rename(strip_fs_prefix(previous), strip_fs_prefix(destination)) == FR_OK &&
            fingerprint_matches(destination, previous_size, previous_crc) &&
            fingerprint_matches(backup, actual, original_crc) && !marked && !staged &&
            unlink(stage) == 0 && unlink(journal) == 0) result = SAVE_CONVERT_IO_ERROR;
        goto done;
    }
    if (!fingerprint_matches(destination, actual, original_crc) ||
        !fingerprint_matches(backup, actual, original_crc) ||
        (status == 1 && !fingerprint_matches(previous, previous_size, previous_crc))) {
        // Keep the valid backup and prior save, block launch until recovery.
        result = SAVE_CONVERT_RECOVERY; goto done;
    }
    result = unlink(journal) == 0 ? SAVE_CONVERT_OK : SAVE_CONVERT_RECOVERY;
done:
    free(previous); free(journal); free(stage); free(failed); free(destination);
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
        case SAVE_CONVERT_RECOVERY: return "Recovery files present; inspect before retrying";
        case SAVE_CONVERT_AMBIGUOUS: return "Multiple matching saves; use file properties";
        case SAVE_CONVERT_VERIFY_ERROR: return "Read-back verification failed; original kept";
        case SAVE_CONVERT_CHANGED: return "Source changed; retry from preview";
        case SAVE_CONVERT_NO_SPACE: return "Not enough free SD space";
        default: return "Save conversion failed (storage error)";
    }
}
