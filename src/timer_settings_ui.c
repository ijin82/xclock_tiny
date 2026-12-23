#define _DEFAULT_SOURCE

#include "timer_settings_ui.h"
#include "config.h"
#include "i18n.h"
#include "render.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <ctype.h>
#include <fontconfig/fontconfig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define TS_DROPDOWN_ROWS  6
#define TS_DROPDOWN_ROW_H 28
#define SWATCH_COUNT 12
#define SWATCH_X0 172
#define SWATCH_STEP 35
#define SWATCH_W 28
#define TSET_SHIFT (TSET_W - 468)

static const char *const k_ts_text_swatches[SWATCH_COUNT] = {
    "#10b981", "#d8dee9", "#ffd166", "#06d6a0",
    "#4cc9f0", "#ff6b6b", "#c77dff", "#111111",
    "#f4a261", "#90be6d", "#8ecae6", "#b8a1e3"
};

static const char *const k_ts_bg_swatches[SWATCH_COUNT] = {
    "#000000", "#1e1e2e", "#242933", "#0f2942",
    "#1b3329", "#3b1c32", "#3d2b1f", "#f2f2f5",
    "#2a2233", "#1f3330", "#34331f", "#3a2a2a"
};

enum {
    TSHIT_NONE = 0,
    TSHIT_NAME_BOX,
    TSHIT_HH_DEC,
    TSHIT_HH_BOX,
    TSHIT_HH_INC,
    TSHIT_MM_DEC,
    TSHIT_MM_BOX,
    TSHIT_MM_INC,
    TSHIT_SS_DEC,
    TSHIT_SS_BOX,
    TSHIT_SS_INC,
    TSHIT_SHOW_NAME_TOGGLE,
    TSHIT_SHOW_SEC_TOGGLE,
    TSHIT_NOTIFY_TOGGLE,
    TSHIT_SHOW_TOOLTIP_TOGGLE,
    TSHIT_MSG_BOX,
    TSHIT_FONT_PREV,
    TSHIT_FONT_BOX,
    TSHIT_FONT_NEXT,
    TSHIT_SIZE_DEC,
    TSHIT_SIZE_INC,
    TSHIT_TEXT_COLOR_SQUARE,
    TSHIT_BG_COLOR_SQUARE,
    TSHIT_TEXT_HEX,
    TSHIT_BG_HEX,
    TSHIT_OPACITY_DEC,
    TSHIT_OPACITY_INC,
    TSHIT_COPY_CLOCK_BTN,
    TSHIT_CLOSE_BTN,
    TSHIT_TEXT_SWATCH_BASE = 100,
    TSHIT_BG_SWATCH_BASE   = 200
};

void timer_settings_dialog_init(TimerSettingsDialog *tsd) {
    memset(tsd, 0, sizeof(*tsd));
    tsd->win = None;
    tsd->pix = None;
    tsd->target_active_idx = -1;
    tsd->dropdown_hover = -1;
    text_edit_init(&tsd->edit, NULL);
    tsd->hex.target = NULL;
    tsd->hex.changed = 0;
}

static int point_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    return (px >= rx && px < rx + rw && py >= ry && py < ry + rh);
}

static int tset_hit_test(const TimerSettingsDialog *tsd, int x, int y) {
    if (tsd->dropdown_open) {
        return TSHIT_NONE;
    }

    if (point_in_rect(x, y, (172 + TSET_SHIFT), 18, 276, 30)) return TSHIT_NAME_BOX;

    if (point_in_rect(x, y, (172 + TSET_SHIFT), 58, 24, 32)) return TSHIT_HH_DEC;
    if (point_in_rect(x, y, (198 + TSET_SHIFT), 58, 34, 32)) return TSHIT_HH_BOX;
    if (point_in_rect(x, y, (234 + TSET_SHIFT), 58, 24, 32)) return TSHIT_HH_INC;

    if (point_in_rect(x, y, (267 + TSET_SHIFT), 58, 24, 32)) return TSHIT_MM_DEC;
    if (point_in_rect(x, y, (293 + TSET_SHIFT), 58, 34, 32)) return TSHIT_MM_BOX;
    if (point_in_rect(x, y, (329 + TSET_SHIFT), 58, 24, 32)) return TSHIT_MM_INC;

    if (point_in_rect(x, y, (362 + TSET_SHIFT), 58, 24, 32)) return TSHIT_SS_DEC;
    if (point_in_rect(x, y, (388 + TSET_SHIFT), 58, 34, 32)) return TSHIT_SS_BOX;
    if (point_in_rect(x, y, (424 + TSET_SHIFT), 58, 24, 32)) return TSHIT_SS_INC;

    if (point_in_rect(x, y, (390 + TSET_SHIFT), 100, 58, 28)) return TSHIT_SHOW_NAME_TOGGLE;
    if (point_in_rect(x, y, (390 + TSET_SHIFT), 138, 58, 28)) return TSHIT_SHOW_SEC_TOGGLE;
    if (point_in_rect(x, y, (390 + TSET_SHIFT), 176, 58, 28)) return TSHIT_NOTIFY_TOGGLE;
    if (point_in_rect(x, y, (390 + TSET_SHIFT), 214, 58, 28)) return TSHIT_SHOW_TOOLTIP_TOGGLE;
    if (point_in_rect(x, y, (172 + TSET_SHIFT), 252, 276, 30)) return TSHIT_MSG_BOX;

    if (point_in_rect(x, y, (172 + TSET_SHIFT), 296, 32, 32)) return TSHIT_FONT_PREV;
    if (point_in_rect(x, y, (208 + TSET_SHIFT), 296, 204, 32)) return TSHIT_FONT_BOX;
    if (point_in_rect(x, y, (416 + TSET_SHIFT), 296, 32, 32)) return TSHIT_FONT_NEXT;

    if (point_in_rect(x, y, (314 + TSET_SHIFT), 338, 34, 32)) return TSHIT_SIZE_DEC;
    if (point_in_rect(x, y, (414 + TSET_SHIFT), 338, 34, 32)) return TSHIT_SIZE_INC;

    if (point_in_rect(x, y, (353 + TSET_SHIFT), 389, 16, 16)) return TSHIT_TEXT_COLOR_SQUARE;
    if (point_in_rect(x, y, (346 + TSET_SHIFT), 382, 102, 30)) return TSHIT_TEXT_HEX;
    for (int i = 0; i < SWATCH_COUNT; i++) {
        if (point_in_rect(x, y, SWATCH_X0 + i * SWATCH_STEP, 416,
                          SWATCH_W, 22)) {
            return TSHIT_TEXT_SWATCH_BASE + i;
        }
    }

    if (point_in_rect(x, y, (353 + TSET_SHIFT), 457, 16, 16)) return TSHIT_BG_COLOR_SQUARE;
    if (point_in_rect(x, y, (346 + TSET_SHIFT), 450, 102, 30)) return TSHIT_BG_HEX;
    for (int i = 0; i < SWATCH_COUNT; i++) {
        if (point_in_rect(x, y, SWATCH_X0 + i * SWATCH_STEP, 484,
                          SWATCH_W, 22)) {
            return TSHIT_BG_SWATCH_BASE + i;
        }
    }

    if (point_in_rect(x, y, (314 + TSET_SHIFT), 520, 34, 30)) return TSHIT_OPACITY_DEC;
    if (point_in_rect(x, y, (414 + TSET_SHIFT), 520, 34, 30)) return TSHIT_OPACITY_INC;

    if (point_in_rect(x, y, 20, 562, 172, 32)) return TSHIT_COPY_CLOCK_BTN;
    if (point_in_rect(x, y, (350 + TSET_SHIFT), 562, 98, 32)) return TSHIT_CLOSE_BTN;

    return TSHIT_NONE;
}

static void sync_tset_font_index(TimerSettingsDialog *tsd) {
    tsd->font_idx = -1;
    for (int i = 0; i < tsd->font_count; i++) {
        if (strcasecmp(tsd->fonts[i], tsd->working.style.font_family) == 0) {
            tsd->font_idx = i;
            break;
        }
    }
}

static void sync_duration_to_working(TimerSettingsDialog *tsd) {
    int total = tsd->dur_hh * 3600 + tsd->dur_mm * 60 + tsd->dur_ss;
    if (total < 1) {
        total = 1;
        tsd->dur_ss = 1;
    }
    tsd->working.duration_sec = total;
}

static int edit_field_focused(const TimerSettingsDialog *tsd) {
    return tsd->focus == TS_FOCUS_NAME || tsd->focus == TS_FOCUS_MSG;
}

static int edit_any_text_focused(const TimerSettingsDialog *tsd) {
    return edit_field_focused(tsd) ||
           tsd->focus == TS_FOCUS_TEXT_HEX ||
           tsd->focus == TS_FOCUS_BG_HEX;
}

static void draw_switch_pill(uint32_t *canvas, int x, int y, int on,
                             int hovered, uint32_t accent) {
    uint32_t bg = on ? accent : (hovered ? 0x52525cU : 0x45454eU);
    canvas_draw_rounded_rect(canvas, TSET_W, TSET_H, x, y, 58, 28, 14.0f,
                             bg, 1.0f, 0, 0);
    int kx = on ? (x + 58 - 22 - 3) : (x + 3);
    canvas_draw_rounded_rect(canvas, TSET_W, TSET_H, kx, y + 3, 22, 22, 11.0f,
                             0xffffffU, 1.0f, 0, 0);
}

void render_timer_settings_dialog(Display *d, TimerSettingsDialog *tsd,
                                  UiLang lang) {
    if (tsd->win == None || !tsd->canvas) {
        return;
    }

    const TimerPreset *p = &tsd->working;
    const VisualStyle *st = &p->style;

    for (int i = 0; i < TSET_W * TSET_H; i++) {
        tsd->canvas[i] = 0x222226U;
    }
    if (edit_field_focused(tsd)) {
        text_edit_update_scroll(&tsd->edit, d, tsd->font_ui, 256);
    } else if (tsd->focus == TS_FOCUS_TEXT_HEX ||
               tsd->focus == TS_FOCUS_BG_HEX) {
        text_edit_update_scroll(&tsd->edit, d, tsd->font_mono, 70);
    }

    const uint32_t btn_bg = 0x323238U;
    const uint32_t btn_hover = 0x42424aU;
    const uint32_t btn_border = 0x484852U;
    const uint32_t input_bg = 0x26262cU;
    const uint32_t accent = 0x3584e4U;

    // Row 1: Name text input
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (172 + TSET_SHIFT), 18, 276, 30, 7.0f, input_bg, 1.0f, 1,
                             tsd->focus == TS_FOCUS_NAME ? accent : btn_border);

    // Row 2: Duration HH : MM : SS
    int gx[3] = {(172 + TSET_SHIFT), (267 + TSET_SHIFT), (362 + TSET_SHIFT)};
    int dec_h[3] = {TSHIT_HH_DEC, TSHIT_MM_DEC, TSHIT_SS_DEC};
    int box_h[3] = {TSHIT_HH_BOX, TSHIT_MM_BOX, TSHIT_SS_BOX};
    int inc_h[3] = {TSHIT_HH_INC, TSHIT_MM_INC, TSHIT_SS_INC};
    TimerSetFocus dfoc[3] = {TS_FOCUS_HH, TS_FOCUS_MM, TS_FOCUS_SS};

    for (int g = 0; g < 3; g++) {
        canvas_draw_rounded_rect(
            tsd->canvas, TSET_W, TSET_H, gx[g], 58, 24, 32, 6.0f,
            tsd->hover_id == dec_h[g] ? btn_hover : btn_bg, 1.0f, 1, btn_border);
        canvas_draw_rounded_rect(
            tsd->canvas, TSET_W, TSET_H, gx[g] + 26, 58, 34, 32, 6.0f,
            tsd->hover_id == box_h[g] ? 0x2c2c34U : input_bg, 1.0f, 1,
            tsd->focus == dfoc[g] ? accent : btn_border);
        canvas_draw_rounded_rect(
            tsd->canvas, TSET_W, TSET_H, gx[g] + 62, 58, 24, 32, 6.0f,
            tsd->hover_id == inc_h[g] ? btn_hover : btn_bg, 1.0f, 1, btn_border);
    }

    // Row 3, 4, 5: Switches + Notification Message input
    draw_switch_pill(tsd->canvas, (390 + TSET_SHIFT), 100, p->show_name,
                     tsd->hover_id == TSHIT_SHOW_NAME_TOGGLE, accent);
    draw_switch_pill(tsd->canvas, (390 + TSET_SHIFT), 138, p->show_seconds,
                     tsd->hover_id == TSHIT_SHOW_SEC_TOGGLE, accent);
    draw_switch_pill(tsd->canvas, (390 + TSET_SHIFT), 176, p->notify,
                     tsd->hover_id == TSHIT_NOTIFY_TOGGLE, accent);
    draw_switch_pill(tsd->canvas, (390 + TSET_SHIFT), 214, p->show_tooltip,
                     tsd->hover_id == TSHIT_SHOW_TOOLTIP_TOGGLE, accent);

    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (172 + TSET_SHIFT), 252, 276, 30, 7.0f, input_bg, 1.0f, 1,
                             tsd->focus == TS_FOCUS_MSG ? accent : btn_border);

    // Row 6: Font Family
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (172 + TSET_SHIFT), 296, 32, 32, 7.0f,
                             tsd->hover_id == TSHIT_FONT_PREV ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (208 + TSET_SHIFT), 296, 204, 32, 7.0f,
                             tsd->hover_id == TSHIT_FONT_BOX ? btn_hover : btn_bg,
                             1.0f, 1, tsd->dropdown_open ? accent : btn_border);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (416 + TSET_SHIFT), 296, 32, 32, 7.0f,
                             tsd->hover_id == TSHIT_FONT_NEXT ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Row 7: Font Size
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (314 + TSET_SHIFT), 338, 34, 32, 7.0f,
                             tsd->hover_id == TSHIT_SIZE_DEC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (352 + TSET_SHIFT), 338, 58, 32, 7.0f, input_bg, 1.0f, 1, 0x3b3b42U);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (414 + TSET_SHIFT), 338, 34, 32, 7.0f,
                             tsd->hover_id == TSHIT_SIZE_INC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Row 8: Text Color
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (346 + TSET_SHIFT), 382, 102, 30, 7.0f, input_bg, 1.0f, 1,
                             tsd->focus == TS_FOCUS_TEXT_HEX ? accent : btn_border);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (353 + TSET_SHIFT), 389, 16, 16, 5.0f,
                             hex_to_rgb_u32(st->text_color), 1.0f, 1,
                             tsd->hover_id == TSHIT_TEXT_COLOR_SQUARE
                                 ? accent
                                 : 0x606068U);
    for (int i = 0; i < SWATCH_COUNT; i++) {
        int sx = SWATCH_X0 + i * SWATCH_STEP;
        int sel = (strcasecmp(st->text_color, k_ts_text_swatches[i]) == 0);
        int hov = (tsd->hover_id == TSHIT_TEXT_SWATCH_BASE + i);
        if (sel || hov) {
            canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                                     sx - 2, 414, SWATCH_W + 4, 26, 7.0f,
                                     sel ? accent : 0x686872U, 1.0f, 0, 0);
        }
        canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                                 sx, 416, SWATCH_W, 22, 5.0f,
                                 hex_to_rgb_u32(k_ts_text_swatches[i]),
                                 1.0f, 1, 0x484850U);
    }

    // Row 9: Background Color
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (346 + TSET_SHIFT), 450, 102, 30, 7.0f, input_bg, 1.0f, 1,
                             tsd->focus == TS_FOCUS_BG_HEX ? accent : btn_border);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (353 + TSET_SHIFT), 457, 16, 16, 5.0f,
                             hex_to_rgb_u32(st->bg_color), 1.0f, 1,
                             tsd->hover_id == TSHIT_BG_COLOR_SQUARE
                                 ? accent
                                 : 0x606068U);
    for (int i = 0; i < SWATCH_COUNT; i++) {
        int sx = SWATCH_X0 + i * SWATCH_STEP;
        int sel = (strcasecmp(st->bg_color, k_ts_bg_swatches[i]) == 0);
        int hov = (tsd->hover_id == TSHIT_BG_SWATCH_BASE + i);
        if (sel || hov) {
            canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                                     sx - 2, 482, SWATCH_W + 4, 26, 7.0f,
                                     sel ? accent : 0x686872U, 1.0f, 0, 0);
        }
        canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                                 sx, 484, SWATCH_W, 22, 5.0f,
                                 hex_to_rgb_u32(k_ts_bg_swatches[i]),
                                 1.0f, 1, 0x484850U);
    }

    // Row 10: Opacity
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (314 + TSET_SHIFT), 520, 34, 30, 7.0f,
                             tsd->hover_id == TSHIT_OPACITY_DEC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (352 + TSET_SHIFT), 520, 58, 30, 7.0f, input_bg, 1.0f, 1, 0x3b3b42U);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (414 + TSET_SHIFT), 520, 34, 30, 7.0f,
                             tsd->hover_id == TSHIT_OPACITY_INC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Bottom buttons
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             20, 562, 172, 32, 7.0f,
                             tsd->hover_id == TSHIT_COPY_CLOCK_BTN ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                             (350 + TSET_SHIFT), 562, 98, 32, 7.0f,
                             tsd->hover_id == TSHIT_CLOSE_BTN ? 0x4892eeU : accent,
                             1.0f, 0, 0);

    // Font dropdown overlay (y = 331..507)
    if (tsd->dropdown_open) {
        int dd_h = TS_DROPDOWN_ROWS * TS_DROPDOWN_ROW_H + 8;
        canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                                 (172 + TSET_SHIFT), 331, 276, dd_h, 9.0f,
                                 0x2a2a30U, 0.99f, 1, accent);
        for (int r = 0; r < TS_DROPDOWN_ROWS; r++) {
            int idx = tsd->dropdown_scroll + r;
            if (idx >= tsd->font_count) break;
            int ry = 335 + r * TS_DROPDOWN_ROW_H;
            if (idx == tsd->font_idx || r == tsd->dropdown_hover) {
                uint32_t hl = (r == tsd->dropdown_hover) ? accent : 0x3a3a44U;
                canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                                         (176 + TSET_SHIFT), ry, 258, TS_DROPDOWN_ROW_H - 2,
                                         6.0f, hl, 1.0f, 0, 0);
            }
        }
        if (tsd->font_count > TS_DROPDOWN_ROWS) {
            int track_h = dd_h - 12;
            int thumb_h = (track_h * TS_DROPDOWN_ROWS) / tsd->font_count;
            if (thumb_h < 18) thumb_h = 18;
            int max_sc = tsd->font_count - TS_DROPDOWN_ROWS;
            int thumb_y = 337 + ((track_h - thumb_h) * tsd->dropdown_scroll) / max_sc;
            canvas_draw_rounded_rect(tsd->canvas, TSET_W, TSET_H,
                                     (439 + TSET_SHIFT), thumb_y, 5, thumb_h, 2.5f,
                                     0x70707cU, 1.0f, 0, 0);
        }
    }

    if (tsd->focus == TS_FOCUS_NAME) {
        text_edit_draw_selection(&tsd->edit, d, tsd->font_ui,
                                 tsd->canvas, TSET_W, TSET_H,
                                 (182 + TSET_SHIFT), 18, 256, 30, 0x3584e4U);
    } else if (tsd->focus == TS_FOCUS_MSG) {
        text_edit_draw_selection(&tsd->edit, d, tsd->font_ui,
                                 tsd->canvas, TSET_W, TSET_H,
                                 (182 + TSET_SHIFT), 252, 256, 30, 0x3584e4U);
    } else if (tsd->focus == TS_FOCUS_TEXT_HEX) {
        text_edit_draw_selection(&tsd->edit, d, tsd->font_mono,
                                 tsd->canvas, TSET_W, TSET_H,
                                 (375 + TSET_SHIFT), 382, 70, 30, 0x3584e4U);
    } else if (tsd->focus == TS_FOCUS_BG_HEX) {
        text_edit_draw_selection(&tsd->edit, d, tsd->font_mono,
                                 tsd->canvas, TSET_W, TSET_H,
                                 (375 + TSET_SHIFT), 450, 70, 30, 0x3584e4U);
    }

    blit_rgb_canvas(d, tsd->pix, tsd->gc, tsd->visual, tsd->depth,
                    tsd->canvas, TSET_W, TSET_H);

    // Left column labels
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 18, 148, 30, tr(lang, STR_PRESET_NAME));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 58, 148, 32, tr(lang, STR_DURATION));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 100, 300, 28, tr(lang, STR_SHOW_NAME));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 138, 300, 28, tr(lang, STR_SHOW_SECONDS));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 176, 300, 28, tr(lang, STR_NOTIFICATION));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 214, 300, 28, tr(lang, STR_SHOW_TOOLTIP));
    draw_truncated_text(d, tsd->draw, &tsd->col_muted, tsd->font_ui,
                        20, 252, 148, 30, tr(lang, STR_MESSAGE));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 296, 148, 32, tr(lang, STR_FONT_FAMILY));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 338, 148, 32, tr(lang, STR_FONT_SIZE));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 382, 148, 30, tr(lang, STR_TEXT_COLOR));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 450, 148, 30, tr(lang, STR_BACKGROUND));
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                        20, 520, 148, 30, tr(lang, STR_OPACITY));

    // Row 1: Name text
    if (tsd->focus == TS_FOCUS_NAME) {
        text_edit_draw(&tsd->edit, d, tsd->draw, &tsd->col_text,
                       tsd->font_ui, (182 + TSET_SHIFT), 18, 256, 30);
    } else {
        draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_ui,
                            (182 + TSET_SHIFT), 18, 256, 30, p->name);
    }

    // Row 2: Duration HH:MM:SS
    char hs[8], ms[8], ss[8];
    snprintf(hs, sizeof(hs), "%02d", tsd->dur_hh);
    snprintf(ms, sizeof(ms), "%02d", tsd->dur_mm);
    snprintf(ss, sizeof(ss), "%02d", tsd->dur_ss);
    const char *dvals[3] = {hs, ms, ss};
    for (int g = 0; g < 3; g++) {
        draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                           gx[g], 58, 24, 32, "-");
        draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_mono,
                           gx[g] + 26, 58, 34, 32, dvals[g]);
        draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                           gx[g] + 62, 58, 24, 32, "+");
    }
    draw_centered_text(d, tsd->draw, &tsd->col_muted, tsd->font_bold,
                       (258 + TSET_SHIFT), 58, 9, 32, ":");
    draw_centered_text(d, tsd->draw, &tsd->col_muted, tsd->font_bold,
                       (353 + TSET_SHIFT), 58, 9, 32, ":");

    // Row 3, 4, 5 captions & custom message
    draw_truncated_text(d, tsd->draw, &tsd->col_muted, tsd->font_ui,
                        (344 + TSET_SHIFT), 100, 42, 28,
                        tr(lang, p->show_name ? STR_ON : STR_OFF));
    draw_truncated_text(d, tsd->draw, &tsd->col_muted, tsd->font_ui,
                        (344 + TSET_SHIFT), 138, 42, 28,
                        tr(lang, p->show_seconds ? STR_ON : STR_OFF));
    draw_truncated_text(d, tsd->draw, &tsd->col_muted, tsd->font_ui,
                        (344 + TSET_SHIFT), 176, 42, 28,
                        tr(lang, p->notify ? STR_ON : STR_OFF));
    draw_truncated_text(d, tsd->draw, &tsd->col_muted, tsd->font_ui,
                        (344 + TSET_SHIFT), 214, 42, 28,
                        tr(lang, p->show_tooltip ? STR_ON : STR_OFF));

    if (p->notify_msg[0] == '\0' && tsd->focus != TS_FOCUS_MSG) {
        draw_truncated_text(d, tsd->draw, &tsd->col_muted, tsd->font_ui,
                            (182 + TSET_SHIFT), 252, 256, 30, tr(lang, STR_AUTO_MSG));
    } else if (tsd->focus == TS_FOCUS_MSG) {
        text_edit_draw(&tsd->edit, d, tsd->draw, &tsd->col_text,
                       tsd->font_ui, (182 + TSET_SHIFT), 252, 256, 30);
    } else {
        draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_ui,
                            (182 + TSET_SHIFT), 252, 256, 30, p->notify_msg);
    }

    // Row 6: Font Family
    draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                       (172 + TSET_SHIFT), 296, 32, 32, "<");
    draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_ui,
                        (218 + TSET_SHIFT), 296, 186, 32, st->font_family);
    draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                       (416 + TSET_SHIFT), 296, 32, 32, ">");

    if (!tsd->dropdown_open) {
        char sz_s[16];
        snprintf(sz_s, sizeof(sz_s), "%d", st->font_size);
        draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                           (314 + TSET_SHIFT), 338, 34, 32, "-");
        draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_ui,
                           (352 + TSET_SHIFT), 338, 58, 32, sz_s);
        draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                           (414 + TSET_SHIFT), 338, 34, 32, "+");

        if (tsd->focus == TS_FOCUS_TEXT_HEX) {
            text_edit_draw(&tsd->edit, d, tsd->draw, &tsd->col_text,
                           tsd->font_mono, (375 + TSET_SHIFT), 382, 70, 30);
        } else {
            draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_mono,
                                (375 + TSET_SHIFT), 382, 70, 30,
                                tsd->text_hex_buf);
        }
        if (tsd->focus == TS_FOCUS_BG_HEX) {
            text_edit_draw(&tsd->edit, d, tsd->draw, &tsd->col_text,
                           tsd->font_mono, (375 + TSET_SHIFT), 450, 70, 30);
        } else {
            draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_mono,
                                (375 + TSET_SHIFT), 450, 70, 30,
                                tsd->bg_hex_buf);
        }
    } else {
        for (int r = 0; r < TS_DROPDOWN_ROWS; r++) {
            int idx = tsd->dropdown_scroll + r;
            if (idx >= tsd->font_count) break;
            int ry = 335 + r * TS_DROPDOWN_ROW_H;
            draw_truncated_text(d, tsd->draw, &tsd->col_text, tsd->font_ui,
                                (186 + TSET_SHIFT), ry, 244, TS_DROPDOWN_ROW_H - 2,
                                tsd->fonts[idx]);
        }
    }

    // Row 10: Opacity (below dropdown)
    char op_s[16];
    snprintf(op_s, sizeof(op_s), "%d%%", st->opacity_pct);
    draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                       (314 + TSET_SHIFT), 520, 34, 30, "-");
    draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_ui,
                       (352 + TSET_SHIFT), 520, 58, 30, op_s);
    draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                       (414 + TSET_SHIFT), 520, 34, 30, "+");

    // Bottom buttons
    draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_ui,
                       20, 562, 172, 32, tr(lang, STR_COPY_CLOCK_STYLE));
    draw_centered_text(d, tsd->draw, &tsd->col_text, tsd->font_bold,
                       (350 + TSET_SHIFT), 562, 98, 32, tr(lang, STR_CLOSE));

    XCopyArea(d, tsd->pix, tsd->win, tsd->gc, 0, 0, TSET_W, TSET_H, 0, 0);
    XFlush(d);
}

void close_timer_settings_dialog(Display *d, TimerSettingsDialog *tsd) {
    if (tsd->win == None) {
        return;
    }
    text_edit_unbind(&tsd->edit);
    tsd->hex.changed = 0;
    if (tsd->xic) {
        XDestroyIC(tsd->xic);
        tsd->xic = NULL;
    }
    if (tsd->xim) {
        XCloseIM(tsd->xim);
        tsd->xim = NULL;
    }
    if (tsd->draw) {
        XftDrawDestroy(tsd->draw);
        tsd->draw = NULL;
    }
    if (tsd->colors_allocated) {
        XftColorFree(d, tsd->visual, tsd->cmap, &tsd->col_text);
        XftColorFree(d, tsd->visual, tsd->cmap, &tsd->col_muted);
        tsd->colors_allocated = 0;
    }
    if (tsd->font_ui) {
        XftFontClose(d, tsd->font_ui);
        tsd->font_ui = NULL;
    }
    if (tsd->font_bold) {
        XftFontClose(d, tsd->font_bold);
        tsd->font_bold = NULL;
    }
    if (tsd->font_mono) {
        XftFontClose(d, tsd->font_mono);
        tsd->font_mono = NULL;
    }
    if (tsd->gc) {
        XFreeGC(d, tsd->gc);
        tsd->gc = NULL;
    }
    if (tsd->pix != None) {
        XFreePixmap(d, tsd->pix);
        tsd->pix = None;
    }
    free(tsd->canvas);
    tsd->canvas = NULL;
    free_font_list(&tsd->fonts, &tsd->font_count);

    XDestroyWindow(d, tsd->win);
    tsd->win = None;
    text_edit_unbind(&tsd->edit);
    tsd->dropdown_open = 0;
    tsd->focus = TS_FOCUS_NONE;
    tsd->hover_id = TSHIT_NONE;
    XFlush(d);
}

void timer_settings_dialog_update_lang(Display *d, const EwmhAtoms *atoms,
                                       TimerSettingsDialog *tsd,
                                       UiLang lang) {
    if (tsd->win == None) {
        return;
    }
    ewmh_set_window_title_utf8(d, tsd->win, atoms,
                               tr(lang, STR_TIMER_SETTINGS_TITLE_ASCII),
                               tr(lang, STR_TIMER_SETTINGS_TITLE));
    render_timer_settings_dialog(d, tsd, lang);
}

void open_timer_settings_dialog(Display *d, int screen, Window root,
                                const EwmhAtoms *atoms,
                                TimerSettingsDialog *tsd,
                                const AppConfig *clock_cfg,
                                const TimerPreset *source,
                                int target_preset_id,
                                int target_active_idx) {
    if (!source) {
        return;
    }
    if (tsd->win != None) {
        close_timer_settings_dialog(d, tsd);
    }

    timer_settings_dialog_init(tsd);
    tsd->target_preset_id = target_preset_id;
    tsd->target_active_idx = target_active_idx;
    tsd->working = *source;
    tsd->dur_hh = source->duration_sec / 3600;
    tsd->dur_mm = (source->duration_sec % 3600) / 60;
    tsd->dur_ss = source->duration_sec % 60;

    tsd->visual = DefaultVisual(d, screen);
    tsd->cmap = DefaultColormap(d, screen);
    tsd->depth = DefaultDepth(d, screen);

    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);
    int wx = (sw - TSET_W) / 2 + 24;
    int wy = (sh - TSET_H) / 2;
    if (wx < 20) wx = 20;
    if (wy < 40) wy = 40;

    tsd->win = XCreateSimpleWindow(d, root, wx, wy, TSET_W, TSET_H,
                                   0, 0, 0x222226UL);

    update_locked_size_hints(d, tsd->win, wx, wy, TSET_W, TSET_H, 0);

    XClassHint *ch = XAllocClassHint();
    if (ch) {
        ch->res_name = "xclocktiny";
        ch->res_class = "XClockTiny";
        XSetClassHint(d, tsd->win, ch);
        XFree(ch);
    }

    Atom dialog_type = atoms->wtype_dialog;
    XChangeProperty(d, tsd->win, atoms->wm_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&dialog_type, 1);

    unsigned long pid_val = (unsigned long)getpid();
    XChangeProperty(d, tsd->win, atoms->wm_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    Atom wm_del = atoms->wm_delete;
    XSetWMProtocols(d, tsd->win, &wm_del, 1);
    ewmh_set_window_title_utf8(
        d, tsd->win, atoms,
        tr(clock_cfg->lang, STR_TIMER_SETTINGS_TITLE_ASCII),
        tr(clock_cfg->lang, STR_TIMER_SETTINGS_TITLE));

    XSelectInput(d, tsd->win,
                 ExposureMask | ButtonPressMask | ButtonReleaseMask |
                 PointerMotionMask |
                 KeyPressMask | FocusChangeMask);

    tsd->xim = XOpenIM(d, NULL, NULL, NULL);
    if (tsd->xim) {
        tsd->xic = XCreateIC(tsd->xim,
                             XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                             XNClientWindow, tsd->win,
                             XNFocusWindow, tsd->win,
                             NULL);
    }

    tsd->pix = XCreatePixmap(d, tsd->win, TSET_W, TSET_H,
                             (unsigned int)tsd->depth);
    tsd->gc = XCreateGC(d, tsd->pix, 0, NULL);
    tsd->canvas = malloc((size_t)TSET_W * (size_t)TSET_H * sizeof(uint32_t));
    tsd->draw = XftDrawCreate(d, tsd->pix, tsd->visual, tsd->cmap);

    tsd->font_ui = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);
    tsd->font_bold = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_BOLD,
        NULL);
    tsd->font_mono = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Mono",
        FC_FAMILY, XftTypeString, "Cascadia Code",
        FC_FAMILY, XftTypeString, "DejaVu Sans Mono",
        FC_FAMILY, XftTypeString, "monospace",
        FC_SIZE, XftTypeDouble, 10.0,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);

    int c1 = alloc_xft_hex_color(d, tsd->visual, tsd->cmap, "#f2f2f5",
                                 &tsd->col_text);
    int c2 = alloc_xft_hex_color(d, tsd->visual, tsd->cmap, "#a6a6b0",
                                 &tsd->col_muted);
    tsd->colors_allocated = (c1 && c2);

    if (!tsd->canvas || !tsd->draw || !tsd->font_ui || !tsd->font_bold ||
        !tsd->font_mono || !tsd->colors_allocated) {
        if (c1 && !c2) {
            XftColorFree(d, tsd->visual, tsd->cmap, &tsd->col_text);
        } else if (!c1 && c2) {
            XftColorFree(d, tsd->visual, tsd->cmap, &tsd->col_muted);
        }
        close_timer_settings_dialog(d, tsd);
        return;
    }

    tsd->fonts = list_system_fonts(&tsd->font_count);
    sync_tset_font_index(tsd);
    strcpy(tsd->text_hex_buf, tsd->working.style.text_color);
    strcpy(tsd->bg_hex_buf, tsd->working.style.bg_color);

    XMapRaised(d, tsd->win);
    render_timer_settings_dialog(d, tsd, clock_cfg->lang);
}

int timer_settings_dialog_handle_event(Display *d, TimerSettingsDialog *tsd,
                                       const AppConfig *clock_cfg,
                                       const XEvent *orig_ev,
                                       Clipboard *clipboard) {
    if (tsd->win == None) {
        return TSET_CHG_NONE;
    }
    text_edit_set_clipboard(&tsd->edit, clipboard);
    tsd->hex.edited = 0;

    XEvent e = *orig_ev;
    TimerPreset *p = &tsd->working;
    VisualStyle *st = &p->style;
    UiLang lang = clock_cfg->lang;
    int chg = TSET_CHG_NONE;

    if (e.type == Expose && e.xexpose.count == 0) {
        XCopyArea(d, tsd->pix, tsd->win, tsd->gc, 0, 0, TSET_W, TSET_H, 0, 0);
        XFlush(d);
        return TSET_CHG_NONE;
    }

    if (e.type == FocusIn && tsd->xic) {
        XSetICFocus(tsd->xic);
        return TSET_CHG_NONE;
    }
    if (e.type == FocusOut && tsd->xic) {
        XUnsetICFocus(tsd->xic);
        return TSET_CHG_NONE;
    }

    if (e.type == MotionNotify) {
        while (XCheckTypedWindowEvent(d, tsd->win, MotionNotify, &e)) {
        }
        if (edit_field_focused(tsd) &&
            text_edit_handle_motion(&tsd->edit, d, tsd->font_ui,
                                    e.xmotion.x - (182 + TSET_SHIFT),
                                    e.xmotion.state)) {
            render_timer_settings_dialog(d, tsd, lang);
            return TSET_CHG_NONE;
        }
        if ((tsd->focus == TS_FOCUS_TEXT_HEX ||
             tsd->focus == TS_FOCUS_BG_HEX) &&
            text_edit_handle_motion(&tsd->edit, d, tsd->font_mono,
                                    e.xmotion.x - (375 + TSET_SHIFT),
                                    e.xmotion.state)) {
            render_timer_settings_dialog(d, tsd, lang);
            return TSET_CHG_NONE;
        }
        if (tsd->dropdown_open) {
            int dd_h = TS_DROPDOWN_ROWS * TS_DROPDOWN_ROW_H + 8;
            int nh = -1;
            if (point_in_rect(e.xmotion.x, e.xmotion.y, (176 + TSET_SHIFT), 335, 258, dd_h - 8)) {
                int r = (e.xmotion.y - 335) / TS_DROPDOWN_ROW_H;
                if (r >= 0 && r < TS_DROPDOWN_ROWS &&
                    tsd->dropdown_scroll + r < tsd->font_count) {
                    nh = r;
                }
            }
            if (nh != tsd->dropdown_hover) {
                tsd->dropdown_hover = nh;
                render_timer_settings_dialog(d, tsd, lang);
            }
        } else {
            int nh = tset_hit_test(tsd, e.xmotion.x, e.xmotion.y);
            if (nh != tsd->hover_id) {
                tsd->hover_id = nh;
                render_timer_settings_dialog(d, tsd, lang);
            }
        }
        return TSET_CHG_NONE;
    }

    if (e.type == ButtonRelease) {
        text_edit_handle_release(&tsd->edit);
        return TSET_CHG_NONE;
    }

    if (e.type == ButtonPress) {
        int bx = e.xbutton.x;
        int by = e.xbutton.y;
        unsigned int btn = e.xbutton.button;

        if (btn == Button4 || btn == Button5) {
            int dir = (btn == Button4) ? -1 : 1;
            int step = (btn == Button4) ? 1 : -1;
            if (e.xbutton.state & ShiftMask) step *= 5;

            if (tsd->dropdown_open) {
                int max_sc = tsd->font_count - TS_DROPDOWN_ROWS;
                if (max_sc < 0) max_sc = 0;
                int ns = tsd->dropdown_scroll + dir * 2;
                if (ns < 0) ns = 0;
                if (ns > max_sc) ns = max_sc;
                if (ns != tsd->dropdown_scroll) {
                    tsd->dropdown_scroll = ns;
                    render_timer_settings_dialog(d, tsd, lang);
                }
            } else if (point_in_rect(bx, by, (172 + TSET_SHIFT), 54, 86, 40)) {
                tsd->dur_hh = (tsd->dur_hh + step + 100) % 100;
                sync_duration_to_working(tsd);
                chg |= TSET_CHG_META;
                render_timer_settings_dialog(d, tsd, lang);
            } else if (point_in_rect(bx, by, (267 + TSET_SHIFT), 54, 86, 40)) {
                tsd->dur_mm = (tsd->dur_mm + step + 60) % 60;
                sync_duration_to_working(tsd);
                chg |= TSET_CHG_META;
                render_timer_settings_dialog(d, tsd, lang);
            } else if (point_in_rect(bx, by, (362 + TSET_SHIFT), 54, 86, 40)) {
                tsd->dur_ss = (tsd->dur_ss + step + 60) % 60;
                sync_duration_to_working(tsd);
                chg |= TSET_CHG_META;
                render_timer_settings_dialog(d, tsd, lang);
            } else if (by >= 292 && by <= 330 && tsd->font_count > 0) {
                int idx = (tsd->font_idx < 0) ? 0 : tsd->font_idx;
                idx = (idx + dir + tsd->font_count) % tsd->font_count;
                tsd->font_idx = idx;
                snprintf(st->font_family, sizeof(st->font_family),
                         "%s", tsd->fonts[idx]);
                chg |= TSET_CHG_FONT;
                render_timer_settings_dialog(d, tsd, lang);
            } else if (by >= 334 && by <= 374) {
                int nsz = st->font_size - dir;
                if (nsz >= MIN_FONT_SIZE && nsz <= MAX_FONT_SIZE) {
                    st->font_size = nsz;
                    chg |= TSET_CHG_FONT;
                    render_timer_settings_dialog(d, tsd, lang);
                }
            } else if (by >= 516 && by <= 554) {
                int nop = st->opacity_pct - dir * 5;
                if (nop < MIN_OPACITY_PCT) nop = MIN_OPACITY_PCT;
                if (nop > MAX_OPACITY_PCT) nop = MAX_OPACITY_PCT;
                if (nop != st->opacity_pct) {
                    st->opacity_pct = nop;
                    chg |= TSET_CHG_COLOR;
                    render_timer_settings_dialog(d, tsd, lang);
                }
            }
            return chg;
        }

        if (btn != Button1) {
            return TSET_CHG_NONE;
        }

        TimerSetFocus old_focus = tsd->focus;

        if (tsd->dropdown_open) {
            if (old_focus == TS_FOCUS_TEXT_HEX) {
                strcpy(tsd->text_hex_buf, st->text_color);
            } else if (old_focus == TS_FOCUS_BG_HEX) {
                strcpy(tsd->bg_hex_buf, st->bg_color);
            }
            tsd->focus = TS_FOCUS_NONE;
            tsd->typed_digits = 0;
            tsd->hex.changed = 0;
            int dd_h = TS_DROPDOWN_ROWS * TS_DROPDOWN_ROW_H + 8;
            if (point_in_rect(bx, by, (176 + TSET_SHIFT), 335, 258, dd_h - 8)) {
                int r = (by - 335) / TS_DROPDOWN_ROW_H;
                int idx = tsd->dropdown_scroll + r;
                if (r >= 0 && r < TS_DROPDOWN_ROWS && idx < tsd->font_count) {
                    tsd->font_idx = idx;
                    snprintf(st->font_family, sizeof(st->font_family),
                             "%s", tsd->fonts[idx]);
                    chg |= TSET_CHG_FONT;
                }
                tsd->dropdown_open = 0;
                tsd->dropdown_hover = -1;
            } else if (point_in_rect(bx, by, (435 + TSET_SHIFT), 335, 13, dd_h - 8) &&
                       tsd->font_count > TS_DROPDOWN_ROWS) {
                int max_sc = tsd->font_count - TS_DROPDOWN_ROWS;
                int ns = ((by - 335) * max_sc) / (dd_h - 12);
                if (ns < 0) ns = 0;
                if (ns > max_sc) ns = max_sc;
                tsd->dropdown_scroll = ns;
            } else {
                tsd->dropdown_open = 0;
                tsd->dropdown_hover = -1;
            }
            text_edit_unbind(&tsd->edit);
            render_timer_settings_dialog(d, tsd, lang);
            return chg;
        }

        int hit = tset_hit_test(tsd, bx, by);
        int keep_hex =
            (old_focus == TS_FOCUS_TEXT_HEX && hit == TSHIT_TEXT_HEX) ||
            (old_focus == TS_FOCUS_BG_HEX && hit == TSHIT_BG_HEX);
        if (old_focus == TS_FOCUS_TEXT_HEX && !keep_hex) {
            strcpy(tsd->text_hex_buf, st->text_color);
        } else if (old_focus == TS_FOCUS_BG_HEX && !keep_hex) {
            strcpy(tsd->bg_hex_buf, st->bg_color);
        }
        tsd->focus = TS_FOCUS_NONE;
        tsd->typed_digits = 0;
        tsd->hex.changed = 0;

        if (hit == TSHIT_NAME_BOX) {
            tsd->focus = TS_FOCUS_NAME;
            tsd->hex.target = NULL;
            text_edit_bind(&tsd->edit, p->name, sizeof(p->name));
            text_edit_set_callbacks(&tsd->edit, NULL, NULL, NULL);
            text_edit_handle_press(&tsd->edit, d, tsd->font_ui,
                                   bx - (182 + TSET_SHIFT), by, e.xbutton.state,
                                   e.xbutton.time);
        } else if (hit == TSHIT_HH_DEC) {
            tsd->dur_hh = (tsd->dur_hh + 99) % 100;
            sync_duration_to_working(tsd);
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_HH_INC) {
            tsd->dur_hh = (tsd->dur_hh + 1) % 100;
            sync_duration_to_working(tsd);
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_HH_BOX) {
            tsd->focus = TS_FOCUS_HH;
        } else if (hit == TSHIT_MM_DEC) {
            tsd->dur_mm = (tsd->dur_mm + 59) % 60;
            sync_duration_to_working(tsd);
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_MM_INC) {
            tsd->dur_mm = (tsd->dur_mm + 1) % 60;
            sync_duration_to_working(tsd);
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_MM_BOX) {
            tsd->focus = TS_FOCUS_MM;
        } else if (hit == TSHIT_SS_DEC) {
            tsd->dur_ss = (tsd->dur_ss + 59) % 60;
            sync_duration_to_working(tsd);
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_SS_INC) {
            tsd->dur_ss = (tsd->dur_ss + 1) % 60;
            sync_duration_to_working(tsd);
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_SS_BOX) {
            tsd->focus = TS_FOCUS_SS;
        } else if (hit == TSHIT_SHOW_NAME_TOGGLE) {
            p->show_name = !p->show_name;
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_SHOW_SEC_TOGGLE) {
            p->show_seconds = !p->show_seconds;
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_NOTIFY_TOGGLE) {
            p->notify = !p->notify;
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_SHOW_TOOLTIP_TOGGLE) {
            p->show_tooltip = !p->show_tooltip;
            chg |= TSET_CHG_META;
        } else if (hit == TSHIT_MSG_BOX) {
            tsd->focus = TS_FOCUS_MSG;
            tsd->hex.target = NULL;
            text_edit_bind(&tsd->edit, p->notify_msg,
                           sizeof(p->notify_msg));
            text_edit_set_callbacks(&tsd->edit, NULL, NULL, NULL);
            text_edit_handle_press(&tsd->edit, d, tsd->font_ui,
                                   bx - (182 + TSET_SHIFT), by, e.xbutton.state,
                                   e.xbutton.time);
        } else if (hit == TSHIT_FONT_PREV && tsd->font_count > 0) {
            int idx = (tsd->font_idx <= 0)
                          ? (tsd->font_count - 1)
                          : (tsd->font_idx - 1);
            tsd->font_idx = idx;
            snprintf(st->font_family, sizeof(st->font_family),
                     "%s", tsd->fonts[idx]);
            chg |= TSET_CHG_FONT;
        } else if (hit == TSHIT_FONT_NEXT && tsd->font_count > 0) {
            int idx = (tsd->font_idx < 0)
                          ? 0
                          : ((tsd->font_idx + 1) % tsd->font_count);
            tsd->font_idx = idx;
            snprintf(st->font_family, sizeof(st->font_family),
                     "%s", tsd->fonts[idx]);
            chg |= TSET_CHG_FONT;
        } else if (hit == TSHIT_FONT_BOX && tsd->font_count > 0) {
            tsd->dropdown_open = 1;
            tsd->dropdown_hover = -1;
            int sc = (tsd->font_idx >= 0) ? (tsd->font_idx - 2) : 0;
            int max_sc = tsd->font_count - TS_DROPDOWN_ROWS;
            if (max_sc < 0) max_sc = 0;
            if (sc < 0) sc = 0;
            if (sc > max_sc) sc = max_sc;
            tsd->dropdown_scroll = sc;
        } else if (hit == TSHIT_SIZE_DEC && st->font_size > MIN_FONT_SIZE) {
            st->font_size--;
            chg |= TSET_CHG_FONT;
        } else if (hit == TSHIT_SIZE_INC && st->font_size < MAX_FONT_SIZE) {
            st->font_size++;
            chg |= TSET_CHG_FONT;
        } else if (hit == TSHIT_TEXT_COLOR_SQUARE) {
            chg |= TSET_CHG_PICKER_TEXT;
        } else if (hit == TSHIT_BG_COLOR_SQUARE) {
            chg |= TSET_CHG_PICKER_BG;
        } else if (hit == TSHIT_TEXT_HEX) {
            tsd->focus = TS_FOCUS_TEXT_HEX;
            tsd->hex.target = st->text_color;
            text_edit_bind(&tsd->edit, tsd->text_hex_buf,
                           sizeof(tsd->text_hex_buf));
            text_edit_set_callbacks(&tsd->edit, text_edit_hex_input_filter,
                                    text_edit_hex_changed, &tsd->hex);
            text_edit_handle_press(&tsd->edit, d, tsd->font_mono,
                                   bx - (375 + TSET_SHIFT), by,
                                   e.xbutton.state, e.xbutton.time);
        } else if (hit == TSHIT_BG_HEX) {
            tsd->focus = TS_FOCUS_BG_HEX;
            tsd->hex.target = st->bg_color;
            text_edit_bind(&tsd->edit, tsd->bg_hex_buf,
                           sizeof(tsd->bg_hex_buf));
            text_edit_set_callbacks(&tsd->edit, text_edit_hex_input_filter,
                                    text_edit_hex_changed, &tsd->hex);
            text_edit_handle_press(&tsd->edit, d, tsd->font_mono,
                                   bx - (375 + TSET_SHIFT), by,
                                   e.xbutton.state, e.xbutton.time);
        } else if (hit >= TSHIT_TEXT_SWATCH_BASE &&
                   hit < TSHIT_TEXT_SWATCH_BASE + SWATCH_COUNT) {
            strcpy(st->text_color,
                   k_ts_text_swatches[hit - TSHIT_TEXT_SWATCH_BASE]);
            strcpy(tsd->text_hex_buf, st->text_color);
            chg |= TSET_CHG_COLOR;
        } else if (hit >= TSHIT_BG_SWATCH_BASE &&
                   hit < TSHIT_BG_SWATCH_BASE + SWATCH_COUNT) {
            strcpy(st->bg_color,
                   k_ts_bg_swatches[hit - TSHIT_BG_SWATCH_BASE]);
            strcpy(tsd->bg_hex_buf, st->bg_color);
            chg |= TSET_CHG_COLOR;
        } else if (hit == TSHIT_OPACITY_DEC && st->opacity_pct > MIN_OPACITY_PCT) {
            st->opacity_pct -= 5;
            if (st->opacity_pct < MIN_OPACITY_PCT) {
                st->opacity_pct = MIN_OPACITY_PCT;
            }
            chg |= TSET_CHG_COLOR;
        } else if (hit == TSHIT_OPACITY_INC && st->opacity_pct < MAX_OPACITY_PCT) {
            st->opacity_pct += 5;
            if (st->opacity_pct > MAX_OPACITY_PCT) {
                st->opacity_pct = MAX_OPACITY_PCT;
            }
            chg |= TSET_CHG_COLOR;
        } else if (hit == TSHIT_COPY_CLOCK_BTN) {
            p->style = clock_cfg->style;
            sync_tset_font_index(tsd);
            strcpy(tsd->text_hex_buf, st->text_color);
            strcpy(tsd->bg_hex_buf, st->bg_color);
            chg |= TSET_CHG_FONT | TSET_CHG_COLOR;
        } else if (hit == TSHIT_CLOSE_BTN) {
            close_timer_settings_dialog(d, tsd);
            return TSET_CHG_NONE;
        }

        if (!edit_any_text_focused(tsd)) {
            text_edit_unbind(&tsd->edit);
        }

        render_timer_settings_dialog(d, tsd, lang);
        return chg;
    }

    if (e.type == KeyPress) {
        if (XFilterEvent(&e, tsd->win)) {
            return TSET_CHG_NONE;
        }

        char kbuf[64] = "";
        KeySym ks = NoSymbol;
        int klen = 0;

        if (tsd->xic) {
            Status status = 0;
            klen = Xutf8LookupString(tsd->xic, &e.xkey, kbuf,
                                     (int)sizeof(kbuf) - 1, &ks, &status);
            if (status == XBufferOverflow) {
                klen = 0;
            }
        } else {
            klen = XLookupString(&e.xkey, kbuf, (int)sizeof(kbuf) - 1,
                                 &ks, NULL);
        }
        if (klen >= 0 && (size_t)klen < sizeof(kbuf)) {
            kbuf[klen] = '\0';
        }

        if (ks == XK_Escape) {
            if (tsd->dropdown_open) {
                tsd->dropdown_open = 0;
                render_timer_settings_dialog(d, tsd, lang);
            } else if (tsd->focus != TS_FOCUS_NONE) {
                strcpy(tsd->text_hex_buf, st->text_color);
                strcpy(tsd->bg_hex_buf, st->bg_color);
                tsd->focus = TS_FOCUS_NONE;
                tsd->typed_digits = 0;
                tsd->hex.changed = 0;
                text_edit_unbind(&tsd->edit);
                render_timer_settings_dialog(d, tsd, lang);
            } else {
                close_timer_settings_dialog(d, tsd);
            }
            return TSET_CHG_NONE;
        }

        // UTF-8 text entry for Preset Name or Notification Message
        if (tsd->focus == TS_FOCUS_NAME || tsd->focus == TS_FOCUS_MSG) {
            int result = text_edit_handle_key(&tsd->edit, ks, kbuf, klen,
                                             e.xkey.state);
            if (result & TEXT_EDIT_KEY_LEAVE_FIELD) {
                tsd->focus = TS_FOCUS_NONE;
                text_edit_unbind(&tsd->edit);
            } else if (result & TEXT_EDIT_KEY_CHANGED) {
                chg |= TSET_CHG_META;
            }
            render_timer_settings_dialog(d, tsd, lang);
            return chg;
        }

        // Numeric entry for Duration HH / MM / SS
        if (tsd->focus == TS_FOCUS_HH ||
            tsd->focus == TS_FOCUS_MM ||
            tsd->focus == TS_FOCUS_SS) {
            if (ks == XK_Return || ks == XK_KP_Enter) {
                tsd->focus = TS_FOCUS_NONE;
                tsd->typed_digits = 0;
                render_timer_settings_dialog(d, tsd, lang);
                return TSET_CHG_NONE;
            }
            if (ks == XK_Tab) {
                tsd->focus = (tsd->focus == TS_FOCUS_HH)
                                 ? TS_FOCUS_MM
                                 : ((tsd->focus == TS_FOCUS_MM) ? TS_FOCUS_SS
                                                                : TS_FOCUS_HH);
                tsd->typed_digits = 0;
                render_timer_settings_dialog(d, tsd, lang);
                return TSET_CHG_NONE;
            }

            int *field = (tsd->focus == TS_FOCUS_HH)
                             ? &tsd->dur_hh
                             : ((tsd->focus == TS_FOCUS_MM) ? &tsd->dur_mm
                                                            : &tsd->dur_ss);
            int limit = (tsd->focus == TS_FOCUS_HH) ? 99 : 59;

            if (ks == XK_BackSpace) {
                *field /= 10;
                if (tsd->typed_digits > 0) tsd->typed_digits--;
                sync_duration_to_working(tsd);
                chg |= TSET_CHG_META;
            } else if (ks == XK_Up) {
                *field = (*field + 1) % (limit + 1);
                sync_duration_to_working(tsd);
                chg |= TSET_CHG_META;
            } else if (ks == XK_Down) {
                *field = (*field + limit) % (limit + 1);
                sync_duration_to_working(tsd);
                chg |= TSET_CHG_META;
            } else if (klen > 0 && isdigit((unsigned char)kbuf[0])) {
                int digit = kbuf[0] - '0';
                int nv = (tsd->typed_digits == 0)
                             ? digit
                             : ((*field % 10) * 10 + digit);
                if (nv > limit) nv = digit;
                *field = nv;
                tsd->typed_digits = (tsd->typed_digits + 1) % 2;
                sync_duration_to_working(tsd);
                chg |= TSET_CHG_META;
            }
            render_timer_settings_dialog(d, tsd, lang);
            return chg;
        }

        // Hex color entry
        if (tsd->focus == TS_FOCUS_TEXT_HEX || tsd->focus == TS_FOCUS_BG_HEX) {
            int result = text_edit_handle_key(&tsd->edit, ks, kbuf, klen,
                                              e.xkey.state);
            if (tsd->hex.changed) {
                tsd->hex.changed = 0;
                chg |= TSET_CHG_COLOR;
            }
            tsd->hex.edited = 0;
            if (result & TEXT_EDIT_KEY_LEAVE_FIELD) {
                if (tsd->focus == TS_FOCUS_TEXT_HEX) {
                    strcpy(tsd->text_hex_buf, st->text_color);
                } else {
                    strcpy(tsd->bg_hex_buf, st->bg_color);
                }
                tsd->focus = TS_FOCUS_NONE;
                text_edit_unbind(&tsd->edit);
            }
            render_timer_settings_dialog(d, tsd, lang);
            return chg;
        }
    }

    return TSET_CHG_NONE;
}
