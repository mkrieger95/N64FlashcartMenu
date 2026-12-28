#include "save_converter.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

// Conservatively bound the filename in UTF-8 bytes; never truncate a stem.
static char *sidecar(const char *path, const char *suffix) {
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    size_t length = strlen(path), extra = strlen(suffix);
    if (strlen(name) + extra > 255 || length > SIZE_MAX - extra - 1) return NULL;
    char *out = malloc(length + extra + 1);
    if (out) {
        memcpy(out, path, length);
        memcpy(out + length, suffix, extra + 1);
    }
    return out;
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
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    // This converter cannot have created a backup if the suffix would not fit.
    if (strlen(name) + strlen(SAVE_CONVERTER_BACKUP_SUFFIX) > 255) return false;
    char *backup = sidecar(path, SAVE_CONVERTER_BACKUP_SUFFIX);
    if (!backup) return true;
    bool pending = path_status(backup, &st) != 0;
    free(backup);
    return pending;
}

// Read every source byte. Only trim a uniform trailing run of 0x00 or 0xff;
// reject any other data, and verify EOF/close before committing any output.
static save_convert_result_t transform(char *source, FILE *output, size_t actual,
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
        if (output && keep) {
            // All supported sizes and chunks are multiples of four.
            if (order != SAVE_ORDER_KEEP) {
                for (size_t i = 0; i < keep; i += 4) {
                    uint8_t word[4];
                    memcpy(word, buffer + i, sizeof(word));
                    for (size_t j = 0; j < 4; j++) buffer[i + j] = word[j ^ (unsigned)order];
                }
            }
            if (fwrite(buffer, 1, keep, output) != keep) {
                result = SAVE_CONVERT_IO_ERROR;
                break;
            }
        }
        offset += count;
    }
    if (result == SAVE_CONVERT_OK && (fgetc(input) != EOF || ferror(input)))
        result = SAVE_CONVERT_IO_ERROR;
    if (fclose(input) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (result == SAVE_CONVERT_OK && output && target > actual) {
        memset(buffer, 0xff, sizeof(buffer));
        for (size_t remaining = target - actual; remaining;) {
            size_t count = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
            if (fwrite(buffer, 1, count, output) != count) return SAVE_CONVERT_IO_ERROR;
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
    save_convert_result_t result = transform(path, NULL, *actual, target, SAVE_ORDER_KEEP);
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
    if ((!replace && path_status(destination, &st) != 0) ||
        (replace && path_status(backup, &st) != 0)) {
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
    result = transform(source, output, actual, target, order);
    if (fclose(output) != 0) result = SAVE_CONVERT_IO_ERROR;
    if (result != SAVE_CONVERT_OK) goto discard;
    if (path_status(stage, &st) != 1 || !S_ISREG(st.st_mode) || st.st_size != (off_t)target) {
        result = SAVE_CONVERT_IO_ERROR;
        goto discard;
    }

    // FatFs rename never overwrites an existing destination. On replacement
    // failure, try restoring the original; if that fails, retain the backup.
    if (replace && f_rename(strip_fs_prefix(source), strip_fs_prefix(backup)) != FR_OK) {
        result = SAVE_CONVERT_IO_ERROR;
        goto discard;
    }
    if (f_rename(strip_fs_prefix(stage), strip_fs_prefix(destination)) != FR_OK) {
        result = SAVE_CONVERT_IO_ERROR;
        if (replace && f_rename(strip_fs_prefix(backup), strip_fs_prefix(source)) != FR_OK)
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
    char *destination = sidecar(path, SAVE_CONVERTER_COPY_SUFFIX);
    if (!destination) return SAVE_CONVERT_UNSUPPORTED;
    save_convert_result_t result = convert(path, destination, actual, target, order, false);
    free(destination);
    return result;
}

char *save_converter_error(save_convert_result_t result) {
    switch (result) {
        case SAVE_CONVERT_OK: return "Converted successfully";
        case SAVE_CONVERT_MISSING: return "Save file is missing";
        case SAVE_CONVERT_UNSUPPORTED: return "Unsupported size or non-padding data";
        case SAVE_CONVERT_CONFLICT: return "Output, backup or temporary file exists";
        case SAVE_CONVERT_RECOVERY: return "Restore the .scbak original before retrying";
        default: return "Save conversion failed (storage error)";
    }
}
