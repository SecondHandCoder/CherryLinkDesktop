#!/usr/bin/env bash
set -euo pipefail

# 构建并打包 CherryLinkDesktop-Linux-x86_64-<tag>.tar.gz（与在线增量自更新 Asset 命名一致）

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VERSION_TAG="${1:-v20261129}"
ARCH="$(uname -m)"
PKG_NAME="CherryLinkDesktop-Linux-${ARCH}-${VERSION_TAG}"
BUILD_DIR="$REPO_ROOT/build-linux"
STAGE_ROOT="$REPO_ROOT/dist/$PKG_NAME"
OUT_TAR="$REPO_ROOT/dist/${PKG_NAME}.tar.gz"

echo "[1/4] Building dap-sidecar (Rust release)..."
(cd "$REPO_ROOT/dap-sidecar" && cargo build --release --offline)

echo "[2/4] Configuring & building CherryLinkDesktop..."
cmake -S "$REPO_ROOT" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" -j"$(nproc 2>/dev/null || echo 4)"

echo "[3/4] Staging standalone bundle: $STAGE_ROOT"
rm -rf "$STAGE_ROOT"
mkdir -p "$STAGE_ROOT/translations" "$STAGE_ROOT/db"

cp -f "$BUILD_DIR/CherryLinkDesktop" "$STAGE_ROOT/"
cp -f "$REPO_ROOT/dap-sidecar/target/release/dap-sidecar" "$STAGE_ROOT/"
cp -f "$BUILD_DIR/translations/"*.qm "$STAGE_ROOT/translations/"
cp -f "$REPO_ROOT/resources/db/chips_db.json" "$STAGE_ROOT/db/"
cp -f "$SCRIPT_DIR/99-cherrylink.rules" "$STAGE_ROOT/"
cp -f "$SCRIPT_DIR/cherrylinkdesktop.desktop" "$STAGE_ROOT/"
cp -f "$SCRIPT_DIR/install_linux.sh" "$STAGE_ROOT/"
cp -f "$REPO_ROOT/resources/icons/app-logo.svg" "$STAGE_ROOT/cherrylinkdesktop.svg"
chmod +x "$STAGE_ROOT/CherryLinkDesktop" "$STAGE_ROOT/dap-sidecar" "$STAGE_ROOT/install_linux.sh"

# 若本机安装有 linuxdeployqt / cqtdeployer，可选择将 Qt/libusb 运行库一同打入 lib/plugins
if command -v linuxdeployqt >/dev/null 2>&1; then
    linuxdeployqt "$STAGE_ROOT/CherryLinkDesktop" -no-translations || true
fi

echo "[4/4] Creating archive: $OUT_TAR"
mkdir -p "$REPO_ROOT/dist"
tar -C "$REPO_ROOT/dist" -czf "$OUT_TAR" "$PKG_NAME"
echo "Created Linux release archive: $OUT_TAR"
