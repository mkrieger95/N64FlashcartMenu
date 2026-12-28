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
    for (int p = 0; p < BUTTON_PROFILE_CUSTOM; ++p) {
        for (int a = MENU_ACTION_ENTER; a <= MENU_ACTION_CONTEXT; ++a) {
            TEST_CHECK(button_profile_mask(p, NULL, a) == expected[p][a-1]);
        }
        for (unsigned bits = 0; bits < 64; ++bits) {
            menu_button_action_t action = MENU_ACTION_NONE;
            for (int a = MENU_ACTION_ENTER; a <= MENU_ACTION_CONTEXT; ++a) {
                if (expected[p][a-1] & bits) { action = a; break; }
            }
            TEST_CHECK(button_profile_action(p, NULL, bits) == action);
        }
    }
    TEST_CHECK(button_profile_validate(-1) == BUTTON_PROFILE_DEFAULT);
    TEST_CHECK(button_profile_validate(99) == BUTTON_PROFILE_DEFAULT);
    TEST_CHECK(button_profile_action(99, NULL, MENU_BUTTON_A) == MENU_ACTION_ENTER);
}

static void expect_prompt(const char *input, button_profile_t profile, unsigned style, bool glyphs, const char *expected) {
    char buf[256];
    size_t n = button_prompts_expand(buf, sizeof(buf), input, strlen(input), profile, NULL, style, glyphs);
    TEST_CHECK(n == strlen(expected));
    TEST_CHECK(strcmp(buf, expected) == 0);
    TEST_MSG("got %s; expected %s", buf, expected);
    TEST_CHECK(button_prompts_expand(NULL, 0, input, strlen(input), profile, NULL, style, glyphs) == n);
}

static void test_prompts(void) {
    expect_prompt(PROMPT_ENTER " Load " PROMPT_BACK " Back", BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "^08Ⓐ^00 Load ^01Ⓑ^00 Back");
    expect_prompt(PROMPT_ENTER " Load " PROMPT_BACK " Back", BUTTON_PROFILE_SWAP_AB, STL_DEFAULT, true, "^01Ⓑ^00 Load ^08Ⓐ^00 Back");
    expect_prompt(PROMPT_OPTIONS " " PROMPT_SETTINGS, BUTTON_PROFILE_SWAP_MENU, STL_DEFAULT, true, "^05Ⓢ^00 ^07Ⓡ^00");
    expect_prompt(PROMPT_OPTIONS " " PROMPT_SETTINGS, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "^07Ⓡ^00 ^05Ⓢ^00");
    expect_prompt(PROMPT_CONTEXT " " PROMPT_C_VERT, BUTTON_PROFILE_SWAP_BOTH, STL_DEFAULT, true, "^07Ⓛ^00/^07Ⓩ^00 ^03C▼/▲^00");
    expect_prompt(PROMPT_PHYSICAL_START, BUTTON_PROFILE_SWAP_BOTH, STL_DEFAULT, true, "^05Ⓢ^00");
    expect_prompt("^06" PROMPT_ENTER "^00 " PROMPT_BACK, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "^06^06Ⓐ^06^00 ^01Ⓑ^00");
    expect_prompt("^^06" PROMPT_ENTER, BUTTON_PROFILE_DEFAULT, STL_ORANGE, true, "^^06^08Ⓐ^04");
    expect_prompt(PROMPT_ENTER, BUTTON_PROFILE_SWAP_AB, STL_GRAY, false, "^06[B]^06");
    expect_prompt(PROMPT_CONTEXT " " PROMPT_SETTINGS " " PROMPT_C_VERT, BUTTON_PROFILE_DEFAULT, STL_DEFAULT, false, "^07[L]^00/^07[Z]^00 ^05[Start]^00 ^03C-U/D^00");
    expect_prompt("A: filename ^00", BUTTON_PROFILE_DEFAULT, STL_DEFAULT, true, "A: filename ^00");
    char tiny[4];
    TEST_CHECK(button_prompts_expand(tiny, sizeof(tiny), PROMPT_ENTER, 2, BUTTON_PROFILE_DEFAULT, NULL, STL_DEFAULT, true) == 9);
    TEST_CHECK(strcmp(tiny, "^08") == 0);
    char one[1] = {1};
    TEST_CHECK(button_prompts_expand(one, sizeof(one), PROMPT_BACK, 2, BUTTON_PROFILE_DEFAULT, NULL, STL_DEFAULT, false) == 9);
    TEST_CHECK(one[0] == 0);
}

static void test_custom_permutation(button_mapping_t mapping, unsigned slot, unsigned *count) {
    if (slot == BUTTON_MAPPING_SLOTS) {
        ++*count;
        TEST_CHECK(button_mapping_valid(&mapping));
        char serialized[BUTTON_MAPPING_SLOTS + 1];
        button_mapping_format(&mapping, serialized);
        button_mapping_t parsed;
        TEST_CHECK(button_mapping_parse(&parsed, serialized));
        TEST_CHECK(memcmp(&parsed, &mapping, sizeof(mapping)) == 0);
        for (unsigned bits = 0; bits < 64; ++bits) {
            menu_button_action_t expected = MENU_ACTION_NONE;
            for (unsigned i = 0; i < BUTTON_MAPPING_SLOTS; ++i) {
                if (bits & mapping.buttons[i]) {
                    expected = i >= 4 ? MENU_ACTION_CONTEXT : MENU_ACTION_ENTER + i;
                    break;
                }
            }
            TEST_CHECK(button_profile_action(BUTTON_PROFILE_CUSTOM, &mapping, bits) == expected);
        }
        static const char *glyphs[] = {"^08Ⓐ^00", "^01Ⓑ^00", "^07Ⓡ^00", "^05Ⓢ^00", "^07Ⓛ^00", "^07Ⓩ^00"};
        static const char *ascii[] = {"^08[A]^00", "^01[B]^00", "^07[R]^00", "^05[Start]^00", "^07[L]^00", "^07[Z]^00"};
        const char *input = PROMPT_ENTER " " PROMPT_BACK " " PROMPT_OPTIONS " " PROMPT_SETTINGS " " PROMPT_CONTEXT;
        unsigned indexes[BUTTON_MAPPING_SLOTS];
        for (unsigned i = 0; i < BUTTON_MAPPING_SLOTS; ++i)
            for (unsigned b = 0; b < BUTTON_MAPPING_SLOTS; ++b)
                if (mapping.buttons[i] == (1u << b)) indexes[i] = b;
        for (int mode = 0; mode < 2; ++mode) {
            const char **symbols = mode ? glyphs : ascii;
            char expected[128], actual[128];
            snprintf(expected, sizeof(expected), "%s %s %s %s %s/%s", symbols[indexes[0]], symbols[indexes[1]],
                symbols[indexes[2]], symbols[indexes[3]], symbols[indexes[4]], symbols[indexes[5]]);
            button_prompts_expand(actual, sizeof(actual), input, strlen(input), BUTTON_PROFILE_CUSTOM, &mapping, STL_DEFAULT, mode);
            TEST_CHECK(strcmp(expected, actual) == 0);
        }
        for (unsigned i = 0; i < BUTTON_MAPPING_SLOTS; ++i) {
            button_mapping_t edited = mapping;
            button_mapping_cycle(&edited, i, 1);
            TEST_CHECK(button_mapping_valid(&edited));
            button_mapping_cycle(&edited, i, -1);
            TEST_CHECK(memcmp(&edited, &mapping, sizeof(mapping)) == 0);
        }
        return;
    }
    for (unsigned i = slot; i < BUTTON_MAPPING_SLOTS; ++i) {
        button_mapping_t next = mapping;
        TEST_CHECK(button_mapping_assign(&next, slot, mapping.buttons[i]));
        test_custom_permutation(next, slot + 1, count);
    }
}

static void test_custom_mapping(void) {
    button_mapping_t mapping = BUTTON_MAPPING_DEFAULT;
    unsigned count = 0;
    test_custom_permutation(mapping, 0, &count);
    TEST_CHECK(count == 720);
    const char *bad[] = {NULL, "", "ABRSL", "ABRSLZZ", "AARSLZ", "ABRSLX", "abrslz"};
    for (unsigned i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i) {
        TEST_CHECK(!button_mapping_parse(&mapping, bad[i]));
        TEST_CHECK(button_mapping_valid(&mapping));
        TEST_CHECK(button_profile_mask(BUTTON_PROFILE_CUSTOM, &mapping, MENU_ACTION_ENTER) == MENU_BUTTON_A);
    }
    TEST_CHECK(!button_mapping_assign(&mapping, 6, MENU_BUTTON_A));
    TEST_CHECK(!button_mapping_assign(&mapping, 0, MENU_BUTTON_A | MENU_BUTTON_B));
    button_mapping_t invalid = {{0}};
    TEST_CHECK(button_profile_action(BUTTON_PROFILE_CUSTOM, &invalid, MENU_BUTTON_A) == MENU_ACTION_ENTER);
    TEST_ASSERT(button_mapping_parse(&mapping, "ZLRSBA"));
    char actual[256];
    const char *input = PROMPT_ENTER " " PROMPT_BACK " " PROMPT_OPTIONS " " PROMPT_SETTINGS " " PROMPT_CONTEXT " " PROMPT_PHYSICAL_START;
    button_prompts_expand(actual, sizeof(actual), input, strlen(input), BUTTON_PROFILE_CUSTOM, &mapping, STL_DEFAULT, true);
    TEST_CHECK(strcmp(actual, "^07Ⓩ^00 ^07Ⓛ^00 ^07Ⓡ^00 ^05Ⓢ^00 ^01Ⓑ^00/^08Ⓐ^00 ^05Ⓢ^00") == 0);
    button_prompts_expand(actual, sizeof(actual), input, strlen(input), BUTTON_PROFILE_CUSTOM, &mapping, STL_DEFAULT, false);
    TEST_CHECK(strcmp(actual, "^07[Z]^00 ^07[L]^00 ^07[R]^00 ^05[Start]^00 ^01[B]^00/^08[A]^00 ^05[Start]^00") == 0);
    const char *draft = button_mapping_prompt(&mapping, 0);
    button_prompts_expand(actual, sizeof(actual), draft, strlen(draft), BUTTON_PROFILE_SWAP_BOTH, NULL, STL_DEFAULT, true);
    TEST_CHECK(strcmp(actual, "^07Ⓩ^00") == 0);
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
    TEST_ASSERT(button_mapping_parse(&settings.custom_buttons, "ZLRSBA"));
    settings.button_profile = BUTTON_PROFILE_CUSTOM;
    settings_save(&settings);
    settings_load(&settings);
    TEST_CHECK(settings.button_profile == BUTTON_PROFILE_CUSTOM);
    TEST_CHECK(button_profile_mask(settings.button_profile, &settings.custom_buttons, MENU_ACTION_ENTER) == MENU_BUTTON_Z);
    settings.button_profile = BUTTON_PROFILE_DEFAULT;
    settings_save(&settings);
    settings_load(&settings);
    TEST_CHECK(button_profile_mask(BUTTON_PROFILE_CUSTOM, &settings.custom_buttons, MENU_ACTION_ENTER) == MENU_BUTTON_Z);
    write_config(path, "[menu]\nbutton_profile=4\ncustom_buttons=AARSLZ\n");
    settings_load(&settings);
    TEST_CHECK(settings.button_profile == BUTTON_PROFILE_DEFAULT);
    TEST_CHECK(button_profile_mask(BUTTON_PROFILE_CUSTOM, &settings.custom_buttons, MENU_ACTION_ENTER) == MENU_BUTTON_A);
    write_config(path, "[menu]\nbutton_profile=4\n");
    settings_load(&settings);
    TEST_CHECK(settings.button_profile == BUTTON_PROFILE_DEFAULT);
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
    {"All 720 custom mappings, swaps, and dynamic prompts", test_custom_mapping},
    {"INI round trip, compatibility and reset", test_persistence},
    {NULL, NULL}
};
