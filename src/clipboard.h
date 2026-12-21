#ifndef XCLOCK_TINY_CLIPBOARD_H
#define XCLOCK_TINY_CLIPBOARD_H

#include "app.h"
#include <stddef.h>

#define CLIPBOARD_MAX_TEXT 1024

#define CLIPBOARD_EVENT_NONE     0
#define CLIPBOARD_EVENT_CONSUMED 1
#define CLIPBOARD_EVENT_PASTED   2

typedef int (*ClipboardPasteFn)(void *userdata, const char *text, int len);

typedef struct {
    Display *d;
    Window win;
    Atom clipboard;
    Atom utf8_string;
    Atom text_atom;
    Atom targets_atom;
    Atom plain_utf8;
    Atom property;
    char owned[CLIPBOARD_MAX_TEXT];
    size_t owned_len;
    int has_owned;
    ClipboardPasteFn on_paste;
    void *paste_userdata;
    int paste_pending;
    int paste_try_string;
} Clipboard;

int clipboard_init(Clipboard *cb, Display *d, Window root);
void clipboard_destroy(Clipboard *cb);
int clipboard_copy(Clipboard *cb, const char *text, size_t len);
int clipboard_request_paste(Clipboard *cb, ClipboardPasteFn fn, void *userdata);
int clipboard_handle_event(Clipboard *cb, const XEvent *e);

#endif
