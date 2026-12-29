#ifndef SAVE_CONVERTER_H__
#define SAVE_CONVERTER_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SAVE_CONVERTER_MAX_SIZE (128u * 1024u)
#define SAVE_CONVERTER_RETROARCH_SIZE 0x48800u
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
    SAVE_CONVERT_AMBIGUOUS,
    SAVE_CONVERT_VERIFY_ERROR,
    SAVE_CONVERT_CHANGED,
    SAVE_CONVERT_NO_SPACE,
} save_convert_result_t;

typedef enum {
    SAVE_ORDER_KEEP = 0,
    SAVE_ORDER_SWAP_BYTES = 1,
    SAVE_ORDER_SWAP_HALVES = 2,
    SAVE_ORDER_REVERSE_WORD = 3,
} save_convert_order_t;

// Export presets describe the actual cartridge memory, not an extension guessed
// from the file size. A native source must match the ROM's effective save type.
typedef enum {
    SAVE_EXPORT_EEPROM_4K,
    SAVE_EXPORT_EEPROM_16K,
    SAVE_EXPORT_SRAM_256K,
    SAVE_EXPORT_SRAM_BANKED,
    SAVE_EXPORT_SRAM_1M,
    SAVE_EXPORT_FLASHRAM,
    SAVE_EXPORT_TYPE_COUNT
} save_export_type_t;

typedef enum {
    SAVE_EXPORT_GOPHER64,
    SAVE_EXPORT_MUPEN64PLUS_LE,
    SAVE_EXPORT_RETROARCH_LE,
    SAVE_EXPORT_RETROARCH_MERGE_LE,
    SAVE_EXPORT_PROFILE_COUNT
} save_export_profile_t;

typedef struct {
    size_t source_size, output_size;
    save_convert_order_t order;
    const char *extension;
    const char *folder;
    const char *name;
} save_export_plan_t;

bool save_converter_export_plan(save_export_type_t type, save_export_profile_t profile,
    save_export_plan_t *plan);
char *save_converter_export_path(const char *source, save_export_type_t type,
    save_export_profile_t profile);
save_convert_result_t save_converter_export(char *source, size_t actual,
    save_export_type_t type, save_export_profile_t profile);

// CRC32 of exact-size file; used across previews, transactions and publication.
save_convert_result_t save_converter_fingerprint(const char *path, size_t size, uint32_t *crc);
save_convert_result_t save_converter_validate_native(char *path, size_t target);
bool save_converter_source_compatible(const char *path, size_t target, save_export_type_t type);
char *save_converter_merge_template(const char *source);
save_convert_result_t save_converter_merge_validate(const char *source, uint32_t *crc);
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
// Returned paths are heap allocated; caller frees.
char *save_converter_install_path(const char *source);
char *save_converter_backup_destination(const char *backup);
char *save_converter_copy_path(const char *source);
save_convert_result_t save_converter_install(char *source, char *destination, size_t actual,
    size_t target, save_convert_order_t order, bool allow_replace, save_export_type_t type);
save_convert_result_t save_converter_find_import(char *destination, const char *sibling,
    size_t target, save_export_type_t type, size_t *actual, char **source);
save_convert_result_t save_converter_restore(char *backup, size_t actual);
const char *save_converter_order_name(save_convert_order_t order);
char *save_converter_error(save_convert_result_t result);

#endif
