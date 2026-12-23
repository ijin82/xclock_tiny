#ifndef XCLOCK_TINY_SETTINGS_UI_H
#define XCLOCK_TINY_SETTINGS_UI_H

#include "app.h"
#include "ewmh.h"
#include "text_edit.h"

#define SETTINGS_W 522
#define SETTINGS_H 444

#define SETTINGS_CHG_NONE   0
#define SETTINGS_CHG_FONT   (1 << 0)
#define SETTINGS_CHG_COLOR  (1 << 1)
#define SETTINGS_CHG_LAYOUT (1 << 2)
#define SETTINGS_CHG_LANG   (1 << 3)
#define SETTINGS_CHG_PICKER_TEXT (1 << 4)
#define SETTINGS_CHG_PICKER_BG   (1 << 5)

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
    TextEdit edit;
    TextEditHexColor hex;
    char text_hex_buf[8];
    char bg_hex_buf[8];
    int hover_id;
} SettingsDialog;

void settings_dialog_init(SettingsDialog *sd);

void open_settings_dialog(Display *d, int screen, Window root,
                          const EwmhAtoms *atoms,
                          SettingsDialog *sd, const AppConfig *cfg);

void close_settings_dialog(Display *d, SettingsDialog *sd);

void render_settings_dialog(Display *d, SettingsDialog *sd,
                            const AppConfig *cfg);

// Processes an X11 event belonging to sd->win and returns a SETTINGS_CHG_* bitmask.
int settings_dialog_handle_event(Display *d, const EwmhAtoms *atoms,
                                 SettingsDialog *sd, AppConfig *cfg,
                                 const XEvent *e, Clipboard *clipboard);

#endif
