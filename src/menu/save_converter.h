#ifndef SAVE_CONVERTER_H__
#define SAVE_CONVERTER_H__

#include <stdbool.h>
#include <stddef.h>

#define SAVE_CONVERTER_MAX_SIZE (128u * 1024u)
#define SAVE_CONVERTER_BACKUP_SUFFIX ".scbak"
#define SAVE_CONVERTER_COPY_SUFFIX ".converted.sav"

typedef enum {
    SAVE_CONVERT_OK,
    SAVE_CONVERT_MISSING,
    SAVE_CONVERT_READY,
    SAVE_CONVERT_UNSUPPORTED,
    SAVE_CONVERT_CONFLICT,
    SAVE_CONVERT_RECOVERY,
    SAVE_CONVERT_IO_ERROR,
} save_convert_result_t;

typedef enum {
    SAVE_ORDER_KEEP = 0,
    SAVE_ORDER_SWAP_BYTES = 1,
    SAVE_ORDER_SWAP_HALVES = 2,
    SAVE_ORDER_REVERSE_WORD = 3,
} save_convert_order_t;

bool save_converter_source_size(size_t size);
bool save_converter_target_size(size_t size);

// Check whether a known-size save has removable uniform 00/FF trailing padding.
save_convert_result_t save_converter_probe(char *path, size_t target, size_t *actual);
// Check for a missing original with a retained conversion backup.
bool save_converter_recovery_pending(char *path);
// Replace only a padded save confirmed by the user, keeping the original backup.
save_convert_result_t save_converter_replace(char *path, size_t actual, size_t target);
// Create a separate converted copy; never overwrite the source or a destination.
save_convert_result_t save_converter_copy(char *path, size_t actual, size_t target, save_convert_order_t order);
char *save_converter_error(save_convert_result_t result);

#endif
