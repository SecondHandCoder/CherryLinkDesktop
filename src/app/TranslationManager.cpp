#include "app/TranslationManager.h"

#include "core/AppConfig.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QHash>

namespace CherryLink
{
namespace
{

/**
 * @brief 内置中文兜底翻译器：当未部署 .qm 文件时仍可立即无重启热切换简体中文
 */
class FallbackZhTranslator final : public QTranslator
{
public:
    explicit FallbackZhTranslator(QObject *parent = nullptr)
        : QTranslator(parent)
    {
        m_dict = {
            // TitleBar & MainWindow
            {QStringLiteral("Disconnected"), QStringLiteral("未连接")},
            {QStringLiteral("Connected"), QStringLiteral("已连接")},
            {QStringLiteral("Pop-out Serial"), QStringLiteral("独立串口窗")},
            {QStringLiteral("Pop Out / Dock Serial Console Window"),
             QStringLiteral("弹出 / 收回独立串口窗口")},
            {QStringLiteral("Switch Language (中文 / EN)"), QStringLiteral("切换语言（中文 / EN）")},
            {QStringLiteral("Switch Light / Dark Theme"), QStringLiteral("切换浅色 / 深色主题")},
            {QStringLiteral("Minimize"), QStringLiteral("最小化")},
            {QStringLiteral("Maximize"), QStringLiteral("最大化")},
            {QStringLiteral("Restore"), QStringLiteral("还原")},
            {QStringLiteral("Close"), QStringLiteral("关闭")},
            {QStringLiteral("Navigation"), QStringLiteral("功能导航")},
            {QStringLiteral("DAP Programmer"), QStringLiteral("DAP 烧写")},
            {QStringLiteral("Flash / EEPROM"), QStringLiteral("Flash / EEPROM")},
            {QStringLiteral("Serial Console"), QStringLiteral("串口工具")},
            {QStringLiteral("Firmware Upgrade"), QStringLiteral("固件升级")},
            {QStringLiteral("Settings"), QStringLiteral("设置")},
            {QStringLiteral("Hardware Locked"), QStringLiteral("硬件操作进行中")},
            {QStringLiteral("CherryLink - Serial Console"), QStringLiteral("CherryLink - 串口工具")},
            {QStringLiteral("Serial Console is Open in a Separate Window"),
             QStringLiteral("串口工具已在独立窗口中打开")},
            {QStringLiteral("You can keep it side-by-side or on another monitor while using DAP or Flash tools."),
             QStringLiteral("您可以将串口独立窗口与 DAP / Flash 页并排放置，或拖动到副屏实时查看日志。")},
            {QStringLiteral("Focus Serial Window"), QStringLiteral("前置串口窗口")},
            {QStringLiteral("Dock Back to Main Window"), QStringLiteral("收回至主窗口")},
            {QStringLiteral("Copy udev Command"), QStringLiteral("复制 udev 命令")},
            {QStringLiteral("Dismiss"), QStringLiteral("忽略")},
            {QStringLiteral("USB permission denied (%1). Install udev rules to grant access:"),
             QStringLiteral("USB 访问权限不足（%1），请执行以下命令安装 udev 规则：")},
            {QStringLiteral("Cannot open WinUSB interface (%1). For legacy Bootloader boards, verify WinUSB driver binding via Zadig."),
             QStringLiteral("无法打开 WinUSB 接口（%1）。若是早期旧版 Bootloader 板卡，请使用 Zadig 确认已绑定 WinUSB 驱动。")},

            // PinoutDiagramWidget
            {QStringLiteral("CN1 Pinout Multiplexing"), QStringLiteral("CN1 引脚复用定义图")},
            {QStringLiteral("Mode: %1"), QStringLiteral("当前模式: %1")},
            {QStringLiteral("I2C mode requires external pull-up resistors (2.2k-10k) and VREF."),
             QStringLiteral("I2C 模式需目标板提供外部上拉电阻（2.2k~10k）并连接 VREF。")},
            {QStringLiteral("All multiplexed signal pins are Hi-Z (Analog Input)."),
             QStringLiteral("所有复用信号引脚当前处于高阻输入（Hi-Z）状态。")},
            {QStringLiteral("Connect VREF to target I/O voltage before bus operations."),
             QStringLiteral("操作前请确保 VREF 已连接至目标板参考电压。")},
            {QStringLiteral("Hi-Z"), QStringLiteral("高阻")},

            // DapPage
            {QStringLiteral("CMSIS-DAP Programmer"), QStringLiteral("CMSIS-DAP 调试与烧写")},
            {QStringLiteral("SWD / JTAG target programming powered by probe-rs sidecar (Stage 6)"),
             QStringLiteral("基于 probe-rs Sidecar 的 SWD / JTAG 烧写引擎（阶段 6 接入通信）")},
            {QStringLiteral("Connection & Target"), QStringLiteral("接口与连接控制")},
            {QStringLiteral("Interface:"), QStringLiteral("调试接口:")},
            {QStringLiteral("Clock:"), QStringLiteral("时钟频率:")},
            {QStringLiteral("Reset Mode:"), QStringLiteral("复位方式:")},
            {QStringLiteral("Normal"), QStringLiteral("常规复位")},
            {QStringLiteral("Under Reset"), QStringLiteral("复位下连接")},
            {QStringLiteral("Software (SYSRESETREQ)"), QStringLiteral("软件复位 (SYSRESETREQ)")},
            {QStringLiteral("Hardware (nRESET)"), QStringLiteral("硬件复位 (nRESET)")},
            {QStringLiteral("Connect"), QStringLiteral("连接目标")},
            {QStringLiteral("Disconnect"), QStringLiteral("断开连接")},
            {QStringLiteral("Chip & Flash Algorithm"), QStringLiteral("芯片型号与烧写算法")},
            {QStringLiteral("Search vendor or MCU (e.g. STM32F103, CH32F205)..."),
             QStringLiteral("按厂商或芯片型号模糊搜索（如 STM32F103、CH32F205）...")},
            {QStringLiteral("Import .pack / .FLM"), QStringLiteral("导入 .pack / .FLM")},
            {QStringLiteral("Import IAR (.board/.out)"), QStringLiteral("导入 IAR 算法")},
            {QStringLiteral("No algorithm selected — Stage 6 will load Keil/IAR flash algorithms."),
             QStringLiteral("尚未选择烧写算法 — 阶段 6 将支持本地算法包解析与持久索引。")},
            {QStringLiteral("Firmware & Flash Operations"), QStringLiteral("固件文件与烧写操作")},
            {QStringLiteral("Select firmware (.bin / .hex / .elf)..."),
             QStringLiteral("选择待烧写固件文件（.bin / .hex / .elf）...")},
            {QStringLiteral("Browse..."), QStringLiteral("浏览...")},
            {QStringLiteral("Base Addr:"), QStringLiteral("基地址:")},
            {QStringLiteral("Full Erase"), QStringLiteral("全片擦除")},
            {QStringLiteral("Sector Erase"), QStringLiteral("扇区擦除")},
            {QStringLiteral("Program"), QStringLiteral("写入烧写")},
            {QStringLiteral("Verify"), QStringLiteral("校验")},
            {QStringLiteral("Read Flash"), QStringLiteral("读取芯片")},
            {QStringLiteral("Reset Run"), QStringLiteral("复位运行")},
            {QStringLiteral("Ready (UI Skeleton — USB/Sidecar bound in Stage 3 & 6)"),
             QStringLiteral("就绪（阶段 2 界面骨架 — 阶段 3/6 绑定设备与 Sidecar）")},
            {QStringLiteral("SWD / JTAG target programming powered by probe-rs sidecar & Keil/IAR algorithms"),
             QStringLiteral("基于 probe-rs Sidecar 的 SWD / JTAG 烧写引擎（支持 Keil / IAR 算法导入）")},
            {QStringLiteral("Select a built-in target or import Keil .pack/.FLM or IAR flash loader."),
             QStringLiteral("选择内置芯片型号，或导入 Keil .pack/.FLM、IAR Flash 算法文件。")},
            {QStringLiteral("Ready — connect CherryLink probe to start SWD/JTAG session."),
             QStringLiteral("就绪 — 请先连接 CherryLink 调试器并点击连接目标。")},
            {QStringLiteral("CherryLink USB device disconnected"),
             QStringLiteral("CherryLink USB 设备已断开")},
            {QStringLiteral("USB probe removed; closed probe-rs session."),
             QStringLiteral("检测到调试器拔出，已关闭 probe-rs 会话。")},
            {QStringLiteral("No matching MCU target found."),
             QStringLiteral("未找到匹配的 MCU 目标型号。")},
            {QStringLiteral("%1 · %2 · Flash: 0x%3 (%4 KB) · RAM: %5 KB · Algo: %6"),
             QStringLiteral("%1 · %2 · Flash: 0x%3 (%4 KB) · RAM: %5 KB · 算法: %6")},
            {QStringLiteral("Device must be connected and in Idle state before entering DapMode."),
             QStringLiteral("请先插入 CherryLink 并确保处于 Idle 状态后再连接目标。")},
            {QStringLiteral("Releasing Qt libusb handle -> entering DapMode..."),
             QStringLiteral("正在释放 Qt libusb 句柄并切入 DapMode...")},
            {QStringLiteral("Switching CherryLink hardware into DapMode (releasing libusb handle)..."),
             QStringLiteral("正在切换下位机进入 DapMode（彻底释放 libusb 句柄）...")},
            {QStringLiteral("Connecting to target via probe-rs..."),
             QStringLiteral("正在通过 probe-rs 连接目标芯片...")},
            {QStringLiteral("Connected: %1 (%2) @ %3 kHz"),
             QStringLiteral("已连接目标: %1（%2）@ %3 kHz")},
            {QStringLiteral("Disconnecting target & reclaiming USB handle..."),
             QStringLiteral("正在断开目标并由 Qt 回收 USB 句柄...")},
            {QStringLiteral("Disconnected (CN1 pins returned to Hi-Z)"),
             QStringLiteral("已断开连接（CN1 引脚已恢复高阻态）")},
            {QStringLiteral("Disconnected target; Qt reclaimed libusb handle."),
             QStringLiteral("目标已断开；Qt 已重新接管 libusb 句柄。")},
            {QStringLiteral("Import Keil Flash Algorithm"), QStringLiteral("导入 Keil 烧写算法")},
            {QStringLiteral("Keil Pack / FLM (*.pack *.FLM *.flm);;All Files (*.*)"),
             QStringLiteral("Keil 算法包或 FLM (*.pack *.FLM *.flm);;所有文件 (*.*)")},
            {QStringLiteral("Importing Keil algorithm..."), QStringLiteral("正在解析导入 Keil 算法...")},
            {QStringLiteral("Imported %1 Keil target(s) successfully."),
             QStringLiteral("成功导入 %1 个 Keil 目标型号与烧写算法。")},
            {QStringLiteral("Import IAR Flash Loader"), QStringLiteral("导入 IAR Flash 算法")},
            {QStringLiteral("IAR Board / Flash / ELF (*.board *.flash *.out);;All Files (*.*)"),
             QStringLiteral("IAR 算法文件 (*.board *.flash *.out);;所有文件 (*.*)")},
            {QStringLiteral("Importing IAR algorithm..."), QStringLiteral("正在解析导入 IAR 算法...")},
            {QStringLiteral("Imported %1 IAR loader entry(s)."),
             QStringLiteral("成功导入 %1 条 IAR Flash 算法索引。")},
            {QStringLiteral("Select Target Firmware"), QStringLiteral("选择目标固件文件")},
            {QStringLiteral("Firmware Files (*.bin *.hex *.elf *.axf);;All Files (*.*)"),
             QStringLiteral("固件镜像 (*.bin *.hex *.elf *.axf);;所有文件 (*.*)")},
            {QStringLiteral("Selected firmware: %1"), QStringLiteral("已选择固件: %1")},
            {QStringLiteral("Confirm Full Erase"), QStringLiteral("确认全片擦除")},
            {QStringLiteral("Erase entire target Flash memory on %1?"),
             QStringLiteral("确认全片擦除 %1 的目标 Flash 存储区？")},
            {QStringLiteral("target"), QStringLiteral("目标芯片")},
            {QStringLiteral("Full chip erase completed."), QStringLiteral("全片擦除已完成。")},
            {QStringLiteral("Invalid hex base address"), QStringLiteral("十六进制基地址格式无效")},
            {QStringLiteral("Erase length starting at 0x%1 (KB):"),
             QStringLiteral("从 0x%1 起擦除长度 (KB):")},
            {QStringLiteral("Erased %1 sector(s)."), QStringLiteral("已擦除 %1 个扇区。")},
            {QStringLiteral("Please select a firmware file first."), QStringLiteral("请先选择固件文件。")},
            {QStringLiteral("Invalid base address"), QStringLiteral("基地址无效")},
            {QStringLiteral("Programming %1 @ 0x%2..."), QStringLiteral("正在烧写 %1 @ 0x%2...")},
            {QStringLiteral("Programming finished successfully."), QStringLiteral("烧写成功完成。")},
            {QStringLiteral("Verify PASSED (%1 bytes)."), QStringLiteral("校验通过（共 %1 字节）。")},
            {QStringLiteral("Read length from 0x%1 (KB):"), QStringLiteral("从 0x%1 起读取长度 (KB):")},
            {QStringLiteral("Save Flash Dump"), QStringLiteral("保存读取镜像")},
            {QStringLiteral("Binary File (*.bin);;All Files (*.*)"),
             QStringLiteral("二进制文件 (*.bin);;所有文件 (*.*)")},
            {QStringLiteral("Saved %1 bytes to %2"), QStringLiteral("已读取 %1 字节并保存至 %2")},
            {QStringLiteral("Target reset & running."), QStringLiteral("目标已复位并运行。")},
            {QStringLiteral("dap-sidecar binary not found. Please build dap-sidecar with Cargo first."),
             QStringLiteral("未找到 dap-sidecar 可执行文件，请先使用 Cargo 编译 dap-sidecar。")},
            {QStringLiteral("Failed to start dap-sidecar (%1): %2"),
             QStringLiteral("启动 dap-sidecar 失败（%1）: %2")},
            {QStringLiteral("Failed to write RPC request to dap-sidecar stdin"),
             QStringLiteral("向 dap-sidecar 标准输入发送 RPC 请求失败")},
            {QStringLiteral("dap-sidecar exited unexpectedly (code=%1)"),
             QStringLiteral("dap-sidecar 进程意外退出（退出码=%1）")},

            // FlashPage
            {QStringLiteral("SPI Flash & EEPROM Programmer"), QStringLiteral("SPI Flash / EEPROM 烧写")},
            {QStringLiteral("Hardware SPI2 (up to 18 MHz) and software I2C (24xx)"),
             QStringLiteral("硬件 SPI2（最高 18 MHz）与软件 I2C（24xx）")},
            {QStringLiteral("Chip & Bus Configuration"), QStringLiteral("器件与总线配置")},
            {QStringLiteral("Bus Type:"), QStringLiteral("器件总线:")},
            {QStringLiteral("25/95 SPI Flash/EEPROM"), QStringLiteral("25/95 SPI Flash / EEPROM")},
            {QStringLiteral("24xx I2C EEPROM"), QStringLiteral("24xx I2C EEPROM")},
            {QStringLiteral("93xx Microwire EEPROM"), QStringLiteral("93xx Microwire EEPROM")},
            {QStringLiteral("Chip Model:"), QStringLiteral("芯片型号:")},
            {QStringLiteral("Read JEDEC ID"), QStringLiteral("读取 JEDEC ID")},
            {QStringLiteral("I2C Warning: CN1 has no onboard pull-ups. Ensure external pull-up resistors and VREF are connected."),
             QStringLiteral("I2C 硬件提示：CN1 引脚无板载上拉电阻，请确保目标板外部已接上拉电阻并连接 VREF。")},
            {QStringLiteral("Load File"), QStringLiteral("加载文件")},
            {QStringLiteral("Save File"), QStringLiteral("导出文件")},
            {QStringLiteral("Read"), QStringLiteral("读取")},
            {QStringLiteral("Erase"), QStringLiteral("擦除")},
            {QStringLiteral("Write"), QStringLiteral("写入")},
            {QStringLiteral("Blank Check"), QStringLiteral("查空")},
            {QStringLiteral("Speed: -- KB/s   |   Elapsed: 0.0 s"),
             QStringLiteral("传输速率: -- KB/s   |   耗时: 0.0 s")},
            {QStringLiteral("High-Performance Virtual-Scroll Hex Editor (32MB+ zero-delay view will be bound in Stage 5)"),
             QStringLiteral("高性能虚拟滚动十六进制编辑器（支持 32MB+ 零延迟映射，将于阶段 5 接入）")},
            {QStringLiteral("Probe I2C"), QStringLiteral("探测 I2C")},
            {QStringLiteral("Abort"), QStringLiteral("中止")},
            {QStringLiteral("Auto-Erase & Verify"), QStringLiteral("自动擦除并校验")},
            {QStringLiteral("Addr e.g. 0x1000"), QStringLiteral("地址 如 0x1000")},
            {QStringLiteral("Go"), QStringLiteral("跳转")},
            {QStringLiteral("Search text / hex..."), QStringLiteral("搜索文本或 HEX...")},
            {QStringLiteral("HEX"), QStringLiteral("HEX")},
            {QStringLiteral("Find"), QStringLiteral("查找")},
            {QStringLiteral("Undo"), QStringLiteral("撤销")},
            {QStringLiteral("Redo"), QStringLiteral("重做")},
            {QStringLiteral("Fill 0xFF"), QStringLiteral("填充 0xFF")},
            {QStringLiteral("Probing..."), QStringLiteral("探测中...")},
            {QStringLiteral("Load Firmware / EEPROM Image"), QStringLiteral("加载固件或 EEPROM 镜像")},
            {QStringLiteral("Binary & Intel HEX (*.bin *.hex);;All Files (*.*)"),
             QStringLiteral("二进制与 Intel HEX (*.bin *.hex);;所有文件 (*.*)")},
            {QStringLiteral("Load Failed"), QStringLiteral("加载失败")},
            {QStringLiteral("Loaded %1 (%2 bytes)"), QStringLiteral("已加载 %1（%2 字节）")},
            {QStringLiteral("Save Buffer to File"), QStringLiteral("保存缓冲区至文件")},
            {QStringLiteral("Binary File (*.bin);;Intel HEX (*.hex);;All Files (*.*)"),
             QStringLiteral("二进制文件 (*.bin);;Intel HEX (*.hex);;所有文件 (*.*)")},
            {QStringLiteral("Save Failed"), QStringLiteral("保存失败")},
            {QStringLiteral("Saved to %1"), QStringLiteral("已保存至 %1")},
            {QStringLiteral("Confirm Chip Erase"), QStringLiteral("确认全片擦除")},
            {QStringLiteral("Erase entire %1 (%2)? This cannot be undone."),
             QStringLiteral("确认全片擦除 %1（%2）？此操作不可撤销。")},
            {QStringLiteral("Abort requested..."), QStringLiteral("正在请求中止...")},
            {QStringLiteral("Pattern not found"), QStringLiteral("未找到匹配内容")},
            {QStringLiteral("Speed: %1   |   Elapsed: %2 s"),
             QStringLiteral("传输速率: %1   |   耗时: %2 秒")},
            {QStringLiteral("No flash buffer loaded."), QStringLiteral("当前未加载缓冲区。")},
            {QStringLiteral("Copy Hex"), QStringLiteral("复制 HEX")},
            {QStringLiteral("Copy ASCII"), QStringLiteral("复制 ASCII")},
            {QStringLiteral("Go to Address..."), QStringLiteral("跳转到地址...")},

            // SerialPanel
            {QStringLiteral("Dual-mode Printf log monitor & VT100/ANSI interactive shell (up to 4.5 Mbps)"),
             QStringLiteral("双模式 Printf 日志监控与 VT100/ANSI 交互终端（最高支持 4.5 Mbps）")},
            {QStringLiteral("Port:"), QStringLiteral("端口:")},
            {QStringLiteral("Refresh"), QStringLiteral("刷新")},
            {QStringLiteral("Baud:"), QStringLiteral("波特率:")},
            {QStringLiteral("Format:"), QStringLiteral("格式:")},
            {QStringLiteral("Open"), QStringLiteral("打开串口")},
            {QStringLiteral("Close Port"), QStringLiteral("关闭串口")},
            {QStringLiteral("Display Mode"), QStringLiteral("显示模式")},
            {QStringLiteral("VT100 Terminal"), QStringLiteral("终端模式")},
            {QStringLiteral("Clear"), QStringLiteral("清屏")},
            {QStringLiteral("Pop Out Window"), QStringLiteral("弹出独立窗口")},
            {QStringLiteral("Dock to Main Window"), QStringLiteral("收回至主窗口")},
            {QStringLiteral("Printf Log / VT100 Terminal View (Implemented in Stage 4)"),
             QStringLiteral("Printf 环形日志视图 / VT100 交互终端（阶段 4 实现）")},
            {QStringLiteral("Enter text or hex bytes to send..."),
             QStringLiteral("输入要发送的文本或 HEX 字节...")},
            {QStringLiteral("HEX Send"), QStringLiteral("HEX 发送")},
            {QStringLiteral("Send"), QStringLiteral("发送")},
            {QStringLiteral("Close"), QStringLiteral("关闭")},
            {QStringLiteral("Save Log"), QStringLiteral("保存日志")},
            {QStringLiteral("Filter logs (live match)..."), QStringLiteral("实时过滤日志...")},
            {QStringLiteral("Timestamps"), QStringLiteral("显示时间戳")},
            {QStringLiteral("Auto-scroll"), QStringLiteral("自动滚动")},
            {QStringLiteral("Local Echo"), QStringLiteral("本地回显")},
            {QStringLiteral("Reset VT100"), QStringLiteral("复位终端")},
            {QStringLiteral("Interactive ANSI shell  |  Copy: Ctrl+Shift+C  Paste: Ctrl+Shift+V"),
             QStringLiteral("VT100 / ANSI 交互终端  |  复制: Ctrl+Shift+C  粘贴: Ctrl+Shift+V")},
            {QStringLiteral("Enter text or hex bytes to send (Up/Down for history)..."),
             QStringLiteral("输入文本或 HEX 字节发送（上下键浏览历史命令）...")},
            {QStringLiteral("Repeat"), QStringLiteral("定时发送")},
            {QStringLiteral("Reset Counters"), QStringLiteral("清零统计")},
            {QStringLiteral("Port closed"), QStringLiteral("串口已关闭")},
            {QStringLiteral("No serial port available"), QStringLiteral("当前无可用串口")},
            {QStringLiteral("Opening %1..."), QStringLiteral("正在打开 %1...")},
            {QStringLiteral("Connected to %1 (%2)"), QStringLiteral("已连接 %1（%2）")},
            {QStringLiteral("Open a serial port before sending data"), QStringLiteral("请先打开串口后再发送数据")},
            {QStringLiteral("Invalid HEX input: %1"), QStringLiteral("HEX 格式错误: %1")},
            {QStringLiteral("No log data to save"), QStringLiteral("当前没有可保存的日志数据")},
            {QStringLiteral("Save Serial Log"), QStringLiteral("保存串口日志")},
            {QStringLiteral("Log Files (*.log *.txt);;All Files (*.*)"),
             QStringLiteral("日志文件 (*.log *.txt);;所有文件 (*.*)")},
            {QStringLiteral("Saved log to %1"), QStringLiteral("日志已保存至 %1")},
            {QStringLiteral("Failed to save log: %1"), QStringLiteral("保存日志失败: %1")},
            {QStringLiteral("%1 / %2 lines"), QStringLiteral("%1 / %2 行")},
            {QStringLiteral("%1 lines"), QStringLiteral("共 %1 行")},
            {QStringLiteral("Waiting for serial data..."), QStringLiteral("等待串口接收数据...")},
            {QStringLiteral("Copy"), QStringLiteral("复制")},
            {QStringLiteral("Select All"), QStringLiteral("全选")},
            {QStringLiteral("Paste"), QStringLiteral("粘贴")},
            {QStringLiteral("Clear Terminal"), QStringLiteral("清空终端")},
            {QStringLiteral("No serial port selected."), QStringLiteral("未选择串口。")},
            {QStringLiteral("Failed to open %1: %2"), QStringLiteral("打开 %1 失败: %2")},
            {QStringLiteral("Serial write failed: %1"), QStringLiteral("串口写入失败: %1")},
            {QStringLiteral("Serial device disconnected (%1)."), QStringLiteral("串口设备已断开（%1）。")},

            // UpgradePage
            {QStringLiteral("Device Firmware Upgrade"), QStringLiteral("下位机固件升级")},
            {QStringLiteral("Check GitHub Releases and flash Application via WinUSB Bootloader"),
             QStringLiteral("检查 GitHub Releases 最新版本并通过自定义 WinUSB Bootloader 升级")},
            {QStringLiteral("Version Status"), QStringLiteral("版本对比状态")},
            {QStringLiteral("Current Firmware:"), QStringLiteral("当前固件版本:")},
            {QStringLiteral("Latest Release:"), QStringLiteral("GitHub 最新版本:")},
            {QStringLiteral("Not Connected"), QStringLiteral("设备未连接")},
            {QStringLiteral("Not Checked"), QStringLiteral("尚未检查")},
            {QStringLiteral("Check Updates"), QStringLiteral("检查更新")},
            {QStringLiteral("Download & Upgrade"), QStringLiteral("在线一键升级")},
            {QStringLiteral("Local Firmware (.bin / .hex)"), QStringLiteral("本地固件升级（.bin / .hex）")},
            {QStringLiteral("Select local firmware (supports CherryLinkBootApp*.bin/.hex auto-extraction)..."),
             QStringLiteral("选择本地固件文件（支持 CherryLinkBootApp*.bin/.hex 自动剥离 Boot 区）...")},
            {QStringLiteral("Start Local Upgrade"), QStringLiteral("开始本地升级")},
            {QStringLiteral("Safe Abort (Pre-Erase)"), QStringLiteral("安全退出 Boot (0x40)")},
            {QStringLiteral("Release Notes"), QStringLiteral("更新日志 (Release Notes)")},
            {QStringLiteral("Click 'Check Updates' to query SecondHandCoder/CherryLink on GitHub."),
             QStringLiteral("点击“检查更新”从 GitHub (SecondHandCoder/CherryLink) 获取最新发布说明。")},
            {QStringLiteral("Device is in Bootloader recovery mode. Ready to flash or exit safely."),
             QStringLiteral("设备当前处于 Bootloader 恢复模式，可直接烧写固件或点击安全退出。")},
            {QStringLiteral("Flashing page %1 / %2 (%3%)"),
             QStringLiteral("正在烧写第 %1 / %2 页（%3%）")},
            {QStringLiteral("Checking..."), QStringLiteral("正在检查...")},
            {QStringLiteral("Checking"), QStringLiteral("检查中")},
            {QStringLiteral("Check Failed"), QStringLiteral("检查失败")},
            {QStringLiteral("API Rate Limited"), QStringLiteral("API 限流")},
            {QStringLiteral("Offline / Error"), QStringLiteral("网络异常")},
            {QStringLiteral("GitHub check failed: %1"), QStringLiteral("GitHub 检查失败: %1")},
            {QStringLiteral("Downloading firmware... %1%"), QStringLiteral("正在下载固件... %1%")},
            {QStringLiteral("Download failed: %1"), QStringLiteral("下载失败: %1")},
            {QStringLiteral("Bootloader Mode"), QStringLiteral("Bootloader 模式")},
            {QStringLiteral("Unknown (Legacy, DAP %1)"), QStringLiteral("未知（旧版固件，DAP %1）")},
            {QStringLiteral("New Version Available"), QStringLiteral("发现新版本")},
            {QStringLiteral("Up to Date"), QStringLiteral("已是最新")},
            {QStringLiteral("BootApp Auto-Extracted"), QStringLiteral("已自动剥离 Boot 区")},
            {QStringLiteral("App Image"), QStringLiteral("独立 App 镜像")},
            {QStringLiteral("%1 · %2 · %3 KB (%4 pages) · HW CRC32: 0x%5"),
             QStringLiteral("%1 · %2 · %3 KB（%4 页）· 硬件 CRC32: 0x%5")},
            {QStringLiteral("No firmware selected."), QStringLiteral("尚未选择本地固件。")},
            {QStringLiteral("Starting download: %1"), QStringLiteral("开始下载: %1")},
            {QStringLiteral("Select CherryLink Firmware"), QStringLiteral("选择 CherryLink 固件")},
            {QStringLiteral("Firmware Images (*.bin *.hex);;All Files (*.*)"),
             QStringLiteral("固件文件 (*.bin *.hex);;所有文件 (*.*)")},
            {QStringLiteral("Invalid Firmware File"), QStringLiteral("固件文件校验失败")},

            // SettingsPage
            {QStringLiteral("Application Settings"), QStringLiteral("系统设置")},
            {QStringLiteral("Configure appearance, language, layout, GitHub update mirror/proxy and Linux permissions"),
             QStringLiteral("配置软件外观主题、界面语言、布局、更新镜像/代理及 Linux 权限规则")},
            {QStringLiteral("Appearance & Language"), QStringLiteral("外观与语言")},
            {QStringLiteral("Theme:"), QStringLiteral("界面主题:")},
            {QStringLiteral("Light"), QStringLiteral("浅色模式")},
            {QStringLiteral("Dark"), QStringLiteral("深色模式")},
            {QStringLiteral("Language:"), QStringLiteral("界面语言:")},
            {QStringLiteral("Serial View Mode:"), QStringLiteral("串口显示形态:")},
            {QStringLiteral("Standalone Page"), QStringLiteral("主窗口独立页")},
            {QStringLiteral("Floating Window"), QStringLiteral("独立浮窗")},
            {QStringLiteral("Firmware Update & Network"), QStringLiteral("固件更新与网络代理")},
            {QStringLiteral("GitHub Repo:"), QStringLiteral("GitHub 仓库:")},
            {QStringLiteral("Mirror Prefix:"), QStringLiteral("下载镜像前缀:")},
            {QStringLiteral("Optional, e.g. https://ghproxy.net/"),
             QStringLiteral("可选，例如 https://ghproxy.net/")},
            {QStringLiteral("HTTP / SOCKS Proxy:"), QStringLiteral("HTTP / SOCKS 代理:")},
            {QStringLiteral("Optional, e.g. http://127.0.0.1:7890 or socks5://127.0.0.1:1080"),
             QStringLiteral("可选，例如 http://127.0.0.1:7890 或 socks5://127.0.0.1:1080")},
            {QStringLiteral("Save Network Settings"), QStringLiteral("保存网络设置")},
            {QStringLiteral("Linux USB & Serial Permissions (udev)"),
             QStringLiteral("Linux USB 与串口权限配置 (udev)")},
            {QStringLiteral("If libusb fails with LIBUSB_ERROR_ACCESS on Linux, install packaging/linux/99-cherrylink.rules:"),
             QStringLiteral("若在 Linux 下打开 USB/串口出现权限不足（LIBUSB_ERROR_ACCESS），请安装 udev 规则：")},
            {QStringLiteral("Copy Command"), QStringLiteral("一键复制命令")},
            {QStringLiteral("Copied"), QStringLiteral("已复制")},

            // TitleBar pinout status pill
            {QStringLiteral("Pin: Hi-Z"), QStringLiteral("引脚: 高阻待机")},
            {QStringLiteral("CN1 physical pins are safely Hi-Z (high impedance). They switch automatically to SWD/JTAG or SPI/I2C during DAP or Flash operations and return to Hi-Z afterward."),
             QStringLiteral("CN1 物理引脚当前处于安全高阻态（Hi-Z）。在“DAP 烧写”连接目标或“Flash / EEPROM”传输期间会自动切换至 SWD/JTAG 或 SPI/I2C，任务完成后恢复高阻态。")},
            {QStringLiteral("Pin: %1"), QStringLiteral("引脚: %1")},
            {QStringLiteral("CN1 pins are actively handed over to probe-rs sidecar in %1 debug mode."),
             QStringLiteral("CN1 引脚当前已交由 probe-rs 引擎接管，工作在 %1 调试/烧写模式。")},
            {QStringLiteral("CN1 pins are actively multiplexed for %1 programmer transfer."),
             QStringLiteral("CN1 引脚当前正在硬件复用为 %1 编程器总线传输。")},
            {QStringLiteral("Bootloader"), QStringLiteral("Bootloader 升级模式")},
            {QStringLiteral("Device is in WinUSB Bootloader mode waiting for firmware upgrade."),
             QStringLiteral("设备当前处于 WinUSB Bootloader 升级模式，等待固件写入。")},

            // Flash edit mode
            {QStringLiteral("Fill Selection..."), QStringLiteral("填充选区...")},
            {QStringLiteral("Edit Mode"), QStringLiteral("编辑模式")},
            {QStringLiteral("Fill Sel"), QStringLiteral("填充选区")},
            {QStringLiteral("Discard Edits"), QStringLiteral("撤销修改")},
            {QStringLiteral("Fill Selection"), QStringLiteral("填充选区")},
            {QStringLiteral("Enter fill byte (hex 00-FF) for 0x%1 .. 0x%2 (%3 bytes):"),
             QStringLiteral("请输入填充字节（十六进制 00-FF），范围 0x%1 .. 0x%2（共 %3 字节）:")},
            {QStringLiteral("Invalid Byte"), QStringLiteral("无效字节")},
            {QStringLiteral("Please enter a hex byte between 00 and FF."),
             QStringLiteral("请输入 00 到 FF 之间的十六进制字节。")},
            {QStringLiteral("Discard Modifications"), QStringLiteral("撤销所有修改")},
            {QStringLiteral("Revert all %1 modified byte(s) back to original values?"),
             QStringLiteral("确定将全部 %1 处已修改字节恢复为原始数值吗？")},

            // Serial Show TX
            {QStringLiteral("Show TX"), QStringLiteral("显示发送")},

            // UpgradePage dual-tab & Desktop self-update
            {QStringLiteral("Update Center"), QStringLiteral("升级中心")},
            {QStringLiteral("Check GitHub Releases for hardware firmware (WinUSB Bootloader) and desktop self-updates"),
             QStringLiteral("检查 GitHub Releases 获取下位机固件（WinUSB Bootloader）及上位机软件自更新")},
            {QStringLiteral("Hardware Firmware"), QStringLiteral("下位机固件")},
            {QStringLiteral("Desktop Software"), QStringLiteral("上位机软件")},
            {QStringLiteral("Desktop Version Status"), QStringLiteral("上位机版本状态")},
            {QStringLiteral("Current Version:"), QStringLiteral("当前版本:")},
            {QStringLiteral("Check App Updates"), QStringLiteral("检查软件更新")},
            {QStringLiteral("Download & Incremental Update"), QStringLiteral("下载并增量更新")},
            {QStringLiteral("Cancel Download"), QStringLiteral("取消下载")},
            {QStringLiteral("Open Release Page"), QStringLiteral("打开发布页面")},
            {QStringLiteral("Incremental self-update downloads the latest executable/package from %1, keeps existing Qt6/libusb DLLs, dap-sidecar, databases and translations, backs up the old binary, replaces it after exit, and automatically relaunches."),
             QStringLiteral("增量自更新将从 %1 下载最新主程序或更新包，保留现有 Qt6/libusb 运行库、dap-sidecar、芯片库及翻译文件，退出后自动备份并替换主程序再重启。")},
            {QStringLiteral("Download & Update Progress"), QStringLiteral("下载与更新进度")},
            {QStringLiteral("Desktop Release Notes"), QStringLiteral("上位机更新日志")},
            {QStringLiteral("Click 'Check App Updates' to inspect release notes and downloadable builds on GitHub."),
             QStringLiteral("点击“检查软件更新”查看 GitHub 发布日志与可下载安装包。")},
            {QStringLiteral("Ready package: %1 (%2 MB)"), QStringLiteral("已就绪更新包: %1 (%2 MB)")},
            {QStringLiteral("Release found (%1), no matching asset for this OS."),
             QStringLiteral("已获取版本 (%1)，但未匹配到当前系统架构的安装包。")},
            {QStringLiteral("%1 (No matching package for this OS)"),
             QStringLiteral("%1（未找到适配当前系统的安装包）")},
            {QStringLiteral("No Compatible Asset"), QStringLiteral("无适配系统安装包")},
            {QStringLiteral("Downloading package... %1% (%2 / %3 MB)"),
             QStringLiteral("正在下载更新包... %1% (%2 / %3 MB)")},
            {QStringLiteral("Desktop Update"), QStringLiteral("上位机更新")},
            {QStringLiteral("Apply Incremental Update"), QStringLiteral("执行增量更新")},
            {QStringLiteral("Downloaded %1 (%2 MB).\n\nClose CherryLink Desktop now, incrementally replace the application executable (preserving runtime libraries & databases), and relaunch?"),
             QStringLiteral("已下载 %1 (%2 MB)。\n\n是否立即关闭 CherryLink Desktop，增量替换主程序（保留运行库与芯片数据库）并自动重启？")},
            {QStringLiteral("Download verified (%1). Cancelled launch by user."),
             QStringLiteral("更新包校验通过 (%1)，用户已取消立即安装。")},
            {QStringLiteral("Launching updater and restarting..."),
             QStringLiteral("正在启动增量更新器并重启软件...")},
            {QStringLiteral("Download cancelled."), QStringLiteral("下载已取消。")},
            {QStringLiteral("Idle."), QStringLiteral("就绪。")},

            // AppSelfUpdater & Win7DriverInstaller
            {QStringLiteral("Downloaded update package is empty."), QStringLiteral("下载的更新包为空。")},
            {QStringLiteral("Invalid Windows executable payload (missing MZ header)."),
             QStringLiteral("无效的 Windows 可执行更新包（缺少 MZ 文件头）。")},
            {QStringLiteral("Invalid Debian package payload (missing ar archive header)."),
             QStringLiteral("无效的 Ubuntu/Debian 安装包（缺少 ar 归档头）。")},
            {QStringLiteral("Invalid ZIP archive payload (missing PK header)."),
             QStringLiteral("无效的 ZIP 压缩更新包（缺少 PK 文件头）。")},
            {QStringLiteral("Invalid Linux executable payload (missing ELF header)."),
             QStringLiteral("无效的 Linux 可执行更新包（缺少 ELF 文件头）。")},
            {QStringLiteral("Invalid tar.gz archive payload (missing GZIP header)."),
             QStringLiteral("无效的 tar.gz 压缩包（缺少 GZIP 文件头）。")},
            {QStringLiteral("Invalid tar.xz archive payload (missing XZ header)."),
             QStringLiteral("无效的 tar.xz 压缩包（缺少 XZ 文件头）。")},
            {QStringLiteral("Invalid update file name."), QStringLiteral("无效的更新文件名。")},
            {QStringLiteral("Cannot determine current executable path."), QStringLiteral("无法定位当前可执行文件路径。")},
            {QStringLiteral("Failed to create staging directory: %1"), QStringLiteral("创建临时更新目录失败: %1")},
            {QStringLiteral("Failed to write update payload: %1"), QStringLiteral("写入更新包失败: %1")},
            {QStringLiteral("Failed to write complete update payload."), QStringLiteral("更新包未完整写入磁盘。")},
            {QStringLiteral("Failed to write updater script: %1"), QStringLiteral("写入更新脚本失败: %1")},
            {QStringLiteral("Failed to launch updater script."), QStringLiteral("启动后台更新脚本失败。")},

            // SettingsPage extensions
            {QStringLiteral("Configure appearance, language, layout, GitHub update mirror/proxy and USB drivers"),
             QStringLiteral("配置软件外观主题、界面语言、布局、更新镜像/代理及 USB 驱动")},
            {QStringLiteral("Update Repositories & Network"), QStringLiteral("更新仓库与网络代理")},
            {QStringLiteral("Firmware Repo:"), QStringLiteral("下位机仓库:")},
            {QStringLiteral("Desktop Repo:"), QStringLiteral("上位机仓库:")},
            {QStringLiteral("Windows Driver Compatibility (WinUSB & USB-CDC)"),
             QStringLiteral("Windows 驱动兼容与安装（WinUSB & USB-CDC）")},
            {QStringLiteral("Detected OS: %1 (Windows 7 driver installation required)"),
             QStringLiteral("检测到系统: %1（Windows 7 需安装驱动）")},
            {QStringLiteral("Windows 7 does not natively process MS OS 2.0 descriptors or bind usbser.sys automatically. Click below to elevate and install both WinUSB (CMSIS-DAP v2 / Bootloader) and USB-CDC serial INF drivers."),
             QStringLiteral("Windows 7 无法原生识别 MS OS 2.0 描述符或自动绑定 usbser.sys。请点击下方按钮以管理员权限一键安装 WinUSB（CMSIS-DAP v2 / Bootloader）与 USB-CDC 串口 INF 驱动。")},
            {QStringLiteral("One-Click Install Win7 Drivers (Admin)"),
             QStringLiteral("一键安装 Win7 驱动（管理员）")},
            {QStringLiteral("Detected OS: %1 (Native MS OS 2.0 + USB-CDC supported)"),
             QStringLiteral("检测到系统: %1（已原生支持 MS OS 2.0 + USB-CDC 免驱）")},
            {QStringLiteral("Windows 10/11 natively binds WinUSB (MS OS 2.0 WCID) and usbser.sys automatically; do NOT install Windows 7 INF drivers on this OS."),
             QStringLiteral("Windows 10/11 已原生内置 MS OS 2.0（WCID）WinUSB 与 usbser.sys 免驱支持，请勿在 Win10/11 上安装 Win7 INF 驱动。")},
            {QStringLiteral("Windows 10/11 natively supports MS OS 2.0 WinUSB and USB-CDC without drivers. Do not install Windows 7 INF drivers on Windows 10/11."),
             QStringLiteral("Windows 10/11 已原生支持 MS OS 2.0 WinUSB 与 USB-CDC 免驱，禁止在 Win10/11 上安装 Win7 INF 驱动。")},
            {QStringLiteral("Install Win7 Driver Package (Admin)"),
             QStringLiteral("手动安装 Win7 兼容驱动包（管理员）")},
            {QStringLiteral("Open Driver Folder"), QStringLiteral("打开驱动目录")},
            {QStringLiteral("Bundled drivers ready: %1"), QStringLiteral("内置驱动包就绪: %1")},
            {QStringLiteral("Bundled driver folder not found."), QStringLiteral("未找到内置驱动目录。")},
            {QStringLiteral("Windows Driver Installer"), QStringLiteral("Windows 驱动安装器")},
            {QStringLiteral("Bundled Win7 INF driver folder was not found."),
             QStringLiteral("未找到内置 Win7 INF 驱动目录。")},
            {QStringLiteral("Linux USB & Serial Permissions (No Kernel Driver Needed)"),
             QStringLiteral("Linux USB 与串口权限（无需安装内核驱动）")},
            {QStringLiteral("Linux needs NO extra kernel driver (usbfs and cdc_acm are built into the kernel). If non-root access fails with LIBUSB_ERROR_ACCESS or /dev/ttyACM* permission denied, install 99-cherrylink.rules:"),
             QStringLiteral("Linux 无需安装额外内核驱动（内核原生内置 usbfs 与 cdc_acm）。若普通用户出现 LIBUSB_ERROR_ACCESS 或 /dev/ttyACM* 权限不足，请安装 99-cherrylink.rules 权限规则：")},
            {QStringLiteral("Driver INF package (cherrylink_dap_winusb.inf / cherrylink_cdc_usbser.inf) was not found."),
             QStringLiteral("未找到 INF 驱动包（cherrylink_dap_winusb.inf / cherrylink_cdc_usbser.inf）。")},
            {QStringLiteral("Failed to create temporary driver staging directory."),
             QStringLiteral("创建临时驱动安装目录失败。")},
            {QStringLiteral("Failed to create driver installer script: %1"),
             QStringLiteral("创建驱动安装脚本失败: %1")},
            {QStringLiteral("Administrator elevation was cancelled or failed to start."),
             QStringLiteral("管理员权限提权被取消或启动失败。")},
            {QStringLiteral("Launched elevated Windows driver installer (pnputil). Follow prompts in the administrator console."),
             QStringLiteral("已启动管理员权限驱动安装器（pnputil），请在弹出的控制台窗口中按提示完成安装。")},
            {QStringLiteral("Windows WinUSB/CDC driver installation is only applicable on Windows."),
             QStringLiteral("Windows WinUSB/CDC 驱动安装仅适用于 Windows 系统。")},

            // SerialPanel pause RX & TX history clearing
            {QStringLiteral("Pause RX"), QStringLiteral("暂停接收")},
            {QStringLiteral("Resume RX"), QStringLiteral("恢复接收")},
            {QStringLiteral("RX paused (display frozen)"), QStringLiteral("已暂停接收（界面冻结）")},
            {QStringLiteral("RX paused (%1 buffered)"), QStringLiteral("已暂停接收（已缓存 %1）")},
            {QStringLiteral("RX resumed"), QStringLiteral("已恢复接收")},
            {QStringLiteral("Clear History"), QStringLiteral("清空历史")},
            {QStringLiteral("Clear Command History"), QStringLiteral("清空发送历史")},
            {QStringLiteral("Clear TX command history (%1)"), QStringLiteral("清空发送历史指令 (%1 条)")},
            {QStringLiteral("Cleared TX command history"), QStringLiteral("已清空发送历史指令")},

            // FlashPage SFDP auto-identify, vendor filter, 24xx range & exact load warning
            {QStringLiteral("Auto Identify (SFDP/JEDEC)"), QStringLiteral("自动识别 (SFDP/JEDEC)")},
            {QStringLiteral("Loaded %1 (%2 bytes) - Warning: exceeds selected chip (%3)"),
             QStringLiteral("已加载 %1（%2 字节）— 警告：超出当前选中芯片容量（%3）")},
            {QStringLiteral("Full Erase Before Write"), QStringLiteral("写入前全片擦除")},
            {QStringLiteral("Full Chip Erase"), QStringLiteral("整片擦除")},
            {QStringLiteral("Vendor:"), QStringLiteral("厂商:")},
            {QStringLiteral("All Vendors"), QStringLiteral("全部厂商")},
            {QStringLiteral("Filter model..."), QStringLiteral("筛选型号...")},
            {QStringLiteral("Full Chip"), QStringLiteral("全片范围")},
            {QStringLiteral("Start Addr:"), QStringLiteral("起始地址:")},
            {QStringLiteral("Length (B):"), QStringLiteral("读取/写入长度(B):")},
            {QStringLiteral("Read All"), QStringLiteral("全读")},
            {QStringLiteral("Write All"), QStringLiteral("全写")},
            {QStringLiteral("No valid chip selected."), QStringLiteral("未选择有效芯片型号。")},
            {QStringLiteral("Invalid start address (use decimal or 0x hex)."),
             QStringLiteral("起始地址无效（支持十进制或 0x 十六进制）。")},
            {QStringLiteral("Invalid read/write length (must be > 0)."),
             QStringLiteral("读写长度无效（必须大于 0）。")},
            {QStringLiteral("Range 0x%1 + %2 B exceeds %3 capacity (%4 B)."),
             QStringLiteral("读写范围 0x%1 + %2 B 超出 %3 容量（%4 B）。")},
            {QStringLiteral("Buffer is empty."), QStringLiteral("当前数据缓冲区为空。")},
            {QStringLiteral("Current buffer size (%1 B) starting at 0x%2 cannot cover range 0x%3 (%4 B)."),
             QStringLiteral("当前缓冲区（起始 0x%2，长度 %1 B）无法覆盖目标范围 0x%3（%4 B）。")},
            {QStringLiteral("Invalid Range"), QStringLiteral("地址范围无效")},
            {QStringLiteral("EEPROM does not require pre-erase before writing. Fill all bytes of %1 (%2) with 0xFF?"),
             QStringLiteral("24xx/25xx EEPROM 支持直接字节/页改写，写入前无需全擦。是否向 %1（%2）全片写入 0xFF 进行清空？")},
            {QStringLiteral("Confirm Full Write"), QStringLiteral("确认全片写入")},
            {QStringLiteral("Current buffer was read starting from 0x%1 (%2 bytes). Write it from 0x0000?"),
             QStringLiteral("当前缓冲区是从偏移 0x%1 读取的片段（%2 字节），确定要从 0x0000 开始全片写入吗？")},
            {QStringLiteral("Checked: full chip erase (0xC7) before SPI Flash write. Unchecked: erase only the written range."),
             QStringLiteral("勾选：SPI Flash 写入前执行整片擦除 (0xC7)；不勾选：写多少擦多少（按写入长度执行块/扇区局部擦除）。")},
            {QStringLiteral("Write disabled: buffer (%1 bytes) exceeds selected chip capacity (%2)"),
             QStringLiteral("禁止写入：当前数据长度（%1 字节）超过所选芯片容量（%2）")},
            {QStringLiteral("Warning: loaded buffer (%1 bytes) exceeds selected chip (%2) - write disabled"),
             QStringLiteral("警告：已加载数据（%1 字节）超出所选芯片容量（%2），已禁止写入")},
            {QStringLiteral("Write Blocked"), QStringLiteral("禁止写入")},
            {QStringLiteral("Loaded data (%1 bytes) exceeds %2 capacity (%3 bytes). Write is not allowed."),
             QStringLiteral("已加载数据（%1 字节）超过 %2 的容量（%3 字节），禁止写入。")},

            // SerialPanel reused Stop Send & DapPage dual views / J-Flash import
            {QStringLiteral("Stop Send"), QStringLiteral("停止发送")},
            {QStringLiteral("Timed send running (%1 ms)"), QStringLiteral("定时发送运行中（%1 ms）")},
            {QStringLiteral("Timed send stopped"), QStringLiteral("已停止定时发送")},
            {QStringLiteral("Program Erase:"), QStringLiteral("写入擦除:")},
            {QStringLiteral("SWD / JTAG target programming powered by probe-rs sidecar & Keil/IAR/J-Flash algorithms"),
             QStringLiteral("基于 probe-rs Sidecar 的 SWD / JTAG 烧写引擎（支持 Keil / IAR / J-Flash 算法导入）")},
            {QStringLiteral("Import J-Flash"), QStringLiteral("导入 J-Flash 包")},
            {QStringLiteral("Select a built-in target or import Keil .pack/.FLM, IAR or J-Flash loader packs."),
             QStringLiteral("选择内置芯片型号，或导入 Keil .pack/.FLM、IAR 及 J-Flash 算法包。")},
            {QStringLiteral("Import J-Flash / J-Link Pack"), QStringLiteral("导入 J-Flash / J-Link 算法包")},
            {QStringLiteral("J-Flash / J-Link Pack (JLinkDevices.xml *.xml *.zip *.FLM *.flm *.elf *.jflash);;All Files (*.*)"),
             QStringLiteral("J-Flash / J-Link 算法包 (JLinkDevices.xml *.xml *.zip *.FLM *.flm *.elf *.jflash);;所有文件 (*.*)")},
            {QStringLiteral("Importing J-Flash loader pack..."), QStringLiteral("正在解析导入 J-Flash 算法包...")},
            {QStringLiteral("Imported %1 J-Flash target(s) successfully."),
             QStringLiteral("成功导入 %1 个 J-Flash 目标型号与算法。")},
            {QStringLiteral("Loaded File Data"), QStringLiteral("导入文件数据")},
            {QStringLiteral("No file loaded"), QStringLiteral("未导入文件")},
            {QStringLiteral("Chip Readout Data"), QStringLiteral("芯片读取数据")},
            {QStringLiteral("No chip readout"), QStringLiteral("尚未读取芯片")},
            {QStringLiteral("Save Readout"), QStringLiteral("保存读取数据")},
            {QStringLiteral("%1 · 0x%2 · %3 · %4 seg(s)"), QStringLiteral("%1 · 0x%2 · %3 · %4 段")},
            {QStringLiteral("%1 · 0x%2 · %3"), QStringLiteral("%1 · 0x%2 · %3")},
            {QStringLiteral("Programming %1 @ 0x%2 (%3)..."),
             QStringLiteral("正在烧写 %1 @ 0x%2（%3）...")},
            {QStringLiteral("Verify OK"), QStringLiteral("校验通过")},
            {QStringLiteral("Verify Mismatch"), QStringLiteral("校验不一致")},
            {QStringLiteral("Verify PASSED (%1 firmware bytes vs %2 chip bytes)."),
             QStringLiteral("校验通过（比对固件 %1 字节 / 整片读取 %2 字节）。")},
            {QStringLiteral("Read %1 bytes from 0x%2 into Chip Readout window."),
             QStringLiteral("已从 0x%2 读取 %1 字节到芯片数据窗口。")},
            {QStringLiteral("Save Chip Readout"), QStringLiteral("保存芯片读取数据")},
        };
    }

    QString translate(const char *context,
                      const char *sourceText,
                      const char *disambiguation = nullptr,
                      int n = -1) const override
    {
        Q_UNUSED(context)
        Q_UNUSED(disambiguation)
        Q_UNUSED(n)
        const QString key = QString::fromUtf8(sourceText);
        const auto it = m_dict.constFind(key);
        if (it != m_dict.constEnd())
        {
            return it.value();
        }
        return {};
    }

    bool isEmpty() const override { return m_dict.isEmpty(); }

private:
    QHash<QString, QString> m_dict;
};

} // namespace

TranslationManager &TranslationManager::instance()
{
    static TranslationManager inst;
    return inst;
}

TranslationManager::TranslationManager(QObject *parent)
    : QObject(parent)
{
}

void TranslationManager::applyInitialLanguage()
{
    m_language = AppConfig::instance().language();
    installTranslator(m_language);
}

void TranslationManager::setLanguage(Language language)
{
    if (m_language == language)
    {
        return;
    }
    m_language = language;
    AppConfig::instance().setLanguage(language);
    installTranslator(language);
    emit languageChanged(language);
}

void TranslationManager::toggleLanguage()
{
    setLanguage(m_language == Language::ZhCn ? Language::EnUs : Language::ZhCn);
}

void TranslationManager::installTranslator(Language language)
{
    if (!qApp)
    {
        return;
    }

    if (m_translator)
    {
        qApp->removeTranslator(m_translator.get());
        m_translator.reset();
    }

    const QString localeName =
        (language == Language::ZhCn) ? QStringLiteral("zh_CN") : QStringLiteral("en_US");
    const QString qmPath = QDir(QCoreApplication::applicationDirPath())
                               .filePath(QStringLiteral("translations/cherrylink_%1.qm").arg(localeName));

    auto qmTranslator = std::make_unique<QTranslator>();
    if (qmTranslator->load(qmPath))
    {
        qApp->installTranslator(qmTranslator.get());
        m_translator = std::move(qmTranslator);
        return;
    }

    if (language == Language::ZhCn)
    {
        auto fallback = std::make_unique<FallbackZhTranslator>();
        qApp->installTranslator(fallback.get());
        m_translator = std::move(fallback);
    }
}

} // namespace CherryLink
