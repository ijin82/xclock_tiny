// Install dependencies (ALT Linux):
//   sudo apt-get install libX11-devel libXft-devel libXext-devel libXrender-devel fontconfig-devel
// Build:
//   gcc -Wall -Wextra -O2 xclock_tiny.c -o xclock_tiny $(pkg-config --cflags --libs x11 xft xext xrender fontconfig) -lm

#define _DEFAULT_SOURCE

#include <X11/Xatom.h>
#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <fontconfig/fontconfig.h>
#include <getopt.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef XCLOCK_TINY_VERSION
#define XCLOCK_TINY_VERSION "v0.4.0"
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

#define _NET_WM_STATE_ADD 1L
#define _NET_WM_MOVERESIZE_MOVE 8L
#define ALL_WORKSPACES 0xFFFFFFFFUL

#define MENU_W 168
#define MENU_H 84
#define MENU_PAD 6
#define MENU_ITEM_H 34
#define MENU_GAP 4

#define SETTINGS_W 430
#define SETTINGS_H 404
#define DROPDOWN_VISIBLE_ROWS 6
#define DROPDOWN_ROW_H 28

typedef struct {
    unsigned long flags, functions, decorations;
    long input_mode;
    unsigned long status;
} PropMotifHints;

typedef struct {
    char font_family[128];
    int font_size;
    int show_layout;
    char text_color[8];
    char bg_color[8];
    int opacity_pct;
} AppConfig;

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
    Window win;
    Pixmap pix;
    GC gc;
    XftDraw *draw;
    XftFont *font;
    XftColor col_text;
    int col_allocated;
    int hovered;
} ContextMenu;

typedef enum {
    FOCUS_NONE = 0,
    FOCUS_TEXT_HEX = 1,
    FOCUS_BG_HEX = 2
} HexFocusField;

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

    char **fonts;
    int font_count;
    int font_idx;
    int dropdown_open;
    int dropdown_scroll;
    int dropdown_hover;

    HexFocusField focus;
    char text_hex_buf[8];
    char bg_hex_buf[8];
    int hover_id;
} SettingsDialog;

static const char *const k_text_swatches[8] = {
    "#ffffff", "#d8dee9", "#ffd166", "#06d6a0",
    "#4cc9f0", "#ff6b6b", "#c77dff", "#111111"
};

static const char *const k_bg_swatches[8] = {
    "#000000", "#1e1e2e", "#242933", "#0f2942",
    "#1b3329", "#3b1c32", "#3d2b1f", "#f2f2f5"
};

static const char *const k_preferred_fonts[] = {
    "Cascadia Code",
    "Adwaita Mono",
    "JetBrains Mono",
    "Noto Sans Mono",
    "DejaVu Sans Mono",
    "Liberation Mono",
    "Source Code Pro",
    NULL
};

static volatile sig_atomic_t g_running = 1;

static void handle_signal(int sig) {
    (void)sig;
    g_running = 0;
}

static void print_usage(const char *prog) {
    printf("Usage: %s [OPTIONS]\n\n"
           "Options:\n"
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

// --- Color & Directory Helpers ----------------------------------------------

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

static void normalize_hex_color(const char *in, char out[8], const char *fallback) {
    uint8_t r = 0, g = 0, b = 0;
    if (!parse_hex_color(in, &r, &g, &b)) {
        parse_hex_color(fallback, &r, &g, &b);
    }
    snprintf(out, 8, "#%02x%02x%02x", r, g, b);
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

static int get_config_dir(char *buf, size_t len) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] != '\0') {
        int n = snprintf(buf, len, "%s/xclock-tiny", xdg);
        return (n > 0 && (size_t)n < len);
    }
    const char *home = getenv("HOME");
    if (home && home[0] != '\0') {
        int n = snprintf(buf, len, "%s/.config/xclock-tiny", home);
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

// --- Fontconfig Discovery & Configuration -----------------------------------

static int is_font_family_installed(const char *family) {
    if (!family || !family[0]) {
        return 0;
    }
    FcPattern *pat = FcPatternCreate();
    if (!pat) {
        return 0;
    }
    FcPatternAddString(pat, FC_FAMILY, (const FcChar8 *)family);
    FcPatternAddBool(pat, FC_SCALABLE, FcTrue);

    FcObjectSet *os = FcObjectSetBuild(FC_FAMILY, (char *)NULL);
    if (!os) {
        FcPatternDestroy(pat);
        return 0;
    }

    FcFontSet *fs = FcFontList(NULL, pat, os);
    int found = (fs && fs->nfont > 0);
    if (fs) {
        FcFontSetDestroy(fs);
    }
    FcObjectSetDestroy(os);
    FcPatternDestroy(pat);
    return found;
}

static void detect_default_font_family(char *out, size_t len) {
    for (int i = 0; k_preferred_fonts[i] != NULL; i++) {
        if (is_font_family_installed(k_preferred_fonts[i])) {
            snprintf(out, len, "%s", k_preferred_fonts[i]);
            return;
        }
    }
    snprintf(out, len, "monospace");
}

static int cmp_str_case(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcasecmp(sa, sb);
}

static char **list_system_fonts(int *out_count) {
    *out_count = 0;

    FcPattern *pat = FcPatternCreate();
    if (!pat) {
        return NULL;
    }
    FcPatternAddBool(pat, FC_SCALABLE, FcTrue);
    FcPatternAddBool(pat, FC_COLOR, FcFalse);

    FcObjectSet *os = FcObjectSetBuild(FC_FAMILY, (char *)NULL);
    if (!os) {
        FcPatternDestroy(pat);
        return NULL;
    }

    FcFontSet *fs = FcFontList(NULL, pat, os);
    FcObjectSetDestroy(os);
    FcPatternDestroy(pat);
    if (!fs) {
        return NULL;
    }

    size_t cap = (size_t)(fs->nfont > 16 ? fs->nfont : 16);
    char **list = malloc(cap * sizeof(char *));
    if (!list) {
        FcFontSetDestroy(fs);
        return NULL;
    }

    size_t count = 0;
    for (int i = 0; i < fs->nfont; i++) {
        FcChar8 *fam = NULL;
        if (FcPatternGetString(fs->fonts[i], FC_FAMILY, 0, &fam) == FcResultMatch &&
            fam && fam[0] != '\0') {
            const char *s = (const char *)fam;
            // Skip internal/symbol pseudo-families starting with '.'
            if (s[0] == '.') {
                continue;
            }
            if (count == cap) {
                cap *= 2;
                char **grown = realloc(list, cap * sizeof(char *));
                if (!grown) {
                    break;
                }
                list = grown;
            }
            char *copy = strdup(s);
            if (copy) {
                list[count++] = copy;
            }
        }
    }
    FcFontSetDestroy(fs);

    if (count == 0) {
        free(list);
        return NULL;
    }

    qsort(list, count, sizeof(char *), cmp_str_case);

    // Deduplicate case-insensitively in place
    size_t unique = 0;
    for (size_t i = 0; i < count; i++) {
        if (unique == 0 || strcasecmp(list[unique - 1], list[i]) != 0) {
            list[unique++] = list[i];
        } else {
            free(list[i]);
        }
    }

    *out_count = (int)unique;
    return list;
}

static void free_font_list(char ***list, int *count) {
    if (*list) {
        for (int i = 0; i < *count; i++) {
            free((*list)[i]);
        }
        free(*list);
        *list = NULL;
    }
    *count = 0;
}

static void set_default_config(AppConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    detect_default_font_family(cfg->font_family, sizeof(cfg->font_family));
    cfg->font_size = DEFAULT_FONT_SIZE;
    cfg->show_layout = DEFAULT_SHOW_LAYOUT;
    strcpy(cfg->text_color, DEFAULT_TEXT_COLOR);
    strcpy(cfg->bg_color, DEFAULT_BG_COLOR);
    cfg->opacity_pct = DEFAULT_BG_OPACITY_PCT;
}

static void trim_whitespace(char *s) {
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    char *start = s;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
}

static void load_config(AppConfig *cfg) {
    set_default_config(cfg);

    char dir[PATH_MAX];
    char path[PATH_MAX];
    if (!get_config_dir(dir, sizeof(dir))) {
        return;
    }
    int n = snprintf(path, sizeof(path), "%s/config", dir);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return;
    }

    FILE *fp = fopen(path, "r");
    if (!fp) {
        return;
    }

    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        trim_whitespace(line);
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }
        char *eq = strchr(line, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        char *key = line;
        char *val = eq + 1;
        trim_whitespace(key);
        trim_whitespace(val);

        if (strcmp(key, "font_family") == 0 && val[0] != '\0') {
            snprintf(cfg->font_family, sizeof(cfg->font_family), "%s", val);
        } else if (strcmp(key, "font_size") == 0) {
            int sz = atoi(val);
            if (sz >= MIN_FONT_SIZE && sz <= MAX_FONT_SIZE) {
                cfg->font_size = sz;
            }
        } else if (strcmp(key, "show_layout") == 0) {
            cfg->show_layout = (atoi(val) != 0 ||
                                strcasecmp(val, "true") == 0 ||
                                strcasecmp(val, "yes") == 0);
        } else if (strcmp(key, "text_color") == 0) {
            normalize_hex_color(val, cfg->text_color, DEFAULT_TEXT_COLOR);
        } else if (strcmp(key, "bg_color") == 0) {
            normalize_hex_color(val, cfg->bg_color, DEFAULT_BG_COLOR);
        } else if (strcmp(key, "opacity") == 0) {
            int op = atoi(val);
            if (op >= MIN_OPACITY_PCT && op <= MAX_OPACITY_PCT) {
                cfg->opacity_pct = op;
            }
        }
    }
    fclose(fp);
}

static void save_config(const AppConfig *cfg) {
    char dir[PATH_MAX];
    char path[PATH_MAX];
    char tmp_path[PATH_MAX];

    if (!get_config_dir(dir, sizeof(dir))) {
        return;
    }
    if (mkdir_p(dir) != 0) {
        return;
    }

    int n1 = snprintf(path, sizeof(path), "%s/config", dir);
    int n2 = snprintf(tmp_path, sizeof(tmp_path), "%s/config.tmp", dir);
    if (n1 <= 0 || (size_t)n1 >= sizeof(path) ||
        n2 <= 0 || (size_t)n2 >= sizeof(tmp_path)) {
        return;
    }

    FILE *fp = fopen(tmp_path, "w");
    if (!fp) {
        return;
    }
    int ok = fprintf(fp,
                     "font_family=%s\n"
                     "font_size=%d\n"
                     "show_layout=%d\n"
                     "text_color=%s\n"
                     "bg_color=%s\n"
                     "opacity=%d\n",
                     cfg->font_family,
                     cfg->font_size,
                     cfg->show_layout ? 1 : 0,
                     cfg->text_color,
                     cfg->bg_color,
                     cfg->opacity_pct) > 0;
    if (ok && fclose(fp) == 0) {
        rename(tmp_path, path);
    } else {
        fclose(fp);
        unlink(tmp_path);
    }
}

static XftFont *load_clock_font(Display *d, int screen,
                                const char *family, int size) {
    const char *fam = (family && family[0]) ? family : DEFAULT_FONT_FAMILY;
    XftFont *f = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, fam,
        FC_FAMILY, XftTypeString, "Cascadia Code",
        FC_FAMILY, XftTypeString, "Adwaita Mono",
        FC_FAMILY, XftTypeString, "DejaVu Sans Mono",
        FC_FAMILY, XftTypeString, "monospace",
        FC_SIZE, XftTypeDouble, (double)size,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_BOLD,
        NULL);
    if (!f) {
        f = XftFontOpen(
            d, screen,
            FC_FAMILY, XftTypeString, "monospace",
            FC_SIZE, XftTypeDouble, (double)size,
            FC_WEIGHT, XftTypeInteger, FC_WEIGHT_BOLD,
            NULL);
    }
    return f;
}

static int alloc_xft_hex_color(Display *d, Visual *visual, Colormap cmap,
                               const char *hex, XftColor *out) {
    uint8_t r = 255, g = 255, b = 255;
    parse_hex_color(hex, &r, &g, &b);
    XRenderColor xrc = {
        .red = (unsigned short)(r * 257U),
        .green = (unsigned short)(g * 257U),
        .blue = (unsigned short)(b * 257U),
        .alpha = 0xffffU
    };
    return XftColorAllocValue(d, visual, cmap, &xrc, out) ? 1 : 0;
}

// --- 2D Anti-Aliased SDF Rendering Helpers ----------------------------------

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

static float sdf_rounded_box(float px, float py,
                             float rx, float ry, float rw, float rh,
                             float radius) {
    float cx = rx + rw * 0.5f;
    float cy = ry + rh * 0.5f;
    float hx = rw * 0.5f - radius;
    float hy = rh * 0.5f - radius;
    float qx = fabsf(px - cx) - hx;
    float qy = fabsf(py - cy) - hy;
    float out_x = (qx > 0.0f) ? qx : 0.0f;
    float out_y = (qy > 0.0f) ? qy : 0.0f;
    float inside = (qx > qy) ? ((qx < 0.0f) ? qx : 0.0f)
                             : ((qy < 0.0f) ? qy : 0.0f);
    return sqrtf(out_x * out_x + out_y * out_y) + inside - radius;
}

// Blend an anti-aliased rounded rectangle (with optional 1px border) onto a 24-bit RGB canvas.
static void canvas_draw_rounded_rect(uint32_t *canvas, int cw, int ch,
                                     int rx, int ry, int rw, int rh,
                                     float radius, uint32_t fill_rgb,
                                     float fill_alpha,
                                     int has_border, uint32_t border_rgb) {
    if (rw <= 0 || rh <= 0) {
        return;
    }
    if (radius > (float)rh * 0.5f) {
        radius = (float)rh * 0.5f;
    }
    if (radius > (float)rw * 0.5f) {
        radius = (float)rw * 0.5f;
    }

    int x0 = (rx - 2 > 0) ? (rx - 2) : 0;
    int y0 = (ry - 2 > 0) ? (ry - 2) : 0;
    int x1 = (rx + rw + 2 < cw) ? (rx + rw + 2) : cw;
    int y1 = (ry + rh + 2 < ch) ? (ry + rh + 2) : ch;

    float fr = (float)((fill_rgb >> 16) & 0xffU);
    float fg = (float)((fill_rgb >> 8) & 0xffU);
    float fb = (float)(fill_rgb & 0xffU);

    float br = (float)((border_rgb >> 16) & 0xffU);
    float bg = (float)((border_rgb >> 8) & 0xffU);
    float bb = (float)(border_rgb & 0xffU);

    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            float d = sdf_rounded_box((float)x + 0.5f, (float)y + 0.5f,
                                      (float)rx, (float)ry,
                                      (float)rw, (float)rh, radius);
            float outer_cov = 0.5f - d;
            if (outer_cov <= 0.0f) {
                continue;
            }
            if (outer_cov > 1.0f) {
                outer_cov = 1.0f;
            }

            uint32_t dst = canvas[y * cw + x];
            float dr = (float)((dst >> 16) & 0xffU);
            float dg = (float)((dst >> 8) & 0xffU);
            float db = (float)(dst & 0xffU);

            float sr = fr, sg = fg, sb = fb;
            float sa = fill_alpha * outer_cov;

            if (has_border) {
                // Inner fill starts 1.2px inside the outer edge
                float inner_cov = 0.5f - (d + 1.25f);
                if (inner_cov < 0.0f) {
                    inner_cov = 0.0f;
                }
                if (inner_cov > 1.0f) {
                    inner_cov = 1.0f;
                }
                float border_mix = 1.0f - inner_cov;
                sr = fr * inner_cov + br * border_mix;
                sg = fg * inner_cov + bg * border_mix;
                sb = fb * inner_cov + bb * border_mix;
                sa = (fill_alpha * inner_cov + 1.0f * border_mix) * outer_cov;
            }

            float inv = 1.0f - sa;
            uint32_t nr = (uint32_t)(sr * sa + dr * inv + 0.5f);
            uint32_t ng = (uint32_t)(sg * sa + dg * inv + 0.5f);
            uint32_t nb = (uint32_t)(sb * sa + db * inv + 0.5f);
            if (nr > 255U) nr = 255U;
            if (ng > 255U) ng = 255U;
            if (nb > 255U) nb = 255U;
            canvas[y * cw + x] = (nr << 16) | (ng << 8) | nb;
        }
    }
}

static uint32_t pack_visual_rgb(const Visual *v, uint32_t rgb) {
    if (v->red_mask == 0xff0000UL &&
        v->green_mask == 0x00ff00UL &&
        v->blue_mask == 0x0000ffUL) {
        return rgb;
    }
    uint32_t r = (rgb >> 16) & 0xffU;
    uint32_t g = (rgb >> 8) & 0xffU;
    uint32_t b = rgb & 0xffU;

    int rs = 0, gs = 0, bs = 0;
    unsigned long m;
    for (m = v->red_mask; m && !(m & 1UL); m >>= 1) rs++;
    for (m = v->green_mask; m && !(m & 1UL); m >>= 1) gs++;
    for (m = v->blue_mask; m && !(m & 1UL); m >>= 1) bs++;

    return ((r << rs) & (uint32_t)v->red_mask) |
           ((g << gs) & (uint32_t)v->green_mask) |
           ((b << bs) & (uint32_t)v->blue_mask);
}

static void blit_rgb_canvas(Display *d, Pixmap pix, GC gc, Visual *visual,
                            int depth, const uint32_t *canvas, int w, int h) {
    size_t bytes = (size_t)w * (size_t)h * sizeof(uint32_t);
    char *raw = malloc(bytes);
    if (!raw) {
        return;
    }
    uint32_t *dst = (uint32_t *)raw;
    if (visual->red_mask == 0xff0000UL &&
        visual->green_mask == 0x00ff00UL &&
        visual->blue_mask == 0x0000ffUL) {
        memcpy(dst, canvas, bytes);
    } else {
        for (int i = 0; i < w * h; i++) {
            dst[i] = pack_visual_rgb(visual, canvas[i]);
        }
    }

    XImage *img = XCreateImage(d, visual, (unsigned int)depth, ZPixmap, 0, raw,
                               (unsigned int)w, (unsigned int)h, 32,
                               w * (int)sizeof(uint32_t));
    if (img) {
        XPutImage(d, pix, gc, img, 0, 0, 0, 0, (unsigned int)w, (unsigned int)h);
        XDestroyImage(img);
    } else {
        free(raw);
    }
}

static void compute_pill_metrics(Display *d, XftFont *font,
                                 const char *time_str,
                                 const char *layout_str,
                                 int show_layout,
                                 PillMetrics *m) {
    XGlyphInfo cap_ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)"00:00", 5, &cap_ext);
    int cap_h = (cap_ext.y > 0) ? cap_ext.y : font->ascent;
    if (cap_h < 6) {
        cap_h = 6;
    }

    XGlyphInfo x_ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)"xx", 2, &x_ext);
    int x_h = (x_ext.y > 0) ? x_ext.y : (cap_h * 3) / 4;

    int pad_y = (int)(cap_h * 0.50f + 0.5f);
    if (pad_y < font->descent + 2) {
        pad_y = font->descent + 2;
    }
    int pad_x = (int)(cap_h * 0.85f + 0.5f);
    if (pad_x < 6) {
        pad_x = 6;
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
        uint32_t rgb = ((uint32_t)bg_r << 16) | ((uint32_t)bg_g << 8) | bg_b;
        XSetForeground(d, gc, pack_visual_rgb(visual, rgb));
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

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float dist = sdf_rounded_box((float)x + 0.5f, (float)y + 0.5f,
                                         0.0f, 0.0f,
                                         (float)width, (float)height, radius);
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
        XDestroyImage(img);
    } else {
        free(raw);
    }
}

// --- Right-Click Context Menu -----------------------------------------------

static int menu_item_at(int x, int y) {
    if (x < MENU_PAD || x >= MENU_W - MENU_PAD) {
        return -1;
    }
    int y0 = MENU_PAD;
    if (y >= y0 && y < y0 + MENU_ITEM_H) {
        return 0;
    }
    int y1 = MENU_PAD + MENU_ITEM_H + MENU_GAP;
    if (y >= y1 && y < y1 + MENU_ITEM_H) {
        return 1;
    }
    return -1;
}

static void render_context_menu(Display *d, ContextMenu *m,
                                Visual *visual, int depth,
                                const XRenderPictFormat *fmt) {
    if (m->win == None) {
        return;
    }

    if (depth == 32 && fmt) {
        size_t buf_size = (size_t)MENU_W * (size_t)MENU_H * sizeof(uint32_t);
        char *raw = malloc(buf_size);
        if (raw) {
            uint32_t *pixels = (uint32_t *)raw;
            for (int y = 0; y < MENU_H; y++) {
                for (int x = 0; x < MENU_W; x++) {
                    float px = (float)x + 0.5f;
                    float py = (float)y + 0.5f;
                    float d_card = sdf_rounded_box(px, py, 0.0f, 0.0f,
                                                   (float)MENU_W, (float)MENU_H,
                                                   11.0f);
                    float cov = 0.5f - d_card;
                    if (cov <= 0.0f) {
                        pixels[y * MENU_W + x] = 0U;
                        continue;
                    }
                    if (cov > 1.0f) cov = 1.0f;

                    float inner = 0.5f - (d_card + 1.2f);
                    if (inner < 0.0f) inner = 0.0f;
                    if (inner > 1.0f) inner = 1.0f;
                    float bmix = 1.0f - inner;

                    // Dark GNOME popover card (#26262a) with subtle border (#484850)
                    float cr = 38.0f * inner + 72.0f * bmix;
                    float cg = 38.0f * inner + 72.0f * bmix;
                    float cb = 42.0f * inner + 80.0f * bmix;
                    float ca = 0.96f * cov;

                    if (m->hovered == 0 || m->hovered == 1) {
                        float iy = (float)(MENU_PAD +
                                           m->hovered * (MENU_ITEM_H + MENU_GAP));
                        float d_item = sdf_rounded_box(
                            px, py, (float)MENU_PAD, iy,
                            (float)(MENU_W - 2 * MENU_PAD),
                            (float)MENU_ITEM_H, 7.0f);
                        float icov = 0.5f - d_item;
                        if (icov > 0.0f) {
                            if (icov > 1.0f) icov = 1.0f;
                            // GNOME accent blue (#3584e4)
                            cr = cr * (1.0f - icov) + 53.0f * icov;
                            cg = cg * (1.0f - icov) + 132.0f * icov;
                            cb = cb * (1.0f - icov) + 228.0f * icov;
                            ca = cov;
                        }
                    }

                    uint32_t a8 = (uint32_t)(ca * 255.0f + 0.5f);
                    uint32_t r8 = (uint32_t)(cr * ca + 0.5f);
                    uint32_t g8 = (uint32_t)(cg * ca + 0.5f);
                    uint32_t b8 = (uint32_t)(cb * ca + 0.5f);
                    if (a8 > 255U) a8 = 255U;
                    if (r8 > 255U) r8 = 255U;
                    if (g8 > 255U) g8 = 255U;
                    if (b8 > 255U) b8 = 255U;

                    pixels[y * MENU_W + x] =
                        ((a8 & (uint32_t)fmt->direct.alphaMask) << fmt->direct.alpha) |
                        ((r8 & (uint32_t)fmt->direct.redMask) << fmt->direct.red) |
                        ((g8 & (uint32_t)fmt->direct.greenMask) << fmt->direct.green) |
                        ((b8 & (uint32_t)fmt->direct.blueMask) << fmt->direct.blue);
                }
            }
            XImage *img = XCreateImage(d, visual, 32, ZPixmap, 0, raw,
                                       MENU_W, MENU_H, 32,
                                       MENU_W * (int)sizeof(uint32_t));
            if (img) {
                XPutImage(d, m->pix, m->gc, img, 0, 0, 0, 0, MENU_W, MENU_H);
                XDestroyImage(img);
            } else {
                free(raw);
            }
        }
    } else {
        XSetForeground(d, m->gc, pack_visual_rgb(visual, 0x26262aU));
        XFillRectangle(d, m->pix, m->gc, 0, 0, MENU_W, MENU_H);
        if (m->hovered == 0 || m->hovered == 1) {
            int iy = MENU_PAD + m->hovered * (MENU_ITEM_H + MENU_GAP);
            XSetForeground(d, m->gc, pack_visual_rgb(visual, 0x3584e4U));
            XFillRectangle(d, m->pix, m->gc, MENU_PAD, iy,
                           MENU_W - 2 * MENU_PAD, MENU_ITEM_H);
        }
    }

    const char *labels[2] = {"Settings...", "Quit"};
    for (int i = 0; i < 2; i++) {
        int iy = MENU_PAD + i * (MENU_ITEM_H + MENU_GAP);
        XGlyphInfo ext;
        XftTextExtentsUtf8(d, m->font, (const FcChar8 *)labels[i],
                           (int)strlen(labels[i]), &ext);
        int tx = MENU_PAD + 12;
        int ty = iy + (MENU_ITEM_H + m->font->ascent - m->font->descent) / 2;
        XftDrawStringUtf8(m->draw, &m->col_text, m->font, tx, ty,
                          (const FcChar8 *)labels[i], (int)strlen(labels[i]));
    }

    XCopyArea(d, m->pix, m->win, m->gc, 0, 0, MENU_W, MENU_H, 0, 0);
    XFlush(d);
}

static void close_context_menu(Display *d, ContextMenu *m,
                               Visual *visual, Colormap cmap) {
    if (m->win == None) {
        return;
    }
    XUngrabPointer(d, CurrentTime);
    XUngrabKeyboard(d, CurrentTime);
    if (m->draw) {
        XftDrawDestroy(m->draw);
        m->draw = NULL;
    }
    if (m->col_allocated) {
        XftColorFree(d, visual, cmap, &m->col_text);
        m->col_allocated = 0;
    }
    if (m->font) {
        XftFontClose(d, m->font);
        m->font = NULL;
    }
    if (m->gc) {
        XFreeGC(d, m->gc);
        m->gc = NULL;
    }
    if (m->pix != None) {
        XFreePixmap(d, m->pix);
        m->pix = None;
    }
    XDestroyWindow(d, m->win);
    m->win = None;
    m->hovered = -1;
    XFlush(d);
}

static void open_context_menu(Display *d, int screen, Window root,
                              ContextMenu *m,
                              Visual *visual, Colormap cmap,
                              int depth, const XRenderPictFormat *fmt,
                              int clock_x, int clock_y, int clock_h) {
    close_context_menu(d, m, visual, cmap);
    XUngrabPointer(d, CurrentTime);

    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);
    int mx = clock_x;
    int my = clock_y + clock_h + 6;
    if (my + MENU_H > sh - 8) {
        my = clock_y - MENU_H - 6;
    }
    if (mx + MENU_W > sw - 8) {
        mx = sw - MENU_W - 8;
    }
    if (mx < 8) mx = 8;
    if (my < 8) my = 8;

    XSetWindowAttributes attrs;
    memset(&attrs, 0, sizeof(attrs));
    attrs.override_redirect = True;
    attrs.colormap = cmap;
    attrs.border_pixel = 0;
    attrs.background_pixel = 0;
    attrs.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask |
                       PointerMotionMask | LeaveWindowMask | KeyPressMask;

    m->win = XCreateWindow(
        d, root, mx, my, MENU_W, MENU_H, 0, depth, InputOutput, visual,
        CWOverrideRedirect | CWColormap | CWBorderPixel | CWBackPixel | CWEventMask,
        &attrs);

    Atom atom_wtype = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    Atom atom_popup = XInternAtom(d, "_NET_WM_WINDOW_TYPE_POPUP_MENU", False);
    XChangeProperty(d, m->win, atom_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&atom_popup, 1);

    m->pix = XCreatePixmap(d, m->win, MENU_W, MENU_H, (unsigned int)depth);
    m->gc = XCreateGC(d, m->pix, 0, NULL);
    m->font = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 11.0,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_MEDIUM,
        NULL);
    if (!m->font) {
        m->font = XftFontOpenName(d, screen, "sans-11");
    }
    m->col_allocated = alloc_xft_hex_color(d, visual, cmap, "#f4f4f6", &m->col_text);
    m->draw = XftDrawCreate(d, m->pix, visual, cmap);
    m->hovered = -1;

    if (!m->font || !m->draw || !m->col_allocated) {
        close_context_menu(d, m, visual, cmap);
        return;
    }

    XMapRaised(d, m->win);
    render_context_menu(d, m, visual, depth, fmt);

    XGrabPointer(d, m->win, False,
                 ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                 GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
    XGrabKeyboard(d, m->win, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    XFlush(d);
}

// --- Settings Dialog UI -----------------------------------------------------

enum {
    HIT_NONE = 0,
    HIT_FONT_PREV,
    HIT_FONT_BOX,
    HIT_FONT_NEXT,
    HIT_SIZE_DEC,
    HIT_SIZE_INC,
    HIT_LAYOUT_TOGGLE,
    HIT_TEXT_HEX,
    HIT_BG_HEX,
    HIT_OPACITY_DEC,
    HIT_OPACITY_INC,
    HIT_RESET_BTN,
    HIT_CLOSE_BTN,
    HIT_TEXT_SWATCH_BASE = 100,
    HIT_BG_SWATCH_BASE = 200
};

static int point_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    return (px >= rx && px < rx + rw && py >= ry && py < ry + rh);
}

static int settings_hit_test(const SettingsDialog *sd, int x, int y) {
    if (sd->dropdown_open) {
        return HIT_NONE;
    }
    if (point_in_rect(x, y, 155, 20, 32, 32)) return HIT_FONT_PREV;
    if (point_in_rect(x, y, 191, 20, 183, 32)) return HIT_FONT_BOX;
    if (point_in_rect(x, y, 378, 20, 32, 32)) return HIT_FONT_NEXT;

    if (point_in_rect(x, y, 276, 68, 34, 32)) return HIT_SIZE_DEC;
    if (point_in_rect(x, y, 376, 68, 34, 32)) return HIT_SIZE_INC;

    if (point_in_rect(x, y, 352, 118, 58, 30)) return HIT_LAYOUT_TOGGLE;

    if (point_in_rect(x, y, 308, 166, 102, 30)) return HIT_TEXT_HEX;
    for (int i = 0; i < 8; i++) {
        if (point_in_rect(x, y, 155 + i * 32, 202, 26, 22)) {
            return HIT_TEXT_SWATCH_BASE + i;
        }
    }

    if (point_in_rect(x, y, 308, 240, 102, 30)) return HIT_BG_HEX;
    for (int i = 0; i < 8; i++) {
        if (point_in_rect(x, y, 155 + i * 32, 276, 26, 22)) {
            return HIT_BG_SWATCH_BASE + i;
        }
    }

    if (point_in_rect(x, y, 276, 314, 34, 30)) return HIT_OPACITY_DEC;
    if (point_in_rect(x, y, 376, 314, 34, 30)) return HIT_OPACITY_INC;

    if (point_in_rect(x, y, 20, 358, 148, 32)) return HIT_RESET_BTN;
    if (point_in_rect(x, y, 316, 358, 94, 32)) return HIT_CLOSE_BTN;

    return HIT_NONE;
}

static void draw_centered_text(Display *d, XftDraw *draw, XftColor *col,
                               XftFont *font, int rx, int ry, int rw, int rh,
                               const char *str) {
    int len = (int)strlen(str);
    XGlyphInfo ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)str, len, &ext);
    int tx = rx + (rw - ext.xOff) / 2;
    int ty = ry + (rh + font->ascent - font->descent) / 2;
    XftDrawStringUtf8(draw, col, font, tx, ty, (const FcChar8 *)str, len);
}

static void draw_truncated_text(Display *d, XftDraw *draw, XftColor *col,
                                XftFont *font, int tx, int ry, int max_w, int rh,
                                const char *str) {
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", str);
    int len = (int)strlen(buf);
    XGlyphInfo ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)buf, len, &ext);

    if (ext.xOff > max_w && len > 4) {
        while (len > 1) {
            len--;
            buf[len] = '\0';
            char ellip[136];
            snprintf(ellip, sizeof(ellip), "%s...", buf);
            XftTextExtentsUtf8(d, font, (const FcChar8 *)ellip,
                               (int)strlen(ellip), &ext);
            if (ext.xOff <= max_w) {
                snprintf(buf, sizeof(buf), "%s", ellip);
                break;
            }
        }
    }

    int ty = ry + (rh + font->ascent - font->descent) / 2;
    XftDrawStringUtf8(draw, col, font, tx, ty,
                      (const FcChar8 *)buf, (int)strlen(buf));
}

static uint32_t hex_to_rgb_u32(const char *hex) {
    uint8_t r = 0, g = 0, b = 0;
    parse_hex_color(hex, &r, &g, &b);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static void sync_settings_font_index(SettingsDialog *sd, const AppConfig *cfg) {
    sd->font_idx = -1;
    for (int i = 0; i < sd->font_count; i++) {
        if (strcasecmp(sd->fonts[i], cfg->font_family) == 0) {
            sd->font_idx = i;
            break;
        }
    }
}

static void render_settings_dialog(Display *d, SettingsDialog *sd,
                                   const AppConfig *cfg) {
    if (sd->win == None || !sd->canvas) {
        return;
    }

    // Window background (#222226)
    for (int i = 0; i < SETTINGS_W * SETTINGS_H; i++) {
        sd->canvas[i] = 0x222226U;
    }

    const uint32_t btn_bg = 0x323238U;
    const uint32_t btn_hover = 0x42424aU;
    const uint32_t btn_border = 0x484852U;
    const uint32_t accent = 0x3584e4U;

    // Row 1: Font Family
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             155, 20, 32, 32, 7.0f,
                             sd->hover_id == HIT_FONT_PREV ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             191, 20, 183, 32, 7.0f,
                             sd->hover_id == HIT_FONT_BOX ? btn_hover : btn_bg,
                             1.0f, 1, sd->dropdown_open ? accent : btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             378, 20, 32, 32, 7.0f,
                             sd->hover_id == HIT_FONT_NEXT ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Row 2: Font Size
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             276, 68, 34, 32, 7.0f,
                             sd->hover_id == HIT_SIZE_DEC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             314, 68, 58, 32, 7.0f, 0x2a2a2fU, 1.0f, 1, 0x3b3b42U);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             376, 68, 34, 32, 7.0f,
                             sd->hover_id == HIT_SIZE_INC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Row 3: Show Keyboard Layout toggle switch
    uint32_t sw_col = cfg->show_layout ? accent : 0x45454eU;
    if (sd->hover_id == HIT_LAYOUT_TOGGLE && !cfg->show_layout) {
        sw_col = 0x52525cU;
    }
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             352, 118, 58, 30, 15.0f, sw_col, 1.0f, 0, 0);
    int knob_x = cfg->show_layout ? (352 + 58 - 24 - 3) : (352 + 3);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             knob_x, 121, 24, 24, 12.0f, 0xffffffU, 1.0f, 0, 0);

    // Row 4: Text Color hex box & swatches
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             308, 166, 102, 30, 7.0f, 0x2a2a2fU, 1.0f, 1,
                             sd->focus == FOCUS_TEXT_HEX ? accent : btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             315, 173, 16, 16, 5.0f,
                             hex_to_rgb_u32(cfg->text_color), 1.0f, 1, 0x606068U);
    for (int i = 0; i < 8; i++) {
        int sx = 155 + i * 32;
        int selected = (strcasecmp(cfg->text_color, k_text_swatches[i]) == 0);
        int hovered = (sd->hover_id == HIT_TEXT_SWATCH_BASE + i);
        if (selected || hovered) {
            canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                     sx - 2, 200, 30, 26, 7.0f,
                                     selected ? accent : 0x686872U, 1.0f, 0, 0);
        }
        canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                 sx, 202, 26, 22, 5.0f,
                                 hex_to_rgb_u32(k_text_swatches[i]),
                                 1.0f, 1, 0x484850U);
    }

    // Row 5: Background Color hex box & swatches
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             308, 240, 102, 30, 7.0f, 0x2a2a2fU, 1.0f, 1,
                             sd->focus == FOCUS_BG_HEX ? accent : btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             315, 247, 16, 16, 5.0f,
                             hex_to_rgb_u32(cfg->bg_color), 1.0f, 1, 0x606068U);
    for (int i = 0; i < 8; i++) {
        int sx = 155 + i * 32;
        int selected = (strcasecmp(cfg->bg_color, k_bg_swatches[i]) == 0);
        int hovered = (sd->hover_id == HIT_BG_SWATCH_BASE + i);
        if (selected || hovered) {
            canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                     sx - 2, 274, 30, 26, 7.0f,
                                     selected ? accent : 0x686872U, 1.0f, 0, 0);
        }
        canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                 sx, 276, 26, 22, 5.0f,
                                 hex_to_rgb_u32(k_bg_swatches[i]),
                                 1.0f, 1, 0x484850U);
    }

    // Row 6: Background Opacity
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             276, 314, 34, 30, 7.0f,
                             sd->hover_id == HIT_OPACITY_DEC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             314, 314, 58, 30, 7.0f, 0x2a2a2fU, 1.0f, 1, 0x3b3b42U);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             376, 314, 34, 30, 7.0f,
                             sd->hover_id == HIT_OPACITY_INC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Bottom buttons: Reset to Defaults & Close
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             20, 358, 148, 32, 7.0f,
                             sd->hover_id == HIT_RESET_BTN ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             316, 358, 94, 32, 7.0f,
                             sd->hover_id == HIT_CLOSE_BTN ? 0x4892eeU : accent,
                             1.0f, 0, 0);

    // Upload base UI canvas before drawing base Xft text
    if (!sd->dropdown_open) {
        blit_rgb_canvas(d, sd->pix, sd->gc, sd->visual, sd->depth,
                        sd->canvas, SETTINGS_W, SETTINGS_H);
    } else {
        // Draw dropdown card onto canvas as well so dropdown sits cleanly on top
        int dd_h = DROPDOWN_VISIBLE_ROWS * DROPDOWN_ROW_H + 8;
        canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                 155, 55, 255, dd_h, 9.0f,
                                 0x2a2a30U, 0.98f, 1, accent);
        for (int r = 0; r < DROPDOWN_VISIBLE_ROWS; r++) {
            int idx = sd->dropdown_scroll + r;
            if (idx >= sd->font_count) {
                break;
            }
            int ry = 59 + r * DROPDOWN_ROW_H;
            if (idx == sd->font_idx || r == sd->dropdown_hover) {
                uint32_t hl = (r == sd->dropdown_hover) ? accent : 0x3a3a44U;
                canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                         159, ry, 238, DROPDOWN_ROW_H - 2,
                                         6.0f, hl, 1.0f, 0, 0);
            }
        }
        // Scrollbar thumb
        if (sd->font_count > DROPDOWN_VISIBLE_ROWS) {
            int track_h = dd_h - 12;
            int thumb_h = (track_h * DROPDOWN_VISIBLE_ROWS) / sd->font_count;
            if (thumb_h < 18) thumb_h = 18;
            int max_scroll = sd->font_count - DROPDOWN_VISIBLE_ROWS;
            int thumb_y = 61 + ((track_h - thumb_h) * sd->dropdown_scroll) / max_scroll;
            canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                     401, thumb_y, 5, thumb_h, 2.5f,
                                     0x70707cU, 1.0f, 0, 0);
        }
        blit_rgb_canvas(d, sd->pix, sd->gc, sd->visual, sd->depth,
                        sd->canvas, SETTINGS_W, SETTINGS_H);
    }

    // Left column labels
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 20, 130, 32, "Font Family");
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 68, 130, 32, "Font Size");
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 118, 200, 30, "Keyboard Layout");
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 166, 130, 30, "Text Color");
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 240, 130, 30, "Background");
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 314, 130, 30, "Opacity");

    // Row 1 controls text
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       155, 20, 32, 32, "<");
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_ui,
                        200, 20, 166, 32, cfg->font_family);
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       378, 20, 32, 32, ">");

    // Bottom buttons text
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_ui,
                       20, 358, 148, 32, "Reset Defaults");
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       316, 358, 94, 32, "Close");

    if (!sd->dropdown_open) {
        // Row 2: Font size value
        char size_str[16];
        snprintf(size_str, sizeof(size_str), "%d", cfg->font_size);
        draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                           276, 68, 34, 32, "-");
        draw_centered_text(d, sd->draw, &sd->col_text, sd->font_ui,
                           314, 68, 58, 32, size_str);
        draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                           376, 68, 34, 32, "+");

        // Row 3: On/Off caption next to switch
        draw_truncated_text(d, sd->draw, &sd->col_muted, sd->font_ui,
                            314, 118, 34, 30, cfg->show_layout ? "On" : "Off");

        // Row 4 & 5: Hex strings
        char th_disp[12], bh_disp[12];
        snprintf(th_disp, sizeof(th_disp), "%s%s",
                 sd->text_hex_buf, sd->focus == FOCUS_TEXT_HEX ? "|" : "");
        snprintf(bh_disp, sizeof(bh_disp), "%s%s",
                 sd->bg_hex_buf, sd->focus == FOCUS_BG_HEX ? "|" : "");
        draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_mono,
                            337, 166, 70, 30, th_disp);
        draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_mono,
                            337, 240, 70, 30, bh_disp);
    } else {
        // Draw visible rows of the font dropdown
        for (int r = 0; r < DROPDOWN_VISIBLE_ROWS; r++) {
            int idx = sd->dropdown_scroll + r;
            if (idx >= sd->font_count) {
                break;
            }
            int ry = 59 + r * DROPDOWN_ROW_H;
            draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_ui,
                                168, ry, 224, DROPDOWN_ROW_H - 2,
                                sd->fonts[idx]);
        }
    }

    // Row 6: Opacity controls (always visible below dropdown)
    char op_str[16];
    snprintf(op_str, sizeof(op_str), "%d%%", cfg->opacity_pct);
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       276, 314, 34, 30, "-");
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_ui,
                       314, 314, 58, 30, op_str);
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       376, 314, 34, 30, "+");

    XCopyArea(d, sd->pix, sd->win, sd->gc, 0, 0, SETTINGS_W, SETTINGS_H, 0, 0);
    XFlush(d);
}

static void close_settings_dialog(Display *d, SettingsDialog *sd) {
    if (sd->win == None) {
        return;
    }
    if (sd->draw) {
        XftDrawDestroy(sd->draw);
        sd->draw = NULL;
    }
    if (sd->colors_allocated) {
        XftColorFree(d, sd->visual, sd->cmap, &sd->col_text);
        XftColorFree(d, sd->visual, sd->cmap, &sd->col_muted);
        sd->colors_allocated = 0;
    }
    if (sd->font_ui) {
        XftFontClose(d, sd->font_ui);
        sd->font_ui = NULL;
    }
    if (sd->font_bold) {
        XftFontClose(d, sd->font_bold);
        sd->font_bold = NULL;
    }
    if (sd->font_mono) {
        XftFontClose(d, sd->font_mono);
        sd->font_mono = NULL;
    }
    if (sd->gc) {
        XFreeGC(d, sd->gc);
        sd->gc = NULL;
    }
    if (sd->pix != None) {
        XFreePixmap(d, sd->pix);
        sd->pix = None;
    }
    free(sd->canvas);
    sd->canvas = NULL;
    free_font_list(&sd->fonts, &sd->font_count);

    XDestroyWindow(d, sd->win);
    sd->win = None;
    sd->dropdown_open = 0;
    sd->focus = FOCUS_NONE;
    sd->hover_id = HIT_NONE;
    XFlush(d);
}

static void open_settings_dialog(Display *d, int screen, Window root,
                                 SettingsDialog *sd, Atom wm_delete,
                                 const AppConfig *cfg) {
    if (sd->win != None) {
        XMapRaised(d, sd->win);
        XFlush(d);
        return;
    }

    memset(sd, 0, sizeof(*sd));
    sd->visual = DefaultVisual(d, screen);
    sd->cmap = DefaultColormap(d, screen);
    sd->depth = DefaultDepth(d, screen);
    sd->dropdown_hover = -1;

    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);
    int wx = (sw - SETTINGS_W) / 2;
    int wy = (sh - SETTINGS_H) / 2;
    if (wx < 20) wx = 20;
    if (wy < 40) wy = 40;

    sd->win = XCreateSimpleWindow(d, root, wx, wy, SETTINGS_W, SETTINGS_H,
                                  0, 0, 0x222226UL);

    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = PMinSize | PMaxSize;
    hints.min_width = hints.max_width = SETTINGS_W;
    hints.min_height = hints.max_height = SETTINGS_H;
    XSetWMNormalHints(d, sd->win, &hints);

    XClassHint *ch = XAllocClassHint();
    if (ch) {
        ch->res_name = "xclocktiny";
        ch->res_class = "XClockTiny";
        XSetClassHint(d, sd->win, ch);
        XFree(ch);
    }

    Atom atom_wtype = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    Atom atom_dialog = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DIALOG", False);
    XChangeProperty(d, sd->win, atom_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&atom_dialog, 1);

    unsigned long pid_val = (unsigned long)getpid();
    Atom atom_pid = XInternAtom(d, "_NET_WM_PID", False);
    XChangeProperty(d, sd->win, atom_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    XSetWMProtocols(d, sd->win, &wm_delete, 1);
    XStoreName(d, sd->win, "XClock Tiny - Settings");
    Atom net_wm_name = XInternAtom(d, "_NET_WM_NAME", False);
    Atom utf8_str = XInternAtom(d, "UTF8_STRING", False);
    const char *title = "XClock Tiny — Settings";
    XChangeProperty(d, sd->win, net_wm_name, utf8_str, 8, PropModeReplace,
                    (const unsigned char *)title, (int)strlen(title));

    XSelectInput(d, sd->win,
                 ExposureMask | ButtonPressMask | PointerMotionMask | KeyPressMask);

    sd->pix = XCreatePixmap(d, sd->win, SETTINGS_W, SETTINGS_H,
                            (unsigned int)sd->depth);
    sd->gc = XCreateGC(d, sd->pix, 0, NULL);
    sd->canvas = malloc((size_t)SETTINGS_W * (size_t)SETTINGS_H * sizeof(uint32_t));
    sd->draw = XftDrawCreate(d, sd->pix, sd->visual, sd->cmap);

    sd->font_ui = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);
    sd->font_bold = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_BOLD,
        NULL);
    sd->font_mono = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Mono",
        FC_FAMILY, XftTypeString, "Cascadia Code",
        FC_FAMILY, XftTypeString, "DejaVu Sans Mono",
        FC_FAMILY, XftTypeString, "monospace",
        FC_SIZE, XftTypeDouble, 10.0,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);

    int c1 = alloc_xft_hex_color(d, sd->visual, sd->cmap, "#f2f2f5", &sd->col_text);
    int c2 = alloc_xft_hex_color(d, sd->visual, sd->cmap, "#a6a6b0", &sd->col_muted);
    sd->colors_allocated = (c1 && c2);

    if (!sd->canvas || !sd->draw || !sd->font_ui || !sd->font_bold ||
        !sd->font_mono || !sd->colors_allocated) {
        if (c1 && !c2) {
            XftColorFree(d, sd->visual, sd->cmap, &sd->col_text);
        } else if (!c1 && c2) {
            XftColorFree(d, sd->visual, sd->cmap, &sd->col_muted);
        }
        close_settings_dialog(d, sd);
        return;
    }

    sd->fonts = list_system_fonts(&sd->font_count);
    sync_settings_font_index(sd, cfg);
    strcpy(sd->text_hex_buf, cfg->text_color);
    strcpy(sd->bg_hex_buf, cfg->bg_color);

    XMapRaised(d, sd->win);
    render_settings_dialog(d, sd, cfg);
}

// --- Window Hints, Instance Lock & State Persistence ------------------------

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

// --- EWMH & Keyboard Layout Helpers -----------------------------------------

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

// --- Live Clock Appearance Rebuild Helper -----------------------------------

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

static void refresh_clock_appearance(ClockSurface *cs, const AppConfig *cfg,
                                     int win_x, int win_y,
                                     const char *time_str,
                                     const char *layout_str,
                                     int reload_font, int reload_colors) {
    if (reload_font) {
        XftFont *nf = load_clock_font(cs->d, cs->screen,
                                      cfg->font_family, cfg->font_size);
        if (nf) {
            if (cs->font) {
                XftFontClose(cs->d, cs->font);
            }
            cs->font = nf;
        }
    }

    if (reload_colors) {
        XftColor ncol;
        if (alloc_xft_hex_color(cs->d, cs->visual, cs->cmap,
                                cfg->text_color, &ncol)) {
            XftColorFree(cs->d, cs->visual, cs->cmap, &cs->fg_col);
            cs->fg_col = ncol;
        }
        if (!cs->has_argb) {
            double frac = (double)cfg->opacity_pct / 100.0;
            unsigned long opacity = (unsigned long)(frac * (double)0xFFFFFFFFUL);
            Atom atom_opacity = XInternAtom(cs->d, "_NET_WM_WINDOW_OPACITY", False);
            XChangeProperty(cs->d, cs->w, atom_opacity, XA_CARDINAL, 32,
                            PropModeReplace, (unsigned char *)&opacity, 1);
        }
    }

    PillMetrics new_m;
    compute_pill_metrics(cs->d, cs->font, time_str, layout_str,
                         cfg->show_layout, &new_m);

    int resized = (new_m.width != cs->metrics.width ||
                   new_m.height != cs->metrics.height);
    cs->metrics = new_m;

    if (resized) {
        update_locked_size_hints(cs->d, cs->w, win_x, win_y,
                                 cs->metrics.width, cs->metrics.height, 0);
        XResizeWindow(cs->d, cs->w,
                      (unsigned int)cs->metrics.width,
                      (unsigned int)cs->metrics.height);
        if (cs->click_through) {
            XShapeCombineRectangles(cs->d, cs->w, ShapeInput, 0, 0, NULL, 0,
                                    ShapeSet, YXBanded);
        }
        XFreePixmap(cs->d, cs->bg_pixmap);
        XFreePixmap(cs->d, cs->back_pixmap);
        cs->bg_pixmap = XCreatePixmap(
            cs->d, cs->w,
            (unsigned int)cs->metrics.width, (unsigned int)cs->metrics.height,
            (unsigned int)cs->depth);
        cs->back_pixmap = XCreatePixmap(
            cs->d, cs->w,
            (unsigned int)cs->metrics.width, (unsigned int)cs->metrics.height,
            (unsigned int)cs->depth);
        XftDrawChange(cs->draw, cs->back_pixmap);
    }

    if (resized || reload_colors) {
        uint8_t bg_r = 0, bg_g = 0, bg_b = 0;
        parse_hex_color(cfg->bg_color, &bg_r, &bg_g, &bg_b);
        float bg_opacity = (float)cfg->opacity_pct / 100.0f;
        render_pill_background(cs->d, cs->bg_pixmap, cs->gc, cs->visual,
                               cs->depth, cs->pict_fmt,
                               cs->metrics.width, cs->metrics.height,
                               bg_r, bg_g, bg_b, bg_opacity);
    }
}

// --- Main Entry & Event Loop ------------------------------------------------

int main(int argc, char **argv) {
    AppConfig cfg;
    load_config(&cfg);

    int click_through = 0;
    int open_settings_on_start = 0;
    int opt_toggle = 0;
    int opt_quit = 0;
    int foreground = 0;

    static const struct option long_opts[] = {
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
    while ((opt = getopt_long(argc, argv, "Sctqf:z:LT:B:o:Fvh",
                              long_opts, NULL)) != -1) {
        switch (opt) {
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
                    snprintf(cfg.font_family, sizeof(cfg.font_family),
                             "%s", optarg);
                }
                break;
            case 'z': {
                int sz = atoi(optarg);
                if (sz >= MIN_FONT_SIZE && sz <= MAX_FONT_SIZE) {
                    cfg.font_size = sz;
                }
                break;
            }
            case 'L':
                cfg.show_layout = 0;
                break;
            case 'T':
                normalize_hex_color(optarg, cfg.text_color, cfg.text_color);
                break;
            case 'B':
                normalize_hex_color(optarg, cfg.bg_color, cfg.bg_color);
                break;
            case 'o': {
                double v = atof(optarg);
                int pct = (v > 0.0 && v <= 1.0) ? (int)(v * 100.0 + 0.5)
                                                : atoi(optarg);
                if (pct >= MIN_OPACITY_PCT && pct <= MAX_OPACITY_PCT) {
                    cfg.opacity_pct = pct;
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

    Display *d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "xclock_tiny: cannot open X display\n");
        release_instance_lock(&lock_fd, pid_path);
        notify_parent(&ready_write_fd, 1);
        return 1;
    }

    ClockSurface cs;
    memset(&cs, 0, sizeof(cs));
    cs.d = d;
    cs.screen = DefaultScreen(d);
    cs.click_through = click_through;
    Window root = RootWindow(d, cs.screen);

    cs.font = load_clock_font(d, cs.screen, cfg.font_family, cfg.font_size);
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

    XWMHints *wm_hints = XAllocWMHints();
    if (wm_hints) {
        wm_hints->flags = InputHint;
        wm_hints->input = False;
        XSetWMHints(d, cs.w, wm_hints);
        XFree(wm_hints);
    }

    unsigned long user_time = 0UL;
    Atom atom_user_time = XInternAtom(d, "_NET_WM_USER_TIME", False);
    XChangeProperty(d, cs.w, atom_user_time, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&user_time, 1);

    unsigned long pid_val = (unsigned long)getpid();
    Atom atom_pid = XInternAtom(d, "_NET_WM_PID", False);
    XChangeProperty(d, cs.w, atom_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    PropMotifHints motif_hints = {2, 0, 0, 0, 0};
    Atom atom_motif = XInternAtom(d, "_MOTIF_WM_HINTS", False);
    XChangeProperty(d, cs.w, atom_motif, atom_motif, 32, PropModeReplace,
                    (unsigned char *)&motif_hints, 5);

    if (!cs.has_argb) {
        double frac = (double)cfg.opacity_pct / 100.0;
        unsigned long opacity = (unsigned long)(frac * (double)0xFFFFFFFFUL);
        Atom atom_opacity = XInternAtom(d, "_NET_WM_WINDOW_OPACITY", False);
        XChangeProperty(d, cs.w, atom_opacity, XA_CARDINAL, 32, PropModeReplace,
                        (unsigned char *)&opacity, 1);
    }

    Atom atom_wtype = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    Atom atom_wtype_util = XInternAtom(d, "_NET_WM_WINDOW_TYPE_UTILITY", False);
    XChangeProperty(d, cs.w, atom_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&atom_wtype_util, 1);

    Atom atom_wm_state = XInternAtom(d, "_NET_WM_STATE", False);
    Atom atom_above = XInternAtom(d, "_NET_WM_STATE_ABOVE", False);
    Atom atom_sticky = XInternAtom(d, "_NET_WM_STATE_STICKY", False);
    Atom atom_skip_tb = XInternAtom(d, "_NET_WM_STATE_SKIP_TASKBAR", False);
    Atom atom_skip_pg = XInternAtom(d, "_NET_WM_STATE_SKIP_PAGER", False);
    Atom states[4] = {atom_above, atom_sticky, atom_skip_tb, atom_skip_pg};
    XChangeProperty(d, cs.w, atom_wm_state, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)states, 4);

    unsigned long desktop_all = ALL_WORKSPACES;
    Atom atom_desktop = XInternAtom(d, "_NET_WM_DESKTOP", False);
    XChangeProperty(d, cs.w, atom_desktop, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&desktop_all, 1);

    Atom atom_moveresize = XInternAtom(d, "_NET_WM_MOVERESIZE", False);

    if (click_through) {
        int shape_event = 0, shape_error = 0;
        if (XShapeQueryExtension(d, &shape_event, &shape_error)) {
            XShapeCombineRectangles(d, cs.w, ShapeInput, 0, 0, NULL, 0,
                                    ShapeSet, YXBanded);
        } else {
            fprintf(stderr,
                    "xclock_tiny: XShape extension unavailable; click-through disabled\n");
        }
    }

    XClassHint *class_hint = XAllocClassHint();
    if (class_hint) {
        class_hint->res_name = "xclocktiny";
        class_hint->res_class = "XClockTiny";
        XSetClassHint(d, cs.w, class_hint);
        XFree(class_hint);
    }

    Atom wm_delete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, cs.w, &wm_delete, 1);

    XStoreName(d, cs.w, "TinyClock");
    long event_mask = ExposureMask | StructureNotifyMask;
    if (!click_through) {
        event_mask |= ButtonPressMask;
    }
    XSelectInput(d, cs.w, event_mask);

    if (!alloc_xft_hex_color(d, cs.visual, cs.cmap, cfg.text_color, &cs.fg_col)) {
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
    parse_hex_color(cfg.bg_color, &bg_r, &bg_g, &bg_b);
    render_pill_background(d, cs.bg_pixmap, cs.gc, cs.visual, cs.depth,
                           cs.pict_fmt, cs.metrics.width, cs.metrics.height,
                           bg_r, bg_g, bg_b, (float)cfg.opacity_pct / 100.0f);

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
    memset(&menu, 0, sizeof(menu));
    menu.win = None;
    menu.pix = None;
    menu.hovered = -1;

    SettingsDialog settings;
    memset(&settings, 0, sizeof(settings));
    settings.win = None;
    settings.pix = None;

    if (open_settings_on_start) {
        open_settings_dialog(d, cs.screen, root, &settings, wm_delete, &cfg);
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
    int x11_fd = ConnectionNumber(d);

    while (g_running) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);

            // 1. WM_DELETE_WINDOW routing
            if (e.type == ClientMessage &&
                (Atom)e.xclient.data.l[0] == wm_delete) {
                if (settings.win != None && e.xclient.window == settings.win) {
                    close_settings_dialog(d, &settings);
                } else if (e.xclient.window == cs.w) {
                    g_running = 0;
                }
                continue;
            }

            // 2. Active right-click context menu events
            if (menu.win != None) {
                if (e.type == Expose && e.xexpose.window == menu.win &&
                    e.xexpose.count == 0) {
                    XCopyArea(d, menu.pix, menu.win, menu.gc, 0, 0,
                              MENU_W, MENU_H, 0, 0);
                    XFlush(d);
                    continue;
                }
                if (e.type == MotionNotify) {
                    int item = menu_item_at(e.xmotion.x, e.xmotion.y);
                    if (item != menu.hovered) {
                        menu.hovered = item;
                        render_context_menu(d, &menu, cs.visual, cs.depth,
                                            cs.pict_fmt);
                    }
                    continue;
                }
                if (e.type == LeaveNotify && e.xcrossing.window == menu.win) {
                    if (e.xcrossing.mode == NotifyUngrab) {
                        close_context_menu(d, &menu, cs.visual, cs.cmap);
                    } else if (menu.hovered != -1) {
                        menu.hovered = -1;
                        render_context_menu(d, &menu, cs.visual, cs.depth,
                                            cs.pict_fmt);
                    }
                    continue;
                }
                if (e.type == KeyPress) {
                    KeySym ks = XLookupKeysym(&e.xkey, 0);
                    if (ks == XK_Escape) {
                        close_context_menu(d, &menu, cs.visual, cs.cmap);
                    } else if (ks == XK_Up || ks == XK_Down) {
                        menu.hovered = (menu.hovered == 0) ? 1 : 0;
                        render_context_menu(d, &menu, cs.visual, cs.depth,
                                            cs.pict_fmt);
                    } else if ((ks == XK_Return || ks == XK_KP_Enter ||
                                ks == XK_space) &&
                               menu.hovered >= 0) {
                        int act = menu.hovered;
                        close_context_menu(d, &menu, cs.visual, cs.cmap);
                        if (act == 0) {
                            open_settings_dialog(d, cs.screen, root, &settings,
                                                 wm_delete, &cfg);
                        } else if (act == 1) {
                            g_running = 0;
                        }
                    }
                    continue;
                }
                if (e.type == ButtonRelease && e.xbutton.button == Button3) {
                    int item = menu_item_at(e.xbutton.x, e.xbutton.y);
                    if (item >= 0) {
                        close_context_menu(d, &menu, cs.visual, cs.cmap);
                        if (item == 0) {
                            open_settings_dialog(d, cs.screen, root, &settings,
                                                 wm_delete, &cfg);
                        } else if (item == 1) {
                            g_running = 0;
                        }
                    }
                    continue;
                }
                if (e.type == ButtonPress) {
                    int item = menu_item_at(e.xbutton.x, e.xbutton.y);
                    close_context_menu(d, &menu, cs.visual, cs.cmap);
                    if ((e.xbutton.button == Button1 ||
                         e.xbutton.button == Button3) &&
                        item >= 0) {
                        if (item == 0) {
                            open_settings_dialog(d, cs.screen, root, &settings,
                                                 wm_delete, &cfg);
                        } else if (item == 1) {
                            g_running = 0;
                        }
                    }
                    continue;
                }
            }

            // 3. Settings dialog events
            if (settings.win != None && e.xany.window == settings.win) {
                if (e.type == Expose && e.xexpose.count == 0) {
                    XCopyArea(d, settings.pix, settings.win, settings.gc,
                              0, 0, SETTINGS_W, SETTINGS_H, 0, 0);
                    XFlush(d);
                } else if (e.type == MotionNotify) {
                    while (XCheckTypedWindowEvent(d, settings.win,
                                                  MotionNotify, &e)) {
                    }
                    if (settings.dropdown_open) {
                        int dd_h = DROPDOWN_VISIBLE_ROWS * DROPDOWN_ROW_H + 8;
                        int nh = -1;
                        if (point_in_rect(e.xmotion.x, e.xmotion.y,
                                          159, 59, 238, dd_h - 8)) {
                            int r = (e.xmotion.y - 59) / DROPDOWN_ROW_H;
                            if (r >= 0 && r < DROPDOWN_VISIBLE_ROWS &&
                                settings.dropdown_scroll + r < settings.font_count) {
                                nh = r;
                            }
                        }
                        if (nh != settings.dropdown_hover) {
                            settings.dropdown_hover = nh;
                            render_settings_dialog(d, &settings, &cfg);
                        }
                    } else {
                        int nh = settings_hit_test(&settings,
                                                   e.xmotion.x, e.xmotion.y);
                        if (nh != settings.hover_id) {
                            settings.hover_id = nh;
                            render_settings_dialog(d, &settings, &cfg);
                        }
                    }
                } else if (e.type == ButtonPress) {
                    int bx = e.xbutton.x;
                    int by = e.xbutton.y;
                    unsigned int btn = e.xbutton.button;

                    // Mouse wheel scrolling (Button4 = up, Button5 = down)
                    if (btn == Button4 || btn == Button5) {
                        int dir = (btn == Button4) ? -1 : 1;
                        if (settings.dropdown_open) {
                            int max_sc = settings.font_count - DROPDOWN_VISIBLE_ROWS;
                            if (max_sc < 0) max_sc = 0;
                            int ns = settings.dropdown_scroll + dir * 2;
                            if (ns < 0) ns = 0;
                            if (ns > max_sc) ns = max_sc;
                            if (ns != settings.dropdown_scroll) {
                                settings.dropdown_scroll = ns;
                                render_settings_dialog(d, &settings, &cfg);
                            }
                        } else if (by >= 16 && by <= 56 && settings.font_count > 0) {
                            int idx = settings.font_idx;
                            if (idx < 0) idx = 0;
                            idx = (idx + dir + settings.font_count) % settings.font_count;
                            settings.font_idx = idx;
                            snprintf(cfg.font_family, sizeof(cfg.font_family),
                                     "%s", settings.fonts[idx]);
                            refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                     s_t, current_layout, 1, 0);
                            force_redraw = 1;
                            cfg_dirty = 1;
                            render_settings_dialog(d, &settings, &cfg);
                        } else if (by >= 64 && by <= 106) {
                            int nsz = cfg.font_size - dir;
                            if (nsz >= MIN_FONT_SIZE && nsz <= MAX_FONT_SIZE) {
                                cfg.font_size = nsz;
                                refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                         s_t, current_layout, 1, 0);
                                force_redraw = 1;
                                cfg_dirty = 1;
                                render_settings_dialog(d, &settings, &cfg);
                            }
                        } else if (by >= 310 && by <= 348) {
                            int nop = cfg.opacity_pct - dir * 5;
                            if (nop < MIN_OPACITY_PCT) nop = MIN_OPACITY_PCT;
                            if (nop > MAX_OPACITY_PCT) nop = MAX_OPACITY_PCT;
                            if (nop != cfg.opacity_pct) {
                                cfg.opacity_pct = nop;
                                refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                         s_t, current_layout, 0, 1);
                                force_redraw = 1;
                                cfg_dirty = 1;
                                render_settings_dialog(d, &settings, &cfg);
                            }
                        }
                        continue;
                    }

                    if (btn != Button1) {
                        continue;
                    }

                    // Restore valid hex strings before changing focus
                    if (settings.focus == FOCUS_TEXT_HEX) {
                        strcpy(settings.text_hex_buf, cfg.text_color);
                    } else if (settings.focus == FOCUS_BG_HEX) {
                        strcpy(settings.bg_hex_buf, cfg.bg_color);
                    }
                    settings.focus = FOCUS_NONE;

                    if (settings.dropdown_open) {
                        int dd_h = DROPDOWN_VISIBLE_ROWS * DROPDOWN_ROW_H + 8;
                        if (point_in_rect(bx, by, 159, 59, 238, dd_h - 8)) {
                            int r = (by - 59) / DROPDOWN_ROW_H;
                            int idx = settings.dropdown_scroll + r;
                            if (r >= 0 && r < DROPDOWN_VISIBLE_ROWS &&
                                idx < settings.font_count) {
                                settings.font_idx = idx;
                                snprintf(cfg.font_family, sizeof(cfg.font_family),
                                         "%s", settings.fonts[idx]);
                                refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                         s_t, current_layout, 1, 0);
                                force_redraw = 1;
                                cfg_dirty = 1;
                            }
                            settings.dropdown_open = 0;
                            settings.dropdown_hover = -1;
                        } else if (point_in_rect(bx, by, 397, 59, 13, dd_h - 8) &&
                                   settings.font_count > DROPDOWN_VISIBLE_ROWS) {
                            int max_sc = settings.font_count - DROPDOWN_VISIBLE_ROWS;
                            int ns = ((by - 59) * max_sc) / (dd_h - 12);
                            if (ns < 0) ns = 0;
                            if (ns > max_sc) ns = max_sc;
                            settings.dropdown_scroll = ns;
                        } else {
                            settings.dropdown_open = 0;
                            settings.dropdown_hover = -1;
                        }
                        render_settings_dialog(d, &settings, &cfg);
                        continue;
                    }

                    int hit = settings_hit_test(&settings, bx, by);
                    if (hit == HIT_FONT_PREV && settings.font_count > 0) {
                        int idx = (settings.font_idx <= 0)
                                      ? (settings.font_count - 1)
                                      : (settings.font_idx - 1);
                        settings.font_idx = idx;
                        snprintf(cfg.font_family, sizeof(cfg.font_family),
                                 "%s", settings.fonts[idx]);
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 1, 0);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_FONT_NEXT && settings.font_count > 0) {
                        int idx = (settings.font_idx < 0)
                                      ? 0
                                      : ((settings.font_idx + 1) % settings.font_count);
                        settings.font_idx = idx;
                        snprintf(cfg.font_family, sizeof(cfg.font_family),
                                 "%s", settings.fonts[idx]);
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 1, 0);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_FONT_BOX && settings.font_count > 0) {
                        settings.dropdown_open = 1;
                        settings.dropdown_hover = -1;
                        int sc = (settings.font_idx >= 0)
                                     ? (settings.font_idx - 2)
                                     : 0;
                        int max_sc = settings.font_count - DROPDOWN_VISIBLE_ROWS;
                        if (max_sc < 0) max_sc = 0;
                        if (sc < 0) sc = 0;
                        if (sc > max_sc) sc = max_sc;
                        settings.dropdown_scroll = sc;
                    } else if (hit == HIT_SIZE_DEC && cfg.font_size > MIN_FONT_SIZE) {
                        cfg.font_size--;
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 1, 0);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_SIZE_INC && cfg.font_size < MAX_FONT_SIZE) {
                        cfg.font_size++;
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 1, 0);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_LAYOUT_TOGGLE) {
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
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_TEXT_HEX) {
                        settings.focus = FOCUS_TEXT_HEX;
                    } else if (hit == HIT_BG_HEX) {
                        settings.focus = FOCUS_BG_HEX;
                    } else if (hit >= HIT_TEXT_SWATCH_BASE &&
                               hit < HIT_TEXT_SWATCH_BASE + 8) {
                        strcpy(cfg.text_color,
                               k_text_swatches[hit - HIT_TEXT_SWATCH_BASE]);
                        strcpy(settings.text_hex_buf, cfg.text_color);
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit >= HIT_BG_SWATCH_BASE &&
                               hit < HIT_BG_SWATCH_BASE + 8) {
                        strcpy(cfg.bg_color,
                               k_bg_swatches[hit - HIT_BG_SWATCH_BASE]);
                        strcpy(settings.bg_hex_buf, cfg.bg_color);
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_OPACITY_DEC &&
                               cfg.opacity_pct > MIN_OPACITY_PCT) {
                        cfg.opacity_pct -= 5;
                        if (cfg.opacity_pct < MIN_OPACITY_PCT) {
                            cfg.opacity_pct = MIN_OPACITY_PCT;
                        }
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_OPACITY_INC &&
                               cfg.opacity_pct < MAX_OPACITY_PCT) {
                        cfg.opacity_pct += 5;
                        if (cfg.opacity_pct > MAX_OPACITY_PCT) {
                            cfg.opacity_pct = MAX_OPACITY_PCT;
                        }
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 0, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_RESET_BTN) {
                        set_default_config(&cfg);
                        sync_settings_font_index(&settings, &cfg);
                        strcpy(settings.text_hex_buf, cfg.text_color);
                        strcpy(settings.bg_hex_buf, cfg.bg_color);
                        init_keyboard_layout(current_layout,
                                             sizeof(current_layout));
                        if (monitor_fd < 0) {
                            monitor_line_len = 0;
                            monitor_fd = start_layout_monitor(&monitor_pid);
                        }
                        refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                 s_t, current_layout, 1, 1);
                        force_redraw = 1;
                        cfg_dirty = 1;
                    } else if (hit == HIT_CLOSE_BTN) {
                        close_settings_dialog(d, &settings);
                        continue;
                    }

                    render_settings_dialog(d, &settings, &cfg);
                } else if (e.type == KeyPress) {
                    char kbuf[16] = "";
                    KeySym ks = NoSymbol;
                    int klen = XLookupString(&e.xkey, kbuf, sizeof(kbuf) - 1,
                                             &ks, NULL);

                    if (ks == XK_Escape) {
                        if (settings.dropdown_open) {
                            settings.dropdown_open = 0;
                            render_settings_dialog(d, &settings, &cfg);
                        } else if (settings.focus != FOCUS_NONE) {
                            strcpy(settings.text_hex_buf, cfg.text_color);
                            strcpy(settings.bg_hex_buf, cfg.bg_color);
                            settings.focus = FOCUS_NONE;
                            render_settings_dialog(d, &settings, &cfg);
                        } else {
                            close_settings_dialog(d, &settings);
                        }
                        continue;
                    }

                    if (settings.focus != FOCUS_NONE) {
                        char *hbuf = (settings.focus == FOCUS_TEXT_HEX)
                                         ? settings.text_hex_buf
                                         : settings.bg_hex_buf;
                        char *target = (settings.focus == FOCUS_TEXT_HEX)
                                           ? cfg.text_color
                                           : cfg.bg_color;
                        size_t hlen = strlen(hbuf);

                        if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_Tab) {
                            strcpy(hbuf, target);
                            settings.focus = FOCUS_NONE;
                        } else if ((e.xkey.state & ControlMask) &&
                                   (ks == XK_u || ks == XK_U)) {
                            strcpy(hbuf, "#");
                        } else if (ks == XK_BackSpace) {
                            if (hlen > 1) {
                                hbuf[hlen - 1] = '\0';
                            }
                        } else if (klen > 0) {
                            for (int i = 0; i < klen; i++) {
                                unsigned char ch = (unsigned char)kbuf[i];
                                if (ch == '#' && hlen <= 1) {
                                    strcpy(hbuf, "#");
                                    hlen = 1;
                                } else if (isxdigit(ch)) {
                                    if (hlen == 0) {
                                        hbuf[0] = '#';
                                        hbuf[1] = '\0';
                                        hlen = 1;
                                    } else if (hlen == 7) {
                                        // Typing into a full #RRGGBB starts fresh
                                        hbuf[0] = '#';
                                        hbuf[1] = '\0';
                                        hlen = 1;
                                    }
                                    if (hlen < 7) {
                                        hbuf[hlen++] = (char)tolower(ch);
                                        hbuf[hlen] = '\0';
                                    }
                                }
                            }
                            if (strlen(hbuf) == 7) {
                                strcpy(target, hbuf);
                                refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                                         s_t, current_layout, 0, 1);
                                force_redraw = 1;
                                cfg_dirty = 1;
                            }
                        }
                        render_settings_dialog(d, &settings, &cfg);
                    }
                }
                continue;
            }

            // 4. Main clock window events
            if (e.type == MapNotify && e.xmap.window == cs.w) {
                send_wm_state_add(d, root, cs.w, atom_wm_state,
                                  atom_above, atom_sticky);
                send_wm_state_add(d, root, cs.w, atom_wm_state,
                                  atom_skip_tb, atom_skip_pg);
                send_all_workspaces(d, root, cs.w, atom_desktop);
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
                    open_context_menu(d, cs.screen, root, &menu,
                                      cs.visual, cs.cmap, cs.depth, cs.pict_fmt,
                                      win_x, win_y, cs.metrics.height);
                } else if (e.xbutton.button == Button1) {
                    start_wm_move(d, root, cs.w, atom_moveresize,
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

            refresh_clock_appearance(&cs, &cfg, win_x, win_y,
                                     s_t, current_layout, 0, 0);

            XCopyArea(d, cs.bg_pixmap, cs.back_pixmap, cs.gc, 0, 0,
                      (unsigned int)cs.metrics.width,
                      (unsigned int)cs.metrics.height, 0, 0);

            int time_x = cs.metrics.pad_x;
            int time_y = (cs.metrics.height + cs.metrics.cap_h) / 2;
            XftDrawStringUtf8(cs.draw, &cs.fg_col, cs.font, time_x, time_y,
                              (const FcChar8 *)s_t, (int)strlen(s_t));

            if (cfg.show_layout && current_layout[0] != '\0') {
                int lay_len = (int)strlen(current_layout);
                XGlyphInfo lay_ext;
                XftTextExtentsUtf8(d, cs.font, (const FcChar8 *)current_layout,
                                   lay_len, &lay_ext);
                int slot_x = cs.metrics.pad_x + cs.metrics.time_w + cs.metrics.gap_w;
                int lay_x = slot_x +
                            (cs.metrics.layout_w - (int)lay_ext.width) / 2 +
                            lay_ext.x;
                int lay_y = (cs.metrics.height + cs.metrics.x_h) / 2;
                XftDrawStringUtf8(cs.draw, &cs.fg_col, cs.font, lay_x, lay_y,
                                  (const FcChar8 *)current_layout, lay_len);
            }

            need_present = 1;
        }

        if (need_present) {
            XCopyArea(d, cs.back_pixmap, cs.w, cs.gc, 0, 0,
                      (unsigned int)cs.metrics.width,
                      (unsigned int)cs.metrics.height, 0, 0);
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
        if ((pos_dirty || cfg_dirty) && timeout_ms > 400) {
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

    close_context_menu(d, &menu, cs.visual, cs.cmap);
    close_settings_dialog(d, &settings);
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
    XCloseDisplay(d);
    release_instance_lock(&lock_fd, pid_path);
    return 0;
}
