#include <errno.h>
#include <miniz.h>
#include <miniz_zip.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "../browser_cover_grid.h"
#include "../cart_load.h"
#include "../fonts.h"
#include "../ui_components/constants.h"
#include "../zip_entry_count.h"
#include "utils/fs.h"
#include "views.h"
#include "../sound.h"

static const char *archive_extensions[] = { "zip", NULL };
static const char *cheat_extensions[] = {"cht", "datel", NULL};
static const char *disk_extensions[] = { "ndd", NULL };
static const char *emulator_extensions[] = { "nes", "sfc", "smc", "gb", "gbc", "sms", "gg", "sg", "chf", "rzx", "mx1", "mx2", "emu", NULL };
static const char *image_extensions[] = { "png", "jpg", "jpeg", NULL };
static const char *music_extensions[] = { "mp3", NULL };
static const char *n64_rom_extensions[] = { "z64", "n64", "v64", "rom", NULL };
static const char *patch_extensions[] = { "bps", "ips", "aps", "ups", "xdelta", "vcdiff", NULL };
static const char *save_extensions[] = { "sav", "eep", "sra", "srm", "fla", NULL };
static const char *text_extensions[] = { "txt", "ini", "yml", "yaml", NULL };
static const char *rom_meta_extensions[] = { "meta", "metadata", NULL };

#define ARCHIVE_MAX_ENTRIES_JUMPER_PAK 512
// Fixed cap keeps memory use predictable on 4MB systems when scanning huge folders.
#define DIRECTORY_MAX_ENTRIES_JUMPER_PAK 1024

static bool archive_entry_limit_exceeded = false;
static bool archive_entry_precheck_failed = false;
static bool directory_entry_limit_exceeded = false;

static const char *hidden_root_paths[] = {
    "/menu.bin",
    "/menu",
    "/N64FlashcartMenu.n64",
    "/ED64",
    "/ED64P",
    "/sc64menu.n64",
    // Windows garbage
    "/System Volume Information",
    // macOS garbage
    "/.fseventsd",
    "/.Spotlight-V100",
    "/.Trashes",
    "/.VolumeIcon.icns",
    "/.metadata_never_index",
    NULL,
};

struct substr { const char *str; size_t len; };
#define substr(str) ((struct substr){ str, sizeof(str) - 1 })

static const struct substr hidden_basenames[] = {
    substr("desktop.ini"), // Windows Explorer settings
    substr("Thumbs.db"),   // Windows Explorer thumbnails
    substr(".DS_Store"),   // macOS Finder settings
};
#define HIDDEN_BASENAMES_COUNT (sizeof(hidden_basenames) / sizeof(hidden_basenames[0]))

static const struct substr hidden_prefixes[] = {
    substr("._"), // macOS "AppleDouble" metadata files
};
#define HIDDEN_PREFIXES_COUNT (sizeof(hidden_prefixes) / sizeof(hidden_prefixes[0]))

// static bool file_is_fat_hidden (const char *full_path) {
//     struct stat st;
    
//     if (stat(full_path, &st) == 0) {
//         return FAT_ATTR_IS_HID(&st);
//     }
    
//     return false;
// }

static bool path_is_hidden (path_t *path) {
    char *stripped_path = strip_fs_prefix(path_get(path));

    // Check for hidden files based on full path
    for (size_t i = 0; hidden_root_paths[i] != NULL; i++) {
        if (strcmp(stripped_path, hidden_root_paths[i]) == 0) {
            return true;
        }
    }

    char *basename = file_basename(stripped_path);
    size_t basename_len = strlen(basename);

    // Check for hidden files based on filename
    for (size_t i = 0; i < HIDDEN_BASENAMES_COUNT; i++) {
        if (basename_len == hidden_basenames[i].len &&
            strncmp(basename, hidden_basenames[i].str, hidden_basenames[i].len) == 0) {
            return true;
        }
    }
    
    // Check for hidden files based on filename prefix
    for (size_t i = 0; i < HIDDEN_PREFIXES_COUNT; i++) {
        if (basename_len > hidden_prefixes[i].len &&
            strncmp(basename, hidden_prefixes[i].str, hidden_prefixes[i].len) == 0) {
            return true;
        }
    }

    // if (file_is_fat_hidden(path_get(path))) {
    //     return true;
    // }

    return false;
}

static int compare_entry (const void *pa, const void *pb) {
    entry_t *a = (entry_t *) (pa);
    entry_t *b = (entry_t *) (pb);

    if (a->type != b->type) {
        if (a->type == ENTRY_TYPE_DIR) {
            return -1;
        } else if (b->type == ENTRY_TYPE_DIR) {
            return 1;
        } else if (a->type == ENTRY_TYPE_ARCHIVE) {
            return -1;
        } else if (b->type == ENTRY_TYPE_ARCHIVE) {
            return 1;
        } else if (a->type == ENTRY_TYPE_DISK) {
            return -1;
        } else if (b->type == ENTRY_TYPE_DISK) {
            return 1;
        } else if (a->type == ENTRY_TYPE_EMULATOR) {
            return -1;
        } else if (b->type == ENTRY_TYPE_EMULATOR) {
            return 1;
        } else if (a->type == ENTRY_TYPE_IMAGE) {
            return -1;
        } else if (b->type == ENTRY_TYPE_IMAGE) {
            return 1;
        } else if (a->type == ENTRY_TYPE_MUSIC) {
            return -1;
        } else if (b->type == ENTRY_TYPE_MUSIC) {
            return 1;
        } else if (a->type == ENTRY_TYPE_ROM) {
            return -1;
        } else if (b->type == ENTRY_TYPE_ROM) {
            return 1;
        } else if (a->type == ENTRY_TYPE_ROM_CHEAT) {
            return -1;
        } else if (b->type == ENTRY_TYPE_ROM_CHEAT) {
            return 1;
        } else if (a->type == ENTRY_TYPE_ROM_PATCH) {
            return -1;
        } else if (b->type == ENTRY_TYPE_ROM_PATCH) {
            return 1;
        } else if (a->type == ENTRY_TYPE_SAVE) {
            return -1;
        } else if (b->type == ENTRY_TYPE_SAVE) {
            return 1;
        } else if (a->type == ENTRY_TYPE_TEXT) {
            return -1;
        } else if (b->type == ENTRY_TYPE_TEXT) {
            return 1;
        } else if (a->type == ENTRY_TYPE_ROM_META) {
            return -1;
        } else if (b->type == ENTRY_TYPE_ROM_META) {
            return 1;
        }
    }

    return strcasecmp((const char *) (a->name), (const char *) (b->name));
}

// The page owns all thumbnail surfaces. There is at most one in-flight
// decode, and its callback owner remains alive until completion or abort.
static struct {
    int start;
    int slots;
    int selected;
    unsigned settle;
    bool attempted[COVER_GRID_MAX_SLOTS];
    component_boxart_t *art[COVER_GRID_MAX_SLOTS];
    rdpq_paragraph_t *label;
} cover_grid = { .start = -1, .selected = -1 };

void view_browser_free_cover_grid(void) {
    for (int i = 0; i < COVER_GRID_MAX_SLOTS; i++) {
        ui_components_boxart_free(cover_grid.art[i]);
    }
    free(cover_grid.label);
    memset(&cover_grid, 0, sizeof(cover_grid));
    cover_grid.start = -1;
    cover_grid.selected = -1;
}

static bool cover_grid_enabled(const menu_t *menu) {
    return menu->settings.browser_cover_grid && !menu->browser.archive &&
        !menu->load.rom_patch_selecting_rom;
}

static component_boxart_t *cover_grid_load_art(menu_t *menu, entry_t *entry) {
    if (entry->size < 64) return NULL;
    path_t *path = path_clone_push(menu->browser.directory, entry->name);
    if (!path) return NULL;
    FILE *file = fopen(path_get(path), "rb");
    path_free(path);
    if (!file) return NULL;
    uint8_t raw[64];
    size_t bytes = fread(raw, 1, sizeof(raw), file);
    fclose(file);
    char code[5], title[21];
    if (bytes != sizeof(raw) || !cover_grid_rom_identity(raw, code, title)) return NULL;
    return ui_components_boxart_init_sized(menu->storage_prefix, code, title,
        IMAGE_BOXART_FRONT, COVER_GRID_ART_WIDTH, COVER_GRID_ART_HEIGHT);
}

static void cover_grid_update(menu_t *menu, bool allow_load) {
    int columns = cover_grid_columns(is_memory_expanded());
    int slots = columns * COVER_GRID_ROWS;
    int start = cover_grid_page_start(menu->browser.selected, columns);
    if (start != cover_grid.start || slots != cover_grid.slots) {
        view_browser_free_cover_grid();
        // Release the classic file-list layout while browsing covers.
        ui_components_file_list_free();
        cover_grid.start = start;
        cover_grid.slots = slots;
    }
    if (cover_grid.selected != menu->browser.selected) {
        cover_grid.selected = menu->browser.selected;
        cover_grid.settle = 4;
    }
    if (!allow_load || menu->browser.selected < 0 || menu->browser.selected >= menu->browser.entries) return;
    if (cover_grid.settle) {
        cover_grid.settle--;
        return;
    }
    for (int i = 0; i < slots; i++) {
        if (cover_grid.art[i] && cover_grid.art[i]->loading) return;
    }
    // Try the selected game first, then the remaining visible entries.
    // Misses (including failed decodes) are cached until the page is left.
    int selected = menu->browser.selected - start;
    for (int offset = 0; offset < slots; offset++) {
        int i = (selected + offset) % slots;
        if (i < 0 || start + i >= menu->browser.entries || cover_grid.attempted[i]) continue;
        cover_grid.attempted[i] = true;
        entry_t *entry = &menu->browser.list[start + i];
        if (entry->type != ENTRY_TYPE_ROM) continue;
        cover_grid.art[i] = cover_grid_load_art(menu, entry);
        return; // At most one ROM header/path lookup per frame.
    }
}

static const char *cover_grid_type(entry_type_t type) {
    switch (type) {
        case ENTRY_TYPE_DIR: return "Folder";
        case ENTRY_TYPE_ROM: return "N64 ROM";
        case ENTRY_TYPE_DISK: return "64DD disk";
        case ENTRY_TYPE_ARCHIVE: return "Archive";
        case ENTRY_TYPE_EMULATOR: return "Emulator";
        case ENTRY_TYPE_IMAGE: return "Image";
        case ENTRY_TYPE_MUSIC: return "Audio";
        case ENTRY_TYPE_TEXT: return "Text";
        case ENTRY_TYPE_SAVE: return "Save";
        case ENTRY_TYPE_ROM_PATCH: return "Patch";
        case ENTRY_TYPE_ROM_CHEAT: return "Cheats";
        case ENTRY_TYPE_ROM_META: return "Metadata";
        default: return "File";
    }
}

static void cover_grid_filename(const char *name, int x, int y, int width) {
    // Literal filename span (not markup), bounded layout scratch reused for every tile.
    enum { LABEL_BYTES = 256 };
    if (!cover_grid.label)
        cover_grid.label = malloc(sizeof(rdpq_paragraph_t) + (LABEL_BYTES + 1) * sizeof(rdpq_paragraph_char_t));
    if (!cover_grid.label) return;
    size_t n = strlen(name);
    if (n > LABEL_BYTES) {
        n = LABEL_BYTES;
        while (n && ((unsigned char)name[n] & 0xc0) == 0x80) n--;
    }
    memset(cover_grid.label, 0, sizeof(rdpq_paragraph_t));
    cover_grid.label->capacity = LABEL_BYTES + 1;
    rdpq_paragraph_builder_begin(&(rdpq_textparms_t) {
        .width = width, .height = 22, .align = ALIGN_CENTER,
        .wrap = WRAP_ELLIPSES, .style_id = STL_DEFAULT,
    }, FNT_DEFAULT, cover_grid.label);
    rdpq_paragraph_builder_span(name, n);
    rdpq_paragraph_t *layout = rdpq_paragraph_builder_end();
    rdpq_paragraph_render(layout, x, y);
}

static void cover_grid_draw(menu_t *menu) {
    if (menu->browser.entries <= 0) {
        ui_components_file_list_draw(menu->browser.list, 0, -1, LIST_ENTRIES, true, NULL, NULL);
        return;
    }
    const int columns = cover_grid_columns(is_memory_expanded());
    const int top = VISIBLE_AREA_Y0 + TAB_HEIGHT + 8;
    const int bottom = LAYOUT_ACTIONS_SEPARATOR_Y - 22;
    const int cell_w = VISIBLE_AREA_WIDTH / columns;
    const int cell_h = (bottom - top) / COVER_GRID_ROWS;
    for (int i = 0; i < cover_grid.slots && cover_grid.start + i < menu->browser.entries; i++) {
        int index = cover_grid.start + i;
        entry_t *entry = &menu->browser.list[index];
        int x = VISIBLE_AREA_X0 + (i % columns) * cell_w + 4;
        int y = top + (i / columns) * cell_h + 3;
        int w = cell_w - 8, h = cell_h - 6;
        bool selected = index == menu->browser.selected;
        ui_components_box_draw(x, y, x + w, y + h,
            selected ? FILE_LIST_HIGHLIGHT_COLOR : TAB_INACTIVE_BACKGROUND_COLOR);
        if (selected) ui_components_border_draw(x, y, x + w, y + h);
        int art_x = x + w / 2, art_y = y + (h - 26) / 2;
        component_boxart_t *art = cover_grid.art[i];
        if (art && art->image) {
            surface_t *image = art->image;
            rdpq_mode_push();
            rdpq_set_mode_copy(true);
            rdpq_tex_blit(image, art_x - image->width / 2, art_y - image->height / 2, NULL);
            rdpq_mode_pop();
        } else {
            // Simple native type card: no bundled assets or additional texture memory.
            ui_components_box_draw(art_x - 48, art_y - 33, art_x + 48, art_y + 33, BOXART_LOADING_COLOR);
            rdpq_text_printf(&(rdpq_textparms_t) {
                .width = 96, .align = ALIGN_CENTER, .valign = VALIGN_TOP,
                .style_id = entry->type == ENTRY_TYPE_DIR ? STL_YELLOW : STL_DEFAULT,
            }, FNT_DEFAULT, art_x - 48, art_y - 9, "%s",
                art && art->loading ? "Loading..." : cover_grid_type(entry->type));
        }
        cover_grid_filename(entry->name, x + 5, y + h - 24, w - 10);
    }
    rdpq_text_printf(&(rdpq_textparms_t) {
        .width = VISIBLE_AREA_WIDTH - 16, .align = ALIGN_CENTER, .style_id = STL_DEFAULT,
    }, FNT_DEFAULT, VISIBLE_AREA_X0 + 8, bottom + 3,
        "%d / %d   |   Page %d / %d",
        (int)menu->browser.selected + 1, (int)menu->browser.entries,
        cover_grid.start / cover_grid.slots + 1,
        ((int)menu->browser.entries - 1) / cover_grid.slots + 1);
}

static void browser_list_free (menu_t *menu) {
    view_browser_free_cover_grid();
    if (menu->browser.archive) {
        mz_zip_reader_end(&menu->browser.zip);
    }
    menu->browser.archive = false;

    for (int i = menu->browser.entries - 1; i >= 0; i--) {
        free(menu->browser.list[i].name);
    }

    free(menu->browser.list);

    menu->browser.list = NULL;
    menu->browser.list_capacity = 0;
    menu->browser.entries = 0;
    menu->browser.entry = NULL;
    menu->browser.selected = -1;
}

static bool browser_list_reserve(menu_t *menu, int32_t required) {
    if (required <= menu->browser.list_capacity) {
        return false;
    }

    int32_t new_capacity = menu->browser.list_capacity > 0 ? menu->browser.list_capacity : 32;
    while (new_capacity < required) {
        int32_t growth = new_capacity / 2;
        if (growth <= 0 || new_capacity > INT32_MAX - growth) {
            return true;
        }
        new_capacity += growth;
    }

    entry_t *grown = realloc(menu->browser.list, new_capacity * sizeof(entry_t));
    if (!grown) {
        return true;
    }

    menu->browser.list = grown;
    menu->browser.list_capacity = new_capacity;
    return false;
}

static bool load_archive (menu_t *menu) {
    browser_list_free(menu);
    archive_entry_limit_exceeded = false;
    archive_entry_precheck_failed = false;

    uint64_t prechecked_entries = 0;
    if (!zip_try_read_entry_count(path_get(menu->browser.directory), &prechecked_entries)) {
        archive_entry_precheck_failed = true;
        return true;
    }

    if (!is_memory_expanded() && prechecked_entries > ARCHIVE_MAX_ENTRIES_JUMPER_PAK) {
        archive_entry_limit_exceeded = true;
        return true;
    }

    mz_zip_zero_struct(&menu->browser.zip);
    if (!mz_zip_reader_init_file(&menu->browser.zip, path_get(menu->browser.directory), 0)) {
        return true;
    }

    menu->browser.archive = true;
    int32_t zip_entries = (int32_t)mz_zip_reader_get_num_files(&menu->browser.zip);

    if (!is_memory_expanded() && zip_entries > ARCHIVE_MAX_ENTRIES_JUMPER_PAK) {
        archive_entry_limit_exceeded = true;
        browser_list_free(menu);
        return true;
    }

    menu->browser.entries = 0;

    for (int32_t i = 0; i < zip_entries; i++) {
        if (browser_list_reserve(menu, menu->browser.entries + 1)) {
            browser_list_free(menu);
            return true;
        }

        entry_t *entry = &menu->browser.list[menu->browser.entries];

        mz_zip_archive_file_stat info;
        if (!mz_zip_reader_file_stat(&menu->browser.zip, i, &info)) {
            browser_list_free(menu);
            return true;
        }

        entry->name = strdup(info.m_filename);
        if (!entry->name) {
            browser_list_free(menu);
            return true;
        }

        entry->type = ENTRY_TYPE_ARCHIVED;
        entry->size = info.m_uncomp_size;
        entry->index = i;
        menu->browser.entries++;
    }

    if (menu->browser.entries > 0) {
        menu->browser.selected = 0;
        menu->browser.entry = &menu->browser.list[menu->browser.selected];
    }

    qsort(menu->browser.list, menu->browser.entries, sizeof(entry_t), compare_entry);

    return false;
}

static bool load_directory (menu_t *menu) {
    int result;
    dir_t info;

    browser_list_free(menu);
    directory_entry_limit_exceeded = false;

    path_t *path = path_clone(menu->browser.directory);

    result = dir_findfirst(path_get(path), &info);

    while (result == 0) {
        bool hide = false;

        if (!menu->settings.show_protected_entries) {
            path_push(path, info.d_name);
            hide = path_is_hidden(path);
            path_pop(path);
        }

        if (!menu->settings.show_saves_folder) {
            path_push(path, info.d_name);
            // Skip the "saves" directory if it is hidden (this is case sensitive)
            if (strcmp(info.d_name, SAVE_DIRECTORY_NAME) == 0) {
                hide = true;
            }
            path_pop(path);
        }

        if (!menu->settings.show_save_files) {
            path_push(path, info.d_name);
            // Skip save files if they are hidden (this is case sensitive)
            if (file_has_extensions(info.d_name, save_extensions)) {
                hide = true;
            }
            path_pop(path);
        }

        if (!menu->settings.show_cheat_files) {
            path_push(path, info.d_name);
            // Skip cheat files if they are hidden (this is case sensitive)
            if (file_has_extensions(info.d_name, cheat_extensions)) {
                hide = true;
            }
            path_pop(path);
        }

        if (!hide) {
            if (!is_memory_expanded() && menu->browser.entries >= DIRECTORY_MAX_ENTRIES_JUMPER_PAK) {
                path_free(path);
                browser_list_free(menu);
                directory_entry_limit_exceeded = true;
                return true;
            }

            if (browser_list_reserve(menu, menu->browser.entries + 1)) {
                path_free(path);
                browser_list_free(menu);
                return true;
            }

            entry_t *entry = &menu->browser.list[menu->browser.entries];

            entry->name = strdup(info.d_name);
            if (!entry->name) {
                path_free(path);
                browser_list_free(menu);
                return true;
            }

            if (info.d_type == DT_DIR) {
                entry->type = ENTRY_TYPE_DIR;
            } else if (file_has_extensions(entry->name, n64_rom_extensions)) {
                entry->type = ENTRY_TYPE_ROM;
            } else if (file_has_extensions(entry->name, disk_extensions)) {
                entry->type = ENTRY_TYPE_DISK;
            } else if (file_has_extensions(entry->name, patch_extensions)) {
                entry->type = ENTRY_TYPE_ROM_PATCH;
            } else if (file_has_extensions(entry->name, cheat_extensions)) {
                entry->type = ENTRY_TYPE_ROM_CHEAT;
            } else if (file_has_extensions(entry->name, emulator_extensions)) {
                entry->type = ENTRY_TYPE_EMULATOR;
            } else if (file_has_extensions(entry->name, save_extensions)) {
                entry->type = ENTRY_TYPE_SAVE;
            } else if (file_has_extensions(entry->name, image_extensions)) {
                entry->type = ENTRY_TYPE_IMAGE;
            } else if (file_has_extensions(entry->name, text_extensions)) {
                entry->type = ENTRY_TYPE_TEXT;
            } else if (file_has_extensions(entry->name, music_extensions)) {
                entry->type = ENTRY_TYPE_MUSIC;
            } else if (file_has_extensions(entry->name, archive_extensions)) {
                entry->type = ENTRY_TYPE_ARCHIVE;
            } else if (file_has_extensions(entry->name, rom_meta_extensions)) {
                entry->type = ENTRY_TYPE_ROM_META;
            } else {
                entry->type = ENTRY_TYPE_OTHER;
            }

            entry->size = info.d_size;
            entry->index = menu->browser.entries;
            menu->browser.entries++;
        }

        result = dir_findnext(path_get(path), &info);
    }

    path_free(path);

    if (result < -1) {
        browser_list_free(menu);
        return true;
    }

    if (menu->browser.entries > 0) {
        menu->browser.selected = 0;
        menu->browser.entry = &menu->browser.list[menu->browser.selected];
    }

    qsort(menu->browser.list, menu->browser.entries, sizeof(entry_t), compare_entry);

    return false;
}

static bool reload_directory (menu_t *menu) {
    int selected = menu->browser.selected;

    if (load_directory(menu)) {
        return true;
    }

    menu->browser.selected = selected;
    if (menu->browser.selected >= menu->browser.entries) {
        menu->browser.selected = menu->browser.entries - 1;
    }
    if ((menu->browser.selected < 0) && (menu->browser.entries > 0)) {
        menu->browser.selected = 0;
    }
    menu->browser.entry = menu->browser.selected >= 0 ? &menu->browser.list[menu->browser.selected] : NULL;

    return false;
}

static bool push_directory (menu_t *menu, char *directory, bool archive) {
    path_t *previous_directory = path_clone(menu->browser.directory);

    path_push(menu->browser.directory, directory);

    if (archive ? load_archive(menu) : load_directory(menu)) {
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        return true;
    }

    path_free(previous_directory);

    return false;
}

static bool pop_directory (menu_t *menu) {
    path_t *previous_directory = path_clone(menu->browser.directory);

    path_pop(menu->browser.directory);

    if (load_directory(menu)) {
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        return true;
    }

    for (uint16_t i = 0; i < menu->browser.entries; i++) {
        if (strcmp(menu->browser.list[i].name, path_last_get(previous_directory)) == 0) {
            menu->browser.selected = i;
            menu->browser.entry = &menu->browser.list[menu->browser.selected];
            break;
        }
    }

    path_free(previous_directory);

    return false;
}

static bool select_file (menu_t *menu, path_t *file) {
    path_t *previous_directory = path_clone(menu->browser.directory);

    path_free(menu->browser.directory);
    menu->browser.directory = path_clone(file);
    path_pop(menu->browser.directory);

    if (load_directory(menu)) {
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        return true;
    }

    for (uint16_t i = 0; i < menu->browser.entries; i++) {
        if (strcmp(menu->browser.list[i].name, path_last_get(file)) == 0) {
            menu->browser.selected = i;
            menu->browser.entry = &menu->browser.list[menu->browser.selected];
            break;
        }
    }

    path_free(previous_directory);

    return false;
}

static void show_properties (menu_t *menu, void *arg) {
    menu->next_mode = menu->browser.entry->type == ENTRY_TYPE_ARCHIVED ? MENU_MODE_EXTRACT_FILE : MENU_MODE_FILE_INFO;
}

static void delete_entry (menu_t *menu, void *arg) {
    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);

    if (remove(path_get(path))) {
        menu->browser.valid = false;
        if (menu->browser.entry->type == ENTRY_TYPE_DIR) {
            menu_show_error(menu, "Couldn't delete directory\nDirectory might not be empty");
        } else {
            menu_show_error(menu, "Couldn't delete file");
        }
        path_free(path);
        return;
    }

    path_free(path);

    if (reload_directory(menu)) {
        menu->browser.valid = false;
        menu_show_error(menu, "Couldn't refresh directory contents after delete operation");
    }
}

static void extract_entry (menu_t *menu, void *arg) {
    menu->load_pending.extract_file = true;
    menu->next_mode = MENU_MODE_EXTRACT_FILE;
}

static void set_default_directory (menu_t *menu, void *arg) {
    free(menu->settings.default_directory);
    menu->settings.default_directory = strdup(strip_fs_prefix(path_get(menu->browser.directory)));
    settings_save(&menu->settings);
}

static component_context_menu_t entry_context_menu = {
    .list = {
        { .text = "Show entry properties", .action = show_properties },
        { .text = "Delete selected entry", .action = delete_entry },
        { .text = "Set current directory as default", .action = set_default_directory },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static component_context_menu_t archive_context_menu = {
    .list = {
        { .text = "Show entry properties", .action = show_properties },
        { .text = "Extract selected entry", .action = extract_entry },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static void set_menu_next_mode (menu_t *menu, void *arg) {
    menu_mode_t next_mode = (menu_mode_t) (arg);
    menu->next_mode = next_mode;
}

static component_context_menu_t settings_context_menu = {
    .list = {
        { .text = "Controller Pak manager", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_CONTROLLER_PAKFS) },
        { .text = "Menu settings", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_SETTINGS_EDITOR) },
        { .text = "Time (RTC) settings", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_RTC) },
        { .text = "Device information", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_CREDITS) },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static void process (menu_t *menu) {
    if (ui_components_context_menu_process(menu, menu->browser.archive ? &archive_context_menu : &entry_context_menu)) {
        return;
    }

    if (ui_components_context_menu_process(menu, &settings_context_menu)) {
        return;
    }

    if (menu->actions.lz_context && !menu->browser.archive && !menu->load.rom_patch_selecting_rom) {
        menu->settings.browser_cover_grid = !menu->settings.browser_cover_grid;
        settings_save(&menu->settings);
        view_browser_free_cover_grid();
        sound_play_effect(SFX_SETTING);
        return;
    }

    bool grid = cover_grid_enabled(menu);
    int scroll_speed = menu->actions.go_fast ? 10 : 1;

    if (grid && menu->browser.entries > 0) {
        int columns = cover_grid_columns(is_memory_expanded());
        int delta = 0;
        if (menu->actions.go_up) delta = -columns * (menu->actions.go_fast ? COVER_GRID_ROWS : 1);
        else if (menu->actions.go_down) delta = columns * (menu->actions.go_fast ? COVER_GRID_ROWS : 1);
        else if (!menu->actions.go_fast && menu->actions.go_left) delta = -1;
        else if (!menu->actions.go_fast && menu->actions.go_right) delta = 1;
        if (delta) {
            int next = cover_grid_move(menu->browser.selected, menu->browser.entries,
                delta, menu->settings.wrap_file_list_scrolling);
            if (next != menu->browser.selected) sound_play_effect(SFX_CURSOR);
            menu->browser.selected = next;
            menu->browser.entry = &menu->browser.list[next];
        }
    } else if (!grid && menu->browser.entries > 1) {
        if (menu->actions.go_up) {
            menu->browser.selected -= scroll_speed;
            if (menu->settings.wrap_file_list_scrolling) {
                // Wrap around to end if we go past the beginning
                menu->browser.selected = (menu->browser.selected % menu->browser.entries + menu->browser.entries) % menu->browser.entries;
            } else {
                // Clamp to beginning
                if (menu->browser.selected < 0) {
                    menu->browser.selected = 0;
                }
            }
            sound_play_effect(SFX_CURSOR);
        } else if (menu->actions.go_down) {
            menu->browser.selected += scroll_speed;
            if (menu->settings.wrap_file_list_scrolling) {
                // Wrap around to beginning if we go past the end
                menu->browser.selected = menu->browser.selected % menu->browser.entries;
            } else {
                // Clamp to end
                if (menu->browser.selected >= menu->browser.entries) {
                    menu->browser.selected = menu->browser.entries - 1;
                }
            }
            sound_play_effect(SFX_CURSOR);
        }
        menu->browser.entry = &menu->browser.list[menu->browser.selected];
    }

    if (menu->actions.enter && menu->browser.entry) {
        if (menu->load.rom_patch_selecting_rom &&
            menu->browser.entry->type != ENTRY_TYPE_DIR &&
            menu->browser.entry->type != ENTRY_TYPE_ROM) {
            sound_play_effect(SFX_ERROR);
            menu_show_error(menu, "Choose an N64 ROM to patch");
            return;
        }
        sound_play_effect(SFX_ENTER);
        switch (menu->browser.entry->type) {
            case ENTRY_TYPE_ARCHIVE:
                if (push_directory(menu, menu->browser.entry->name, true)) {
                    menu->browser.valid = false;
                    menu_show_error(
                        menu,
                        archive_entry_limit_exceeded
                            ? "Archive is too large for Jumper Pak\nUse a smaller archive or an Expansion Pak"
                            : archive_entry_precheck_failed
                                ? "Could not inspect archive safely\nTry another archive"
                            : "Couldn't open file archive"
                    );
                }
                break;
            case ENTRY_TYPE_ARCHIVED:
                menu->next_mode = MENU_MODE_EXTRACT_FILE;
                break;
            case ENTRY_TYPE_DIR:
                if (push_directory(menu, menu->browser.entry->name, false)) {
                    menu->browser.valid = false;
                    menu_show_error(
                        menu,
                        directory_entry_limit_exceeded
                            ? "Directory is too large for Jumper Pak\nUse an Expansion Pak"
                            : "Couldn't open next directory"
                    );
                }
                break;
            case ENTRY_TYPE_DISK:
                menu->next_mode = MENU_MODE_LOAD_DISK;
                break;
            case ENTRY_TYPE_EMULATOR:
                menu->next_mode = MENU_MODE_LOAD_EMULATOR;
                break;
            case ENTRY_TYPE_IMAGE:
                menu->next_mode = MENU_MODE_IMAGE_VIEWER;
                break;
            case ENTRY_TYPE_MUSIC:
                menu->next_mode = MENU_MODE_MUSIC_PLAYER;
                break;
            case ENTRY_TYPE_ROM:
                if (menu->load.rom_patch_selecting_rom) {
                    rom_info_free_meta(&menu->load.rom_info);
                    path_free(menu->load.rom_path);
                    menu->load.rom_path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
                    menu->load.load_history_id = -1;
                    menu->load.load_favorite_id = -1;
                    menu->load.rom_patch_selecting_rom = false;
                    menu->load.rom_patch_rom_selected = true;
                    menu->next_mode = MENU_MODE_LOAD_ROM_PATCH;
                } else {
                    menu->next_mode = MENU_MODE_LOAD_ROM;
                }
                break;
            case ENTRY_TYPE_ROM_CHEAT:
                // Try the Datel Code Editor first; it falls back to the text viewer
                // itself if the file can't actually be read as a cheat file.
                menu->datel_editor.standalone_path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
                menu->datel_editor.return_mode = MENU_MODE_BROWSER;
                menu->next_mode = MENU_MODE_DATEL_CODE_EDITOR;
                break;
            case ENTRY_TYPE_ROM_PATCH:
                path_free(menu->load.rom_patch_path);
                menu->load.rom_patch_path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
                menu->load.rom_patch_selecting_rom = true;
                menu->load.rom_patch_rom_selected = false;
                menu->next_mode = MENU_MODE_LOAD_ROM_PATCH;
                break;
            case ENTRY_TYPE_TEXT:
                menu->text_viewer.return_mode = MENU_MODE_BROWSER;
                menu->text_viewer.content = NULL;
                menu->next_mode = MENU_MODE_TEXT_VIEWER;
                break;
            case ENTRY_TYPE_ROM_META:
                menu->next_mode = MENU_MODE_FILE_INFO; // FIXME: Implement MENU_MODE_LOAD_ROM_META.
                break;

            default:
                menu->next_mode = MENU_MODE_FILE_INFO;
                break;
        }
    } else if ((menu->actions.lz_context && menu->load.rom_patch_selecting_rom) ||
               (menu->actions.back && menu->load.rom_patch_selecting_rom &&
                path_is_root(menu->browser.directory))) {
        path_free(menu->load.rom_patch_path);
        menu->load.rom_patch_path = NULL;
        menu->load.rom_patch_selecting_rom = false;
        menu->load.rom_patch_rom_selected = false;
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.back && !path_is_root(menu->browser.directory)) {
        if (pop_directory(menu)) {
            menu->browser.valid = false;
            menu_show_error(
                menu,
                directory_entry_limit_exceeded
                    ? "Directory is too large for Jumper Pak\nUse an Expansion Pak"
                    : "Couldn't open last directory"
            );
        }
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.options && menu->browser.entry) {
        ui_components_context_menu_show(menu->browser.archive ? &archive_context_menu : &entry_context_menu);
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.settings) {
        ui_components_context_menu_show(&settings_context_menu);
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.go_right && (!grid || (menu->actions.go_fast && !menu->actions.go_up && !menu->actions.go_down))) {
        menu->next_mode = MENU_MODE_HISTORY;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_left && (!grid || (menu->actions.go_fast && !menu->actions.go_up && !menu->actions.go_down))) {
        menu->next_mode = MENU_MODE_FAVORITE;
        sound_play_effect(SFX_CURSOR);
    }
}

static void draw (menu_t *menu, surface_t *d) {
    rdpq_attach(d, NULL);

    ui_components_background_draw();

    ui_components_tabs_common_draw(0);

    ui_components_layout_draw_tabbed();

    if (cover_grid_enabled(menu)) {
        cover_grid_draw(menu);
    } else {
        ui_components_file_list_draw(menu->browser.list, menu->browser.entries, menu->browser.selected, LIST_ENTRIES, true, NULL, NULL);
    }

    const char *action = NULL;

    if (menu->load.rom_patch_selecting_rom && menu->browser.entry) {
        switch (menu->browser.entry->type) {
            case ENTRY_TYPE_DIR: action = "A: Open folder"; break;
            case ENTRY_TYPE_ROM: action = "A: Select ROM"; break;
            default: action = "A: Choose a ROM"; break;
        }
    } else if (menu->browser.entry) {
        switch (menu->browser.entry->type) {
            case ENTRY_TYPE_DIR: action = "A: Enter"; break;
            case ENTRY_TYPE_ROM: action = "A: Load"; break;
            case ENTRY_TYPE_DISK: action = "A: Load"; break;
            case ENTRY_TYPE_IMAGE: action = "A: Show"; break;
            case ENTRY_TYPE_TEXT: action = "A: View"; break;
            case ENTRY_TYPE_ROM_CHEAT: action = "A: Edit"; break;
            case ENTRY_TYPE_MUSIC: action = "A: Play"; break;
            case ENTRY_TYPE_ARCHIVE: action = "A: Open"; break;
            default: action = "A: Info"; break;
        }
    }

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "%s\n"
        "%s\n"
        "^%02XB: Back^00",
        menu->browser.entries == 0 ? "" : action,
        menu->load.rom_patch_selecting_rom ? "^00L|Z: Cancel patch^00" :
            menu->browser.archive ? "" : cover_grid_enabled(menu) ? "L|Z: List" : "L|Z: Covers",
        path_is_root(menu->browser.directory) && !menu->load.rom_patch_selecting_rom
            ? STL_GRAY
            : STL_DEFAULT
    );

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "^%02XStart: Settings^00\n"
        "^%02XR:  Options^00",
        menu->browser.entries == 0 ? STL_GRAY : STL_DEFAULT,
        menu->browser.entries == 0 ? STL_GRAY : STL_DEFAULT
    );

    if (cover_grid_enabled(menu)) {
        ui_components_actions_bar_text_draw(
            STL_DEFAULT, ALIGN_CENTER, VALIGN_TOP,
            "C-▼/▲ Page\nC-◀/▶ Tabs"
        );
    } else if (menu->current_time >= 0) {
        ui_components_actions_bar_text_draw(
            STL_DEFAULT,
            ALIGN_CENTER, VALIGN_TOP,
            "C-▼/▲ Fast Scroll | ◀ Tabs ▶ \n"
            "%s",
            ctime(&menu->current_time)
        );
    } else {
        ui_components_actions_bar_text_draw(
            STL_DEFAULT,
            ALIGN_CENTER, VALIGN_TOP,
            "C-▼/▲ Fast Scroll | ◀ Tabs ▶ \n"
            "\n"
        );
    }

    ui_components_context_menu_draw(menu->browser.archive ? &archive_context_menu : &entry_context_menu);

    ui_components_context_menu_draw(&settings_context_menu);

    rdpq_detach_show();
}


static void reload_if_requested (menu_t *menu) {
    // An open archive keeps the request until the browser goes out of the archive
    if (!menu->browser.reload || menu->browser.archive) {
        return;
    }

    // An open context menu keeps the request, because its actions use the selected entry
    if ((entry_context_menu.row_selected >= 0) || (archive_context_menu.row_selected >= 0)) {
        return;
    }

    menu->browser.reload = false;
    if (reload_directory(menu)) {
        menu_show_error(
            menu,
            directory_entry_limit_exceeded
                ? "Current directory is too large for Jumper Pak\nUse an Expansion Pak"
                : "Error while reloading current directory"
        );
        menu->browser.valid = false;
    }
}

void view_browser_init (menu_t *menu) {
    if (!menu->browser.valid) {
        ui_components_context_menu_init(&entry_context_menu);
        ui_components_context_menu_init(&archive_context_menu);
        ui_components_context_menu_init(&settings_context_menu);
        if (load_directory(menu)) {
            path_free(menu->browser.directory);
            menu->browser.directory = path_init(menu->storage_prefix, "");
            menu_show_error(
                menu,
                directory_entry_limit_exceeded
                    ? "Initial directory is too large for Jumper Pak\nUse an Expansion Pak"
                    : "Error while opening initial directory"
            );
        } else {
            menu->browser.valid = true;
        }
    }

    if (menu->browser.select_file) {
        if (select_file(menu, menu->browser.select_file)) {
            menu->browser.valid = false;
            menu_show_error(
                menu,
                directory_entry_limit_exceeded
                    ? "Target directory is too large for Jumper Pak\nUse an Expansion Pak"
                    : "Error while navigating to file"
            );
        }
        path_free(menu->browser.select_file);
        menu->browser.select_file = NULL;
    }

    reload_if_requested(menu);
}

void view_browser_display (menu_t *menu, surface_t *display) {
    // Files can change while the browser is on screen (see usb_comm.c)
    if (menu->browser.valid) {
        reload_if_requested(menu);
    }

    process(menu);

    if (cover_grid_enabled(menu)) {
        cover_grid_update(menu, menu->next_mode == MENU_MODE_BROWSER &&
            entry_context_menu.row_selected < 0 && settings_context_menu.row_selected < 0);
    } else if (cover_grid.start >= 0) {
        view_browser_free_cover_grid();
    }

    draw(menu, display);
}
