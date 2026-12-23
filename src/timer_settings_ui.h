#ifndef XCLOCK_TINY_TIMER_SETTINGS_UI_H
#define XCLOCK_TINY_TIMER_SETTINGS_UI_H

#include "app.h"
#include "ewmh.h"
#include "text_edit.h"

#define TSET_W 608
#define TSET_H 608

#define TSET_CHG_NONE  0
#define TSET_CHG_META  (1 << 0)
#define TSET_CHG_FONT  (1 << 1)
#define TSET_CHG_COLOR (1 << 2)
#define TSET_CHG_PICKER_TEXT (1 << 3)
#define TSET_CHG_PICKER_BG   (1 << 4)

typedef enum {
    TS_FOCUS_NONE = 0,
    TS_FOCUS_NAME,
    TS_FOCUS_HH,
    TS_FOCUS_MM,
    TS_FOCUS_SS,
    TS_FOCUS_MSG,
    TS_FOCUS_TEXT_HEX,
    TS_FOCUS_BG_HEX
} TimerSetFocus;

typedef struct {
    Window win;
    Visual *visual;
    Colormap cmap;
    int depth;
    Pixmap pix;
    GC gc;
    uint32_t *canvas;
    XftDraw *draw;
    XftFont *font_ui;
    XftFont *font_bold;
    XftFont *font_mono;
    XftColor col_text;
    XftColor col_muted;
    int colors_allocated;

    XIM xim;
    XIC xic;

    int target_preset_id;
    int target_active_idx;
    TimerPreset working;

    int dur_hh;
    int dur_mm;
    int dur_ss;
    int typed_digits;
    TextEdit edit;
    TextEditHexColor hex;

    char **fonts;
    int font_count;
    int font_idx;
    int dropdown_open;
    int dropdown_scroll;
    int dropdown_hover;

    TimerSetFocus focus;
    char text_hex_buf[8];
    char bg_hex_buf[8];
    int hover_id;
} TimerSettingsDialog;

void timer_settings_dialog_init(TimerSettingsDialog *tsd);

void open_timer_settings_dialog(Display *d, int screen, Window root,
                                const EwmhAtoms *atoms,
                                TimerSettingsDialog *tsd,
                                const AppConfig *clock_cfg,
                                const TimerPreset *source,
                                int target_preset_id,
                                int target_active_idx);

void close_timer_settings_dialog(Display *d, TimerSettingsDialog *tsd);

void timer_settings_dialog_update_lang(Display *d, const EwmhAtoms *atoms,
                                       TimerSettingsDialog *tsd,
                                       UiLang lang);

void render_timer_settings_dialog(Display *d, TimerSettingsDialog *tsd,
                                  UiLang lang);

int timer_settings_dialog_handle_event(Display *d, TimerSettingsDialog *tsd,
                                       const AppConfig *clock_cfg,
                                       const XEvent *e, Clipboard *clipboard);

#endif
