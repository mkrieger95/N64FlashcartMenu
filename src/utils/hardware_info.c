#include "hardware_info.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define PAK_PAGE_SIZE 256
#define PAK_PAGES_PER_BANK 128
#define PAK_MAX_BANKS 62
#define PAK_NOTE_SIZE 32
#define PAK_NOTES 16

static uint16_t read_be16(const uint8_t *p) {
    return ((uint16_t)p[0] << 8) | p[1];
}

static bool fat_valid(const uint8_t *fat, unsigned reserved) {
    uint8_t sum = 0;
    for (unsigned i = reserved * 2; i < PAK_PAGE_SIZE; i++)
        sum += fat[i];
    return sum == fat[1];
}

bool hardware_pak_usage(hardware_pak_reader_t read, void *context, hardware_pak_usage_t *usage) {
    *usage = (hardware_pak_usage_t){0};
    uint8_t data[PAK_NOTE_SIZE * PAK_NOTES];
    const uint16_t ids[] = {0x20, 0x60, 0x80, 0xc0};
    unsigned banks = 0;

    /* Controller Pak ID sectors and per-bank FAT checksums follow the
       filesystem layout used by libdragon's cpakfs. Read checked blocks
       directly because cpakfs_get_stats can dereference a failed note read
       in the SDK version pinned by this menu. No mounting or probing. */
    for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        if (!read(context, ids[i], data, 32))
            return false;
        uint16_t sum = 0;
        for (unsigned j = 0; j < 28; j += 2)
            sum += read_be16(data + j);
        if (data[26] >= 1 && data[26] <= PAK_MAX_BANKS &&
            sum == read_be16(data + 28) &&
            (uint16_t)(0xfff2u - sum) == read_be16(data + 30)) {
            banks = data[26];
            break;
        }
    }
    if (!banks)
        return false;

    unsigned reserved = 3 + 2 * banks;
    hardware_pak_usage_t result = {.total_notes = PAK_NOTES};
    for (unsigned b = 0; b < banks; b++) {
        unsigned first = b == 0 ? reserved : 1;
        if (!read(context, 0x100 + b * PAK_PAGE_SIZE, data, PAK_PAGE_SIZE))
            return false;
        if (!fat_valid(data, first)) {
            if (!read(context, 0x100 + (banks + b) * PAK_PAGE_SIZE, data, PAK_PAGE_SIZE) ||
                !fat_valid(data, first))
                return false;
        }
        result.total_pages += PAK_PAGES_PER_BANK - first;
        for (unsigned p = first; p < PAK_PAGES_PER_BANK; p++) {
            unsigned target_bank = data[2 * p], target_page = data[2 * p + 1];
            if (target_bank == 0 && target_page == 3) {
                result.free_pages++;
            } else if (!(target_bank == 0 && target_page == 1) &&
                (target_bank >= banks || target_page >= PAK_PAGES_PER_BANK ||
                 target_page < (target_bank == 0 ? reserved : 1))) {
                return false;
            }
        }
    }

    if (!read(context, 0x100 + 2 * banks * PAK_PAGE_SIZE, data, sizeof(data)))
        return false;
    for (unsigned i = 0; i < PAK_NOTES; i++)
        if (data[i * PAK_NOTE_SIZE + 8] & 2)
            result.used_notes++;
    *usage = result;
    return true;
}

unsigned hardware_usage_percent(uint64_t used, uint64_t total) {
    if (!total) return 0;
    if (used >= total) return 100;
    return (unsigned)((double)used / (double)total * 100.0 + 0.5);
}

hardware_usage_level_t hardware_usage_level(unsigned percent) {
    return percent >= 95 ? HARDWARE_USAGE_CRITICAL :
        percent >= 80 ? HARDWARE_USAGE_WARNING : HARDWARE_USAGE_NORMAL;
}

bool hardware_report_write(const char *directory, const char *report, char *path, size_t path_size) {
    for (unsigned i = 0; i <= 999; i++) {
        int n = i ? snprintf(path, path_size, "%s/hardware-info-%03u.txt", directory, i) :
            snprintf(path, path_size, "%s/hardware-info.txt", directory);
        if (n < 0 || (size_t)n >= path_size)
            return false;
        int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
        if (fd < 0) {
            if (errno == EEXIST) continue;
            return false;
        }

        size_t left = strlen(report);
        const char *p = report;
        bool success = true;
        while (left) {
            ssize_t written = write(fd, p, left);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) {
                success = false;
                break;
            }
            p += written;
            left -= written;
        }
        if (close(fd) != 0) success = false;
        if (!success) unlink(path); // Best effort: remove only our new partial file.
        return success;
    }
    return false;
}
