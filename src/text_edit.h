#ifndef XCLOCK_TINY_TEXT_EDIT_H
#define XCLOCK_TINY_TEXT_EDIT_H

#include "app.h"
#include "clipboard.h"

#define TEXT_EDIT_UNDO_DEPTH 32
#define TEXT_EDIT_UNDO_TEXT_CAP 128

#define TEXT_EDIT_KEY_NOT_HANDLED 0
#define TEXT_EDIT_KEY_HANDLED     1
#define TEXT_EDIT_KEY_CHANGED     2
#define TEXT_EDIT_KEY_LEAVE_FIELD 4

typedef struct {
    char text[TEXT_EDIT_UNDO_TEXT_CAP];
    int cursor;
    int sel;
} TextEditUndoState;

typedef struct TextEdit TextEdit;

typedef int (*TextEditInputFilter)(void *userdata, TextEdit *te,
                                   const char *in, int in_len,
                                   char *out, int out_cap);
typedef void (*TextEditChangedFn)(void *userdata, TextEdit *te);

typedef struct {
    char *target;
    int changed;
    int edited;
} TextEditHexColor;

struct TextEdit {
    char *text;
    size_t cap;
    Clipboard *clipboard;
    int cursor;
    int sel;
    int scroll;
    int dragging;
    Time last_click_time;
    int last_click_x;
    int last_click_y;
    char *paste_target;
    TextEditUndoState undo[TEXT_EDIT_UNDO_DEPTH];
    int undo_count;
    TextEditInputFilter input_filter;
    TextEditChangedFn on_changed;
    void *callback_data;
};

void text_edit_init(TextEdit *te, Clipboard *clipboard);
void text_edit_set_clipboard(TextEdit *te, Clipboard *clipboard);
void text_edit_set_callbacks(TextEdit *te, TextEditInputFilter input_filter,
                             TextEditChangedFn on_changed, void *userdata);
int text_edit_hex_input_filter(void *userdata, TextEdit *te,
                               const char *in, int in_len,
                               char *out, int out_cap);
void text_edit_hex_changed(void *userdata, TextEdit *te);
void text_edit_bind(TextEdit *te, char *text, size_t cap);
void text_edit_unbind(TextEdit *te);

int text_edit_handle_key(TextEdit *te, KeySym ks,
                         const char *chars, int chars_len,
                         unsigned int state);
void text_edit_handle_press(TextEdit *te, Display *d, XftFont *font,
                            int x_rel, int y, unsigned int state, Time time);
int text_edit_handle_motion(TextEdit *te, Display *d, XftFont *font,
                            int x_rel, unsigned int state);
void text_edit_handle_release(TextEdit *te);

void text_edit_update_scroll(TextEdit *te, Display *d, XftFont *font,
                             int max_w);
void text_edit_draw_selection(TextEdit *te, Display *d, XftFont *font,
                              uint32_t *canvas, int canvas_w, int canvas_h,
                              int tx, int ry, int rw, int rh,
                              uint32_t color);
void text_edit_draw(TextEdit *te, Display *d, XftDraw *draw, XftColor *col,
                    XftFont *font, int tx, int ry, int rw, int rh);

#endif
