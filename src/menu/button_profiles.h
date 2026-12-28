#ifndef BUTTON_PROFILES_H__
#define BUTTON_PROFILES_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Stable values stored in config.ini. */
typedef enum {
    BUTTON_PROFILE_DEFAULT = 0,
    BUTTON_PROFILE_SWAP_AB,
    BUTTON_PROFILE_SWAP_MENU,
    BUTTON_PROFILE_SWAP_BOTH,
    BUTTON_PROFILE_CUSTOM,
    BUTTON_PROFILE_COUNT,
} button_profile_t;

typedef enum {
    MENU_ACTION_NONE = 0,
    MENU_ACTION_ENTER,
    MENU_ACTION_BACK,
    MENU_ACTION_OPTIONS,
    MENU_ACTION_SETTINGS,
    MENU_ACTION_CONTEXT,
} menu_button_action_t;

/** SDK-independent button bits, translated once by actions.c. */
enum {
    MENU_BUTTON_A = 1u << 0,
    MENU_BUTTON_B = 1u << 1,
    MENU_BUTTON_R = 1u << 2,
    MENU_BUTTON_START = 1u << 3,
    MENU_BUTTON_L = 1u << 4,
    MENU_BUTTON_Z = 1u << 5,
};

/* Six physical buttons, each used exactly once. The last two slots
 * are interchangeable context aliases; neither can steal another action. */
#define BUTTON_MAPPING_SLOTS 6
typedef struct {
    uint8_t buttons[BUTTON_MAPPING_SLOTS];
} button_mapping_t;
#define BUTTON_MAPPING_DEFAULT { .buttons = {MENU_BUTTON_A, MENU_BUTTON_B, MENU_BUTTON_R, MENU_BUTTON_START, MENU_BUTTON_L, MENU_BUTTON_Z} }

button_profile_t button_profile_validate(int profile);
bool button_mapping_valid(const button_mapping_t *mapping);
button_mapping_t button_mapping_for_profile(button_profile_t profile, const button_mapping_t *custom);
bool button_mapping_parse(button_mapping_t *mapping, const char *text);
void button_mapping_format(const button_mapping_t *mapping, char text[BUTTON_MAPPING_SLOTS + 1]);
bool button_mapping_assign(button_mapping_t *mapping, unsigned slot, unsigned button);
void button_mapping_cycle(button_mapping_t *mapping, unsigned slot, int direction);
const char *button_mapping_prompt(const button_mapping_t *mapping, unsigned slot);
unsigned button_profile_mask(button_profile_t profile, const button_mapping_t *custom, menu_button_action_t action);
menu_button_action_t button_profile_action(button_profile_t profile, const button_mapping_t *custom, unsigned pressed);

/* Explicit markup tokens in authored menu strings. They expand after printf
 * formatting, so existing styles (including disabled gray) can be restored.
 * The control byte cannot occur in a valid FAT filename. Never use these as
 * ordinary file names or persistent user data.
 */
#define PROMPT_ENTER    "\x1f" "E"
#define PROMPT_BACK     "\x1f" "B"
#define PROMPT_OPTIONS  "\x1f" "O"
#define PROMPT_SETTINGS "\x1f" "S"
#define PROMPT_CONTEXT  "\x1f" "X"
#define PROMPT_C_VERT   "\x1f" "C"
#define PROMPT_PHYSICAL_START "\x1f" "T"
#define PROMPT_MARKER '\x1f'

/** Expand prompt markup into ordinary rdpq text and style codes.
 * A NULL/zero-sized destination only measures the required byte count.
 * Returns bytes required excluding NUL; truncation is detectable by the caller.
 */
size_t button_prompts_expand(char *dest, size_t capacity, const char *text, size_t length,
                             button_profile_t profile, const button_mapping_t *custom, unsigned base_style, bool glyphs);

#endif
