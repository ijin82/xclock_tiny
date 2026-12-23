#define _DEFAULT_SOURCE

#include "timers_ui.h"
#include "config.h"
#include "i18n.h"
#include "render.h"
#include "timer.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <ctype.h>
#include <fontconfig/fontconfig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PRESET_ROW_Y0       164
#define PRESET_ROW_H        40
#define PRESET_ROW_STEP     44
#define BOTTOM_BAR_H        32
#define BOTTOM_BAR_MARGIN   14

enum {
    THIT_NONE = 0,
    THIT_HH_DEC,
    THIT_HH_BOX,
    THIT_HH_INC,
    THIT_MM_DEC,
    THIT_MM_BOX,
    THIT_MM_INC,
    THIT_SS_DEC,
    THIT_SS_BOX,
    THIT_SS_INC,
    THIT_QUICK_START,
    THIT_QUICK_SEC_TOGGLE,
    THIT_NEW_PRESET,
    THIT_RESET_PRESETS,
    THIT_CLOSE_BTN,
    THIT_ROW_START_BASE = 100,
    THIT_ROW_EDIT_BASE  = 200,
    THIT_ROW_COPY_BASE  = 300,
    THIT_ROW_DEL_BASE   = 400,
    THIT_ROW_BODY_BASE  = 500
};

void timers_dialog_init(TimersDialog *td) {
    memset(td, 0, sizeof(*td));
    td->win = None;
    td->pix = None;
    td->quick_hh = 0;
    td->quick_mm = 5;
    td->quick_ss = 0;
    td->quick_show_sec = 1;
    td->drag_idx = -1;
    td->width = TIMERS_W;
    td->height = TIMERS_H;
}

static int timers_bottom_y(const TimersDialog *td) {
    return td->height - (BOTTOM_BAR_H + BOTTOM_BAR_MARGIN);
}

static int timers_visible_rows(const TimersDialog *td) {
    int rows = (timers_bottom_y(td) - 12 - PRESET_ROW_H - PRESET_ROW_Y0) /
                   PRESET_ROW_STEP +
               1;
    if (rows < 1) {
        rows = 1;
    }
    return rows;
}

static int timers_quick_start_width(const TimersDialog *td) {
    int width = td->width - 344;
    if (width > 134) {
        width = 134;
    }
    if (width < 90) {
        width = 90;
    }
    return width;
}

static int timers_quick_start_x(const TimersDialog *td) {
    return td->width - 28 - timers_quick_start_width(td);
}

static int timers_new_preset_x(const TimersDialog *td) {
    return td->width - 182;
}

static int timers_reset_presets_x(const TimersDialog *td) {
    return td->width - 222;
}

static int timers_count_x(const TimersDialog *td) {
    return td->width - 78;
}

static int timers_close_x(const TimersDialog *td) {
    return td->width - 116;
}

static int timers_row_start_x(const TimersDialog *td) {
    return td->width - 248;
}

static int timers_row_edit_x(const TimersDialog *td) {
    return td->width - 180;
}

static int timers_row_copy_x(const TimersDialog *td) {
    return td->width - 118;
}

static int timers_row_delete_x(const TimersDialog *td) {
    return td->width - 58;
}

static int timers_duration_x(const TimersDialog *td) {
    return td->width - 346;
}

static int timers_name_width(const TimersDialog *td) {
    return timers_duration_x(td) - 58;
}

static int timers_row_body_width(const TimersDialog *td) {
    return timers_row_start_x(td) - 20;
}

static int timers_scrollbar_x(const TimersDialog *td) {
    return td->width - 21;
}

static int timers_clamp_width(int width) {
    if (width < MIN_TIMERS_WIDTH) {
        return MIN_TIMERS_WIDTH;
    }
    if (width > MAX_TIMERS_WIDTH) {
        return MAX_TIMERS_WIDTH;
    }
    return width;
}

static int timers_clamp_height(int height) {
    if (height < MIN_TIMERS_HEIGHT) {
        return MIN_TIMERS_HEIGHT;
    }
    if (height > MAX_TIMERS_HEIGHT) {
        return MAX_TIMERS_HEIGHT;
    }
    return height;
}

static int point_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    return (px >= rx && px < rx + rw && py >= ry && py < ry + rh);
}

static int timers_hit_test(const TimersDialog *td,
                           const TimerPresetList *presets, int x, int y) {
    if (point_in_rect(x, y, 28,  48, 24, 34)) return THIT_HH_DEC;
    if (point_in_rect(x, y, 54,  48, 36, 34)) return THIT_HH_BOX;
    if (point_in_rect(x, y, 92,  48, 24, 34)) return THIT_HH_INC;

    if (point_in_rect(x, y, 126, 48, 24, 34)) return THIT_MM_DEC;
    if (point_in_rect(x, y, 152, 48, 36, 34)) return THIT_MM_BOX;
    if (point_in_rect(x, y, 190, 48, 24, 34)) return THIT_MM_INC;

    if (point_in_rect(x, y, 224, 48, 24, 34)) return THIT_SS_DEC;
    if (point_in_rect(x, y, 250, 48, 36, 34)) return THIT_SS_BOX;
    if (point_in_rect(x, y, 288, 48, 24, 34)) return THIT_SS_INC;

    if (point_in_rect(x, y, timers_quick_start_x(td), 48,
                      timers_quick_start_width(td), 34)) {
        return THIT_QUICK_START;
    }
    if (point_in_rect(x, y, 28,  90, 225, 28)) return THIT_QUICK_SEC_TOGGLE;
    if (point_in_rect(x, y, timers_new_preset_x(td), 90, 154, 28)) {
        return THIT_NEW_PRESET;
    }
    if (point_in_rect(x, y, timers_reset_presets_x(td), 132, 130, 28)) {
        return THIT_RESET_PRESETS;
    }

    int visible_rows = timers_visible_rows(td);
    for (int r = 0; r < visible_rows; r++) {
        int idx = td->scroll + r;
        if (idx >= presets->count) {
            break;
        }
        int ry = PRESET_ROW_Y0 + r * PRESET_ROW_STEP;
        if (point_in_rect(x, y, timers_row_start_x(td), ry + 6, 64, 28)) {
            return THIT_ROW_START_BASE + r;
        }
        if (point_in_rect(x, y, timers_row_edit_x(td), ry + 6, 58, 28)) {
            return THIT_ROW_EDIT_BASE + r;
        }
        if (point_in_rect(x, y, timers_row_copy_x(td), ry + 6, 56, 28)) {
            return THIT_ROW_COPY_BASE + r;
        }
        if (point_in_rect(x, y, timers_row_delete_x(td), ry + 6, 26, 28)) {
            return THIT_ROW_DEL_BASE + r;
        }
        if (point_in_rect(x, y, 16, ry, timers_row_body_width(td),
                          PRESET_ROW_H)) {
            return THIT_ROW_BODY_BASE + r;
        }
    }

    if (point_in_rect(x, y, timers_close_x(td), timers_bottom_y(td),
                      100, BOTTOM_BAR_H)) {
        return THIT_CLOSE_BTN;
    }
    return THIT_NONE;
}

static void format_auto_preset_name(int sec, char *out, size_t len) {
    int h = sec / 3600;
    int m = (sec % 3600) / 60;
    int s = sec % 60;
    if (h > 0 && m == 0 && s == 0) {
        snprintf(out, len, "%dh", h);
    } else if (h > 0 && s == 0) {
        snprintf(out, len, "%dh %dm", h, m);
    } else if (h == 0 && m > 0 && s == 0) {
        snprintf(out, len, "%dm", m);
    } else if (h == 0 && m == 0) {
        snprintf(out, len, "%ds", s);
    } else if (h == 0) {
        snprintf(out, len, "%dm %ds", m, s);
    } else {
        snprintf(out, len, "%02d:%02d:%02d", h, m, s);
    }
}

static void format_row_duration(int sec, char *out, size_t len) {
    int h = sec / 3600;
    int m = (sec % 3600) / 60;
    int s = sec % 60;
    if (h > 0) {
        snprintf(out, len, "%02d:%02d:%02d", h, m, s);
    } else {
        snprintf(out, len, "%02d:%02d", m, s);
    }
}

static int quick_total_seconds(const TimersDialog *td) {
    int total = td->quick_hh * 3600 + td->quick_mm * 60 + td->quick_ss;
    return (total > 0) ? total : 0;
}

void render_timers_dialog(Display *d, TimersDialog *td,
                          const AppConfig *clock_cfg,
                          const TimerPresetList *presets) {
    if (td->win == None || !td->canvas) {
        return;
    }

    UiLang lang = clock_cfg->lang;

    for (int i = 0; i < td->width * td->height; i++) {
        td->canvas[i] = 0x222226U;
    }

    const uint32_t card_bg = 0x2a2a30U;
    const uint32_t card_border = 0x3c3c45U;
    const uint32_t btn_bg = 0x34343cU;
    const uint32_t btn_hover = 0x454550U;
    const uint32_t btn_border = 0x4b4b56U;
    const uint32_t accent = 0x3584e4U;
    const uint32_t accent_hover = 0x4892eeU;
    const uint32_t danger_hover = 0xc63939U;

    // Top Quick Timer card
    canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                             16, 14, td->width - 32, 114, 10.0f,
                             card_bg, 1.0f, 1, card_border);

    int gx[3] = {28, 126, 224};
    int dec_hits[3] = {THIT_HH_DEC, THIT_MM_DEC, THIT_SS_DEC};
    int box_hits[3] = {THIT_HH_BOX, THIT_MM_BOX, THIT_SS_BOX};
    int inc_hits[3] = {THIT_HH_INC, THIT_MM_INC, THIT_SS_INC};
    TimeFieldFocus ffields[3] = {TFOCUS_HH, TFOCUS_MM, TFOCUS_SS};

    for (int g = 0; g < 3; g++) {
        canvas_draw_rounded_rect(
            td->canvas, td->width, td->height, gx[g], 48, 24, 34, 6.0f,
            td->hover_id == dec_hits[g] ? btn_hover : btn_bg,
            1.0f, 1, btn_border);
        canvas_draw_rounded_rect(
            td->canvas, td->width, td->height, gx[g] + 26, 48, 36, 34, 6.0f,
            td->hover_id == box_hits[g] ? 0x282830U : 0x202026U,
            1.0f, 1, td->focus == ffields[g] ? accent : btn_border);
        canvas_draw_rounded_rect(
            td->canvas, td->width, td->height, gx[g] + 64, 48, 24, 34, 6.0f,
            td->hover_id == inc_hits[g] ? btn_hover : btn_bg,
            1.0f, 1, btn_border);
    }

    int can_start = (quick_total_seconds(td) > 0);
    uint32_t qstart_col = !can_start
                              ? 0x3b3b44U
                              : (td->hover_id == THIT_QUICK_START ? accent_hover : accent);
    canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                             timers_quick_start_x(td), 48,
                             timers_quick_start_width(td), 34, 7.0f,
                             qstart_col, 1.0f, 0, 0);

    uint32_t sw_col = td->quick_show_sec ? accent : 0x464650U;
    canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                             198, 92, 48, 24, 12.0f, sw_col, 1.0f, 0, 0);
    int knob_x = td->quick_show_sec ? (198 + 48 - 18 - 3) : (198 + 3);
    canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                             knob_x, 95, 18, 18, 9.0f, 0xffffffU, 1.0f, 0, 0);

    int can_add = (can_start && presets->count < MAX_TIMER_PRESETS);
    canvas_draw_rounded_rect(
        td->canvas, td->width, td->height, timers_new_preset_x(td),
        90, 154, 28, 7.0f,
        !can_add ? 0x2c2c32U : (td->hover_id == THIT_NEW_PRESET ? btn_hover : btn_bg),
        1.0f, 1, btn_border);
    canvas_draw_rounded_rect(
        td->canvas, td->width, td->height, timers_reset_presets_x(td),
        132, 130, 28, 7.0f,
        td->hover_id == THIT_RESET_PRESETS ? btn_hover : btn_bg,
        1.0f, 1, btn_border);

    // Preset rows
    int visible_rows = timers_visible_rows(td);
    for (int r = 0; r < visible_rows; r++) {
        int idx = td->scroll + r;
        if (idx >= presets->count) {
            break;
        }
        const TimerPreset *p = &presets->items[idx];
        int ry = PRESET_ROW_Y0 + r * PRESET_ROW_STEP;
        int dragging = (td->drag_idx == idx);

        canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                                 16, ry, td->width - 42, PRESET_ROW_H, 8.0f,
                                 dragging ? 0x32323aU : card_bg, 1.0f, 1,
                                 dragging ? accent : card_border);

        canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                                 26, ry + 9, 20, 22, 6.0f,
                                 hex_to_rgb_u32(p->style.bg_color),
                                 1.0f, 1, 0x565662U);
        canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                                 32, ry + 15, 8, 10, 4.0f,
                                 hex_to_rgb_u32(p->style.text_color),
                                 1.0f, 0, 0);

        // Start, Edit, Copy, Delete buttons
        canvas_draw_rounded_rect(
            td->canvas, td->width, td->height, timers_row_start_x(td),
            ry + 6, 64, 28, 6.0f,
            td->hover_id == THIT_ROW_START_BASE + r ? accent_hover : accent,
            1.0f, 0, 0);

        canvas_draw_rounded_rect(
            td->canvas, td->width, td->height, timers_row_edit_x(td),
            ry + 6, 58, 28, 6.0f,
            td->hover_id == THIT_ROW_EDIT_BASE + r ? btn_hover : btn_bg,
            1.0f, 1, btn_border);

        canvas_draw_rounded_rect(
            td->canvas, td->width, td->height, timers_row_copy_x(td),
            ry + 6, 56, 28, 6.0f,
            td->hover_id == THIT_ROW_COPY_BASE + r ? btn_hover : btn_bg,
            1.0f, 1, btn_border);

        int del_hov = (td->hover_id == THIT_ROW_DEL_BASE + r);
        canvas_draw_rounded_rect(
            td->canvas, td->width, td->height, timers_row_delete_x(td),
            ry + 6, 26, 28, 6.0f,
            del_hov ? danger_hover : btn_bg,
            1.0f, del_hov ? 0 : 1, btn_border);
    }

    if (presets->count > visible_rows) {
        int track_h = visible_rows * PRESET_ROW_STEP - 6;
        int thumb_h = (track_h * visible_rows) / presets->count;
        if (thumb_h < 22) thumb_h = 22;
        int max_sc = presets->count - visible_rows;
        int thumb_y = PRESET_ROW_Y0 + ((track_h - thumb_h) * td->scroll) / max_sc;
        canvas_draw_rounded_rect(td->canvas, td->width, td->height,
                                 timers_scrollbar_x(td), thumb_y, 5, thumb_h, 2.5f,
                                 0x70707cU, 1.0f, 0, 0);
    }

    canvas_draw_rounded_rect(
        td->canvas, td->width, td->height, timers_close_x(td),
        timers_bottom_y(td), 100, BOTTOM_BAR_H, 7.0f,
        td->hover_id == THIT_CLOSE_BTN ? btn_hover : btn_bg,
        1.0f, 1, btn_border);

    blit_rgb_canvas(d, td->pix, td->gc, td->visual, td->depth,
                    td->canvas, td->width, td->height);

    draw_truncated_text(d, td->draw, &td->col_text, td->font_bold,
                        28, 20, 260, 24, tr(lang, STR_QUICK_TIMER));

    char hh_s[8], mm_s[8], ss_s[8];
    snprintf(hh_s, sizeof(hh_s), "%02d", td->quick_hh);
    snprintf(mm_s, sizeof(mm_s), "%02d", td->quick_mm);
    snprintf(ss_s, sizeof(ss_s), "%02d", td->quick_ss);
    const char *vals[3] = {hh_s, mm_s, ss_s};

    for (int g = 0; g < 3; g++) {
        draw_centered_text(d, td->draw, &td->col_text, td->font_bold,
                           gx[g], 48, 24, 34, "-");
        draw_centered_text(d, td->draw, &td->col_text, td->font_mono,
                           gx[g] + 26, 48, 36, 34, vals[g]);
        draw_centered_text(d, td->draw, &td->col_text, td->font_bold,
                           gx[g] + 64, 48, 24, 34, "+");
    }
    draw_centered_text(d, td->draw, &td->col_muted, td->font_bold,
                       116, 48, 10, 34, ":");
    draw_centered_text(d, td->draw, &td->col_muted, td->font_bold,
                       214, 48, 10, 34, ":");

    draw_centered_text(d, td->draw,
                       can_start ? &td->col_text : &td->col_muted,
                       td->font_bold, timers_quick_start_x(td),
                       48, timers_quick_start_width(td), 34,
                       tr(lang, STR_START));

    draw_truncated_text(d, td->draw, &td->col_muted, td->font_ui,
                        28, 90, 166, 28, tr(lang, STR_SHOW_SECONDS));
    draw_centered_text(d, td->draw,
                       can_add ? &td->col_text : &td->col_muted,
                       td->font_ui, timers_new_preset_x(td),
                       90, 154, 28,
                       tr(lang, STR_NEW_PRESET));

    draw_truncated_text(d, td->draw, &td->col_text, td->font_bold,
                        20, 136, 200, 24, tr(lang, STR_PRESETS));
    draw_centered_text(d, td->draw, &td->col_text, td->font_ui,
                       timers_reset_presets_x(td), 132, 130, 28,
                       tr(lang, STR_RESET_PRESETS));
    char cnt_str[24];
    snprintf(cnt_str, sizeof(cnt_str), "%d / %d",
             presets->count, MAX_TIMER_PRESETS);
    draw_centered_text(d, td->draw, &td->col_muted, td->font_ui,
                       timers_count_x(td), 136, 56, 24, cnt_str);

    for (int r = 0; r < visible_rows; r++) {
        int idx = td->scroll + r;
        if (idx >= presets->count) {
            break;
        }
        const TimerPreset *p = &presets->items[idx];
        int ry = PRESET_ROW_Y0 + r * PRESET_ROW_STEP;

        char dur_s[24];
        format_row_duration(p->duration_sec, dur_s, sizeof(dur_s));
        const char *disp_name = (p->name[0] != '\0') ? p->name : dur_s;

        draw_truncated_text(d, td->draw, &td->col_text, td->font_bold,
                            54, ry, timers_name_width(td),
                            PRESET_ROW_H, disp_name);
        draw_truncated_text(d, td->draw, &td->col_muted, td->font_mono,
                            timers_duration_x(td), ry, 94,
                            PRESET_ROW_H, dur_s);

        draw_centered_text(d, td->draw, &td->col_text, td->font_bold,
                           timers_row_start_x(td), ry + 6, 64, 28,
                           tr(lang, STR_START));
        draw_centered_text(d, td->draw, &td->col_text, td->font_ui,
                           timers_row_edit_x(td), ry + 6, 58, 28,
                           tr(lang, STR_EDIT));
        draw_centered_text(d, td->draw, &td->col_text, td->font_ui,
                           timers_row_copy_x(td), ry + 6, 56, 28,
                           tr(lang, STR_COPY));
        draw_centered_text(d, td->draw, &td->col_text, td->font_bold,
                           timers_row_delete_x(td), ry + 6, 26, 28,
                           "\xc3\x97");
    }

    draw_truncated_text(d, td->draw, &td->col_muted, td->font_ui,
                        20, timers_bottom_y(td), td->width - 144,
                        BOTTOM_BAR_H, tr(lang, STR_TIMERS_HINT));
    draw_centered_text(d, td->draw, &td->col_text, td->font_bold,
                       timers_close_x(td), timers_bottom_y(td),
                       100, BOTTOM_BAR_H, tr(lang, STR_CLOSE));

    XCopyArea(d, td->pix, td->win, td->gc, 0, 0, td->width, td->height, 0, 0);
    XFlush(d);
}

void close_timers_dialog(Display *d, TimersDialog *td) {
    if (td->win == None) {
        return;
    }
    if (td->draw) {
        XftDrawDestroy(td->draw);
        td->draw = NULL;
    }
    if (td->colors_allocated) {
        XftColorFree(d, td->visual, td->cmap, &td->col_text);
        XftColorFree(d, td->visual, td->cmap, &td->col_muted);
        td->colors_allocated = 0;
    }
    if (td->font_ui) {
        XftFontClose(d, td->font_ui);
        td->font_ui = NULL;
    }
    if (td->font_bold) {
        XftFontClose(d, td->font_bold);
        td->font_bold = NULL;
    }
    if (td->font_mono) {
        XftFontClose(d, td->font_mono);
        td->font_mono = NULL;
    }
    if (td->gc) {
        XFreeGC(d, td->gc);
        td->gc = NULL;
    }
    if (td->pix != None) {
        XFreePixmap(d, td->pix);
        td->pix = None;
    }
    free(td->canvas);
    td->canvas = NULL;

    XDestroyWindow(d, td->win);
    td->win = None;
    td->focus = TFOCUS_NONE;
    td->hover_id = THIT_NONE;
    XFlush(d);
}

void timers_dialog_update_lang(Display *d, const EwmhAtoms *atoms,
                               TimersDialog *td, const AppConfig *clock_cfg,
                               const TimerPresetList *presets) {
    if (td->win == None) {
        return;
    }
    ewmh_set_window_title_utf8(d, td->win, atoms,
                               tr(clock_cfg->lang, STR_TIMERS_TITLE_ASCII),
                               tr(clock_cfg->lang, STR_TIMERS_TITLE));
    render_timers_dialog(d, td, clock_cfg, presets);
}

void open_timers_dialog(Display *d, int screen, Window root,
                        const EwmhAtoms *atoms, TimersDialog *td,
                        const AppConfig *clock_cfg,
                        const TimerPresetList *presets) {
    if (td->win != None) {
        XMapRaised(d, td->win);
        XFlush(d);
        return;
    }

    int quick_hh = clock_cfg->quick_hh;
    int quick_mm = clock_cfg->quick_mm;
    int quick_ss = clock_cfg->quick_ss;
    int quick_sec = clock_cfg->quick_show_sec;
    if (quick_hh == 0 && quick_mm == 0 && quick_ss == 0) {
        quick_mm = 5;
        quick_sec = 1;
    }

    timers_dialog_init(td);
    td->quick_hh = quick_hh;
    td->quick_mm = quick_mm;
    td->quick_ss = quick_ss;
    td->quick_show_sec = quick_sec;

    td->visual = DefaultVisual(d, screen);
    td->cmap = DefaultColormap(d, screen);
    td->depth = DefaultDepth(d, screen);
    td->width = timers_clamp_width(clock_cfg->timers_w);
    td->height = timers_clamp_height(clock_cfg->timers_h);

    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);
    int wx = (sw - td->width) / 2;
    int wy = (sh - td->height) / 2;
    if (wx < 20) wx = 20;
    if (wy < 40) wy = 40;

    td->win = XCreateSimpleWindow(d, root, wx, wy,
                                  (unsigned int)td->width,
                                  (unsigned int)td->height,
                                  0, 0, 0x222226UL);

    update_resizable_size_hints(d, td->win,
                                MIN_TIMERS_WIDTH, MIN_TIMERS_HEIGHT);

    XClassHint *ch = XAllocClassHint();
    if (ch) {
        ch->res_name = "xclocktiny";
        ch->res_class = "XClockTiny";
        XSetClassHint(d, td->win, ch);
        XFree(ch);
    }

    Atom dialog_type = atoms->wtype_dialog;
    XChangeProperty(d, td->win, atoms->wm_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&dialog_type, 1);

    unsigned long pid_val = (unsigned long)getpid();
    XChangeProperty(d, td->win, atoms->wm_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    Atom wm_del = atoms->wm_delete;
    XSetWMProtocols(d, td->win, &wm_del, 1);
    ewmh_set_window_title_utf8(d, td->win, atoms,
                               tr(clock_cfg->lang, STR_TIMERS_TITLE_ASCII),
                               tr(clock_cfg->lang, STR_TIMERS_TITLE));

    XSelectInput(d, td->win,
                 ExposureMask | ButtonPressMask | ButtonReleaseMask |
                 PointerMotionMask | KeyPressMask | StructureNotifyMask);

    td->pix = XCreatePixmap(d, td->win,
                            (unsigned int)td->width,
                            (unsigned int)td->height,
                            (unsigned int)td->depth);
    td->gc = XCreateGC(d, td->pix, 0, NULL);
    td->canvas = malloc((size_t)td->width * (size_t)td->height *
                        sizeof(uint32_t));
    td->draw = XftDrawCreate(d, td->pix, td->visual, td->cmap);

    td->font_ui = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);
    td->font_bold = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_BOLD,
        NULL);
    td->font_mono = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Mono",
        FC_FAMILY, XftTypeString, "Cascadia Code",
        FC_FAMILY, XftTypeString, "DejaVu Sans Mono",
        FC_FAMILY, XftTypeString, "monospace",
        FC_SIZE, XftTypeDouble, 11.0,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_BOLD,
        NULL);

    int c1 = alloc_xft_hex_color(d, td->visual, td->cmap, "#f2f2f5", &td->col_text);
    int c2 = alloc_xft_hex_color(d, td->visual, td->cmap, "#a6a6b0", &td->col_muted);
    td->colors_allocated = (c1 && c2);

    if (!td->canvas || !td->draw || !td->font_ui || !td->font_bold ||
        !td->font_mono || !td->colors_allocated) {
        if (c1 && !c2) {
            XftColorFree(d, td->visual, td->cmap, &td->col_text);
        } else if (!c1 && c2) {
            XftColorFree(d, td->visual, td->cmap, &td->col_muted);
        }
        close_timers_dialog(d, td);
        return;
    }

    XMapRaised(d, td->win);
    render_timers_dialog(d, td, clock_cfg, presets);
}

static void clamp_scroll(TimersDialog *td, int count) {
    int visible_rows = timers_visible_rows(td);
    int max_sc = count - visible_rows;
    if (max_sc < 0) max_sc = 0;
    if (td->scroll > max_sc) td->scroll = max_sc;
    if (td->scroll < 0) td->scroll = 0;
}

static void build_quick_preset(const TimersDialog *td,
                               const AppConfig *clock_cfg,
                               TimerPreset *out) {
    int sec = quick_total_seconds(td);
    char auto_name[64];
    format_auto_preset_name(sec, auto_name, sizeof(auto_name));
    timer_preset_init_from_clock(out, clock_cfg, auto_name, sec);
    out->show_seconds = td->quick_show_sec;
}

static int timers_dialog_resize_surface(Display *d, TimersDialog *td,
                                        int width, int height) {
    width = timers_clamp_width(width);
    height = timers_clamp_height(height);
    if (width == td->width && height == td->height) {
        return 1;
    }
    size_t bytes = (size_t)width * (size_t)height * sizeof(uint32_t);
    uint32_t *canvas = malloc(bytes);
    if (!canvas) {
        return 0;
    }
    Pixmap pix = XCreatePixmap(d, td->win, (unsigned int)width,
                               (unsigned int)height,
                               (unsigned int)td->depth);
    if (pix == None) {
        free(canvas);
        return 0;
    }
    XftDrawChange(td->draw, pix);
    if (td->pix != None) {
        XFreePixmap(d, td->pix);
    }
    free(td->canvas);
    td->pix = pix;
    td->canvas = canvas;
    td->width = width;
    td->height = height;
    return 1;
}

int timers_dialog_handle_event(Display *d, TimersDialog *td,
                               const AppConfig *clock_cfg,
                               TimerPresetList *presets,
                               const XEvent *orig_ev,
                               TimerPreset *out_launch_preset,
                               int *out_preset_id) {
    *out_preset_id = 0;
    if (td->win == None) {
        return TIMERS_ACT_NONE;
    }

    XEvent e = *orig_ev;
    int act = TIMERS_ACT_NONE;

    if (e.type == Expose && e.xexpose.count == 0) {
        XCopyArea(d, td->pix, td->win, td->gc, 0, 0,
                  (unsigned int)td->width, (unsigned int)td->height, 0, 0);
        XFlush(d);
        return TIMERS_ACT_NONE;
    }

    if (e.type == ConfigureNotify && e.xconfigure.window == td->win) {
        while (XCheckTypedWindowEvent(d, td->win, ConfigureNotify, &e)) {
        }
        int new_w = timers_clamp_width(e.xconfigure.width);
        int new_h = timers_clamp_height(e.xconfigure.height);
        if (new_w != e.xconfigure.width || new_h != e.xconfigure.height) {
            XResizeWindow(d, td->win, (unsigned int)new_w,
                          (unsigned int)new_h);
        }
        if (new_w != td->width || new_h != td->height) {
            if (!timers_dialog_resize_surface(d, td, new_w, new_h)) {
                XResizeWindow(d, td->win, (unsigned int)td->width,
                              (unsigned int)td->height);
                return TIMERS_ACT_NONE;
            }
            td->hover_id = THIT_NONE;
            td->drag_idx = -1;
            clamp_scroll(td, presets->count);
            render_timers_dialog(d, td, clock_cfg, presets);
            return TIMERS_ACT_SIZE_CHANGED;
        }
        return TIMERS_ACT_NONE;
    }

    if (e.type == MotionNotify) {
        while (XCheckTypedWindowEvent(d, td->win, MotionNotify, &e)) {
        }
        if (td->drag_idx >= 0 && (e.xmotion.state & Button1Mask)) {
            int visible_rows = timers_visible_rows(td);
            int target_r = (e.xmotion.y - PRESET_ROW_Y0) / PRESET_ROW_STEP;
            if (target_r < 0) {
                target_r = 0;
            }
            if (target_r >= visible_rows) {
                target_r = visible_rows - 1;
            }
            int target_idx = td->scroll + target_r;
            if (target_idx >= presets->count) {
                target_idx = presets->count - 1;
            }
            if (td->drag_idx >= 0 && td->drag_idx < presets->count &&
                target_idx >= 0 && target_idx != td->drag_idx) {
                TimerPreset moved = presets->items[td->drag_idx];
                if (target_idx > td->drag_idx) {
                    for (int j = td->drag_idx; j < target_idx; j++) {
                        presets->items[j] = presets->items[j + 1];
                    }
                } else {
                    for (int j = td->drag_idx; j > target_idx; j--) {
                        presets->items[j] = presets->items[j - 1];
                    }
                }
                presets->items[target_idx] = moved;
                td->drag_idx = target_idx;
                td->hover_id = THIT_ROW_BODY_BASE + target_r;
                act |= TIMERS_ACT_PRESETS_DIRTY;
                render_timers_dialog(d, td, clock_cfg, presets);
                return act;
            }
            return TIMERS_ACT_NONE;
        }
        int nh = timers_hit_test(td, presets, e.xmotion.x, e.xmotion.y);
        if (nh != td->hover_id) {
            td->hover_id = nh;
            render_timers_dialog(d, td, clock_cfg, presets);
        }
        return TIMERS_ACT_NONE;
    }

    if (e.type == ButtonRelease) {
        if (td->drag_idx >= 0) {
            td->drag_idx = -1;
            td->hover_id = timers_hit_test(td, presets,
                                           e.xbutton.x, e.xbutton.y);
            render_timers_dialog(d, td, clock_cfg, presets);
        }
        return TIMERS_ACT_NONE;
    }

    if (e.type == ButtonPress) {
        int bx = e.xbutton.x;
        int by = e.xbutton.y;
        unsigned int btn = e.xbutton.button;

        if (btn == Button4 || btn == Button5) {
            int step = (btn == Button4) ? 1 : -1;
            if (e.xbutton.state & ShiftMask) {
                step *= 5;
            }
            if (point_in_rect(bx, by, 28, 44, 88, 42)) {
                td->quick_hh = (td->quick_hh + step + 100) % 100;
                render_timers_dialog(d, td, clock_cfg, presets);
            } else if (point_in_rect(bx, by, 126, 44, 88, 42)) {
                td->quick_mm = (td->quick_mm + step + 60) % 60;
                render_timers_dialog(d, td, clock_cfg, presets);
            } else if (point_in_rect(bx, by, 224, 44, 88, 42)) {
                td->quick_ss = (td->quick_ss + step + 60) % 60;
                render_timers_dialog(d, td, clock_cfg, presets);
            } else if (by >= PRESET_ROW_Y0 - 10) {
                int ns = td->scroll - ((btn == Button4) ? 1 : -1);
                td->scroll = ns;
                clamp_scroll(td, presets->count);
                render_timers_dialog(d, td, clock_cfg, presets);
            }
            return TIMERS_ACT_NONE;
        }

        if (btn != Button1) {
            return TIMERS_ACT_NONE;
        }

        int hit = timers_hit_test(td, presets, bx, by);
        int visible_rows = timers_visible_rows(td);
        td->focus = TFOCUS_NONE;
        td->typed_digits = 0;

        if (hit == THIT_HH_DEC) {
            td->quick_hh = (td->quick_hh + 99) % 100;
        } else if (hit == THIT_HH_INC) {
            td->quick_hh = (td->quick_hh + 1) % 100;
        } else if (hit == THIT_HH_BOX) {
            td->focus = TFOCUS_HH;
        } else if (hit == THIT_MM_DEC) {
            td->quick_mm = (td->quick_mm + 59) % 60;
        } else if (hit == THIT_MM_INC) {
            td->quick_mm = (td->quick_mm + 1) % 60;
        } else if (hit == THIT_MM_BOX) {
            td->focus = TFOCUS_MM;
        } else if (hit == THIT_SS_DEC) {
            td->quick_ss = (td->quick_ss + 59) % 60;
        } else if (hit == THIT_SS_INC) {
            td->quick_ss = (td->quick_ss + 1) % 60;
        } else if (hit == THIT_SS_BOX) {
            td->focus = TFOCUS_SS;
        } else if (hit == THIT_QUICK_SEC_TOGGLE) {
            td->quick_show_sec = !td->quick_show_sec;
        } else if (hit == THIT_QUICK_START && quick_total_seconds(td) > 0) {
            build_quick_preset(td, clock_cfg, out_launch_preset);
            act |= TIMERS_ACT_START_TIMER;
        } else if (hit == THIT_NEW_PRESET &&
                   quick_total_seconds(td) > 0 &&
                   presets->count < MAX_TIMER_PRESETS) {
            TimerPreset *np = &presets->items[presets->count++];
            build_quick_preset(td, clock_cfg, np);
            np->id = presets->next_id++;
            clamp_scroll(td, presets->count);
            if (presets->count > visible_rows) {
                td->scroll = presets->count - visible_rows;
            }
            act |= TIMERS_ACT_PRESETS_DIRTY;
        } else if (hit == THIT_RESET_PRESETS) {
            int next_id = presets->next_id;
            if (next_id < 1) {
                next_id = 1;
            }
            init_default_timer_presets(presets, clock_cfg);
            for (int i = 0; i < presets->count; i++) {
                presets->items[i].id = next_id++;
            }
            presets->next_id = next_id;
            td->scroll = 0;
            td->drag_idx = -1;
            td->hover_id = THIT_NONE;
            act |= TIMERS_ACT_PRESETS_DIRTY | TIMERS_ACT_RESET_PRESETS;
        } else if (hit >= THIT_ROW_BODY_BASE &&
                   hit < THIT_ROW_BODY_BASE + visible_rows) {
            int idx = td->scroll + (hit - THIT_ROW_BODY_BASE);
            if (idx >= 0 && idx < presets->count) {
                td->drag_idx = idx;
                td->hover_id = hit;
            }
        } else if (hit >= THIT_ROW_START_BASE &&
                   hit < THIT_ROW_START_BASE + visible_rows) {
            int idx = td->scroll + (hit - THIT_ROW_START_BASE);
            if (idx >= 0 && idx < presets->count) {
                *out_launch_preset = presets->items[idx];
                act |= TIMERS_ACT_START_TIMER;
            }
        } else if (hit >= THIT_ROW_EDIT_BASE &&
                   hit < THIT_ROW_EDIT_BASE + visible_rows) {
            int idx = td->scroll + (hit - THIT_ROW_EDIT_BASE);
            if (idx >= 0 && idx < presets->count) {
                *out_preset_id = presets->items[idx].id;
                act |= TIMERS_ACT_EDIT_PRESET;
            }
        } else if (hit >= THIT_ROW_COPY_BASE &&
                   hit < THIT_ROW_COPY_BASE + visible_rows) {
            int idx = td->scroll + (hit - THIT_ROW_COPY_BASE);
            if (idx >= 0 && idx < presets->count &&
                presets->count < MAX_TIMER_PRESETS) {
                TimerPreset copy = presets->items[idx];
                copy.id = presets->next_id++;
                copy.has_saved_pos = 0;
                for (int j = presets->count; j > idx + 1; j--) {
                    presets->items[j] = presets->items[j - 1];
                }
                presets->items[idx + 1] = copy;
                presets->count++;
                act |= TIMERS_ACT_PRESETS_DIRTY;
            }
        } else if (hit >= THIT_ROW_DEL_BASE &&
                   hit < THIT_ROW_DEL_BASE + visible_rows) {
            int idx = td->scroll + (hit - THIT_ROW_DEL_BASE);
            if (idx >= 0 && idx < presets->count) {
                *out_preset_id = presets->items[idx].id;
                for (int j = idx; j < presets->count - 1; j++) {
                    presets->items[j] = presets->items[j + 1];
                }
                presets->count--;
                clamp_scroll(td, presets->count);
                td->hover_id = THIT_NONE;
                act |= TIMERS_ACT_PRESETS_DIRTY | TIMERS_ACT_DELETED_PRESET;
            }
        } else if (hit == THIT_CLOSE_BTN) {
            close_timers_dialog(d, td);
            return TIMERS_ACT_NONE;
        }

        render_timers_dialog(d, td, clock_cfg, presets);
        return act;
    }

    if (e.type == KeyPress) {
        char kbuf[16] = "";
        KeySym ks = NoSymbol;
        int klen = XLookupString(&e.xkey, kbuf, sizeof(kbuf) - 1, &ks, NULL);

        if (ks == XK_Escape) {
            if (td->focus != TFOCUS_NONE) {
                td->focus = TFOCUS_NONE;
                td->typed_digits = 0;
                render_timers_dialog(d, td, clock_cfg, presets);
            } else {
                close_timers_dialog(d, td);
            }
            return TIMERS_ACT_NONE;
        }

        if (ks == XK_Return || ks == XK_KP_Enter) {
            if (quick_total_seconds(td) > 0) {
                build_quick_preset(td, clock_cfg, out_launch_preset);
                return TIMERS_ACT_START_TIMER;
            }
            return TIMERS_ACT_NONE;
        }

        if (ks == XK_Tab && td->focus != TFOCUS_NONE) {
            td->focus = (td->focus == TFOCUS_HH)
                            ? TFOCUS_MM
                            : ((td->focus == TFOCUS_MM) ? TFOCUS_SS : TFOCUS_HH);
            td->typed_digits = 0;
            render_timers_dialog(d, td, clock_cfg, presets);
            return TIMERS_ACT_NONE;
        }

        if (td->focus != TFOCUS_NONE) {
            int *field = (td->focus == TFOCUS_HH)
                             ? &td->quick_hh
                             : ((td->focus == TFOCUS_MM) ? &td->quick_mm
                                                         : &td->quick_ss);
            int limit = (td->focus == TFOCUS_HH) ? 99 : 59;

            if (ks == XK_BackSpace) {
                *field /= 10;
                if (td->typed_digits > 0) td->typed_digits--;
                render_timers_dialog(d, td, clock_cfg, presets);
            } else if (ks == XK_Up) {
                *field = (*field + 1) % (limit + 1);
                render_timers_dialog(d, td, clock_cfg, presets);
            } else if (ks == XK_Down) {
                *field = (*field + limit) % (limit + 1);
                render_timers_dialog(d, td, clock_cfg, presets);
            } else if (klen > 0 && isdigit((unsigned char)kbuf[0])) {
                int digit = kbuf[0] - '0';
                int nv = (td->typed_digits == 0) ? digit : ((*field % 10) * 10 + digit);
                if (nv > limit) {
                    nv = digit;
                }
                *field = nv;
                td->typed_digits = (td->typed_digits + 1) % 2;
                render_timers_dialog(d, td, clock_cfg, presets);
            }
        }
    }

    return TIMERS_ACT_NONE;
}
