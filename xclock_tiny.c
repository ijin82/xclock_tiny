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
#include <getopt.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef XCLOCK_TINY_VERSION
#define XCLOCK_TINY_VERSION "v0.2.0"
#endif

#define _NET_WM_STATE_ADD 1L
#define _NET_WM_MOVERESIZE_MOVE 8L
#define ALL_WORKSPACES 0xFFFFFFFFUL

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

static void print_usage(const char *prog) {
    printf("Usage: %s [OPTIONS]\n\n"
           "Options:\n"
           "  -c, --click-through  Pass all mouse clicks through the clock window\n"
           "  -t, --toggle         Stop running instance if active, otherwise start\n"
           "  -q, --quit           Stop running instance and exit\n"
           "  -F, --foreground     Stay attached to the terminal (do not daemonize)\n"
           "  -v, --version        Show version information and exit\n"
           "  -h, --help           Show this help message and exit\n",
           prog);
}

static int get_state_dir(char *buf, size_t len) {
    const char *xdg = getenv("XDG_STATE_HOME");
    if (xdg && xdg[0] != '\0') {
        int n = snprintf(buf, len, "%s/xclock-tiny", xdg);
        return (n > 0 && (size_t)n < len);
    }

    const char *home = getenv("HOME");
    if (home && home[0] != '\0') {
        int n = snprintf(buf, len, "%s/.local/state/xclock-tiny", home);
        return (n > 0 && (size_t)n < len);
    }
    return 0;
}

static int mkdir_p(const char *dir) {
    char tmp[PATH_MAX];
    size_t len = strlen(dir);
    if (len == 0 || len >= sizeof(tmp)) {
        return -1;
    }

    memcpy(tmp, dir, len + 1);
    if (tmp[len - 1] == '/') {
        tmp[len - 1] = '\0';
    }

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0700) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0700) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

static int get_pid_file_path(char *buf, size_t len) {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (runtime && runtime[0] != '\0') {
        int n = snprintf(buf, len, "%s/xclock-tiny.pid", runtime);
        return (n > 0 && (size_t)n < len);
    }

    char dir[PATH_MAX];
    if (!get_state_dir(dir, sizeof(dir))) {
        return 0;
    }
    if (mkdir_p(dir) != 0) {
        return 0;
    }
    int n = snprintf(buf, len, "%s/xclock-tiny.pid", dir);
    return (n > 0 && (size_t)n < len);
}

// Returns 1 if an active instance was found and stopped, 0 if none was running.
static int stop_running_instance(void) {
    char path[PATH_MAX];
    if (!get_pid_file_path(path, sizeof(path))) {
        return 0;
    }

    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return 0;
    }

    if (flock(fd, LOCK_EX | LOCK_NB) == 0) {
        // Lock succeeded, meaning no live process holds it (stale PID file)
        flock(fd, LOCK_UN);
        close(fd);
        unlink(path);
        return 0;
    }

    char buf[64] = "";
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) {
        return 0;
    }

    long pid = strtol(buf, NULL, 10);
    if (pid <= 1) {
        return 0;
    }

    if (kill((pid_t)pid, SIGTERM) != 0) {
        return (errno == ESRCH) ? 0 : 1;
    }

    // Wait up to 500 ms for the previous instance to flush state and exit
    struct timespec req = {0, 10 * 1000 * 1000L}; // 10 ms
    for (int i = 0; i < 50; i++) {
        if (kill((pid_t)pid, 0) != 0 && errno == ESRCH) {
            break;
        }
        nanosleep(&req, NULL);
    }
    return 1;
}

static int acquire_instance_lock(char *out_path, size_t path_len) {
    if (!get_pid_file_path(out_path, path_len)) {
        return -1;
    }

    int fd = open(out_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        return -1;
    }

    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        return -1;
    }

    if (ftruncate(fd, 0) == 0) {
        char buf[32];
        int len = snprintf(buf, sizeof(buf), "%d\n", (int)getpid());
        if (len > 0) {
            ssize_t written = write(fd, buf, (size_t)len);
            (void)written;
        }
    }
    return fd;
}

static void release_instance_lock(int *fd, const char *path) {
    if (*fd >= 0) {
        if (path && path[0] != '\0') {
            unlink(path);
        }
        flock(*fd, LOCK_UN);
        close(*fd);
        *fd = -1;
    }
}

static int load_window_position(int *x, int *y) {
    char dir[PATH_MAX];
    char path[PATH_MAX];
    if (!get_state_dir(dir, sizeof(dir))) {
        return 0;
    }
    int n = snprintf(path, sizeof(path), "%s/position", dir);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return 0;
    }

    FILE *fp = fopen(path, "r");
    if (!fp) {
        return 0;
    }

    int rx = 0, ry = 0;
    int ok = (fscanf(fp, "%d %d", &rx, &ry) == 2);
    fclose(fp);
    if (ok) {
        *x = rx;
        *y = ry;
    }
    return ok;
}

static void save_window_position(int x, int y) {
    char dir[PATH_MAX];
    char path[PATH_MAX];
    char tmp_path[PATH_MAX];

    if (!get_state_dir(dir, sizeof(dir))) {
        return;
    }
    if (mkdir_p(dir) != 0) {
        return;
    }

    int n1 = snprintf(path, sizeof(path), "%s/position", dir);
    int n2 = snprintf(tmp_path, sizeof(tmp_path), "%s/position.tmp", dir);
    if (n1 <= 0 || (size_t)n1 >= sizeof(path) ||
        n2 <= 0 || (size_t)n2 >= sizeof(tmp_path)) {
        return;
    }

    FILE *fp = fopen(tmp_path, "w");
    if (!fp) {
        return;
    }
    if (fprintf(fp, "%d %d\n", x, y) > 0 && fclose(fp) == 0) {
        rename(tmp_path, path);
    } else {
        fclose(fp);
        unlink(tmp_path);
    }
}

static void send_wm_state_add(Display *d, Window root, Window w,
                              Atom wm_state, Atom state1, Atom state2) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = wm_state;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = _NET_WM_STATE_ADD;
    ev.xclient.data.l[1] = (long)state1;
    ev.xclient.data.l[2] = (long)state2;
    ev.xclient.data.l[3] = 1L;
    XSendEvent(d, root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

static void send_all_workspaces(Display *d, Window root, Window w, Atom wm_desktop) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = wm_desktop;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = (long)ALL_WORKSPACES;
    ev.xclient.data.l[1] = 1L;
    XSendEvent(d, root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

static void start_wm_move(Display *d, Window root, Window w,
                          Atom wm_moveresize, int x_root, int y_root) {
    XUngrabPointer(d, CurrentTime);

    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = wm_moveresize;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = x_root;
    ev.xclient.data.l[1] = y_root;
    ev.xclient.data.l[2] = _NET_WM_MOVERESIZE_MOVE;
    ev.xclient.data.l[3] = Button1;
    ev.xclient.data.l[4] = 1L;
    XSendEvent(d, root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(d);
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
    int click_through = 0;
    int opt_toggle = 0;
    int opt_quit = 0;
    int foreground = 0;

    static const struct option long_opts[] = {
        {"click-through", no_argument, NULL, 'c'},
        {"toggle", no_argument, NULL, 't'},
        {"quit", no_argument, NULL, 'q'},
        {"foreground", no_argument, NULL, 'F'},
        {"version", no_argument, NULL, 'v'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "ctqFvh", long_opts, NULL)) != -1) {
        switch (opt) {
            case 'c':
                click_through = 1;
                break;
            case 't':
                opt_toggle = 1;
                break;
            case 'q':
                opt_quit = 1;
                break;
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

    Display *d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "xclock_tiny: cannot open X display\n");
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    int s = DefaultScreen(d);
    Window root = RootWindow(d, s);
    int w_width = 140, w_height = 34;

    int win_x = 10, win_y = 10;
    int pos_restored = load_window_position(&win_x, &win_y);

    Window w = XCreateSimpleWindow(d, root, win_x, win_y,
                                   (unsigned int)w_width, (unsigned int)w_height,
                                   0, 0, BlackPixel(d, s));

    // Request exact user-specified position from the window manager
    XSizeHints size_hints;
    memset(&size_hints, 0, sizeof(size_hints));
    size_hints.flags = USPosition | PPosition;
    size_hints.x = win_x;
    size_hints.y = win_y;
    XSetWMNormalHints(d, w, &size_hints);

    // Prevent stealing keyboard focus from active windows / games
    XWMHints *wm_hints = XAllocWMHints();
    if (wm_hints) {
        wm_hints->flags = InputHint;
        wm_hints->input = False;
        XSetWMHints(d, w, wm_hints);
        XFree(wm_hints);
    }

    unsigned long user_time = 0UL;
    Atom atom_user_time = XInternAtom(d, "_NET_WM_USER_TIME", False);
    XChangeProperty(d, w, atom_user_time, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&user_time, 1);

    // Associate PID with window
    unsigned long pid_val = (unsigned long)getpid();
    Atom atom_pid = XInternAtom(d, "_NET_WM_PID", False);
    XChangeProperty(d, w, atom_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    // Remove window decorations
    PropMotifHints motif_hints = {2, 0, 0, 0, 0};
    Atom atom_motif = XInternAtom(d, "_MOTIF_WM_HINTS", False);
    XChangeProperty(d, w, atom_motif, atom_motif, 32, PropModeReplace,
                    (unsigned char *)&motif_hints, 5);

    // Set opacity 0.80 (0xcccccccc)
    unsigned long opacity = 0xccccccccUL;
    Atom atom_opacity = XInternAtom(d, "_NET_WM_WINDOW_OPACITY", False);
    XChangeProperty(d, w, atom_opacity, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&opacity, 1);

    // Set EWMH window type (UTILITY hides from Alt-Tab/Dash while staying movable)
    Atom atom_wtype = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    Atom atom_wtype_util = XInternAtom(d, "_NET_WM_WINDOW_TYPE_UTILITY", False);
    XChangeProperty(d, w, atom_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&atom_wtype_util, 1);

    // Set EWMH window states: Always on Top, All Workspaces, Skip Taskbar/Pager
    Atom atom_wm_state = XInternAtom(d, "_NET_WM_STATE", False);
    Atom atom_above = XInternAtom(d, "_NET_WM_STATE_ABOVE", False);
    Atom atom_sticky = XInternAtom(d, "_NET_WM_STATE_STICKY", False);
    Atom atom_skip_tb = XInternAtom(d, "_NET_WM_STATE_SKIP_TASKBAR", False);
    Atom atom_skip_pg = XInternAtom(d, "_NET_WM_STATE_SKIP_PAGER", False);
    Atom states[4] = {atom_above, atom_sticky, atom_skip_tb, atom_skip_pg};
    XChangeProperty(d, w, atom_wm_state, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)states, 4);

    // Pin window to all virtual desktops / GNOME workspaces
    unsigned long desktop_all = ALL_WORKSPACES;
    Atom atom_desktop = XInternAtom(d, "_NET_WM_DESKTOP", False);
    XChangeProperty(d, w, atom_desktop, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&desktop_all, 1);

    Atom atom_moveresize = XInternAtom(d, "_NET_WM_MOVERESIZE", False);

    // Optional click-through mode via empty XShape input region
    if (click_through) {
        int shape_event = 0, shape_error = 0;
        if (XShapeQueryExtension(d, &shape_event, &shape_error)) {
            XShapeCombineRectangles(d, w, ShapeInput, 0, 0, NULL, 0,
                                    ShapeSet, YXBanded);
        } else {
            fprintf(stderr,
                    "xclock_tiny: XShape extension unavailable; click-through disabled\n");
        }
    }

    // Set WM_CLASS for GNOME desktop integration
    XClassHint *class_hint = XAllocClassHint();
    if (class_hint) {
        class_hint->res_name = "xclocktiny";
        class_hint->res_class = "XClockTiny";
        XSetClassHint(d, w, class_hint);
        XFree(class_hint);
    }

    // Handle WM_DELETE_WINDOW cleanly
    Atom wm_delete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, w, &wm_delete, 1);

    // Set window title and map
    XStoreName(d, w, "TinyClock");
    long event_mask = ExposureMask | StructureNotifyMask;
    if (!click_through) {
        event_mask |= ButtonPressMask;
    }
    XSelectInput(d, w, event_mask);
    XMapWindow(d, w);

    XftFont *font = XftFontOpenName(d, s, "Cascadia Code-18:bold");
    if (!font) {
        font = XftFontOpenName(d, s, "monospace-18:bold");
    }
    if (!font) {
        fprintf(stderr, "xclock_tiny: failed to load Xft font\n");
        XDestroyWindow(d, w);
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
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
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    XftDraw *draw = XftDrawCreate(d, w, visual, cmap);
    if (!draw) {
        fprintf(stderr, "xclock_tiny: failed to create XftDraw\n");
        XftColorFree(d, visual, cmap, &col);
        XftFontClose(d, font);
        XDestroyWindow(d, w);
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    char current_layout[8] = "";
    char last_layout[8] = "";
    init_keyboard_layout(current_layout, sizeof(current_layout));

    pid_t monitor_pid = -1;
    int monitor_fd = start_layout_monitor(&monitor_pid);
    char monitor_line[512];
    size_t monitor_line_len = 0;

    if (!foreground) {
        detach_stdio();
        notify_parent(&ready_write_fd, 0);
    }

    char s_t[9] = "";
    char current_s_t[9] = "";
    char final_str[24] = "";
    int force_redraw = 1;
    int mapped = 0;
    int pos_dirty = 0;
    int x11_fd = ConnectionNumber(d);

    while (g_running) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (e.type == MapNotify && e.xmap.window == w) {
                send_wm_state_add(d, root, w, atom_wm_state,
                                  atom_above, atom_sticky);
                send_wm_state_add(d, root, w, atom_wm_state,
                                  atom_skip_tb, atom_skip_pg);
                send_all_workspaces(d, root, w, atom_desktop);
                if (pos_restored) {
                    XMoveWindow(d, w, win_x, win_y);
                    pos_restored = 0;
                }
                XFlush(d);
                mapped = 1;
            } else if (e.type == ConfigureNotify && e.xconfigure.window == w) {
                while (XCheckTypedWindowEvent(d, w, ConfigureNotify, &e)) {
                    // Coalesce queued ConfigureNotify events
                }
                if (mapped) {
                    Window child = None;
                    int rx = 0, ry = 0;
                    if (XTranslateCoordinates(d, w, root, 0, 0, &rx, &ry, &child)) {
                        if (rx != win_x || ry != win_y) {
                            win_x = rx;
                            win_y = ry;
                            pos_dirty = 1;
                        }
                    }
                }
            } else if (e.type == ButtonPress && e.xbutton.button == Button3) {
                g_running = 0;
            } else if (e.type == ButtonPress && e.xbutton.button == Button1) {
                start_wm_move(d, root, w, atom_moveresize,
                              e.xbutton.x_root, e.xbutton.y_root);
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

        int timeout_ms = ms_until_next_minute();
        if (pos_dirty && timeout_ms > 500) {
            timeout_ms = 500;
        }

        int ret = poll(fds, nfds, timeout_ms);
        if (ret == 0 && pos_dirty) {
            save_window_position(win_x, win_y);
            pos_dirty = 0;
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

    stop_layout_monitor(&monitor_fd, &monitor_pid);
    XftDrawDestroy(draw);
    XftColorFree(d, visual, cmap, &col);
    XftFontClose(d, font);
    XDestroyWindow(d, w);
    XCloseDisplay(d);
    release_instance_lock(&lock_fd, pid_path);
    return 0;
}
