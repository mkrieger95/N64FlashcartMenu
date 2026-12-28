#include <time.h>
#include <string.h>

#include "../cart_load.h"
#include "../sound.h"
#include "../shadow_cpak.h"
#include "utils/hardware_info.h"
#include <cpak.h>
#include <vi.h>
#include "utils/fs.h"
#include "views.h"
#include "info_tabs.h"
#include "../ui_components/constants.h"

#define DASHBOARD_X         (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define DASHBOARD_WIDTH     (VISIBLE_AREA_WIDTH - 2 * TEXT_MARGIN_HORIZONTAL)
#define COLUMN_GAP          20
#define COLUMN_WIDTH        ((DASHBOARD_WIDTH - COLUMN_GAP) / 2)
#define RIGHT_X             (DASHBOARD_X + COLUMN_WIDTH + COLUMN_GAP)
#define TOP_Y               (VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS + 10)
#define LOWER_Y             (TOP_Y + 174)
#define ROW_HEIGHT          20

typedef enum { PAK_NOT_READ, PAK_UNAVAILABLE, PAK_READY } pak_state_t;
static struct {
    pak_state_t state;
    hardware_pak_usage_t usage;
} paks[JOYPAD_PORT_COUNT];
static char report_status[96];

static struct {
    const char *platform;
    const char *region;
    const char *scan;
    bool sd;
    const char *expansion;
    const char *cart;
    const char *usb;
    const char *rtc;
    const char *disk;
    const char *storage;
    char memory[24];
    char video[40];
    char firmware[24];
    char clock[24];
    char total_capacity[16];
    char used_capacity[16];
    char free_capacity[16];
    bool storage_available;
    filesystem_info_t fs;
} hardware;

static const char *format_accessory (joypad_accessory_type_t accessory) {
    switch (accessory) {
        case JOYPAD_ACCESSORY_TYPE_RUMBLE_PAK: return "Rumble Pak";
        case JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK: return "Controller Pak";
        case JOYPAD_ACCESSORY_TYPE_TRANSFER_PAK: return "Transfer Pak";
        case JOYPAD_ACCESSORY_TYPE_BIO_SENSOR: return "BIO Sensor";
        case JOYPAD_ACCESSORY_TYPE_SNAP_STATION: return "Snap Station";
        case JOYPAD_ACCESSORY_TYPE_NONE: return "No accessory";
        default: return "Unknown accessory";
    }
}

static bool matches_timing (const vi_timing_preset_t *timing) {
    return vi_read(VI_H_TOTAL) == timing->vi_h_total &&
        vi_read(VI_H_TOTAL_LEAP) == timing->vi_h_total_leap &&
        (vi_read(VI_V_TOTAL) & ~1u) == (timing->vi_v_total & ~1u) &&
        vi_read(VI_BURST) == timing->vi_burst &&
        vi_read(VI_V_BURST) == timing->vi_v_burst;
}

static const char *format_console_region (void) {
    switch (get_tv_type()) {
        case TV_NTSC: return "NTSC";
        case TV_PAL: return matches_timing(&VI_TIMING_PAL60) ? "PAL (PAL60)" :
            matches_timing(&VI_TIMING_PAL) ? "PAL" : "PAL (custom)";
        case TV_MPAL: return "MPAL";
        default: return "Unknown";
    }
}

static const char *format_rtc_source (rtc_source_t source) {
    switch (source) {
        case RTC_SOURCE_JOYBUS: return "Joybus";
        case RTC_SOURCE_DD: return "64DD";
        case RTC_SOURCE_BB: return "iQue";
        case RTC_SOURCE_NONE: return "Software only";
        default: return "Unknown";
    }
}

static bool read_pak (void *context, uint16_t address, void *data, size_t size) {
    joypad_port_t port = *(joypad_port_t *)context;
    return cpak_read(port, 0, address, data, size) == (int)size;
}

static bool has_pak (joypad_port_t port) {
    return joypad_get_style(port) == JOYPAD_STYLE_N64 &&
        joypad_get_accessory_type(port) == JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK;
}

static const char *controller_name (joypad_style_t style) {
    switch (style) {
        case JOYPAD_STYLE_NONE: return "Disconnected";
        case JOYPAD_STYLE_N64: return "N64";
        case JOYPAD_STYLE_GCN: return "GameCube";
        case JOYPAD_STYLE_MOUSE: return "Mouse";
        default: return "Unknown";
    }
}

static void format_controller (joypad_port_t port, char *line, size_t size) {
    joypad_style_t style = joypad_get_style(port);
    if (style == JOYPAD_STYLE_N64)
        snprintf(line, size, "P%d: %s / %s", port + 1, controller_name(style),
            format_accessory(joypad_get_accessory_type(port)));
    else
        snprintf(line, size, "P%d: %s", port + 1, controller_name(style));
}

static void format_pak (joypad_port_t port, char *line, size_t size) {
    hardware_pak_usage_t *usage = &paks[port].usage;
    if (paks[port].state == PAK_READY)
        snprintf(line, size, "%u/%u pg free | %u/%u notes", usage->free_pages,
            usage->total_pages, usage->used_notes, usage->total_notes);
    else
        snprintf(line, size, "%s", paks[port].state == PAK_UNAVAILABLE ?
            "Usage unavailable" : "A: Refresh Pak usage");
}

/* Collect slow hardware / filesystem queries only on entry, refresh or export. */
static void refresh (menu_t *menu) {
    bool ique = sys_bbplayer();
    hardware.platform = ique ? "iQue Player" : "Nintendo 64";
    hardware.region = format_console_region();
    hardware.scan = vi_read(VI_CTRL) & VI_CTRL_SERRATE ? "Interlaced" : "Progressive";
    unsigned memory_kib = get_memory_size() / 1024u;
    if (memory_kib % 1024u == 0) {
        snprintf(hardware.memory, sizeof(hardware.memory), "%u MiB", memory_kib / 1024u);
    } else {
        snprintf(hardware.memory, sizeof(hardware.memory), "%u KiB", memory_kib);
    }
    hardware.expansion = ique ? "N/A" : is_memory_expanded() ? "Installed" : "Not installed";
    hardware.disk = ique ? "N/A" : is_64dd_connected() ? "Detected" : "Not detected";
    snprintf(hardware.video, sizeof(hardware.video), "%ux%u @ %.1f Hz",
        (unsigned)display_get_width(), (unsigned)display_get_height(), vi_get_refresh_rate());

    const char *cart = flashcart_get_name();
    hardware.cart = cart ? cart : "Not detected";
    hardware.usb = cart ? (flashcart_has_feature(FLASHCART_FEATURE_USB) ? "Supported" : "Unsupported") : "N/A";
    if (cart && flashcart_has_firmware_version()) {
        flashcart_firmware_version_t version = flashcart_get_firmware_version();
        snprintf(hardware.firmware, sizeof(hardware.firmware), "%u.%u.%lu",
            (unsigned)version.major, (unsigned)version.minor, (unsigned long)version.revision);
    } else {
        snprintf(hardware.firmware, sizeof(hardware.firmware), "Unavailable");
    }

    rtc_source_t source = rtc_get_source();
    hardware.rtc = format_rtc_source(source);
    snprintf(hardware.clock, sizeof(hardware.clock), "Unavailable");
    if (source != RTC_SOURCE_NONE && rtc_is_source_available(source)) {
        time_t now = time(NULL);
        struct tm *date = gmtime(&now);
        if (now >= 0 && date) {
            strftime(hardware.clock, sizeof(hardware.clock), "%Y-%m-%d %H:%M", date);
        }
    }

    bool sd = menu->storage_prefix && strcmp(menu->storage_prefix, "sd:/") == 0;
    hardware.sd = sd;
    hardware.storage = sd ? "SD card" : ique ? "iQue internal" : "No SD mount";
    hardware.storage_available = sd && filesystem_get_info(&hardware.fs);
    if (hardware.storage_available) {
        filesystem_format_capacity(hardware.total_capacity, sizeof(hardware.total_capacity), hardware.fs.total_bytes);
        filesystem_format_capacity(hardware.used_capacity, sizeof(hardware.used_capacity),
            hardware.fs.total_bytes - hardware.fs.free_bytes);
        filesystem_format_capacity(hardware.free_capacity, sizeof(hardware.free_capacity), hardware.fs.free_bytes);
    }
    bool recovery = menu->storage_prefix && shadow_cpak_recovery_pending(menu->storage_prefix);
    JOYPAD_PORT_FOREACH (port) {
        paks[port].state = PAK_NOT_READ;
        if (has_pak(port))
            paks[port].state = !recovery && hardware_pak_usage(read_pak, &port, &paks[port].usage) ?
                PAK_READY : PAK_UNAVAILABLE;
    }
}

static void export_report (menu_t *menu) {
    refresh(menu);
    if (!hardware.sd) {
        snprintf(report_status, sizeof(report_status), "No SD card available.");
        return;
    }
    if (directory_create("sd:/menu")) {
        snprintf(report_status, sizeof(report_status), "Could not open SD menu directory.");
        return;
    }
    char report[2048], storage[256], controllers[512] = "";
    sys_version_t sdk = {0};
    bool sdk_available = sys_get_version(&sdk);
    if (hardware.storage_available) {
        snprintf(storage, sizeof(storage),
            "Filesystem: %s\nTotal: %llu bytes (%s)\nUsed: %llu bytes (%s)\n"
            "Free: %llu bytes (%s)\nUsage: %u%% used\n",
            hardware.fs.type, (unsigned long long)hardware.fs.total_bytes, hardware.total_capacity,
            (unsigned long long)(hardware.fs.total_bytes - hardware.fs.free_bytes), hardware.used_capacity,
            (unsigned long long)hardware.fs.free_bytes, hardware.free_capacity,
            hardware_usage_percent(hardware.fs.total_bytes - hardware.fs.free_bytes, hardware.fs.total_bytes));
    } else {
        snprintf(storage, sizeof(storage), "Capacity unavailable\n");
    }
    size_t offset = 0;
    JOYPAD_PORT_FOREACH (port) {
        char line[64], pak[64] = "";
        format_controller(port, line, sizeof(line));
        if (has_pak(port)) format_pak(port, pak, sizeof(pak));
        int n = snprintf(controllers + offset, sizeof(controllers) - offset, "%s%s%s\n",
            line, *pak ? " - " : "", pak);
        if (n < 0 || (size_t)n >= sizeof(controllers) - offset) {
            snprintf(report_status, sizeof(report_status), "Could not format report.");
            return;
        }
        offset += n;
    }
    int n = snprintf(report, sizeof(report),
        "N64FlashcartMenu hardware information\nMenu: %s\nBuild: %s\n"
        "SDK: %s%s (%s, %s)\n\n"
        "[Console]\nPlatform: %s\nTV standard: %s\nRDRAM: %s\nExpansion Pak: %s\n"
        "Framebuffer and refresh: %s\nScan: %s\n64DD: %s\n\n"
        "[Flashcart and clock]\nModel: %s\nFirmware: %s\nUSB debug: %s\n"
        "RTC: %s\nClock (UTC): %s\n\n[Storage]\nDevice: %s\n%s\n[Controllers]\n%s",
        view_credits_menu_version(), view_credits_build_timestamp(),
        sdk_available ? sdk.branch : "Unknown", sdk.dirty ? "*" : "", sdk.commit_date, sdk.hash,
        hardware.platform, hardware.region, hardware.memory, hardware.expansion,
        hardware.video, hardware.scan, hardware.disk, hardware.cart, hardware.firmware,
        hardware.usb, hardware.rtc, hardware.clock, hardware.storage, storage, controllers);
    char path[64];
    if (n >= 0 && (size_t)n < sizeof(report) &&
        hardware_report_write("sd:/menu", report, path, sizeof(path))) {
        snprintf(report_status, sizeof(report_status), "Report saved:\n%s", path);
    } else {
        snprintf(report_status, sizeof(report_status), "Could not save report to SD card.");
    }
}

static void process (menu_t *menu) {
    if (report_status[0]) {
        if (menu->actions.enter || menu->actions.back) {
            report_status[0] = '\0';
            sound_play_effect(SFX_SETTING);
        }
        return;
    }

    if (menu->actions.go_left) {
        sound_play_effect(SFX_SETTING);
        menu->next_mode = MENU_MODE_FLASHCART;
    } else if (menu->actions.go_right) {
        sound_play_effect(SFX_SETTING);
        menu->next_mode = MENU_MODE_CREDITS;
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    } else if (menu->actions.enter) {
        sound_play_effect(SFX_SETTING);
        refresh(menu);
    } else if (menu->actions.options) {
        sound_play_effect(SFX_SETTING);
        export_report(menu);
    }
}

static void draw_line (int x, int y, menu_font_style_t style, const char *label, const char *value) {
    rdpq_text_printf(&(rdpq_textparms_t) {
        .width = COLUMN_WIDTH,
        .height = ROW_HEIGHT,
        .style_id = style,
        .wrap = WRAP_ELLIPSES,
    }, FNT_DEFAULT, x, y, "%s%s", label, value);
}

static void draw_heading (int x, int y, const char *heading) {
    draw_line(x, y, STL_BLUE, heading, "");
    ui_components_box_draw(x, y + ROW_HEIGHT, x + COLUMN_WIDTH, y + ROW_HEIGHT + 1, TAB_INACTIVE_BORDER_COLOR);
}

static void draw_storage_usage (uint64_t used, uint64_t total) {
    const int x = DASHBOARD_X;
    const int y = LOWER_Y + 130;
    const int width = COLUMN_WIDTH;
    const int height = 12;
    /* Capacity has been validated by filesystem_get_info. */
    float progress = (float)used / (float)total;
    int fill_width = (int)(progress * (width - 2));
    unsigned used_percent = hardware_usage_percent(used, total);
    hardware_usage_level_t level = hardware_usage_level(used_percent);
    color_t fill = level == HARDWARE_USAGE_CRITICAL ? RGBA32(0xE5, 0x45, 0x45, 0xFF) :
        level == HARDWARE_USAGE_WARNING ? RGBA32(0xDB, 0xA5, 0x2A, 0xFF) : PROGRESSBAR_DONE_COLOR;

    /* Draw the border and unfilled track even when the volume is empty. */
    ui_components_box_draw(x, y, x + width, y + height, SCROLLBAR_POSITION_COLOR);
    ui_components_box_draw(x + 1, y + 1, x + width - 1, y + height - 1,
        TAB_INACTIVE_BACKGROUND_COLOR);
    if (fill_width > 0) {
        ui_components_box_draw(x + 1, y + 1, x + 1 + fill_width, y + height - 1,
            fill);
    }

    rdpq_text_printf(&(rdpq_textparms_t) {
        .width = width,
        .height = ROW_HEIGHT,
        .style_id = STL_DEFAULT,
        .align = ALIGN_LEFT,
        .wrap = WRAP_ELLIPSES,
    }, FNT_DEFAULT, x, y + height + 4, "%u%% used", used_percent);
    rdpq_text_printf(&(rdpq_textparms_t) {
        .width = width,
        .height = ROW_HEIGHT,
        .style_id = STL_GRAY,
        .align = ALIGN_RIGHT,
        .wrap = WRAP_ELLIPSES,
    }, FNT_DEFAULT, x, y + height + 4, "%u%% free", 100u - used_percent);
}

static void draw (menu_t *menu, surface_t *d) {
    rdpq_attach(d, NULL);
    ui_components_background_draw();
    ui_components_tabs_draw(info_tabs, 3, 2, 162.0f);
    ui_components_layout_draw_tabbed();

    draw_heading(DASHBOARD_X, TOP_Y, "CONSOLE");
    draw_line(DASHBOARD_X, TOP_Y + 25, STL_DEFAULT, "", hardware.platform);
    draw_line(DASHBOARD_X, TOP_Y + 45, STL_DEFAULT, "TV standard: ", hardware.region);
    draw_line(DASHBOARD_X, TOP_Y + 65, STL_DEFAULT, "RDRAM: ", hardware.memory);
    draw_line(DASHBOARD_X, TOP_Y + 85, STL_DEFAULT, "Expansion Pak: ", hardware.expansion);
    draw_line(DASHBOARD_X, TOP_Y + 105, STL_DEFAULT, "FB: ", hardware.video);
    draw_line(DASHBOARD_X, TOP_Y + 125, STL_DEFAULT, "Scan: ", hardware.scan);
    draw_line(DASHBOARD_X, TOP_Y + 145, STL_DEFAULT, "64DD: ", hardware.disk);

    draw_heading(RIGHT_X, TOP_Y, "FLASHCART & CLOCK");
    draw_line(RIGHT_X, TOP_Y + 25, STL_DEFAULT, "", hardware.cart);
    draw_line(RIGHT_X, TOP_Y + 45, STL_DEFAULT, "Firmware: ", hardware.firmware);
    draw_line(RIGHT_X, TOP_Y + 65, STL_DEFAULT, "USB debug: ", hardware.usb);
    draw_line(RIGHT_X, TOP_Y + 85, STL_DEFAULT, "RTC: ", hardware.rtc);
    draw_line(RIGHT_X, TOP_Y + 105, STL_DEFAULT, "", hardware.clock);

    draw_heading(DASHBOARD_X, LOWER_Y, "STORAGE");
    draw_line(DASHBOARD_X, LOWER_Y + 25, STL_DEFAULT, "", hardware.storage);
    if (hardware.storage_available) {
        uint64_t used = hardware.fs.total_bytes - hardware.fs.free_bytes;
        draw_line(DASHBOARD_X, LOWER_Y + 45, STL_DEFAULT, "Filesystem: ", hardware.fs.type);
        draw_line(DASHBOARD_X, LOWER_Y + 65, STL_DEFAULT, "Total: ", hardware.total_capacity);
        draw_line(DASHBOARD_X, LOWER_Y + 85, STL_DEFAULT, "Used: ", hardware.used_capacity);
        draw_line(DASHBOARD_X, LOWER_Y + 105, STL_DEFAULT, "Free: ", hardware.free_capacity);
        draw_storage_usage(used, hardware.fs.total_bytes);
    } else {
        draw_line(DASHBOARD_X, LOWER_Y + 45, STL_GRAY, "Capacity: ", "Unavailable");
    }

    draw_heading(RIGHT_X, LOWER_Y, "CONTROLLERS");
    /* The SDK already polls Joybus; read cached state to reflect hotplug
       without introducing new bus transfers or storage activity. */
    JOYPAD_PORT_FOREACH (port) {
        char line[64];
        joypad_style_t style = joypad_get_style(port);
        format_controller(port, line, sizeof(line));
        int y = LOWER_Y + 25 + port * 34;
        draw_line(RIGHT_X, y, style == JOYPAD_STYLE_NONE ? STL_GRAY : STL_DEFAULT, line, "");
        if (has_pak(port)) {
            format_pak(port, line, sizeof(line));
            draw_line(RIGHT_X, y + 17, STL_GRAY, "  ", line);
        } else {
            paks[port].state = PAK_NOT_READ;
        }
    }

    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nB: Exit");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_TOP, "\n◀ Tabs ▶");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, hardware.sd ? "A: Refresh\nR: Export" : "\nA: Refresh");

    if (report_status[0])
        ui_components_messagebox_draw("%s\n\nA/B: Close", report_status);

    rdpq_detach_show();
}

void view_system_info_init (menu_t *menu) {
    report_status[0] = '\0';
    refresh(menu);
}

void view_system_info_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
}
