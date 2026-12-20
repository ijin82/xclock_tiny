#ifndef XCLOCK_TINY_TIMERS_UI_H
#define XCLOCK_TINY_TIMERS_UI_H

#include "app.h"
#include "ewmh.h"

#define TIMERS_W 468
#define TIMERS_H 442

#define TIMERS_ACT_NONE          0
#define TIMERS_ACT_PRESETS_DIRTY (1 << 0)
#define TIMERS_ACT_START_TIMER   (1 << 1)

typedef enum {
    TFOCUS_NONE = 0,
    TFOCUS_HH = 1,
    TFOCUS_MM = 2,
    TFOCUS_SS = 3
} TimeFieldFocus;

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

    int quick_hh;
    int quick_mm;
    int quick_ss;
    int quick_show_sec;
    TimeFieldFocus focus;
    int typed_digits;

    int scroll;
    int hover_id;
} TimersDialog;

void timers_dialog_init(TimersDialog *td);

void open_timers_dialog(Display *d, int screen, Window root,
                        const EwmhAtoms *atoms, TimersDialog *td,
                        const AppConfig *clock_cfg,
                        const TimerPresetList *presets);

void close_timers_dialog(Display *d, TimersDialog *td);

void timers_dialog_update_lang(Display *d, const EwmhAtoms *atoms,
                               TimersDialog *td, const AppConfig *clock_cfg,
                               const TimerPresetList *presets);

void render_timers_dialog(Display *d, TimersDialog *td,
                          const AppConfig *clock_cfg,
                          const TimerPresetList *presets);

// Processes an X11 event for td->win; returns TIMERS_ACT_* bitmask.
// When TIMERS_ACT_START_TIMER is set, *out_launch_preset receives the timer to launch.
int timers_dialog_handle_event(Display *d, TimersDialog *td,
                               const AppConfig *clock_cfg,
                               TimerPresetList *presets,
                               const XEvent *e,
                               TimerPreset *out_launch_preset);

#endif
