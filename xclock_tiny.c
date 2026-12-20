// Install dependencies (ALT Linux):
//   sudo apt-get install libX11-devel libXft-devel libXext-devel
// Build:
//   gcc -Wall -Wextra -O2 xclock_tiny.c -o xclock_tiny $(pkg-config --cflags --libs x11 xft xext)

#define _DEFAULT_SOURCE

#include <X11/Xatom.h>
#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    unsigned long flags, functions, decorations;
    long input_mode;
    unsigned long status;
} PropMotifHints;

static volatile sig_atomic_t g_running = 1;

static void handle_signal(int sig) {
    (void)sig;
    g_running = 0;
}

static int parse_keyboard_layout(const char *str, char *buf, size_t len) {
    if (!str || len < 3) {
        return 0;
    }

    const char *p = strstr(str, "'xkb'");
    if (!p) {
        return 0;
    }

    p = strchr(p + 5, '\'');
    if (!p || !p[1] || p[1] == '\'') {
        return 0;
    }

    buf[0] = (char)tolower((unsigned char)p[1]);
    if (p[2] && p[2] != '\'' && p[2] != '+') {
        buf[1] = (char)tolower((unsigned char)p[2]);
        buf[2] = '\0';
    } else {
        buf[1] = '\0';
    }

    if (strcmp(buf, "us") == 0) {
        strcpy(buf, "en");
    }
    return 1;
}

static int read_gsettings_key(const char *key, char *out, size_t out_len) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd),
             "gsettings get org.gnome.desktop.input-sources %s 2>/dev/null", key);
    FILE *fp = popen(cmd, "r");
    if (!fp) {
        return 0;
    }
    int ok = (fgets(out, (int)out_len, fp) != NULL);
    pclose(fp);
    return ok;
}

static void init_keyboard_layout(char *buf, size_t len) {
    char out[512];
    if (read_gsettings_key("mru-sources", out, sizeof(out)) &&
        parse_keyboard_layout(out, buf, len)) {
        return;
    }
    if (read_gsettings_key("sources", out, sizeof(out)) &&
        parse_keyboard_layout(out, buf, len)) {
        return;
    }
    snprintf(buf, len, "en");
}

static int start_layout_monitor(pid_t *out_pid) {
    int pipefd[2];
    if (pipe(pipefd) < 0) {
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() == 1) {
            _exit(0);
        }

        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) {
            _exit(1);
        }
        close(pipefd[1]);

        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) {
                close(devnull);
            }
        }

        char *const argv[] = {
            "gsettings",
            "monitor",
            "org.gnome.desktop.input-sources",
            "mru-sources",
            NULL
        };
        execvp(argv[0], argv);
        _exit(1);
    }

    close(pipefd[1]);
    int flags = fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
    }

    *out_pid = pid;
    return pipefd[0];
}

static void stop_layout_monitor(int *fd, pid_t *pid) {
    if (*fd >= 0) {
        close(*fd);
        *fd = -1;
    }
    if (*pid > 0) {
        kill(*pid, SIGTERM);
        waitpid(*pid, NULL, 0);
        *pid = -1;
    }
}

static int read_layout_monitor(int fd, char *line_buf, size_t *line_len,
                               size_t line_cap, char *layout_out, size_t layout_cap) {
    char tmp[256];
    for (;;) {
        ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n > 0) {
            for (ssize_t i = 0; i < n; i++) {
                if (tmp[i] == '\n') {
                    line_buf[*line_len] = '\0';
                    parse_keyboard_layout(line_buf, layout_out, layout_cap);
                    *line_len = 0;
                } else if (*line_len + 1 < line_cap) {
                    line_buf[(*line_len)++] = tmp[i];
                }
            }
        } else if (n == 0) {
            return 0;
        } else {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return 1;
            }
            return 0;
        }
    }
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

int main(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    Display *d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "xclock_tiny: cannot open X display\n");
        return 1;
    }

    int s = DefaultScreen(d);
    int w_width = 140, w_height = 34;

    Window w = XCreateSimpleWindow(d, RootWindow(d, s), 10, 10,
                                   (unsigned int)w_width, (unsigned int)w_height,
                                   0, 0, BlackPixel(d, s));

    // 1. Remove window decorations
    PropMotifHints hints = {2, 0, 0, 0, 0};
    Atom prop = XInternAtom(d, "_MOTIF_WM_HINTS", False);
    XChangeProperty(d, w, prop, prop, 32, PropModeReplace, (unsigned char *)&hints, 5);

    // 2. Set opacity 0.80 (0xcccccccc)
    unsigned long opacity = 0xccccccccUL;
    Atom opacity_atom = XInternAtom(d, "_NET_WM_WINDOW_OPACITY", False);
    XChangeProperty(d, w, opacity_atom, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&opacity, 1);

    // 3. Set WM_CLASS for GNOME desktop integration
    XClassHint *class_hint = XAllocClassHint();
    if (class_hint) {
        class_hint->res_name = "xclocktiny";
        class_hint->res_class = "XClockTiny";
        XSetClassHint(d, w, class_hint);
        XFree(class_hint);
    }

    // 4. Handle WM_DELETE_WINDOW cleanly
    Atom wm_delete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, w, &wm_delete, 1);

    // 5. Set window title and map
    XStoreName(d, w, "TinyClock");
    XSelectInput(d, w, ExposureMask | ButtonPressMask | Button1MotionMask);
    XMapWindow(d, w);

    XftFont *font = XftFontOpenName(d, s, "Cascadia Code-18:bold");
    if (!font) {
        font = XftFontOpenName(d, s, "monospace-18:bold");
    }
    if (!font) {
        fprintf(stderr, "xclock_tiny: failed to load Xft font\n");
        XDestroyWindow(d, w);
        XCloseDisplay(d);
        return 1;
    }

    Visual *visual = DefaultVisual(d, s);
    Colormap cmap = DefaultColormap(d, s);
    XftColor col;
    if (!XftColorAllocName(d, visual, cmap, "#ffffff", &col)) {
        fprintf(stderr, "xclock_tiny: failed to allocate color\n");
        XftFontClose(d, font);
        XDestroyWindow(d, w);
        XCloseDisplay(d);
        return 1;
    }

    XftDraw *draw = XftDrawCreate(d, w, visual, cmap);
    if (!draw) {
        fprintf(stderr, "xclock_tiny: failed to create XftDraw\n");
        XftColorFree(d, visual, cmap, &col);
        XftFontClose(d, font);
        XDestroyWindow(d, w);
        XCloseDisplay(d);
        return 1;
    }

    char current_layout[8] = "";
    char last_layout[8] = "";
    init_keyboard_layout(current_layout, sizeof(current_layout));

    pid_t monitor_pid = -1;
    int monitor_fd = start_layout_monitor(&monitor_pid);
    char monitor_line[512];
    size_t monitor_line_len = 0;

    char s_t[9] = "";
    char current_s_t[9] = "";
    char final_str[24] = "";
    int dx = 0, dy = 0;
    int force_redraw = 1;
    int x11_fd = ConnectionNumber(d);

    while (g_running) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (e.type == ButtonPress && e.xbutton.button == 3) {
                g_running = 0;
            } else if (e.type == ButtonPress && e.xbutton.button == 1) {
                dx = e.xbutton.x;
                dy = e.xbutton.y;
            } else if (e.type == MotionNotify) {
                while (XCheckTypedWindowEvent(d, w, MotionNotify, &e)) {
                    // Coalesce queued motion events to avoid drag lag
                }
                XMoveWindow(d, w, e.xmotion.x_root - dx, e.xmotion.y_root - dy);
            } else if (e.type == Expose && e.xexpose.count == 0) {
                force_redraw = 1;
            } else if (e.type == ClientMessage &&
                       (Atom)e.xclient.data.l[0] == wm_delete) {
                g_running = 0;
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
            strcmp(current_layout, last_layout) != 0) {
            strcpy(s_t, current_s_t);
            strcpy(last_layout, current_layout);
            force_redraw = 0;

            snprintf(final_str, sizeof(final_str), "%s %s", s_t, current_layout);

            XClearWindow(d, w);
            XftDrawStringUtf8(draw, &col, font, 15, 25,
                              (const FcChar8 *)final_str, (int)strlen(final_str));
            XFlush(d);
        }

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

        int ret = poll(fds, nfds, ms_until_next_minute());
        if (ret > 0 && nfds == 2 &&
            (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            if (!read_layout_monitor(monitor_fd, monitor_line, &monitor_line_len,
                                     sizeof(monitor_line), current_layout,
                                     sizeof(current_layout))) {
                stop_layout_monitor(&monitor_fd, &monitor_pid);
            }
        }
    }

    stop_layout_monitor(&monitor_fd, &monitor_pid);
    XftDrawDestroy(draw);
    XftColorFree(d, visual, cmap, &col);
    XftFontClose(d, font);
    XDestroyWindow(d, w);
    XCloseDisplay(d);
    return 0;
}
