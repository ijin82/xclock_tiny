# XClock Tiny

Ultra-lightweight (~3 MB RAM, 0% idle CPU) always-on-top clock and keyboard layout overlay for **GNOME Wayland** (tested on GNOME 48, running via XWayland).

Designed to keep the current time and active keyboard layout visible when the top panel is hidden or covered — especially handy on multi-monitor setups or on top of games.

<img alt="Screenshot From 2026-12-20 14-04-12" src="https://github.com/user-attachments/assets/7965bf86-2bff-495b-a0d6-f6b6b8a09bb2" />

## Features

- **Minimal footprint:** ~3 MB memory usage (+ ~0.5 MB for `gsettings monitor` while the layout indicator is enabled), pure C + X11/Xft/XRender/Fontconfig (no GTK/Qt toolkits).
- **Zero-overhead event loop:** sleeps via `poll()` between minute ticks and listens to a single persistent `gsettings monitor` stream for instant (<1 ms) keyboard layout updates.
- **Seamless GNOME Wayland integration:**
  - Automatically stays **Always on Top** and **Visible on All Workspaces** (no manual `Alt+Space` setup).
  - Automatically excluded from **`Alt+Tab`** and the **GNOME Dash** (no extra GNOME extensions required).
  - Native compositor-driven dragging across monitors (`_NET_WM_MOVERESIZE`) with automatic position persistence.
  - Never steals keyboard focus from active windows or games; includes an optional **Click-Through** HUD mode (`-c`).
- **Crisp 32-bit ARGB visuals:** anti-aliased rounded pill background with adjustable opacity while keeping the foreground text 100% opaque and sharp.
- **Built-in live Settings dialog:** right-click the clock to change font family, font size, keyboard layout visibility, text color, background color, and opacity in real time.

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

- **Left click + drag** — move the clock anywhere on screen (coordinates are saved automatically).
- **Right click** — open the context menu (**Settings...** / **Quit**).
- **GNOME Application Icon**:
  - **Left click** toggles the clock on or off.
  - **Right click** opens quick actions: **Settings...**, **Start in Normal Mode**, **Start in Click-Through Mode**, and **Quit Clock**.
- **Background daemon:** launching `xclock_tiny` from a terminal detaches automatically and frees the shell immediately; running it again replaces any active instance cleanly.

### Settings & Configuration

All options configured in **Settings...** apply live and are saved automatically to `~/.config/xclock-tiny/config` (or `$XDG_CONFIG_HOME/xclock-tiny/config`):

- **Font Family** — browse installed system fonts (defaults to `Cascadia Code` when available, with automatic monospace fallback).
- **Font Size** — `8` to `72` pt (default `18`), dynamically resizing the pill.
- **Keyboard Layout** — show or hide the active layout indicator (`en`, `ru`, etc.).
- **Text Color** — one-click color swatches or custom `#RRGGBB` input (default `#ffffff`).
- **Background & Opacity** — one-click color swatches, custom `#RRGGBB` input, and `10%–100%` opacity (default `#000000` at `80%`).

Window coordinates are persisted separately in `~/.local/state/xclock-tiny/position` (or `$XDG_STATE_HOME/xclock-tiny/position`).

### CLI Options

```bash
xclock_tiny                  # start (or switch active instance) in normal draggable mode
xclock_tiny -S               # start and open the Settings dialog immediately
xclock_tiny -c               # start in click-through mode (mouse clicks pass through to games)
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
