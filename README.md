# XClock Tiny

Tiny clock app for GNOME (tested on 48 version, wayland session).

It is designed to display the clock on top of other windows when the main panel is hidden or inaccessible.  
It is convenient for use with two or more monitors, as a system clock on top of games.

<img width="1053" height="656" alt="Screenshot From 2026-05-12 13-03-01" src="https://github.com/user-attachments/assets/6953cc3b-94b5-4251-9671-dba7b0c27c22" />

## Install from Release Archive

Download and extract the latest `xclock-tiny-v*-linux-*.tar.gz` release archive, then run:

```bash
./install.sh install     # install or update binary, icons, and menu entry in ~/.local
./install.sh shortcut    # optional desktop shortcut
./install.sh uninstall   # completely remove app, icons, menu entry, and saved state
```

Running `./install.sh` with no arguments opens an interactive menu.

## Build & Install from Source

Install development packages first:

```bash
# ALT Linux
sudo apt-get install gcc pkg-config libX11-devel libXft-devel libXext-devel libXrender-devel

# Debian / Ubuntu
sudo apt install gcc pkg-config libx11-dev libxft-dev libxext-dev libxrender-dev

# Fedora
sudo dnf install gcc pkgconf-pkg-config libX11-devel libXft-devel libXext-devel libXrender-devel
```

Build, install, or create a release archive:

```bash
./install.sh install     # build and install into ~/.local/bin and ~/.local/share
./install.sh rebuild     # clean rebuild and install
./install.sh uninstall   # completely remove from user space

# Or via Make:
make                     # build ./xclock_tiny
make install             # build and install into user space
make release             # build dist/xclock-tiny-v*-linux-*.tar.gz release package
```

## Info & Controls

- Memory usage: ~1 MB
- Launches in the background automatically (immediately freeing the terminal)
- Single-instance lock: running `xclock_tiny` again cleanly replaces any active instance
- **Left click** — drag window (position is saved automatically across restarts)
- **Right click** — exit
- **GNOME App Icon**:
  - Left-clicking the icon toggles the clock on/off
  - Right-clicking the icon offers **Start in Normal Mode**, **Start in Click-Through Mode**, and **Quit Clock**

### CLI Options

```bash
xclock_tiny                  # start (or switch active instance) in normal draggable mode
xclock_tiny -c               # start in click-through mode (mouse clicks pass through to games)
xclock_tiny -t               # toggle clock on/off (ideal for a custom GNOME hotkey)
xclock_tiny -q               # quit running clock instance
xclock_tiny -F               # run in foreground (do not detach from terminal)
xclock_tiny -v               # print version
xclock_tiny -h               # show help
```

**No configuration included**, but for now you can easily fix the code by yourself, it's quite simple.

## Plans

- Configuration options
- Flathub submission
