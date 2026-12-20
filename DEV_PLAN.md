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

- [x] **Automatic "Always on Top" and "Visible on All Workspaces"**
  - Set `_NET_WM_STATE_ABOVE` and `_NET_WM_STATE_STICKY` (both via window properties before mapping and via root-window `ClientMessage` after mapping so Mutter applies them reliably without manual `Alt+Space`).
- [x] **Hide from `Alt+Tab` and GNOME Dash automatically**
  - Set `_NET_WM_WINDOW_TYPE` to `_NET_WM_WINDOW_TYPE_UTILITY` (or `_NET_WM_WINDOW_TYPE_DOCK`) combined with `_NET_WM_STATE_SKIP_TASKBAR` and `_NET_WM_STATE_SKIP_PAGER` to remove the external *Alt-Tab Hide* extension requirement.
- [x] **Native compositor-driven window dragging (`_NET_WM_MOVERESIZE`)**
  - Replace manual `MotionNotify` + `XMoveWindow` dragging with an EWMH `_NET_WM_MOVERESIZE` (`_NET_WM_MOVERESIZE_MOVE = 8`) client message on left-button press so Mutter handles dragging smoothly across monitors and fractional scaling boundaries.
- [x] **Prevent focus stealing & add optional Click-Through mode (for gaming)**
  - Set `XWMHints` (`input = False`) and `_NET_WM_USER_TIME = 0` so launching or clicking the clock never steals keyboard focus from games or active windows.
  - Add an optional click-through mode (via CLI flag `--click-through` using an empty `ShapeInput` region via `XShapeCombineRectangles`) so mouse clicks pass straight through the overlay.
  - Auto-detach from terminal by default (`-F` / `--foreground` to keep attached), enforce single-instance PID `flock`, and support `--toggle` (`-t`), `--quit` (`-q`), and GNOME `.desktop` right-click actions to control or close click-through instances effortlessly.
- [x] **Persist window position across restarts**
  - Save the last window coordinates `(x, y)` to `$XDG_STATE_HOME/xclock-tiny/position` (fallback `~/.local/state/xclock-tiny/position`) on move/exit and restore them on startup.

---

## Phase 3: Visual Quality, Fonts & HiDPI

- [x] **32-bit ARGB visual & smooth rounded pill background**
  - Replace 24-bit `XCreateSimpleWindow` + `_NET_WM_WINDOW_OPACITY` (which dims both the background and the text) with a 32-bit `TrueColor` ARGB visual (`XMatchVisualInfo`).
  - Render a translucent background (`rgba(0, 0, 0, 0.75)`) with smooth anti-aliased rounded corners (via `XRender` or lightweight primitives) while keeping the foreground text **100% opaque white** for maximum contrast.
- [x] **Robust monospace font fallback chain**
  - Replace hardcoded `"Cascadia Code-18:bold"` with a safe monospace fallback list: `"Cascadia Code,Adwaita Mono,JetBrains Mono,DejaVu Sans Mono,monospace-18:bold"`.
- [x] **Dynamic window sizing & text centering (`XftTextExtentsUtf8`)**
  - Measure rendered string extents dynamically instead of hardcoding `140x34` and `(15, 25)`, preventing clipped or off-center text under custom fonts or HiDPI `Xft.dpi` scaling.

---

## Phase 4: Code Hygiene, Build System & Desktop Packaging

- [x] **Code cleanup & safety in `xclock_tiny.c`**
  - Add explicit standard headers (`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<ctype.h>`, `<poll.h>`).
  - Remove dead XKB initialization code and unused variables (`xkb_state`, `last_group`, `last_final_str`, `layout`, `radius`), and translate remaining Russian comments to English.
  - Add `NULL` checks for `XOpenDisplay`, `XftFontOpenName`, and `XftDrawCreate`.
  - Support graceful shutdown via `WM_DELETE_WINDOW` and `SIGINT`/`SIGTERM` (freeing Xft/X11 resources and closing pipes cleanly).
  - Set `_NET_WM_PID` for proper GNOME process-to-window association.
- [x] **Fix `xclock_tiny.desktop`**
  - Remove the duplicate `StartupWMClass=ru.altlinux.xclock_tiny.widget` entry so only `StartupWMClass=XClockTiny` remains and passes `desktop-file-validate`.
- [x] **Add `Makefile` & improve installation (`install.sh` + `package-release.sh`)**
  - Create a portable `Makefile` using `pkg-config --cflags --libs x11 xft xext` with `-O2 -Wall -Wextra` and `install` / `update` / `uninstall` / `release` targets.
  - Replace `setup.sh` with `install.sh` + `package-release.sh` + `VERSION`: support building & installing from source, updating in user space (`~/.local/bin`, `~/.local/share/icons/hicolor`, `~/.local/share/applications`) from a prebuilt release `.tar.gz` archive, and full clean uninstallation (including saved state).
  - Document build dependencies in `README.md` for ALT Linux (`apt-get install libX11-devel ...`), Debian/Ubuntu (`apt install libx11-dev ...`), and Fedora (`dnf install libX11-devel ...`).

---

## Phase 5: Context Menu, Settings Dialog & Persistent Config

- [ ] **Right-click popup context menu (pure X11/Xft, zero idle RAM overhead)**
  - Replace immediate right-click exit with a lightweight GNOME-styled dark popup menu (`Settings...` and `Quit`), dismissing cleanly when clicking outside or pressing `Escape`.
- [ ] **Lightweight on-demand Settings window (`libX11` + `libXft` + `libfontconfig`)**
  - Allocate the settings window and font list only while open and destroy all its resources on close so normal clock memory usage stays at ~1 MB (no heavy GUI toolkits).
  - Provide live, real-time preview on the clock for:
    - **Font size**: stepper controls (`-` / `+`), defaulting to `18` (auto-resizing the clock window dynamically).
    - **Font family**: selector populated from installed system fonts via `libfontconfig` (`FcFontList`, already linked through `libXft`), defaulting to `Cascadia Code` if installed in the system (with monospace fallback otherwise).
    - **Show keyboard layout**: toggle switch/checkbox (`on` by default); hiding the layout shrinks the clock cleanly to `HH:MM` and stops the `gsettings monitor` subprocess while disabled.
    - **Text color**: preset color swatches + editable `#RRGGBB` hex input, defaulting to `#ffffff` (white, as current).
    - **Background color**: preset color swatches + editable `#RRGGBB` hex input (with background opacity control), defaulting to `#000000` at `0.80` opacity (black translucent, as current).
- [ ] **Persist user settings & CLI overrides**
  - Save and load settings automatically in `$XDG_CONFIG_HOME/xclock-tiny/config` (fallback `~/.config/xclock-tiny/config`) using a minimal `key=value` format (`font_family`, `font_size`, `show_layout`, `text_color`, `bg_color`, `opacity`).
  - Support optional CLI overrides (`-f`, `-o`, `-s`, `-L`, `-x`, `-y`) via `getopt_long`.

---

## Phase 6: Long-Term Distribution Strategy

- [ ] **Evaluate long-term distribution strategy (Flathub vs. Native GNOME Extension)**
  - *Flatpak/Flathub caveats:* Sandboxed apps cannot invoke host `gsettings` for `org.gnome.desktop.input-sources` without `dconf` hole-punching, and XWayland-only apps receive a legacy windowing warning on Flathub.
  - *Alternative native GNOME Wayland track:* Consider offering a companion ~80-line GNOME Shell Extension (`Main.layoutManager.addTopChrome`) for users who need overlay rendering directly above single-monitor native Wayland fullscreen games.
