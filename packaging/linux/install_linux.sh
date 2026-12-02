#!/usr/bin/env bash
set -euo pipefail

# CherryLinkDesktop Linux 安装脚本（同时安装程序、桌面图标及 USB/串口 udev 规则）
# 用法：
#   sudo ./install_linux.sh                 # 全局安装到 /opt/CherryLinkDesktop
#   ./install_linux.sh --prefix ~/.local/opt/CherryLinkDesktop

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEFAULT_PREFIX="/opt/CherryLinkDesktop"
PREFIX="${1:-$DEFAULT_PREFIX}"
if [ "${1:-}" = "--prefix" ] && [ -n "${2:-}" ]; then
    PREFIX="$2"
fi

if [ "$PREFIX" = "--help" ] || [ "$PREFIX" = "-h" ]; then
    echo "Usage: $0 [--prefix <install_dir>]"
    exit 0
fi

# 自动判断源文件根目录（既支持解压后的发布包目录，也支持仓库 packaging/linux/ 目录）
if [ -x "$SCRIPT_DIR/CherryLinkDesktop" ]; then
    PKG_ROOT="$SCRIPT_DIR"
elif [ -x "$SCRIPT_DIR/../../build/CherryLinkDesktop" ]; then
    PKG_ROOT="$SCRIPT_DIR/../../build"
else
    echo "[ERROR] Cannot locate compiled CherryLinkDesktop binary." >&2
    exit 1
fi

echo "[1/4] Installing CherryLinkDesktop to: $PREFIX"
mkdir -p "$PREFIX"
cp -f "$PKG_ROOT/CherryLinkDesktop" "$PREFIX/CherryLinkDesktop"
chmod +x "$PREFIX/CherryLinkDesktop"

if [ -f "$PKG_ROOT/dap-sidecar" ]; then
    cp -f "$PKG_ROOT/dap-sidecar" "$PREFIX/dap-sidecar"
    chmod +x "$PREFIX/dap-sidecar"
fi

for sub in translations db lib plugins; do
    if [ -d "$PKG_ROOT/$sub" ]; then
        rm -rf "$PREFIX/$sub"
        cp -a "$PKG_ROOT/$sub" "$PREFIX/"
    fi
done

if [ -f "$PKG_ROOT/qt.conf" ]; then
    cp -f "$PKG_ROOT/qt.conf" "$PREFIX/qt.conf"
fi

echo "[2/4] Creating launcher wrapper & desktop entry"
if [ "$(id -u)" -eq 0 ]; then
    BIN_LINK="/usr/local/bin/cherrylinkdesktop"
    APP_DIR="/usr/share/applications"
    ICON_DIR="/usr/share/icons/hicolor/scalable/apps"
else
    BIN_LINK="${HOME}/.local/bin/cherrylinkdesktop"
    APP_DIR="${HOME}/.local/share/applications"
    ICON_DIR="${HOME}/.local/share/icons/hicolor/scalable/apps"
fi

mkdir -p "$(dirname "$BIN_LINK")" "$APP_DIR" "$ICON_DIR"
ln -sf "$PREFIX/CherryLinkDesktop" "$BIN_LINK"

ICON_SRC=""
for cand in "$PKG_ROOT/cherrylinkdesktop.svg" "$SCRIPT_DIR/../../resources/icons/app-logo.svg"; do
    if [ -f "$cand" ]; then
        ICON_SRC="$cand"
        break
    fi
done
if [ -n "$ICON_SRC" ]; then
    cp -f "$ICON_SRC" "$ICON_DIR/cherrylinkdesktop.svg"
fi

DESKTOP_SRC=""
for cand in "$PKG_ROOT/cherrylinkdesktop.desktop" "$SCRIPT_DIR/cherrylinkdesktop.desktop"; do
    if [ -f "$cand" ]; then
        DESKTOP_SRC="$cand"
        break
    fi
done
if [ -n "$DESKTOP_SRC" ]; then
    sed "s|^Exec=.*|Exec=$PREFIX/CherryLinkDesktop|" "$DESKTOP_SRC" > "$APP_DIR/cherrylinkdesktop.desktop"
fi
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$APP_DIR" >/dev/null 2>&1 || true

echo "[3/4] Installing udev rules for non-root USB (WinUSB/CMSIS-DAP) & CDC serial access"
RULES_SRC=""
for cand in "$PKG_ROOT/99-cherrylink.rules" "$SCRIPT_DIR/99-cherrylink.rules"; do
    if [ -f "$cand" ]; then
        RULES_SRC="$cand"
        break
    fi
done

if [ -n "$RULES_SRC" ]; then
    if [ "$(id -u)" -eq 0 ]; then
        cp -f "$RULES_SRC" /etc/udev/rules.d/99-cherrylink.rules
        udevadm control --reload-rules >/dev/null 2>&1 || true
        udevadm trigger >/dev/null 2>&1 || true
    else
        echo "[INFO] Non-root install: run the following command once to enable USB device permissions:"
        echo "       sudo cp \"$RULES_SRC\" /etc/udev/rules.d/ && sudo udevadm control --reload-rules && sudo udevadm trigger"
    fi
fi

echo "[4/4] Done. Launch with: $BIN_LINK"
