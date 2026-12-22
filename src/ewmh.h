#ifndef XCLOCK_TINY_EWMH_H
#define XCLOCK_TINY_EWMH_H

#include <X11/Xlib.h>

typedef struct {
    Atom wm_delete;
    Atom wm_state;
    Atom state_above;
    Atom state_sticky;
    Atom state_skip_tb;
    Atom state_skip_pg;
    Atom wm_desktop;
    Atom wm_moveresize;
    Atom wm_wtype;
    Atom wtype_utility;
    Atom wtype_dialog;
    Atom wtype_popup;
    Atom user_time;
    Atom wm_pid;
    Atom motif_hints;
    Atom win_opacity;
    Atom net_wm_name;
    Atom utf8_string;
} EwmhAtoms;

void ewmh_init_atoms(Display *d, EwmhAtoms *atoms);

void update_locked_size_hints(Display *d, Window w,
                              int win_x, int win_y,
                              int width, int height,
                              int set_position);
void update_resizable_size_hints(Display *d, Window w,
                                 int min_width, int min_height);

void ewmh_configure_overlay_window(Display *d, Window w, const EwmhAtoms *atoms,
                                   const char *title, int has_argb,
                                   int opacity_pct, int click_through);

void ewmh_reinforce_overlay_states(Display *d, Window root, Window w,
                                   const EwmhAtoms *atoms);

void ewmh_start_move(Display *d, Window root, Window w,
                     const EwmhAtoms *atoms, int x_root, int y_root);

void ewmh_set_window_title_utf8(Display *d, Window w, const EwmhAtoms *atoms,
                                const char *ascii_fallback,
                                const char *utf8_title);

#endif
