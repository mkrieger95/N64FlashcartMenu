#include <sys/stat.h>
#include "../sound.h"
#include "../save_converter.h"

#include "views.h"

static struct stat st;

static file_info_t info;
static bool can_convert, converter_open, converter_finished;
static size_t target_index, order_index;
static save_convert_result_t conversion_result;
static const size_t target_sizes[] = {512, 2048, 32768, 98304, 131072};
static const char *target_names[] = {"EEPROM 512 B", "EEPROM 2 KiB", "SRAM 32 KiB", "Banked SRAM 96 KiB", "SRAM/FlashRAM 128 KiB"};
static const char *order_names[] = {"Keep byte order", "Swap adjacent bytes", "Swap 16-bit halves", "Reverse 32-bit words"};
#define TARGET_COUNT (sizeof(target_sizes) / sizeof(target_sizes[0]))
#define ORDER_COUNT (sizeof(order_names) / sizeof(order_names[0]))

static void process_converter(menu_t *menu) {
    if (menu->actions.back) {
        converter_open = false;
        converter_finished = false;
        sound_play_effect(SFX_EXIT);
        return;
    }
    if (converter_finished) return;
    if (menu->actions.go_left) target_index = (target_index + TARGET_COUNT - 1) % TARGET_COUNT;
    else if (menu->actions.go_right) target_index = (target_index + 1) % TARGET_COUNT;
    else if (menu->actions.go_up) order_index = (order_index + ORDER_COUNT - 1) % ORDER_COUNT;
    else if (menu->actions.go_down) order_index = (order_index + 1) % ORDER_COUNT;
    if (menu->actions.enter) {
        path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
        conversion_result = save_converter_copy(path_get(path), (size_t)info.size,
            target_sizes[target_index], (save_convert_order_t)order_index);
        path_free(path);
        converter_finished = true;
        if (conversion_result == SAVE_CONVERT_OK) menu->browser.reload = true;
        sound_play_effect(conversion_result == SAVE_CONVERT_OK ? SFX_SETTING : SFX_ERROR);
    }
}

static void draw_converter(void) {
    if (converter_finished) {
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
            "Save conversion\n\n%s\n\nOriginal unchanged%s",
            save_converter_error(conversion_result),
            conversion_result == SAVE_CONVERT_OK ? "\nCopy: .converted.sav" : "");
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "B: Back");
        return;
    }
    ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
        "Convert raw save\n\nSource: %lu bytes\nTarget: %s\n%s\n\n"
        "Creates a .converted.sav copy.\nOriginal is kept.",
        (unsigned long)info.size, target_names[target_index], order_names[order_index]);
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
        "D-pad L/R: Size   Up/Down: Order\nA: Create copy   B: Cancel");
}


static void process (menu_t *menu) {
    if (menu->next_mode != menu->mode) return;
    if (converter_open) {
        process_converter(menu);
        return;
    }
    if (can_convert && menu->actions.enter) {
        converter_open = true;
        converter_finished = false;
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

    if (can_convert) {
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
    converter_open = converter_finished = can_convert = false;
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

    can_convert = menu->browser.entry->type == ENTRY_TYPE_SAVE &&
        !info.directory && info.size <= SAVE_CONVERTER_MAX_SIZE &&
        save_converter_source_size((size_t)info.size);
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
