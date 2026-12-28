#ifndef TEST_DIRECTORY_READER_DIR_H
#define TEST_DIRECTORY_READER_DIR_H
#include <stdint.h>
#define DT_REG 1
#define DT_DIR 2
typedef struct {
    char d_name[256];
    int d_type;
    int64_t d_size;
    uint32_t d_cookie;
} dir_t;
int dir_findfirst(const char *path, dir_t *dir);
int dir_findnext(const char *path, dir_t *dir);
#endif
