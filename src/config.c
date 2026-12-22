#define _DEFAULT_SOURCE

#include "config.h"
#include "render.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <fontconfig/fontconfig.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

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

int get_state_dir(char *buf, size_t len) {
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

int get_config_dir(char *buf, size_t len) {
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

int mkdir_p(const char *dir) {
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

int stop_running_instance(void) {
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

int acquire_instance_lock(char *out_path, size_t path_len) {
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

void release_instance_lock(int *fd, const char *path) {
    if (*fd >= 0) {
        if (path && path[0] != '\0') {
            unlink(path);
        }
        flock(*fd, LOCK_UN);
        close(*fd);
        *fd = -1;
    }
}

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

void detect_default_font_family(char *out, size_t len) {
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

char **list_system_fonts(int *out_count) {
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

void free_font_list(char ***list, int *count) {
    if (*list) {
        for (int i = 0; i < *count; i++) {
            free((*list)[i]);
        }
        free(*list);
        *list = NULL;
    }
    *count = 0;
}

void set_default_config(AppConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    detect_default_font_family(cfg->style.font_family,
                               sizeof(cfg->style.font_family));
    cfg->style.font_size = DEFAULT_FONT_SIZE;
    strcpy(cfg->style.text_color, DEFAULT_TEXT_COLOR);
    strcpy(cfg->style.bg_color, DEFAULT_BG_COLOR);
    cfg->style.opacity_pct = DEFAULT_BG_OPACITY_PCT;
    cfg->show_layout = DEFAULT_SHOW_LAYOUT;
    cfg->lang = LANG_EN;
    cfg->quick_hh = 0;
    cfg->quick_mm = 5;
    cfg->quick_ss = 0;
    cfg->quick_show_sec = 1;
    cfg->timers_w = DEFAULT_TIMERS_WIDTH;
    cfg->timers_h = DEFAULT_TIMERS_HEIGHT;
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

void load_config(AppConfig *cfg) {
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
            snprintf(cfg->style.font_family, sizeof(cfg->style.font_family),
                     "%s", val);
        } else if (strcmp(key, "font_size") == 0) {
            int sz = atoi(val);
            if (sz >= MIN_FONT_SIZE && sz <= MAX_FONT_SIZE) {
                cfg->style.font_size = sz;
            }
        } else if (strcmp(key, "show_layout") == 0) {
            cfg->show_layout = (atoi(val) != 0 ||
                                strcasecmp(val, "true") == 0 ||
                                strcasecmp(val, "yes") == 0);
        } else if (strcmp(key, "text_color") == 0) {
            normalize_hex_color(val, cfg->style.text_color, DEFAULT_TEXT_COLOR);
        } else if (strcmp(key, "bg_color") == 0) {
            normalize_hex_color(val, cfg->style.bg_color, DEFAULT_BG_COLOR);
        } else if (strcmp(key, "opacity") == 0) {
            int op = atoi(val);
            if (op >= MIN_OPACITY_PCT && op <= MAX_OPACITY_PCT) {
                cfg->style.opacity_pct = op;
            }
        } else if (strcmp(key, "language") == 0) {
            cfg->lang = parse_ui_lang(val);
        } else if (strcmp(key, "quick_hh") == 0) {
            int v = atoi(val);
            if (v >= 0 && v <= 99) {
                cfg->quick_hh = v;
            }
        } else if (strcmp(key, "quick_mm") == 0) {
            int v = atoi(val);
            if (v >= 0 && v <= 59) {
                cfg->quick_mm = v;
            }
        } else if (strcmp(key, "quick_ss") == 0) {
            int v = atoi(val);
            if (v >= 0 && v <= 59) {
                cfg->quick_ss = v;
            }
        } else if (strcmp(key, "quick_show_sec") == 0) {
            cfg->quick_show_sec = (atoi(val) != 0);
        } else if (strcmp(key, "timers_w") == 0) {
            int v = atoi(val);
            if (v >= MIN_TIMERS_WIDTH && v <= MAX_TIMERS_WIDTH) {
                cfg->timers_w = v;
            }
        } else if (strcmp(key, "timers_h") == 0) {
            int v = atoi(val);
            if (v >= MIN_TIMERS_HEIGHT && v <= MAX_TIMERS_HEIGHT) {
                cfg->timers_h = v;
            }
        }
    }
    fclose(fp);
}

void save_config(const AppConfig *cfg) {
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
                     "language=%s\n"
                     "font_family=%s\n"
                     "font_size=%d\n"
                     "show_layout=%d\n"
                     "text_color=%s\n"
                     "bg_color=%s\n"
                     "opacity=%d\n"
                     "quick_hh=%d\n"
                     "quick_mm=%d\n"
                     "quick_ss=%d\n"
                     "quick_show_sec=%d\n"
                     "timers_w=%d\n"
                     "timers_h=%d\n",
                     ui_lang_code(cfg->lang),
                     cfg->style.font_family,
                     cfg->style.font_size,
                     cfg->show_layout ? 1 : 0,
                     cfg->style.text_color,
                     cfg->style.bg_color,
                     cfg->style.opacity_pct,
                     cfg->quick_hh,
                     cfg->quick_mm,
                     cfg->quick_ss,
                     cfg->quick_show_sec ? 1 : 0,
                     cfg->timers_w,
                     cfg->timers_h) > 0;
    if (ok && fclose(fp) == 0) {
        rename(tmp_path, path);
    } else {
        fclose(fp);
        unlink(tmp_path);
    }
}

int load_window_position(int *x, int *y) {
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

void save_window_position(int x, int y) {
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

static void init_single_preset(TimerPreset *p, int id, const char *name,
                               int duration_sec, const VisualStyle *base_style,
                               const char *override_text_hex) {
    memset(p, 0, sizeof(*p));
    p->id = id;
    snprintf(p->name, sizeof(p->name), "%s", name);
    p->duration_sec = duration_sec;
    p->show_name = 0;
    p->show_seconds = 1;
    p->notify = 1;
    p->show_tooltip = 0;
    p->notify_msg[0] = '\0';
    p->style = *base_style;
    if (override_text_hex) {
        normalize_hex_color(override_text_hex, p->style.text_color,
                            DEFAULT_TEXT_COLOR);
    }
}

void init_default_timer_presets(TimerPresetList *list,
                                const AppConfig *clock_cfg) {
    memset(list, 0, sizeof(*list));
    VisualStyle def_style;
    memset(&def_style, 0, sizeof(def_style));
    if (clock_cfg && clock_cfg->style.font_family[0] != '\0') {
        def_style = clock_cfg->style;
    } else {
        detect_default_font_family(def_style.font_family,
                                   sizeof(def_style.font_family));
        def_style.font_size = DEFAULT_FONT_SIZE;
        strcpy(def_style.text_color, DEFAULT_TEXT_COLOR);
        strcpy(def_style.bg_color, DEFAULT_BG_COLOR);
        def_style.opacity_pct = DEFAULT_BG_OPACITY_PCT;
    }
    // Keep out-of-the-box standard presets crisp white-on-black except Focus (#4cc9f0)
    VisualStyle std_style = def_style;
    strcpy(std_style.text_color, DEFAULT_TEXT_COLOR);
    strcpy(std_style.bg_color, DEFAULT_BG_COLOR);
    std_style.opacity_pct = DEFAULT_BG_OPACITY_PCT;

    init_single_preset(&list->items[0], 1, "Break", 5 * 60, &std_style, NULL);
    init_single_preset(&list->items[1], 2, "15m",   15 * 60, &std_style, NULL);
    init_single_preset(&list->items[2], 3, "25m",   25 * 60, &std_style, NULL);
    init_single_preset(&list->items[3], 4, "Focus", 40 * 60, &std_style, "#4cc9f0");
    init_single_preset(&list->items[4], 5, "Water", 45 * 60, &std_style, NULL);
    init_single_preset(&list->items[5], 6, "1h",    60 * 60, &std_style, NULL);
    list->count = 6;
    list->next_id = 7;
}

void load_timer_presets(TimerPresetList *list, const AppConfig *clock_cfg) {
    char dir[PATH_MAX];
    char path[PATH_MAX];
    if (!get_config_dir(dir, sizeof(dir))) {
        init_default_timer_presets(list, clock_cfg);
        return;
    }
    int n = snprintf(path, sizeof(path), "%s/timers.conf", dir);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        init_default_timer_presets(list, clock_cfg);
        return;
    }

    FILE *fp = fopen(path, "r");
    if (!fp) {
        init_default_timer_presets(list, clock_cfg);
        return;
    }

    memset(list, 0, sizeof(*list));
    list->next_id = 1;

    VisualStyle fallback_style = clock_cfg->style;
    TimerPreset *cur = NULL;
    char line[320];

    while (fgets(line, sizeof(line), fp)) {
        trim_whitespace(line);
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }
        if (strcmp(line, "[preset]") == 0) {
            if (list->count < MAX_TIMER_PRESETS) {
                cur = &list->items[list->count++];
                memset(cur, 0, sizeof(*cur));
                cur->id = list->next_id++;
                cur->duration_sec = 300;
                cur->show_name = 0;
                cur->show_seconds = 1;
                cur->notify = 1;
                cur->show_tooltip = 0;
                cur->style = fallback_style;
            } else {
                cur = NULL;
            }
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

        if (!cur) {
            if (strcmp(key, "next_id") == 0) {
                int nid = atoi(val);
                if (nid > list->next_id) {
                    list->next_id = nid;
                }
            }
            continue;
        }

        if (strcmp(key, "id") == 0) {
            int id = atoi(val);
            if (id > 0) {
                cur->id = id;
                if (id >= list->next_id) {
                    list->next_id = id + 1;
                }
            }
        } else if (strcmp(key, "name") == 0) {
            snprintf(cur->name, sizeof(cur->name), "%s", val);
        } else if (strcmp(key, "duration") == 0) {
            int sec = atoi(val);
            if (sec >= 1 && sec <= 359999) {
                cur->duration_sec = sec;
            }
        } else if (strcmp(key, "show_name") == 0) {
            cur->show_name = (atoi(val) != 0);
        } else if (strcmp(key, "show_seconds") == 0) {
            cur->show_seconds = (atoi(val) != 0);
        } else if (strcmp(key, "notify") == 0) {
            cur->notify = (atoi(val) != 0);
        } else if (strcmp(key, "show_tooltip") == 0) {
            cur->show_tooltip = (atoi(val) != 0);
        } else if (strcmp(key, "notify_msg") == 0) {
            snprintf(cur->notify_msg, sizeof(cur->notify_msg), "%s", val);
        } else if (strcmp(key, "font_family") == 0 && val[0] != '\0') {
            snprintf(cur->style.font_family, sizeof(cur->style.font_family),
                     "%s", val);
        } else if (strcmp(key, "font_size") == 0) {
            int sz = atoi(val);
            if (sz >= MIN_FONT_SIZE && sz <= MAX_FONT_SIZE) {
                cur->style.font_size = sz;
            }
        } else if (strcmp(key, "text_color") == 0) {
            normalize_hex_color(val, cur->style.text_color, DEFAULT_TEXT_COLOR);
        } else if (strcmp(key, "bg_color") == 0) {
            normalize_hex_color(val, cur->style.bg_color, DEFAULT_BG_COLOR);
        } else if (strcmp(key, "opacity") == 0) {
            int op = atoi(val);
            if (op >= MIN_OPACITY_PCT && op <= MAX_OPACITY_PCT) {
                cur->style.opacity_pct = op;
            }
        } else if (strcmp(key, "has_pos") == 0) {
            cur->has_saved_pos = (atoi(val) != 0);
        } else if (strcmp(key, "pos_x") == 0) {
            cur->saved_x = atoi(val);
        } else if (strcmp(key, "pos_y") == 0) {
            cur->saved_y = atoi(val);
        }
    }

    fclose(fp);
}

void save_timer_presets(const TimerPresetList *list) {
    char dir[PATH_MAX];
    char path[PATH_MAX];
    char tmp_path[PATH_MAX];

    if (!get_config_dir(dir, sizeof(dir))) {
        return;
    }
    if (mkdir_p(dir) != 0) {
        return;
    }

    int n1 = snprintf(path, sizeof(path), "%s/timers.conf", dir);
    int n2 = snprintf(tmp_path, sizeof(tmp_path), "%s/timers.conf.tmp", dir);
    if (n1 <= 0 || (size_t)n1 >= sizeof(path) ||
        n2 <= 0 || (size_t)n2 >= sizeof(tmp_path)) {
        return;
    }

    FILE *fp = fopen(tmp_path, "w");
    if (!fp) {
        return;
    }

    int ok = (fprintf(fp, "next_id=%d\n", list->next_id) > 0);
    for (int i = 0; i < list->count && ok; i++) {
        const TimerPreset *p = &list->items[i];
        if (fprintf(fp,
                    "\n[preset]\n"
                    "id=%d\n"
                    "name=%s\n"
                    "duration=%d\n"
                    "show_name=%d\n"
                    "show_seconds=%d\n"
                    "notify=%d\n"
                    "show_tooltip=%d\n"
                    "notify_msg=%s\n"
                    "font_family=%s\n"
                    "font_size=%d\n"
                    "text_color=%s\n"
                    "bg_color=%s\n"
                    "opacity=%d\n"
                    "has_pos=%d\n"
                    "pos_x=%d\n"
                    "pos_y=%d\n",
                    p->id, p->name, p->duration_sec,
                    p->show_name ? 1 : 0,
                    p->show_seconds ? 1 : 0,
                    p->notify ? 1 : 0,
                    p->show_tooltip ? 1 : 0,
                    p->notify_msg,
                    p->style.font_family,
                    p->style.font_size,
                    p->style.text_color,
                    p->style.bg_color,
                    p->style.opacity_pct,
                    p->has_saved_pos ? 1 : 0,
                    p->saved_x, p->saved_y) < 0) {
            ok = 0;
        }
    }

    if (ok && fclose(fp) == 0) {
        rename(tmp_path, path);
    } else {
        fclose(fp);
        unlink(tmp_path);
    }
}

TimerPreset *preset_list_find_by_id(TimerPresetList *list, int id) {
    if (!list || id <= 0) {
        return NULL;
    }
    for (int i = 0; i < list->count; i++) {
        if (list->items[i].id == id) {
            return &list->items[i];
        }
    }
    return NULL;
}
