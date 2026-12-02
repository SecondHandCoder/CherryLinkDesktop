# CherryLinkDesktop

[中文](README.md)

The official cross-platform desktop companion application for **CherryLink** (CH32F205 High-Speed USBHS CMSIS-DAP v2 Debugger & Multi-Protocol Memory Programmer), integrating **CMSIS-DAP (SWD / JTAG) MCU flashing**, **25/95 SPI Flash & 24xx I2C EEPROM programming**, a **high-throughput Printf / VT100 serial console**, **online incremental updates for both firmware and desktop software**, and a **real-time CN1 pinout diagram**.

## Key Features

1. **CMSIS-DAP Programmer (SWD / JTAG)**
   - Powered by a Rust `probe-rs` sidecar (`dap-sidecar`) with hundreds of built-in ARM Cortex-M / RISC-V targets, showing live Flash/RAM layout and programming progress.
   - **External Flash Loader Import**: Supports Keil `.pack` / `.FLM`, IAR `.board` / `.flash` / `.out`, and J-Flash / J-Link device packs (`JLinkDevices.xml` / `.zip` / CMSIS-compatible `.FLM` / `.elf`).
   - **J-Flash-Style Dual Data Views**: Side-by-side hex inspection for **Loaded File Data** and **Chip Readout Data**, supporting full chip erase, sector erase, full/range readout export (`.bin` / `.hex`), whole-chip readback comparison verify, and configurable post-program verify/reset.
   - Supports `.bin`, `.hex` (Intel HEX), and `.elf` / `.axf` firmware images with automatic multi-segment flattening and custom base addresses.

2. **Flash & EEPROM Programmer (SPI2 & Software I2C)**
   - Supports **25/95 SPI Flash / SPI EEPROM** (hardware SPI2 up to `18 MHz`) and **24xx I2C EEPROM** (`20 kHz ~ 400 kHz`).
   - **Auto-Identify & Vendor Filtering**: Automatic `SFDP (JESD216)` and `JEDEC ID` probing automatically fills the detected vendor and chip model; built-in chip database (`resources/db/chips_db.json`) supports filtering by bus type, vendor dropdown, and model/JEDEC keyword.
   - **32 MB+ Virtual-Scrolling Hex Editor**: Instant viewing and in-place editing of large images with Go-to-address, HEX/ASCII search, undo/redo, selection fill, blank check, and on-chip IEEE CRC-32 verification.
   - **Flexible 24xx I2C Range Control**: Read, write, and verify either the full chip or a custom start address and byte length, plus quick **Read All** / **Write All** actions.

3. **Serial Console (Printf / VT100)**
   - Runs serial I/O on a dedicated worker thread with 16 ms batching and virtualized viewport rendering, handling up to `4.5 Mbps` smoothly without blocking the UI.
   - **Dual Display Modes**: Structured `Printf` log monitor (live text filter, TX echo toggle, timestamps, RX pause freeze, log export) and interactive `VT100 / ANSI` terminal (local echo, copy/paste).
   - **Developer Ergonomics**: `DTR` disabled by default (DTR/RTS manually toggleable), HEX/text transmit, configurable line endings, Up/Down command history, reusable timed-send toggle (`Send` / `Stop Send`), and pop-out floating window mode.

4. **Firmware Upgrade & Desktop Incremental Self-Update**
   - **Hardware Firmware**: Checks [SecondHandCoder/CherryLink](https://github.com/SecondHandCoder/CherryLink) Releases, flashes Application images over WinUSB Bootloader (with automatic Boot partition stripping & CRC-32 verify), and supports safe pre-erase Bootloader exit.
   - **Desktop Application**: Strictly isolates release assets per OS (`Win7-Setup` / `Win10-Setup` / `Ubuntu-amd64`), supports GitHub mirror prefixes and HTTP/SOCKS proxies, verifies payloads before staging, and launches platform-native incremental updates.

5. **Hardware Safety & UI Polish**
   - Title bar connection badge and **CN1 live multiplexing indicator** (`Hi-Z` safe high-impedance state when idle; automatic `SWD` / `JTAG` / `SPI` / `I2C` pinout visualization during active operations).
   - Frameless native window styling via QWindowKit with Light/Dark themes and hot-switchable Simplified Chinese / English UI.

---

## Installers & Platform Compatibility

Platform-specific installers are built separately so the online updater always picks a compatible runtime package:

| Target OS | Installer Asset Naming | Notes & Driver Strategy |
| --- | --- | --- |
| **Windows 7 SP1 / 8 / 8.1 (x64)** | `CherryLinkDesktop-Win7-Setup-<tag>.exe` | Built with Qt 5.15.2 LTS + MinGW 8.1.0 + OpenSSL 1.1.1w + `msvcrt` for Windows 7 compatibility; bundles WinUSB & USB-CDC INF drivers with one-click installer |
| **Windows 10 / 11 (x64)** | `CherryLinkDesktop-Win10-Setup-<tag>.exe` | Built with Qt 6 + MSYS2 UCRT64 + native Windows Schannel TLS; relies on built-in MS OS 2.0 (WCID) WinUSB and `usbser.sys` driverless support (**no** Win7 INF drivers bundled) |
| **Ubuntu / Debian (`amd64`)** | `CherryLinkDesktop-Ubuntu-amd64-<tag>.deb` | Natively built with Qt 6; installs `/opt/CherryLinkDesktop`, `/usr/bin/cherrylinkdesktop`, desktop entry/icon, and `/etc/udev/rules.d/99-cherrylink.rules` automatically |

> [!NOTE]
> Windows 10 / 11 requires no Win7 INF driver installation — WinUSB and USB-CDC bind automatically upon plug-in. On Linux, if running from a manual build instead of the `.deb` package, copy [99-cherrylink.rules](packaging/linux/99-cherrylink.rules) to `/etc/udev/rules.d/` and run `sudo udevadm control --reload-rules && sudo udevadm trigger`.

---

## Building from Source

### Prerequisites

- CMake ≥ 3.21, Ninja, C++17 compiler (GCC / MinGW / MSVC)
- Qt 5.15 LTS or Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `SerialPort`, `Network`, plus `LinguistTools` / `CorePrivate` / `GuiPrivate` / `WidgetsPrivate`)
- `libusb-1.0` headers and library
- Rust toolchain (`cargo`) for building `dap-sidecar`
- [QWindowKit](https://github.com/stdware/qwindowkit) (fetched automatically via CMake `FetchContent` or supplied via `-DFETCHCONTENT_SOURCE_DIR_QWINDOWKIT=...`)

### 1. Build Rust Sidecar (`dap-sidecar`)

```bash
cd dap-sidecar
cargo build --release
cd ..
```

### 2. Configure & Build Desktop App (MSYS2 UCRT64 / Linux)

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### 3. Build Distribution Installers

- **Windows 7 & Windows 10 NSIS Installers** (PowerShell on Windows with Qt 5.15 / MSYS2 UCRT64 / Rust / NSIS installed):
  ```powershell
  powershell -ExecutionPolicy Bypass -File packaging\windows\build_installer.ps1 -Target All -VersionTag v20261202
  ```
- **Ubuntu / Debian `.deb` Package** (Ubuntu / WSL2):
  ```bash
  bash packaging/linux/build_ubuntu_deb.sh v20261202
  ```

Generated installers are placed in `dist/`. See [packaging/RELEASE_NAMING.md](packaging/RELEASE_NAMING.md) for release asset naming conventions.

---

## Acknowledgements

Thanks to the open-source projects that power CherryLinkDesktop:

1. [CherryLink](https://github.com/SecondHandCoder/CherryLink) — Companion CH32F205 hardware & firmware
2. [Qt](https://www.qt.io/) — Cross-platform C++ GUI, serial, and networking framework
3. [probe-rs](https://probe.rs/) — Embedded Rust debugging and flash programming toolkit
4. [QWindowKit](https://github.com/stdware/qwindowkit) — Cross-platform frameless window integration
5. [libusb](https://libusb.info/) — Cross-platform USB device access library

## License

This project is licensed under the [Apache License 2.0](LICENSE).
