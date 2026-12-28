#include "directory_reader.h"

#include <stdlib.h>
#include <string.h>

int directory_reader_open(directory_reader_t *reader, const char *path) {
    memset(reader, 0, sizeof(*reader));
    reader->fat = strncmp(path, "sd:/", 4) == 0;
    if (reader->fat) {
        /* flashcart_init mounts SD before other filesystems. ED64 Pro also
         * explicitly requires volume 0. Use an explicit drive, not the
         * current FatFS volume, and retain the absolute UTF-8 path. */
        size_t size = strlen(path);
        char *fat_path = malloc(size); /* sd:/ -> 0:/, including NUL */
        if (!fat_path) return -2;
        fat_path[0] = '0';
        memcpy(fat_path + 1, path + 2, size - 1);
        FRESULT result = f_opendir(&reader->dir.fat_dir, fat_path);
        free(fat_path);
        if (result != FR_OK) return -2;
    }
    reader->open = true;
    return 0;
}

int directory_reader_close(directory_reader_t *reader) {
    if (!reader->open) return 0;
    reader->open = false;
    /* The SDK's generic API has no explicit close operation. Its normal
     * end-of-directory path performs backend cleanup as before. */
    if (reader->fat && f_closedir(&reader->dir.fat_dir) != FR_OK)
        return -2;
    return 0;
}

int directory_reader_next(directory_reader_t *reader, const char *path, directory_entry_t *entry) {
    if (!reader->open) return -2;
    if (reader->fat) {
        FILINFO *info = &reader->fat_info;
        FRESULT result = f_readdir(&reader->dir.fat_dir, info);
        if (result != FR_OK) {
            directory_reader_close(reader);
            return -2;
        }
        if (!info->fname[0])
            return directory_reader_close(reader) == 0 ? -1 : -2;
        *entry = (directory_entry_t) {
            .name = info->fname,
            .size = info->fsize,
            .is_directory = (info->fattrib & AM_DIR) != 0,
            .is_hidden = (info->fattrib & AM_HID) != 0,
        };
    } else {
        dir_t *info = &reader->dir.sdk_dir;
        int result = reader->started ? dir_findnext(path, info) : dir_findfirst(path, info);
        reader->started = true;
        if (result != 0) {
            directory_reader_close(reader);
            return result;
        }
        *entry = (directory_entry_t) {
            .name = info->d_name,
            .size = info->d_size,
            .is_directory = info->d_type == DT_DIR,
            .is_hidden = false,
        };
    }
    return 0;
}
