#ifndef XCLOCK_TINY_APP_H
#define XCLOCK_TINY_APP_H

#include "i18n.h"

#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xrender.h>
#include <stdint.h>

#ifndef XCLOCK_TINY_VERSION
#define XCLOCK_TINY_VERSION "v0.10.2"
#endif

#define DEFAULT_FONT_FAMILY "Cascadia Code"
#define DEFAULT_FONT_SIZE 18
#define MIN_FONT_SIZE 8
#define MAX_FONT_SIZE 72
#define DEFAULT_SHOW_LAYOUT 1
#define DEFAULT_TEXT_COLOR "#ffffff"
#define DEFAULT_BG_COLOR "#000000"
#define DEFAULT_BG_OPACITY_PCT 80
#define MIN_OPACITY_PCT 10
#define MAX_OPACITY_PCT 100

#define MAX_ACTIVE_TIMERS 10
#define MAX_TIMER_PRESETS 32
#define DEFAULT_TIMERS_WIDTH 512
#define DEFAULT_TIMERS_HEIGHT 442
#define MIN_TIMERS_WIDTH 480
#define MIN_TIMERS_HEIGHT 354
#define MAX_TIMERS_WIDTH 2048
#define MAX_TIMERS_HEIGHT 1600

typedef struct {
    char font_family[128];
    int font_size;
    char text_color[8];
    char bg_color[8];
    int opacity_pct;
} VisualStyle;

typedef struct {
    VisualStyle style;
    int show_layout;
    UiLang lang;
    int quick_hh;
    int quick_mm;
    int quick_ss;
    int quick_show_sec;
    int timers_w;
    int timers_h;
} AppConfig;

typedef struct {
    int id;
    char name[64];
    int duration_sec;
    int show_name;
    int show_seconds;
    int notify;
    int show_tooltip;
    char notify_msg[128];
    VisualStyle style;
    int has_saved_pos;
    int saved_x;
    int saved_y;
} TimerPreset;

typedef struct {
    TimerPreset items[MAX_TIMER_PRESETS];
    int count;
    int next_id;
} TimerPresetList;

typedef struct {
    int width;
    int height;
    int pad_x;
    int pad_y;
    int cap_h;
    int x_h;
    int time_w;
    int gap_w;
    int layout_w;
} PillMetrics;

typedef struct {
    Display *d;
    int screen;
    Window w;
    Visual *visual;
    Colormap cmap;
    int depth;
    int has_argb;
    XRenderPictFormat *pict_fmt;
    XftFont *font;
    XftColor fg_col;
    Pixmap bg_pixmap;
    Pixmap back_pixmap;
    GC gc;
    XftDraw *draw;
    PillMetrics metrics;
    int click_through;
} ClockSurface;

#endif
