#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <acutest.h>

#define debugf(...) ((void)0)
#define scratch_malloc malloc
#define scratch_free free
#include "../src/menu/ini_parser.c"
#include "../src/menu/settings.c"
#include "../src/menu/fonts.h"

bool file_exists(char *path) { return access(path, F_OK) == 0; }

static void test_mappings(void) {
    const unsigned expected[][5] = {
        {MENU_BUTTON_A, MENU_BUTTON_B, MENU_BUTTON_R, MENU_BUTTON_START, MENU_BUTTON_L | MENU_BUTTON_Z},
        {MENU_BUTTON_B, MENU_BUTTON_A, MENU_BUTTON_R, MENU_BUTTON_START, MENU_BUTTON_L | MENU_BUTTON_Z},
        {MENU_BUTTON_A, MENU_BUTTON_B, MENU_BUTTON_START, MENU_BUTTON_R, MENU_BUTTON_L | MENU_BUTTON_Z},
        {MENU_BUTTON_B, MENU_BUTTON_A, MENU_BUTTON_START, MENU_BUTTON_R, MENU_BUTTON_L | MENU_BUTTON_Z},
    };
    for (int p = 0; p < BUTTON_PROFILE_COUNT; ++p) {
        for (int a = MENU_ACTION_ENTER; a <= MENU_ACTION_CONTEXT; ++a) {
            TEST_CHECK(button_profile_mask(p, a) == expected[p][a-1]);
        }
        for (unsigned bits = 0; bits < 64; ++bits) {
            menu_button_action_t action = MENU_ACTION_NONE;
            for (int a = MENU_ACTION_ENTER; a <= MENU_ACTION_CONTEXT; ++a) {
                if (expected[p][a-1] & bits) { action = a; break; }
            }
            TEST_CHECK(button_profile_action(p, bits) == action);
        }
    }
    TEST_CHECK(button_profile_validate(-1) == BUTTON_PROFILE_DEFAULT);
    TEST_CHECK(button_profile_validate(99) == BUTTON_PROFILE_DEFAULT);
    TEST_CHECK(button_profile_action(99, MENU_BUTTON_A) == MENU_ACTION_ENTER);
}

static void expect_prompt(const char *input, button_profile_t profile, unsigned style, bool glyphs, const char *expected) {
    char buf[256];
    size_t n = button_prompts_expand(buf, sizeof(buf), input, strlen(input), profile, style, glyphs);
    TEST_CHECK(n == strlen(expected));
    TEST_CHECK(strcmp(buf, expected) == 0);
    TEST_MSG("got %s; expected %s", buf, expected);
    TEST_CHECK(button_prompts_expand(NULL, 0, input, strlen(input), profile, style, glyphs) == n);
}

static void test_prompts(void) {
    expect_prompt(PROMPT_ENTER " Load " PROMPT_BACK " Back", BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "^02Ⓐ^00 Load ^01Ⓑ^00 Back");
    expect_prompt(PROMPT_ENTER " Load " PROMPT_BACK " Back", BUTTON_PROFILE_SWAP_AB, STL_DEFAULT, true, "^01Ⓑ^00 Load ^02Ⓐ^00 Back");
    expect_prompt(PROMPT_OPTIONS " " PROMPT_SETTINGS, BUTTON_PROFILE_SWAP_MENU, STL_DEFAULT, true, "^05Ⓢ^00 ^07Ⓡ^00");
    expect_prompt(PROMPT_OPTIONS " " PROMPT_SETTINGS, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "^07Ⓡ^00 ^05Ⓢ^00");
    expect_prompt(PROMPT_CONTEXT " " PROMPT_C_VERT, BUTTON_PROFILE_SWAP_BOTH, STL_DEFAULT, true, "^07Ⓛ^00/^07Ⓩ^00 ^03C▼/▲^00");
    expect_prompt(PROMPT_PHYSICAL_START, BUTTON_PROFILE_SWAP_BOTH, STL_DEFAULT, true, "^05Ⓢ^00");
    expect_prompt("^06" PROMPT_ENTER "^00 " PROMPT_BACK, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "^06^06Ⓐ^06^00 ^01Ⓑ^00");
    expect_prompt("^^06" PROMPT_ENTER, BUTTON_PROFILE_DEFAULT, STL_ORANGE, true, "^^06^02Ⓐ^04");
    expect_prompt(PROMPT_ENTER, BUTTON_PROFILE_SWAP_AB, STL_GRAY, false, "^06[B]^06");
    expect_prompt(PROMPT_CONTEXT " " PROMPT_SETTINGS " " PROMPT_C_VERT, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, false, "^07[L]^00/^07[Z]^00 ^05[Start]^00 ^03C-U/D^00");
    expect_prompt("A: filename ^00", BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "A: filename ^00");
    char tiny[4];
    TEST_CHECK(button_prompts_expand(tiny, sizeof(tiny), PROMPT_ENTER, 2, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true) == 9);
    TEST_CHECK(strcmp(tiny, "^02") == 0);
    char one[1] = {1};
    TEST_CHECK(button_prompts_expand(one, sizeof(one), PROMPT_BACK, 2, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, false) == 9);
    TEST_CHECK(one[0] == 0);
}

static void write_config(const char *path, const char *contents) {
    FILE *fp = fopen(path, "w");
    TEST_ASSERT(fp != NULL);
    TEST_CHECK(fputs(contents, fp) >= 0);
    TEST_CHECK(fclose(fp) == 0);
}

static void test_persistence(void) {
    char path[] = "/tmp/menu-button-profile-XXXXXX";
    int fd = mkstemp(path);
    TEST_ASSERT(fd >= 0);
    close(fd);
    settings_init(path);
    settings_t settings = {0};
    write_config(path, "[menu]\nfirst_run=false\n");
    settings_load(&settings);
    TEST_CHECK(settings.button_profile == BUTTON_PROFILE_DEFAULT);
    TEST_CHECK(!settings.first_run);
    for (int p = 0; p < BUTTON_PROFILE_COUNT; ++p) {
        settings.button_profile = p;
        settings_save(&settings);
        settings.button_profile = -1;
        settings_load(&settings);
        TEST_CHECK(settings.button_profile == (button_profile_t)p);
        TEST_CHECK(!settings.first_run);
    }
    write_config(path, "[menu]\nbutton_profile=999\n");
    settings_load(&settings);
    TEST_CHECK(settings.button_profile == BUTTON_PROFILE_DEFAULT);
    write_config(path, "[menu]\nbutton_profile=bad\n");
    settings_load(&settings);
    TEST_CHECK(settings.button_profile == BUTTON_PROFILE_DEFAULT);
    settings_reset_to_defaults();
    settings_load(&settings);
    TEST_CHECK(settings.button_profile == BUTTON_PROFILE_DEFAULT);
    free(settings.default_directory);
    free(settings_path);
    settings_path = NULL;
    unlink(path);
}

TEST_LIST = {
    {"profile mappings and simultaneous-button priority", test_mappings},
    {"glyphs, styles, fallback and bounded prompt expansion", test_prompts},
    {"INI round trip, compatibility and reset", test_persistence},
    {NULL, NULL}
};
