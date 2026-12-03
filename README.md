# CherryLinkDesktop

[English](README_EN.md)

**CherryLink**（基于 CH32F205 高速 USBHS 的 CMSIS-DAP v2 与串行存储器烧写器）的跨平台官方上位机桌面软件，集成 **CMSIS-DAP（SWD / JTAG）目标芯片烧写**、**25/95 SPI Flash 与 24xx I2C EEPROM 高速读写**、**高吞吐 Printf / VT100 串口终端**、**下位机与上位机在线增量更新** 以及 **CN1 引脚实时复用视图**。

## 核心功能模块

1. **DAP 烧写（SWD / JTAG）**
   - 基于 Rust `probe-rs` Sidecar（`dap-sidecar`）进程架构，支持数百款内置 ARM Cortex-M / RISC-V MCU，实时展示 Flash / RAM 区域信息与烧写进度。
   - **算法扩展导入**：支持导入 Keil `.pack` / `.FLM`、IAR `.board` / `.flash` / `.out` 以及 J-Flash / J-Link 设备支持包（`JLinkDevices.xml` / `.zip` / CMSIS `.FLM` / `.elf`）。
   - **J-Flash 风格双数据视图**：并排展示“导入文件数据”和“芯片读取数据”十六进制视图，支持整片擦除、局部扇区擦除、全片读出并导出 `.bin` / `.hex`、读取全片内容与固件数据比对校验，以及烧写后自动校验 / 复位运行配置。
   - 支持 `.bin`、`.hex`（Intel HEX）、`.elf` / `.axf` 固件解析（支持多段自动扁平化填充与自定义基地址）。

2. **Flash / EEPROM 烧写（SPI2 & 软件 I2C）**
   - 支持 **25/95 SPI Flash / SPI EEPROM**（硬件 SPI2，最高 `18 MHz`）与 **24xx I2C EEPROM**（`20 kHz ~ 400 kHz`）。
   - **自动识别与厂商筛选**：支持 `SFDP (JESD216)` 与 `JEDEC ID` 自动识别芯片参数，识别结果自动回填厂商与型号；支持按总线、厂商下拉框及型号关键字（支持 JEDEC ID 搜索）筛选内置芯片库（`resources/db/chips_db.json`）。
   - **32 MB+ 虚拟滚动 Hex 编辑器**：零延迟浏览与在线编辑大镜像，支持跳转地址、HEX/ASCII 查找、撤销/重做、选区填充、读取查空与片上 CRC-32 高速校验。
   - **24xx I2C 灵活读写**：支持指定起始地址与字节长度的局部读写/校验，以及一键**全读** / **全写**。

3. **串口工具（Printf / VT100）**
   - 支持最高 `4.5 Mbps` 高吞吐接收，独立工作线程异步读写、16 ms 合包与虚拟滚动画布渲染，保证高波特率日志不卡顿界面。
   - **双模式切换**：`Printf` 结构化日志监控模式（支持实时关键字过滤、显示 TX/时间戳、暂停接收冻结画面、导出日志）与 `VT100 / ANSI` 交互式终端模式（支持本地回显与快捷复制粘贴）。
   - **常用调试增强**：默认取消 `DTR`（可随时手动勾选切换 DTR/RTS）、HEX/文本发送、多种换行符、发送历史上下键回溯，以及“定时发送”按钮一键启停（发送按钮实时切换为“停止发送”），并支持弹出独立浮动串口窗口。

4. **固件升级与上位机在线增量更新**
   - **下位机固件升级**：自动检查 [SecondHandCoder/CherryLink](https://github.com/SecondHandCoder/CherryLink) Releases，支持在线一键更新或选择本地 `.bin` / `.hex`（自动剥离 Boot 分区与 CRC32 校验）、预擦除前安全退出 Bootloader。
   - **上位机软件更新**：按运行系统严格分流匹配对应发布资产（Win7 / Win10 / Ubuntu `amd64`），支持 GitHub 镜像前缀与 HTTP/SOCKS 代理配置，下载校验完成后自动启动平台安装包实现增量替换与重启。

5. **硬件状态与交互体验**
   - 标题栏集成连接徽章与 **CN1 实时复用状态标签**（空闲时引脚安全保持 `Hi-Z` 高阻态，工作时自动展示 `SWD` / `JTAG` / `SPI` / `I2C` 引脚映射图与注意事项）。
   - 支持深色 / 浅色两套无边框原生Fluent样式主题与简体中文 / English 实时热切换。

---

## 安装包与平台兼容性

项目为不同操作系统提供独立构建的安装包，在线更新器会根据当前系统自动匹配对应文件名：

| 目标平台 | 安装包命名格式 | 说明与驱动策略 |
| --- | --- | --- |
| **Windows 7 SP1 / 8 / 8.1 (x64)** | `CherryLinkDesktop-Win7-Setup-<tag>.exe` | 基于 Qt 5.15.2 LTS + MinGW 8.1.0 + OpenSSL 1.1.1w + `msvcrt` 构建，兼容 Win7 SP1；内嵌 WinUSB 与 USB-CDC INF 驱动，并在安装阶段及设置页提供一键安装 |
| **Windows 10 / 11 (x64)** | `CherryLinkDesktop-Win10-Setup-<tag>.exe` | 基于 Qt 6 + MSYS2 UCRT64 + Windows Schannel TLS 构建；依赖 Win10/11 原生 MS OS 2.0 (WCID) 与 `usbser.sys` 免驱能力，**不包含** Win7 INF 驱动 |
| **Ubuntu / Debian (`amd64`)** | `CherryLinkDesktop-Ubuntu-amd64-<tag>.deb` | 原生 Qt 6 编译打包；安装后自动部署 `/opt/CherryLinkDesktop`、`/usr/bin/cherrylinkdesktop` 快捷命令、桌面图标与 `/etc/udev/rules.d/99-cherrylink.rules` USB 权限规则 |

> [!NOTE]
> 在 Windows 10 / 11 上无需安装任何 Win7 INF 驱动；插入硬件后系统会自动绑定 WinUSB 与串口驱动。Linux 用户若手动解压运行而非通过 `.deb` 安装，请将 [99-cherrylink.rules](packaging/linux/99-cherrylink.rules) 复制到 `/etc/udev/rules.d/` 并执行 `sudo udevadm control --reload-rules && sudo udevadm trigger`。

---

## 从源码构建

### 依赖组件

- CMake ≥ 3.21、Ninja、支持 C++17 的编译器（GCC / MinGW / MSVC）
- Qt 5.15 LTS 或 Qt 6（`Core`、`Gui`、`Widgets`、`Svg`、`SerialPort`、`Network`，以及 `LinguistTools` / `CorePrivate` / `GuiPrivate` / `WidgetsPrivate`）
- `libusb-1.0` 开发库与头文件
- Rust 工具链（`cargo`）用于编译 `dap-sidecar`
- [QWindowKit](https://github.com/stdware/qwindowkit)（由 CMake `FetchContent` 自动获取或通过 `-DFETCHCONTENT_SOURCE_DIR_QWINDOWKIT=...` 指定本地源码）

### 1. 编译 Rust Sidecar (`dap-sidecar`)

```bash
cd dap-sidecar
cargo build --release
cd ..
```

### 2. 配置并编译桌面端（Windows MSYS2 UCRT64 / Linux 通用）

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### 3. 生成各平台安装包

- **Windows 7 / Windows 10 NSIS 安装包**（在 Windows PowerShell 运行，需已配置 Qt 5.15 / MSYS2 UCRT64 / Rust / NSIS）：
  ```powershell
  powershell -ExecutionPolicy Bypass -File packaging\windows\build_installer.ps1 -Target All -VersionTag v20261203
  ```
- **Ubuntu / Debian `.deb` 安装包**（在 Ubuntu / WSL2 下运行）：
  ```bash
  bash packaging/linux/build_ubuntu_deb.sh v20261203
  ```

生成后的安装包默认输出至 `dist/` 目录，各平台资产命名规则详见 [packaging/RELEASE_NAMING.md](packaging/RELEASE_NAMING.md)。

---

## 相关开源项目

感谢以下优秀开源项目对本软件的支持：

1. [CherryLink](https://github.com/SecondHandCoder/CherryLink) — 配套下位机硬件与开源固件
2. [Qt](https://www.qt.io/) — 跨平台 C++ GUI 与网络/串口基础框架
3. [probe-rs](https://probe.rs/) — 现代化的嵌入式 Rust 调试与 Flash 烧写引擎
4. [QWindowKit](https://github.com/stdware/qwindowkit) — 原生跨平台无边框窗口框架
5. [libusb](https://libusb.info/) — 跨平台用户态 USB 通信库

## 开源协议

本项目基于 [Apache License 2.0](LICENSE) 开源许可协议发布。
