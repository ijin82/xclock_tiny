#ifndef XCLOCK_TINY_MENU_H
#define XCLOCK_TINY_MENU_H

#include "app.h"
#include "ewmh.h"

#define MAX_MENU_ITEMS 8

typedef enum {
    MENU_EVENT_NONE = 0,
    MENU_EVENT_CONSUMED = 1,
    MENU_EVENT_SELECTED = 2
} MenuEventResult;

typedef struct {
    Window win;
    Pixmap pix;
    GC gc;
    XftDraw *draw;
    XftFont *font;
    XftColor col_text;
    int col_allocated;
    int width;
    int height;
    int hovered;
    int item_count;
    int target_id;
    char labels[MAX_MENU_ITEMS][64];
} ContextMenu;

void context_menu_init(ContextMenu *m);

void open_context_menu(Display *d, int screen, Window root,
                       const EwmhAtoms *atoms, ContextMenu *m,
                       Visual *visual, Colormap cmap,
                       int depth, const XRenderPictFormat *fmt,
                       int anchor_x, int anchor_y, int anchor_h,
                       const char *const *labels, int item_count,
                       int target_id);

void close_context_menu(Display *d, ContextMenu *m,
                        Visual *visual, Colormap cmap);

MenuEventResult context_menu_handle_event(Display *d, ContextMenu *m,
                                          Visual *visual, Colormap cmap,
                                          int depth,
                                          const XRenderPictFormat *fmt,
                                          const XEvent *e,
                                          int *out_selected,
                                          int *out_target_id);

#endif
