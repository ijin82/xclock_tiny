# Development Plan (`xclock-tiny`)

Primary target environment: **GNOME Wayland (tested on GNOME 48, running via XWayland / Mutter)**.
Core design goal: preserve the ultra-low ~1 MB memory footprint and single-binary simplicity while making the widget zero-overhead, visually crisp, and seamlessly integrated with GNOME Wayland.

---

## Phase 1: Event Loop & Performance (High Priority)

- [x] **Eliminate periodic subprocess spawning (`popen` 5x/sec)**
  - Replace the per-tick `popen("gsettings get org.gnome.desktop.input-sources mru-sources", "r")` call (currently spawning 300 processes/min) with a **single persistent monitor process**: `popen("gsettings monitor org.gnome.desktop.input-sources mru-sources", "r")` in non-blocking mode.
  - Perform one initial read on startup, with a fallback to `org.gnome.desktop.input-sources sources` when `mru-sources` is empty (`@a(ss) []`, e.g., right after session login before the first layout switch).
- [x] **Switch from `usleep(200000)` polling to an event-driven `poll()` loop**
  - Poll `ConnectionNumber(d)` (X11 socket FD) and the `gsettings monitor` pipe FD simultaneously.
  - Calculate the `poll()` timeout dynamically to wake up precisely at the next minute boundary (`(60 - tm_sec) * 1000` ms, or 1000 ms if seconds display is enabled).
  - Achieve **0 wakeups/sec when idle** and **instant (<1 ms) response** to mouse input and keyboard layout switches.

---

## Phase 2: GNOME Wayland / Mutter Integration (EWMH)

- [ ] **Automatic "Always on Top" and "Visible on All Workspaces"**
  - Set `_NET_WM_STATE_ABOVE` and `_NET_WM_STATE_STICKY` (both via window properties before mapping and via root-window `ClientMessage` after mapping so Mutter applies them reliably without manual `Alt+Space`).
- [ ] **Hide from `Alt+Tab` and GNOME Dash automatically**
  - Set `_NET_WM_WINDOW_TYPE` to `_NET_WM_WINDOW_TYPE_UTILITY` (or `_NET_WM_WINDOW_TYPE_DOCK`) combined with `_NET_WM_STATE_SKIP_TASKBAR` and `_NET_WM_STATE_SKIP_PAGER` to remove the external *Alt-Tab Hide* extension requirement.
- [ ] **Native compositor-driven window dragging (`_NET_WM_MOVERESIZE`)**
  - Replace manual `MotionNotify` + `XMoveWindow` dragging with an EWMH `_NET_WM_MOVERESIZE` (`_NET_WM_MOVERESIZE_MOVE = 8`) client message on left-button press so Mutter handles dragging smoothly across monitors and fractional scaling boundaries.
- [ ] **Prevent focus stealing & add optional Click-Through mode (for gaming)**
  - Set `XWMHints` (`input = False`) and `_NET_WM_USER_TIME = 0` so launching or clicking the clock never steals keyboard focus from games or active windows.
  - Add an optional click-through mode (via CLI flag `--click-through` using an empty `ShapeInput` region via `XShapeCombineRectangles`) so mouse clicks pass straight through the overlay.
- [ ] **Persist window position across restarts**
  - Save the last window coordinates `(x, y)` to `$XDG_STATE_HOME/xclock-tiny/position` (fallback `~/.local/state/xclock-tiny/position`) on move/exit and restore them on startup.

---

## Phase 3: Visual Quality, Fonts & HiDPI

- [ ] **32-bit ARGB visual & smooth rounded pill background**
  - Replace 24-bit `XCreateSimpleWindow` + `_NET_WM_WINDOW_OPACITY` (which dims both the background and the text) with a 32-bit `TrueColor` ARGB visual (`XMatchVisualInfo`).
  - Render a translucent background (`rgba(0, 0, 0, 0.75)`) with smooth anti-aliased rounded corners (via `XRender` or lightweight primitives) while keeping the foreground text **100% opaque white** for maximum contrast.
- [ ] **Robust monospace font fallback chain**
  - Replace hardcoded `"Cascadia Code-18:bold"` with a safe monospace fallback list: `"Cascadia Code,Adwaita Mono,JetBrains Mono,DejaVu Sans Mono,monospace-18:bold"`.
- [ ] **Dynamic window sizing & text centering (`XftTextExtentsUtf8`)**
  - Measure rendered string extents dynamically instead of hardcoding `140x34` and `(15, 25)`, preventing clipped or off-center text under custom fonts or HiDPI `Xft.dpi` scaling.

---

## Phase 4: Code Hygiene, Build System & Desktop Packaging

- [ ] **Code cleanup & safety in `xclock_tiny.c`**
  - Add explicit standard headers (`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<ctype.h>`, `<poll.h>`).
  - Remove dead XKB initialization code and unused variables (`xkb_state`, `last_group`, `last_final_str`, `layout`, `radius`), and translate remaining Russian comments to English.
  - Add `NULL` checks for `XOpenDisplay`, `XftFontOpenName`, and `XftDrawCreate`.
  - Support graceful shutdown via `WM_DELETE_WINDOW` and `SIGINT`/`SIGTERM` (freeing Xft/X11 resources and closing pipes cleanly).
  - Set `_NET_WM_PID` for proper GNOME process-to-window association.
- [ ] **Fix `xclock_tiny.desktop`**
  - Remove the duplicate `StartupWMClass=ru.altlinux.xclock_tiny.widget` entry so only `StartupWMClass=XClockTiny` remains and passes `desktop-file-validate`.
- [ ] **Add `Makefile` & improve installation (`setup.sh`)**
  - Create a portable `Makefile` using `pkg-config --cflags --libs x11 xft xext xrender` with `-O2 -Wall -Wextra` and `install` / `uninstall` targets (`PREFIX ?= $(HOME)/.local`).
  - Install the binary to `~/.local/bin/xclock_tiny` and the icon to `~/.local/share/icons/hicolor/256x256/apps/xclock_tiny.png` instead of pointing `.desktop` paths into the git working directory.
  - Document build dependencies in `README.md` for ALT Linux (`apt-get install libX11-devel ...`), Debian/Ubuntu (`apt install libx11-dev ...`), and Fedora (`dnf install libX11-devel ...`).

---

## Phase 5: Lightweight Configuration & Future Architecture

- [ ] **Zero-bloat CLI configuration (`getopt`)**
  - Support command-line options without external config libraries:
    - `-f <font>` — custom Xft font pattern
    - `-o <0.0-1.0>` — background opacity
    - `-s` — show seconds (`%H:%M:%S`)
    - `-L` — hide keyboard layout indicator
    - `-c` — enable click-through mode
    - `-x <px> -y <px>` — initial window position
  - Optionally read defaults from `$XDG_CONFIG_HOME/xclock-tiny/config` (simple `key=value` parser) or `Xresources`.
- [ ] **Evaluate long-term distribution strategy (Flathub vs. Native GNOME Extension)**
  - *Flatpak/Flathub caveats:* Sandboxed apps cannot invoke host `gsettings` for `org.gnome.desktop.input-sources` without `dconf` hole-punching, and XWayland-only apps receive a legacy windowing warning on Flathub.
  - *Alternative native GNOME Wayland track:* Consider offering a companion ~80-line GNOME Shell Extension (`Main.layoutManager.addTopChrome`) for users who need overlay rendering directly above single-monitor native Wayland fullscreen games.
