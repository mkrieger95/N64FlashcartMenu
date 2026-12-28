/**
 * @file usb_comm.c
 * @brief USB communication component implementation
 * @ingroup ui_components
 */

// NOTE: This code doesn't implement EverDrive-64 USB protocol.
//       Main use of these functions is to aid menu development
//       (for example replace files on the SD card or reboot menu).

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fatfs/ff.h>
#include <usb.h>

#include "sound.h"
#include "usb_comm.h"
#include "utils/stream_file.h"
#include "utils/utils.h"
#include "views/views.h"

#define MAX_FILE_SIZE   MiB(4)

// File commands (list-dir, stat, get-file, put-file, make-dir, delete, rename, free-space)
//
// These let a USB host manage the files on the SD card while the menu is running.
// Arguments are NUL terminated so paths may contain spaces; numbers are decimal and end with a space.
// A command may be followed by an id of the host's choosing, as in "put-file:1234".
// Every command answers with any data in DATATYPE_RAWBINARY packets, followed by one
// DATATYPE_TEXT packet that repeats the command and id: "put-file:1234:ok\n" or
// "put-file:1234:error:<FatFs result code>\n". Debug output shares the channel, so this
// lets the host tell a reply from other text, and from the reply to an earlier request.

#define MAX_REQUEST_LENGTH (64)
#define MAX_PATH_LENGTH (512)
#define DATA_CHUNK_SIZE (4096) // Small enough to be sent well within the USB write timeout
#define MAX_DELETE_DEPTH (16)

/** @brief The supported USB commands structure. */
typedef struct {
    /** @brief The command identifier. */
    const char *id;

    /** @brief The command operation. */
    void (*op) (menu_t *menu);
} usb_comm_command_t;

/** Remaining bytes in the current packet, never read into the next command. */
static int packet_remaining;

/**
 * @brief Get a character from the USB input.
 * 
 * @return int The character read, or -1 if no character is available.
 */
static int usb_comm_get_char (void) {
    unsigned char c;

    if (packet_remaining <= 0) {
        return -1;
    }

    usb_read(&c, sizeof(c));
    --packet_remaining;

    return (int) (c);
}

/**
 * @brief Read a string from the USB input.
 * 
 * @param string Buffer to store the string.
 * @param length Maximum length of the string.
 * @param end Character indicating the end of the string.
 * @return The terminator actually read (end or NUL), or -1 on error.
 */
static int usb_comm_read_string (char *string, int length, char end) {
    for (int i = 0; i < length; i++) {
        int c = usb_comm_get_char();
        if (c < 0) return -1;
        if (c == '\0' || c == end) {
            string[i] = '\0';
            return c;
        }
        string[i] = (char) c;
    }
    return -1;
}

/** Parse only unsigned decimal digits, checking overflow before arithmetic. */
static bool parse_decimal (const char *text, uint64_t *value) {
    uint64_t number = 0;
    if (!*text) return false;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return false;
        unsigned digit = *text - '0';
        if (number > (UINT64_MAX - digit) / 10) return false;
        number = number * 10 + digit;
    }
    *value = number;
    return true;
}

static bool path_separator (char c) {
    return c == '/' || c == '\\';
}

/** Require an unambiguous non-root FatFs target. Both slash styles and an
 * optional numeric drive prefix are accepted. FatFs trims trailing spaces and
 * dots and treats control characters as terminators; reject those aliases. */
static bool valid_mutation_path (const char *path, bool allow_drive) {
    if (allow_drive && path[0] >= '0' && path[0] <= '9' && path[1] == ':') {
        path += 2;
    }
    bool has_component = false;
    while (*path) {
        while (path_separator(*path)) ++path;
        if (!*path) break;
        const char *start = path;
        while (*path && !path_separator(*path)) {
            unsigned char c = (unsigned char) *path++;
            if (c < ' ' || c == 0x7f || c == ':') return false;
        }
        if (path == start || path[-1] == '.' || path[-1] == ' ') return false;
        has_component = true;
    }
    return has_component;
}

/**
 * @brief Send an error message over USB.
 * 
 * @param message The error message.
 */
static void usb_comm_send_error (const char *message) {
    usb_purge();
    usb_write(DATATYPE_TEXT, message, strlen(message));
}

/**
 * @brief Reboot the system.
 * 
 * @param menu Pointer to the menu structure.
 */
static void command_reboot (menu_t *menu) {
    // The uploader overwrites SDRAM (including DFS) before sending this command;
    // stop audio immediately so the mixer stops reading from overwritten ROM data.
    sound_deinit();
    menu->next_mode = MENU_MODE_BOOT;

    menu->boot_params->device_type = BOOT_DEVICE_TYPE_ROM;
    menu->boot_params->tv_type = BOOT_TV_TYPE_PASSTHROUGH;
    menu->boot_params->detect_cic_seed = true;
    menu->boot_params->cheat_list = NULL;
    menu->boot_params->clear_rdram = false;
}

/**
 * @brief Receive a file over USB and save it to the storage.
 * 
 * @param menu Pointer to the menu structure.
 */
static void command_receive_file (menu_t *menu) {
    FILE *f;
    char buffer[256];
    uint8_t data[8192];
    char length[24];
    uint64_t declared;

    if (usb_comm_read_string(buffer, sizeof(buffer), ' ') != ' ' ||
        !valid_mutation_path(buffer, false)) {
        return usb_comm_send_error("Invalid path argument\n");
    }

    if (usb_comm_get_char() != '@') {
        return usb_comm_send_error("Invalid argument\n");
    }

    if (usb_comm_read_string(length, sizeof(length), '@') != '@' ||
        !parse_decimal(length, &declared)) {
        return usb_comm_send_error("Invalid file length argument\n");
    }

    if (stream_file_mutation_blocked(menu->browser.archive)) {
        return usb_comm_send_error("Storage is busy streaming a file or archive\n");
    }

    if (declared > MAX_FILE_SIZE) {
        return usb_comm_send_error("File size too big\n");
    }

    // usb_read() has no short-read result. Validate the complete declared
    // payload and its terminator are present before opening/truncating storage.
    int available = packet_remaining;
    if ((uint64_t) available < declared + 1) {
        return usb_comm_send_error("Incomplete file data\n");
    }

    // Inspect the terminal byte without allocating a file-sized buffer.
    // 64Drive can re-poll hardware when the final byte is consumed, so don't
    // consume the last byte early on that cart; validate it after the write.
    if (usb_getcart() != CART_64DRIVE || (uint64_t) available > declared + 1) {
        usb_skip((int) declared);
        unsigned char terminator;
        usb_read(&terminator, 1);
        usb_rewind((int) declared + 1);
        if (terminator != '\0') {
            return usb_comm_send_error("Invalid token at the end of data stream\n");
        }
    }

    path_t *path = path_init(menu->storage_prefix, buffer);

    if ((f = fopen(path_get(path), "wb")) == NULL) {
        path_free(path);
        return usb_comm_send_error("Couldn't create file\n");
    }
    setbuf(f, NULL);
    path_free(path);

    int remaining = (int) declared;

    while (remaining > 0) {
        int block_size = MIN(remaining, sizeof(data));
        usb_read(data, block_size);
        packet_remaining -= block_size;
        if (fwrite(data, 1, block_size, f) != block_size) {
            fclose(f);
            return usb_comm_send_error("Couldn't write all required data to the file\n");
        }
        remaining -= block_size;
    }

    if (fclose(f)) {
        return usb_comm_send_error("Couldn't flush data to the file\n");
    }

    if (usb_comm_get_char() != '\0') {
        return usb_comm_send_error("Invalid token at the end of data stream\n");
    }
}

/** @brief The command being handled, with its id if it was given one. */
static char request[MAX_REQUEST_LENGTH];

/**
 * @brief Send the result of a file command.
 *
 * @param result FatFs result code.
 */
static void usb_comm_send_result (FRESULT result) {
    char message[MAX_REQUEST_LENGTH + 32];
    int length = (result == FR_OK)
        ? sprintf(message, "%s:ok\n", request)
        : sprintf(message, "%s:error:%d\n", request, (int) (result));
    usb_purge();
    usb_write(DATATYPE_TEXT, message, length);
}

/**
 * @brief Read a decimal number, terminated by a space, from the USB input.
 *
 * @param value Pointer to store the number.
 * @return true if the number could not be read, false otherwise.
 */
static bool usb_comm_read_number (uint64_t *value) {
    char buffer[24];
    return usb_comm_read_string(buffer, sizeof(buffer), ' ') != ' ' ||
           !parse_decimal(buffer, value);
}

/**
 * @brief Format a directory entry as "attributes size date time name".
 *
 * @param buffer Buffer to store the line.
 * @param info FatFs file information.
 * @return int Length of the line.
 */
static int format_entry (char *buffer, FILINFO *info) {
    return sprintf(
        buffer,
        "%u %llu %u %u %s\n",
        info->fattrib,
        (unsigned long long) (info->fsize),
        info->fdate,
        info->ftime,
        info->fname
    );
}

/**
 * @brief List a directory.
 *
 * Arguments: <path>\0. The data is one line for each entry, in the format of format_entry().
 *
 * @param menu Pointer to the menu structure.
 */
static void command_list_dir (menu_t *menu) {
    char path[MAX_PATH_LENGTH];
    char data[DATA_CHUNK_SIZE];
    int length = 0;
    DIR dir;
    FILINFO info;

    if (usb_comm_read_string(path, sizeof(path), '\0') != '\0') {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }
    usb_purge();

    FRESULT result = f_opendir(&dir, path);
    if (result != FR_OK) {
        return usb_comm_send_result(result);
    }

    while (((result = f_readdir(&dir, &info)) == FR_OK) && (info.fname[0] != '\0')) {
        if (length > (sizeof(data) - sizeof(info.fname) - 64)) {
            if (usb_write(DATATYPE_RAWBINARY, data, length) != 1) {
                f_closedir(&dir);
                return;
            }
            length = 0;
        }
        length += format_entry(data + length, &info);
    }

    f_closedir(&dir);

    if ((result == FR_OK) && (length > 0) && (usb_write(DATATYPE_RAWBINARY, data, length) != 1)) {
        return;
    }

    usb_comm_send_result(result);
}

/**
 * @brief Get the information about one file or directory.
 *
 * Arguments: <path>\0. The data is one line in the format of format_entry().
 *
 * @param menu Pointer to the menu structure.
 */
static void command_stat (menu_t *menu) {
    char path[MAX_PATH_LENGTH];
    char data[sizeof(((FILINFO *) (NULL))->fname) + 64];
    FILINFO info;

    if (usb_comm_read_string(path, sizeof(path), '\0') != '\0') {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }
    usb_purge();

    FRESULT result = f_stat(path, &info);
    if ((result == FR_OK) && (usb_write(DATATYPE_RAWBINARY, data, format_entry(data, &info)) != 1)) {
        return;
    }

    usb_comm_send_result(result);
}

/**
 * @brief Send a part of a file to the USB host.
 *
 * Arguments: <offset> <length> <path>\0. The data is shorter than the length at the end of the file.
 *
 * @param menu Pointer to the menu structure.
 */
static void command_send_file (menu_t *menu) {
    char path[MAX_PATH_LENGTH];
    uint8_t data[DATA_CHUNK_SIZE];
    uint64_t offset;
    uint64_t remaining;
    FIL file;

    if (usb_comm_read_number(&offset) || usb_comm_read_number(&remaining) ||
        offset > (uint64_t) ((FSIZE_t) -1)) {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }
    if (usb_comm_read_string(path, sizeof(path), '\0') != '\0') {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }
    usb_purge();

    FRESULT result = f_open(&file, path, FA_READ);
    if (result != FR_OK) {
        return usb_comm_send_result(result);
    }

    result = f_lseek(&file, offset);

    while ((result == FR_OK) && (remaining > 0)) {
        UINT block_size = MIN(remaining, sizeof(data));
        UINT bytes_read;
        result = f_read(&file, data, block_size, &bytes_read);
        if ((result != FR_OK) || (bytes_read == 0)) {
            break;
        }
        if (usb_write(DATATYPE_RAWBINARY, data, bytes_read) != 1) {
            f_close(&file);
            return;
        }
        remaining -= bytes_read;
    }

    f_close(&file);

    usb_comm_send_result(result);
}

/**
 * @brief Write a part of a file from the USB host.
 *
 * Arguments: <offset> <path>\0, then the data. Offset 0 makes a new file.
 *
 * @param menu Pointer to the menu structure.
 */
static void command_put_file (menu_t *menu) {
    char path[MAX_PATH_LENGTH];
    uint8_t data[DATA_CHUNK_SIZE];
    uint64_t offset;
    FIL file;

    if (usb_comm_read_number(&offset)) {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }
    if (usb_comm_read_string(path, sizeof(path), '\0') != '\0' ||
        !valid_mutation_path(path, true)) {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }

    // FatFs does not reliably protect open files from mutation.
    if (stream_file_mutation_blocked(menu->browser.archive)) {
        return usb_comm_send_result(FR_LOCKED);
    }

    // The rest of the packet is the data. Offset 0 starts a new file, anything else continues one.
    int remaining = packet_remaining;

    uint64_t max_size = (uint64_t) ((FSIZE_t) -1);
    if (offset > max_size || (uint64_t) remaining > max_size - offset) {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }

    FRESULT result = f_open(&file, path, FA_WRITE | ((offset == 0) ? FA_CREATE_ALWAYS : FA_OPEN_EXISTING));
    if (result != FR_OK) {
        return usb_comm_send_result(result);
    }

    // Opening an existing file for writing is non-truncating, but f_lseek()
    // may allocate clusters past EOF. Only permit in-file writes or appends.
    if (offset > f_size(&file) ||
        (file.obj.fs->fs_type != FS_EXFAT && offset + (uint64_t) remaining > UINT32_MAX)) {
        result = FR_INVALID_PARAMETER;
    } else {
        result = f_lseek(&file, (FSIZE_t) offset);
        if (result == FR_OK && f_tell(&file) != offset) {
            result = FR_DENIED;
        }
    }

    while ((result == FR_OK) && (remaining > 0)) {
        UINT block_size = MIN(remaining, sizeof(data));
        UINT bytes_written;
        usb_read(data, block_size);
        packet_remaining -= block_size;
        result = f_write(&file, data, block_size, &bytes_written);
        if ((result == FR_OK) && (bytes_written != block_size)) {
            result = FR_DENIED; // The card is full
        }
        remaining -= block_size;
    }

    FRESULT close_result = f_close(&file);

    usb_comm_send_result((result == FR_OK) ? close_result : result);
}

/**
 * @brief Make a directory.
 *
 * Arguments: <path>\0.
 *
 * @param menu Pointer to the menu structure.
 */
static void command_make_dir (menu_t *menu) {
    char path[MAX_PATH_LENGTH];

    if (usb_comm_read_string(path, sizeof(path), '\0') != '\0') {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }

    FRESULT result = f_mkdir(path);

    menu->browser.reload = true;

    usb_comm_send_result(result);
}

/**
 * @brief Delete a file, or a directory and everything in it.
 *
 * @param path Path to delete, used as a work buffer of MAX_PATH_LENGTH bytes while descending.
 * @param depth Current directory depth.
 * @return FRESULT FatFs result code.
 */
static FRESULT delete_tree (char *path, int depth) {
    DIR dir;
    FILINFO info;

    FRESULT result = f_unlink(path);

    // FR_DENIED can also mean a read-only object. Never descend into a
    // read-only directory or treat a protected regular file as a directory.
    if (result != FR_DENIED || depth >= MAX_DELETE_DEPTH) return result;
    if (f_stat(path, &info) != FR_OK || !(info.fattrib & AM_DIR) || (info.fattrib & AM_RDO)) {
        return result;
    }
    result = f_opendir(&dir, path);
    if (result != FR_OK) return result;

    size_t length = strlen(path);

    while (((result = f_readdir(&dir, &info)) == FR_OK) && (info.fname[0] != '\0')) {
        if (!strcmp(info.fname, ".") || !strcmp(info.fname, "..")) continue;
        if (strchr(info.fname, '/') || strchr(info.fname, '\\') ||
            !valid_mutation_path(info.fname, false) ||
            (length + strlen(info.fname) + 2) > MAX_PATH_LENGTH) {
            result = FR_INVALID_NAME;
            break;
        }
        path[length] = '/';
        strcpy(path + length + 1, info.fname);
        result = delete_tree(path, depth + 1);
        path[length] = '\0';
        if (result != FR_OK) {
            break;
        }
    }

    FRESULT close_result = f_closedir(&dir);
    if (result == FR_OK) result = close_result;
    return (result == FR_OK) ? f_unlink(path) : result;
}

/**
 * @brief Delete a file, or a directory and everything in it.
 *
 * Arguments: <path>\0.
 *
 * @param menu Pointer to the menu structure.
 */
static void command_delete (menu_t *menu) {
    char path[MAX_PATH_LENGTH];

    // Reject root aliases and ambiguous components before recursive mutation.
    if (usb_comm_read_string(path, sizeof(path), '\0') != '\0' || !valid_mutation_path(path, true)) {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }

    if (stream_file_mutation_blocked(menu->browser.archive)) {
        return usb_comm_send_result(FR_LOCKED);
    }

    FRESULT result = delete_tree(path, 0);

    menu->browser.reload = true;

    usb_comm_send_result(result);
}

/**
 * @brief Rename or move a file or directory.
 *
 * Arguments: <old path>\0<new path>\0.
 *
 * @param menu Pointer to the menu structure.
 */
static void command_rename (menu_t *menu) {
    char old_path[MAX_PATH_LENGTH];
    char new_path[MAX_PATH_LENGTH];

    if (usb_comm_read_string(old_path, sizeof(old_path), '\0') != '\0' ||
        usb_comm_read_string(new_path, sizeof(new_path), '\0') != '\0' ||
        !valid_mutation_path(old_path, true) || !valid_mutation_path(new_path, true)) {
        return usb_comm_send_result(FR_INVALID_PARAMETER);
    }

    if (stream_file_mutation_blocked(menu->browser.archive)) {
        return usb_comm_send_result(FR_LOCKED);
    }

    FRESULT result = f_rename(old_path, new_path);

    menu->browser.reload = true;

    usb_comm_send_result(result);
}

/**
 * @brief Get the size of the SD card and the free space.
 *
 * The data is one line: "<total bytes> <free bytes>".
 *
 * @param menu Pointer to the menu structure.
 */
static void command_free_space (menu_t *menu) {
    char data[64];
    FATFS *fs;
    DWORD free_clusters;

    usb_purge();

    FRESULT result = f_getfree("", &free_clusters, &fs);
    if (result == FR_OK) {
        uint64_t cluster_size = (uint64_t) (fs->csize) * FF_MAX_SS;
        int length = sprintf(
            data,
            "%llu %llu\n",
            (unsigned long long) ((fs->n_fatent - 2) * cluster_size),
            (unsigned long long) (free_clusters * cluster_size)
        );
        if (usb_write(DATATYPE_RAWBINARY, data, length) != 1) {
            return;
        }
    }

    usb_comm_send_result(result);
}

static usb_comm_command_t commands[] = {
    { .id = "reboot", .op = command_reboot },
    { .id = "send-file", .op = command_receive_file }, // Note that this is a crossover with the `id` related to the PC commands.
    { .id = "list-dir", .op = command_list_dir },
    { .id = "stat", .op = command_stat },
    { .id = "get-file", .op = command_send_file },
    { .id = "put-file", .op = command_put_file },
    { .id = "make-dir", .op = command_make_dir },
    { .id = "delete", .op = command_delete },
    { .id = "rename", .op = command_rename },
    { .id = "free-space", .op = command_free_space },
    { .id = NULL },
};

/**
 * @brief Poll the USB input for commands.
 * 
 * @param menu Pointer to the menu structure.
 */
void usb_comm_poll (menu_t *menu) {
    uint32_t header = usb_poll();

    if (USBHEADER_GETTYPE(header) != DATATYPE_TEXT) {
        usb_purge();
        return;
    }

    packet_remaining = USBHEADER_GETSIZE(header);
    if (packet_remaining > 0) {
        if (usb_comm_read_string(request, sizeof(request), ' ') < 0) {
            usb_comm_send_error("Command id too long\n");
        } else {
            usb_comm_command_t *cmd = commands;

            // The command ends at the ':' that starts an optional request id
            size_t cmd_id_length = strcspn(request, ":");

            while (cmd->id != NULL) {
                if ((strlen(cmd->id) == cmd_id_length) && (strncmp(cmd->id, request, cmd_id_length) == 0)) {
                    cmd->op(menu);
                    break;
                }
                cmd++;
            }

            usb_purge();

            if (cmd->id == NULL) {
                usb_comm_send_error("Unknown command\n");
            }
        }
    }
}
