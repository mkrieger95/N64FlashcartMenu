#include "button_profiles.h"
#include "fonts.h"
#include <string.h>

button_profile_t button_profile_validate(int profile) {
    return profile >= BUTTON_PROFILE_DEFAULT && profile < BUTTON_PROFILE_COUNT
        ? (button_profile_t) profile : BUTTON_PROFILE_DEFAULT;
}

static const button_mapping_t default_mapping = BUTTON_MAPPING_DEFAULT;
static const char button_codes[] = "ABRSLZ";

bool button_mapping_valid(const button_mapping_t *mapping) {
    if (!mapping) return false;
    unsigned used = 0;
    for (unsigned i = 0; i < BUTTON_MAPPING_SLOTS; ++i) {
        unsigned b = mapping->buttons[i];
        if (!b || b > MENU_BUTTON_Z || (b & (b - 1)) || (used & b)) return false;
        used |= b;
    }
    return true;
}

bool button_mapping_parse(button_mapping_t *mapping, const char *text) {
    button_mapping_t candidate = default_mapping;
    bool valid = text && strlen(text) == BUTTON_MAPPING_SLOTS;
    if (valid) {
        for (unsigned i = 0; i < BUTTON_MAPPING_SLOTS; ++i) {
            const char *code = strchr(button_codes, text[i]);
            if (!code) { valid = false; break; }
            candidate.buttons[i] = 1u << (code - button_codes);
        }
    }
    valid = valid && button_mapping_valid(&candidate);
    *mapping = valid ? candidate : default_mapping;
    return valid;
}

void button_mapping_format(const button_mapping_t *mapping, char text[BUTTON_MAPPING_SLOTS + 1]) {
    if (!button_mapping_valid(mapping)) mapping = &default_mapping;
    for (unsigned i = 0; i < BUTTON_MAPPING_SLOTS; ++i) {
        for (unsigned b = 0; b < BUTTON_MAPPING_SLOTS; ++b) {
            if (mapping->buttons[i] == (1u << b)) text[i] = button_codes[b];
        }
    }
    text[BUTTON_MAPPING_SLOTS] = 0;
}

bool button_mapping_assign(button_mapping_t *mapping, unsigned slot, unsigned button) {
    if (!button_mapping_valid(mapping) || slot >= BUTTON_MAPPING_SLOTS) return false;
    for (unsigned i = 0; i < BUTTON_MAPPING_SLOTS; ++i) {
        if (mapping->buttons[i] == button) {
            mapping->buttons[i] = mapping->buttons[slot];
            mapping->buttons[slot] = button;
            return true;
        }
    }
    return false;
}

void button_mapping_cycle(button_mapping_t *mapping, unsigned slot, int direction) {
    if (!button_mapping_valid(mapping) || slot >= BUTTON_MAPPING_SLOTS || !direction) return;
    unsigned b = mapping->buttons[slot];
    unsigned next = direction > 0 ? (b == MENU_BUTTON_Z ? MENU_BUTTON_A : b << 1)
                                  : (b == MENU_BUTTON_A ? MENU_BUTTON_Z : b >> 1);
    button_mapping_assign(mapping, slot, next);
}

/* Physical glyph tokens are independent of the active profile, for the editor's draft. */
const char *button_mapping_prompt(const button_mapping_t *mapping, unsigned slot) {
    if (!button_mapping_valid(mapping) || slot >= BUTTON_MAPPING_SLOTS) return "";
    switch (mapping->buttons[slot]) {
        case MENU_BUTTON_A: return "\x1f" "a";
        case MENU_BUTTON_B: return "\x1f" "b";
        case MENU_BUTTON_R: return "\x1f" "r";
        case MENU_BUTTON_START: return PROMPT_PHYSICAL_START;
        case MENU_BUTTON_L: return "\x1f" "l";
        case MENU_BUTTON_Z: return "\x1f" "z";
        default: return "";
    }
}

button_mapping_t button_mapping_for_profile(button_profile_t profile, const button_mapping_t *custom) {
    profile = button_profile_validate(profile);
    if (profile == BUTTON_PROFILE_CUSTOM && button_mapping_valid(custom)) return *custom;
    button_mapping_t mapping = default_mapping;
    if (profile == BUTTON_PROFILE_SWAP_AB || profile == BUTTON_PROFILE_SWAP_BOTH)
        button_mapping_assign(&mapping, 0, MENU_BUTTON_B);
    if (profile == BUTTON_PROFILE_SWAP_MENU || profile == BUTTON_PROFILE_SWAP_BOTH)
        button_mapping_assign(&mapping, 2, MENU_BUTTON_START);
    return mapping;
}

static unsigned mapping_mask(const button_mapping_t *mapping, menu_button_action_t action) {
    if (action >= MENU_ACTION_ENTER && action < MENU_ACTION_CONTEXT)
        return mapping->buttons[action - MENU_ACTION_ENTER];
    if (action == MENU_ACTION_CONTEXT) return mapping->buttons[4] | mapping->buttons[5];
    return 0;
}

unsigned button_profile_mask(button_profile_t profile, const button_mapping_t *custom, menu_button_action_t action) {
    button_mapping_t mapping = button_mapping_for_profile(profile, custom);
    return mapping_mask(&mapping, action);
}

menu_button_action_t button_profile_action(button_profile_t profile, const button_mapping_t *custom, unsigned pressed) {
    // Resolve the validated mapping once per input update.
    button_mapping_t mapping = button_mapping_for_profile(profile, custom);
    for (int action = MENU_ACTION_ENTER; action <= MENU_ACTION_CONTEXT; ++action) {
        if (pressed & mapping_mask(&mapping, action)) return action;
    }
    return MENU_ACTION_NONE;
}

typedef struct {
    char *dest;
    size_t capacity;
    size_t length;
} prompt_output_t;

static void append_char(prompt_output_t *out, char c) {
    if (out->length + 1 < out->capacity) out->dest[out->length] = c;
    ++out->length;
}

static void append_text(prompt_output_t *out, const char *text) {
    while (*text) append_char(out, *text++);
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static void append_style(prompt_output_t *out, unsigned style) {
    static const char hex[] = "0123456789ABCDEF";
    append_char(out, '^');
    append_char(out, hex[(style >> 4) & 15]);
    append_char(out, hex[style & 15]);
}

static void append_button(prompt_output_t *out, unsigned button, unsigned previous_style, bool glyphs) {
    const char *symbol;
    unsigned color;
    switch (button) {
        case MENU_BUTTON_A: symbol = glyphs ? "Ⓐ" : "[A]"; color = STL_BUTTON_A; break;
        case MENU_BUTTON_B: symbol = glyphs ? "Ⓑ" : "[B]"; color = STL_GREEN; break;
        case MENU_BUTTON_START: symbol = glyphs ? "Ⓢ" : "[Start]"; color = STL_RED; break;
        case MENU_BUTTON_R: symbol = glyphs ? "Ⓡ" : "[R]"; color = STL_BUTTON_NEUTRAL; break;
        case MENU_BUTTON_L: symbol = glyphs ? "Ⓛ" : "[L]"; color = STL_BUTTON_NEUTRAL; break;
        case MENU_BUTTON_Z: symbol = glyphs ? "Ⓩ" : "[Z]"; color = STL_BUTTON_NEUTRAL; break;
        default: return;
    }
    if (previous_style == STL_GRAY) color = STL_GRAY;
    append_style(out, color);
    append_text(out, symbol);
    append_style(out, previous_style);
}

size_t button_prompts_expand(char *dest, size_t capacity, const char *text, size_t length,
                             button_profile_t profile, const button_mapping_t *custom, unsigned base_style, bool glyphs) {
    prompt_output_t out = {dest, capacity, 0};
    unsigned style = base_style;
    button_mapping_t mapping = button_mapping_for_profile(profile, custom);
    for (size_t i = 0; i < length; ++i) {
        if (text[i] == '^' && i + 1 < length) {
            if (text[i + 1] == '^') {
                append_char(&out, text[i++]);
                append_char(&out, text[i]);
                continue;
            }
            if (i + 2 < length && hex_digit(text[i + 1]) >= 0 && hex_digit(text[i + 2]) >= 0) {
                style = (unsigned) (hex_digit(text[i + 1]) * 16 + hex_digit(text[i + 2]));
                append_char(&out, text[i++]);
                append_char(&out, text[i++]);
                append_char(&out, text[i]);
                continue;
            }
        }
        if (text[i] == PROMPT_MARKER && i + 1 < length) {
            unsigned button = 0;
            switch (text[i + 1]) {
                case 'E': button = mapping_mask(&mapping, MENU_ACTION_ENTER); break;
                case 'B': button = mapping_mask(&mapping, MENU_ACTION_BACK); break;
                case 'O': button = mapping_mask(&mapping, MENU_ACTION_OPTIONS); break;
                case 'S': button = mapping_mask(&mapping, MENU_ACTION_SETTINGS); break;
                case 'T': button = MENU_BUTTON_START; break;
                case 'a': button = MENU_BUTTON_A; break;
                case 'b': button = MENU_BUTTON_B; break;
                case 'r': button = MENU_BUTTON_R; break;
                case 'l': button = MENU_BUTTON_L; break;
                case 'z': button = MENU_BUTTON_Z; break;
                case 'X':
                    append_button(&out, mapping.buttons[4], style, glyphs);
                    append_char(&out, '/');
                    append_button(&out, mapping.buttons[5], style, glyphs);
                    ++i;
                    continue;
                case 'C':
                    append_style(&out, style == STL_GRAY ? STL_GRAY : STL_YELLOW);
                    append_text(&out, glyphs ? "C▼/▲" : "C-U/D");
                    append_style(&out, style);
                    ++i;
                    continue;
            }
            if (button) {
                append_button(&out, button, style, glyphs);
                ++i;
                continue;
            }
        }
        append_char(&out, text[i]);
    }
    if (capacity) dest[out.length < capacity ? out.length : capacity - 1] = '\0';
    return out.length;
}
