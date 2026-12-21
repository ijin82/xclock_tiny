#ifndef XCLOCK_TINY_TIMER_H
#define XCLOCK_TINY_TIMER_H

#include "app.h"
#include "ewmh.h"
#include <stdint.h>

typedef struct {
    int active;
    int preset_id;
    TimerPreset cfg;
    ClockSurface surface;
    int win_x;
    int win_y;
    int mapped;
    int pos_restored;

    int64_t duration_ms;
    int64_t end_ms;
    int64_t paused_rem_ms;
    int64_t expire_start_ms;
    int paused;
    int expired;

    char last_time_str[24];
    char last_label_str[64];
    int last_alarm_phase;
    int need_present;
} ActiveTimer;

typedef struct {
    Window win;
    Display *d;
    Visual *visual;
    Colormap cmap;
    int depth;
    int screen;
    XftDraw *draw;
    XftFont *font;
    XftColor fg;
    XftColor bg;
    int colors_allocated;
    int width;
    int height;
    int tip_timer;
    char text[128];
} TimerTooltip;

typedef struct {
    ActiveTimer items[MAX_ACTIVE_TIMERS];
    TimerTooltip tooltip;
} TimerManager;

// Parses human durations like "10s", "5m", "1h30m", "05:00", "01:00:00", or "90".
int parse_duration_seconds(const char *str, int *out_seconds);

void timer_preset_init_from_clock(TimerPreset *p, const AppConfig *clock_cfg,
                                  const char *name, int duration_sec);

void timer_manager_init(TimerManager *tm);

void timer_manager_destroy_all(TimerManager *tm);

// Starts a new floating countdown timer window; returns slot index 0..9 or -1 if full.
int timer_manager_start(TimerManager *tm, Display *d, int screen, Window root,
                        const EwmhAtoms *atoms,
                        Visual *visual, Colormap cmap, int depth, int has_argb,
                        XRenderPictFormat *pict_fmt,
                        int clock_x, int clock_y, int clock_h,
                        const TimerPreset *preset);

void timer_manager_stop(TimerManager *tm, int idx);
void timer_manager_toggle_pause(TimerManager *tm, int idx);
void timer_manager_restart(TimerManager *tm, int idx);
void timer_manager_add_time(TimerManager *tm, int idx, int seconds);

void timer_manager_apply_slot_update(TimerManager *tm, int idx,
                                     const TimerPreset *updated,
                                     int reload_font, int reload_colors);

void timer_manager_apply_preset_update(TimerManager *tm, int preset_id,
                                       const TimerPreset *updated,
                                       int reload_font, int reload_colors);

// Updates countdowns, triggers notifications/blinking, and presents dirty timer windows.
void timer_manager_tick(TimerManager *tm, UiLang lang);

// Returns ms until next required timer update, or -1 if no unpaused timers exist.
int timer_manager_next_timeout_ms(const TimerManager *tm);

// Finds which active timer owns window `w`, or -1 if none.
int timer_manager_find_window(const TimerManager *tm, Window w);

// Consumes events sent to the timer tooltip window, if any.
int timer_manager_handle_tooltip_event(TimerManager *tm, const XEvent *e);

// Handles MapNotify, ConfigureNotify, Expose, LMB move, and RMB trigger for timer `idx`.
// Sets *out_open_menu = 1 when the user right-clicks the timer pill.
void timer_manager_handle_window_event(TimerManager *tm, int idx,
                                       Window root, const EwmhAtoms *atoms,
                                       const XEvent *e, int *out_open_menu,
                                       int *out_pos_changed);

#endif
