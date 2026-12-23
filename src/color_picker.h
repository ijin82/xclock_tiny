#ifndef XCLOCK_TINY_COLOR_PICKER_H
#define XCLOCK_TINY_COLOR_PICKER_H

#include "app.h"
#include "ewmh.h"
#include "text_edit.h"

#define COLOR_PICKER_W 340
#define COLOR_PICKER_H 374

#define COLOR_PICKER_EVENT_NONE   0
#define COLOR_PICKER_EVENT_OK     (1 << 0)
#define COLOR_PICKER_EVENT_CANCEL (1 << 1)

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
    UiLang lang;

    int hue;
    int sat;
    int val;
    char current_hex[8];
    char hex_buf[8];
    TextEdit hex_edit;
    TextEditHexColor hex_state;

    int focus_hex;
    int hover_id;
    int drag_mode;
    int focus_pending;
} ColorPickerDialog;

void color_picker_dialog_init(ColorPickerDialog *cp);

void open_color_picker_dialog(Display *d, int screen, Window root,
                              const EwmhAtoms *atoms, Window transient_for,
                              ColorPickerDialog *cp, UiLang lang,
                              const char *initial_hex);

void close_color_picker_dialog(Display *d, ColorPickerDialog *cp);

void color_picker_dialog_update_lang(Display *d, const EwmhAtoms *atoms,
                                     ColorPickerDialog *cp, UiLang lang);

void render_color_picker_dialog(Display *d, ColorPickerDialog *cp);

int color_picker_dialog_handle_event(Display *d, ColorPickerDialog *cp,
                                     const XEvent *e, Clipboard *clipboard);

#endif
