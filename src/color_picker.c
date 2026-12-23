#define _DEFAULT_SOURCE

#include "color_picker.h"
#include "render.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <fontconfig/fontconfig.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CP_MARGIN 20
#define CP_LABEL_X 20
#define CP_LABEL_W 80
#define CP_CTRL_X 104
#define CP_CTRL_RIGHT 320
#define CP_CTRL_W (CP_CTRL_RIGHT - CP_CTRL_X)

#define CP_SV_X CP_MARGIN
#define CP_SV_Y 20
#define CP_SV_W (CP_CTRL_RIGHT - CP_MARGIN)
#define CP_SV_H 160

#define CP_HUE_Y 196
#define CP_HUE_H 16
#define CP_HEX_Y 226
#define CP_HEX_H 34
#define CP_HEX_TEXT_X (CP_CTRL_X + 10)
#define CP_HEX_TEXT_W (CP_CTRL_W - 20)
#define CP_PREVIEW_Y 274
#define CP_PREVIEW_H 34
#define CP_BTN_Y 324
#define CP_BTN_H 34
#define CP_BTN_W 140

enum {
    CP_HIT_NONE = 0,
    CP_HIT_SV,
    CP_HIT_HUE,
    CP_HIT_HEX,
    CP_HIT_OK,
    CP_HIT_CANCEL
};

static int point_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    return px >= rx && px < rx + rw && py >= ry && py < ry + rh;
}

static void hsv_to_rgb(int h, int s, int v, uint8_t *r, uint8_t *g,
                       uint8_t *b) {
    float hf = (float)((h % 360 + 360) % 360) / 60.0f;
    int i = (int)hf;
    float f = hf - (float)i;
    float vf = (float)v / 100.0f;
    float sf = (float)s / 100.0f;
    float p = vf * (1.0f - sf);
    float q = vf * (1.0f - sf * f);
    float t = vf * (1.0f - sf * (1.0f - f));
    float rr = 0.0f;
    float gg = 0.0f;
    float bb = 0.0f;
    switch (i % 6) {
    case 0: rr = vf; gg = t; bb = p; break;
    case 1: rr = q; gg = vf; bb = p; break;
    case 2: rr = p; gg = vf; bb = t; break;
    case 3: rr = p; gg = q; bb = vf; break;
    case 4: rr = t; gg = p; bb = vf; break;
    default: rr = vf; gg = p; bb = q; break;
    }
    *r = (uint8_t)(rr * 255.0f + 0.5f);
    *g = (uint8_t)(gg * 255.0f + 0.5f);
    *b = (uint8_t)(bb * 255.0f + 0.5f);
}

static void rgb_to_hsv(uint8_t r, uint8_t g, uint8_t b, int *h, int *s,
                       int *v) {
    float rf = (float)r / 255.0f;
    float gf = (float)g / 255.0f;
    float bf = (float)b / 255.0f;
    float mx = rf;
    float mn = rf;
    if (gf > mx) mx = gf;
    if (bf > mx) mx = bf;
    if (gf < mn) mn = gf;
    if (bf < mn) mn = bf;
    float d = mx - mn;
    float hf = 0.0f;
    if (d > 0.00001f) {
        if (mx == rf) {
            hf = fmodf((gf - bf) / d, 6.0f);
        } else if (mx == gf) {
            hf = (bf - rf) / d + 2.0f;
        } else {
            hf = (rf - gf) / d + 4.0f;
        }
        hf *= 60.0f;
        if (hf < 0.0f) hf += 360.0f;
    }
    float sf = (mx > 0.00001f) ? (d / mx) : 0.0f;
    *h = ((int)(hf + 0.5f)) % 360;
    *s = (int)(sf * 100.0f + 0.5f);
    *v = (int)(mx * 100.0f + 0.5f);
}

static void update_hex_from_hsv(ColorPickerDialog *cp) {
    uint8_t r = 0, g = 0, b = 0;
    hsv_to_rgb(cp->hue, cp->sat, cp->val, &r, &g, &b);
    snprintf(cp->current_hex, sizeof(cp->current_hex), "#%02x%02x%02x",
             r, g, b);
    strcpy(cp->hex_buf, cp->current_hex);
}

static void sync_hsv_from_hex(ColorPickerDialog *cp) {
    uint8_t r = 0, g = 0, b = 0;
    if (!parse_hex_color(cp->current_hex, &r, &g, &b)) {
        return;
    }
    int h = 0, s = 0, v = 0;
    rgb_to_hsv(r, g, b, &h, &s, &v);
    if (s == 0 || v == 0) {
        h = cp->hue;
    }
    cp->hue = h;
    cp->sat = s;
    cp->val = v;
}

static void color_picker_hex_changed(void *userdata, TextEdit *te) {
    ColorPickerDialog *cp = (ColorPickerDialog *)userdata;
    text_edit_hex_changed(&cp->hex_state, te);
    if (cp->hex_state.changed) {
        sync_hsv_from_hex(cp);
        cp->hex_state.changed = 0;
    }
}

static void unfocus_hex(ColorPickerDialog *cp) {
    if (!cp->focus_hex) {
        return;
    }
    strcpy(cp->hex_buf, cp->current_hex);
    cp->focus_hex = 0;
    cp->hex_state.changed = 0;
    cp->hex_state.edited = 0;
    text_edit_unbind(&cp->hex_edit);
}

static void update_sv_from_xy(ColorPickerDialog *cp, int x, int y) {
    int rx = x - CP_SV_X;
    int ry = y - CP_SV_Y;
    if (rx < 0) rx = 0;
    if (rx > CP_SV_W - 1) rx = CP_SV_W - 1;
    if (ry < 0) ry = 0;
    if (ry > CP_SV_H - 1) ry = CP_SV_H - 1;
    cp->sat = (int)((float)rx * 100.0f / (float)(CP_SV_W - 1) + 0.5f);
    cp->val = (int)((1.0f - (float)ry / (float)(CP_SV_H - 1)) * 100.0f +
                    0.5f);
    if (cp->sat < 0) cp->sat = 0;
    if (cp->sat > 100) cp->sat = 100;
    if (cp->val < 0) cp->val = 0;
    if (cp->val > 100) cp->val = 100;
    update_hex_from_hsv(cp);
}

static void update_hue_from_x(ColorPickerDialog *cp, int x) {
    int rx = x - CP_CTRL_X;
    if (rx < 0) rx = 0;
    if (rx > CP_CTRL_W - 1) rx = CP_CTRL_W - 1;
    cp->hue = (int)((float)rx * 359.0f / (float)(CP_CTRL_W - 1) + 0.5f);
    if (cp->hue < 0) cp->hue = 0;
    if (cp->hue > 359) cp->hue = 359;
    update_hex_from_hsv(cp);
}

static int hit_test(const ColorPickerDialog *cp, int x, int y) {
    (void)cp;
    if (point_in_rect(x, y, CP_MARGIN, CP_BTN_Y, CP_BTN_W, CP_BTN_H)) {
        return CP_HIT_CANCEL;
    }
    if (point_in_rect(x, y, CP_CTRL_RIGHT - CP_BTN_W, CP_BTN_Y,
                      CP_BTN_W, CP_BTN_H)) {
        return CP_HIT_OK;
    }
    if (point_in_rect(x, y, CP_CTRL_X, CP_HEX_Y, CP_CTRL_W, CP_HEX_H)) {
        return CP_HIT_HEX;
    }
    if (point_in_rect(x, y, CP_SV_X, CP_SV_Y, CP_SV_W, CP_SV_H)) {
        return CP_HIT_SV;
    }
    if (point_in_rect(x, y, CP_CTRL_X, CP_HUE_Y, CP_CTRL_W, CP_HUE_H)) {
        return CP_HIT_HUE;
    }
    return CP_HIT_NONE;
}

static void blend_pixel(uint32_t *canvas, int cw, int ch, int x, int y,
                        uint8_t sr, uint8_t sg, uint8_t sb, float cov) {
    if (x < 0 || y < 0 || x >= cw || y >= ch || cov <= 0.0f) {
        return;
    }
    if (cov > 1.0f) cov = 1.0f;
    uint32_t dst = canvas[y * cw + x];
    float dr = (float)((dst >> 16) & 0xffU);
    float dg = (float)((dst >> 8) & 0xffU);
    float db = (float)(dst & 0xffU);
    uint32_t nr = (uint32_t)((float)sr * cov + dr * (1.0f - cov) + 0.5f);
    uint32_t ng = (uint32_t)((float)sg * cov + dg * (1.0f - cov) + 0.5f);
    uint32_t nb = (uint32_t)((float)sb * cov + db * (1.0f - cov) + 0.5f);
    if (nr > 255U) nr = 255U;
    if (ng > 255U) ng = 255U;
    if (nb > 255U) nb = 255U;
    canvas[y * cw + x] = (nr << 16) | (ng << 8) | nb;
}

static void draw_gradient(const ColorPickerDialog *cp, int rx, int ry,
                          int rw, int rh, float radius, int hue_bar) {
    for (int y = ry; y < ry + rh; y++) {
        for (int x = rx; x < rx + rw; x++) {
            float d = sdf_rounded_box((float)x + 0.5f, (float)y + 0.5f,
                                      (float)rx, (float)ry, (float)rw,
                                      (float)rh, radius);
            float cov = 0.5f - d;
            if (cov <= 0.0f) {
                continue;
            }
            if (cov > 1.0f) cov = 1.0f;
            float u = (rw > 1) ? (float)(x - rx) / (float)(rw - 1) : 0.0f;
            int h = 0, s = 100, v = 100;
            if (hue_bar) {
                h = (int)(u * 359.0f + 0.5f);
            } else {
                float t = (rh > 1) ? (float)(y - ry) / (float)(rh - 1) : 0.0f;
                h = cp->hue;
                s = (int)(u * 100.0f + 0.5f);
                v = (int)((1.0f - t) * 100.0f + 0.5f);
            }
            uint8_t r = 0, g = 0, b = 0;
            hsv_to_rgb(h, s, v, &r, &g, &b);
            blend_pixel(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                        x, y, r, g, b, cov);
        }
    }
}

void color_picker_dialog_init(ColorPickerDialog *cp) {
    memset(cp, 0, sizeof(*cp));
    cp->win = None;
    cp->pix = None;
    cp->hover_id = CP_HIT_NONE;
    cp->lang = LANG_EN;
    text_edit_init(&cp->hex_edit, NULL);
    text_edit_set_callbacks(&cp->hex_edit, text_edit_hex_input_filter,
                            color_picker_hex_changed, cp);
}

void close_color_picker_dialog(Display *d, ColorPickerDialog *cp) {
    if (cp->win == None) {
        return;
    }
    unfocus_hex(cp);
    if (cp->draw) {
        XftDrawDestroy(cp->draw);
        cp->draw = NULL;
    }
    if (cp->colors_allocated) {
        XftColorFree(d, cp->visual, cp->cmap, &cp->col_text);
        XftColorFree(d, cp->visual, cp->cmap, &cp->col_muted);
        cp->colors_allocated = 0;
    }
    if (cp->font_ui) {
        XftFontClose(d, cp->font_ui);
        cp->font_ui = NULL;
    }
    if (cp->font_bold) {
        XftFontClose(d, cp->font_bold);
        cp->font_bold = NULL;
    }
    if (cp->font_mono) {
        XftFontClose(d, cp->font_mono);
        cp->font_mono = NULL;
    }
    if (cp->gc) {
        XFreeGC(d, cp->gc);
        cp->gc = NULL;
    }
    if (cp->pix != None) {
        XFreePixmap(d, cp->pix);
        cp->pix = None;
    }
    free(cp->canvas);
    cp->canvas = NULL;
    XDestroyWindow(d, cp->win);
    cp->win = None;
    cp->focus_hex = 0;
    cp->hover_id = CP_HIT_NONE;
    cp->drag_mode = 0;
    cp->focus_pending = 0;
    cp->hex_state.changed = 0;
    cp->hex_state.edited = 0;
    XFlush(d);
}

void open_color_picker_dialog(Display *d, int screen, Window root,
                              const EwmhAtoms *atoms, Window transient_for,
                              ColorPickerDialog *cp, UiLang lang,
                              const char *initial_hex) {
    if (cp->win != None) {
        XMapRaised(d, cp->win);
        XFlush(d);
        return;
    }

    color_picker_dialog_init(cp);
    cp->lang = lang;
    cp->visual = DefaultVisual(d, screen);
    cp->cmap = DefaultColormap(d, screen);
    cp->depth = DefaultDepth(d, screen);

    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);
    int wx = (sw - COLOR_PICKER_W) / 2;
    int wy = (sh - COLOR_PICKER_H) / 2;
    if (wx < 20) wx = 20;
    if (wy < 40) wy = 40;

    cp->win = XCreateSimpleWindow(d, root, wx, wy, COLOR_PICKER_W,
                                  COLOR_PICKER_H, 0, 0, 0x222226UL);

    update_locked_size_hints(d, cp->win, wx, wy, COLOR_PICKER_W,
                             COLOR_PICKER_H, 1);

    XClassHint *ch = XAllocClassHint();
    if (ch) {
        ch->res_name = "xclocktiny";
        ch->res_class = "XClockTiny";
        XSetClassHint(d, cp->win, ch);
        XFree(ch);
    }

    Atom dialog_type = atoms->wtype_dialog;
    XChangeProperty(d, cp->win, atoms->wm_wtype, XA_ATOM, 32,
                    PropModeReplace, (unsigned char *)&dialog_type, 1);

    unsigned long pid_val = (unsigned long)getpid();
    XChangeProperty(d, cp->win, atoms->wm_pid, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char *)&pid_val, 1);

    Atom wm_del = atoms->wm_delete;
    XSetWMProtocols(d, cp->win, &wm_del, 1);

    if (transient_for != None) {
        XSetTransientForHint(d, cp->win, transient_for);
    }
    ewmh_set_window_title_utf8(d, cp->win, atoms,
                               tr(cp->lang, STR_COLOR_PICKER_TITLE_ASCII),
                               tr(cp->lang, STR_COLOR_PICKER_TITLE));

    XSelectInput(d, cp->win,
                 ExposureMask | ButtonPressMask | ButtonReleaseMask |
                 PointerMotionMask | KeyPressMask | StructureNotifyMask);

    cp->pix = XCreatePixmap(d, cp->win, COLOR_PICKER_W, COLOR_PICKER_H,
                            (unsigned int)cp->depth);
    cp->gc = XCreateGC(d, cp->pix, 0, NULL);
    cp->canvas = malloc((size_t)COLOR_PICKER_W * (size_t)COLOR_PICKER_H *
                        sizeof(uint32_t));
    cp->draw = XftDrawCreate(d, cp->pix, cp->visual, cp->cmap);

    cp->font_ui = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);
    cp->font_bold = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Sans",
        FC_FAMILY, XftTypeString, "Cantarell",
        FC_FAMILY, XftTypeString, "Noto Sans",
        FC_FAMILY, XftTypeString, "DejaVu Sans",
        FC_FAMILY, XftTypeString, "sans-serif",
        FC_SIZE, XftTypeDouble, 10.5,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_BOLD,
        NULL);
    cp->font_mono = XftFontOpen(
        d, screen,
        FC_FAMILY, XftTypeString, "Adwaita Mono",
        FC_FAMILY, XftTypeString, "Cascadia Code",
        FC_FAMILY, XftTypeString, "DejaVu Sans Mono",
        FC_FAMILY, XftTypeString, "monospace",
        FC_SIZE, XftTypeDouble, 10.0,
        FC_WEIGHT, XftTypeInteger, FC_WEIGHT_REGULAR,
        NULL);

    int c1 = alloc_xft_hex_color(d, cp->visual, cp->cmap, "#f2f2f5",
                                 &cp->col_text);
    int c2 = alloc_xft_hex_color(d, cp->visual, cp->cmap, "#a6a6b0",
                                 &cp->col_muted);
    cp->colors_allocated = (c1 && c2);

    if (!cp->canvas || !cp->draw || !cp->font_ui || !cp->font_bold ||
        !cp->font_mono || !cp->colors_allocated) {
        if (c1 && !c2) {
            XftColorFree(d, cp->visual, cp->cmap, &cp->col_text);
        } else if (!c1 && c2) {
            XftColorFree(d, cp->visual, cp->cmap, &cp->col_muted);
        }
        close_color_picker_dialog(d, cp);
        return;
    }

    normalize_hex_color(initial_hex, cp->current_hex, "#ffffff");
    sync_hsv_from_hex(cp);
    strcpy(cp->hex_buf, cp->current_hex);
    cp->hex_state.target = cp->current_hex;
    cp->hex_state.changed = 0;
    cp->hex_state.edited = 0;
    cp->focus_hex = 0;
    cp->hover_id = CP_HIT_NONE;
    cp->drag_mode = 0;
    cp->focus_pending = 1;

    XMapRaised(d, cp->win);
    render_color_picker_dialog(d, cp);
    XFlush(d);
}

void color_picker_dialog_update_lang(Display *d, const EwmhAtoms *atoms,
                                     ColorPickerDialog *cp, UiLang lang) {
    if (cp->win == None) {
        return;
    }
    cp->lang = lang;
    ewmh_set_window_title_utf8(d, cp->win, atoms,
                               tr(lang, STR_COLOR_PICKER_TITLE_ASCII),
                               tr(lang, STR_COLOR_PICKER_TITLE));
    render_color_picker_dialog(d, cp);
}

void render_color_picker_dialog(Display *d, ColorPickerDialog *cp) {
    if (cp->win == None || !cp->canvas) {
        return;
    }

    for (int i = 0; i < COLOR_PICKER_W * COLOR_PICKER_H; i++) {
        cp->canvas[i] = 0x222226U;
    }
    if (cp->focus_hex) {
        text_edit_update_scroll(&cp->hex_edit, d, cp->font_mono,
                                CP_HEX_TEXT_W);
    }

    const uint32_t btn_bg = 0x323238U;
    const uint32_t btn_hover = 0x42424aU;
    const uint32_t btn_border = 0x484852U;
    const uint32_t input_bg = 0x2a2a2fU;
    const uint32_t accent = 0x3584e4U;

    draw_gradient(cp, CP_SV_X, CP_SV_Y, CP_SV_W, CP_SV_H, 8.0f, 0);
    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             CP_SV_X, CP_SV_Y, CP_SV_W, CP_SV_H, 8.0f,
                             0, 0.0f, 1, btn_border);
    int sv_x = CP_SV_X + (int)((float)cp->sat *
                               (float)(CP_SV_W - 1) / 100.0f + 0.5f);
    int sv_y = CP_SV_Y + (int)((float)(100 - cp->val) *
                               (float)(CP_SV_H - 1) / 100.0f + 0.5f);
    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             sv_x - 6, sv_y - 6, 12, 12, 6.0f,
                             0xffffffU, 1.0f, 1, 0x000000U);

    draw_gradient(cp, CP_CTRL_X, CP_HUE_Y, CP_CTRL_W, CP_HUE_H, 8.0f, 1);
    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             CP_CTRL_X, CP_HUE_Y, CP_CTRL_W, CP_HUE_H,
                             8.0f, 0, 0.0f, 1, btn_border);
    int hue_x = CP_CTRL_X + (int)((float)cp->hue *
                                  (float)(CP_CTRL_W - 1) / 359.0f + 0.5f);
    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             hue_x - 4, CP_HUE_Y - 3, 8, CP_HUE_H + 6,
                             4.0f, 0xffffffU, 1.0f, 1, 0x000000U);

    uint32_t hex_border = cp->focus_hex
                              ? accent
                              : (cp->hover_id == CP_HIT_HEX ? 0x686872U
                                                            : btn_border);
    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             CP_CTRL_X, CP_HEX_Y, CP_CTRL_W, CP_HEX_H,
                             7.0f, input_bg, 1.0f, 1, hex_border);

    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             CP_CTRL_X, CP_PREVIEW_Y, CP_CTRL_W,
                             CP_PREVIEW_H, 7.0f,
                             hex_to_rgb_u32(cp->current_hex), 1.0f, 1,
                             0x606068U);

    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             CP_MARGIN, CP_BTN_Y, CP_BTN_W, CP_BTN_H,
                             7.0f,
                             cp->hover_id == CP_HIT_CANCEL ? btn_hover
                                                           : btn_bg,
                             1.0f, 1, btn_border);
    canvas_draw_rounded_rect(cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                             CP_CTRL_RIGHT - CP_BTN_W, CP_BTN_Y, CP_BTN_W,
                             CP_BTN_H, 7.0f,
                             cp->hover_id == CP_HIT_OK ? 0x4892eeU : accent,
                             1.0f, 0, 0);

    if (cp->focus_hex) {
        text_edit_draw_selection(&cp->hex_edit, d, cp->font_mono,
                                 cp->canvas, COLOR_PICKER_W, COLOR_PICKER_H,
                                 CP_HEX_TEXT_X, CP_HEX_Y, CP_HEX_TEXT_W,
                                 CP_HEX_H, 0x3584e4U);
    }

    blit_rgb_canvas(d, cp->pix, cp->gc, cp->visual, cp->depth, cp->canvas,
                    COLOR_PICKER_W, COLOR_PICKER_H);

    draw_truncated_text(d, cp->draw, &cp->col_text, cp->font_bold,
                        CP_LABEL_X, CP_HUE_Y, CP_LABEL_W, CP_HUE_H,
                        tr(cp->lang, STR_HUE));
    draw_truncated_text(d, cp->draw, &cp->col_text, cp->font_bold,
                        CP_LABEL_X, CP_HEX_Y, CP_LABEL_W, CP_HEX_H,
                        tr(cp->lang, STR_HEX));
    draw_truncated_text(d, cp->draw, &cp->col_text, cp->font_bold,
                        CP_LABEL_X, CP_PREVIEW_Y, CP_LABEL_W, CP_PREVIEW_H,
                        tr(cp->lang, STR_PREVIEW));

    if (cp->focus_hex) {
        text_edit_draw(&cp->hex_edit, d, cp->draw, &cp->col_text,
                       cp->font_mono, CP_HEX_TEXT_X, CP_HEX_Y,
                       CP_HEX_TEXT_W, CP_HEX_H);
    } else {
        draw_truncated_text(d, cp->draw, &cp->col_text, cp->font_mono,
                            CP_HEX_TEXT_X, CP_HEX_Y, CP_HEX_TEXT_W,
                            CP_HEX_H, cp->hex_buf);
    }

    draw_centered_text(d, cp->draw, &cp->col_text, cp->font_ui,
                       CP_MARGIN, CP_BTN_Y, CP_BTN_W, CP_BTN_H,
                       tr(cp->lang, STR_CANCEL));
    draw_centered_text(d, cp->draw, &cp->col_text, cp->font_bold,
                       CP_CTRL_RIGHT - CP_BTN_W, CP_BTN_Y, CP_BTN_W,
                       CP_BTN_H, tr(cp->lang, STR_OK));
    XCopyArea(d, cp->pix, cp->win, cp->gc, 0, 0, COLOR_PICKER_W,
              COLOR_PICKER_H, 0, 0);
    XFlush(d);
}

int color_picker_dialog_handle_event(Display *d, ColorPickerDialog *cp,
                                     const XEvent *orig_ev,
                                     Clipboard *clipboard) {
    if (cp->win == None) {
        return COLOR_PICKER_EVENT_NONE;
    }
    text_edit_set_clipboard(&cp->hex_edit, clipboard);
    cp->hex_state.edited = 0;

    XEvent e = *orig_ev;
    if (e.type == Expose && e.xexpose.count == 0) {
        XCopyArea(d, cp->pix, cp->win, cp->gc, 0, 0, COLOR_PICKER_W,
                  COLOR_PICKER_H, 0, 0);
        XFlush(d);
        return COLOR_PICKER_EVENT_NONE;
    }

    if (e.type == MapNotify && cp->focus_pending) {
        cp->focus_pending = 0;
        XSetInputFocus(d, cp->win, RevertToParent, CurrentTime);
        XFlush(d);
        return COLOR_PICKER_EVENT_NONE;
    }

    if (e.type == ButtonRelease) {
        cp->drag_mode = 0;
        if (cp->focus_hex) {
            text_edit_handle_release(&cp->hex_edit);
            render_color_picker_dialog(d, cp);
        }
        return COLOR_PICKER_EVENT_NONE;
    }

    if (e.type == ButtonPress) {
        if (e.xbutton.button != Button1) {
            return COLOR_PICKER_EVENT_NONE;
        }
        int x = e.xbutton.x;
        int y = e.xbutton.y;
        int hit = hit_test(cp, x, y);
        if (hit != CP_HIT_HEX) {
            unfocus_hex(cp);
        }
        if (hit == CP_HIT_SV) {
            cp->drag_mode = 1;
            update_sv_from_xy(cp, x, y);
            render_color_picker_dialog(d, cp);
        } else if (hit == CP_HIT_HUE) {
            cp->drag_mode = 2;
            update_hue_from_x(cp, x);
            render_color_picker_dialog(d, cp);
        } else if (hit == CP_HIT_HEX) {
            cp->focus_hex = 1;
            cp->hex_state.target = cp->current_hex;
            cp->hex_state.changed = 0;
            cp->hex_state.edited = 0;
            text_edit_bind(&cp->hex_edit, cp->hex_buf,
                           sizeof(cp->hex_buf));
            text_edit_handle_press(&cp->hex_edit, d, cp->font_mono,
                                   x - CP_HEX_TEXT_X, y, e.xbutton.state,
                                   e.xbutton.time);
            render_color_picker_dialog(d, cp);
        } else if (hit == CP_HIT_OK) {
            unfocus_hex(cp);
            return COLOR_PICKER_EVENT_OK;
        } else if (hit == CP_HIT_CANCEL) {
            return COLOR_PICKER_EVENT_CANCEL;
        } else {
            render_color_picker_dialog(d, cp);
        }
        return COLOR_PICKER_EVENT_NONE;
    }

    if (e.type == KeyPress) {
        char kbuf[16] = "";
        KeySym ks = NoSymbol;
        int klen = XLookupString(&e.xkey, kbuf, sizeof(kbuf) - 1, &ks, NULL);
        if (ks == XK_Escape) {
            return COLOR_PICKER_EVENT_CANCEL;
        }
        if (cp->focus_hex) {
            int result = text_edit_handle_key(&cp->hex_edit, ks, kbuf, klen,
                                              e.xkey.state);
            if (result & TEXT_EDIT_KEY_LEAVE_FIELD) {
                unfocus_hex(cp);
            }
            cp->hex_state.edited = 0;
            render_color_picker_dialog(d, cp);
            return COLOR_PICKER_EVENT_NONE;
        }
        if (ks == XK_Return || ks == XK_KP_Enter) {
            return COLOR_PICKER_EVENT_OK;
        }
        return COLOR_PICKER_EVENT_NONE;
    }

    if (e.type == MotionNotify) {
        while (XCheckTypedWindowEvent(d, cp->win, MotionNotify, &e)) {
        }
        if (cp->drag_mode == 1) {
            update_sv_from_xy(cp, e.xmotion.x, e.xmotion.y);
            render_color_picker_dialog(d, cp);
            return COLOR_PICKER_EVENT_NONE;
        }
        if (cp->drag_mode == 2) {
            update_hue_from_x(cp, e.xmotion.x);
            render_color_picker_dialog(d, cp);
            return COLOR_PICKER_EVENT_NONE;
        }
        if (cp->focus_hex &&
            text_edit_handle_motion(&cp->hex_edit, d, cp->font_mono,
                                    e.xmotion.x - CP_HEX_TEXT_X,
                                    e.xmotion.state)) {
            render_color_picker_dialog(d, cp);
            return COLOR_PICKER_EVENT_NONE;
        }
        int nh = hit_test(cp, e.xmotion.x, e.xmotion.y);
        if (nh != cp->hover_id) {
            cp->hover_id = nh;
            render_color_picker_dialog(d, cp);
        }
        return COLOR_PICKER_EVENT_NONE;
    }

    return COLOR_PICKER_EVENT_NONE;
}
