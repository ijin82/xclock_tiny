#ifndef XCLOCK_TINY_I18N_H
#define XCLOCK_TINY_I18N_H

typedef enum {
    LANG_EN = 0,
    LANG_RU = 1
} UiLang;

typedef enum {
    STR_TIMERS_MENU = 0,
    STR_HIDE_LAYOUT,
    STR_SHOW_LAYOUT,
    STR_SETTINGS_MENU,
    STR_QUIT,

    STR_SETTINGS_TITLE,
    STR_SETTINGS_TITLE_ASCII,
    STR_LANGUAGE,
    STR_LANG_NAME,
    STR_FONT_FAMILY,
    STR_FONT_SIZE,
    STR_KEYBOARD_LAYOUT,
    STR_TEXT_COLOR,
    STR_BACKGROUND,
    STR_OPACITY,
    STR_ON,
    STR_OFF,
    STR_RESET_DEFAULTS,
    STR_CLOSE,

    // Prepared for Phases 8-10 (Countdown Timers)
    STR_PAUSE,
    STR_RESUME,
    STR_RESTART,
    STR_TIMER_SETTINGS_MENU,
    STR_STOP_TIMER,
    STR_TIMERS_TITLE,
    STR_TIMER_SETTINGS_TITLE,
    STR_START,
    STR_NEW_PRESET,
    STR_DUPLICATE,
    STR_DELETE,
    STR_PRESET_NAME,
    STR_DURATION,
    STR_SHOW_NAME,
    STR_SHOW_SECONDS,
    STR_NOTIFICATION,
    STR_TIMER_FINISHED_FMT,

    STR_COUNT
} StrId;

const char *tr(UiLang lang, StrId id);
UiLang parse_ui_lang(const char *val);
const char *ui_lang_code(UiLang lang);

#endif
