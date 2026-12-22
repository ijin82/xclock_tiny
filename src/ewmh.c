#define _DEFAULT_SOURCE

#include "ewmh.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define NET_WM_STATE_ADD 1L
#define NET_WM_MOVERESIZE_MOVE 8L
#define ALL_WORKSPACES 0xFFFFFFFFUL

typedef struct {
    unsigned long flags, functions, decorations;
    long input_mode;
    unsigned long status;
} PropMotifHints;

void ewmh_init_atoms(Display *d, EwmhAtoms *a) {
    a->wm_delete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    a->wm_state = XInternAtom(d, "_NET_WM_STATE", False);
    a->state_above = XInternAtom(d, "_NET_WM_STATE_ABOVE", False);
    a->state_sticky = XInternAtom(d, "_NET_WM_STATE_STICKY", False);
    a->state_skip_tb = XInternAtom(d, "_NET_WM_STATE_SKIP_TASKBAR", False);
    a->state_skip_pg = XInternAtom(d, "_NET_WM_STATE_SKIP_PAGER", False);
    a->wm_desktop = XInternAtom(d, "_NET_WM_DESKTOP", False);
    a->wm_moveresize = XInternAtom(d, "_NET_WM_MOVERESIZE", False);
    a->wm_wtype = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    a->wtype_utility = XInternAtom(d, "_NET_WM_WINDOW_TYPE_UTILITY", False);
    a->wtype_dialog = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DIALOG", False);
    a->wtype_popup = XInternAtom(d, "_NET_WM_WINDOW_TYPE_POPUP_MENU", False);
    a->user_time = XInternAtom(d, "_NET_WM_USER_TIME", False);
    a->wm_pid = XInternAtom(d, "_NET_WM_PID", False);
    a->motif_hints = XInternAtom(d, "_MOTIF_WM_HINTS", False);
    a->win_opacity = XInternAtom(d, "_NET_WM_WINDOW_OPACITY", False);
    a->net_wm_name = XInternAtom(d, "_NET_WM_NAME", False);
    a->utf8_string = XInternAtom(d, "UTF8_STRING", False);
}

void update_locked_size_hints(Display *d, Window w,
                              int win_x, int win_y,
                              int width, int height,
                              int set_position) {
    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = PMinSize | PMaxSize;
    hints.min_width = hints.max_width = width;
    hints.min_height = hints.max_height = height;
    if (set_position) {
        hints.flags |= USPosition | PPosition;
        hints.x = win_x;
        hints.y = win_y;
    }
    XSetWMNormalHints(d, w, &hints);
}

void update_resizable_size_hints(Display *d, Window w,
                                 int min_width, int min_height) {
    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = PMinSize;
    hints.min_width = min_width;
    hints.min_height = min_height;
    XSetWMNormalHints(d, w, &hints);
}

void ewmh_set_window_title_utf8(Display *d, Window w, const EwmhAtoms *atoms,
                                const char *ascii_fallback,
                                const char *utf8_title) {
    if (ascii_fallback) {
        XStoreName(d, w, ascii_fallback);
    }
    if (utf8_title) {
        XChangeProperty(d, w, atoms->net_wm_name, atoms->utf8_string, 8,
                        PropModeReplace, (const unsigned char *)utf8_title,
                        (int)strlen(utf8_title));
    }
}

void ewmh_configure_overlay_window(Display *d, Window w, const EwmhAtoms *atoms,
                                   const char *title, int has_argb,
                                   int opacity_pct, int click_through) {
    XWMHints *wm_hints = XAllocWMHints();
    if (wm_hints) {
        wm_hints->flags = InputHint;
        wm_hints->input = False;
        XSetWMHints(d, w, wm_hints);
        XFree(wm_hints);
    }

    unsigned long user_time = 0UL;
    XChangeProperty(d, w, atoms->user_time, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&user_time, 1);

    unsigned long pid_val = (unsigned long)getpid();
    XChangeProperty(d, w, atoms->wm_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid_val, 1);

    PropMotifHints motif_hints = {2, 0, 0, 0, 0};
    XChangeProperty(d, w, atoms->motif_hints, atoms->motif_hints, 32,
                    PropModeReplace, (unsigned char *)&motif_hints, 5);

    if (!has_argb) {
        double frac = (double)opacity_pct / 100.0;
        unsigned long opacity = (unsigned long)(frac * (double)0xFFFFFFFFUL);
        XChangeProperty(d, w, atoms->win_opacity, XA_CARDINAL, 32,
                        PropModeReplace, (unsigned char *)&opacity, 1);
    }

    Atom wtype = atoms->wtype_utility;
    XChangeProperty(d, w, atoms->wm_wtype, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&wtype, 1);

    Atom states[4] = {
        atoms->state_above,
        atoms->state_sticky,
        atoms->state_skip_tb,
        atoms->state_skip_pg
    };
    XChangeProperty(d, w, atoms->wm_state, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)states, 4);

    unsigned long desktop_all = ALL_WORKSPACES;
    XChangeProperty(d, w, atoms->wm_desktop, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&desktop_all, 1);

    if (click_through) {
        int shape_event = 0, shape_error = 0;
        if (XShapeQueryExtension(d, &shape_event, &shape_error)) {
            XShapeCombineRectangles(d, w, ShapeInput, 0, 0, NULL, 0,
                                    ShapeSet, YXBanded);
        } else {
            fprintf(stderr,
                    "xclock_tiny: XShape extension unavailable; click-through disabled\n");
        }
    }

    XClassHint *class_hint = XAllocClassHint();
    if (class_hint) {
        class_hint->res_name = "xclocktiny";
        class_hint->res_class = "XClockTiny";
        XSetClassHint(d, w, class_hint);
        XFree(class_hint);
    }

    Atom wm_del = atoms->wm_delete;
    XSetWMProtocols(d, w, &wm_del, 1);

    ewmh_set_window_title_utf8(d, w, atoms, title, title);

    long event_mask = ExposureMask | StructureNotifyMask;
    if (!click_through) {
        event_mask |= ButtonPressMask;
    }
    XSelectInput(d, w, event_mask);
}

static void send_wm_state_add(Display *d, Window root, Window w,
                              Atom wm_state, Atom state1, Atom state2) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = wm_state;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = NET_WM_STATE_ADD;
    ev.xclient.data.l[1] = (long)state1;
    ev.xclient.data.l[2] = (long)state2;
    ev.xclient.data.l[3] = 1L;
    XSendEvent(d, root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

void ewmh_reinforce_overlay_states(Display *d, Window root, Window w,
                                   const EwmhAtoms *atoms) {
    send_wm_state_add(d, root, w, atoms->wm_state,
                      atoms->state_above, atoms->state_sticky);
    send_wm_state_add(d, root, w, atoms->wm_state,
                      atoms->state_skip_tb, atoms->state_skip_pg);

    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = atoms->wm_desktop;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = (long)ALL_WORKSPACES;
    ev.xclient.data.l[1] = 1L;
    XSendEvent(d, root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

void ewmh_start_move(Display *d, Window root, Window w,
                     const EwmhAtoms *atoms, int x_root, int y_root) {
    XUngrabPointer(d, CurrentTime);

    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = atoms->wm_moveresize;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = x_root;
    ev.xclient.data.l[1] = y_root;
    ev.xclient.data.l[2] = NET_WM_MOVERESIZE_MOVE;
    ev.xclient.data.l[3] = Button1;
    ev.xclient.data.l[4] = 1L;
    XSendEvent(d, root, False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(d);
}
