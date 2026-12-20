// Install dependencies (ALT Linux):
//   sudo apt-get install libX11-devel libXft-devel libXext-devel libXrender-devel
// Build:
//   gcc -Wall -Wextra -O2 xclock_tiny.c -o xclock_tiny $(pkg-config --cflags --libs x11 xft xext xrender) -lm

#define _DEFAULT_SOURCE

#include <X11/Xatom.h>
#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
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
#define XCLOCK_TINY_VERSION "v0.3.0"
#endif

#define DEFAULT_FONT_PATTERN \
    "Cascadia Code,Adwaita Mono,JetBrains Mono,Noto Sans Mono,DejaVu Sans Mono,Liberation Mono,monospace-18:bold"
#define DEFAULT_TEXT_COLOR "#ffffff"
#define DEFAULT_BG_COLOR "#000000"
#define DEFAULT_BG_OPACITY 0.80f

#define _NET_WM_STATE_ADD 1L
#define _NET_WM_MOVERESIZE_MOVE 8L
#define ALL_WORKSPACES 0xFFFFFFFFUL

typedef struct {
    unsigned long flags, functions, decorations;
    long input_mode;
    unsigned long status;
} PropMotifHints;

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

static int parse_hex_color(const char *hex, uint8_t *r, uint8_t *g, uint8_t *b) {
    if (!hex) {
        return 0;
    }
    if (hex[0] == '#') {
        hex++;
    }
    if (strlen(hex) != 6) {
        return 0;
    }
    for (int i = 0; i < 6; i++) {
        if (!isxdigit((unsigned char)hex[i])) {
            return 0;
        }
    }
    unsigned long val = strtoul(hex, NULL, 16);
    *r = (uint8_t)((val >> 16) & 0xffU);
    *g = (uint8_t)((val >> 8) & 0xffU);
    *b = (uint8_t)(val & 0xffU);
    return 1;
}

static Visual *find_argb_visual(Display *d, int screen, int *out_depth,
                                XRenderPictFormat **out_fmt) {
    XVisualInfo tpl;
    memset(&tpl, 0, sizeof(tpl));
    tpl.screen = screen;
    tpl.depth = 32;
    tpl.class = TrueColor;

    int nitems = 0;
    XVisualInfo *vlist = XGetVisualInfo(
        d, VisualScreenMask | VisualDepthMask | VisualClassMask, &tpl, &nitems);
    if (!vlist) {
        return NULL;
    }

    Visual *found = NULL;
    for (int i = 0; i < nitems; i++) {
        XRenderPictFormat *fmt = XRenderFindVisualFormat(d, vlist[i].visual);
        if (fmt && fmt->type == PictTypeDirect && fmt->direct.alphaMask != 0) {
            found = vlist[i].visual;
            *out_depth = vlist[i].depth;
            *out_fmt = fmt;
            break;
        }
    }

    XFree(vlist);
    return found;
}

static void compute_pill_metrics(Display *d, XftFont *font,
                                 const char *time_str,
                                 const char *layout_str,
                                 int show_layout,
                                 PillMetrics *m) {
    XGlyphInfo cap_ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)"00:00", 5, &cap_ext);
    int cap_h = (cap_ext.y > 0) ? cap_ext.y : font->ascent;
    if (cap_h < 8) {
        cap_h = 8;
    }

    XGlyphInfo x_ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)"xx", 2, &x_ext);
    int x_h = (x_ext.y > 0) ? x_ext.y : (cap_h * 3) / 4;

    int pad_y = (int)(cap_h * 0.50f + 0.5f);
    if (pad_y < font->descent + 2) {
        pad_y = font->descent + 2;
    }
    int pad_x = (int)(cap_h * 0.85f + 0.5f);
    if (pad_x < 8) {
        pad_x = 8;
    }

    int time_w = cap_ext.xOff;
    if (time_str && time_str[0] != '\0') {
        XGlyphInfo cur_t;
        XftTextExtentsUtf8(d, font, (const FcChar8 *)time_str,
                           (int)strlen(time_str), &cur_t);
        if (cur_t.xOff > time_w) {
            time_w = cur_t.xOff;
        }
    }

    int gap_w = 0;
    int layout_w = 0;
    if (show_layout) {
        XGlyphInfo sp_ext;
        XftTextExtentsUtf8(d, font, (const FcChar8 *)" ", 1, &sp_ext);
        gap_w = (sp_ext.xOff > 4) ? sp_ext.xOff : (cap_h / 2);

        layout_w = x_ext.xOff;
        if (layout_str && layout_str[0] != '\0') {
            XGlyphInfo cur_l;
            XftTextExtentsUtf8(d, font, (const FcChar8 *)layout_str,
                               (int)strlen(layout_str), &cur_l);
            if (cur_l.xOff > layout_w) {
                layout_w = cur_l.xOff;
            }
        }
    }

    m->cap_h = cap_h;
    m->x_h = x_h;
    m->pad_x = pad_x;
    m->pad_y = pad_y;
    m->time_w = time_w;
    m->gap_w = gap_w;
    m->layout_w = layout_w;
    m->width = 2 * pad_x + time_w + gap_w + layout_w;
    m->height = cap_h + 2 * pad_y;
}

static void render_pill_background(Display *d, Pixmap pix, GC gc, Visual *visual,
                                   int depth, const XRenderPictFormat *fmt,
                                   int width, int height,
                                   uint8_t bg_r, uint8_t bg_g, uint8_t bg_b,
                                   float bg_opacity) {
    if (depth != 32 || !fmt) {
        unsigned long pixel = ((unsigned long)bg_r << 16) |
                              ((unsigned long)bg_g << 8) |
                              (unsigned long)bg_b;
        XSetForeground(d, gc, pixel);
        XFillRectangle(d, pix, gc, 0, 0, (unsigned int)width, (unsigned int)height);
        return;
    }

    size_t buf_size = (size_t)width * (size_t)height * sizeof(uint32_t);
    char *raw = malloc(buf_size);
    if (!raw) {
        return;
    }
    uint32_t *pixels = (uint32_t *)raw;

    float radius = (float)height * 0.30f;
    if (radius < 4.0f) {
        radius = 4.0f;
    }
    if (radius > (float)height * 0.5f) {
        radius = (float)height * 0.5f;
    }
    if (radius > (float)width * 0.5f) {
        radius = (float)width * 0.5f;
    }

    float cx = (float)width * 0.5f;
    float cy = (float)height * 0.5f;
    float hx = cx - radius;
    float hy = cy - radius;

    for (int y = 0; y < height; y++) {
        float qy = fabsf(((float)y + 0.5f) - cy) - hy;
        float out_y = (qy > 0.0f) ? qy : 0.0f;

        for (int x = 0; x < width; x++) {
            float qx = fabsf(((float)x + 0.5f) - cx) - hx;
            float out_x = (qx > 0.0f) ? qx : 0.0f;
            float inside = (qx > qy) ? ((qx < 0.0f) ? qx : 0.0f)
                                     : ((qy < 0.0f) ? qy : 0.0f);
            float dist = sqrtf(out_x * out_x + out_y * out_y) + inside - radius;

            float cov = 0.5f - dist;
            if (cov <= 0.0f) {
                pixels[y * width + x] = 0U;
                continue;
            }
            if (cov > 1.0f) {
                cov = 1.0f;
            }

            float alpha = bg_opacity * cov;
            uint32_t a8 = (uint32_t)(alpha * 255.0f + 0.5f);
            uint32_t r8 = (uint32_t)((float)bg_r * alpha + 0.5f);
            uint32_t g8 = (uint32_t)((float)bg_g * alpha + 0.5f);
            uint32_t b8 = (uint32_t)((float)bg_b * alpha + 0.5f);

            pixels[y * width + x] =
                ((a8 & (uint32_t)fmt->direct.alphaMask) << fmt->direct.alpha) |
                ((r8 & (uint32_t)fmt->direct.redMask) << fmt->direct.red) |
                ((g8 & (uint32_t)fmt->direct.greenMask) << fmt->direct.green) |
                ((b8 & (uint32_t)fmt->direct.blueMask) << fmt->direct.blue);
        }
    }

    XImage *img = XCreateImage(d, visual, 32, ZPixmap, 0, raw,
                               (unsigned int)width, (unsigned int)height, 32,
                               width * (int)sizeof(uint32_t));
    if (img) {
        XPutImage(d, pix, gc, img, 0, 0, 0, 0,
                  (unsigned int)width, (unsigned int)height);
        XDestroyImage(img); // Frees raw buffer
    } else {
        free(raw);
    }
}

static void update_locked_size_hints(Display *d, Window w,
                                     int win_x, int win_y,
                                     int width, int height,
                                     int set_position) {
    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = PMinSize | PMaxSize;
    hints.min_width = hints.max_width = width;
    hints.min_height = hints.max_height = height;
    if (set_position) {
        hints.flags |= USPosition | PPosition;
        hints.x = win_x;
        hints.y = win_y;
    }
    XSetWMNormalHints(d, w, &hints);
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

    struct timespec req = {0, 10 * 1000 * 1000L};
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

    // Load font first so initial window dimensions match font & HiDPI metrics
    XftFont *font = XftFontOpenName(d, s, DEFAULT_FONT_PATTERN);
    if (!font) {
        font = XftFontOpenName(d, s, "monospace-18:bold");
    }
    if (!font) {
        fprintf(stderr, "xclock_tiny: failed to load Xft font\n");
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    PillMetrics metrics;
    compute_pill_metrics(d, font, NULL, NULL, 1, &metrics);

    int depth = DefaultDepth(d, s);
    XRenderPictFormat *pict_fmt = NULL;
    Visual *visual = find_argb_visual(d, s, &depth, &pict_fmt);
    int has_argb = (visual != NULL);
    Colormap cmap;
    int own_cmap = 0;

    if (has_argb) {
        cmap = XCreateColormap(d, root, visual, AllocNone);
        own_cmap = 1;
    } else {
        visual = DefaultVisual(d, s);
        cmap = DefaultColormap(d, s);
    }

    int win_x = 10, win_y = 10;
    int pos_restored = load_window_position(&win_x, &win_y);

    XSetWindowAttributes attrs;
    memset(&attrs, 0, sizeof(attrs));
    attrs.colormap = cmap;
    attrs.border_pixel = 0;
    attrs.background_pixel = has_argb ? 0UL : BlackPixel(d, s);

    Window w = XCreateWindow(
        d, root, win_x, win_y,
        (unsigned int)metrics.width, (unsigned int)metrics.height,
        0, depth, InputOutput, visual,
        CWColormap | CWBorderPixel | CWBackPixel, &attrs);

    update_locked_size_hints(d, w, win_x, win_y,
                             metrics.width, metrics.height, 1);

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

    unsigned long pid_val = (unsigned long)getpid();
    Atom atom_pid = XInternAtom(d, "_NET_WM_PID", False);
    XChangeProperty(d, w, atom_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    // Remove window decorations
    PropMotifHints motif_hints = {2, 0, 0, 0, 0};
    Atom atom_motif = XInternAtom(d, "_MOTIF_WM_HINTS", False);
    XChangeProperty(d, w, atom_motif, atom_motif, 32, PropModeReplace,
                    (unsigned char *)&motif_hints, 5);

    // Only use whole-window opacity fallback when 32-bit ARGB visual is absent
    if (!has_argb) {
        unsigned long opacity = (unsigned long)(DEFAULT_BG_OPACITY * (double)0xFFFFFFFFUL);
        Atom atom_opacity = XInternAtom(d, "_NET_WM_WINDOW_OPACITY", False);
        XChangeProperty(d, w, atom_opacity, XA_CARDINAL, 32, PropModeReplace,
                        (unsigned char *)&opacity, 1);
    }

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

    Atom wm_delete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, w, &wm_delete, 1);

    XStoreName(d, w, "TinyClock");
    long event_mask = ExposureMask | StructureNotifyMask;
    if (!click_through) {
        event_mask |= ButtonPressMask;
    }
    XSelectInput(d, w, event_mask);

    uint8_t fg_r = 255, fg_g = 255, fg_b = 255;
    parse_hex_color(DEFAULT_TEXT_COLOR, &fg_r, &fg_g, &fg_b);
    uint8_t bg_r = 0, bg_g = 0, bg_b = 0;
    parse_hex_color(DEFAULT_BG_COLOR, &bg_r, &bg_g, &bg_b);
    float bg_opacity = DEFAULT_BG_OPACITY;

    XRenderColor xrc = {
        .red = (unsigned short)(fg_r * 257U),
        .green = (unsigned short)(fg_g * 257U),
        .blue = (unsigned short)(fg_b * 257U),
        .alpha = 0xffffU
    };
    XftColor fg_col;
    if (!XftColorAllocValue(d, visual, cmap, &xrc, &fg_col)) {
        fprintf(stderr, "xclock_tiny: failed to allocate text color\n");
        XftFontClose(d, font);
        XDestroyWindow(d, w);
        if (own_cmap) {
            XFreeColormap(d, cmap);
        }
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    // Double-buffered offscreen pixmaps: bg_pixmap caches the smooth rounded pill,
    // back_pixmap composites crisp 100% opaque text without window flicker.
    Pixmap bg_pixmap = XCreatePixmap(
        d, w, (unsigned int)metrics.width, (unsigned int)metrics.height,
        (unsigned int)depth);
    Pixmap back_pixmap = XCreatePixmap(
        d, w, (unsigned int)metrics.width, (unsigned int)metrics.height,
        (unsigned int)depth);
    GC gc = XCreateGC(d, bg_pixmap, 0, NULL);

    render_pill_background(d, bg_pixmap, gc, visual, depth, pict_fmt,
                           metrics.width, metrics.height,
                           bg_r, bg_g, bg_b, bg_opacity);

    XftDraw *draw = XftDrawCreate(d, back_pixmap, visual, cmap);
    if (!draw) {
        fprintf(stderr, "xclock_tiny: failed to create XftDraw\n");
        XFreeGC(d, gc);
        XFreePixmap(d, back_pixmap);
        XFreePixmap(d, bg_pixmap);
        XftColorFree(d, visual, cmap, &fg_col);
        XftFontClose(d, font);
        XDestroyWindow(d, w);
        if (own_cmap) {
            XFreeColormap(d, cmap);
        }
        XCloseDisplay(d);
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    XMapWindow(d, w);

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
    int force_redraw = 1;
    int need_present = 0;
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
                need_present = 1;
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

            PillMetrics new_m;
            compute_pill_metrics(d, font, s_t, current_layout, 1, &new_m);
            if (new_m.width != metrics.width || new_m.height != metrics.height) {
                metrics = new_m;
                update_locked_size_hints(d, w, win_x, win_y,
                                         metrics.width, metrics.height, 0);
                XResizeWindow(d, w,
                              (unsigned int)metrics.width,
                              (unsigned int)metrics.height);
                if (click_through) {
                    XShapeCombineRectangles(d, w, ShapeInput, 0, 0, NULL, 0,
                                            ShapeSet, YXBanded);
                }

                XFreePixmap(d, bg_pixmap);
                XFreePixmap(d, back_pixmap);
                bg_pixmap = XCreatePixmap(
                    d, w, (unsigned int)metrics.width, (unsigned int)metrics.height,
                    (unsigned int)depth);
                back_pixmap = XCreatePixmap(
                    d, w, (unsigned int)metrics.width, (unsigned int)metrics.height,
                    (unsigned int)depth);
                render_pill_background(d, bg_pixmap, gc, visual, depth, pict_fmt,
                                       metrics.width, metrics.height,
                                       bg_r, bg_g, bg_b, bg_opacity);
                XftDrawChange(draw, back_pixmap);
            }

            XCopyArea(d, bg_pixmap, back_pixmap, gc, 0, 0,
                      (unsigned int)metrics.width, (unsigned int)metrics.height,
                      0, 0);

            int time_x = metrics.pad_x;
            int time_y = (metrics.height + metrics.cap_h) / 2;
            XftDrawStringUtf8(draw, &fg_col, font, time_x, time_y,
                              (const FcChar8 *)s_t, (int)strlen(s_t));

            if (current_layout[0] != '\0') {
                int lay_len = (int)strlen(current_layout);
                XGlyphInfo lay_ext;
                XftTextExtentsUtf8(d, font, (const FcChar8 *)current_layout,
                                   lay_len, &lay_ext);
                int slot_x = metrics.pad_x + metrics.time_w + metrics.gap_w;
                int lay_x = slot_x + (metrics.layout_w - (int)lay_ext.width) / 2 +
                            lay_ext.x;
                int lay_y = (metrics.height + metrics.x_h) / 2;
                XftDrawStringUtf8(draw, &fg_col, font, lay_x, lay_y,
                                  (const FcChar8 *)current_layout, lay_len);
            }

            need_present = 1;
        }

        if (need_present) {
            XCopyArea(d, back_pixmap, w, gc, 0, 0,
                      (unsigned int)metrics.width, (unsigned int)metrics.height,
                      0, 0);
            XFlush(d);
            need_present = 0;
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
    XFreeGC(d, gc);
    XFreePixmap(d, back_pixmap);
    XFreePixmap(d, bg_pixmap);
    XftColorFree(d, visual, cmap, &fg_col);
    XftFontClose(d, font);
    XDestroyWindow(d, w);
    if (own_cmap) {
        XFreeColormap(d, cmap);
    }
    XCloseDisplay(d);
    release_instance_lock(&lock_fd, pid_path);
    return 0;
}
