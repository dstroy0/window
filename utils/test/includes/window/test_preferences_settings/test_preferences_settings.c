// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_preferences_settings.c: the check of the settings that each program with Preferences takes. A setting goes into
// the values, the chrome or the palette by its key, and a key of the program goes to none. A wrong value changes
// nothing. The settings saved in a folder of the check read back, each through the program
#include "../../window_check.h"
#include "base/system_calls/query_internal.h"
#include "program/command_line/saved_setting.h"
#include "program/program_names.h"
#include "window/preferences_view_internal.h"

static WindowPreferencesView s_view;
static WindowChrome s_chrome;
static PaletteOwn s_palette;
static unsigned int s_applied;

static void program_applied(const WindowPreferencesViewCfg *args)
{
    s_applied += 1u;
    (void)window_preferences_view_setting_apply(args);
}

static const WindowPreferencesProgram s_program = {.applied = program_applied};

void setUp(void)
{
    cli_unity_begun();
    // each case counts its own checks, and saves into a folder of its own
    s_window_checks = 0u;
    s_window_failed = 0u;
    char home[PATH_MAX_LEN];
    cli_check_folder("preferences_settings_home", home);
    TEST_ASSERT_TRUE(
        EMBED_CALL(query_name_internal.environment_set, QueryNameCtx, .name = PROGRAM_SETTING "_HOME", .value = home));
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_view, .val = 0, .bytes = EMBED_SIZEOF(s_view));
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_chrome, .val = 0, .bytes = EMBED_SIZEOF(s_chrome));
    EMBED_CALL(palette_scheme.own_init, PaletteCfg, .scheme = SCHEME_DARK, .own = &s_palette);
    s_view.program = &s_program;
    s_view.chrome = &s_chrome;
    s_view.palette_own = &s_palette;
    s_applied = 0u;
}

void tearDown(void)
{
}

static int applied(const char *key, const char *value)
{
    return EMBED_CALL(window_preferences_view.setting_apply, WindowPreferencesViewCfg, .view = &s_view, .key = key,
                      .value = value);
}

void test_preferences_settings_apply(void)
{
    s_view.values.zoom_step = WINDOW_PREFERENCE_ZOOM_DEFAULT_STEP;
    cli_check(applied("zoom", "50") && (s_view.values.zoom_step == 0u), "the zoom takes its step");
    cli_check(applied("zoom", "51") && (s_view.values.zoom_step == 0u), "a zoom that is no step changes nothing");
    cli_check(applied("opacity.bar", "45") && (s_view.values.bar_percent == 45u), "the bar takes its opacity");
    cli_check(applied("opacity.bar", "4x") && applied("opacity.bar", "") && applied("opacity.bar", "1000") &&
                  applied("opacity.bar", EMBED_NULL) && (s_view.values.bar_percent == 45u),
              "a text that is no percent changes nothing");
    cli_check(applied("opacity.editor", "7") && (s_view.values.editor_percent == 7u), "the editor takes its opacity");
    cli_check(applied("reduce-motion", "true") && s_chrome.motion_saved && applied("reduce-motion", "false") &&
                  !s_chrome.motion_saved,
              "less motion goes on and off");
    cli_check(applied("freeze-lattice", "true") && s_chrome.lattice_frozen && applied("freeze-lattice", "no") &&
                  !s_chrome.lattice_frozen,
              "the lattice stands still and runs again");
    cli_check(applied("language", "system") && applied("language", "not a locale"),
              "the messages take their language, and a wrong one is a notice");
    cli_check(applied("keys.save", "Ctrl+Q"), "a command takes its keys");
    cli_check(!applied("wrap", "true"), "a setting of the program is not one of the window");
    window_checks_ended();
}

static Color color_at(unsigned int at)
{
    return EMBED_CALL(window_palette_at.name_color, PaletteAtCfg, .palette = &s_palette.colors, .at = at);
}

void test_preferences_settings_colors(void)
{
    char name[WINDOW_PREFERENCES_TEXT];
    char key[WINDOW_PREFERENCES_TEXT + 16u];
    EMBED_CALL(window_palette_at.name_name, PaletteAtCfg, .palette = &s_palette.colors, .at = 1u, .name = name,
               .size = EMBED_SIZEOF(name));
    VerbaLinea line = {key, EMBED_SIZEOF(key), 0ULL};
    mmgr_line_put(&line, WINDOW_PREFERENCES_COLOR_KEY);
    mmgr_line_put(&line, name);
    (void)mmgr_line_finish(&line);
    const Color first = color_at(0u);
    cli_check(applied(key, "#123456") && ((color_at(1u) & 0x00ffffffu) == 0x00123456u) && (color_at(0u) == first),
              "a color goes to its name alone");
    const Color set = color_at(1u);
    cli_check(applied(key, "no color") && (color_at(1u) == set) && applied(key, "#123456") && (color_at(1u) == set),
              "a text that is no color changes nothing");
    cli_check(applied("color.no-such-name", "#654321") && (color_at(1u) == set),
              "a name with no color changes nothing");
    window_checks_ended();
}

void test_preferences_settings_read(void)
{
    EMBED_CALL(window_preferences_view.setting_save, WindowPreferencesViewCfg, .key = "zoom", .value = "200");
    EMBED_CALL(window_preferences_view.setting_save, WindowPreferencesViewCfg, .key = "opacity.bar", .value = "12");
    EMBED_CALL(window_preferences_view.setting_save, WindowPreferencesViewCfg, .key = "freeze-lattice",
               .value = "true");
    char folder[PATH_MAX_LEN];
    cli_check(EMBED_CALL(folder_internal.home_folder, FolderCtx, .folder_out = folder), "the check has its folder");
    StateEntries entries = state_entries_alloc(&(StateEntriesCfg){.folder = folder, .owner = g_view_owner});
    cli_check(entries.count == 3u, "each setting is in the folder");
    s_chrome.motion_saved = 1;
    const unsigned int rows_before = s_view.values.rows;
    EMBED_CALL(window_preferences_view.settings_read, WindowPreferencesViewCfg, .view = &s_view, .entries = &entries);
    unsigned int step = 0u;
    cli_check(EMBED_CALL(window_preferences.preference_zoom_step, WindowPreferencesCfg, .percent = 200u,
                         .step_pointer = &step) &&
                  (s_view.values.zoom_step == step) && (s_view.values.bar_percent == 12u) && s_chrome.lattice_frozen &&
                  (s_applied == 3u),
              "each saved setting goes through the program");
    cli_check((s_view.values.editor_percent == WINDOW_PREFERENCES_EDITOR_PERCENT) && !s_chrome.motion_saved,
              "a setting that nothing saved is at its default");
    cli_check(EMBED_CALL(window_preferences_view.scale, WindowPreferencesViewCfg, .view_read = &s_view,
                         .system_scale = 150) == (150 * 200) / SCALE_ONE,
              "the scale is that of the system times the zoom");
    // A program can have rows of its own menus and plugins. Each has the switch of the motion, and a row in the section
    // of the changes and in that of the notices
    const WindowPreferenceValues *const values = &s_view.values;
    unsigned int switches = 0u;
    unsigned int modified = 0u;
    unsigned int notices = 0u;
    for (unsigned int at = 0u; at < values->rows; at += 1u)
    {
        switches += (values->row[at].type == WINDOW_PREFERENCE_TYPE_SWITCH) ? 1u : 0u;
        modified += (values->row[at].section == WINDOW_PREFERENCES_MODIFIED) ? 1u : 0u;
        notices += (values->row[at].section == WINDOW_PREFERENCES_NOTIFICATIONS) ? 1u : 0u;
    }
    cli_check((rows_before == 0u) && (switches >= 1u) && (modified >= 1u) && (notices >= 1u),
              "the rows are read again after the settings");
    state_entries_release(&(StateEntriesCfg){.entries = &entries});
    EMBED_CALL(window_preferences_view.settings_read, WindowPreferencesViewCfg, .view = &s_view);
    cli_check((s_view.values.zoom_step == WINDOW_PREFERENCE_ZOOM_DEFAULT_STEP) && (s_applied == 3u),
              "a program with no folder has the defaults");
    window_checks_ended();
}
