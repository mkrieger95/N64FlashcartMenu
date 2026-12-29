#include <sys/stat.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <strings.h>
#include <string.h>
#include "../cart_load.h"
#include "../sound.h"
#include "../save_converter.h"
#include "utils/fs.h"

#include "views.h"

static struct stat st;

static file_info_t info;
static bool can_convert, can_restore, can_install, can_export, converter_open, converter_finished;
static bool install_replaces;
typedef enum { CONVERT_SELECT, CONVERT_COPY, CONVERT_INSTALL, CONVERT_RESTORE, CONVERT_EXPORT_SELECT, CONVERT_EXPORT_CONFIRM } converter_action_t;
static converter_action_t converter_action;
static size_t target_index, order_index;
static save_convert_result_t conversion_result;
static save_export_type_t export_type;
static save_export_profile_t export_profile;
static bool export_rom_confirmed, known_conversion_type;
static save_export_type_t conversion_type;
static uint32_t source_crc, destination_crc, merge_crc;
static size_t destination_size;
static const size_t target_sizes[] = {512, 2048, 32768, 98304, 131072};
static const char *target_names[] = {"EEPROM 512 B", "EEPROM 2 KiB", "SRAM 32 KiB", "Banked SRAM 96 KiB", "SRAM/FlashRAM 128 KiB"};
#define TARGET_COUNT (sizeof(target_sizes) / sizeof(target_sizes[0]))
#define ORDER_COUNT 4

// Resolve the cartridge type from a unique same-stem ROM, never from the
// size of a headerless save (128 KiB can be SRAM or FlashRAM).
static bool native_export_type(path_t *source, save_export_type_t *type) {
    static const char *extensions[] = {"z64", "n64", "v64", "rom"};
    path_t *directory = path_clone(source);
    path_pop(directory);
    path_t *match = NULL;
    bool valid = true;
    bool search_parent = strcasecmp(path_last_get(directory), SAVE_DIRECTORY_NAME) == 0;
    for (unsigned location = 0; location < (search_parent ? 2u : 1u) && valid; location++) {
        if (location) path_pop(directory);
        for (size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++) {
            path_t *candidate = path_clone_push(directory, path_last_get(source));
            path_ext_replace(candidate, (char *)extensions[i]);
            struct stat entry;
            if (stat(path_get(candidate), &entry) == 0) {
                if (!S_ISREG(entry.st_mode) || match) {
                    valid = false;
                    path_free(candidate);
                    break;
                }
                match = candidate;
            } else {
                if (errno != ENOENT) valid = false;
                path_free(candidate);
                if (!valid) break;
            }
        }
    }
    path_free(directory);
    if (!valid || !match) {
        path_free(match);
        return false;
    }

    // Reject files with a misleading ROM extension before calling the
    // existing database/config loader. Accept all three N64 header orders.
    unsigned char magic[4];
    FILE *file = fopen(path_get(match), "rb");
    bool header_ok = file && fread(magic, 1, sizeof(magic), file) == sizeof(magic);
    if (file && fclose(file) != 0) header_ok = false;
    if (header_ok) {
        header_ok = (magic[0] == 0x80 && magic[1] == 0x37 && magic[2] == 0x12 && magic[3] == 0x40) ||
            (magic[0] == 0x37 && magic[1] == 0x80 && magic[2] == 0x40 && magic[3] == 0x12) ||
            (magic[0] == 0x40 && magic[1] == 0x12 && magic[2] == 0x37 && magic[3] == 0x80);
    }
    rom_info_t rom = {0};
    valid = header_ok && rom_config_load(match, &rom) == ROM_OK &&
        (rom.database_match || rom.boot_override.save);
    rom_save_type_t save_type = valid ? rom_info_get_save_type(&rom) : SAVE_TYPE_NONE;
    rom_info_free_meta(&rom);
    path_free(match);
    switch (save_type) {
        case SAVE_TYPE_EEPROM_4KBIT: *type = SAVE_EXPORT_EEPROM_4K; break;
        case SAVE_TYPE_EEPROM_16KBIT: *type = SAVE_EXPORT_EEPROM_16K; break;
        case SAVE_TYPE_SRAM_256KBIT: *type = SAVE_EXPORT_SRAM_256K; break;
        case SAVE_TYPE_SRAM_BANKED: *type = SAVE_EXPORT_SRAM_BANKED; break;
        case SAVE_TYPE_SRAM_1MBIT: *type = SAVE_EXPORT_SRAM_1M; break;
        case SAVE_TYPE_FLASHRAM_1MBIT: *type = SAVE_EXPORT_FLASHRAM; break;
        // Special FlashRAM, unknown types and non-cartridge saves are excluded.
        default: return false;
    }
    return true;
}

static bool resolve_conversion_type(path_t *source, save_export_type_t *type) {
    char *destination = save_converter_install_path(path_get(source));
    if (!destination) return false;
    path_t *canonical = path_clone(source);
    path_pop(canonical);
    char *name = strrchr(destination, '/');
    path_push(canonical, name ? name + 1 : destination);
    bool known = native_export_type(canonical, type);
    path_free(canonical);
    free(destination);
    return known;
}

static bool preview_matches(const char *path, size_t size, uint32_t expected) {
    uint32_t crc;
    return save_converter_fingerprint(path, size, &crc) == SAVE_CONVERT_OK && crc == expected;
}

static bool is_export_action(void) {
    return converter_action == CONVERT_EXPORT_SELECT || converter_action == CONVERT_EXPORT_CONFIRM;
}

static bool export_matches(path_t *source, save_export_type_t *type) {
    save_export_plan_t plan;
    return native_export_type(source, type) &&
        save_converter_export_plan(*type, SAVE_EXPORT_GOPHER64, &plan) &&
        plan.source_size == (size_t)info.size;
}

static void finish_conversion(menu_t *menu, save_convert_result_t result) {
    conversion_result = result;
    converter_finished = true;
    if (result == SAVE_CONVERT_OK) menu->browser.reload = true;
    sound_play_effect(result == SAVE_CONVERT_OK ? SFX_SETTING : SFX_ERROR);
}

static void process_converter(menu_t *menu) {
    if (menu->actions.back) {
        if (converter_finished && conversion_result == SAVE_CONVERT_OK) {
            menu->next_mode = MENU_MODE_BROWSER;
            sound_play_effect(SFX_EXIT);
            return;
        }
        if (!converter_finished && converter_action == CONVERT_EXPORT_CONFIRM) {
            converter_action = CONVERT_EXPORT_SELECT;
        } else if (!converter_finished && converter_action != CONVERT_SELECT &&
            converter_action != CONVERT_RESTORE && converter_action != CONVERT_EXPORT_SELECT) {
            converter_action = CONVERT_SELECT;
        } else {
            converter_open = false;
            converter_finished = false;
        }
        sound_play_effect(SFX_EXIT);
        return;
    }
    if (converter_finished) return;

    if (converter_action == CONVERT_EXPORT_SELECT) {
        if (menu->actions.go_left || menu->actions.go_right) {
            // Cycle through only the compatible presets in either direction.
            unsigned next = export_profile;
            for (unsigned i = 0; i < SAVE_EXPORT_PROFILE_COUNT; i++) {
                next = (next + (menu->actions.go_right ? 1u : SAVE_EXPORT_PROFILE_COUNT - 1u)) %
                    SAVE_EXPORT_PROFILE_COUNT;
                save_export_plan_t plan;
                if (save_converter_export_plan(export_type, (save_export_profile_t)next, &plan)) {
                    if (next == SAVE_EXPORT_RETROARCH_MERGE_LE) {
                        path_t *source = path_clone_push(menu->browser.directory, menu->browser.entry->name);
                        save_convert_result_t result = save_converter_merge_validate(path_get(source), &merge_crc);
                        path_free(source);
                        if (result != SAVE_CONVERT_OK) continue;
                    }
                    export_profile = (save_export_profile_t)next;
                    break;
                }
            }
        }
        if (menu->actions.enter) converter_action = CONVERT_EXPORT_CONFIRM;
        return;
    }

    if (converter_action == CONVERT_SELECT) {
        if (!known_conversion_type && menu->actions.go_left) target_index = (target_index + TARGET_COUNT - 1) % TARGET_COUNT;
        else if (!known_conversion_type && menu->actions.go_right) target_index = (target_index + 1) % TARGET_COUNT;
        else if (menu->actions.go_up) order_index = (order_index + ORDER_COUNT - 1) % ORDER_COUNT;
        else if (menu->actions.go_down) order_index = (order_index + 1) % ORDER_COUNT;
        if (menu->actions.enter) {
            converter_action = CONVERT_COPY;
        } else if (menu->actions.options && can_install) {
            path_t *source = path_clone_push(menu->browser.directory, menu->browser.entry->name);
            char *destination = save_converter_install_path(path_get(source));
            struct stat current;
            converter_action = CONVERT_INSTALL;
            if (!destination) finish_conversion(menu, SAVE_CONVERT_UNSUPPORTED);
            else if (stat(destination, &current) == 0) {
                if (!S_ISREG(current.st_mode)) finish_conversion(menu, SAVE_CONVERT_CONFLICT);
                else {
                    install_replaces = true;
                    if (current.st_size < 0 || current.st_size > (off_t)SAVE_CONVERTER_MAX_SIZE)
                        finish_conversion(menu, SAVE_CONVERT_UNSUPPORTED);
                    else {
                        destination_size = (size_t)current.st_size;
                        if (save_converter_fingerprint(destination, destination_size, &destination_crc) != SAVE_CONVERT_OK)
                            finish_conversion(menu, SAVE_CONVERT_IO_ERROR);
                    }
                }
            } else if (errno == ENOENT) install_replaces = false;
            else finish_conversion(menu, SAVE_CONVERT_IO_ERROR);
            free(destination);
            path_free(source);
        }
        return;
    }

    if (!menu->actions.enter) return;
    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
    save_convert_result_t result;
    if (!preview_matches(path_get(path), (size_t)info.size, source_crc)) {
        path_free(path);
        finish_conversion(menu, SAVE_CONVERT_CHANGED);
        return;
    }
    if (converter_action == CONVERT_EXPORT_CONFIRM) {
        save_export_type_t current;
        result = SAVE_CONVERT_UNSUPPORTED;
        if (export_matches(path, &current) && current == export_type) {
            uint32_t crc;
            if (export_profile == SAVE_EXPORT_RETROARCH_MERGE_LE &&
                (save_converter_merge_validate(path_get(path), &crc) != SAVE_CONVERT_OK || crc != merge_crc)) {
                path_free(path);
                finish_conversion(menu, SAVE_CONVERT_CHANGED);
                return;
            }
            char *destination = save_converter_export_path(path_get(path), export_type, export_profile);
            if (destination) {
                path_t *folder = path_clone(path);
                path_pop(folder);
                save_export_plan_t plan;
                if (save_converter_export_plan(export_type, export_profile, &plan)) {
                    path_push(folder, (char *)plan.folder);
                    result = directory_create(path_get(folder)) ? SAVE_CONVERT_IO_ERROR :
                        save_converter_export(path_get(path), (size_t)info.size, export_type, export_profile);
                }
                path_free(folder);
                free(destination);
            }
        }
    } else if (converter_action == CONVERT_RESTORE) {
        result = save_converter_restore(path_get(path), (size_t)info.size);
    } else if (converter_action == CONVERT_INSTALL) {
        char *destination = save_converter_install_path(path_get(path));
        save_export_type_t current;
        result = SAVE_CONVERT_UNSUPPORTED;
        if (destination && resolve_conversion_type(path, &current) && current == conversion_type) {
            result = install_replaces && !preview_matches(destination, destination_size, destination_crc) ?
                SAVE_CONVERT_CHANGED : save_converter_install(path_get(path), destination, (size_t)info.size,
                    target_sizes[target_index], (save_convert_order_t)order_index, install_replaces, current);
        }
        free(destination);
    } else {
        result = known_conversion_type && !save_converter_source_compatible(path_get(path),
            target_sizes[target_index], conversion_type) ? SAVE_CONVERT_UNSUPPORTED :
            save_converter_copy(path_get(path), (size_t)info.size,
                target_sizes[target_index], (save_convert_order_t)order_index);
    }
    path_free(path);
    finish_conversion(menu, result);
}

static const char *size_change(void) {
    if (target_sizes[target_index] < info.size) return "Trim uniform padding only";
    if (target_sizes[target_index] > info.size) return "Append FF padding";
    return "Keep file size";
}

static void draw_converter(void) {
    if (converter_finished) {
        const char *detail = is_export_action() ?
            (conversion_result == SAVE_CONVERT_OK ?
                (export_profile == SAVE_EXPORT_RETROARCH_LE ? "New .srm verified; keep existing saves" :
                    "Original unchanged; match emulator save name") :
                !export_rom_confirmed ? "Need unique ROM and exact native save size" :
                "No source changes; check output folder") :
            conversion_result != SAVE_CONVERT_OK ? "Check backup and temporary files" :
            converter_action == CONVERT_RESTORE ? "Original restored; backup and prior save kept" :
            converter_action == CONVERT_INSTALL ? "Installed and verified; prior save backed up" :
            "Verified copy created; source unchanged";
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
            "%s\n\n%s\n\n%s", is_export_action() ? "Save export" : "Save conversion",
            save_converter_error(conversion_result), detail);
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "B: Back");
        return;
    }
    if (is_export_action()) {
        save_export_plan_t plan;
        if (!save_converter_export_plan(export_type, export_profile, &plan)) return;
        if (converter_action == CONVERT_EXPORT_SELECT) {
            ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
                "Export native cartridge save\n\n%s\n%lu -> %lu bytes (%s)\n%s\n"
                "Same ROM stem in %s/\n%s",
                plan.name, (unsigned long)plan.source_size, (unsigned long)plan.output_size,
                plan.extension, save_converter_order_name(plan.order), plan.folder,
                export_profile == SAVE_EXPORT_RETROARCH_MERGE_LE ? "Same-stem .srm; preserve other regions" :
                export_profile == SAVE_EXPORT_RETROARCH_LE ? "New container; four empty Paks" :
                    "Native N64 byte order required");
            ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
                "Left/Right: Target   A: Preview   B: Cancel");
        } else {
            ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
                "Export to %s?\n\n%s/ (same ROM stem%s)\n%s\n"
                "Original unchanged; no overwrite\n%s\nConfirm same ROM and native order",
                plan.name, plan.folder, plan.extension, save_converter_order_name(plan.order),
                export_profile == SAVE_EXPORT_RETROARCH_MERGE_LE ? "Replace cartridge region in new copy" :
                export_profile == SAVE_EXPORT_RETROARCH_LE ? "New empty Paks; keep existing .srm" :
                    "Use the same ROM revision");
            ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
                "A: Export   B: Cancel");
        }
        return;
    }
    if (converter_action == CONVERT_RESTORE) {
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
            "Restore original save?\n\nBackup: %lu bytes\nBackup retained; current save kept\n"
            "as .scprev/.scp when present.\nNo recovery file overwritten.", (unsigned long)info.size);
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: Restore   B: Cancel");
        return;
    }
    if (converter_action != CONVERT_SELECT) {
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
            "%s\n\n%lu -> %lu bytes\n%s\n%s\n\n%s",
            converter_action == CONVERT_INSTALL ? "Install same-name .sav?" : "Create converted copy?",
            (unsigned long)info.size, (unsigned long)target_sizes[target_index],
            save_converter_order_name((save_convert_order_t)order_index), size_change(),
            converter_action == CONVERT_INSTALL ?
                (install_replaces ? "Existing save backed up first" : "Install new .sav beside source") :
                "Source unchanged; .converted.sav copy");
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: Confirm   B: Cancel");
        return;
    }
    ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
        "Convert raw save\n\nSource: %lu bytes\nTarget: %s\n%s\n%s\n\n"
        "Select copy or same-name install",
        (unsigned long)info.size, target_names[target_index],
        save_converter_order_name((save_convert_order_t)order_index), size_change());
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
        known_conversion_type ? (can_install ? "ROM size fixed; Up/Down: Order\nA: Copy   R: Install   B: Cancel" :
            "ROM size fixed; Up/Down: Order\nA: Copy   B: Cancel") :
        "D-pad L/R: Size   Up/Down: Order\nA: Copy   B: Cancel");
}


static void process (menu_t *menu) {
    if (menu->next_mode != menu->mode) return;
    if (converter_open) {
        process_converter(menu);
        return;
    }
    if (can_export && menu->actions.options) {
        converter_open = true;
        converter_finished = false;
        converter_action = CONVERT_EXPORT_SELECT;
        export_profile = SAVE_EXPORT_GOPHER64;
        path_t *source = path_clone_push(menu->browser.directory, menu->browser.entry->name);
        export_rom_confirmed = export_matches(source, &export_type) &&
            save_converter_fingerprint(path_get(source), (size_t)info.size, &source_crc) == SAVE_CONVERT_OK;
        path_free(source);
        if (!export_rom_confirmed) finish_conversion(menu, SAVE_CONVERT_UNSUPPORTED);
        else sound_play_effect(SFX_ENTER);
        return;
    }
    if ((can_convert || can_restore) && menu->actions.enter) {
        converter_open = true;
        converter_finished = false;
        converter_action = can_restore ? CONVERT_RESTORE : CONVERT_SELECT;
        path_t *source = path_clone_push(menu->browser.directory, menu->browser.entry->name);
        if (save_converter_fingerprint(path_get(source), (size_t)info.size, &source_crc) != SAVE_CONVERT_OK) {
            path_free(source);
            finish_conversion(menu, SAVE_CONVERT_IO_ERROR);
            return;
        }
        if (!can_restore) {
            known_conversion_type = resolve_conversion_type(source, &conversion_type);
            if (known_conversion_type) {
                save_export_plan_t plan;
                if (save_converter_export_plan(conversion_type, SAVE_EXPORT_GOPHER64, &plan)) {
                    for (size_t i = 0; i < TARGET_COUNT; i++)
                        if (target_sizes[i] == plan.source_size) target_index = i;
                    can_install = can_install && save_converter_source_compatible(path_get(source),
                        plan.source_size, conversion_type);
                }
            } else can_install = false;
        }
        path_free(source);
        sound_play_effect(SFX_ENTER);
        return;
    }
    if (info.pak_file_attributes.is_controller_pak_dump && menu->actions.enter) {
        sound_play_effect(SFX_ENTER);
        menu->next_mode = MENU_MODE_CONTROLLER_PAK_DUMP_INFO;
    } else if (info.pak_file_attributes.is_controller_pak_dump_note  && menu->actions.enter) {
        sound_play_effect(SFX_ENTER);
        menu->next_mode = MENU_MODE_CONTROLLER_PAK_DUMP_NOTE_INFO;
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    }
}

static void draw (menu_t *menu, surface_t *d) {
    rdpq_attach(d, NULL);

    ui_components_background_draw();

    ui_components_layout_draw();

    if (converter_open) {
        draw_converter();
        rdpq_detach_show();
        return;
    }
    ui_components_file_info_draw(menu->browser.entry->name, &info);

    if (can_restore) {
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
            "A: Restore original\nB: Back");
    } else if (can_convert) {
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
            can_export ? "A: Convert save   R: Export save\nB: Back" : "A: Convert save\nB: Back");
    } else if (info.pak_file_attributes.is_controller_pak_dump) {
        ui_components_actions_bar_text_draw(STL_DEFAULT,
            ALIGN_LEFT, VALIGN_TOP,
            "A: Restore to Controller Pak\n"
            "B: Back"
        );
    } else if (info.pak_file_attributes.is_controller_pak_dump_note) {
        ui_components_actions_bar_text_draw(STL_DEFAULT,
            ALIGN_LEFT, VALIGN_TOP,
            "A: Restore note to Controller Pak\n"
            "B: Back"
        );
    } else {
        ui_components_actions_bar_text_draw(STL_DEFAULT,
            ALIGN_LEFT, VALIGN_TOP,
            "\n"
            "B: Exit"
        );
    }

    rdpq_detach_show();
}


void view_file_info_init (menu_t *menu) {
    converter_open = converter_finished = can_convert = can_restore = can_install = can_export = false;
    converter_action = CONVERT_SELECT;
    known_conversion_type = false;
    target_index = order_index = 0;
    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);

    if (stat(path_get(path), &st)) {
        menu_show_error(menu, "Couldn't obtain file information");
        info = (file_info_t){0};
    } else {
        info = (file_info_t){
            .directory = S_ISDIR(st.st_mode),
            .mtime = st.st_mtime,
            .size = st.st_size,
            .fat_file_attributes = { .is_read_only = FAT_ATTR_IS_RDO(&st), .is_hidden = FAT_ATTR_IS_HID(&st), .is_system = FAT_ATTR_IS_SYS(&st), .is_archive = FAT_ATTR_IS_ARC(&st) },
            .zip_file_attributes = { .writeable = (st.st_mode & S_IWUSR), .encrypted = false, .compressed_size = 0, .crc32 = 0 },
            .pak_file_attributes = { .is_controller_pak_dump = false, .is_controller_pak_dump_note = false }
        };
    }

    char *restore = save_converter_backup_destination(path_get(path));
    char *install = save_converter_install_path(path_get(path));
    bool raw = menu->browser.entry->type == ENTRY_TYPE_SAVE &&
        !info.directory && info.size <= SAVE_CONVERTER_MAX_SIZE &&
        save_converter_source_size((size_t)info.size);
    can_restore = raw && restore != NULL;
    can_convert = raw && !can_restore && (install != NULL ||
        // A long shortened copy cannot reconstruct the original ROM name.
        file_has_extensions(path_get(path), (const char *[]){"sav", NULL}));
    can_install = can_convert && install != NULL;
    // A converted copy might already have another target's byte order.
    can_export = can_install && file_has_extensions(path_get(path), (const char *[]){"sav", NULL}) &&
        strcasecmp(install, path_get(path)) == 0 && save_converter_target_size((size_t)info.size);
    // The core rejects shortened converted copies as well.
    free(restore);
    free(install);
    if (can_convert) {
        // Start with the closest supported target at or below the source size.
        for (size_t i = 0; i < TARGET_COUNT; i++) {
            if (target_sizes[i] <= info.size) target_index = i;
        }
    }
    path_free(path);
}

void view_file_info_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
}
