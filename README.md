# XClock Tiny

Ultra-lightweight (~3–4 MB private memory, 0% idle CPU) always-on-top clock, keyboard layout indicator, and multi-timer overlay for **GNOME Wayland** (tested on GNOME 48, running via XWayland).

Designed to keep the current time, active keyboard layout, and countdown timers visible when the top panel is hidden or covered — especially handy on multi-monitor setups, during focus sessions, or on top of games.

<img alt="Screenshot From 2026-12-20 14-04-12" src="https://github.com/user-attachments/assets/ee13288b-73ec-4be3-b838-d1df6f3e2765" />
<img alt="Screenshot From 2026-12-20 16-51-56" src="https://github.com/user-attachments/assets/ec17af79-b2de-4905-91f5-a0bac152dd8f" />

## Features

- **Minimal footprint:** ~3–4 MB private memory usage (+ ~0.5 MB for `gsettings monitor` while the keyboard layout indicator is enabled), pure C + X11/Xft/XRender/Fontconfig (no GTK/Qt toolkits). See [Memory usage](#memory-usage) for the difference between private memory and RSS.
- **Zero-overhead event loop:** sleeps via `poll()` between minute ticks when idle and listens to a single persistent `gsettings monitor` stream for instant (<1 ms) keyboard layout updates.
- **Seamless GNOME Wayland integration:**
  - Automatically stays **Always on Top** and **Visible on All Workspaces** (no manual `Alt+Space` setup).
  - Automatically excluded from **`Alt+Tab`** and the **GNOME Dash** (no extra GNOME extensions required).
  - Native compositor-driven dragging across monitors (`_NET_WM_MOVERESIZE`) with automatic position persistence.
  - Never steals keyboard focus from active windows or games; includes an optional **Click-Through** HUD mode (`-c`) for the main clock.
- **Crisp 32-bit ARGB visuals:** anti-aliased rounded pill background with adjustable opacity while keeping the foreground text 100% opaque and sharp.
- **Built-in live Settings dialog & EN/RU UI switcher:** right-click the clock to switch interface language (`English` / `Russian`) on the fly, toggle layout visibility, and customize font family, font size, text/background colors, and opacity in real time. Click the color preview square next to a text/background hex field to open a compact HSV color picker with a saturation/value area, hue slider, hex input, and preview.
- **Multi-timer countdown overlays & preset manager:**
  - Run up to **10 simultaneous** floating countdown timer pills inside the same single process (`CLOCK_MONOTONIC`).
  - Quick arbitrary `HH:MM:SS` launcher + curated default presets (`Break` 5m, `15m`, `25m`, `Focus` 40m in `#4cc9f0` blue, `Water` 45m, `1h`), with `+ New Preset`, `Edit`, `Copy` (duplicate), and `Delete`. The dialog is resizable and remembers its width and height. The quick timer remembers its last duration and `Show Seconds` state.
  - Presets can be reordered by dragging their rows; `Reset Presets` restores the default preset set.
  - Individual per-preset visual & notification settings: custom UTF-8/Cyrillic name, duration, `Show Name` on pill, `Show Seconds` (`MM:SS` / `HH:MM:SS` vs distraction-free minute display such as `10` or `1:05`), optional `Show Tooltip` (timer name on hover, off by default), font/size/colors/opacity, and GNOME desktop notifications with custom message.
  - Timer name and message fields support cursor navigation, selection, double-click select-all, `Ctrl+C` / `Ctrl+X` / `Ctrl+V` clipboard operations, and `Ctrl+Z` undo.
  - Right-click an active timer pill for `Pause` / `Resume`, `Restart`, `+5 min`, `Timer Settings...`, and `Stop Timer`. `+5 min` snoozes an expired timer or extends a running one.
  - Calm electronic-alarm expiration at `00:00`: switches to `#000000` black background with `#ff4d4d` red digits pulsing every 1.5 seconds while counting overtime upward (`+00:01`, `+00:02`, ...).

## Memory usage

The footprint figures above refer to **private memory**, not total RSS. Tools such as `ps`, `top`, GNOME System Monitor, and similar process viewers usually display RSS, which also includes shared, file-backed pages from `libc`, X11/Xft, FreeType, Fontconfig, HarfBuzz, and the loaded font files. Total RSS is therefore typically higher than private memory and can vary with the distribution, installed fonts, and whether dialogs have been opened.

The dialogs allocate their visual buffers only while they are open and release those resources on close. Fontconfig and glibc may retain caches or allocator arenas after their first use; that memory is reused rather than leaked.

## Install or Update from Release Archive

Download and extract the latest `xclock-tiny-v*-linux-*.tar.gz` archive from [Releases](../../releases), then run:

```bash
./install.sh install     # install or update binary, icons, and GNOME menu entry in ~/.local
./install.sh shortcut    # optional desktop shortcut
./install.sh uninstall   # completely remove app, icons, menu entry, config, and saved state
```

Running `./install.sh` without arguments opens an interactive menu. Re-running `./install.sh install` (or `./install.sh update`) from a newer release archive updates the existing user-space installation cleanly.

## Build & Install from Source

1. Install build dependencies:

```bash
# ALT Linux
sudo apt-get install gcc pkg-config libX11-devel libXft-devel libXext-devel libXrender-devel fontconfig-devel

# Debian / Ubuntu
sudo apt install gcc pkg-config libx11-dev libxft-dev libxext-dev libxrender-dev libfontconfig1-dev

# Fedora
sudo dnf install gcc pkgconf-pkg-config libX11-devel libXft-devel libXext-devel libXrender-devel fontconfig-devel

# Arch Linux
sudo pacman -S gcc pkgconf libx11 libxft libxext libxrender fontconfig
```

2. Build and install into user space (`~/.local/bin` and `~/.local/share`):

```bash
./install.sh install     # build from source and install into user space
./install.sh rebuild     # clean rebuild and install
./install.sh uninstall   # completely remove from user space

# Or using Make:
make                     # build ./xclock_tiny
make install             # build and install into user space
make release             # package dist/xclock-tiny-v*-linux-*.tar.gz + .sha256
```

## Controls & Usage

- **Main Clock Pill:**
  - **Left click + drag** — move anywhere on screen (position is saved automatically).
  - **Right click** — open context menu (**Timers...**, **Hide/Show Layout**, **Settings...**, **Quit**).
- **Countdown Timer Pills:**
  - **Left click + drag** — move independently (saved per preset automatically).
  - **Right click** — open timer menu (**Pause / Resume**, **Restart**, **Timer Settings...**, **Stop Timer**).
- **Color preview square (Settings / Timer Settings):**
  - **Left click** — open the color picker for that text/background color.
- **GNOME Application Icon:**
  - **Left click** toggles the clock on or off.
  - **Right click** opens quick actions: **Timers...**, **Settings...**, **Start in Normal Mode**, **Start in Click-Through Mode**, and **Quit Clock**.
- **Background daemon:** launching `xclock_tiny` from a terminal detaches automatically and frees the shell immediately; running it again replaces any active instance cleanly.

### Configuration Files

- `~/.config/xclock-tiny/config` (or `$XDG_CONFIG_HOME/xclock-tiny/config`) — UI language (`en`/`ru`), font family & size, keyboard layout visibility, text/background colors, opacity, the quick timer's last duration/`Show Seconds` state, and the Timers dialog size.
- `~/.config/xclock-tiny/timers.conf` — saved timer presets (name, duration, display & notification options, per-preset style, and remembered window coordinates).
- `~/.local/state/xclock-tiny/position` (or `$XDG_STATE_HOME/xclock-tiny/position`) — saved main clock coordinates.

### CLI Options

```bash
xclock_tiny                  # start (or switch active instance) in normal draggable mode
xclock_tiny -M               # start and open the Timers dialog immediately
xclock_tiny -d 5m            # start with a 5-minute countdown timer (repeatable: -d 10s -d 40m)
xclock_tiny -P Focus         # start a saved timer preset by name
xclock_tiny -d 40m -N        # start a 40-minute timer without seconds (minute-level display)
xclock_tiny -S               # start and open the Settings dialog immediately
xclock_tiny -c               # start in click-through mode (mouse clicks pass through main clock)
xclock_tiny -t               # toggle clock on/off (ideal for a custom GNOME keyboard shortcut)
xclock_tiny -q               # quit running clock instance
xclock_tiny -f "Fira Mono"   # override font family for this session
xclock_tiny -z 22            # override font size for this session
xclock_tiny -L               # hide keyboard layout indicator for this session
xclock_tiny -T "#ffd166"     # override text color (#RRGGBB)
xclock_tiny -B "#1e1e2e"     # override background color (#RRGGBB)
xclock_tiny -o 75            # override background opacity (10-100%)
xclock_tiny -F               # run in foreground (do not detach from terminal)
xclock_tiny -v               # show version
xclock_tiny -h               # show help
```

## License

Released under the [MIT License](LICENSE).
