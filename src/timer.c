#define _DEFAULT_SOURCE

#include "timer.h"
#include "i18n.h"
#include "render.h"

#include <ctype.h>
#include <fcntl.h>
#include <fontconfig/fontconfig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_TIMER_SECONDS 359999 // 99:59:59
#define ALARM_BLINK_MS    1500LL
#define ALARM_BG_HEX      "#000000"
#define ALARM_BG_OPACITY  90
#define ALARM_FG_BRIGHT   "#ff4d4d"
#define ALARM_FG_DIM      "#5c1919"

static int64_t monotonic_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000L);
}

int parse_duration_seconds(const char *str, int *out_seconds) {
    if (!str || !out_seconds) {
        return 0;
    }
    while (*str && isspace((unsigned char)*str)) {
        str++;
    }
    if (*str == '\0') {
        return 0;
    }

    // Colon format: MM:SS or HH:MM:SS
    if (strchr(str, ':') != NULL) {
        int a = 0, b = 0, c = 0;
        char extra = '\0';
        int parts = sscanf(str, "%d:%d:%d%c", &a, &b, &c, &extra);
        long total = 0;
        if (parts == 2 && a >= 0 && b >= 0 && b < 60) {
            total = (long)a * 60L + b;
        } else if (parts == 3 && a >= 0 && b >= 0 && b < 60 &&
                   c >= 0 && c < 60) {
            total = (long)a * 3600L + (long)b * 60L + c;
        } else {
            return 0;
        }
        if (total <= 0 || total > MAX_TIMER_SECONDS) {
            return 0;
        }
        *out_seconds = (int)total;
        return 1;
    }

    // Unit suffixes: e.g. "1h30m", "40m", "10s", or bare seconds "90"
    long total = 0;
    const char *p = str;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (!*p) {
            break;
        }
        if (!isdigit((unsigned char)*p)) {
            return 0;
        }
        char *end = NULL;
        long val = strtol(p, &end, 10);
        if (end == p || val < 0) {
            return 0;
        }
        p = end;
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == 'h' || *p == 'H') {
            total += val * 3600L;
            p++;
        } else if (*p == 'm' || *p == 'M') {
            total += val * 60L;
            p++;
        } else if (*p == 's' || *p == 'S') {
            total += val;
            p++;
        } else if (*p == '\0') {
            total += val;
        } else {
            return 0;
        }
        if (total > MAX_TIMER_SECONDS) {
            total = MAX_TIMER_SECONDS;
        }
    }

    if (total <= 0 || total > MAX_TIMER_SECONDS) {
        return 0;
    }
    *out_seconds = (int)total;
    return 1;
}

void timer_preset_init_from_clock(TimerPreset *p, const AppConfig *clock_cfg,
                                  const char *name, int duration_sec) {
    memset(p, 0, sizeof(*p));
    p->id = 0;
    if (name && name[0] != '\0') {
        snprintf(p->name, sizeof(p->name), "%s", name);
    }
    if (duration_sec < 1) {
        duration_sec = 300;
    }
    if (duration_sec > MAX_TIMER_SECONDS) {
        duration_sec = MAX_TIMER_SECONDS;
    }
    p->duration_sec = duration_sec;
    p->show_name = 0;
    p->show_seconds = 1;
    p->notify = 1;
    p->show_tooltip = 0;
    p->notify_msg[0] = '\0';
    p->style = clock_cfg->style;
}

// Double-fork non-blocking GNOME desktop notification (zero zombies, no libnotify).
static void send_desktop_notification(const char *summary, const char *body) {
    pid_t pid = fork();
    if (pid < 0) {
        return;
    }
    if (pid == 0) {
        pid_t grand = fork();
        if (grand < 0) {
            _exit(1);
        }
        if (grand > 0) {
            _exit(0);
        }

        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) {
                close(devnull);
            }
        }

        char *const notify_argv[] = {
            "notify-send",
            "-a", "XClock Tiny",
            "-i", "xclock_tiny",
            "-u", "normal",
            (char *)summary,
            (char *)body,
            NULL
        };
        execvp(notify_argv[0], notify_argv);

        // Fallback to gdbus org.freedesktop.Notifications.Notify
        char *const gdbus_argv[] = {
            "gdbus", "call", "--session",
            "--dest", "org.freedesktop.Notifications",
            "--object-path", "/org/freedesktop/Notifications",
            "--method", "org.freedesktop.Notifications.Notify",
            "XClock Tiny", "0", "xclock_tiny",
            (char *)summary, (char *)body,
            "[]", "{}", "5000",
            NULL
        };
        execvp(gdbus_argv[0], gdbus_argv);
        _exit(1);
    }
    waitpid(pid, NULL, 0);
}

static void format_preset_short_duration(int sec, char *buf, size_t len) {
    int h = sec / 3600;
    int m = (sec % 3600) / 60;
    int s = sec % 60;
    if (h > 0 && s == 0) {
        snprintf(buf, len, "%02d:%02d:00", h, m);
    } else if (h > 0) {
        snprintf(buf, len, "%02d:%02d:%02d", h, m, s);
    } else {
        snprintf(buf, len, "%02d:%02d", m, s);
    }
}

static void format_timer_countdown(int64_t rem_ms, int show_seconds,
                                   char *buf, size_t len) {
    if (rem_ms > 0) {
        int rem_sec = (int)((rem_ms + 999LL) / 1000LL);
        if (show_seconds) {
            if (rem_sec >= 3600) {
                snprintf(buf, len, "%02d:%02d:%02d",
                         rem_sec / 3600, (rem_sec % 3600) / 60, rem_sec % 60);
            } else {
                snprintf(buf, len, "%02d:%02d", rem_sec / 60, rem_sec % 60);
            }
        } else {
            int rem_min = (rem_sec + 59) / 60;
            if (rem_min >= 60) {
                snprintf(buf, len, "%d:%02d",
                         rem_min / 60, rem_min % 60);
            } else {
                snprintf(buf, len, "%d", rem_min);
            }
        }
        return;
    }

    // Expired / overtime (rem_ms <= 0)
    int over_sec = (int)((-rem_ms) / 1000LL);
    if (show_seconds) {
        if (over_sec == 0) {
            snprintf(buf, len, "00:00");
        } else if (over_sec >= 3600) {
            snprintf(buf, len, "+%02d:%02d:%02d",
                     over_sec / 3600, (over_sec % 3600) / 60, over_sec % 60);
        } else {
            snprintf(buf, len, "+%02d:%02d", over_sec / 60, over_sec % 60);
        }
    } else {
        int over_min = over_sec / 60;
        if (over_min == 0) {
            snprintf(buf, len, "0");
        } else if (over_min < 60) {
            snprintf(buf, len, "+%d", over_min);
        } else {
            snprintf(buf, len, "+%d:%02d",
                     over_min / 60, over_min % 60);
        }
    }
}

static void timer_tooltip_init(TimerTooltip *tip) {
    memset(tip, 0, sizeof(*tip));
    tip->win = None;
    tip->tip_timer = -1;
}

void timer_manager_init(TimerManager *tm) {
    memset(tm, 0, sizeof(*tm));
    timer_tooltip_init(&tm->tooltip);
}

static void timer_tooltip_destroy(TimerTooltip *tip) {
    if (tip->draw) {
        XftDrawDestroy(tip->draw);
        tip->draw = NULL;
    }
    if (tip->colors_allocated) {
        XftColorFree(tip->d, tip->visual, tip->cmap, &tip->fg);
        XftColorFree(tip->d, tip->visual, tip->cmap, &tip->bg);
        tip->colors_allocated = 0;
    }
    if (tip->font) {
        XftFontClose(tip->d, tip->font);
        tip->font = NULL;
    }
    if (tip->win != None && tip->d) {
        XDestroyWindow(tip->d, tip->win);
        tip->win = None;
    }
    timer_tooltip_init(tip);
}

static void timer_tooltip_hide(TimerTooltip *tip) {
    if (tip->win != None && tip->d) {
        XUnmapWindow(tip->d, tip->win);
        XFlush(tip->d);
    }
    tip->tip_timer = -1;
}

static int timer_tooltip_ensure(TimerTooltip *tip, ActiveTimer *t) {
    if (tip->win != None) {
        return 1;
    }

    Display *d = t->surface.d;
    int screen = t->surface.screen;
    tip->d = d;
    tip->screen = screen;
    tip->visual = DefaultVisual(d, screen);
    tip->cmap = DefaultColormap(d, screen);
    tip->depth = DefaultDepth(d, screen);
    tip->tip_timer = -1;

    tip->font = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.0,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);
    if (!tip->font) {
        tip->font = XftFontOpenName(d, screen, "sans-10");
    }
    if (!tip->font) {
        timer_tooltip_init(tip);
        return 0;
    }

    int fg_ok = alloc_xft_hex_color(d, tip->visual, tip->cmap,
                                    "#f2f2f5", &tip->fg);
    if (!fg_ok) {
        timer_tooltip_destroy(tip);
        return 0;
    }
    int bg_ok = alloc_xft_hex_color(d, tip->visual, tip->cmap,
                                    "#202026", &tip->bg);
    if (!bg_ok) {
        XftColorFree(d, tip->visual, tip->cmap, &tip->fg);
        timer_tooltip_destroy(tip);
        return 0;
    }
    tip->colors_allocated = 1;

    XSetWindowAttributes attrs;
    memset(&attrs, 0, sizeof(attrs));
    attrs.override_redirect = True;
    attrs.event_mask = ExposureMask;
    attrs.background_pixel = 0x202026UL;
    attrs.colormap = tip->cmap;
    attrs.border_pixel = 0;
    tip->win = XCreateWindow(
        d, RootWindow(d, screen), 0, 0, 1, 1, 0,
        tip->depth, InputOutput, tip->visual,
        CWOverrideRedirect | CWEventMask | CWBackPixel | CWColormap |
            CWBorderPixel,
        &attrs);
    if (tip->win == None) {
        timer_tooltip_destroy(tip);
        return 0;
    }
    tip->draw = XftDrawCreate(d, tip->win, tip->visual, tip->cmap);
    if (!tip->draw) {
        timer_tooltip_destroy(tip);
        return 0;
    }
    return 1;
}

static void timer_tooltip_render(TimerTooltip *tip) {
    if (tip->win == None || !tip->draw) {
        return;
    }
    XftDrawRect(tip->draw, &tip->bg, 0, 0,
                (unsigned int)tip->width, (unsigned int)tip->height);
    int pad_x = 8;
    int pad_y = 5;
    XftDrawStringUtf8(tip->draw, &tip->fg, tip->font,
                      pad_x, pad_y + tip->font->ascent,
                      (const FcChar8 *)tip->text,
                      (int)strlen(tip->text));
    XFlush(tip->d);
}

static void timer_tooltip_show(TimerManager *tm, int idx) {
    if (idx < 0 || idx >= MAX_ACTIVE_TIMERS || !tm->items[idx].active) {
        return;
    }
    ActiveTimer *t = &tm->items[idx];
    if (!timer_tooltip_ensure(&tm->tooltip, t)) {
        return;
    }
    TimerTooltip *tip = &tm->tooltip;

    if (t->cfg.name[0] != '\0') {
        snprintf(tip->text, sizeof(tip->text), "%s", t->cfg.name);
    } else {
        format_preset_short_duration(t->cfg.duration_sec,
                                     tip->text, sizeof(tip->text));
    }

    XGlyphInfo ext;
    XftTextExtentsUtf8(tip->d, tip->font, (const FcChar8 *)tip->text,
                       (int)strlen(tip->text), &ext);
    int pad_x = 8;
    int pad_y = 5;
    int w = ext.xOff + 2 * pad_x;
    int h = tip->font->ascent + tip->font->descent + 2 * pad_y;
    if (w < 20) {
        w = 20;
    }

    if (w != tip->width || h != tip->height) {
        tip->width = w;
        tip->height = h;
        XResizeWindow(tip->d, tip->win, (unsigned int)w, (unsigned int)h);
    }

    int sw = DisplayWidth(tip->d, tip->screen);
    int sh = DisplayHeight(tip->d, tip->screen);
    int x = t->win_x;
    int y = t->win_y + t->surface.metrics.height + 6;
    if (y + h > sh - 4) {
        y = t->win_y - h - 6;
    }
    if (y < 4) {
        y = 4;
    }
    if (x + w > sw - 4) {
        x = sw - w - 4;
    }
    if (x < 4) {
        x = 4;
    }

    XMoveWindow(tip->d, tip->win, x, y);
    timer_tooltip_render(tip);
    XMapRaised(tip->d, tip->win);
    tip->tip_timer = idx;
    XFlush(tip->d);
}

int timer_manager_handle_tooltip_event(TimerManager *tm, const XEvent *e) {
    TimerTooltip *tip = &tm->tooltip;
    if (tip->win == None || e->xany.window != tip->win) {
        return 0;
    }
    if (e->type == Expose && e->xexpose.count == 0) {
        timer_tooltip_render(tip);
    }
    return 1;
}

void timer_manager_stop(TimerManager *tm, int idx) {
    if (idx < 0 || idx >= MAX_ACTIVE_TIMERS) {
        return;
    }
    ActiveTimer *t = &tm->items[idx];
    if (!t->active) {
        return;
    }
    if (tm->tooltip.tip_timer == idx) {
        timer_tooltip_hide(&tm->tooltip);
    }

    ClockSurface *cs = &t->surface;
    if (cs->draw) {
        XftDrawDestroy(cs->draw);
    }
    if (cs->gc) {
        XFreeGC(cs->d, cs->gc);
    }
    if (cs->back_pixmap != None) {
        XFreePixmap(cs->d, cs->back_pixmap);
    }
    if (cs->bg_pixmap != None) {
        XFreePixmap(cs->d, cs->bg_pixmap);
    }
    XftColorFree(cs->d, cs->visual, cs->cmap, &cs->fg_col);
    if (cs->font) {
        XftFontClose(cs->d, cs->font);
    }
    if (cs->w != None) {
        XDestroyWindow(cs->d, cs->w);
    }
    XFlush(cs->d);
    memset(t, 0, sizeof(*t));
}

void timer_manager_destroy_all(TimerManager *tm) {
    for (int i = 0; i < MAX_ACTIVE_TIMERS; i++) {
        if (tm->items[i].active) {
            timer_manager_stop(tm, i);
        }
    }
    timer_tooltip_destroy(&tm->tooltip);
}

static int position_collides(const TimerManager *tm, int x, int y) {
    for (int i = 0; i < MAX_ACTIVE_TIMERS; i++) {
        if (tm->items[i].active) {
            int dx = tm->items[i].win_x - x;
            int dy = tm->items[i].win_y - y;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx < 16 && dy < 16) {
                return 1;
            }
        }
    }
    return 0;
}

static void pick_initial_timer_pos(const TimerManager *tm, Display *d, int screen,
                                   int clock_x, int clock_y, int clock_h,
                                   int timer_w, int timer_h,
                                   const TimerPreset *preset,
                                   int *out_x, int *out_y) {
    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);

    if (preset->has_saved_pos &&
        !position_collides(tm, preset->saved_x, preset->saved_y)) {
        *out_x = preset->saved_x;
        *out_y = preset->saved_y;
        return;
    }

    int tx = clock_x;
    if (tx + timer_w > sw - 8) {
        tx = sw - timer_w - 8;
    }
    if (tx < 8) {
        tx = 8;
    }

    // Stack downward below the main clock first
    int ty = clock_y + clock_h + 8;
    for (int attempt = 0; attempt < MAX_ACTIVE_TIMERS + 2; attempt++) {
        if (ty + timer_h > sh - 8) {
            break;
        }
        if (!position_collides(tm, tx, ty)) {
            *out_x = tx;
            *out_y = ty;
            return;
        }
        ty += timer_h + 8;
    }

    // Fallback: stack upward above the main clock
    ty = clock_y - timer_h - 8;
    for (int attempt = 0; attempt < MAX_ACTIVE_TIMERS + 2; attempt++) {
        if (ty < 8) {
            break;
        }
        if (!position_collides(tm, tx, ty)) {
            *out_x = tx;
            *out_y = ty;
            return;
        }
        ty -= timer_h + 8;
    }

    *out_x = tx;
    *out_y = (clock_y + clock_h + 8 < sh - timer_h) ? (clock_y + clock_h + 8) : 8;
}

int timer_manager_start(TimerManager *tm, Display *d, int screen, Window root,
                        const EwmhAtoms *atoms,
                        Visual *visual, Colormap cmap, int depth, int has_argb,
                        XRenderPictFormat *pict_fmt,
                        int clock_x, int clock_y, int clock_h,
                        const TimerPreset *preset) {
    int slot = -1;
    for (int i = 0; i < MAX_ACTIVE_TIMERS; i++) {
        if (!tm->items[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return -1;
    }

    ActiveTimer *t = &tm->items[slot];
    memset(t, 0, sizeof(*t));
    t->cfg = *preset;
    t->preset_id = preset->id;
    t->duration_ms = (int64_t)t->cfg.duration_sec * 1000LL;
    if (t->duration_ms < 1000LL) {
        t->duration_ms = 1000LL;
    }
    int64_t now = monotonic_ms();
    t->end_ms = now + t->duration_ms;
    t->paused_rem_ms = t->duration_ms;
    t->paused = 0;
    t->expired = 0;
    t->last_alarm_phase = -1;

    ClockSurface *cs = &t->surface;
    cs->d = d;
    cs->screen = screen;
    cs->visual = visual;
    cs->cmap = cmap;
    cs->depth = depth;
    cs->has_argb = has_argb;
    cs->pict_fmt = pict_fmt;
    cs->click_through = 0; // Timer pills are always interactive

    cs->font = load_clock_font(d, screen,
                               t->cfg.style.font_family,
                               t->cfg.style.font_size);
    if (!cs->font) {
        memset(t, 0, sizeof(*t));
        return -1;
    }

    char init_time[24];
    format_timer_countdown(t->duration_ms, t->cfg.show_seconds,
                           init_time, sizeof(init_time));
    int show_lbl = (t->cfg.show_name && t->cfg.name[0] != '\0');
    compute_pill_metrics(d, cs->font, init_time,
                         show_lbl ? t->cfg.name : NULL, show_lbl, &cs->metrics);

    pick_initial_timer_pos(tm, d, screen, clock_x, clock_y, clock_h,
                           cs->metrics.width, cs->metrics.height,
                           &t->cfg, &t->win_x, &t->win_y);
    t->pos_restored = 1;

    XSetWindowAttributes attrs;
    memset(&attrs, 0, sizeof(attrs));
    attrs.colormap = cmap;
    attrs.border_pixel = 0;
    attrs.background_pixel = has_argb ? 0UL : BlackPixel(d, screen);

    cs->w = XCreateWindow(
        d, root, t->win_x, t->win_y,
        (unsigned int)cs->metrics.width, (unsigned int)cs->metrics.height,
        0, depth, InputOutput, visual,
        CWColormap | CWBorderPixel | CWBackPixel, &attrs);

    update_locked_size_hints(d, cs->w, t->win_x, t->win_y,
                             cs->metrics.width, cs->metrics.height, 1);
    ewmh_configure_overlay_window(d, cs->w, atoms, "TinyClockTimer",
                                  has_argb, t->cfg.style.opacity_pct, 0);
    XSelectInput(d, cs->w,
                 ExposureMask | StructureNotifyMask | ButtonPressMask |
                     EnterWindowMask | LeaveWindowMask);

    if (!alloc_xft_hex_color(d, visual, cmap,
                             t->cfg.style.text_color, &cs->fg_col)) {
        XftFontClose(d, cs->font);
        XDestroyWindow(d, cs->w);
        memset(t, 0, sizeof(*t));
        return -1;
    }

    cs->bg_pixmap = XCreatePixmap(
        d, cs->w,
        (unsigned int)cs->metrics.width, (unsigned int)cs->metrics.height,
        (unsigned int)depth);
    cs->back_pixmap = XCreatePixmap(
        d, cs->w,
        (unsigned int)cs->metrics.width, (unsigned int)cs->metrics.height,
        (unsigned int)depth);
    cs->gc = XCreateGC(d, cs->bg_pixmap, 0, NULL);

    uint8_t bg_r = 0, bg_g = 0, bg_b = 0;
    parse_hex_color(t->cfg.style.bg_color, &bg_r, &bg_g, &bg_b);
    render_pill_background(d, cs->bg_pixmap, cs->gc, visual, depth,
                           pict_fmt, cs->metrics.width, cs->metrics.height,
                           bg_r, bg_g, bg_b,
                           (float)t->cfg.style.opacity_pct / 100.0f);

    cs->draw = XftDrawCreate(d, cs->back_pixmap, visual, cmap);
    if (!cs->draw) {
        XFreeGC(d, cs->gc);
        XFreePixmap(d, cs->back_pixmap);
        XFreePixmap(d, cs->bg_pixmap);
        XftColorFree(d, visual, cmap, &cs->fg_col);
        XftFontClose(d, cs->font);
        XDestroyWindow(d, cs->w);
        memset(t, 0, sizeof(*t));
        return -1;
    }

    t->active = 1;
    XMapWindow(d, cs->w);

    draw_pill_contents(cs, init_time,
                       show_lbl ? t->cfg.name : "", show_lbl, 0);
    strcpy(t->last_time_str, init_time);
    snprintf(t->last_label_str, sizeof(t->last_label_str), "%s",
             show_lbl ? t->cfg.name : "");
    t->need_present = 1;
    return slot;
}

void timer_manager_toggle_pause(TimerManager *tm, int idx) {
    if (idx < 0 || idx >= MAX_ACTIVE_TIMERS || !tm->items[idx].active) {
        return;
    }
    ActiveTimer *t = &tm->items[idx];
    int64_t now = monotonic_ms();
    if (!t->paused) {
        t->paused_rem_ms = t->end_ms - now;
        t->paused = 1;
    } else {
        t->end_ms = now + t->paused_rem_ms;
        if (t->expired) {
            t->expire_start_ms = now;
        }
        t->paused = 0;
    }
    // Force immediate visual update (e.g. steady bright red when paused in alarm)
    t->last_time_str[0] = '\0';
}

void timer_manager_restart(TimerManager *tm, int idx) {
    if (idx < 0 || idx >= MAX_ACTIVE_TIMERS || !tm->items[idx].active) {
        return;
    }
    ActiveTimer *t = &tm->items[idx];
    int64_t now = monotonic_ms();
    t->duration_ms = (int64_t)t->cfg.duration_sec * 1000LL;
    if (t->duration_ms < 1000LL) {
        t->duration_ms = 1000LL;
    }
    t->end_ms = now + t->duration_ms;
    t->paused_rem_ms = t->duration_ms;
    t->paused = 0;
    t->expired = 0;
    t->expire_start_ms = 0;

    // Restore preset visual style if it had switched to red alarm style
    if (t->last_alarm_phase != -1) {
        t->last_alarm_phase = -1;
        int show_lbl = (t->cfg.show_name && t->cfg.name[0] != '\0');
        refresh_pill_appearance(&t->surface, &t->cfg.style, show_lbl,
                                t->win_x, t->win_y, "00:00",
                                show_lbl ? t->cfg.name : "", 0, 1);
    }
    t->last_time_str[0] = '\0';
}

void timer_manager_add_time(TimerManager *tm, int idx, int seconds) {
    if (idx < 0 || idx >= MAX_ACTIVE_TIMERS || !tm->items[idx].active ||
        seconds <= 0) {
        return;
    }
    ActiveTimer *t = &tm->items[idx];
    int64_t now = monotonic_ms();
    int64_t add_ms = (int64_t)seconds * 1000LL;

    if (t->expired) {
        t->end_ms = now + add_ms;
        t->paused_rem_ms = add_ms;
        t->paused = 0;
        t->expired = 0;
        t->expire_start_ms = 0;
        if (t->last_alarm_phase != -1) {
            t->last_alarm_phase = -1;
            int show_lbl = (t->cfg.show_name && t->cfg.name[0] != '\0');
            refresh_pill_appearance(&t->surface, &t->cfg.style, show_lbl,
                                    t->win_x, t->win_y, "00:00",
                                    show_lbl ? t->cfg.name : "", 0, 1);
        }
    } else if (t->paused) {
        t->paused_rem_ms += add_ms;
    } else {
        t->end_ms += add_ms;
    }
    t->last_time_str[0] = '\0';
}

void timer_manager_apply_slot_update(TimerManager *tm, int idx,
                                     const TimerPreset *updated,
                                     int reload_font, int reload_colors) {
    if (idx < 0 || idx >= MAX_ACTIVE_TIMERS || !tm->items[idx].active ||
        !updated) {
        return;
    }
    ActiveTimer *t = &tm->items[idx];
    if (tm->tooltip.tip_timer == idx) {
        timer_tooltip_hide(&tm->tooltip);
    }
    t->cfg = *updated;
    t->duration_ms = (int64_t)t->cfg.duration_sec * 1000LL;
    if (t->duration_ms < 1000LL) {
        t->duration_ms = 1000LL;
    }

    VisualStyle effective = t->cfg.style;
    if (t->last_alarm_phase >= 0) {
        strcpy(effective.bg_color, ALARM_BG_HEX);
        effective.opacity_pct = ALARM_BG_OPACITY;
        strcpy(effective.text_color,
               t->last_alarm_phase == 0 ? ALARM_FG_BRIGHT : ALARM_FG_DIM);
    }

    int show_lbl = (t->cfg.show_name && t->cfg.name[0] != '\0');
    const char *lbl = show_lbl ? t->cfg.name : "";
    const char *tstr = (t->last_time_str[0] != '\0') ? t->last_time_str : "00:00";

    refresh_pill_appearance(&t->surface, &effective, show_lbl,
                            t->win_x, t->win_y, tstr, lbl,
                            reload_font, reload_colors || 1);
    t->last_time_str[0] = '\0'; // Trigger immediate redraw on next tick
}

void timer_manager_apply_preset_update(TimerManager *tm, int preset_id,
                                       const TimerPreset *updated,
                                       int reload_font, int reload_colors) {
    if (preset_id <= 0 || !updated) {
        return;
    }
    for (int i = 0; i < MAX_ACTIVE_TIMERS; i++) {
        if (tm->items[i].active && tm->items[i].preset_id == preset_id) {
            timer_manager_apply_slot_update(tm, i, updated,
                                            reload_font, reload_colors);
        }
    }
}

void timer_manager_tick(TimerManager *tm, UiLang lang) {
    int64_t now = monotonic_ms();

    for (int i = 0; i < MAX_ACTIVE_TIMERS; i++) {
        ActiveTimer *t = &tm->items[i];
        if (!t->active) {
            continue;
        }

        int64_t rem_ms = t->paused ? t->paused_rem_ms : (t->end_ms - now);

        if (rem_ms <= 0 && !t->expired) {
            t->expired = 1;
            t->expire_start_ms = (t->end_ms <= now) ? t->end_ms : now;

            if (t->cfg.notify) {
                char body[192];
                if (t->cfg.notify_msg[0] != '\0') {
                    snprintf(body, sizeof(body), "%s", t->cfg.notify_msg);
                } else {
                    char label[64];
                    if (t->cfg.name[0] != '\0') {
                        snprintf(label, sizeof(label), "%s", t->cfg.name);
                    } else {
                        format_preset_short_duration(t->cfg.duration_sec,
                                                     label, sizeof(label));
                    }
                    snprintf(body, sizeof(body),
                             tr(lang, STR_TIMER_FINISHED_FMT), label);
                }
                send_desktop_notification("XClock Tiny", body);
            }
        }

        int alarm_phase = -1;
        if (t->expired) {
            if (t->paused) {
                alarm_phase = 0; // Steady bright red while paused
            } else {
                int64_t elapsed = now - t->expire_start_ms;
                if (elapsed < 0) elapsed = 0;
                alarm_phase = (int)((elapsed / ALARM_BLINK_MS) % 2LL);
            }
        }

        char time_str[24];
        format_timer_countdown(rem_ms, t->cfg.show_seconds,
                               time_str, sizeof(time_str));
        int show_lbl = (t->cfg.show_name && t->cfg.name[0] != '\0');
        const char *lbl = show_lbl ? t->cfg.name : "";

        if (strcmp(time_str, t->last_time_str) != 0 ||
            strcmp(lbl, t->last_label_str) != 0 ||
            alarm_phase != t->last_alarm_phase) {

            VisualStyle effective = t->cfg.style;
            if (alarm_phase >= 0) {
                strcpy(effective.bg_color, ALARM_BG_HEX);
                effective.opacity_pct = ALARM_BG_OPACITY;
                strcpy(effective.text_color,
                       alarm_phase == 0 ? ALARM_FG_BRIGHT : ALARM_FG_DIM);
            }

            int color_changed = (alarm_phase != t->last_alarm_phase);
            strcpy(t->last_time_str, time_str);
            snprintf(t->last_label_str, sizeof(t->last_label_str), "%s", lbl);
            t->last_alarm_phase = alarm_phase;

            refresh_pill_appearance(&t->surface, &effective, show_lbl,
                                    t->win_x, t->win_y, time_str, lbl,
                                    0, color_changed);
            draw_pill_contents(&t->surface, time_str, lbl, show_lbl, 0);
            t->need_present = 1;
        }

        if (t->need_present) {
            ClockSurface *cs = &t->surface;
            XCopyArea(cs->d, cs->back_pixmap, cs->w, cs->gc, 0, 0,
                      (unsigned int)cs->metrics.width,
                      (unsigned int)cs->metrics.height, 0, 0);
            XFlush(cs->d);
            t->need_present = 0;
        }
    }
}

int timer_manager_next_timeout_ms(const TimerManager *tm) {
    int64_t now = monotonic_ms();
    int64_t best_ms = -1;

    for (int i = 0; i < MAX_ACTIVE_TIMERS; i++) {
        const ActiveTimer *t = &tm->items[i];
        if (!t->active || t->paused) {
            continue;
        }

        int64_t rem_ms = t->end_ms - now;
        int64_t wait_ms = 1000LL;

        if (!t->expired) {
            if (rem_ms <= 0) {
                wait_ms = 1LL;
            } else if (t->cfg.show_seconds) {
                wait_ms = ((rem_ms - 1LL) % 1000LL) + 2LL;
            } else {
                wait_ms = ((rem_ms - 1LL) % 60000LL) + 2LL;
                if (rem_ms < wait_ms) {
                    wait_ms = rem_ms + 1LL;
                }
            }
        } else {
            int64_t elapsed = now - t->expire_start_ms;
            if (elapsed < 0) elapsed = 0;
            int64_t next_blink = ALARM_BLINK_MS - (elapsed % ALARM_BLINK_MS) + 2LL;

            int64_t over_ms = -rem_ms;
            if (over_ms < 0) over_ms = 0;
            int64_t period = t->cfg.show_seconds ? 1000LL : 60000LL;
            int64_t next_tick = period - (over_ms % period) + 2LL;

            wait_ms = (next_blink < next_tick) ? next_blink : next_tick;
        }

        if (wait_ms < 1LL) {
            wait_ms = 1LL;
        }
        if (best_ms < 0 || wait_ms < best_ms) {
            best_ms = wait_ms;
        }
    }

    if (best_ms < 0) {
        return -1;
    }
    if (best_ms > 60000LL) {
        best_ms = 60000LL;
    }
    return (int)best_ms;
}

int timer_manager_find_window(const TimerManager *tm, Window w) {
    if (w == None) {
        return -1;
    }
    for (int i = 0; i < MAX_ACTIVE_TIMERS; i++) {
        if (tm->items[i].active && tm->items[i].surface.w == w) {
            return i;
        }
    }
    return -1;
}

void timer_manager_handle_window_event(TimerManager *tm, int idx,
                                       Window root, const EwmhAtoms *atoms,
                                       const XEvent *orig_ev,
                                       int *out_open_menu,
                                       int *out_pos_changed) {
    *out_open_menu = 0;
    *out_pos_changed = 0;
    if (idx < 0 || idx >= MAX_ACTIVE_TIMERS || !tm->items[idx].active) {
        return;
    }

    ActiveTimer *t = &tm->items[idx];
    ClockSurface *cs = &t->surface;
    XEvent e = *orig_ev;

    if (e.type == MapNotify) {
        ewmh_reinforce_overlay_states(cs->d, root, cs->w, atoms);
        if (t->pos_restored) {
            XMoveWindow(cs->d, cs->w, t->win_x, t->win_y);
            t->pos_restored = 0;
        }
        XFlush(cs->d);
        t->mapped = 1;
    } else if (e.type == ConfigureNotify) {
        while (XCheckTypedWindowEvent(cs->d, cs->w, ConfigureNotify, &e)) {
        }
        if (t->mapped) {
            Window child = None;
            int rx = 0, ry = 0;
            if (XTranslateCoordinates(cs->d, cs->w, root, 0, 0,
                                      &rx, &ry, &child)) {
                if (rx != t->win_x || ry != t->win_y) {
                    t->win_x = rx;
                    t->win_y = ry;
                    *out_pos_changed = 1;
                }
            }
        }
    } else if (e.type == EnterNotify) {
        if (e.xcrossing.mode == NotifyNormal) {
            if (tm->items[idx].cfg.show_tooltip) {
                timer_tooltip_show(tm, idx);
            } else {
                timer_tooltip_hide(&tm->tooltip);
            }
        }
    } else if (e.type == LeaveNotify) {
        if (e.xcrossing.mode == NotifyNormal) {
            timer_tooltip_hide(&tm->tooltip);
        }
    } else if (e.type == ButtonPress) {
        timer_tooltip_hide(&tm->tooltip);
        if (e.xbutton.button == Button3) {
            *out_open_menu = 1;
        } else if (e.xbutton.button == Button1) {
            ewmh_start_move(cs->d, root, cs->w, atoms,
                            e.xbutton.x_root, e.xbutton.y_root);
        }
    } else if (e.type == Expose && e.xexpose.count == 0) {
        t->need_present = 1;
    }
}
