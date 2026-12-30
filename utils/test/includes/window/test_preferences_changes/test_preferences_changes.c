// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_preferences_changes.c: the check of what a key or a press changes in Preferences. Each type of row takes its
// step and its slide, saves its value under its key, and tells the program. The answers of the rights go to the store
// of the plugins. A button runs its command, and a color goes to its palette. The settings go to a folder of the check
#include "../../window_check.h"
#include "base/system_calls/query_internal.h"
#include "program/command_line/saved_setting.h"
#include "program/program_names.h"
#include "window/preferences_view_internal.h"

static WindowPreferencesView s_view;
static WindowChrome s_chrome;
static PaletteOwn s_palette;

// what the program of the check got: the calls of each type, the last setting and the last command
static struct
{
    unsigned int layouts;
    int layout_on;
    unsigned int applied;
    char key[WINDOW_PREFERENCES_TEXT];
    char value[WINDOW_PREFERENCES_TEXT];
    unsigned int runs;
    unsigned int words;
    int runs_answer;
    unsigned int tokened;
    int colored_answer;
    unsigned int right;
    unsigned int answer;
    int right_answer;
    int right_says;
    unsigned int sets;
} s_got;

static void text_kept(char *to, const char *from)
{
    (void)cellul.copy(&(CatenaFinitaCfg){.dst = to, .src = from, .cap = WINDOW_PREFERENCES_TEXT});
}

static void program_applied(const WindowPreferencesViewCfg *args)
{
    s_got.applied += 1u;
    text_kept(s_got.key, args->key);
    text_kept(s_got.value, args->value);
}

static int program_run(const WindowPreferencesViewCfg *args)
{
    s_got.runs += 1u;
    s_got.words = args->count;
    text_kept(s_got.key, args->name);
    return s_got.runs_answer;
}

static void program_layout(const WindowPreferencesViewCfg *args)
{
    s_got.layouts += 1u;
    s_got.layout_on = args->on;
}

static int program_colored(const WindowPreferencesViewCfg *args)
{
    (void)args;
    return s_got.colored_answer;
}

static void program_tokened(const WindowPreferencesViewCfg *args)
{
    s_got.tokened += 1u;
    text_kept(s_got.key, args->key);
    text_kept(s_got.value, args->name);
}

static const char *right_name(const PreferenceRightsCfg *args)
{
    static const char *const s_names[PREFERENCE_RIGHTS] = {"files", "network", "commands", "clipboard", "editor"};
    return s_names[args->right];
}

static int right_answer_set(const PreferenceRightsCfg *args)
{
    s_got.right = args->right;
    s_got.answer = args->answer;
    text_kept(s_got.key, args->id);
    if (s_got.right_says)
    {
        mmgr_line_put(args->err_msg, "the store of the check refuses");
    }
    return s_got.right_answer;
}

static int palette_colors(const PluginsIdEachCfg *args)
{
    args->each(&(PluginColorCfg){.context = args->context, .name = "keyword", .value = "#112233"});
    args->each(&(PluginColorCfg){.context = args->context, .name = "wrong", .value = "no color"});
    return 1;
}

static int palette_set(const PluginsIdNameValueCfg *args)
{
    s_got.sets += 1u;
    text_kept(s_got.value, args->value);
    return 1;
}

static const PreferenceRightsNs s_rights = {.right_name = right_name, .answer_set = right_answer_set};
static const PreferencePalettesNs s_palettes = {.colors = palette_colors, .set = palette_set};
static const WindowPreferencesProgram s_program = {.applied = program_applied,
                                                   .run = program_run,
                                                   .layout = program_layout,
                                                   .colored = program_colored,
                                                   .tokened = program_tokened,
                                                   .rights = &s_rights,
                                                   .palettes = &s_palettes};
// a program with no plugins and no theme of its own
static const WindowPreferencesProgram s_plain = {
    .applied = program_applied, .run = program_run, .layout = program_layout};

// the rows of the check, by their places
enum
{
    ROW_ZOOM,
    ROW_BAR,
    ROW_EDITOR,
    ROW_PERCENT,
    ROW_REDUCE,
    ROW_SWITCH,
    ROW_COUNT,
    ROW_RANGE,
    ROW_CHOICE,
    ROW_TEXT,
    ROW_RIGHT,
    ROW_KEYS,
    ROW_ACTION,
    ROW_AWAY,
    ROWS
};

static const WindowPreferenceRow s_rows[ROWS] = {
    [ROW_ZOOM] = {.key = "zoom", .type = WINDOW_PREFERENCE_TYPE_ZOOM, .value = "100%"},
    [ROW_BAR] = {.key = "opacity.bar", .type = WINDOW_PREFERENCE_TYPE_PERCENT, .value = "30%"},
    [ROW_EDITOR] = {.key = "opacity.editor", .type = WINDOW_PREFERENCE_TYPE_PERCENT, .value = "80%"},
    [ROW_PERCENT] = {.key = "opacity.other", .type = WINDOW_PREFERENCE_TYPE_PERCENT, .value = "50%"},
    [ROW_REDUCE] = {.key = "reduce-motion", .type = WINDOW_PREFERENCE_TYPE_SWITCH, .value = "off"},
    [ROW_SWITCH] = {.key = "wrap", .type = WINDOW_PREFERENCE_TYPE_SWITCH, .value = "off"},
    [ROW_COUNT] = {.key = "tab", .type = WINDOW_PREFERENCE_TYPE_COUNT, .value = "1"},
    [ROW_RANGE] = {.key = "size", .type = WINDOW_PREFERENCE_TYPE_RANGE, .value = "9", .least = 8u, .most = 10u},
    [ROW_CHOICE] = {.key = "ends", .type = WINDOW_PREFERENCE_TYPE_CHOICE, .value = "crlf", .note = "lf|crlf|cr"},
    [ROW_TEXT] = {.key = "name", .type = WINDOW_PREFERENCE_TYPE_TEXT, .value = "first"},
    [ROW_RIGHT] = {.key = "rights.my.plugin.network",
                   .type = WINDOW_PREFERENCE_TYPE_CHOICE,
                   .value = "ask",
                   .note = "ask|allow|refuse"},
    [ROW_KEYS] = {.key = "keys.save", .type = WINDOW_PREFERENCE_TYPE_KEY, .value = "Ctrl+S"},
    [ROW_ACTION] = {.key = "theme-next", .type = WINDOW_PREFERENCE_TYPE_ACTION, .label = "Next theme"},
    [ROW_AWAY] = {.key = "notice-show-again",
                  .type = WINDOW_PREFERENCE_TYPE_ACTION,
                  .section = WINDOW_PREFERENCES_NOTIFICATIONS,
                  .note = "Saved # files."},
};

// the view begun again with the rows of the check
static void view_begun(const WindowPreferencesProgram *program)
{
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_view, .val = 0, .bytes = EMBED_SIZEOF(s_view));
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_got, .val = 0, .bytes = EMBED_SIZEOF(s_got));
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_chrome, .val = 0, .bytes = EMBED_SIZEOF(s_chrome));
    EMBED_CALL(palette_scheme.own_init, PaletteCfg, .scheme = SCHEME_DARK, .own = &s_palette);
    s_view.program = program;
    s_view.chrome = &s_chrome;
    s_view.palette_own = &s_palette;
    s_view.values.zoom_step = WINDOW_PREFERENCE_ZOOM_DEFAULT_STEP;
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = s_view.values.row, .src = s_rows, .bytes = EMBED_SIZEOF(s_rows));
    s_view.values.rows = ROWS;
    s_view.preferences.section_rows[WINDOW_PREFERENCES_SETTINGS] = ROW_AWAY;
    s_view.preferences.section_first[WINDOW_PREFERENCES_NOTIFICATIONS] = ROW_AWAY;
    s_view.preferences.section_rows[WINDOW_PREFERENCES_NOTIFICATIONS] = 1u;
    s_view.preferences.section_first[WINDOW_PREFERENCES_SYNC] = ROWS;
    s_got.runs_answer = 1;
    s_got.right_answer = 1;
    saved_setting_passed();
}

static void changed(WindowPreferenceChange change)
{
    s_view.pending = 0;
    window_preferences_view_change(&(WindowPreferencesViewCfg){.view = &s_view, .change = &change});
}

static void stepped(unsigned int at, int by)
{
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_STEPPED, .at = at, .by = by});
}

static void slid(unsigned int at, unsigned int share)
{
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_SLID, .at = at, .share = share});
}

// whether the row `at` shows `value`
static int shows(unsigned int at, const char *value)
{
    return cellul.eq(
        &(CatenaFinitaCfg){.src = s_view.values.row[at].value, .other = value, .cap = WINDOW_PREFERENCES_TEXT});
}

// whether the setting saved last is `key` with the text `value`
static int saved(const char *key, const char *value)
{
    char key_text[NAME_MAX_LEN];
    char value_text[PATH_MAX_LEN];
    return EMBED_CALL(saved_setting.taken, SavedSettingCfg, .key_out = key_text, .value_out = value_text) &&
           cellul.eq(&(CatenaFinitaCfg){.src = key_text, .other = key, .cap = NAME_MAX_LEN}) &&
           cellul.eq(&(CatenaFinitaCfg){.src = value_text, .other = value, .cap = PATH_MAX_LEN});
}

static int unsaved(void)
{
    char key_text[NAME_MAX_LEN];
    char value_text[PATH_MAX_LEN];
    return !EMBED_CALL(saved_setting.taken, SavedSettingCfg, .key_out = key_text, .value_out = value_text);
}

static int got(const char *text, const char *wanted)
{
    return cellul.eq(&(CatenaFinitaCfg){.src = text, .other = wanted, .cap = WINDOW_PREFERENCES_TEXT});
}

void setUp(void)
{
    cli_unity_begun();
    // each case counts its own checks, and saves into a folder of its own
    s_window_checks = 0u;
    s_window_failed = 0u;
    char home[PATH_MAX_LEN];
    cli_check_folder("preferences_changes_home", home);
    TEST_ASSERT_TRUE(
        EMBED_CALL(query_name_internal.environment_set, QueryNameCtx, .name = PROGRAM_SETTING "_HOME", .value = home));
    view_begun(&s_program);
}

void tearDown(void)
{
}

void test_preferences_zoom(void)
{
    stepped(ROW_ZOOM, 1);
    cli_check((s_view.values.zoom_step == WINDOW_PREFERENCE_ZOOM_DEFAULT_STEP + 1u) && shows(ROW_ZOOM, "110%") &&
                  saved("zoom", "110") && (s_got.layout_on == 1) && s_view.pending,
              "a step of the zoom saves it and lays the window out");
    slid(ROW_ZOOM, 0u);
    cli_check((s_view.values.zoom_step == 0u) && shows(ROW_ZOOM, "50%") && saved("zoom", "50"),
              "a slide goes to the nearest step");
    slid(ROW_ZOOM, 0u);
    cli_check(unsaved(), "a slide to the same step saves nothing");
    slid(ROW_ZOOM, 5000u);
    cli_check(s_view.values.zoom_step == WINDOW_PREFERENCE_ZOOM_STEPS - 1u, "a slide stops at the end of its track");
    (void)saved("zoom", "");
    window_preferences_view_zoom_stepped(&(WindowPreferencesViewCfg){.view = &s_view, .by = 0});
    cli_check(shows(ROW_ZOOM, "100%") && saved("zoom", "100"), "the zoom goes back to its default");
    s_view.values.rows = 0u;
    window_preferences_view_zoom_stepped(&(WindowPreferencesViewCfg){.view = &s_view, .by = -1});
    cli_check((s_view.values.zoom_step == WINDOW_PREFERENCE_ZOOM_DEFAULT_STEP - 1u) && saved("zoom", "90"),
              "the zoom steps with no row");
    window_checks_ended();
}

void test_preferences_percents(void)
{
    // the rows show a percent with its mark, and the read of a percent takes digits alone
    text_kept(s_view.values.row[ROW_BAR].value, "30");
    stepped(ROW_BAR, 1);
    cli_check((s_view.values.bar_percent == 40u) && shows(ROW_BAR, "40%") && saved("opacity.bar", "40") &&
                  (s_got.layouts == 1u) && (s_got.layout_on == 0),
              "a step of the opacity of the bar moves what the window draws");
    text_kept(s_view.values.row[ROW_EDITOR].value, "80");
    stepped(ROW_EDITOR, -1);
    cli_check((s_view.values.editor_percent == 70u) && saved("opacity.editor", "70"),
              "a step back takes from the opacity of the editor");
    slid(ROW_PERCENT, 255u);
    cli_check(shows(ROW_PERCENT, "26%") && saved("opacity.other", "26") && (s_view.values.bar_percent == 40u) &&
                  (s_view.values.editor_percent == 70u),
              "a slide goes to the nearest percent of its own row");
    text_kept(s_view.values.row[ROW_PERCENT].value, "26");
    slid(ROW_PERCENT, 260u);
    cli_check(unsaved(), "a slide to the same percent saves nothing");
    window_checks_ended();
}

void test_preferences_switches(void)
{
    stepped(ROW_REDUCE, 1);
    cli_check(s_chrome.motion_saved && shows(ROW_REDUCE, "on") && saved("reduce-motion", "true"),
              "less motion asks for the opposite of what the window does");
    s_chrome.motion_still = 1;
    stepped(ROW_REDUCE, 1);
    cli_check(!s_chrome.motion_saved && shows(ROW_REDUCE, "off") && saved("reduce-motion", "false"),
              "less motion goes off again");
    stepped(ROW_SWITCH, 1);
    cli_check(shows(ROW_SWITCH, "on") && saved("wrap", "true") && got(s_got.key, "wrap") && got(s_got.value, "true"),
              "a switch turns on, and the program takes it");
    stepped(ROW_SWITCH, 1);
    cli_check(shows(ROW_SWITCH, "off") && saved("wrap", "false") && got(s_got.value, "false"), "a switch turns off");
    window_checks_ended();
}

void test_preferences_numbers(void)
{
    stepped(ROW_COUNT, 1);
    cli_check(shows(ROW_COUNT, "2") && saved("tab", "2"), "a count goes up by one");
    stepped(ROW_COUNT, -1);
    stepped(ROW_COUNT, -1);
    stepped(ROW_COUNT, -1);
    cli_check(shows(ROW_COUNT, "0") && saved("tab", "0"), "a count stops at zero");
    stepped(ROW_RANGE, 1);
    stepped(ROW_RANGE, 1);
    cli_check(shows(ROW_RANGE, "10") && saved("size", "10") && got(s_got.value, "10"), "a range stops at its most");
    stepped(ROW_RANGE, -1);
    stepped(ROW_RANGE, -1);
    stepped(ROW_RANGE, -1);
    cli_check(shows(ROW_RANGE, "8") && saved("size", "8"), "a range stops at its least");
    slid(ROW_RANGE, 500u);
    cli_check(shows(ROW_RANGE, "9") && saved("size", "9"), "a slide goes to the nearest number of the range");
    slid(ROW_RANGE, 500u);
    cli_check(unsaved(), "a slide to the same number saves nothing");
    slid(ROW_TEXT, 500u);
    cli_check(unsaved() && shows(ROW_TEXT, "first"), "a row with no track takes no slide");
    window_checks_ended();
}

void test_preferences_choices(void)
{
    stepped(ROW_CHOICE, 1);
    cli_check(shows(ROW_CHOICE, "cr") && saved("ends", "cr") && got(s_got.value, "cr"), "a choice goes to the next");
    stepped(ROW_CHOICE, 1);
    cli_check(shows(ROW_CHOICE, "cr"), "a choice stops at the last");
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_STEPPED, .at = ROW_CHOICE, .by = 1, .round = 1});
    cli_check(shows(ROW_CHOICE, "lf"), "a choice goes round past the last");
    stepped(ROW_CHOICE, -1);
    cli_check(shows(ROW_CHOICE, "lf"), "a choice stops at the first");
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_STEPPED, .at = ROW_CHOICE, .by = -1, .round = 1});
    cli_check(shows(ROW_CHOICE, "cr"), "a choice goes round past the first");
    saved_setting_passed();
    s_view.values.row[ROW_CHOICE].note[0] = '\0';
    stepped(ROW_CHOICE, 1);
    cli_check(shows(ROW_CHOICE, "cr") && unsaved(), "a row with no choices stays");
    window_checks_ended();
}

void test_preferences_rights(void)
{
    stepped(ROW_RIGHT, 1);
    cli_check(shows(ROW_RIGHT, "allow") && (s_got.right == 1u) && (s_got.answer == PREFERENCE_RIGHT_ALLOWED) &&
                  got(s_got.key, "my.plugin") && unsaved(),
              "an answer goes to the store of the plugins and not to the settings");
    s_got.right_answer = 0;
    stepped(ROW_RIGHT, 1);
    cli_check(shows(ROW_RIGHT, "allow") && (s_got.answer == PREFERENCE_RIGHT_REFUSED),
              "a refusal of the store leaves the row");
    s_got.right_says = 1;
    stepped(ROW_RIGHT, 1);
    cli_check(shows(ROW_RIGHT, "allow"), "a refusal with its reason leaves the row");
    s_got.right_answer = 1;
    text_kept(s_view.values.row[ROW_RIGHT].key, "rights.");
    stepped(ROW_RIGHT, 1);
    cli_check(s_got.right == PREFERENCE_RIGHTS, "a key with no plugin names no right");
    (void)cellul.copy(&(CatenaFinitaCfg){.dst = s_view.values.row[ROW_RIGHT].note,
                                         .src = "a|b|c|d",
                                         .cap = EMBED_SIZEOF(s_view.values.row[ROW_RIGHT].note)});
    text_kept(s_view.values.row[ROW_RIGHT].value, "c");
    stepped(ROW_RIGHT, 1);
    cli_check(shows(ROW_RIGHT, "c"), "a right has three answers and no more");
    view_begun(&s_plain);
    stepped(ROW_RIGHT, 1);
    cli_check(shows(ROW_RIGHT, "ask"), "a program with no plugins stores no answer");
    window_checks_ended();
}

void test_preferences_typed(void)
{
    WindowPreferences *const preferences = &s_view.preferences;
    stepped(ROW_TEXT, 1);
    cli_check(preferences->entering && (preferences->entered_length == 5u) && (preferences->entered[0] == 'f'),
              "a row of text takes keys from its value");
    text_kept(preferences->entered, "second");
    preferences->entered_length = 6u;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_TYPED, .at = ROW_TEXT});
    cli_check(shows(ROW_TEXT, "second") && saved("name", "second") && got(s_got.value, "second"),
              "the typed text is the value");
    text_kept(preferences->entered, "Ctrl+Q");
    preferences->entered_length = 6u;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_KEYED, .at = ROW_KEYS});
    cli_check(shows(ROW_KEYS, "Ctrl+Q") && saved("keys.save", "Ctrl+Q"), "the keys pressed are the keys of the row");
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_UNKEYED, .at = ROW_KEYS});
    cli_check(shows(ROW_KEYS, "") && saved("keys.save", ""), "the keys of a row go off");
    preferences->displayed = 1;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_CLOSED});
    cli_check(!preferences->displayed && !preferences->entering, "Preferences closes and takes no more keys");
    window_checks_ended();
}

void test_preferences_buttons(void)
{
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_ACTED, .at = ROW_ACTION});
    cli_check((s_got.runs == 1u) && (s_got.words == 0u) && got(s_got.key, "theme-next") && (s_view.values.rows == ROWS),
              "a button runs its command with no word");
    s_got.runs_answer = 0;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_ACTED, .at = ROW_AWAY});
    cli_check((s_got.words == 1u) && (s_view.values.rows == ROWS), "a command that the program does not have stays");
    s_got.runs_answer = 1;
    s_view.preferences.section = WINDOW_PREFERENCES_NOTIFICATIONS;
    s_view.preferences.marked = 3u;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_ACTED, .at = ROW_AWAY});
    cli_check((s_view.values.rows == ROW_AWAY) && (s_view.preferences.rows == 0u) &&
                  (s_view.preferences.marked == 0u) &&
                  (s_view.preferences.section_first[WINDOW_PREFERENCES_SYNC] == ROW_AWAY),
              "a type shown again leaves its section");
    text_kept(s_view.values.row[0].key, "notice-show-again");
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_ACTED, .at = 0u});
    cli_check((s_view.values.rows == ROW_AWAY - 1u) && got(s_view.values.row[0].key, "opacity.bar"),
              "the rows after it go up a place");
    window_checks_ended();
}

void test_preferences_past_the_rows(void)
{
    static const unsigned int s_types[] = {WINDOW_PREFERENCE_STEPPED, WINDOW_PREFERENCE_SLID,
                                           WINDOW_PREFERENCE_ACTED,   WINDOW_PREFERENCE_KEYED,
                                           WINDOW_PREFERENCE_TYPED,   WINDOW_PREFERENCE_NOTHING};
    for (unsigned int each = 0u; each < (EMBED_SIZEOF(s_types) / EMBED_SIZEOF(s_types[0])); each += 1u)
    {
        changed((WindowPreferenceChange){.type = s_types[each], .at = ROWS, .by = 1, .share = 500u});
    }
    cli_check(unsaved() && (s_got.runs == 0u) && (s_got.applied == 0u) && (s_got.layouts == 0u),
              "a change past the rows changes nothing");
    window_checks_ended();
}

void test_preferences_colors(void)
{
    const Color color = FORMATS_RGB(0x12u, 0x34u, 0x56u);
    const unsigned int named = EMBED_CALL(palette_length.name_count, PaletteLengthCfg, .palette = &s_palette.colors);
    WindowPreferenceChange change = {.type = WINDOW_PREFERENCE_COLORED, .color = color};
    s_got.colored_answer = 1;
    changed(change);
    cli_check(unsaved() && (s_got.layouts == 0u), "a program with a theme of its own takes the color");
    s_got.colored_answer = 0;
    changed(change);
    cli_check(
        (EMBED_CALL(window_palette_at.name_color, PaletteAtCfg, .palette = &s_palette.colors, .at = 0u) == color) &&
            !unsaved() && (s_got.layout_on == 1),
        "a color goes into the palette of the window and the settings");

    text_kept(s_view.preferences.palette_name[1], "plugin");
    s_view.preferences.palette_chosen = 1u;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_PALETTE, .at = 1u});
    const PaletteOwn *const choice = &s_view.palette_choice_own;
    cli_check((choice->colors.token_count == 1u) && (s_view.preferences.color_first == named),
              "a palette of a plugin shows its tokens after the colors of the window");
    change.at = named;
    changed(change);
    cli_check(
        (s_got.sets == 1u) && (s_got.tokened == 1u) && got(s_got.key, "plugin") && got(s_got.value, "keyword") &&
            (EMBED_CALL(window_palette_at.name_color, PaletteAtCfg, .palette = &choice->colors, .at = named) == color),
        "a color of a token goes to its plugin");
    change.at = named + 1u;
    changed(change);
    change.at = 0u;
    changed(change);
    cli_check(s_got.sets == 1u, "a color that is no token of the plugin stays");
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_PALETTE, .at = 0u});
    cli_check(s_view.preferences.color_first == 0u, "the palette of the window shows from its first color");
    window_checks_ended();
}

void test_preferences_plain_program(void)
{
    view_begun(&s_plain);
    text_kept(s_view.preferences.palette_name[1], "plugin");
    s_view.preferences.palette_chosen = 1u;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_PALETTE, .at = 1u});
    cli_check(s_view.palette_choice_own.colors.token_count == 0u, "a program with no palettes has no tokens");
    EMBED_CALL(palette_own_name.token_add, PaletteOwnNameCfg, .own = &s_view.palette_choice_own, .name = "keyword",
               .color = FORMATS_RGB(1u, 2u, 3u));
    changed((WindowPreferenceChange){
        .type = WINDOW_PREFERENCE_COLORED, .at = s_view.preferences.color_first, .color = FORMATS_RGB(9u, 9u, 9u)});
    cli_check((s_got.sets == 0u) && (s_got.tokened == 0u) && s_view.pending,
              "a token changes in the shown palette alone");
    s_view.preferences.palette_chosen = 0u;
    changed((WindowPreferenceChange){.type = WINDOW_PREFERENCE_COLORED, .color = FORMATS_RGB(9u, 9u, 9u)});
    cli_check(!unsaved(), "a program with no theme saves the color");
    window_checks_ended();
}
