#define _DEFAULT_SOURCE

#include "render.h"
#include "ewmh.h"

#include <X11/Xatom.h>
#include <X11/extensions/shape.h>
#include <ctype.h>
#include <fontconfig/fontconfig.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int parse_hex_color(const char *hex, uint8_t *r, uint8_t *g, uint8_t *b) {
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

void normalize_hex_color(const char *in, char out[8], const char *fallback) {
    uint8_t r = 0, g = 0, b = 0;
    if (!parse_hex_color(in, &r, &g, &b)) {
        parse_hex_color(fallback, &r, &g, &b);
    }
    snprintf(out, 8, "#%02x%02x%02x", r, g, b);
}

uint32_t hex_to_rgb_u32(const char *hex) {
    uint8_t r = 0, g = 0, b = 0;
    parse_hex_color(hex, &r, &g, &b);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

Visual *find_argb_visual(Display *d, int screen, int *out_depth,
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

XftFont *load_clock_font(Display *d, int screen, const char *family, int size) {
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

int alloc_xft_hex_color(Display *d, Visual *visual, Colormap cmap,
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

float sdf_rounded_box(float px, float py,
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

void canvas_draw_rounded_rect(uint32_t *canvas, int cw, int ch,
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

uint32_t pack_visual_rgb(const Visual *v, uint32_t rgb) {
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

void blit_rgb_canvas(Display *d, Pixmap pix, GC gc, Visual *visual,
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

void compute_pill_metrics(Display *d, XftFont *font,
                          const char *primary_str,
                          const char *secondary_str,
                          int show_secondary,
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
    if (primary_str && primary_str[0] != '\0') {
        XGlyphInfo cur_t;
        XftTextExtentsUtf8(d, font, (const FcChar8 *)primary_str,
                           (int)strlen(primary_str), &cur_t);
        if (cur_t.xOff > time_w) {
            time_w = cur_t.xOff;
        }
    }

    int gap_w = 0;
    int layout_w = 0;
    if (show_secondary) {
        XGlyphInfo sp_ext;
        XftTextExtentsUtf8(d, font, (const FcChar8 *)" ", 1, &sp_ext);
        gap_w = (sp_ext.xOff > 4) ? sp_ext.xOff : (cap_h / 2);

        layout_w = x_ext.xOff;
        if (secondary_str && secondary_str[0] != '\0') {
            XGlyphInfo cur_l;
            XftTextExtentsUtf8(d, font, (const FcChar8 *)secondary_str,
                               (int)strlen(secondary_str), &cur_l);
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

void render_pill_background(Display *d, Pixmap pix, GC gc, Visual *visual,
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

void draw_centered_text(Display *d, XftDraw *draw, XftColor *col,
                        XftFont *font, int rx, int ry, int rw, int rh,
                        const char *str) {
    int len = (int)strlen(str);
    XGlyphInfo ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)str, len, &ext);
    int tx = rx + (rw - ext.xOff) / 2;
    int ty = ry + (rh + font->ascent - font->descent) / 2;
    XftDrawStringUtf8(draw, col, font, tx, ty, (const FcChar8 *)str, len);
}

void draw_truncated_text(Display *d, XftDraw *draw, XftColor *col,
                         XftFont *font, int tx, int ry, int max_w, int rh,
                         const char *str) {
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", str);
    int len = (int)strlen(buf);
    XGlyphInfo ext;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)buf, len, &ext);

    if (ext.xOff > max_w && len > 4) {
        while (len > 1) {
            while (len > 0 && ((unsigned char)buf[len - 1] & 0xC0U) == 0x80U) {
                len--;
            }
            if (len > 0) {
                len--;
            }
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

void refresh_pill_appearance(ClockSurface *cs, const VisualStyle *style,
                             int show_secondary, int win_x, int win_y,
                             const char *primary_str,
                             const char *secondary_str,
                             int reload_font, int reload_colors) {
    if (reload_font) {
        XftFont *nf = load_clock_font(cs->d, cs->screen,
                                      style->font_family, style->font_size);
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
                                style->text_color, &ncol)) {
            XftColorFree(cs->d, cs->visual, cs->cmap, &cs->fg_col);
            cs->fg_col = ncol;
        }
        if (!cs->has_argb) {
            double frac = (double)style->opacity_pct / 100.0;
            unsigned long opacity = (unsigned long)(frac * (double)0xFFFFFFFFUL);
            Atom atom_opacity = XInternAtom(cs->d, "_NET_WM_WINDOW_OPACITY", False);
            XChangeProperty(cs->d, cs->w, atom_opacity, XA_CARDINAL, 32,
                            PropModeReplace, (unsigned char *)&opacity, 1);
        }
    }

    PillMetrics new_m;
    compute_pill_metrics(cs->d, cs->font, primary_str, secondary_str,
                         show_secondary, &new_m);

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
        parse_hex_color(style->bg_color, &bg_r, &bg_g, &bg_b);
        float bg_opacity = (float)style->opacity_pct / 100.0f;
        render_pill_background(cs->d, cs->bg_pixmap, cs->gc, cs->visual,
                               cs->depth, cs->pict_fmt,
                               cs->metrics.width, cs->metrics.height,
                               bg_r, bg_g, bg_b, bg_opacity);
    }
}

void draw_pill_contents(ClockSurface *cs, const char *primary_str,
                        const char *secondary_str, int show_secondary,
                        int center_secondary_xheight) {
    XCopyArea(cs->d, cs->bg_pixmap, cs->back_pixmap, cs->gc, 0, 0,
              (unsigned int)cs->metrics.width,
              (unsigned int)cs->metrics.height, 0, 0);

    int time_x = cs->metrics.pad_x;
    int time_y = (cs->metrics.height + cs->metrics.cap_h) / 2;
    XftDrawStringUtf8(cs->draw, &cs->fg_col, cs->font, time_x, time_y,
                      (const FcChar8 *)primary_str, (int)strlen(primary_str));

    if (show_secondary && secondary_str && secondary_str[0] != '\0') {
        int lay_len = (int)strlen(secondary_str);
        XGlyphInfo lay_ext;
        XftTextExtentsUtf8(cs->d, cs->font, (const FcChar8 *)secondary_str,
                           lay_len, &lay_ext);
        int slot_x = cs->metrics.pad_x + cs->metrics.time_w + cs->metrics.gap_w;
        int lay_x = slot_x +
                    (cs->metrics.layout_w - (int)lay_ext.width) / 2 +
                    lay_ext.x;
        int lay_y = center_secondary_xheight
                        ? (cs->metrics.height + cs->metrics.x_h) / 2
                        : time_y;
        XftDrawStringUtf8(cs->draw, &cs->fg_col, cs->font, lay_x, lay_y,
                          (const FcChar8 *)secondary_str, lay_len);
    }
}
