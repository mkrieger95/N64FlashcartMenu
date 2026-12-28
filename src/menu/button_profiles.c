#include "button_profiles.h"
#include "fonts.h"

button_profile_t button_profile_validate(int profile) {
    return profile >= BUTTON_PROFILE_DEFAULT && profile < BUTTON_PROFILE_COUNT
        ? (button_profile_t) profile : BUTTON_PROFILE_DEFAULT;
}

unsigned button_profile_mask(button_profile_t profile, menu_button_action_t action) {
    profile = button_profile_validate(profile);
    bool swap_ab = profile == BUTTON_PROFILE_SWAP_AB || profile == BUTTON_PROFILE_SWAP_BOTH;
    bool swap_menu = profile == BUTTON_PROFILE_SWAP_MENU || profile == BUTTON_PROFILE_SWAP_BOTH;
    switch (action) {
        case MENU_ACTION_ENTER: return swap_ab ? MENU_BUTTON_B : MENU_BUTTON_A;
        case MENU_ACTION_BACK: return swap_ab ? MENU_BUTTON_A : MENU_BUTTON_B;
        case MENU_ACTION_OPTIONS: return swap_menu ? MENU_BUTTON_START : MENU_BUTTON_R;
        case MENU_ACTION_SETTINGS: return swap_menu ? MENU_BUTTON_R : MENU_BUTTON_START;
        case MENU_ACTION_CONTEXT: return MENU_BUTTON_L | MENU_BUTTON_Z;
        default: return 0;
    }
}

menu_button_action_t button_profile_action(button_profile_t profile, unsigned pressed) {
    // Preserve the default logical action priority when buttons are pressed
    // simultaneously, irrespective of the selected physical mapping.
    for (int action = MENU_ACTION_ENTER; action <= MENU_ACTION_CONTEXT; ++action) {
        if (pressed & button_profile_mask(profile, action)) return action;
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
                             button_profile_t profile, unsigned base_style, bool glyphs) {
    prompt_output_t out = {dest, capacity, 0};
    unsigned style = base_style;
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
                case 'E': button = button_profile_mask(profile, MENU_ACTION_ENTER); break;
                case 'B': button = button_profile_mask(profile, MENU_ACTION_BACK); break;
                case 'O': button = button_profile_mask(profile, MENU_ACTION_OPTIONS); break;
                case 'S': button = button_profile_mask(profile, MENU_ACTION_SETTINGS); break;
                case 'T': button = MENU_BUTTON_START; break;
                case 'X':
                    button = button_profile_mask(profile, MENU_ACTION_CONTEXT);
                    if (button & MENU_BUTTON_L) append_button(&out, MENU_BUTTON_L, style, glyphs);
                    if ((button & MENU_BUTTON_L) && (button & MENU_BUTTON_Z)) append_char(&out, '/');
                    if (button & MENU_BUTTON_Z) append_button(&out, MENU_BUTTON_Z, style, glyphs);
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
