#!/usr/bin/env bash
set -euo pipefail

# Build CherryLinkDesktop-Ubuntu-amd64-<tag>.deb natively on Ubuntu / WSL2

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VERSION_TAG="${1:-v20261207}"
DEB_VERSION="${VERSION_TAG#v}"
# Normalize numeric date tag like 20261203 -> 2026.12.03 for Debian package ordering
if [[ "$DEB_VERSION" =~ ^([0-9]{4})([0-9]{2})([0-9]{2})$ ]]; then
    DEB_VERSION="${BASH_REMATCH[1]}.${BASH_REMATCH[2]}.${BASH_REMATCH[3]}"
fi

ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"
WORK_ROOT="/tmp/cherrylink-ubuntu-build"
CARGO_TARGET_DIR="$WORK_ROOT/cargo-target"
BUILD_DIR="$WORK_ROOT/cmake-build"
PKG_ROOT="$WORK_ROOT/deb-root"
PKG_NAME="CherryLinkDesktop-Ubuntu-${ARCH}-${VERSION_TAG}.deb"
OUT_DEB="$REPO_ROOT/dist/${PKG_NAME}"

export PATH="$HOME/.cargo/bin:$PATH"

echo "[1/5] Building dap-sidecar (Rust release in $CARGO_TARGET_DIR)..."
cargo build --manifest-path "$REPO_ROOT/dap-sidecar/Cargo.toml" \
    --release --target-dir "$CARGO_TARGET_DIR"

SIDECAR_BIN="$CARGO_TARGET_DIR/release/dap-sidecar"
if [ ! -x "$SIDECAR_BIN" ]; then
    echo "[ERROR] Missing compiled sidecar: $SIDECAR_BIN" >&2
    exit 1
fi

echo "[2/5] Configuring & building CherryLinkDesktop (Qt6 + Ninja)..."
CMAKE_ARGS=(
    -S "$REPO_ROOT"
    -B "$BUILD_DIR"
    -G Ninja
    -DCMAKE_BUILD_TYPE=Release
    -DCHERRYLINK_QT_MAJOR=6
    "-DCHERRYLINK_SIDECAR_BIN=$SIDECAR_BIN"
)
if [ -d "$REPO_ROOT/build/_deps/qwindowkit-src" ]; then
    CMAKE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_QWINDOWKIT=$REPO_ROOT/build/_deps/qwindowkit-src")
fi
if [ -d "$REPO_ROOT/build/_deps/qmsetup-src" ]; then
    CMAKE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_QMSETUP=$REPO_ROOT/build/_deps/qmsetup-src")
fi

cmake "${CMAKE_ARGS[@]}"
cmake --build "$BUILD_DIR" -j"$(nproc 2>/dev/null || echo 4)"

echo "[3/5] Running Linux C++ unit tests..."
for test_bin in CherryLinkProtocolTests CherryLinkSerialTests CherryLinkFlashTests CherryLinkDapTests; do
    if [ -x "$BUILD_DIR/$test_bin" ]; then
        "$BUILD_DIR/$test_bin"
    fi
done

echo "[4/5] Staging Debian package root: $PKG_ROOT..."
rm -rf "$PKG_ROOT"
mkdir -p \
    "$PKG_ROOT/DEBIAN" \
    "$PKG_ROOT/opt/CherryLinkDesktop/translations" \
    "$PKG_ROOT/opt/CherryLinkDesktop/db" \
    "$PKG_ROOT/usr/bin" \
    "$PKG_ROOT/usr/share/applications" \
    "$PKG_ROOT/usr/share/icons/hicolor/scalable/apps" \
    "$PKG_ROOT/etc/udev/rules.d"

install -m 0755 "$BUILD_DIR/CherryLinkDesktop" "$PKG_ROOT/opt/CherryLinkDesktop/CherryLinkDesktop"
install -m 0755 "$SIDECAR_BIN" "$PKG_ROOT/opt/CherryLinkDesktop/dap-sidecar"
cp -f "$BUILD_DIR/translations/"*.qm "$PKG_ROOT/opt/CherryLinkDesktop/translations/"
install -m 0644 "$REPO_ROOT/resources/db/chips_db.json" "$PKG_ROOT/opt/CherryLinkDesktop/db/chips_db.json"

ln -sf /opt/CherryLinkDesktop/CherryLinkDesktop "$PKG_ROOT/usr/bin/cherrylinkdesktop"
install -m 0644 "$SCRIPT_DIR/cherrylinkdesktop.desktop" "$PKG_ROOT/usr/share/applications/cherrylinkdesktop.desktop"
install -m 0644 "$REPO_ROOT/resources/icons/app-logo.svg" "$PKG_ROOT/usr/share/icons/hicolor/scalable/apps/cherrylinkdesktop.svg"
install -m 0644 "$SCRIPT_DIR/99-cherrylink.rules" "$PKG_ROOT/etc/udev/rules.d/99-cherrylink.rules"

# Auto-compute Debian shared library dependencies via dpkg-shlibdeps
mkdir -p "$WORK_ROOT/shlibtmp/debian"
cat > "$WORK_ROOT/shlibtmp/debian/control" <<'EOF'
Source: cherrylinkdesktop
Section: electronics
Priority: optional
Maintainer: SecondHandCoder <secondhandcoder@users.noreply.github.com>

Package: cherrylinkdesktop
Architecture: any
EOF

SHLIBS_DEP="$(
    cd "$WORK_ROOT/shlibtmp" && \
    dpkg-shlibdeps -O "$PKG_ROOT/opt/CherryLinkDesktop/CherryLinkDesktop" "$PKG_ROOT/opt/CherryLinkDesktop/dap-sidecar" 2>/dev/null \
    | sed -n 's/^shlibs:Depends=//p'
)"
rm -rf "$WORK_ROOT/shlibtmp"

if [ -n "$SHLIBS_DEP" ]; then
    DEPENDS_LINE="${SHLIBS_DEP}, qt6-qpa-plugins, libqt6svg6"
else
    DEPENDS_LINE="libc6, libstdc++6, libusb-1.0-0, libudev1, qt6-qpa-plugins, libqt6core6t64 | libqt6core6, libqt6gui6t64 | libqt6gui6, libqt6widgets6t64 | libqt6widgets6, libqt6network6t64 | libqt6network6, libqt6serialport6, libqt6svg6"
fi

INSTALLED_KB="$(du -sk "$PKG_ROOT" | awk '{print $1}')"

cat > "$PKG_ROOT/DEBIAN/control" <<EOF
Package: cherrylinkdesktop
Version: ${DEB_VERSION}
Section: electronics
Priority: optional
Architecture: ${ARCH}
Maintainer: SecondHandCoder <secondhandcoder@users.noreply.github.com>
Homepage: https://github.com/SecondHandCoder/CherryLinkDesktop
Installed-Size: ${INSTALLED_KB}
Depends: ${DEPENDS_LINE}
Recommends: udev, policykit-1 | pkexec
Description: Cross-platform CMSIS-DAP v2, Flash/EEPROM Programmer and Serial Console
 CherryLink Desktop provides SWD/JTAG target flashing via probe-rs sidecar,
 SPI Flash/EEPROM read/write/verify/SFDP identification, and high-speed
 Printf/VT100 serial console with WinUSB & USB-CDC support.
EOF

cat > "$PKG_ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules >/dev/null 2>&1 || true
    udevadm trigger >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q /usr/share/icons/hicolor >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 0755 "$PKG_ROOT/DEBIAN/postinst"

cat > "$PKG_ROOT/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 0755 "$PKG_ROOT/DEBIAN/postrm"

echo "[5/5] Building .deb package: $OUT_DEB..."
mkdir -p "$REPO_ROOT/dist"
dpkg-deb --build --root-owner-group "$PKG_ROOT" "$OUT_DEB"
echo "Created Ubuntu package: $OUT_DEB"
