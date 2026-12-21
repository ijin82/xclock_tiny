#define _DEFAULT_SOURCE

#include "clipboard.h"

#include <X11/Xatom.h>
#include <stdint.h>
#include <string.h>

static size_t utf8_to_latin1(const char *src, size_t len,
                             char *dst, size_t cap) {
    size_t i = 0;
    size_t o = 0;
    while (i < len && o < cap) {
        unsigned char c = (unsigned char)src[i];
        uint32_t cp = c;
        size_t n = 1;
        if ((c & 0xE0U) == 0xC0U && i + 1 < len) {
            cp = ((uint32_t)(c & 0x1FU) << 6) |
                 (uint32_t)((unsigned char)src[i + 1] & 0x3FU);
            n = 2;
        } else if ((c & 0xF0U) == 0xE0U && i + 2 < len) {
            cp = ((uint32_t)(c & 0x0FU) << 12) |
                 ((uint32_t)((unsigned char)src[i + 1] & 0x3FU) << 6) |
                 (uint32_t)((unsigned char)src[i + 2] & 0x3FU);
            n = 3;
        } else if ((c & 0xF8U) == 0xF0U && i + 3 < len) {
            cp = ((uint32_t)(c & 0x07U) << 18) |
                 ((uint32_t)((unsigned char)src[i + 1] & 0x3FU) << 12) |
                 ((uint32_t)((unsigned char)src[i + 2] & 0x3FU) << 6) |
                 (uint32_t)((unsigned char)src[i + 3] & 0x3FU);
            n = 4;
        }
        dst[o++] = (cp <= 0xFFU) ? (char)cp : '?';
        i += n;
    }
    return o;
}

static size_t latin1_to_utf8(const unsigned char *src, size_t len,
                             char *dst, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = src[i];
        if (c < 0x80U) {
            if (o + 1 > cap) {
                break;
            }
            dst[o++] = (char)c;
        } else {
            if (o + 2 > cap) {
                break;
            }
            dst[o++] = (char)(0xC0U | (c >> 6));
            dst[o++] = (char)(0x80U | (c & 0x3FU));
        }
    }
    return o;
}

int clipboard_init(Clipboard *cb, Display *d, Window root) {
    if (!cb) {
        return 0;
    }
    memset(cb, 0, sizeof(*cb));
    if (!d || root == None) {
        return 0;
    }
    cb->d = d;
    cb->win = XCreateSimpleWindow(d, root, 0, 0, 1, 1, 0, 0, 0);
    if (cb->win == None) {
        return 0;
    }
    XSelectInput(d, cb->win, PropertyChangeMask);

    cb->clipboard = XInternAtom(d, "CLIPBOARD", False);
    cb->utf8_string = XInternAtom(d, "UTF8_STRING", False);
    cb->text_atom = XInternAtom(d, "TEXT", False);
    cb->targets_atom = XInternAtom(d, "TARGETS", False);
    cb->plain_utf8 = XInternAtom(d, "text/plain;charset=utf-8", False);
    cb->property = XInternAtom(d, "XCLOCK_TINY_CLIPBOARD", False);
    if (cb->clipboard == None || cb->utf8_string == None ||
        cb->targets_atom == None || cb->property == None) {
        clipboard_destroy(cb);
        return 0;
    }
    return 1;
}

void clipboard_destroy(Clipboard *cb) {
    if (!cb) {
        return;
    }
    if (cb->d && cb->win != None) {
        XDestroyWindow(cb->d, cb->win);
        XFlush(cb->d);
    }
    cb->win = None;
    cb->has_owned = 0;
    cb->owned_len = 0;
    cb->owned[0] = '\0';
    cb->paste_pending = 0;
    cb->paste_try_string = 0;
    cb->on_paste = NULL;
    cb->paste_userdata = NULL;
}

int clipboard_copy(Clipboard *cb, const char *text, size_t len) {
    if (!cb || !cb->d || cb->win == None || !text) {
        return 0;
    }
    if (len >= CLIPBOARD_MAX_TEXT) {
        len = CLIPBOARD_MAX_TEXT - 1;
    }
    memcpy(cb->owned, text, len);
    cb->owned[len] = '\0';
    cb->owned_len = len;
    XSetSelectionOwner(cb->d, cb->clipboard, cb->win, CurrentTime);
    XFlush(cb->d);
    if (XGetSelectionOwner(cb->d, cb->clipboard) != cb->win) {
        cb->has_owned = 0;
        cb->owned_len = 0;
        cb->owned[0] = '\0';
        return 0;
    }
    cb->has_owned = 1;
    return 1;
}

static void send_selection_notify(Clipboard *cb,
                                  const XSelectionRequestEvent *req,
                                  Atom property) {
    if (req->requestor == None) {
        return;
    }
    XEvent reply;
    memset(&reply, 0, sizeof(reply));
    reply.xselection.type = SelectionNotify;
    reply.xselection.display = cb->d;
    reply.xselection.requestor = req->requestor;
    reply.xselection.selection = req->selection;
    reply.xselection.target = req->target;
    reply.xselection.property = property;
    reply.xselection.time = req->time;
    XSendEvent(cb->d, req->requestor, False, NoEventMask, &reply);
    XFlush(cb->d);
}

static void handle_selection_request(Clipboard *cb, const XEvent *e) {
    const XSelectionRequestEvent *req = &e->xselectionrequest;
    Atom property = (req->property != None) ? req->property : req->target;
    Atom reply_property = None;

    if (req->selection == cb->clipboard && cb->has_owned &&
        req->requestor != None) {
        if (req->target == cb->utf8_string || req->target == cb->plain_utf8) {
            XChangeProperty(cb->d, req->requestor, property, req->target, 8,
                            PropModeReplace,
                            (const unsigned char *)cb->owned,
                            (int)cb->owned_len);
            reply_property = property;
        } else if (req->target == XA_STRING || req->target == cb->text_atom) {
            char latin1[CLIPBOARD_MAX_TEXT];
            size_t len = utf8_to_latin1(cb->owned, cb->owned_len,
                                        latin1, sizeof(latin1));
            XChangeProperty(cb->d, req->requestor, property, req->target, 8,
                            PropModeReplace,
                            (const unsigned char *)latin1, (int)len);
            reply_property = property;
        } else if (req->target == cb->targets_atom) {
            Atom targets[5];
            int count = 0;
            targets[count++] = cb->targets_atom;
            targets[count++] = cb->utf8_string;
            targets[count++] = cb->plain_utf8;
            targets[count++] = XA_STRING;
            targets[count++] = cb->text_atom;
            XChangeProperty(cb->d, req->requestor, property, XA_ATOM, 32,
                            PropModeReplace,
                            (const unsigned char *)targets, count);
            reply_property = property;
        }
    }

    send_selection_notify(cb, req, reply_property);
}

static int handle_selection_notify(Clipboard *cb, const XEvent *e) {
    if (!cb->paste_pending) {
        return CLIPBOARD_EVENT_CONSUMED;
    }
    if (e->xselection.selection != cb->clipboard) {
        return CLIPBOARD_EVENT_CONSUMED;
    }

    if (e->xselection.property == None) {
        if (!cb->paste_try_string) {
            cb->paste_try_string = 1;
            XConvertSelection(cb->d, cb->clipboard, XA_STRING,
                              cb->property, cb->win, CurrentTime);
            XFlush(cb->d);
            return CLIPBOARD_EVENT_CONSUMED;
        }
        cb->paste_pending = 0;
        cb->on_paste = NULL;
        cb->paste_userdata = NULL;
        return CLIPBOARD_EVENT_CONSUMED;
    }

    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0;
    unsigned long bytes_after = 0;
    unsigned char *data = NULL;
    int status = XGetWindowProperty(cb->d, cb->win, e->xselection.property,
                                    0, 128, True, AnyPropertyType,
                                    &actual_type, &actual_format, &nitems,
                                    &bytes_after, &data);

    int changed = 0;
    if (status == Success && data != NULL && actual_format == 8) {
        const char *text = (const char *)data;
        int len = (int)nitems;
        char converted[2048];
        if (e->xselection.target == XA_STRING ||
            e->xselection.target == cb->text_atom) {
            size_t converted_len = latin1_to_utf8(
                data, (size_t)nitems, converted, sizeof(converted));
            text = converted;
            len = (int)converted_len;
        }
        if (len > 0 && cb->on_paste) {
            changed = cb->on_paste(cb->paste_userdata, text, len);
        }
    }
    if (data != NULL) {
        XFree(data);
    }

    cb->paste_pending = 0;
    cb->paste_try_string = 0;
    cb->on_paste = NULL;
    cb->paste_userdata = NULL;
    return changed ? CLIPBOARD_EVENT_PASTED : CLIPBOARD_EVENT_CONSUMED;
}

int clipboard_request_paste(Clipboard *cb, ClipboardPasteFn fn, void *userdata) {
    if (!cb || !cb->d || cb->win == None || !fn || cb->paste_pending) {
        return 0;
    }
    if (XGetSelectionOwner(cb->d, cb->clipboard) == None) {
        return 0;
    }
    cb->on_paste = fn;
    cb->paste_userdata = userdata;
    cb->paste_pending = 1;
    cb->paste_try_string = 0;
    XConvertSelection(cb->d, cb->clipboard, cb->utf8_string,
                      cb->property, cb->win, CurrentTime);
    XFlush(cb->d);
    return 1;
}

int clipboard_handle_event(Clipboard *cb, const XEvent *e) {
    if (!cb || cb->win == None || !e || e->xany.window != cb->win) {
        return CLIPBOARD_EVENT_NONE;
    }
    if (e->type == SelectionRequest) {
        handle_selection_request(cb, e);
        return CLIPBOARD_EVENT_CONSUMED;
    }
    if (e->type == SelectionClear) {
        if (e->xselectionclear.selection == cb->clipboard) {
            cb->has_owned = 0;
            cb->owned_len = 0;
            cb->owned[0] = '\0';
        }
        return CLIPBOARD_EVENT_CONSUMED;
    }
    if (e->type == SelectionNotify) {
        return handle_selection_notify(cb, e);
    }
    if (e->type == PropertyNotify) {
        return CLIPBOARD_EVENT_CONSUMED;
    }
    return CLIPBOARD_EVENT_NONE;
}
