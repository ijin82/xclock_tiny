#define _DEFAULT_SOURCE

#include "settings_ui.h"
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

#define DROPDOWN_VISIBLE_ROWS 6
#define DROPDOWN_ROW_H 28
#define SWATCH_COUNT 12
#define SWATCH_X0 169
#define SWATCH_STEP 28
#define SWATCH_W 26
#define SETTINGS_SHIFT (SETTINGS_W - 444)

static const char *const k_text_swatches[SWATCH_COUNT] = {
    "#10b981", "#d8dee9", "#ffd166", "#06d6a0",
    "#4cc9f0", "#ff6b6b", "#c77dff", "#111111",
    "#f4a261", "#90be6d", "#8ecae6", "#b8a1e3"
};

static const char *const k_bg_swatches[SWATCH_COUNT] = {
    "#000000", "#1e1e2e", "#242933", "#0f2942",
    "#1b3329", "#3b1c32", "#3d2b1f", "#f2f2f5",
    "#2a2233", "#1f3330", "#34331f", "#3a2a2a"
};

enum {
    HIT_NONE = 0,
    HIT_LANG_EN,
    HIT_LANG_RU,
    HIT_FONT_PREV,
    HIT_FONT_BOX,
    HIT_FONT_NEXT,
    HIT_SIZE_DEC,
    HIT_SIZE_INC,
    HIT_LAYOUT_TOGGLE,
    HIT_TEXT_COLOR_SQUARE,
    HIT_BG_COLOR_SQUARE,
    HIT_TEXT_HEX,
    HIT_BG_HEX,
    HIT_OPACITY_DEC,
    HIT_OPACITY_INC,
    HIT_RESET_BTN,
    HIT_CLOSE_BTN,
    HIT_TEXT_SWATCH_BASE = 100,
    HIT_BG_SWATCH_BASE = 200
};

void settings_dialog_init(SettingsDialog *sd) {
    memset(sd, 0, sizeof(*sd));
    sd->win = None;
    sd->pix = None;
    sd->dropdown_hover = -1;
    text_edit_init(&sd->edit, NULL);
    sd->hex.target = NULL;
    sd->hex.changed = 0;
}

static int point_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    return (px >= rx && px < rx + rw && py >= ry && py < ry + rh);
}

static int settings_hit_test(const SettingsDialog *sd, int x, int y) {
    if (sd->dropdown_open) {
        return HIT_NONE;
    }
    if (point_in_rect(x, y, (278 + SETTINGS_SHIFT), 18, 71, 30)) return HIT_LANG_EN;
    if (point_in_rect(x, y, (353 + SETTINGS_SHIFT), 18, 71, 30)) return HIT_LANG_RU;

    if (point_in_rect(x, y, (169 + SETTINGS_SHIFT), 62, 32, 32)) return HIT_FONT_PREV;
    if (point_in_rect(x, y, (205 + SETTINGS_SHIFT), 62, 183, 32)) return HIT_FONT_BOX;
    if (point_in_rect(x, y, (392 + SETTINGS_SHIFT), 62, 32, 32)) return HIT_FONT_NEXT;

    if (point_in_rect(x, y, (290 + SETTINGS_SHIFT), 108, 34, 32)) return HIT_SIZE_DEC;
    if (point_in_rect(x, y, (390 + SETTINGS_SHIFT), 108, 34, 32)) return HIT_SIZE_INC;

    if (point_in_rect(x, y, (366 + SETTINGS_SHIFT), 154, 58, 30)) return HIT_LAYOUT_TOGGLE;

    if (point_in_rect(x, y, (329 + SETTINGS_SHIFT), 207, 16, 16)) return HIT_TEXT_COLOR_SQUARE;
    if (point_in_rect(x, y, (322 + SETTINGS_SHIFT), 200, 102, 30)) return HIT_TEXT_HEX;
    for (int i = 0; i < SWATCH_COUNT; i++) {
        if (point_in_rect(x, y, SWATCH_X0 + i * SWATCH_STEP, 236,
                          SWATCH_W, 22)) {
            return HIT_TEXT_SWATCH_BASE + i;
        }
    }

    if (point_in_rect(x, y, (329 + SETTINGS_SHIFT), 281, 16, 16)) return HIT_BG_COLOR_SQUARE;
    if (point_in_rect(x, y, (322 + SETTINGS_SHIFT), 274, 102, 30)) return HIT_BG_HEX;
    for (int i = 0; i < SWATCH_COUNT; i++) {
        if (point_in_rect(x, y, SWATCH_X0 + i * SWATCH_STEP, 310,
                          SWATCH_W, 22)) {
            return HIT_BG_SWATCH_BASE + i;
        }
    }

    if (point_in_rect(x, y, (290 + SETTINGS_SHIFT), 348, 34, 30)) return HIT_OPACITY_DEC;
    if (point_in_rect(x, y, (390 + SETTINGS_SHIFT), 348, 34, 30)) return HIT_OPACITY_INC;

    if (point_in_rect(x, y, 20, 396, 156, 32)) return HIT_RESET_BTN;
    if (point_in_rect(x, y, (326 + SETTINGS_SHIFT), 396, 98, 32)) return HIT_CLOSE_BTN;

    return HIT_NONE;
}

static void sync_settings_font_index(SettingsDialog *sd, const VisualStyle *style) {
    sd->font_idx = -1;
    for (int i = 0; i < sd->font_count; i++) {
        if (strcasecmp(sd->fonts[i], style->font_family) == 0) {
            sd->font_idx = i;
            break;
        }
    }
}

void render_settings_dialog(Display *d, SettingsDialog *sd,
                            const AppConfig *cfg) {
    if (sd->win == None || !sd->canvas) {
        return;
    }

    const VisualStyle *st = &cfg->style;
    UiLang lang = cfg->lang;

    for (int i = 0; i < SETTINGS_W * SETTINGS_H; i++) {
        sd->canvas[i] = 0x222226U;
    }
    if (sd->focus == FOCUS_TEXT_HEX || sd->focus == FOCUS_BG_HEX) {
        text_edit_update_scroll(&sd->edit, d, sd->font_mono, 70);
    }

    const uint32_t btn_bg = 0x323238U;
    const uint32_t btn_hover = 0x42424aU;
    const uint32_t btn_border = 0x484852U;
    const uint32_t accent = 0x3584e4U;

    // Row 1: Language segmented buttons (English / Russian)
    uint32_t en_bg = (lang == LANG_EN)
                         ? accent
                         : (sd->hover_id == HIT_LANG_EN ? btn_hover : btn_bg);
    uint32_t ru_bg = (lang == LANG_RU)
                         ? accent
                         : (sd->hover_id == HIT_LANG_RU ? btn_hover : btn_bg);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (278 + SETTINGS_SHIFT), 18, 71, 30, 7.0f, en_bg, 1.0f,
                             lang == LANG_EN ? 0 : 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (353 + SETTINGS_SHIFT), 18, 71, 30, 7.0f, ru_bg, 1.0f,
                             lang == LANG_RU ? 0 : 1, btn_border);

    // Row 2: Font Family
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (169 + SETTINGS_SHIFT), 62, 32, 32, 7.0f,
                             sd->hover_id == HIT_FONT_PREV ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (205 + SETTINGS_SHIFT), 62, 183, 32, 7.0f,
                             sd->hover_id == HIT_FONT_BOX ? btn_hover : btn_bg,
                             1.0f, 1, sd->dropdown_open ? accent : btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (392 + SETTINGS_SHIFT), 62, 32, 32, 7.0f,
                             sd->hover_id == HIT_FONT_NEXT ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Row 3: Font Size
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (290 + SETTINGS_SHIFT), 108, 34, 32, 7.0f,
                             sd->hover_id == HIT_SIZE_DEC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (328 + SETTINGS_SHIFT), 108, 58, 32, 7.0f, 0x2a2a2fU, 1.0f, 1, 0x3b3b42U);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (390 + SETTINGS_SHIFT), 108, 34, 32, 7.0f,
                             sd->hover_id == HIT_SIZE_INC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Row 4: Show Keyboard Layout toggle switch
    uint32_t sw_col = cfg->show_layout ? accent : 0x45454eU;
    if (sd->hover_id == HIT_LAYOUT_TOGGLE && !cfg->show_layout) {
        sw_col = 0x52525cU;
    }
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (366 + SETTINGS_SHIFT), 154, 58, 30, 15.0f, sw_col, 1.0f, 0, 0);
    int knob_x = cfg->show_layout ? ((366 + SETTINGS_SHIFT) + 58 - 24 - 3) : ((366 + SETTINGS_SHIFT) + 3);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             knob_x, 157, 24, 24, 12.0f, 0xffffffU, 1.0f, 0, 0);

    // Row 5: Text Color hex box & swatches
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (322 + SETTINGS_SHIFT), 200, 102, 30, 7.0f, 0x2a2a2fU, 1.0f, 1,
                             sd->focus == FOCUS_TEXT_HEX ? accent : btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (329 + SETTINGS_SHIFT), 207, 16, 16, 5.0f,
                             hex_to_rgb_u32(st->text_color), 1.0f, 1,
                             sd->hover_id == HIT_TEXT_COLOR_SQUARE
                                 ? accent
                                 : 0x606068U);
    for (int i = 0; i < SWATCH_COUNT; i++) {
        int sx = SWATCH_X0 + i * SWATCH_STEP;
        int selected = (strcasecmp(st->text_color, k_text_swatches[i]) == 0);
        int hovered = (sd->hover_id == HIT_TEXT_SWATCH_BASE + i);
        if (selected || hovered) {
            canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                     sx - 2, 234, SWATCH_W + 4, 26, 7.0f,
                                     selected ? accent : 0x686872U, 1.0f, 0, 0);
        }
        canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                 sx, 236, SWATCH_W, 22, 5.0f,
                                 hex_to_rgb_u32(k_text_swatches[i]),
                                 1.0f, 1, 0x484850U);
    }

    // Row 6: Background Color hex box & swatches
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (322 + SETTINGS_SHIFT), 274, 102, 30, 7.0f, 0x2a2a2fU, 1.0f, 1,
                             sd->focus == FOCUS_BG_HEX ? accent : btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (329 + SETTINGS_SHIFT), 281, 16, 16, 5.0f,
                             hex_to_rgb_u32(st->bg_color), 1.0f, 1,
                             sd->hover_id == HIT_BG_COLOR_SQUARE
                                 ? accent
                                 : 0x606068U);
    for (int i = 0; i < SWATCH_COUNT; i++) {
        int sx = SWATCH_X0 + i * SWATCH_STEP;
        int selected = (strcasecmp(st->bg_color, k_bg_swatches[i]) == 0);
        int hovered = (sd->hover_id == HIT_BG_SWATCH_BASE + i);
        if (selected || hovered) {
            canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                     sx - 2, 308, SWATCH_W + 4, 26, 7.0f,
                                     selected ? accent : 0x686872U, 1.0f, 0, 0);
        }
        canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                 sx, 310, SWATCH_W, 22, 5.0f,
                                 hex_to_rgb_u32(k_bg_swatches[i]),
                                 1.0f, 1, 0x484850U);
    }

    // Row 7: Background Opacity
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (290 + SETTINGS_SHIFT), 348, 34, 30, 7.0f,
                             sd->hover_id == HIT_OPACITY_DEC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (328 + SETTINGS_SHIFT), 348, 58, 30, 7.0f, 0x2a2a2fU, 1.0f, 1, 0x3b3b42U);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (390 + SETTINGS_SHIFT), 348, 34, 30, 7.0f,
                             sd->hover_id == HIT_OPACITY_INC ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);

    // Bottom buttons: Reset Defaults & Close
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             20, 396, 156, 32, 7.0f,
                             sd->hover_id == HIT_RESET_BTN ? btn_hover : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                             (326 + SETTINGS_SHIFT), 396, 98, 32, 7.0f,
                             sd->hover_id == HIT_CLOSE_BTN ? 0x4892eeU : accent,
                             1.0f, 0, 0);

    if (sd->focus == FOCUS_TEXT_HEX) {
        text_edit_draw_selection(&sd->edit, d, sd->font_mono,
                                 sd->canvas, SETTINGS_W, SETTINGS_H,
                                 (351 + SETTINGS_SHIFT), 200, 70, 30,
                                 0x3584e4U);
    } else if (sd->focus == FOCUS_BG_HEX) {
        text_edit_draw_selection(&sd->edit, d, sd->font_mono,
                                 sd->canvas, SETTINGS_W, SETTINGS_H,
                                 (351 + SETTINGS_SHIFT), 274, 70, 30,
                                 0x3584e4U);
    }

    if (!sd->dropdown_open) {
        blit_rgb_canvas(d, sd->pix, sd->gc, sd->visual, sd->depth,
                        sd->canvas, SETTINGS_W, SETTINGS_H);
    } else {
        int dd_h = DROPDOWN_VISIBLE_ROWS * DROPDOWN_ROW_H + 8;
        canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                 (169 + SETTINGS_SHIFT), 97, 255, dd_h, 9.0f,
                                 0x2a2a30U, 0.98f, 1, accent);
        for (int r = 0; r < DROPDOWN_VISIBLE_ROWS; r++) {
            int idx = sd->dropdown_scroll + r;
            if (idx >= sd->font_count) {
                break;
            }
            int ry = 101 + r * DROPDOWN_ROW_H;
            if (idx == sd->font_idx || r == sd->dropdown_hover) {
                uint32_t hl = (r == sd->dropdown_hover) ? accent : 0x3a3a44U;
                canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                         (173 + SETTINGS_SHIFT), ry, 238, DROPDOWN_ROW_H - 2,
                                         6.0f, hl, 1.0f, 0, 0);
            }
        }
        if (sd->font_count > DROPDOWN_VISIBLE_ROWS) {
            int track_h = dd_h - 12;
            int thumb_h = (track_h * DROPDOWN_VISIBLE_ROWS) / sd->font_count;
            if (thumb_h < 18) thumb_h = 18;
            int max_scroll = sd->font_count - DROPDOWN_VISIBLE_ROWS;
            int thumb_y = 103 + ((track_h - thumb_h) * sd->dropdown_scroll) / max_scroll;
            canvas_draw_rounded_rect(sd->canvas, SETTINGS_W, SETTINGS_H,
                                     (415 + SETTINGS_SHIFT), thumb_y, 5, thumb_h, 2.5f,
                                     0x70707cU, 1.0f, 0, 0);
        }
        blit_rgb_canvas(d, sd->pix, sd->gc, sd->visual, sd->depth,
                        sd->canvas, SETTINGS_W, SETTINGS_H);
    }

    // Left column localized labels
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 18, 145, 30, tr(lang, STR_LANGUAGE));
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 62, 145, 32, tr(lang, STR_FONT_FAMILY));
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 108, 145, 32, tr(lang, STR_FONT_SIZE));
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 154, 145, 30, tr(lang, STR_KEYBOARD_LAYOUT));
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 200, 145, 30, tr(lang, STR_TEXT_COLOR));
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 274, 145, 30, tr(lang, STR_BACKGROUND));
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_bold,
                        20, 348, 145, 30, tr(lang, STR_OPACITY));

    // Row 1 language button labels
    draw_centered_text(d, sd->draw, &sd->col_text,
                       lang == LANG_EN ? sd->font_bold : sd->font_ui,
                       (278 + SETTINGS_SHIFT), 18, 71, 30, tr(LANG_EN, STR_LANG_NAME));
    draw_centered_text(d, sd->draw, &sd->col_text,
                       lang == LANG_RU ? sd->font_bold : sd->font_ui,
                       (353 + SETTINGS_SHIFT), 18, 71, 30, tr(LANG_RU, STR_LANG_NAME));

    // Row 2 font controls
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       (169 + SETTINGS_SHIFT), 62, 32, 32, "<");
    draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_ui,
                        (214 + SETTINGS_SHIFT), 62, 166, 32, st->font_family);
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       (392 + SETTINGS_SHIFT), 62, 32, 32, ">");

    // Bottom buttons text
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_ui,
                       20, 396, 156, 32, tr(lang, STR_RESET_DEFAULTS));
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       (326 + SETTINGS_SHIFT), 396, 98, 32, tr(lang, STR_CLOSE));

    if (!sd->dropdown_open) {
        char size_str[16];
        snprintf(size_str, sizeof(size_str), "%d", st->font_size);
        draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                           (290 + SETTINGS_SHIFT), 108, 34, 32, "-");
        draw_centered_text(d, sd->draw, &sd->col_text, sd->font_ui,
                           (328 + SETTINGS_SHIFT), 108, 58, 32, size_str);
        draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                           (390 + SETTINGS_SHIFT), 108, 34, 32, "+");

        draw_truncated_text(d, sd->draw, &sd->col_muted, sd->font_ui,
                            (320 + SETTINGS_SHIFT), 154, 42, 30,
                            tr(lang, cfg->show_layout ? STR_ON : STR_OFF));

        if (sd->focus == FOCUS_TEXT_HEX) {
            text_edit_draw(&sd->edit, d, sd->draw, &sd->col_text,
                           sd->font_mono, (351 + SETTINGS_SHIFT), 200, 70, 30);
        } else {
            draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_mono,
                                (351 + SETTINGS_SHIFT), 200, 70, 30,
                                sd->text_hex_buf);
        }
        if (sd->focus == FOCUS_BG_HEX) {
            text_edit_draw(&sd->edit, d, sd->draw, &sd->col_text,
                           sd->font_mono, (351 + SETTINGS_SHIFT), 274, 70, 30);
        } else {
            draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_mono,
                                (351 + SETTINGS_SHIFT), 274, 70, 30,
                                sd->bg_hex_buf);
        }
    } else {
        for (int r = 0; r < DROPDOWN_VISIBLE_ROWS; r++) {
            int idx = sd->dropdown_scroll + r;
            if (idx >= sd->font_count) {
                break;
            }
            int ry = 101 + r * DROPDOWN_ROW_H;
            draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_ui,
                                (182 + SETTINGS_SHIFT), ry, 224, DROPDOWN_ROW_H - 2,
                                sd->fonts[idx]);
        }

        // Row 6 hex string stays completely below the dropdown (y=274)
        draw_truncated_text(d, sd->draw, &sd->col_text, sd->font_mono,
                            (351 + SETTINGS_SHIFT), 274, 70, 30,
                            sd->bg_hex_buf);
    }

    char op_str[16];
    snprintf(op_str, sizeof(op_str), "%d%%", st->opacity_pct);
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       (290 + SETTINGS_SHIFT), 348, 34, 30, "-");
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_ui,
                       (328 + SETTINGS_SHIFT), 348, 58, 30, op_str);
    draw_centered_text(d, sd->draw, &sd->col_text, sd->font_bold,
                       (390 + SETTINGS_SHIFT), 348, 34, 30, "+");

    XCopyArea(d, sd->pix, sd->win, sd->gc, 0, 0, SETTINGS_W, SETTINGS_H, 0, 0);
    XFlush(d);
}

void close_settings_dialog(Display *d, SettingsDialog *sd) {
    if (sd->win == None) {
        return;
    }
    text_edit_unbind(&sd->edit);
    sd->hex.changed = 0;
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

void open_settings_dialog(Display *d, int screen, Window root,
                          const EwmhAtoms *atoms,
                          SettingsDialog *sd, const AppConfig *cfg) {
    if (sd->win != None) {
        XMapRaised(d, sd->win);
        XFlush(d);
        return;
    }

    settings_dialog_init(sd);
    sd->visual = DefaultVisual(d, screen);
    sd->cmap = DefaultColormap(d, screen);
    sd->depth = DefaultDepth(d, screen);

    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);
    int wx = (sw - SETTINGS_W) / 2;
    int wy = (sh - SETTINGS_H) / 2;
    if (wx < 20) wx = 20;
    if (wy < 40) wy = 40;

    sd->win = XCreateSimpleWindow(d, root, wx, wy, SETTINGS_W, SETTINGS_H,
                                  0, 0, 0x222226UL);

    update_locked_size_hints(d, sd->win, wx, wy, SETTINGS_W, SETTINGS_H, 0);

    XClassHint *ch = XAllocClassHint();
    if (ch) {
        ch->res_name = "xclocktiny";
        ch->res_class = "XClockTiny";
        XSetClassHint(d, sd->win, ch);
        XFree(ch);
    }

    Atom dialog_type = atoms->wtype_dialog;
    XChangeProperty(d, sd->win, atoms->wm_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&dialog_type, 1);

    unsigned long pid_val = (unsigned long)getpid();
    XChangeProperty(d, sd->win, atoms->wm_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    Atom wm_del = atoms->wm_delete;
    XSetWMProtocols(d, sd->win, &wm_del, 1);
    ewmh_set_window_title_utf8(d, sd->win, atoms,
                               tr(cfg->lang, STR_SETTINGS_TITLE_ASCII),
                               tr(cfg->lang, STR_SETTINGS_TITLE));

    XSelectInput(d, sd->win,
                 ExposureMask | ButtonPressMask | ButtonReleaseMask |
                 PointerMotionMask | KeyPressMask);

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
    sync_settings_font_index(sd, &cfg->style);
    strcpy(sd->text_hex_buf, cfg->style.text_color);
    strcpy(sd->bg_hex_buf, cfg->style.bg_color);

    XMapRaised(d, sd->win);
    render_settings_dialog(d, sd, cfg);
}

int settings_dialog_handle_event(Display *d, const EwmhAtoms *atoms,
                                 SettingsDialog *sd, AppConfig *cfg,
                                 const XEvent *orig_ev,
                                 Clipboard *clipboard) {
    if (sd->win == None) {
        return SETTINGS_CHG_NONE;
    }
    text_edit_set_clipboard(&sd->edit, clipboard);
    sd->hex.edited = 0;

    XEvent e = *orig_ev;
    VisualStyle *st = &cfg->style;
    int chg = SETTINGS_CHG_NONE;

    if (e.type == Expose && e.xexpose.count == 0) {
        XCopyArea(d, sd->pix, sd->win, sd->gc,
                  0, 0, SETTINGS_W, SETTINGS_H, 0, 0);
        XFlush(d);
        return SETTINGS_CHG_NONE;
    }

    if (e.type == MotionNotify) {
        while (XCheckTypedWindowEvent(d, sd->win, MotionNotify, &e)) {
        }
        if ((sd->focus == FOCUS_TEXT_HEX || sd->focus == FOCUS_BG_HEX) &&
            text_edit_handle_motion(&sd->edit, d, sd->font_mono,
                                    e.xmotion.x - (351 + SETTINGS_SHIFT),
                                    e.xmotion.state)) {
            render_settings_dialog(d, sd, cfg);
            return SETTINGS_CHG_NONE;
        }
        if (sd->dropdown_open) {
            int dd_h = DROPDOWN_VISIBLE_ROWS * DROPDOWN_ROW_H + 8;
            int nh = -1;
            if (point_in_rect(e.xmotion.x, e.xmotion.y, (173 + SETTINGS_SHIFT), 101, 238, dd_h - 8)) {
                int r = (e.xmotion.y - 101) / DROPDOWN_ROW_H;
                if (r >= 0 && r < DROPDOWN_VISIBLE_ROWS &&
                    sd->dropdown_scroll + r < sd->font_count) {
                    nh = r;
                }
            }
            if (nh != sd->dropdown_hover) {
                sd->dropdown_hover = nh;
                render_settings_dialog(d, sd, cfg);
            }
        } else {
            int nh = settings_hit_test(sd, e.xmotion.x, e.xmotion.y);
            if (nh != sd->hover_id) {
                sd->hover_id = nh;
                render_settings_dialog(d, sd, cfg);
            }
        }
        return SETTINGS_CHG_NONE;
    }

    if (e.type == ButtonRelease) {
        text_edit_handle_release(&sd->edit);
        return SETTINGS_CHG_NONE;
    }

    if (e.type == ButtonPress) {
        int bx = e.xbutton.x;
        int by = e.xbutton.y;
        unsigned int btn = e.xbutton.button;

        if (btn == Button4 || btn == Button5) {
            int dir = (btn == Button4) ? -1 : 1;
            if (sd->dropdown_open) {
                int max_sc = sd->font_count - DROPDOWN_VISIBLE_ROWS;
                if (max_sc < 0) max_sc = 0;
                int ns = sd->dropdown_scroll + dir * 2;
                if (ns < 0) ns = 0;
                if (ns > max_sc) ns = max_sc;
                if (ns != sd->dropdown_scroll) {
                    sd->dropdown_scroll = ns;
                    render_settings_dialog(d, sd, cfg);
                }
            } else if (by >= 58 && by <= 98 && sd->font_count > 0) {
                int idx = (sd->font_idx < 0) ? 0 : sd->font_idx;
                idx = (idx + dir + sd->font_count) % sd->font_count;
                sd->font_idx = idx;
                snprintf(st->font_family, sizeof(st->font_family),
                         "%s", sd->fonts[idx]);
                chg |= SETTINGS_CHG_FONT;
                render_settings_dialog(d, sd, cfg);
            } else if (by >= 104 && by <= 144) {
                int nsz = st->font_size - dir;
                if (nsz >= MIN_FONT_SIZE && nsz <= MAX_FONT_SIZE) {
                    st->font_size = nsz;
                    chg |= SETTINGS_CHG_FONT;
                    render_settings_dialog(d, sd, cfg);
                }
            } else if (by >= 344 && by <= 382) {
                int nop = st->opacity_pct - dir * 5;
                if (nop < MIN_OPACITY_PCT) nop = MIN_OPACITY_PCT;
                if (nop > MAX_OPACITY_PCT) nop = MAX_OPACITY_PCT;
                if (nop != st->opacity_pct) {
                    st->opacity_pct = nop;
                    chg |= SETTINGS_CHG_COLOR;
                    render_settings_dialog(d, sd, cfg);
                }
            }
            return chg;
        }

        if (btn != Button1) {
            return SETTINGS_CHG_NONE;
        }

        HexFocusField old_focus = sd->focus;

        if (sd->dropdown_open) {
            if (old_focus == FOCUS_TEXT_HEX) {
                strcpy(sd->text_hex_buf, st->text_color);
            } else if (old_focus == FOCUS_BG_HEX) {
                strcpy(sd->bg_hex_buf, st->bg_color);
            }
            sd->focus = FOCUS_NONE;
            sd->hex.changed = 0;
            text_edit_unbind(&sd->edit);
            int dd_h = DROPDOWN_VISIBLE_ROWS * DROPDOWN_ROW_H + 8;
            if (point_in_rect(bx, by, (173 + SETTINGS_SHIFT), 101, 238, dd_h - 8)) {
                int r = (by - 101) / DROPDOWN_ROW_H;
                int idx = sd->dropdown_scroll + r;
                if (r >= 0 && r < DROPDOWN_VISIBLE_ROWS && idx < sd->font_count) {
                    sd->font_idx = idx;
                    snprintf(st->font_family, sizeof(st->font_family),
                             "%s", sd->fonts[idx]);
                    chg |= SETTINGS_CHG_FONT;
                }
                sd->dropdown_open = 0;
                sd->dropdown_hover = -1;
            } else if (point_in_rect(bx, by, (411 + SETTINGS_SHIFT), 101, 13, dd_h - 8) &&
                       sd->font_count > DROPDOWN_VISIBLE_ROWS) {
                int max_sc = sd->font_count - DROPDOWN_VISIBLE_ROWS;
                int ns = ((by - 101) * max_sc) / (dd_h - 12);
                if (ns < 0) ns = 0;
                if (ns > max_sc) ns = max_sc;
                sd->dropdown_scroll = ns;
            } else {
                sd->dropdown_open = 0;
                sd->dropdown_hover = -1;
            }
            render_settings_dialog(d, sd, cfg);
            return chg;
        }

        int hit = settings_hit_test(sd, bx, by);
        int keep_hex =
            (old_focus == FOCUS_TEXT_HEX && hit == HIT_TEXT_HEX) ||
            (old_focus == FOCUS_BG_HEX && hit == HIT_BG_HEX);
        if (old_focus == FOCUS_TEXT_HEX && !keep_hex) {
            strcpy(sd->text_hex_buf, st->text_color);
        } else if (old_focus == FOCUS_BG_HEX && !keep_hex) {
            strcpy(sd->bg_hex_buf, st->bg_color);
        }
        if (!keep_hex) {
            text_edit_unbind(&sd->edit);
        }
        sd->focus = FOCUS_NONE;
        sd->hex.changed = 0;

        if (hit == HIT_LANG_EN && cfg->lang != LANG_EN) {
            cfg->lang = LANG_EN;
            ewmh_set_window_title_utf8(d, sd->win, atoms,
                                       tr(cfg->lang, STR_SETTINGS_TITLE_ASCII),
                                       tr(cfg->lang, STR_SETTINGS_TITLE));
            chg |= SETTINGS_CHG_LANG;
        } else if (hit == HIT_LANG_RU && cfg->lang != LANG_RU) {
            cfg->lang = LANG_RU;
            ewmh_set_window_title_utf8(d, sd->win, atoms,
                                       tr(cfg->lang, STR_SETTINGS_TITLE_ASCII),
                                       tr(cfg->lang, STR_SETTINGS_TITLE));
            chg |= SETTINGS_CHG_LANG;
        } else if (hit == HIT_FONT_PREV && sd->font_count > 0) {
            int idx = (sd->font_idx <= 0)
                          ? (sd->font_count - 1)
                          : (sd->font_idx - 1);
            sd->font_idx = idx;
            snprintf(st->font_family, sizeof(st->font_family),
                     "%s", sd->fonts[idx]);
            chg |= SETTINGS_CHG_FONT;
        } else if (hit == HIT_FONT_NEXT && sd->font_count > 0) {
            int idx = (sd->font_idx < 0)
                          ? 0
                          : ((sd->font_idx + 1) % sd->font_count);
            sd->font_idx = idx;
            snprintf(st->font_family, sizeof(st->font_family),
                     "%s", sd->fonts[idx]);
            chg |= SETTINGS_CHG_FONT;
        } else if (hit == HIT_FONT_BOX && sd->font_count > 0) {
            sd->dropdown_open = 1;
            sd->dropdown_hover = -1;
            int sc = (sd->font_idx >= 0) ? (sd->font_idx - 2) : 0;
            int max_sc = sd->font_count - DROPDOWN_VISIBLE_ROWS;
            if (max_sc < 0) max_sc = 0;
            if (sc < 0) sc = 0;
            if (sc > max_sc) sc = max_sc;
            sd->dropdown_scroll = sc;
        } else if (hit == HIT_SIZE_DEC && st->font_size > MIN_FONT_SIZE) {
            st->font_size--;
            chg |= SETTINGS_CHG_FONT;
        } else if (hit == HIT_SIZE_INC && st->font_size < MAX_FONT_SIZE) {
            st->font_size++;
            chg |= SETTINGS_CHG_FONT;
        } else if (hit == HIT_LAYOUT_TOGGLE) {
            cfg->show_layout = !cfg->show_layout;
            chg |= SETTINGS_CHG_LAYOUT | SETTINGS_CHG_COLOR;
        } else if (hit == HIT_TEXT_COLOR_SQUARE) {
            chg |= SETTINGS_CHG_PICKER_TEXT;
        } else if (hit == HIT_BG_COLOR_SQUARE) {
            chg |= SETTINGS_CHG_PICKER_BG;
        } else if (hit == HIT_TEXT_HEX) {
            sd->focus = FOCUS_TEXT_HEX;
            sd->hex.target = st->text_color;
            text_edit_bind(&sd->edit, sd->text_hex_buf,
                           sizeof(sd->text_hex_buf));
            text_edit_set_callbacks(&sd->edit, text_edit_hex_input_filter,
                                    text_edit_hex_changed, &sd->hex);
            text_edit_handle_press(&sd->edit, d, sd->font_mono,
                                   bx - (351 + SETTINGS_SHIFT), by,
                                   e.xbutton.state, e.xbutton.time);
        } else if (hit == HIT_BG_HEX) {
            sd->focus = FOCUS_BG_HEX;
            sd->hex.target = st->bg_color;
            text_edit_bind(&sd->edit, sd->bg_hex_buf,
                           sizeof(sd->bg_hex_buf));
            text_edit_set_callbacks(&sd->edit, text_edit_hex_input_filter,
                                    text_edit_hex_changed, &sd->hex);
            text_edit_handle_press(&sd->edit, d, sd->font_mono,
                                   bx - (351 + SETTINGS_SHIFT), by,
                                   e.xbutton.state, e.xbutton.time);
        } else if (hit >= HIT_TEXT_SWATCH_BASE &&
                   hit < HIT_TEXT_SWATCH_BASE + SWATCH_COUNT) {
            strcpy(st->text_color, k_text_swatches[hit - HIT_TEXT_SWATCH_BASE]);
            strcpy(sd->text_hex_buf, st->text_color);
            chg |= SETTINGS_CHG_COLOR;
        } else if (hit >= HIT_BG_SWATCH_BASE &&
                   hit < HIT_BG_SWATCH_BASE + SWATCH_COUNT) {
            strcpy(st->bg_color, k_bg_swatches[hit - HIT_BG_SWATCH_BASE]);
            strcpy(sd->bg_hex_buf, st->bg_color);
            chg |= SETTINGS_CHG_COLOR;
        } else if (hit == HIT_OPACITY_DEC && st->opacity_pct > MIN_OPACITY_PCT) {
            st->opacity_pct -= 5;
            if (st->opacity_pct < MIN_OPACITY_PCT) {
                st->opacity_pct = MIN_OPACITY_PCT;
            }
            chg |= SETTINGS_CHG_COLOR;
        } else if (hit == HIT_OPACITY_INC && st->opacity_pct < MAX_OPACITY_PCT) {
            st->opacity_pct += 5;
            if (st->opacity_pct > MAX_OPACITY_PCT) {
                st->opacity_pct = MAX_OPACITY_PCT;
            }
            chg |= SETTINGS_CHG_COLOR;
        } else if (hit == HIT_RESET_BTN) {
            UiLang keep_lang = cfg->lang;
            set_default_config(cfg);
            cfg->lang = keep_lang;
            sync_settings_font_index(sd, st);
            strcpy(sd->text_hex_buf, st->text_color);
            strcpy(sd->bg_hex_buf, st->bg_color);
            chg |= SETTINGS_CHG_FONT | SETTINGS_CHG_COLOR | SETTINGS_CHG_LAYOUT;
        } else if (hit == HIT_CLOSE_BTN) {
            close_settings_dialog(d, sd);
            return SETTINGS_CHG_NONE;
        }

        render_settings_dialog(d, sd, cfg);
        return chg;
    }

    if (e.type == KeyPress) {
        char kbuf[16] = "";
        KeySym ks = NoSymbol;
        int klen = XLookupString(&e.xkey, kbuf, sizeof(kbuf) - 1, &ks, NULL);

        if (ks == XK_Escape) {
            if (sd->dropdown_open) {
                sd->dropdown_open = 0;
                render_settings_dialog(d, sd, cfg);
            } else if (sd->focus != FOCUS_NONE) {
                strcpy(sd->text_hex_buf, st->text_color);
                strcpy(sd->bg_hex_buf, st->bg_color);
                sd->focus = FOCUS_NONE;
                sd->hex.changed = 0;
                text_edit_unbind(&sd->edit);
                render_settings_dialog(d, sd, cfg);
            } else {
                close_settings_dialog(d, sd);
            }
            return SETTINGS_CHG_NONE;
        }

        if (sd->focus != FOCUS_NONE) {
            int result = text_edit_handle_key(&sd->edit, ks, kbuf, klen,
                                              e.xkey.state);
            if (sd->hex.changed) {
                sd->hex.changed = 0;
                chg |= SETTINGS_CHG_COLOR;
            }
            sd->hex.edited = 0;
            if (result & TEXT_EDIT_KEY_LEAVE_FIELD) {
                if (sd->focus == FOCUS_TEXT_HEX) {
                    strcpy(sd->text_hex_buf, st->text_color);
                } else {
                    strcpy(sd->bg_hex_buf, st->bg_color);
                }
                sd->focus = FOCUS_NONE;
                text_edit_unbind(&sd->edit);
            }
            render_settings_dialog(d, sd, cfg);
            return chg;
        }
    }

    return SETTINGS_CHG_NONE;
}
