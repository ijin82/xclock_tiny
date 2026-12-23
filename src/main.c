#define _DEFAULT_SOURCE

#include "app.h"
#include "clipboard.h"
#include "color_picker.h"
#include "config.h"
#include "ewmh.h"
#include "i18n.h"
#include "layout.h"
#include "menu.h"
#include "render.h"
#include "settings_ui.h"
#include "timer.h"
#include "timer_settings_ui.h"
#include "timers_ui.h"

#include <fcntl.h>
#include <getopt.h>
#include <limits.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define MENU_TARGET_MAIN_CLOCK (-1)

static volatile sig_atomic_t g_running = 1;

typedef enum {
    PICKER_TARGET_NONE = 0,
    PICKER_TARGET_SETTINGS_TEXT,
    PICKER_TARGET_SETTINGS_BG,
    PICKER_TARGET_TSET_TEXT,
    PICKER_TARGET_TSET_BG
} PickerTarget;

typedef struct {
    int preset_id;
    int duration_sec;
} CliTimerSpec;

static void handle_signal(int sig) {
    (void)sig;
    g_running = 0;
}

static void apply_timer_settings_change(Display *d, AppConfig *cfg,
                                        TimerPresetList *presets,
                                        int *presets_dirty,
                                        TimersDialog *timers_dlg,
                                        TimerManager *timers,
                                        TimerSettingsDialog *tsd,
                                        int tchg) {
    if (tchg == TSET_CHG_NONE) {
        return;
    }
    int rfont = (tchg & TSET_CHG_FONT) != 0;
    int rcol = (tchg & TSET_CHG_COLOR) != 0;

    if (tsd->target_preset_id > 0) {
        TimerPreset *sp = preset_list_find_by_id(presets,
                                                 tsd->target_preset_id);
        if (sp) {
            int hp = sp->has_saved_pos;
            int sx = sp->saved_x;
            int sy = sp->saved_y;
            *sp = tsd->working;
            sp->has_saved_pos = hp;
            sp->saved_x = sx;
            sp->saved_y = sy;
            *presets_dirty = 1;
            if (timers_dlg->win != None) {
                render_timers_dialog(d, timers_dlg, cfg, presets);
            }
            timer_manager_apply_preset_update(timers, sp->id, sp, rfont, rcol);
        }
    } else if (tsd->target_active_idx >= 0) {
        timer_manager_apply_slot_update(timers, tsd->target_active_idx,
                                        &tsd->working, rfont, rcol);
    }
}

static void print_usage(const char *prog) {
    printf("Usage: %s [OPTIONS]\n\n"
           "Options:\n"
           "  -M, --timers            Open the timers launcher dialog on startup\n"
           "  -d, --timer <DURATION>  Start a countdown timer (e.g. 10s, 5m, 1h, 05:00)\n"
           "  -P, --preset <NAME>     Start a saved timer preset by name\n"
           "  -N, --no-seconds        Hide seconds on CLI-started timers (HH:MM mode)\n"
           "  -S, --settings          Open the settings dialog on startup\n"
           "  -c, --click-through     Pass all mouse clicks through the clock window\n"
           "  -t, --toggle            Stop running instance if active, otherwise start\n"
           "  -q, --quit              Stop running instance and exit\n"
           "  -f, --font <FAMILY>     Override font family for this session\n"
           "  -z, --size <8-72>       Override font size for this session\n"
           "  -L, --no-layout         Hide keyboard layout indicator for this session\n"
           "  -T, --text-color <HEX>  Override text color (#RRGGBB)\n"
           "  -B, --bg-color <HEX>    Override background color (#RRGGBB)\n"
           "  -o, --opacity <10-100>  Override background opacity percentage\n"
           "  -F, --foreground        Stay attached to the terminal (do not daemonize)\n"
           "  -v, --version           Show version information and exit\n"
           "  -h, --help              Show this help message and exit\n",
           prog);
}

static int ms_until_next_minute(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return 1000;
    }
    long rem_sec = 60 - (ts.tv_sec % 60);
    long ms = rem_sec * 1000L - (ts.tv_nsec / 1000000L) + 5L;
    if (ms < 1L) {
        ms = 1L;
    }
    return (int)ms;
}

static int find_preset_id_by_name(const TimerPresetList *presets,
                                  const char *name) {
    if (!presets || !name) {
        return 0;
    }
    for (int i = 0; i < presets->count; i++) {
        if (strcasecmp(presets->items[i].name, name) == 0) {
            return presets->items[i].id;
        }
    }
    return 0;
}

static void detach_stdio(void) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDOUT_FILENO);
        dup2(devnull, STDERR_FILENO);
        if (devnull > STDERR_FILENO) {
            close(devnull);
        }
    }
}

static void notify_parent(int *ready_fd, char status) {
    if (*ready_fd >= 0) {
        ssize_t n = write(*ready_fd, &status, 1);
        (void)n;
        close(*ready_fd);
        *ready_fd = -1;
    }
}

int main(int argc, char **argv) {
    AppConfig cfg;
    load_config(&cfg);

    TimerPresetList presets;
    load_timer_presets(&presets, &cfg);

    int click_through = 0;
    int open_settings_on_start = 0;
    int open_timers_on_start = 0;
    int opt_toggle = 0;
    int opt_quit = 0;
    int foreground = 0;
    int cli_timer_show_sec = 1;
    CliTimerSpec cli_timers[MAX_ACTIVE_TIMERS];
    int cli_timer_count = 0;

    static const struct option long_opts[] = {
        {"timers", no_argument, NULL, 'M'},
        {"timer", required_argument, NULL, 'd'},
        {"preset", required_argument, NULL, 'P'},
        {"no-seconds", no_argument, NULL, 'N'},
        {"settings", no_argument, NULL, 'S'},
        {"click-through", no_argument, NULL, 'c'},
        {"toggle", no_argument, NULL, 't'},
        {"quit", no_argument, NULL, 'q'},
        {"font", required_argument, NULL, 'f'},
        {"size", required_argument, NULL, 'z'},
        {"no-layout", no_argument, NULL, 'L'},
        {"text-color", required_argument, NULL, 'T'},
        {"bg-color", required_argument, NULL, 'B'},
        {"opacity", required_argument, NULL, 'o'},
        {"foreground", no_argument, NULL, 'F'},
        {"version", no_argument, NULL, 'v'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "Md:P:NSctqf:z:LT:B:o:Fvh",
                              long_opts, NULL)) != -1) {
        switch (opt) {
            case 'M':
                open_timers_on_start = 1;
                break;
            case 'd': {
                int sec = 0;
                if (!parse_duration_seconds(optarg, &sec)) {
                    fprintf(stderr, "xclock_tiny: invalid timer duration '%s'\n",
                            optarg ? optarg : "");
                    return 1;
                }
                if (cli_timer_count < MAX_ACTIVE_TIMERS) {
                    cli_timers[cli_timer_count].preset_id = 0;
                    cli_timers[cli_timer_count].duration_sec = sec;
                    cli_timer_count++;
                }
                break;
            }
            case 'P': {
                int id = find_preset_id_by_name(&presets, optarg);
                if (id <= 0) {
                    fprintf(stderr, "xclock_tiny: timer preset '%s' not found\n",
                            optarg ? optarg : "");
                    return 1;
                }
                if (cli_timer_count < MAX_ACTIVE_TIMERS) {
                    cli_timers[cli_timer_count].preset_id = id;
                    cli_timers[cli_timer_count].duration_sec = 0;
                    cli_timer_count++;
                }
                break;
            }
            case 'N':
                cli_timer_show_sec = 0;
                break;
            case 'S':
                open_settings_on_start = 1;
                break;
            case 'c':
                click_through = 1;
                break;
            case 't':
                opt_toggle = 1;
                break;
            case 'q':
                opt_quit = 1;
                break;
            case 'f':
                if (optarg && optarg[0] != '\0') {
                    snprintf(cfg.style.font_family,
                             sizeof(cfg.style.font_family), "%s", optarg);
                }
                break;
            case 'z': {
                int sz = atoi(optarg);
                if (sz >= MIN_FONT_SIZE && sz <= MAX_FONT_SIZE) {
                    cfg.style.font_size = sz;
                }
                break;
            }
            case 'L':
                cfg.show_layout = 0;
                break;
            case 'T':
                normalize_hex_color(optarg, cfg.style.text_color,
                                    cfg.style.text_color);
                break;
            case 'B':
                normalize_hex_color(optarg, cfg.style.bg_color,
                                    cfg.style.bg_color);
                break;
            case 'o': {
                double v = atof(optarg);
                int pct = (v > 0.0 && v <= 1.0) ? (int)(v * 100.0 + 0.5)
                                                : atoi(optarg);
                if (pct >= MIN_OPACITY_PCT && pct <= MAX_OPACITY_PCT) {
                    cfg.style.opacity_pct = pct;
                }
                break;
            }
            case 'F':
                foreground = 1;
                break;
            case 'v':
                printf("xclock_tiny %s\n", XCLOCK_TINY_VERSION);
                return 0;
            case 'h':
                print_usage(argv[0]);
                return 0;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    int stopped = stop_running_instance();
    if (opt_quit) {
        return 0;
    }
    if (opt_toggle && stopped) {
        return 0;
    }

    int ready_write_fd = -1;
    if (!foreground) {
        int ready_pipe[2];
        if (pipe(ready_pipe) < 0) {
            perror("xclock_tiny: pipe");
            return 1;
        }
        fcntl(ready_pipe[0], F_SETFD, FD_CLOEXEC);
        fcntl(ready_pipe[1], F_SETFD, FD_CLOEXEC);

        pid_t bg_pid = fork();
        if (bg_pid < 0) {
            perror("xclock_tiny: fork");
            close(ready_pipe[0]);
            close(ready_pipe[1]);
            return 1;
        }
        if (bg_pid > 0) {
            close(ready_pipe[1]);
            char status = 1;
            ssize_t n = read(ready_pipe[0], &status, 1);
            close(ready_pipe[0]);
            return (n == 1 && status == 0) ? 0 : 1;
        }

        close(ready_pipe[0]);
        ready_write_fd = ready_pipe[1];
        setsid();
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGHUP, SIG_IGN);

    char pid_path[PATH_MAX] = "";
    int lock_fd = acquire_instance_lock(pid_path, sizeof(pid_path));

    setlocale(LC_CTYPE, "");
    XSetLocaleModifiers("");

    Display *d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "xclock_tiny: cannot open X display\n");
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    EwmhAtoms atoms;
    ewmh_init_atoms(d, &atoms);

    ClockSurface cs;
    memset(&cs, 0, sizeof(cs));
    cs.d = d;
    cs.screen = DefaultScreen(d);
    cs.click_through = click_through;
    Window root = RootWindow(d, cs.screen);

    Clipboard clipboard;
    if (!clipboard_init(&clipboard, d, root)) {
        fprintf(stderr, "xclock_tiny: clipboard unavailable\n");
    }

    cs.font = load_clock_font(d, cs.screen,
                              cfg.style.font_family, cfg.style.font_size);
    if (!cs.font) {
        fprintf(stderr, "xclock_tiny: failed to load Xft font\n");
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    compute_pill_metrics(d, cs.font, NULL, NULL, cfg.show_layout, &cs.metrics);

    cs.depth = DefaultDepth(d, cs.screen);
    cs.visual = find_argb_visual(d, cs.screen, &cs.depth, &cs.pict_fmt);
    cs.has_argb = (cs.visual != NULL);
    int own_cmap = 0;

    if (cs.has_argb) {
        cs.cmap = XCreateColormap(d, root, cs.visual, AllocNone);
        own_cmap = 1;
    } else {
        cs.visual = DefaultVisual(d, cs.screen);
        cs.cmap = DefaultColormap(d, cs.screen);
    }

    int win_x = 10, win_y = 10;
    int pos_restored = load_window_position(&win_x, &win_y);

    XSetWindowAttributes attrs;
    memset(&attrs, 0, sizeof(attrs));
    attrs.colormap = cs.cmap;
    attrs.border_pixel = 0;
    attrs.background_pixel = cs.has_argb ? 0UL : BlackPixel(d, cs.screen);

    cs.w = XCreateWindow(
        d, root, win_x, win_y,
        (unsigned int)cs.metrics.width, (unsigned int)cs.metrics.height,
        0, cs.depth, InputOutput, cs.visual,
        CWColormap | CWBorderPixel | CWBackPixel, &attrs);

    update_locked_size_hints(d, cs.w, win_x, win_y,
                             cs.metrics.width, cs.metrics.height, 1);
    ewmh_configure_overlay_window(d, cs.w, &atoms, "TinyClock",
                                  cs.has_argb, cfg.style.opacity_pct,
                                  click_through);

    if (!alloc_xft_hex_color(d, cs.visual, cs.cmap,
                             cfg.style.text_color, &cs.fg_col)) {
        fprintf(stderr, "xclock_tiny: failed to allocate text color\n");
        XftFontClose(d, cs.font);
        XDestroyWindow(d, cs.w);
        if (own_cmap) {
            XFreeColormap(d, cs.cmap);
        }
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    cs.bg_pixmap = XCreatePixmap(
        d, cs.w,
        (unsigned int)cs.metrics.width, (unsigned int)cs.metrics.height,
        (unsigned int)cs.depth);
    cs.back_pixmap = XCreatePixmap(
        d, cs.w,
        (unsigned int)cs.metrics.width, (unsigned int)cs.metrics.height,
        (unsigned int)cs.depth);
    cs.gc = XCreateGC(d, cs.bg_pixmap, 0, NULL);

    uint8_t bg_r = 0, bg_g = 0, bg_b = 0;
    parse_hex_color(cfg.style.bg_color, &bg_r, &bg_g, &bg_b);
    render_pill_background(d, cs.bg_pixmap, cs.gc, cs.visual, cs.depth,
                           cs.pict_fmt, cs.metrics.width, cs.metrics.height,
                           bg_r, bg_g, bg_b,
                           (float)cfg.style.opacity_pct / 100.0f);

    cs.draw = XftDrawCreate(d, cs.back_pixmap, cs.visual, cs.cmap);
    if (!cs.draw) {
        fprintf(stderr, "xclock_tiny: failed to create XftDraw\n");
        XFreeGC(d, cs.gc);
        XFreePixmap(d, cs.back_pixmap);
        XFreePixmap(d, cs.bg_pixmap);
        XftColorFree(d, cs.visual, cs.cmap, &cs.fg_col);
        XftFontClose(d, cs.font);
        XDestroyWindow(d, cs.w);
        if (own_cmap) {
            XFreeColormap(d, cs.cmap);
        }
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    XMapWindow(d, cs.w);

    char current_layout[8] = "";
    char last_layout[8] = "";
    pid_t monitor_pid = -1;
    int monitor_fd = -1;
    char monitor_line[512];
    size_t monitor_line_len = 0;

    if (cfg.show_layout) {
        init_keyboard_layout(current_layout, sizeof(current_layout));
        monitor_fd = start_layout_monitor(&monitor_pid);
    }

    ContextMenu menu;
    context_menu_init(&menu);

    SettingsDialog settings;
    settings_dialog_init(&settings);

    TimersDialog timers_dlg;
    timers_dialog_init(&timers_dlg);

    TimerSettingsDialog timer_settings;
    timer_settings_dialog_init(&timer_settings);

    ColorPickerDialog color_picker;
    color_picker_dialog_init(&color_picker);
    PickerTarget picker_target = PICKER_TARGET_NONE;

    TimerManager timers;
    timer_manager_init(&timers);

    for (int i = 0; i < cli_timer_count; i++) {
        TimerPreset tp;
        if (cli_timers[i].preset_id > 0) {
            TimerPreset *sp = preset_list_find_by_id(
                &presets, cli_timers[i].preset_id);
            if (!sp) {
                continue;
            }
            tp = *sp;
        } else {
            timer_preset_init_from_clock(&tp, &cfg, "",
                                         cli_timers[i].duration_sec);
            tp.show_seconds = cli_timer_show_sec;
        }
        timer_manager_start(&timers, d, cs.screen, root, &atoms,
                            cs.visual, cs.cmap, cs.depth, cs.has_argb,
                            cs.pict_fmt, win_x, win_y, cs.metrics.height, &tp);
    }

    if (open_settings_on_start) {
        open_settings_dialog(d, cs.screen, root, &atoms, &settings, &cfg);
    }
    if (open_timers_on_start) {
        open_timers_dialog(d, cs.screen, root, &atoms, &timers_dlg,
                           &cfg, &presets);
    }

    if (!foreground) {
        detach_stdio();
        notify_parent(&ready_write_fd, 0);
    }

    char s_t[9] = "";
    char current_s_t[9] = "";
    int force_redraw = 1;
    int need_present = 0;
    int mapped = 0;
    int pos_dirty = 0;
    int cfg_dirty = 0;
    int presets_dirty = 0;
    int x11_fd = ConnectionNumber(d);

    while (g_running) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);

            // 1. WM_DELETE_WINDOW routing
            if (e.type == ClientMessage &&
                (Atom)e.xclient.data.l[0] == atoms.wm_delete) {
                int tidx = timer_manager_find_window(&timers, e.xclient.window);
                if (tidx >= 0) {
                    if (timer_settings.win != None &&
                        timer_settings.target_preset_id == 0 &&
                        timer_settings.target_active_idx == tidx) {
                        close_timer_settings_dialog(d, &timer_settings);
                    }
                    timer_manager_stop(&timers, tidx);
                } else if (timer_settings.win != None &&
                           e.xclient.window == timer_settings.win) {
                    close_timer_settings_dialog(d, &timer_settings);
                    if (color_picker.win != None &&
                        (picker_target == PICKER_TARGET_TSET_TEXT ||
                         picker_target == PICKER_TARGET_TSET_BG)) {
                        close_color_picker_dialog(d, &color_picker);
                        picker_target = PICKER_TARGET_NONE;
                    }
                } else if (timers_dlg.win != None &&
                           e.xclient.window == timers_dlg.win) {
                    close_timers_dialog(d, &timers_dlg);
                } else if (settings.win != None &&
                           e.xclient.window == settings.win) {
                    close_settings_dialog(d, &settings);
                    if (color_picker.win != None &&
                        (picker_target == PICKER_TARGET_SETTINGS_TEXT ||
                         picker_target == PICKER_TARGET_SETTINGS_BG)) {
                        close_color_picker_dialog(d, &color_picker);
                        picker_target = PICKER_TARGET_NONE;
                    }
                } else if (color_picker.win != None &&
                           e.xclient.window == color_picker.win) {
                    close_color_picker_dialog(d, &color_picker);
                    picker_target = PICKER_TARGET_NONE;
                } else if (e.xclient.window == cs.w) {
                    g_running = 0;
                }
                continue;
            }

            // 2. Active right-click context menu events
            if (menu.win != None) {
                int selected = -1;
                int target_id = MENU_TARGET_MAIN_CLOCK;
                MenuEventResult mr = context_menu_handle_event(
                    d, &menu, cs.visual, cs.cmap, cs.depth, cs.pict_fmt,
                    &e, &selected, &target_id);
                if (mr == MENU_EVENT_SELECTED) {
                    if (target_id == MENU_TARGET_MAIN_CLOCK) {
                        if (selected == 0) {
                            open_timers_dialog(d, cs.screen, root, &atoms,
                                               &timers_dlg, &cfg, &presets);
                        } else if (selected == 1) {
                            cfg.show_layout = !cfg.show_layout;
                            if (cfg.show_layout) {
                                init_keyboard_layout(current_layout,
                                                     sizeof(current_layout));
                                if (monitor_fd < 0) {
                                    monitor_line_len = 0;
                                    monitor_fd = start_layout_monitor(&monitor_pid);
                                }
                            } else {
                                stop_layout_monitor(&monitor_fd, &monitor_pid);
                            }
                            refresh_pill_appearance(&cs, &cfg.style,
                                                    cfg.show_layout, win_x, win_y,
                                                    s_t, current_layout, 0, 1);
                            if (settings.win != None) {
                                render_settings_dialog(d, &settings, &cfg);
                            }
                            force_redraw = 1;
                            cfg_dirty = 1;
                        } else if (selected == 2) {
                            open_settings_dialog(d, cs.screen, root, &atoms,
                                                 &settings, &cfg);
                        } else if (selected == 3) {
                            g_running = 0;
                        }
                    } else if (target_id >= 0 &&
                               target_id < MAX_ACTIVE_TIMERS &&
                               timers.items[target_id].active) {
                        if (selected == 0) {
                            timer_manager_toggle_pause(&timers, target_id);
                        } else if (selected == 1) {
                            timer_manager_restart(&timers, target_id);
                        } else if (selected == 2) {
                            timer_manager_add_time(&timers, target_id, 300);
                        } else if (selected == 3) {
                            const ActiveTimer *at = &timers.items[target_id];
                            const TimerPreset *src = &at->cfg;
                            int pid = 0;
                            if (at->preset_id > 0) {
                                TimerPreset *sp = preset_list_find_by_id(
                                    &presets, at->preset_id);
                                if (sp) {
                                    src = sp;
                                    pid = sp->id;
                                }
                            }
                            open_timer_settings_dialog(
                                d, cs.screen, root, &atoms, &timer_settings,
                                &cfg, src, pid, target_id);
                        } else if (selected == 4) {
                            if (timer_settings.win != None &&
                                timer_settings.target_preset_id == 0 &&
                                timer_settings.target_active_idx == target_id) {
                                close_timer_settings_dialog(d, &timer_settings);
                            }
                            timer_manager_stop(&timers, target_id);
                        }
                    }
                }
                if (mr != MENU_EVENT_NONE) {
                    continue;
                }
            }

            // 2b. Timer tooltip window events
            if (timer_manager_handle_tooltip_event(&timers, &e)) {
                continue;
            }

            // 3. Settings dialog events
            if (settings.win != None && e.xany.window == settings.win) {
                int chg = settings_dialog_handle_event(d, &atoms, &settings,
                                                       &cfg, &e, &clipboard);
                if (chg &
                    (SETTINGS_CHG_PICKER_TEXT | SETTINGS_CHG_PICKER_BG)) {
                    if (color_picker.win == None) {
                        int text_picker =
                            (chg & SETTINGS_CHG_PICKER_TEXT) != 0;
                        picker_target = text_picker
                                            ? PICKER_TARGET_SETTINGS_TEXT
                                            : PICKER_TARGET_SETTINGS_BG;
                        open_color_picker_dialog(
                            d, cs.screen, root, &atoms, settings.win,
                            &color_picker, cfg.lang,
                            text_picker ? cfg.style.text_color
                                        : cfg.style.bg_color);
                    }
                    chg &= ~(SETTINGS_CHG_PICKER_TEXT |
                             SETTINGS_CHG_PICKER_BG);
                }
                if (chg != SETTINGS_CHG_NONE) {
                    if (chg & SETTINGS_CHG_LANG) {
                        timers_dialog_update_lang(d, &atoms, &timers_dlg,
                                                  &cfg, &presets);
                        timer_settings_dialog_update_lang(
                            d, &atoms, &timer_settings, cfg.lang);
                        color_picker_dialog_update_lang(
                            d, &atoms, &color_picker, cfg.lang);
                    }
                    if (chg & SETTINGS_CHG_LAYOUT) {
                        if (cfg.show_layout) {
                            init_keyboard_layout(current_layout,
                                                 sizeof(current_layout));
                            if (monitor_fd < 0) {
                                monitor_line_len = 0;
                                monitor_fd = start_layout_monitor(&monitor_pid);
                            }
                        } else {
                            stop_layout_monitor(&monitor_fd, &monitor_pid);
                        }
                    }
                    if (chg & (SETTINGS_CHG_FONT | SETTINGS_CHG_COLOR |
                               SETTINGS_CHG_LAYOUT)) {
                        refresh_pill_appearance(&cs, &cfg.style, cfg.show_layout,
                                                win_x, win_y, s_t, current_layout,
                                                (chg & SETTINGS_CHG_FONT) != 0,
                                                (chg & SETTINGS_CHG_COLOR) != 0);
                        force_redraw = 1;
                    }
                    cfg_dirty = 1;
                }
                if (settings.win == None && color_picker.win != None &&
                    (picker_target == PICKER_TARGET_SETTINGS_TEXT ||
                     picker_target == PICKER_TARGET_SETTINGS_BG)) {
                    close_color_picker_dialog(d, &color_picker);
                    picker_target = PICKER_TARGET_NONE;
                }
                continue;
            }

            // 4. Timers launcher & preset manager dialog events
            if (timers_dlg.win != None && e.xany.window == timers_dlg.win) {
                TimerPreset launch_p;
                int act_pid = 0;
                int tact = timers_dialog_handle_event(
                    d, &timers_dlg, &cfg, &presets, &e, &launch_p, &act_pid);
                if (cfg.quick_hh != timers_dlg.quick_hh ||
                    cfg.quick_mm != timers_dlg.quick_mm ||
                    cfg.quick_ss != timers_dlg.quick_ss ||
                    cfg.quick_show_sec != timers_dlg.quick_show_sec) {
                    cfg.quick_hh = timers_dlg.quick_hh;
                    cfg.quick_mm = timers_dlg.quick_mm;
                    cfg.quick_ss = timers_dlg.quick_ss;
                    cfg.quick_show_sec = timers_dlg.quick_show_sec;
                    cfg_dirty = 1;
                }
                if (tact & TIMERS_ACT_PRESETS_DIRTY) {
                    presets_dirty = 1;
                }
                if (tact & TIMERS_ACT_SIZE_CHANGED) {
                    if (cfg.timers_w != timers_dlg.width ||
                        cfg.timers_h != timers_dlg.height) {
                        cfg.timers_w = timers_dlg.width;
                        cfg.timers_h = timers_dlg.height;
                        cfg_dirty = 1;
                    }
                }
                if ((tact & TIMERS_ACT_DELETED_PRESET) && act_pid > 0) {
                    if (timer_settings.win != None &&
                        timer_settings.target_preset_id == act_pid) {
                        close_timer_settings_dialog(d, &timer_settings);
                    }
                }
                if ((tact & TIMERS_ACT_RESET_PRESETS) &&
                    timer_settings.win != None &&
                    timer_settings.target_preset_id > 0) {
                    close_timer_settings_dialog(d, &timer_settings);
                }
                if ((tact & TIMERS_ACT_EDIT_PRESET) && act_pid > 0) {
                    TimerPreset *sp = preset_list_find_by_id(&presets, act_pid);
                    if (sp) {
                        open_timer_settings_dialog(d, cs.screen, root, &atoms,
                                                   &timer_settings, &cfg,
                                                   sp, sp->id, -1);
                    }
                }
                if (tact & TIMERS_ACT_START_TIMER) {
                    timer_manager_start(&timers, d, cs.screen, root, &atoms,
                                        cs.visual, cs.cmap, cs.depth,
                                        cs.has_argb, cs.pict_fmt,
                                        win_x, win_y, cs.metrics.height,
                                        &launch_p);
                }
                if (timer_settings.win == None &&
                    color_picker.win != None &&
                    (picker_target == PICKER_TARGET_TSET_TEXT ||
                     picker_target == PICKER_TARGET_TSET_BG)) {
                    close_color_picker_dialog(d, &color_picker);
                    picker_target = PICKER_TARGET_NONE;
                }
                continue;
            }

            // 5. Per-preset / per-timer settings dialog events
            if (timer_settings.win != None &&
                (e.xany.window == timer_settings.win ||
                 (clipboard.win != None && e.xany.window == clipboard.win))) {
                int tchg = TSET_CHG_NONE;
                if (e.xany.window == clipboard.win) {
                    int cres = clipboard_handle_event(&clipboard, &e);
                    int settings_pasted =
                        (settings.win != None && settings.hex.edited);
                    int picker_pasted =
                        (color_picker.win != None &&
                         color_picker.hex_state.edited);
                    if (settings_pasted) {
                        int color_changed = settings.hex.changed;
                        settings.hex.changed = 0;
                        settings.hex.edited = 0;
                        render_settings_dialog(d, &settings, &cfg);
                        if (color_changed) {
                            refresh_pill_appearance(&cs, &cfg.style,
                                                    cfg.show_layout, win_x,
                                                    win_y, s_t, current_layout,
                                                    0, 1);
                            force_redraw = 1;
                            cfg_dirty = 1;
                        }
                    }
                    if (picker_pasted) {
                        color_picker.hex_state.changed = 0;
                        color_picker.hex_state.edited = 0;
                        render_color_picker_dialog(d, &color_picker);
                    }
                    if (cres == CLIPBOARD_EVENT_PASTED && !settings_pasted &&
                        !picker_pasted) {
                        tchg = TSET_CHG_META;
                        if (timer_settings.hex.changed) {
                            tchg |= TSET_CHG_COLOR;
                            timer_settings.hex.changed = 0;
                        }
                        timer_settings.hex.edited = 0;
                        render_timer_settings_dialog(d, &timer_settings,
                                                     cfg.lang);
                    }
                    if (settings.win != None) {
                        settings.hex.edited = 0;
                    }
                    if (color_picker.win != None) {
                        color_picker.hex_state.edited = 0;
                    }
                    timer_settings.hex.edited = 0;
                } else {
                    tchg = timer_settings_dialog_handle_event(
                        d, &timer_settings, &cfg, &e, &clipboard);
                }
                if (tchg & (TSET_CHG_PICKER_TEXT | TSET_CHG_PICKER_BG)) {
                    if (color_picker.win == None) {
                        int text_picker =
                            (tchg & TSET_CHG_PICKER_TEXT) != 0;
                        picker_target = text_picker
                                            ? PICKER_TARGET_TSET_TEXT
                                            : PICKER_TARGET_TSET_BG;
                        open_color_picker_dialog(
                            d, cs.screen, root, &atoms,
                            timer_settings.win, &color_picker, cfg.lang,
                            text_picker
                                ? timer_settings.working.style.text_color
                                : timer_settings.working.style.bg_color);
                    }
                    tchg &= ~(TSET_CHG_PICKER_TEXT | TSET_CHG_PICKER_BG);
                }
                if (tchg != TSET_CHG_NONE) {
                    apply_timer_settings_change(d, &cfg, &presets,
                                                &presets_dirty, &timers_dlg,
                                                &timers, &timer_settings,
                                                tchg);
                }
                if (timer_settings.win == None &&
                    color_picker.win != None &&
                    (picker_target == PICKER_TARGET_TSET_TEXT ||
                     picker_target == PICKER_TARGET_TSET_BG)) {
                    close_color_picker_dialog(d, &color_picker);
                    picker_target = PICKER_TARGET_NONE;
                }
                continue;
            }

            // 5b. Color picker dialog events
            if (color_picker.win != None &&
                e.xany.window == color_picker.win) {
                int pres = color_picker_dialog_handle_event(
                    d, &color_picker, &e, &clipboard);
                if (pres & COLOR_PICKER_EVENT_OK) {
                    const char *hex = color_picker.current_hex;
                    if (picker_target == PICKER_TARGET_SETTINGS_TEXT) {
                        strcpy(cfg.style.text_color, hex);
                        if (settings.win != None) {
                            strcpy(settings.text_hex_buf, hex);
                            settings.hex.changed = 0;
                            settings.hex.edited = 0;
                            render_settings_dialog(d, &settings, &cfg);
                        }
                        refresh_pill_appearance(&cs, &cfg.style,
                                                cfg.show_layout, win_x, win_y,
                                                s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (picker_target == PICKER_TARGET_SETTINGS_BG) {
                        strcpy(cfg.style.bg_color, hex);
                        if (settings.win != None) {
                            strcpy(settings.bg_hex_buf, hex);
                            settings.hex.changed = 0;
                            settings.hex.edited = 0;
                            render_settings_dialog(d, &settings, &cfg);
                        }
                        refresh_pill_appearance(&cs, &cfg.style,
                                                cfg.show_layout, win_x, win_y,
                                                s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (picker_target == PICKER_TARGET_TSET_TEXT ||
                               picker_target == PICKER_TARGET_TSET_BG) {
                        if (timer_settings.win != None) {
                            int text_picker =
                                picker_target == PICKER_TARGET_TSET_TEXT;
                            strcpy(text_picker
                                       ? timer_settings.working.style.text_color
                                       : timer_settings.working.style.bg_color,
                                   hex);
                            strcpy(text_picker ? timer_settings.text_hex_buf
                                               : timer_settings.bg_hex_buf,
                                   hex);
                            timer_settings.hex.changed = 0;
                            timer_settings.hex.edited = 0;
                            render_timer_settings_dialog(d, &timer_settings,
                                                         cfg.lang);
                            apply_timer_settings_change(
                                d, &cfg, &presets, &presets_dirty, &timers_dlg,
                                &timers, &timer_settings, TSET_CHG_COLOR);
                        }
                    }
                    close_color_picker_dialog(d, &color_picker);
                    picker_target = PICKER_TARGET_NONE;
                } else if (pres & COLOR_PICKER_EVENT_CANCEL) {
                    close_color_picker_dialog(d, &color_picker);
                    picker_target = PICKER_TARGET_NONE;
                }
                continue;
            }

            if (clipboard.win != None && e.xany.window == clipboard.win) {
                int cres = clipboard_handle_event(&clipboard, &e);
                if (cres == CLIPBOARD_EVENT_PASTED &&
                    settings.win != None && settings.hex.edited) {
                    int color_changed = settings.hex.changed;
                    settings.hex.changed = 0;
                    settings.hex.edited = 0;
                    render_settings_dialog(d, &settings, &cfg);
                    if (color_changed) {
                        refresh_pill_appearance(&cs, &cfg.style,
                                                cfg.show_layout, win_x, win_y,
                                                s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    }
                } else if (cres == CLIPBOARD_EVENT_PASTED &&
                           color_picker.win != None &&
                           color_picker.hex_state.edited) {
                    color_picker.hex_state.changed = 0;
                    color_picker.hex_state.edited = 0;
                    render_color_picker_dialog(d, &color_picker);
                }
                if (settings.win != None) {
                    settings.hex.changed = 0;
                    settings.hex.edited = 0;
                }
                if (color_picker.win != None) {
                    color_picker.hex_state.edited = 0;
                }
                continue;
            }

            // 6. Countdown timer pill window events
            int tidx = timer_manager_find_window(&timers, e.xany.window);
            if (tidx >= 0) {
                int open_tmenu = 0;
                int tpos_changed = 0;
                timer_manager_handle_window_event(&timers, tidx, root, &atoms,
                                                  &e, &open_tmenu,
                                                  &tpos_changed);
                if (tpos_changed && timers.items[tidx].active &&
                    timers.items[tidx].preset_id > 0) {
                    TimerPreset *sp = preset_list_find_by_id(
                        &presets, timers.items[tidx].preset_id);
                    if (sp) {
                        sp->has_saved_pos = 1;
                        sp->saved_x = timers.items[tidx].win_x;
                        sp->saved_y = timers.items[tidx].win_y;
                        presets_dirty = 1;
                    }
                }
                if (open_tmenu && timers.items[tidx].active) {
                    const ActiveTimer *at = &timers.items[tidx];
                    const char *tmenu_items[5] = {
                        tr(cfg.lang, at->paused ? STR_RESUME : STR_PAUSE),
                        tr(cfg.lang, STR_RESTART),
                        tr(cfg.lang, STR_ADD_5_MINUTES),
                        tr(cfg.lang, STR_TIMER_SETTINGS_MENU),
                        tr(cfg.lang, STR_STOP_TIMER)
                    };
                    open_context_menu(d, cs.screen, root, &atoms, &menu,
                                      cs.visual, cs.cmap, cs.depth, cs.pict_fmt,
                                      at->win_x, at->win_y,
                                      at->surface.metrics.height,
                                      tmenu_items, 5, tidx);
                }
                continue;
            }

            // 7. Main clock window events
            if (e.type == MapNotify && e.xmap.window == cs.w) {
                ewmh_reinforce_overlay_states(d, root, cs.w, &atoms);
                if (pos_restored) {
                    XMoveWindow(d, cs.w, win_x, win_y);
                    pos_restored = 0;
                }
                XFlush(d);
                mapped = 1;
            } else if (e.type == ConfigureNotify && e.xconfigure.window == cs.w) {
                while (XCheckTypedWindowEvent(d, cs.w, ConfigureNotify, &e)) {
                }
                if (mapped) {
                    Window child = None;
                    int rx = 0, ry = 0;
                    if (XTranslateCoordinates(d, cs.w, root, 0, 0,
                                              &rx, &ry, &child)) {
                        if (rx != win_x || ry != win_y) {
                            win_x = rx;
                            win_y = ry;
                            pos_dirty = 1;
                        }
                    }
                }
            } else if (e.type == ButtonPress && e.xbutton.window == cs.w) {
                if (e.xbutton.button == Button3) {
                    const char *main_menu_items[4] = {
                        tr(cfg.lang, STR_TIMERS_MENU),
                        tr(cfg.lang, cfg.show_layout ? STR_HIDE_LAYOUT
                                                     : STR_SHOW_LAYOUT),
                        tr(cfg.lang, STR_SETTINGS_MENU),
                        tr(cfg.lang, STR_QUIT)
                    };
                    open_context_menu(d, cs.screen, root, &atoms, &menu,
                                      cs.visual, cs.cmap, cs.depth, cs.pict_fmt,
                                      win_x, win_y, cs.metrics.height,
                                      main_menu_items, 4,
                                      MENU_TARGET_MAIN_CLOCK);
                } else if (e.xbutton.button == Button1) {
                    ewmh_start_move(d, root, cs.w, &atoms,
                                    e.xbutton.x_root, e.xbutton.y_root);
                }
            } else if (e.type == Expose && e.xexpose.window == cs.w &&
                       e.xexpose.count == 0) {
                need_present = 1;
            }
        }

        if (!g_running) {
            break;
        }

        time_t t = time(NULL);
        struct tm *tmp = localtime(&t);
        if (tmp) {
            strftime(current_s_t, sizeof(current_s_t), "%H:%M", tmp);
        }

        if (force_redraw ||
            strcmp(current_s_t, s_t) != 0 ||
            (cfg.show_layout && strcmp(current_layout, last_layout) != 0)) {
            strcpy(s_t, current_s_t);
            strcpy(last_layout, current_layout);
            force_redraw = 0;

            refresh_pill_appearance(&cs, &cfg.style, cfg.show_layout,
                                    win_x, win_y, s_t, current_layout, 0, 0);
            draw_pill_contents(&cs, s_t, current_layout, cfg.show_layout, 1);
            need_present = 1;
        }

        if (need_present) {
            XCopyArea(d, cs.back_pixmap, cs.w, cs.gc, 0, 0,
                      (unsigned int)cs.metrics.width,
                      (unsigned int)cs.metrics.height, 0, 0);
            XFlush(d);
            need_present = 0;
        }

        timer_manager_tick(&timers, cfg.lang);

        struct pollfd fds[2];
        nfds_t nfds = 1;
        fds[0].fd = x11_fd;
        fds[0].events = POLLIN;
        fds[0].revents = 0;

        if (monitor_fd >= 0) {
            fds[1].fd = monitor_fd;
            fds[1].events = POLLIN;
            fds[1].revents = 0;
            nfds = 2;
        }

        int timeout_ms = ms_until_next_minute();
        int timer_to = timer_manager_next_timeout_ms(&timers);
        if (timer_to > 0 && timer_to < timeout_ms) {
            timeout_ms = timer_to;
        }
        if ((pos_dirty || cfg_dirty || presets_dirty) && timeout_ms > 400) {
            timeout_ms = 400;
        }

        int ret = poll(fds, nfds, timeout_ms);
        if (ret == 0) {
            if (pos_dirty) {
                save_window_position(win_x, win_y);
                pos_dirty = 0;
            }
            if (cfg_dirty) {
                save_config(&cfg);
                cfg_dirty = 0;
            }
            if (presets_dirty) {
                save_timer_presets(&presets);
                presets_dirty = 0;
            }
        } else if (ret > 0 && nfds == 2 &&
                   (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            if (!read_layout_monitor(monitor_fd, monitor_line, &monitor_line_len,
                                     sizeof(monitor_line), current_layout,
                                     sizeof(current_layout))) {
                stop_layout_monitor(&monitor_fd, &monitor_pid);
            }
        }
    }

    if (pos_dirty) {
        save_window_position(win_x, win_y);
    }
    if (cfg_dirty) {
        save_config(&cfg);
    }
    if (presets_dirty) {
        save_timer_presets(&presets);
    }

    close_context_menu(d, &menu, cs.visual, cs.cmap);
    close_color_picker_dialog(d, &color_picker);
    close_timer_settings_dialog(d, &timer_settings);
    close_timers_dialog(d, &timers_dlg);
    close_settings_dialog(d, &settings);
    timer_manager_destroy_all(&timers);
    stop_layout_monitor(&monitor_fd, &monitor_pid);
    XftDrawDestroy(cs.draw);
    XFreeGC(d, cs.gc);
    XFreePixmap(d, cs.back_pixmap);
    XFreePixmap(d, cs.bg_pixmap);
    XftColorFree(d, cs.visual, cs.cmap, &cs.fg_col);
    XftFontClose(d, cs.font);
    XDestroyWindow(d, cs.w);
    if (own_cmap) {
        XFreeColormap(d, cs.cmap);
    }
    clipboard_destroy(&clipboard);
    XCloseDisplay(d);
    release_instance_lock(&lock_fd, pid_path);
    return 0;
}
