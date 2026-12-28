#ifndef UTILS_DIRECTORY_READER_H__
#define UTILS_DIRECTORY_READER_H__

#include <stdbool.h>
#include <stdint.h>
#include <dir.h>
#include <fatfs/ff.h>

/* A directory entry obtained during enumeration, without a separate stat. */
typedef struct {
    char *name; /* Valid until the next read or close. */
    int64_t size;
    bool is_directory;
    bool is_hidden;
} directory_entry_t;

typedef struct {
    bool fat;
    bool open;
    bool started;
    union {
        DIR fat_dir;
        dir_t sdk_dir;
    } dir;
    FILINFO fat_info;
} directory_reader_t;

/* SD uses the menu's existing FatFS volume 0. Other mounts use SDK enumeration.
 * Return 0 on success, -1 on end of directory, -2 on error. */
int directory_reader_open(directory_reader_t *reader, const char *path);
int directory_reader_next(directory_reader_t *reader, const char *path, directory_entry_t *entry);
int directory_reader_close(directory_reader_t *reader);

#endif
