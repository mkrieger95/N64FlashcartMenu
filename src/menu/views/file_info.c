#include <sys/stat.h>
#include <errno.h>
#include <stdlib.h>
#include "../sound.h"
#include "../save_converter.h"
#include "utils/fs.h"

#include "views.h"

static struct stat st;

static file_info_t info;
static bool can_convert, can_restore, can_install, converter_open, converter_finished;
static bool install_replaces;
typedef enum { CONVERT_SELECT, CONVERT_COPY, CONVERT_INSTALL, CONVERT_RESTORE } converter_action_t;
static converter_action_t converter_action;
static size_t target_index, order_index;
static save_convert_result_t conversion_result;
static const size_t target_sizes[] = {512, 2048, 32768, 98304, 131072};
static const char *target_names[] = {"EEPROM 512 B", "EEPROM 2 KiB", "SRAM 32 KiB", "Banked SRAM 96 KiB", "SRAM/FlashRAM 128 KiB"};
#define TARGET_COUNT (sizeof(target_sizes) / sizeof(target_sizes[0]))
#define ORDER_COUNT 4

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
        if (!converter_finished && converter_action != CONVERT_SELECT && converter_action != CONVERT_RESTORE) {
            converter_action = CONVERT_SELECT;
        } else {
            converter_open = false;
            converter_finished = false;
        }
        sound_play_effect(SFX_EXIT);
        return;
    }
    if (converter_finished) return;

    if (converter_action == CONVERT_SELECT) {
        if (menu->actions.go_left) target_index = (target_index + TARGET_COUNT - 1) % TARGET_COUNT;
        else if (menu->actions.go_right) target_index = (target_index + 1) % TARGET_COUNT;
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
                else install_replaces = true;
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
    if (converter_action == CONVERT_RESTORE) {
        result = save_converter_restore(path_get(path), (size_t)info.size);
    } else if (converter_action == CONVERT_INSTALL) {
        char *destination = save_converter_install_path(path_get(path));
        result = destination ? save_converter_install(path_get(path), destination, (size_t)info.size,
            target_sizes[target_index], (save_convert_order_t)order_index, install_replaces)
            : SAVE_CONVERT_UNSUPPORTED;
        free(destination);
    } else {
        result = save_converter_copy(path_get(path), (size_t)info.size,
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
        const char *detail = conversion_result != SAVE_CONVERT_OK ? "Check backup and temporary files" :
            converter_action == CONVERT_RESTORE ? "Original restored; current save kept if present" :
            converter_action == CONVERT_INSTALL ? "Installed and verified; prior save backed up" :
            "Verified copy created; source unchanged";
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
            "Save conversion\n\n%s\n\n%s", save_converter_error(conversion_result), detail);
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "B: Back");
        return;
    }
    if (converter_action == CONVERT_RESTORE) {
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
            "Restore original save?\n\nBackup: %lu bytes\nCurrent save kept as .scprev/.scp\n"
            "when present.\nNo existing recovery file overwritten.", (unsigned long)info.size);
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
        can_install ? "D-pad L/R: Size   Up/Down: Order\nA: Copy   R: Install   B: Cancel" :
        "D-pad L/R: Size   Up/Down: Order\nA: Copy   B: Cancel");
}


static void process (menu_t *menu) {
    if (menu->next_mode != menu->mode) return;
    if (converter_open) {
        process_converter(menu);
        return;
    }
    if ((can_convert || can_restore) && menu->actions.enter) {
        converter_open = true;
        converter_finished = false;
        converter_action = can_restore ? CONVERT_RESTORE : CONVERT_SELECT;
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
            "A: Convert save\nB: Back");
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
    converter_open = converter_finished = can_convert = can_restore = can_install = false;
    converter_action = CONVERT_SELECT;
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
