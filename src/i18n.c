#include "i18n.h"

#include <strings.h>

// Isolated UI localization table (English / Russian) per AGENTS.md.
static const char *const k_strings_en[STR_COUNT] = {
    [STR_TIMERS_MENU]          = "Timers...",
    [STR_HIDE_LAYOUT]          = "Hide Layout",
    [STR_SHOW_LAYOUT]          = "Show Layout",
    [STR_SETTINGS_MENU]        = "Settings...",
    [STR_QUIT]                 = "Quit",

    [STR_SETTINGS_TITLE]       = "XClock Tiny — Settings",
    [STR_SETTINGS_TITLE_ASCII] = "XClock Tiny - Settings",
    [STR_LANGUAGE]             = "Language",
    [STR_LANG_NAME]            = "English",
    [STR_FONT_FAMILY]          = "Font Family",
    [STR_FONT_SIZE]            = "Font Size",
    [STR_KEYBOARD_LAYOUT]      = "Keyboard Layout",
    [STR_TEXT_COLOR]           = "Text Color",
    [STR_BACKGROUND]           = "Background",
    [STR_OPACITY]              = "Opacity",
    [STR_ON]                   = "On",
    [STR_OFF]                  = "Off",
    [STR_RESET_DEFAULTS]       = "Reset Defaults",
    [STR_CLOSE]                = "Close",
    [STR_COLOR_PICKER_TITLE]       = "XClock Tiny — Color",
    [STR_COLOR_PICKER_TITLE_ASCII] = "XClock Tiny - Color",
    [STR_HUE]                      = "Hue",
    [STR_HEX]                      = "Hex",
    [STR_PREVIEW]                  = "Preview",
    [STR_OK]                       = "OK",
    [STR_CANCEL]                   = "Cancel",

    [STR_PAUSE]                = "Pause",
    [STR_RESUME]               = "Resume",
    [STR_RESTART]              = "Restart",
    [STR_TIMER_SETTINGS_MENU]  = "Timer Settings...",
    [STR_STOP_TIMER]           = "Stop Timer",
    [STR_TIMERS_TITLE]               = "XClock Tiny — Timers",
    [STR_TIMERS_TITLE_ASCII]         = "XClock Tiny - Timers",
    [STR_TIMER_SETTINGS_TITLE]       = "XClock Tiny — Timer Settings",
    [STR_TIMER_SETTINGS_TITLE_ASCII] = "XClock Tiny - Timer Settings",
    [STR_QUICK_TIMER]                = "Quick Timer",
    [STR_PRESETS]                    = "Presets",
    [STR_START]                      = "Start",
    [STR_NEW_PRESET]                 = "+ New Preset",
    [STR_EDIT]                       = "Edit",
    [STR_COPY]                       = "Copy",
    [STR_DUPLICATE]                  = "Duplicate",
    [STR_DELETE]                     = "Delete",
    [STR_RESET_PRESETS]              = "Reset Presets",
    [STR_TIMERS_HINT]                = "Right-click a timer pill to pause or stop",
    [STR_PRESET_NAME]                = "Name",
    [STR_DURATION]                   = "Duration",
    [STR_SHOW_NAME]                  = "Show Name",
    [STR_SHOW_SECONDS]               = "Show Seconds",
    [STR_NOTIFICATION]               = "Notification",
    [STR_SHOW_TOOLTIP]               = "Show Tooltip",
    [STR_MESSAGE]                    = "Message",
    [STR_AUTO_MSG]                   = "Auto",
    [STR_COPY_CLOCK_STYLE]           = "Copy Clock Style",
    [STR_TIMER_FINISHED_FMT]         = "Timer '%s' finished!",
    [STR_ADD_5_MINUTES]              = "+5 min"
};

static const char *const k_strings_ru[STR_COUNT] = {
    [STR_TIMERS_MENU]          = "Таймеры...",
    [STR_HIDE_LAYOUT]          = "Скрыть раскладку",
    [STR_SHOW_LAYOUT]          = "Показать раскладку",
    [STR_SETTINGS_MENU]        = "Настройки...",
    [STR_QUIT]                 = "Выход",

    [STR_SETTINGS_TITLE]       = "XClock Tiny — Настройки",
    [STR_SETTINGS_TITLE_ASCII] = "XClock Tiny - Settings",
    [STR_LANGUAGE]             = "Язык",
    [STR_LANG_NAME]            = "Русский",
    [STR_FONT_FAMILY]          = "Шрифт",
    [STR_FONT_SIZE]            = "Размер шрифта",
    [STR_KEYBOARD_LAYOUT]      = "Раскладка",
    [STR_TEXT_COLOR]           = "Цвет текста",
    [STR_BACKGROUND]           = "Цвет фона",
    [STR_OPACITY]              = "Непрозрачность",
    [STR_ON]                   = "Вкл",
    [STR_OFF]                  = "Выкл",
    [STR_RESET_DEFAULTS]       = "По умолчанию",
    [STR_CLOSE]                = "Закрыть",
    [STR_COLOR_PICKER_TITLE]       = "XClock Tiny — Цвет",
    [STR_COLOR_PICKER_TITLE_ASCII] = "XClock Tiny - Color",
    [STR_HUE]                      = "Оттенок",
    [STR_HEX]                      = "Hex",
    [STR_PREVIEW]                  = "Просмотр",
    [STR_OK]                       = "OK",
    [STR_CANCEL]                   = "Отмена",

    [STR_PAUSE]                = "Пауза",
    [STR_RESUME]               = "Продолжить",
    [STR_RESTART]              = "Перезапустить",
    [STR_TIMER_SETTINGS_MENU]  = "Настройки таймера...",
    [STR_STOP_TIMER]           = "Остановить таймер",
    [STR_TIMERS_TITLE]               = "XClock Tiny — Таймеры",
    [STR_TIMERS_TITLE_ASCII]         = "XClock Tiny - Timers",
    [STR_TIMER_SETTINGS_TITLE]       = "XClock Tiny — Настройки таймера",
    [STR_TIMER_SETTINGS_TITLE_ASCII] = "XClock Tiny - Timer Settings",
    [STR_QUICK_TIMER]                = "Быстрый таймер",
    [STR_PRESETS]                    = "Пресеты",
    [STR_START]                      = "Старт",
    [STR_NEW_PRESET]                 = "+ Новый пресет",
    [STR_EDIT]                       = "Опции",
    [STR_COPY]                       = "Копия",
    [STR_DUPLICATE]                  = "Дублировать",
    [STR_DELETE]                     = "Удалить",
    [STR_RESET_PRESETS]              = "Сбросить пресеты",
    [STR_TIMERS_HINT]                = "ПКМ по таймеру — пауза или остановка",
    [STR_PRESET_NAME]                = "Название",
    [STR_DURATION]                   = "Длительность",
    [STR_SHOW_NAME]                  = "Показывать имя",
    [STR_SHOW_SECONDS]               = "Показывать секунды",
    [STR_NOTIFICATION]               = "Уведомление",
    [STR_SHOW_TOOLTIP]               = "Показывать подсказку",
    [STR_MESSAGE]                    = "Сообщение",
    [STR_AUTO_MSG]                   = "Авто",
    [STR_COPY_CLOCK_STYLE]           = "Стиль часов",
    [STR_TIMER_FINISHED_FMT]         = "Таймер «%s» завершён!",
    [STR_ADD_5_MINUTES]              = "+5 мин"
};

const char *tr(UiLang lang, StrId id) {
    if (id < 0 || id >= STR_COUNT) {
        return "";
    }
    if (lang == LANG_RU) {
        return k_strings_ru[id] ? k_strings_ru[id] : k_strings_en[id];
    }
    return k_strings_en[id] ? k_strings_en[id] : "";
}

UiLang parse_ui_lang(const char *val) {
    if (val && (strcasecmp(val, "ru") == 0 ||
                strcasecmp(val, "ru_ru") == 0 ||
                strcasecmp(val, "russian") == 0)) {
        return LANG_RU;
    }
    return LANG_EN;
}

const char *ui_lang_code(UiLang lang) {
    return (lang == LANG_RU) ? "ru" : "en";
}
