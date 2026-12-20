#!/usr/bin/env bash
# XClock Tiny installer: build, user-space binary, icons, desktop entry, update, and uninstall.
#
#   ./install.sh            — interactive menu: install/update or uninstall
#   ./install.sh install    — build from source (or use release binary) and install/update
#   ./install.sh update     — alias for install (install or update in user space)
#   ./install.sh rebuild    — clean rebuild from sources and install
#   ./install.sh lite       — install the already built binary without rebuilding
#   ./install.sh shortcut   — create a desktop shortcut
#   ./install.sh uninstall  — remove the app, icons, menu entry, shortcut, and saved state
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${SCRIPT_DIR}"

APP_NAME="xclock_tiny"
APP_SLUG="xclock-tiny"
APP_TITLE="XClock Tiny"
WM_CLASS="XClockTiny"
APP_COMMENT="Tiny always-on-top clock and keyboard layout overlay for GNOME"

DATA_HOME="${XDG_DATA_HOME:-${HOME}/.local/share}"
BIN_DIR="${XDG_BIN_HOME:-${HOME}/.local/bin}"
DESKTOP_DIR="${DATA_HOME}/applications"
DESKTOP_FILE="${DESKTOP_DIR}/${APP_NAME}.desktop"
ICON_THEME_DIR="${DATA_HOME}/icons/hicolor"
ICON_SIZES=(16 24 32 48 64 128 256 512)
CONFIG_DIR="${XDG_CONFIG_HOME:-${HOME}/.config}/${APP_SLUG}"
STATE_DIR="${XDG_STATE_HOME:-${HOME}/.local/state}/${APP_SLUG}"

SOURCE_DIR="${SCRIPT_DIR}/src"
APP_HEADER="${SOURCE_DIR}/app.h"
ICON_SOURCE="${SCRIPT_DIR}/${APP_NAME}.png"
TARGET_BIN="${SCRIPT_DIR}/${APP_NAME}"
CC_BIN="${CC:-gcc}"

is_source_checkout() {
    [ -f "${SOURCE_DIR}/main.c" ]
}

# Project version without the leading "v".
project_version() {
    if [ -f "${SCRIPT_DIR}/VERSION" ]; then
        xargs < "${SCRIPT_DIR}/VERSION" | sed 's/^v//'
    elif [ -f "${APP_HEADER}" ]; then
        sed -n 's/^#define XCLOCK_TINY_VERSION "v\{0,1\}\(.*\)"/\1/p' "${APP_HEADER}" | head -n 1
    fi
}

# Version reported by a built binary ("xclock_tiny v0.2.0" -> "0.2.0").
binary_version() {
    "$1" --version 2>/dev/null | awk 'NR == 1 { print $NF }' | sed 's/^v//'
}

info() {
    echo "==> $*"
}

warn() {
    echo "!!! $*" >&2
}

die() {
    echo "Error: $*" >&2
    exit 1
}

check_deps() {
    if ! command -v "${CC_BIN}" >/dev/null 2>&1; then
        if command -v cc >/dev/null 2>&1; then
            CC_BIN="cc"
        else
            die "C compiler (${CC_BIN}) not found. Install gcc."
        fi
    fi

    command -v pkg-config >/dev/null 2>&1 \
        || die "pkg-config not found. Install pkg-config."

    local pkg
    for pkg in x11 xft xext xrender fontconfig; do
        pkg-config --exists "${pkg}" 2>/dev/null \
            || die "Development files for '${pkg}' not found (e.g. libX11-devel / libx11-dev)."
    done

    echo "    compiler:   $(${CC_BIN} --version | head -n 1)"
    echo "    x11:        $(pkg-config --modversion x11)"
    echo "    xft:        $(pkg-config --modversion xft)"
    echo "    xext:       $(pkg-config --modversion xext)"
    echo "    xrender:    $(pkg-config --modversion xrender)"
    echo "    fontconfig: $(pkg-config --modversion fontconfig)"
}

build_app() {
    local ver ver_flag=()
    ver="$(project_version)"
    if [ -n "${ver}" ]; then
        ver_flag=("-DXCLOCK_TINY_VERSION=\"v${ver}\"")
    fi

    info "Building ${APP_TITLE}..."
    # shellcheck disable=SC2046
    "${CC_BIN}" -Wall -Wextra -O2 -I"${SOURCE_DIR}" "${ver_flag[@]}" \
        "${SOURCE_DIR}"/*.c -o "${TARGET_BIN}" \
        $(pkg-config --cflags --libs x11 xft xext xrender fontconfig) -lm
}

# --- icons ------------------------------------------------------------------

install_icons() {
    [ -f "${ICON_SOURCE}" ] || die "Icon not found: ${ICON_SOURCE}"

    info "Installing icons to ${ICON_THEME_DIR}..."
    mkdir -p "${ICON_THEME_DIR}/512x512/apps"
    install -m 644 "${ICON_SOURCE}" "${ICON_THEME_DIR}/512x512/apps/${APP_NAME}.png"

    if command -v python3 >/dev/null 2>&1 \
        && python3 -c "import gi; gi.require_version('GdkPixbuf', '2.0'); from gi.repository import GdkPixbuf" >/dev/null 2>&1; then
        python3 - "${ICON_SOURCE}" "${ICON_THEME_DIR}" "${APP_NAME}" <<'PYEOF'
import os
import sys
import gi
gi.require_version("GdkPixbuf", "2.0")
from gi.repository import GdkPixbuf

source, base, name = sys.argv[1], sys.argv[2], sys.argv[3]
for size in (16, 24, 32, 48, 64, 128, 256):
    target_dir = os.path.join(base, f"{size}x{size}", "apps")
    os.makedirs(target_dir, exist_ok=True)
    pixbuf = GdkPixbuf.Pixbuf.new_from_file_at_scale(source, size, size, True)
    pixbuf.savev(os.path.join(target_dir, f"{name}.png"), "png", [], [])
PYEOF
    fi

    refresh_icon_cache
}

refresh_icon_cache() {
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -f -t "${ICON_THEME_DIR}" 2>/dev/null || true
    fi
}

remove_icons() {
    local size target_dir
    for size in "${ICON_SIZES[@]}"; do
        target_dir="${ICON_THEME_DIR}/${size}x${size}/apps"
        rm -f "${target_dir}/${APP_NAME}.png"
    done
    refresh_icon_cache
    echo "  Removed icons from ${ICON_THEME_DIR}"
}

# --- desktop entry -----------------------------------------------------------

write_desktop_entry() {
    info "Registering the application in ${DESKTOP_DIR}..."
    mkdir -p "${DESKTOP_DIR}"

    cat <<EOF > "${DESKTOP_FILE}"
[Desktop Entry]
Type=Application
Version=1.0
Name=${APP_TITLE}
GenericName=Desktop Clock
Comment=${APP_COMMENT}
Exec=${BIN_DIR}/${APP_NAME} --toggle
TryExec=${BIN_DIR}/${APP_NAME}
Icon=${APP_NAME}
Terminal=false
Categories=Utility;Clock;
Keywords=clock;time;overlay;layout;
StartupNotify=false
StartupWMClass=${WM_CLASS}
Actions=Timers;Settings;NormalMode;ClickThrough;Quit;

[Desktop Action Timers]
Name=Timers...
Exec=${BIN_DIR}/${APP_NAME} --timers

[Desktop Action Settings]
Name=Settings...
Exec=${BIN_DIR}/${APP_NAME} --settings

[Desktop Action NormalMode]
Name=Start in Normal Mode
Exec=${BIN_DIR}/${APP_NAME}

[Desktop Action ClickThrough]
Name=Start in Click-Through Mode
Exec=${BIN_DIR}/${APP_NAME} --click-through

[Desktop Action Quit]
Name=Quit Clock
Exec=${BIN_DIR}/${APP_NAME} --quit
EOF

    chmod 644 "${DESKTOP_FILE}"
    update_desktop_database
}

remove_desktop_entry() {
    if [ -f "${DESKTOP_FILE}" ]; then
        rm -f "${DESKTOP_FILE}"
        update_desktop_database
        echo "  Removed ${DESKTOP_FILE}"
    fi
}

update_desktop_database() {
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "${DESKTOP_DIR}" 2>/dev/null || true
    fi
}

# --- desktop shortcut --------------------------------------------------------

desktop_dir() {
    local dir
    dir="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
    if [ -z "${dir}" ] || [ ! -d "${dir}" ]; then
        dir="${HOME}/Desktop"
    fi
    echo "${dir}"
}

create_shortcut() {
    local dir shortcut

    [ -f "${DESKTOP_FILE}" ] \
        || die "the application is not installed yet: run ./install.sh install"
    [ -x "${BIN_DIR}/${APP_NAME}" ] \
        || die "the application is not installed yet: run ./install.sh install"

    dir="$(desktop_dir)"
    mkdir -p "${dir}"
    shortcut="${dir}/${APP_NAME}.desktop"

    info "Creating the desktop shortcut..."
    cp -f "${DESKTOP_FILE}" "${shortcut}"
    chmod +x "${shortcut}"

    # GNOME Files requires the trusted metadata flag for desktop launchers.
    if command -v gio >/dev/null 2>&1; then
        gio set "${shortcut}" metadata::trusted true 2>/dev/null || true
    fi

    echo "  Shortcut: ${shortcut}"
}

remove_desktop_shortcut() {
    local shortcut
    shortcut="$(desktop_dir)/${APP_NAME}.desktop"

    if [ -f "${shortcut}" ]; then
        rm -f "${shortcut}"
        echo "  Removed ${shortcut}"
    fi
}

# --- install / update / uninstall -------------------------------------------

copy_files() {
    local action="installed"
    if [ -x "${BIN_DIR}/${APP_NAME}" ]; then
        action="updated"
    fi

    [ -x "${TARGET_BIN}" ] || die "binary not found: ${TARGET_BIN}"

    info "Installing the binary to ${BIN_DIR}..."
    mkdir -p "${BIN_DIR}"
    install -m 755 "${TARGET_BIN}" "${BIN_DIR}/${APP_NAME}"

    install_icons
    write_desktop_entry

    echo ""
    echo "✓ ${APP_TITLE} ${action}."
    echo "  Binary:     ${BIN_DIR}/${APP_NAME}"
    echo "  Menu entry: ${DESKTOP_FILE}"
    echo "  Icon:       ${ICON_THEME_DIR}/512x512/apps/${APP_NAME}.png"
    echo "  Version:    $("${BIN_DIR}/${APP_NAME}" --version 2>/dev/null || echo unknown)"
    echo "  State dir:  ${STATE_DIR}"
    echo ""

    case ":${PATH}:" in
        *":${BIN_DIR}:"*) ;;
        *)
            warn "${BIN_DIR} is not in PATH. Add it to your shell profile:"
            echo '    export PATH="$HOME/.local/bin:$PATH"'
            ;;
    esac
}

install_app() {
    local expected current

    if is_source_checkout; then
        check_deps
        build_app
    else
        [ -x "${TARGET_BIN}" ] || die "binary not found: ${TARGET_BIN}"

        expected="$(project_version)"
        current="$(binary_version "${TARGET_BIN}")"
        if [ -n "${expected}" ] && [ "${current}" != "${expected}" ]; then
            die "binary version mismatch: ${current:-unknown} != ${expected}. Re-download the release archive."
        fi
        info "Using release binary v${current:-unknown}."
    fi

    copy_files
}

rebuild_app() {
    is_source_checkout \
        || die "rebuild is only available in a source checkout (src/main.c not found)"

    check_deps
    info "Cleaning previous build artifact..."
    rm -f "${TARGET_BIN}"
    build_app
    copy_files
}

lite_install() {
    [ -x "${TARGET_BIN}" ] || die "no built binary found: ${TARGET_BIN}"
    copy_files
}

uninstall_app() {
    info "Uninstalling ${APP_TITLE}..."

    if command -v pkill >/dev/null 2>&1; then
        pkill -TERM -f "^${BIN_DIR}/${APP_NAME}([[:space:]]|$)" 2>/dev/null || true
    fi

    if [ -f "${BIN_DIR}/${APP_NAME}" ]; then
        rm -f "${BIN_DIR}/${APP_NAME}"
        echo "  Removed ${BIN_DIR}/${APP_NAME}"
    fi

    remove_desktop_entry
    remove_icons
    remove_desktop_shortcut

    if [ -d "${CONFIG_DIR}" ]; then
        rm -rf "${CONFIG_DIR}"
        echo "  Removed configuration: ${CONFIG_DIR}"
    fi

    if [ -d "${STATE_DIR}" ]; then
        rm -rf "${STATE_DIR}"
        echo "  Removed saved state: ${STATE_DIR}"
    fi

    echo ""
    echo "✓ ${APP_TITLE} removed completely."
}

usage() {
    cat <<EOF
Usage: $0 [command]

Without a command an interactive menu offers install/update or uninstall.

Commands:
  install     Build from a source checkout and install (or install/update from a release archive)
  update      Alias for install (replace existing user-space installation with this version)
  rebuild     Clean, rebuild, and install from sources
  lite        Install the already built binary without rebuilding
  shortcut    Create a desktop shortcut
  uninstall   Remove the application, icons, menu entry, shortcut, and saved state

Examples:
  ./install.sh
  ./install.sh install
  ./install.sh update
  ./install.sh uninstall
EOF
}

confirm_uninstall() {
    local answer

    echo ""
    echo "  This removes the binary, menu entry, icons, desktop shortcut,"
    echo "  and saved state/settings in ${STATE_DIR} and ${CONFIG_DIR}."
    printf "  Continue? [y/N]: "

    if ! read -r answer; then
        echo ""
        return 0
    fi

    case "${answer}" in
        y|Y|yes|YES)
            uninstall_app
            ;;
        *)
            echo "  Cancelled."
            ;;
    esac
}

interactive_menu() {
    local choice

    # Non-interactive pipes and CI default to install/update.
    if [ ! -t 0 ]; then
        install_app
        return 0
    fi

    if is_source_checkout; then
        cat <<'EOF'

  XClock Tiny installer

    1) Install / Update   build and install into user space
    2) Rebuild            clean rebuild and install
    3) Uninstall          remove app, icons, menu entry, and saved state
    q) Quit

EOF
        while true; do
            printf "  Choose [1/2/3/q]: "
            if ! read -r choice; then
                echo ""
                return 0
            fi
            case "${choice}" in
                1|i|u|install|update)
                    install_app
                    return 0
                    ;;
                2|r|rebuild)
                    rebuild_app
                    return 0
                    ;;
                3|uninstall)
                    confirm_uninstall
                    return 0
                    ;;
                q|Q|quit|exit)
                    echo "  Nothing to do."
                    return 0
                    ;;
                "")
                    ;;
                *)
                    echo "  Please choose 1, 2, 3 or q."
                    ;;
            esac
        done
    else
        cat <<'EOF'

  XClock Tiny installer

    1) Install / Update   install release binary into user space
    2) Uninstall          remove app, icons, menu entry, and saved state
    q) Quit

EOF
        while true; do
            printf "  Choose [1/2/q]: "
            if ! read -r choice; then
                echo ""
                return 0
            fi
            case "${choice}" in
                1|i|u|install|update)
                    install_app
                    return 0
                    ;;
                2|uninstall)
                    confirm_uninstall
                    return 0
                    ;;
                q|Q|quit|exit)
                    echo "  Nothing to do."
                    return 0
                    ;;
                "")
                    ;;
                *)
                    echo "  Please choose 1, 2 or q."
                    ;;
            esac
        done
    fi
}

case "${1:-menu}" in
    menu)
        interactive_menu
        ;;
    install|update)
        install_app
        ;;
    rebuild)
        rebuild_app
        ;;
    lite)
        lite_install
        ;;
    shortcut)
        create_shortcut
        ;;
    uninstall)
        uninstall_app
        ;;
    -h|--help|help)
        usage
        ;;
    *)
        echo "Unknown command: $1" >&2
        echo "" >&2
        usage >&2
        exit 1
        ;;
esac
