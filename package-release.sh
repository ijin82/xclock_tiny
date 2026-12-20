#!/usr/bin/env bash
# XClock Tiny release packaging: fresh release build, strip, tar.gz archive, and SHA-256 checksum.
#
#   ./package-release.sh            — use the version from VERSION
#   ./package-release.sh v0.4.0     — set this version in VERSION/src/app.h and package
#   VERSION=v0.4.0 ./package-release.sh
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${SCRIPT_DIR}"

APP_NAME="xclock_tiny"
ARCHIVE_BASE="xclock-tiny"
DIST_DIR="${SCRIPT_DIR}/dist"
SOURCE_DIR="${SCRIPT_DIR}/src"
APP_HEADER="${SOURCE_DIR}/app.h"
BUILT_BIN="${SCRIPT_DIR}/${APP_NAME}"
CC_BIN="${CC:-gcc}"

[ -f "${SOURCE_DIR}/main.c" ] || {
    echo "Error: src/main.c not found. Run this script from a source checkout." >&2
    exit 1
}

# --- version ---------------------------------------------------------------

VERSION_SPECIFIED=false
if [ -n "${1:-}" ]; then
    VERSION="$1"
    VERSION_SPECIFIED=true
elif [ -n "${VERSION:-}" ]; then
    VERSION_SPECIFIED=true
elif [ -f "VERSION" ]; then
    VERSION="$(xargs < VERSION)"
else
    read -r -p "Enter release version (e.g. v0.2.0): " VERSION
    VERSION_SPECIFIED=true
fi

VERSION="$(echo "${VERSION}" | xargs)"
[ -n "${VERSION}" ] || { echo "Error: release version cannot be empty." >&2; exit 1; }

case "${VERSION}" in
    v*) ;;
    *) VERSION="v${VERSION}" ;;
esac

if [[ ! "${VERSION}" =~ ^v[0-9]+\.[0-9]+\.[0-9]+([-.][0-9A-Za-z.-]+)?$ ]]; then
    echo "Error: '${VERSION}' is not a valid release version." >&2
    echo "       Expected a semantic version such as v0.2.0 or v1.0.0-rc1." >&2
    exit 1
fi

if [ "${VERSION_SPECIFIED}" = true ]; then
    echo "==> Setting project version to ${VERSION}..."
    printf '%s\n' "${VERSION}" > VERSION
    sed -i "s/^#define XCLOCK_TINY_VERSION \".*\"/#define XCLOCK_TINY_VERSION \"${VERSION}\"/" "${APP_HEADER}"
else
    [ -f "VERSION" ] || { echo "Error: VERSION file is missing." >&2; exit 1; }
fi

ARCH="$(uname -m)"
RELEASE_TAG="${ARCHIVE_BASE}-${VERSION}-linux-${ARCH}"
STAGE_DIR="${DIST_DIR}/${RELEASE_TAG}"
ARCHIVE_NAME="${RELEASE_TAG}.tar.gz"
ARCHIVE_PATH="${DIST_DIR}/${ARCHIVE_NAME}"

echo "=================================================="
echo " Preparing release package: ${RELEASE_TAG}"
echo "=================================================="

# --- 1. build --------------------------------------------------------------

echo "==> Building a fresh release binary..."
# shellcheck disable=SC2046
"${CC_BIN}" -Wall -Wextra -O2 -I"${SOURCE_DIR}" -DXCLOCK_TINY_VERSION="\"${VERSION}\"" \
    "${SOURCE_DIR}"/*.c -o "${BUILT_BIN}" \
    $(pkg-config --cflags --libs x11 xft xext xrender fontconfig) -lm

[ -x "${BUILT_BIN}" ] || { echo "Error: build failed, '${BUILT_BIN}' not found." >&2; exit 1; }

BUILT_VERSION="$("${BUILT_BIN}" --version 2>/dev/null || true)"
EXPECTED_VERSION="${APP_NAME} ${VERSION}"
if [ "${BUILT_VERSION}" != "${EXPECTED_VERSION}" ]; then
    echo "Error: the binary reports '${BUILT_VERSION}', expected '${EXPECTED_VERSION}'." >&2
    exit 1
fi

# --- 2. staging ------------------------------------------------------------

echo "==> Preparing the staging directory..."
rm -rf "${STAGE_DIR}"
mkdir -p "${STAGE_DIR}"

copy_if_exists() {
    if [ -e "$1" ]; then
        cp -rp "$1" "${STAGE_DIR}/$(basename "$1")"
        echo "    + $(basename "$1")"
    fi
}

echo "==> Copying release files..."
cp -p "${BUILT_BIN}" "${STAGE_DIR}/${APP_NAME}"
echo "    + ${APP_NAME}"

if command -v strip >/dev/null 2>&1; then
    echo "==> Stripping debug symbols..."
    strip --strip-unneeded "${STAGE_DIR}/${APP_NAME}" 2>/dev/null || true
fi

cp -p "install.sh" "${STAGE_DIR}/install.sh"
chmod 755 "${STAGE_DIR}/install.sh"
echo "    + install.sh"

copy_if_exists "${APP_NAME}.png"
copy_if_exists "README.md"
copy_if_exists "LICENSE"
copy_if_exists "VERSION"

# --- 3. archive ------------------------------------------------------------

echo "==> Creating ${ARCHIVE_NAME}..."
mkdir -p "${DIST_DIR}"
tar -czf "${ARCHIVE_PATH}" -C "${DIST_DIR}" "${RELEASE_TAG}"

if command -v sha256sum >/dev/null 2>&1; then
    (cd "${DIST_DIR}" && sha256sum "${ARCHIVE_NAME}" > "${ARCHIVE_NAME}.sha256")
fi

rm -rf "${STAGE_DIR}"

# --- 4. summary ------------------------------------------------------------

echo ""
echo "=================================================="
echo "✓ Release package completed."
echo "=================================================="
echo "  Archive:  ${ARCHIVE_PATH}"
echo "  Size:     $(du -h "${ARCHIVE_PATH}" | cut -f1)"
if [ -f "${ARCHIVE_PATH}.sha256" ]; then
    echo "  SHA256:   $(cut -d' ' -f1 < "${ARCHIVE_PATH}.sha256")"
fi
echo ""
echo "Archive contents:"
tar -ztvf "${ARCHIVE_PATH}"
echo ""
echo "To install or update from this package:"
echo "  tar -xzf ${ARCHIVE_PATH}"
echo "  cd ${RELEASE_TAG}"
echo "  ./install.sh install     # install or update binary, icons, menu entry"
echo "  ./install.sh shortcut    # optional desktop shortcut"
echo "  ./install.sh uninstall   # remove everything, including saved state"
echo "=================================================="
