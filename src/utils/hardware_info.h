#ifndef UTILS_HARDWARE_INFO_H__
#define UTILS_HARDWARE_INFO_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    unsigned free_pages;
    unsigned total_pages;
    unsigned used_notes;
    unsigned total_notes;
} hardware_pak_usage_t;

/* Read exactly size bytes from bank zero; return false on any failure. */
typedef bool (*hardware_pak_reader_t)(void *context, uint16_t address, void *data, size_t size);

/* Read allocation metadata only; never mount, repair, or write the Pak. */
bool hardware_pak_usage(hardware_pak_reader_t read, void *context, hardware_pak_usage_t *usage);

typedef enum {
    HARDWARE_USAGE_NORMAL,
    HARDWARE_USAGE_WARNING,
    HARDWARE_USAGE_CRITICAL,
} hardware_usage_level_t;

unsigned hardware_usage_percent(uint64_t used, uint64_t total);
hardware_usage_level_t hardware_usage_level(unsigned percent);

/* Create a uniquely named report without overwriting existing files. */
bool hardware_report_write(const char *directory, const char *report, char *path, size_t path_size);

#endif
