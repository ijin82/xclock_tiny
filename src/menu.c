#define _DEFAULT_SOURCE

#include "menu.h"
#include "render.h"

#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <fontconfig/fontconfig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MENU_MIN_W 168
#define MENU_PAD 6
#define MENU_ITEM_H 34
#define MENU_GAP 4

void context_menu_init(ContextMenu *m) {
    memset(m, 0, sizeof(*m));
    m->win = None;
    m->pix = None;
    m->hovered = -1;
    m->target_id = -1;
}

static int menu_item_at(const ContextMenu *m, int x, int y) {
    if (x < MENU_PAD || x >= m->width - MENU_PAD) {
        return -1;
    }
    for (int i = 0; i < m->item_count; i++) {
        int iy = MENU_PAD + i * (MENU_ITEM_H + MENU_GAP);
        if (y >= iy && y < iy + MENU_ITEM_H) {
            return i;
        }
    }
    return -1;
}

static void render_context_menu(Display *d, ContextMenu *m,
                                Visual *visual, int depth,
                                const XRenderPictFormat *fmt) {
    if (m->win == None) {
        return;
    }

    int mw = m->width;
    int mh = m->height;

    if (depth == 32 && fmt) {
        size_t buf_size = (size_t)mw * (size_t)mh * sizeof(uint32_t);
        char *raw = malloc(buf_size);
        if (raw) {
            uint32_t *pixels = (uint32_t *)raw;
            for (int y = 0; y < mh; y++) {
                for (int x = 0; x < mw; x++) {
                    float px = (float)x + 0.5f;
                    float py = (float)y + 0.5f;
                    float d_card = sdf_rounded_box(px, py, 0.0f, 0.0f,
                                                   (float)mw, (float)mh, 11.0f);
                    float cov = 0.5f - d_card;
                    if (cov <= 0.0f) {
                        pixels[y * mw + x] = 0U;
                        continue;
                    }
                    if (cov > 1.0f) cov = 1.0f;

                    float inner = 0.5f - (d_card + 1.2f);
                    if (inner < 0.0f) inner = 0.0f;
                    if (inner > 1.0f) inner = 1.0f;
                    float bmix = 1.0f - inner;

                    float cr = 38.0f * inner + 72.0f * bmix;
                    float cg = 38.0f * inner + 72.0f * bmix;
                    float cb = 42.0f * inner + 80.0f * bmix;
                    float ca = 0.96f * cov;

                    if (m->hovered >= 0 && m->hovered < m->item_count) {
                        float iy = (float)(MENU_PAD +
                                           m->hovered * (MENU_ITEM_H + MENU_GAP));
                        float d_item = sdf_rounded_box(
                            px, py, (float)MENU_PAD, iy,
                            (float)(mw - 2 * MENU_PAD),
                            (float)MENU_ITEM_H, 7.0f);
                        float icov = 0.5f - d_item;
                        if (icov > 0.0f) {
                            if (icov > 1.0f) icov = 1.0f;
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

                    pixels[y * mw + x] =
                        ((a8 & (uint32_t)fmt->direct.alphaMask) << fmt->direct.alpha) |
                        ((r8 & (uint32_t)fmt->direct.redMask) << fmt->direct.red) |
                        ((g8 & (uint32_t)fmt->direct.greenMask) << fmt->direct.green) |
                        ((b8 & (uint32_t)fmt->direct.blueMask) << fmt->direct.blue);
                }
            }
            XImage *img = XCreateImage(d, visual, 32, ZPixmap, 0, raw,
                                       (unsigned int)mw, (unsigned int)mh, 32,
                                       mw * (int)sizeof(uint32_t));
            if (img) {
                XPutImage(d, m->pix, m->gc, img, 0, 0, 0, 0,
                          (unsigned int)mw, (unsigned int)mh);
                XDestroyImage(img);
            } else {
                free(raw);
            }
        }
    } else {
        XSetForeground(d, m->gc, pack_visual_rgb(visual, 0x26262aU));
        XFillRectangle(d, m->pix, m->gc, 0, 0, (unsigned int)mw, (unsigned int)mh);
        if (m->hovered >= 0 && m->hovered < m->item_count) {
            int iy = MENU_PAD + m->hovered * (MENU_ITEM_H + MENU_GAP);
            XSetForeground(d, m->gc, pack_visual_rgb(visual, 0x3584e4U));
            XFillRectangle(d, m->pix, m->gc, MENU_PAD, iy,
                           (unsigned int)(mw - 2 * MENU_PAD), MENU_ITEM_H);
        }
    }

    for (int i = 0; i < m->item_count; i++) {
        int iy = MENU_PAD + i * (MENU_ITEM_H + MENU_GAP);
        int tx = MENU_PAD + 12;
        int ty = iy + (MENU_ITEM_H + m->font->ascent - m->font->descent) / 2;
        XftDrawStringUtf8(m->draw, &m->col_text, m->font, tx, ty,
                          (const FcChar8 *)m->labels[i],
                          (int)strlen(m->labels[i]));
    }

    XCopyArea(d, m->pix, m->win, m->gc, 0, 0,
              (unsigned int)mw, (unsigned int)mh, 0, 0);
    XFlush(d);
}

void close_context_menu(Display *d, ContextMenu *m,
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
    m->item_count = 0;
    XFlush(d);
}

void open_context_menu(Display *d, int screen, Window root,
                       const EwmhAtoms *atoms, ContextMenu *m,
                       Visual *visual, Colormap cmap,
                       int depth, const XRenderPictFormat *fmt,
                       int anchor_x, int anchor_y, int anchor_h,
                       const char *const *labels, int item_count,
                       int target_id) {
    if (item_count <= 0 || !labels) {
        return;
    }
    if (item_count > MAX_MENU_ITEMS) {
        item_count = MAX_MENU_ITEMS;
    }

    close_context_menu(d, m, visual, cmap);
    XUngrabPointer(d, CurrentTime);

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
    if (!m->font) {
        return;
    }

    m->item_count = item_count;
    m->target_id = target_id;
    int mw = MENU_MIN_W;
    for (int i = 0; i < item_count; i++) {
        snprintf(m->labels[i], sizeof(m->labels[i]), "%s",
                 labels[i] ? labels[i] : "");
        XGlyphInfo ext;
        XftTextExtentsUtf8(d, m->font, (const FcChar8 *)m->labels[i],
                           (int)strlen(m->labels[i]), &ext);
        int needed = ext.xOff + 2 * MENU_PAD + 28;
        if (needed > mw) {
            mw = needed;
        }
    }

    int mh = 2 * MENU_PAD + item_count * MENU_ITEM_H +
             (item_count - 1) * MENU_GAP;
    m->width = mw;
    m->height = mh;

    int sw = DisplayWidth(d, screen);
    int sh = DisplayHeight(d, screen);
    int mx = anchor_x;
    int my = anchor_y + anchor_h + 6;
    if (my + mh > sh - 8) {
        my = anchor_y - mh - 6;
    }
    if (mx + mw > sw - 8) {
        mx = sw - mw - 8;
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
        d, root, mx, my, (unsigned int)mw, (unsigned int)mh,
        0, depth, InputOutput, visual,
        CWOverrideRedirect | CWColormap | CWBorderPixel | CWBackPixel | CWEventMask,
        &attrs);

    Atom popup = atoms->wtype_popup;
    XChangeProperty(d, m->win, atoms->wm_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&popup, 1);

    m->pix = XCreatePixmap(d, m->win, (unsigned int)mw, (unsigned int)mh,
                           (unsigned int)depth);
    m->gc = XCreateGC(d, m->pix, 0, NULL);
    m->col_allocated = alloc_xft_hex_color(d, visual, cmap, "#f4f4f6",
                                           &m->col_text);
    m->draw = XftDrawCreate(d, m->pix, visual, cmap);
    m->hovered = -1;

    if (!m->draw || !m->col_allocated) {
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

MenuEventResult context_menu_handle_event(Display *d, ContextMenu *m,
                                          Visual *visual, Colormap cmap,
                                          int depth,
                                          const XRenderPictFormat *fmt,
                                          const XEvent *e,
                                          int *out_selected,
                                          int *out_target_id) {
    if (m->win == None) {
        return MENU_EVENT_NONE;
    }

    if (e->type == Expose && e->xexpose.window == m->win &&
        e->xexpose.count == 0) {
        XCopyArea(d, m->pix, m->win, m->gc, 0, 0,
                  (unsigned int)m->width, (unsigned int)m->height, 0, 0);
        XFlush(d);
        return MENU_EVENT_CONSUMED;
    }

    if (e->type == MotionNotify) {
        int item = menu_item_at(m, e->xmotion.x, e->xmotion.y);
        if (item != m->hovered) {
            m->hovered = item;
            render_context_menu(d, m, visual, depth, fmt);
        }
        return MENU_EVENT_CONSUMED;
    }

    if (e->type == LeaveNotify && e->xcrossing.window == m->win) {
        if (e->xcrossing.mode == NotifyUngrab) {
            close_context_menu(d, m, visual, cmap);
        } else if (m->hovered != -1) {
            m->hovered = -1;
            render_context_menu(d, m, visual, depth, fmt);
        }
        return MENU_EVENT_CONSUMED;
    }

    if (e->type == KeyPress) {
        XKeyEvent kev = e->xkey;
        KeySym ks = XLookupKeysym(&kev, 0);
        if (ks == XK_Escape) {
            close_context_menu(d, m, visual, cmap);
        } else if (ks == XK_Up) {
            m->hovered = (m->hovered <= 0) ? (m->item_count - 1) : (m->hovered - 1);
            render_context_menu(d, m, visual, depth, fmt);
        } else if (ks == XK_Down) {
            m->hovered = (m->hovered < 0 || m->hovered >= m->item_count - 1)
                             ? 0
                             : (m->hovered + 1);
            render_context_menu(d, m, visual, depth, fmt);
        } else if ((ks == XK_Return || ks == XK_KP_Enter || ks == XK_space) &&
                   m->hovered >= 0 && m->hovered < m->item_count) {
            *out_selected = m->hovered;
            *out_target_id = m->target_id;
            close_context_menu(d, m, visual, cmap);
            return MENU_EVENT_SELECTED;
        }
        return MENU_EVENT_CONSUMED;
    }

    if (e->type == ButtonRelease && e->xbutton.button == Button3) {
        int item = menu_item_at(m, e->xbutton.x, e->xbutton.y);
        if (item >= 0) {
            *out_selected = item;
            *out_target_id = m->target_id;
            close_context_menu(d, m, visual, cmap);
            return MENU_EVENT_SELECTED;
        }
        return MENU_EVENT_CONSUMED;
    }

    if (e->type == ButtonPress) {
        int item = menu_item_at(m, e->xbutton.x, e->xbutton.y);
        int tid = m->target_id;
        close_context_menu(d, m, visual, cmap);
        if ((e->xbutton.button == Button1 || e->xbutton.button == Button3) &&
            item >= 0) {
            *out_selected = item;
            *out_target_id = tid;
            return MENU_EVENT_SELECTED;
        }
        return MENU_EVENT_CONSUMED;
    }

    return MENU_EVENT_NONE;
}
