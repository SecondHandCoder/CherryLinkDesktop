<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_CN">
<context>
    <name>CherryLink::TitleBar</name>
    <message><source>Pop-out Serial</source><translation>独立串口窗</translation></message>
    <message><source>Pop Out / Dock Serial Console Window</source><translation>弹出 / 收回独立串口窗口</translation></message>
    <message><source>Switch Language (中文 / EN)</source><translation>切换语言（中文 / EN）</translation></message>
    <message><source>Switch Light / Dark Theme</source><translation>切换浅色 / 深色主题</translation></message>
    <message><source>Minimize</source><translation>最小化</translation></message>
    <message><source>Maximize</source><translation>最大化</translation></message>
    <message><source>Restore</source><translation>还原</translation></message>
    <message><source>Close</source><translation>关闭</translation></message>
    <message><source>Disconnected</source><translation>未连接</translation></message>
    <message><source>Connected</source><translation>已连接</translation></message>
</context>
<context>
    <name>CherryLink::MainWindow</name>
    <message><source>Navigation</source><translation>功能导航</translation></message>
    <message><source>DAP Programmer</source><translation>DAP 烧写</translation></message>
    <message><source>Flash / EEPROM</source><translation>Flash / EEPROM</translation></message>
    <message><source>Serial Console</source><translation>串口工具</translation></message>
    <message><source>Firmware Upgrade</source><translation>固件升级</translation></message>
    <message><source>Settings</source><translation>设置</translation></message>
    <message><source>Hardware Locked</source><translation>硬件操作进行中</translation></message>
    <message><source>CherryLink - Serial Console</source><translation>CherryLink - 串口工具</translation></message>
    <message><source>Serial Console is Open in a Separate Window</source><translation>串口工具已在独立窗口中打开</translation></message>
    <message><source>You can keep it side-by-side or on another monitor while using DAP or Flash tools.</source><translation>您可以将串口独立窗口与 DAP / Flash 页并排放置，或拖动到副屏实时查看日志。</translation></message>
    <message><source>Focus Serial Window</source><translation>前置串口窗口</translation></message>
    <message><source>Dock Back to Main Window</source><translation>收回至主窗口</translation></message>
    <message><source>Copied</source><translation>已复制</translation></message>
    <message><source>Copy udev Command</source><translation>复制 udev 命令</translation></message>
    <message><source>Dismiss</source><translation>忽略</translation></message>
    <message><source>USB permission denied (%1). Install udev rules to grant access:</source><translation>USB 访问权限不足（%1），请执行以下命令安装 udev 规则：</translation></message>
    <message><source>Cannot open WinUSB interface (%1). For legacy Bootloader boards, verify WinUSB driver binding via Zadig.</source><translation>无法打开 WinUSB 接口（%1）。若是早期旧版 Bootloader 板卡，请使用 Zadig 确认已绑定 WinUSB 驱动。</translation></message>
</context>
<context>
    <name>CherryLink::PinoutDiagramWidget</name>
    <message><source>CN1 Pinout Multiplexing</source><translation>CN1 引脚复用定义图</translation></message>
    <message><source>Mode: %1</source><translation>当前模式: %1</translation></message>
    <message><source>I2C mode requires external pull-up resistors (2.2k-10k) and VREF.</source><translation>I2C 模式需目标板提供外部上拉电阻（2.2k~10k）并连接 VREF。</translation></message>
    <message><source>All multiplexed signal pins are Hi-Z (Analog Input).</source><translation>所有复用信号引脚当前处于高阻输入（Hi-Z）状态。</translation></message>
    <message><source>Connect VREF to target I/O voltage before bus operations.</source><translation>操作前请确保 VREF 已连接至目标板参考电压。</translation></message>
    <message><source>Hi-Z</source><translation>高阻</translation></message>
</context>
<context>
    <name>CherryLink::DapPage</name>
    <message><source>CMSIS-DAP Programmer</source><translation>CMSIS-DAP 调试与烧写</translation></message>
    <message><source>SWD / JTAG target programming powered by probe-rs sidecar (Stage 6)</source><translation>基于 probe-rs Sidecar 的 SWD / JTAG 烧写引擎（阶段 6 接入通信）</translation></message>
    <message><source>Connection &amp; Target</source><translation>接口与连接控制</translation></message>
    <message><source>Interface:</source><translation>调试接口:</translation></message>
    <message><source>Clock:</source><translation>时钟频率:</translation></message>
    <message><source>Reset Mode:</source><translation>复位方式:</translation></message>
    <message><source>Normal</source><translation>常规复位</translation></message>
    <message><source>Under Reset</source><translation>复位下连接</translation></message>
    <message><source>Software (SYSRESETREQ)</source><translation>软件复位 (SYSRESETREQ)</translation></message>
    <message><source>Hardware (nRESET)</source><translation>硬件复位 (nRESET)</translation></message>
    <message><source>Connect</source><translation>连接目标</translation></message>
    <message><source>Disconnect</source><translation>断开连接</translation></message>
    <message><source>Chip &amp; Flash Algorithm</source><translation>芯片型号与烧写算法</translation></message>
    <message><source>Search vendor or MCU (e.g. STM32F103, CH32F205)...</source><translation>按厂商或芯片型号模糊搜索（如 STM32F103、CH32F205）...</translation></message>
    <message><source>Import .pack / .FLM</source><translation>导入 .pack / .FLM</translation></message>
    <message><source>Import IAR (.board/.out)</source><translation>导入 IAR 算法</translation></message>
    <message><source>No algorithm selected — Stage 6 will load Keil/IAR flash algorithms.</source><translation>尚未选择烧写算法 — 阶段 6 将支持本地算法包解析与持久索引。</translation></message>
    <message><source>Firmware &amp; Flash Operations</source><translation>固件文件与烧写操作</translation></message>
    <message><source>Select or drop firmware (.bin / .hex / .srec / .s19 / .elf)...</source><translation>选择或拖入待烧写固件文件（.bin / .hex / .srec / .s19 / .elf）...</translation></message>
    <message><source>Browse...</source><translation>浏览...</translation></message>
    <message><source>Base Addr:</source><translation>基地址:</translation></message>
    <message><source>Full Erase</source><translation>全片擦除</translation></message>
    <message><source>Sector Erase</source><translation>扇区擦除</translation></message>
    <message><source>Program</source><translation>写入烧写</translation></message>
    <message><source>Verify</source><translation>校验</translation></message>
    <message><source>Read Flash</source><translation>读取芯片</translation></message>
    <message><source>Reset Run</source><translation>复位运行</translation></message>
    <message><source>Ready (UI Skeleton — USB/Sidecar bound in Stage 3 &amp; 6)</source><translation>就绪（阶段 2 界面骨架 — 阶段 3/6 绑定设备与 Sidecar）</translation></message>
    <message><source>SWD / JTAG target programming powered by probe-rs sidecar &amp; Keil/IAR algorithms</source><translation>基于 probe-rs Sidecar 的 SWD / JTAG 烧写引擎（支持 Keil / IAR 算法导入）</translation></message>
    <message><source>Select a built-in target or import Keil .pack/.FLM or IAR flash loader.</source><translation>选择内置芯片型号，或导入 Keil .pack/.FLM、IAR Flash 算法文件。</translation></message>
    <message><source>Ready — connect CherryLink probe to start SWD/JTAG session.</source><translation>就绪 — 请先连接 CherryLink 调试器并点击连接目标。</translation></message>
    <message><source>CherryLink USB device disconnected</source><translation>CherryLink USB 设备已断开</translation></message>
    <message><source>USB probe removed; closed probe-rs session.</source><translation>检测到调试器拔出，已关闭 probe-rs 会话。</translation></message>
    <message><source>No matching MCU target found.</source><translation>未找到匹配的 MCU 目标型号。</translation></message>
    <message><source>%1 · %2 · Flash: 0x%3 (%4 KB) · RAM: %5 KB · Algo: %6</source><translation>%1 · %2 · Flash: 0x%3 (%4 KB) · RAM: %5 KB · 算法: %6</translation></message>
    <message><source>Device must be connected and in Idle state before entering DapMode.</source><translation>请先插入 CherryLink 并确保处于 Idle 状态后再连接目标。</translation></message>
    <message><source>Releasing Qt libusb handle -&gt; entering DapMode...</source><translation>正在释放 Qt libusb 句柄并切入 DapMode...</translation></message>
    <message><source>Switching CherryLink hardware into DapMode (releasing libusb handle)...</source><translation>正在切换下位机进入 DapMode（彻底释放 libusb 句柄）...</translation></message>
    <message><source>Connecting to target via probe-rs...</source><translation>正在通过 probe-rs 连接目标芯片...</translation></message>
    <message><source>Connected: %1 (%2) @ %3 kHz</source><translation>已连接目标: %1（%2）@ %3 kHz</translation></message>
    <message><source>Disconnecting target &amp; reclaiming USB handle...</source><translation>正在断开目标并由 Qt 回收 USB 句柄...</translation></message>
    <message><source>Disconnected (CN1 pins returned to Hi-Z)</source><translation>已断开连接（CN1 引脚已恢复高阻态）</translation></message>
    <message><source>Disconnected target; Qt reclaimed libusb handle.</source><translation>目标已断开；Qt 已重新接管 libusb 句柄。</translation></message>
    <message><source>Import Keil Flash Algorithm</source><translation>导入 Keil 烧写算法</translation></message>
    <message><source>Keil Pack / FLM (*.pack *.FLM *.flm);;All Files (*.*)</source><translation>Keil 算法包或 FLM (*.pack *.FLM *.flm);;所有文件 (*.*)</translation></message>
    <message><source>Importing Keil algorithm...</source><translation>正在解析导入 Keil 算法...</translation></message>
    <message><source>Imported %1 Keil target(s) successfully.</source><translation>成功导入 %1 个 Keil 目标型号与烧写算法。</translation></message>
    <message><source>Import IAR Flash Loader</source><translation>导入 IAR Flash 算法</translation></message>
    <message><source>IAR Board / Flash / ELF (*.board *.flash *.out);;All Files (*.*)</source><translation>IAR 算法文件 (*.board *.flash *.out);;所有文件 (*.*)</translation></message>
    <message><source>Importing IAR algorithm...</source><translation>正在解析导入 IAR 算法...</translation></message>
    <message><source>Imported %1 IAR loader entry(s).</source><translation>成功导入 %1 条 IAR Flash 算法索引。</translation></message>
    <message><source>Select Target Firmware</source><translation>选择目标固件文件</translation></message>
    <message><source>Firmware Files (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot *.elf *.axf *.out);;Intel HEX (*.hex *.ihex *.ihx);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;ELF / AXF (*.elf *.axf *.out);;Binary (*.bin);;All Files (*.*)</source><translation>固件镜像 (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot *.elf *.axf *.out);;Intel HEX (*.hex *.ihex *.ihx);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;ELF / AXF (*.elf *.axf *.out);;二进制文件 (*.bin);;所有文件 (*.*)</translation></message>
    <message><source>Selected firmware: %1</source><translation>已选择固件: %1</translation></message>
    <message><source>Confirm Full Erase</source><translation>确认全片擦除</translation></message>
    <message><source>Erase entire target Flash memory on %1?</source><translation>确认全片擦除 %1 的目标 Flash 存储区？</translation></message>
    <message><source>target</source><translation>目标芯片</translation></message>
    <message><source>Full chip erase completed.</source><translation>全片擦除已完成。</translation></message>
    <message><source>Invalid hex base address</source><translation>十六进制基地址格式无效</translation></message>
    <message><source>Erase length starting at 0x%1 (KB):</source><translation>从 0x%1 起擦除长度 (KB):</translation></message>
    <message><source>Erased %1 sector(s).</source><translation>已擦除 %1 个扇区。</translation></message>
    <message><source>Please select a firmware file first.</source><translation>请先选择固件文件。</translation></message>
    <message><source>Invalid base address</source><translation>基地址无效</translation></message>
    <message><source>Programming %1 @ 0x%2...</source><translation>正在烧写 %1 @ 0x%2...</translation></message>
    <message><source>Programming finished successfully.</source><translation>烧写成功完成。</translation></message>
    <message><source>Verify PASSED (%1 bytes).</source><translation>校验通过（共 %1 字节）。</translation></message>
    <message><source>Read length from 0x%1 (KB):</source><translation>从 0x%1 起读取长度 (KB):</translation></message>
    <message><source>Save Flash Dump</source><translation>保存读取镜像</translation></message>
    <message><source>Binary File (*.bin);;All Files (*.*)</source><translation>二进制文件 (*.bin);;所有文件 (*.*)</translation></message>
    <message><source>Saved %1 bytes to %2</source><translation>已读取 %1 字节并保存至 %2</translation></message>
    <message><source>Target reset &amp; running.</source><translation>目标已复位并运行。</translation></message>
    <message><source>Recent</source><translation>最近</translation></message>
    <message><source>Multi-FW</source><translation>多固件</translation></message>
    <message><source>(No recent files)</source><translation>(暂无最近文件)</translation></message>
    <message><source>File Missing</source><translation>文件不存在</translation></message>
    <message><source>File does not exist:
%1</source><translation>文件不存在:
%1</translation></message>
    <message><source>Clear Recent</source><translation>清空最近记录</translation></message>
    <message><source>Read Target Memory (Address &amp; Length)</source><translation>读取目标存储器（指定地址与长度）</translation></message>
    <message><source>Presets:</source><translation>快捷预设:</translation></message>
    <message><source>Main Flash</source><translation>主 Flash</translation></message>
    <message><source>RAM</source><translation>RAM</translation></message>
    <message><source>Start Address:</source><translation>起始地址:</translation></message>
    <message><source>Length:</source><translation>读取长度:</translation></message>
    <message><source>Bytes</source><translation>字节</translation></message>
    <message><source>Export to file after reading</source><translation>读取完成后导出到文件</translation></message>
    <message><source>Read Memory</source><translation>开始读取</translation></message>
    <message><source>Cancel</source><translation>取消</translation></message>
    <message><source>Invalid start address (use decimal or 0x hex).</source><translation>起始地址无效（请使用十进制或 0x 十六进制）。</translation></message>
    <message><source>Invalid length (must be &gt; 0).</source><translation>长度无效（必须大于 0）。</translation></message>
    <message><source>Read length must be between 1 byte and 16 MB.</source><translation>读取长度必须在 1 字节至 16 MB 之间。</translation></message>
    <message><source>Multi-Firmware Merge &amp; Program</source><translation>多固件合并与烧录</translation></message>
    <message><source>Add Files...</source><translation>添加文件...</translation></message>
    <message><source>Remove</source><translation>移除</translation></message>
    <message><source>Up</source><translation>上移</translation></message>
    <message><source>Down</source><translation>下移</translation></message>
    <message><source>Export Merged...</source><translation>导出合并镜像...</translation></message>
    <message><source>Use</source><translation>启用</translation></message>
    <message><source>File Name</source><translation>文件名</translation></message>
    <message><source>Format</source><translation>格式</translation></message>
    <message><source>Base Addr / Segments</source><translation>基地址 / 地址段</translation></message>
    <message><source>Size</source><translation>大小</translation></message>
    <message><source>Status</source><translation>状态</translation></message>
    <message><source>Load into Preview</source><translation>加载至预览区</translation></message>
    <message><source>Program Merged</source><translation>一键合并烧写</translation></message>
    <message><source>Close</source><translation>关闭</translation></message>
    <message><source>File not found</source><translation>文件不存在</translation></message>
    <message><source>Sidecar unavailable</source><translation>Sidecar 不可用</translation></message>
    <message><source>Parsing ELF...</source><translation>正在解析 ELF...</translation></message>
    <message><source>Failed to read parsed ELF preview</source><translation>读取 ELF 解析结果失败</translation></message>
    <message><source>OK (%1 seg)</source><translation>就绪 (%1 段)</translation></message>
    <message><source>Double-click to edit BIN base address (0x...)</source><translation>双击可编辑 BIN 基地址 (0x...)</translation></message>
    <message><source>Add and enable 2 or more firmware files (or a single file) to merge.</source><translation>请添加并启用要合并的固件文件（支持多文件或单文件）。</translation></message>
    <message><source>%1 enabled file(s) failed to load or are still parsing.</source><translation>有 %1 个已启用文件加载失败或仍在解析中。</translation></message>
    <message><source>Address overlap detected (%1 conflict(s)): %2 vs %3 @ %4..%5</source><translation>检测到地址重叠（%1 处冲突）: %2 与 %3 @ %4..%5</translation></message>
    <message><source>Ready: %1 file(s), %2 segment(s), %3 total — no address overlap.</source><translation>就绪: 共 %1 个文件、%2 个地址段、总计 %3 — 无地址重叠。</translation></message>
    <message><source>Add Firmware Files to Merge</source><translation>添加待合并固件文件</translation></message>
    <message><source>Firmware Files (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot *.elf *.axf *.out);;All Files (*.*)</source><translation>固件文件 (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot *.elf *.axf *.out);;所有文件 (*.*)</translation></message>
    <message><source>Invalid Address</source><translation>地址无效</translation></message>
    <message><source>Invalid BIN base address (expected 0x... or decimal).</source><translation>BIN 基地址无效（请输入 0x... 或十进制）。</translation></message>
    <message><source>Export Merged Firmware</source><translation>导出合并固件</translation></message>
    <message><source>Motorola S-Record (*.srec *.s19);;Intel HEX (*.hex);;All Files (*.*)</source><translation>Motorola S-Record (*.srec *.s19);;Intel HEX (*.hex);;所有文件 (*.*)</translation></message>
    <message><source>Export Failed</source><translation>导出失败</translation></message>
    <message><source>Export Complete</source><translation>导出完成</translation></message>
    <message><source>Merged firmware saved to:
%1</source><translation>合并后的固件已保存至:
%1</translation></message>
    <message><source>Merge Failed</source><translation>合并失败</translation></message>
</context>
<context>
    <name>CherryLink::DapSidecarClient</name>
    <message><source>dap-sidecar binary not found. Please build dap-sidecar with Cargo first.</source><translation>未找到 dap-sidecar 可执行文件，请先使用 Cargo 编译 dap-sidecar。</translation></message>
    <message><source>Failed to start dap-sidecar (%1): %2</source><translation>启动 dap-sidecar 失败（%1）: %2</translation></message>
    <message><source>Failed to write RPC request to dap-sidecar stdin</source><translation>向 dap-sidecar 标准输入发送 RPC 请求失败</translation></message>
    <message><source>dap-sidecar exited unexpectedly (code=%1)</source><translation>dap-sidecar 进程意外退出（退出码=%1）</translation></message>
</context>
<context>
    <name>CherryLink::FlashPage</name>
    <message><source>SPI Flash &amp; EEPROM Programmer</source><translation>SPI Flash / EEPROM 烧写</translation></message>
    <message><source>Hardware SPI2 (up to 18 MHz), software I2C (24xx) and Microwire (93xx)</source><translation>硬件 SPI2（最高 18 MHz）、软件 I2C（24xx）与 Microwire（93xx）</translation></message>
    <message><source>Chip &amp; Bus Configuration</source><translation>器件与总线配置</translation></message>
    <message><source>Bus Type:</source><translation>器件总线:</translation></message>
    <message><source>25/95 SPI Flash/EEPROM</source><translation>25/95 SPI Flash / EEPROM</translation></message>
    <message><source>24xx I2C EEPROM</source><translation>24xx I2C EEPROM</translation></message>
    <message><source>93xx Microwire EEPROM</source><translation>93xx Microwire EEPROM</translation></message>
    <message><source>Clock:</source><translation>时钟频率:</translation></message>
    <message><source>Chip Model:</source><translation>芯片型号:</translation></message>
    <message><source>Read JEDEC ID</source><translation>读取 JEDEC ID</translation></message>
    <message><source>I2C Warning: CN1 has no onboard pull-ups. Ensure external pull-up resistors and VREF are connected.</source><translation>I2C 硬件提示：CN1 引脚无板载上拉电阻，请确保目标板外部已接上拉电阻并连接 VREF。</translation></message>
    <message><source>Load File</source><translation>加载文件</translation></message>
    <message><source>Save File</source><translation>导出文件</translation></message>
    <message><source>Read</source><translation>读取</translation></message>
    <message><source>Erase</source><translation>擦除</translation></message>
    <message><source>Write</source><translation>写入</translation></message>
    <message><source>Verify</source><translation>校验</translation></message>
    <message><source>Blank Check</source><translation>查空</translation></message>
    <message><source>Speed: -- KB/s   |   Elapsed: 0.0 s</source><translation>传输速率: -- KB/s   |   耗时: 0.0 s</translation></message>
    <message><source>High-Performance Virtual-Scroll Hex Editor (32MB+ zero-delay view will be bound in Stage 5)</source><translation>高性能虚拟滚动十六进制编辑器（支持 32MB+ 零延迟映射，将于阶段 5 接入）</translation></message>
    <message><source>Probe I2C</source><translation>探测 I2C</translation></message>
    <message><source>Abort</source><translation>中止</translation></message>
    <message><source>Auto-Erase &amp; Verify</source><translation>自动擦除并校验</translation></message>
    <message><source>Addr e.g. 0x1000</source><translation>地址 如 0x1000</translation></message>
    <message><source>Go</source><translation>跳转</translation></message>
    <message><source>Search text / hex...</source><translation>搜索文本或 HEX...</translation></message>
    <message><source>HEX</source><translation>HEX</translation></message>
    <message><source>Find</source><translation>查找</translation></message>
    <message><source>Undo</source><translation>撤销</translation></message>
    <message><source>Redo</source><translation>重做</translation></message>
    <message><source>Fill 0xFF</source><translation>填充 0xFF</translation></message>
    <message><source>Probing...</source><translation>探测中...</translation></message>
    <message><source>Load Firmware / EEPROM Image</source><translation>加载固件或 EEPROM 镜像</translation></message>
    <message><source>Firmware &amp; Image Files (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot);;Binary (*.bin);;Intel HEX (*.hex *.ihex *.ihx);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;All Files (*.*)</source><translation>固件与镜像文件 (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot);;二进制文件 (*.bin);;Intel HEX (*.hex *.ihex *.ihx);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;所有文件 (*.*)</translation></message>
    <message><source>Load Failed</source><translation>加载失败</translation></message>
    <message><source>Loaded %1 (%2 bytes)</source><translation>已加载 %1（%2 字节）</translation></message>
    <message><source>Save Buffer to File</source><translation>保存缓冲区至文件</translation></message>
    <message><source>Binary File (*.bin);;Intel HEX (*.hex);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;Motorola S19 (*.s19);;All Files (*.*)</source><translation>二进制文件 (*.bin);;Intel HEX (*.hex);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;Motorola S19 (*.s19);;所有文件 (*.*)</translation></message>
    <message><source>Save Failed</source><translation>保存失败</translation></message>
    <message><source>Saved to %1</source><translation>已保存至 %1</translation></message>
    <message><source>Confirm Chip Erase</source><translation>确认全片擦除</translation></message>
    <message><source>Erase entire %1 (%2)? This cannot be undone.</source><translation>确认全片擦除 %1（%2）？此操作不可撤销。</translation></message>
    <message><source>Abort requested...</source><translation>正在请求中止...</translation></message>
    <message><source>Pattern not found</source><translation>未找到匹配内容</translation></message>
    <message><source>Speed: %1   |   Elapsed: %2 s</source><translation>传输速率: %1   |   耗时: %2 秒</translation></message>
    <message><source>Recent</source><translation>最近</translation></message>
    <message><source>(No recent files)</source><translation>(暂无最近文件)</translation></message>
    <message><source>File Missing</source><translation>文件不存在</translation></message>
    <message><source>File does not exist:
%1</source><translation>文件不存在:
%1</translation></message>
    <message><source>Clear Recent</source><translation>清空最近记录</translation></message>
</context>
<context>
    <name>CherryLink::HexEditorWidget</name>
    <message><source>No flash buffer loaded.</source><translation>当前未加载缓冲区。</translation></message>
    <message><source>Copy Hex</source><translation>复制 HEX</translation></message>
    <message><source>Copy ASCII</source><translation>复制 ASCII</translation></message>
    <message><source>Undo</source><translation>撤销</translation></message>
    <message><source>Redo</source><translation>重做</translation></message>
    <message><source>Go to Address...</source><translation>跳转到地址...</translation></message>
</context>
<context>
    <name>CherryLink::SerialPanel</name>
    <message><source>Serial Console</source><translation>串口工具</translation></message>
    <message><source>Dual-mode Printf log monitor &amp; VT100/ANSI interactive shell (up to 4.5 Mbps)</source><translation>双模式 Printf 日志监控与 VT100/ANSI 交互终端（最高支持 4.5 Mbps）</translation></message>
    <message><source>Port:</source><translation>端口:</translation></message>
    <message><source>Refresh</source><translation>刷新</translation></message>
    <message><source>Baud:</source><translation>波特率:</translation></message>
    <message><source>Format:</source><translation>格式:</translation></message>
    <message><source>Display Mode</source><translation>显示模式</translation></message>
    <message><source>VT100 Terminal</source><translation>终端模式</translation></message>
    <message><source>Pop Out Window</source><translation>弹出独立窗口</translation></message>
    <message><source>Dock to Main Window</source><translation>收回至主窗口</translation></message>
    <message><source>Open</source><translation>打开串口</translation></message>
    <message><source>Clear</source><translation>清屏</translation></message>
    <message><source>Printf Log / VT100 Terminal View (Implemented in Stage 4)</source><translation>Printf 环形日志视图 / VT100 交互终端（阶段 4 实现）</translation></message>
    <message><source>Enter text or hex bytes to send...</source><translation>输入要发送的文本或 HEX 字节...</translation></message>
    <message><source>HEX Send</source><translation>HEX 发送</translation></message>
    <message><source>Send</source><translation>发送</translation></message>
    <message><source>Close</source><translation>关闭</translation></message>
    <message><source>Save Log</source><translation>保存日志</translation></message>
    <message><source>Filter logs (live match)...</source><translation>实时过滤日志...</translation></message>
    <message><source>Timestamps</source><translation>显示时间戳</translation></message>
    <message><source>Auto-scroll</source><translation>自动滚动</translation></message>
    <message><source>Local Echo</source><translation>本地回显</translation></message>
    <message><source>Reset VT100</source><translation>复位终端</translation></message>
    <message><source>Interactive ANSI shell  |  Copy: Ctrl+Shift+C  Paste: Ctrl+Shift+V</source><translation>VT100 / ANSI 交互终端  |  复制: Ctrl+Shift+C  粘贴: Ctrl+Shift+V</translation></message>
    <message><source>Enter text or hex bytes to send (Up/Down for history)...</source><translation>输入文本或 HEX 字节发送（上下键浏览历史命令）...</translation></message>
    <message><source>Repeat</source><translation>定时发送</translation></message>
    <message><source>Reset Counters</source><translation>清零统计</translation></message>
    <message><source>Port closed</source><translation>串口已关闭</translation></message>
    <message><source>No serial port available</source><translation>当前无可用串口</translation></message>
    <message><source>Opening %1...</source><translation>正在打开 %1...</translation></message>
    <message><source>Connected to %1 (%2)</source><translation>已连接 %1（%2）</translation></message>
    <message><source>Open a serial port before sending data</source><translation>请先打开串口后再发送数据</translation></message>
    <message><source>Invalid HEX input: %1</source><translation>HEX 格式错误: %1</translation></message>
    <message><source>No log data to save</source><translation>当前没有可保存的日志数据</translation></message>
    <message><source>Save Serial Log</source><translation>保存串口日志</translation></message>
    <message><source>Log Files (*.log *.txt);;All Files (*.*)</source><translation>日志文件 (*.log *.txt);;所有文件 (*.*)</translation></message>
    <message><source>Saved log to %1</source><translation>日志已保存至 %1</translation></message>
    <message><source>Failed to save log: %1</source><translation>保存日志失败: %1</translation></message>
    <message><source>%1 / %2 lines</source><translation>%1 / %2 行</translation></message>
    <message><source>%1 lines</source><translation>共 %1 行</translation></message>
</context>
<context>
    <name>CherryLink::PrintfLogView</name>
    <message><source>Waiting for serial data...</source><translation>等待串口接收数据...</translation></message>
    <message><source>Copy</source><translation>复制</translation></message>
    <message><source>Select All</source><translation>全选</translation></message>
    <message><source>Clear</source><translation>清屏</translation></message>
</context>
<context>
    <name>CherryLink::Vt100TerminalWidget</name>
    <message><source>Copy</source><translation>复制</translation></message>
    <message><source>Paste</source><translation>粘贴</translation></message>
    <message><source>Clear Terminal</source><translation>清空终端</translation></message>
    <message><source>Reset VT100</source><translation>复位终端</translation></message>
</context>
<context>
    <name>CherryLink::SerialController::Worker</name>
    <message><source>No serial port selected.</source><translation>未选择串口。</translation></message>
    <message><source>Failed to open %1: %2</source><translation>打开 %1 失败: %2</translation></message>
    <message><source>Serial write failed: %1</source><translation>串口写入失败: %1</translation></message>
    <message><source>Serial device disconnected (%1).</source><translation>串口设备已断开（%1）。</translation></message>
</context>
<context>
    <name>CherryLink::UpgradePage</name>
    <message><source>Device Firmware Upgrade</source><translation>下位机固件升级</translation></message>
    <message><source>Check GitHub Releases and flash Application via WinUSB Bootloader</source><translation>检查 GitHub Releases 最新版本并通过自定义 WinUSB Bootloader 升级</translation></message>
    <message><source>Version Status</source><translation>版本对比状态</translation></message>
    <message><source>Current Firmware:</source><translation>当前固件版本:</translation></message>
    <message><source>Not Connected</source><translation>设备未连接</translation></message>
    <message><source>Latest Release:</source><translation>GitHub 最新版本:</translation></message>
    <message><source>Not Checked</source><translation>尚未检查</translation></message>
    <message><source>Check Updates</source><translation>检查更新</translation></message>
    <message><source>Download &amp; Upgrade</source><translation>在线一键升级</translation></message>
    <message><source>Local Firmware (.bin / .hex)</source><translation>本地固件升级（.bin / .hex）</translation></message>
    <message><source>Select local firmware (supports CherryLinkBootApp*.bin/.hex auto-extraction)...</source><translation>选择本地固件文件（支持 CherryLinkBootApp*.bin/.hex 自动剥离 Boot 区）...</translation></message>
    <message><source>Browse...</source><translation>浏览...</translation></message>
    <message><source>Start Local Upgrade</source><translation>开始本地升级</translation></message>
    <message><source>Safe Abort (Pre-Erase)</source><translation>安全退出 Boot (0x40)</translation></message>
    <message><source>Release Notes</source><translation>更新日志 (Release Notes)</translation></message>
    <message><source>Click 'Check Updates' to query SecondHandCoder/CherryLink on GitHub.</source><translation>点击“检查更新”从 GitHub (SecondHandCoder/CherryLink) 获取最新发布说明。</translation></message>
    <message><source>Device is in Bootloader recovery mode. Ready to flash or exit safely.</source><translation>设备当前处于 Bootloader 恢复模式，可直接烧写固件或点击安全退出。</translation></message>
    <message><source>Flashing page %1 / %2 (%3%)</source><translation>正在烧写第 %1 / %2 页（%3%）</translation></message>
    <message><source>Checking...</source><translation>正在检查...</translation></message>
    <message><source>Checking</source><translation>检查中</translation></message>
    <message><source>Check Failed</source><translation>检查失败</translation></message>
    <message><source>API Rate Limited</source><translation>API 限流</translation></message>
    <message><source>Offline / Error</source><translation>网络异常</translation></message>
    <message><source>GitHub check failed: %1</source><translation>GitHub 检查失败: %1</translation></message>
    <message><source>Downloading firmware... %1%</source><translation>正在下载固件... %1%</translation></message>
    <message><source>Download failed: %1</source><translation>下载失败: %1</translation></message>
    <message><source>Bootloader Mode</source><translation>Bootloader 模式</translation></message>
    <message><source>Unknown (Legacy, DAP %1)</source><translation>未知（旧版固件，DAP %1）</translation></message>
    <message><source>New Version Available</source><translation>发现新版本</translation></message>
    <message><source>Up to Date</source><translation>已是最新</translation></message>
    <message><source>BootApp Auto-Extracted</source><translation>已自动剥离 Boot 区</translation></message>
    <message><source>App Image</source><translation>独立 App 镜像</translation></message>
    <message><source>%1 · %2 · %3 KB (%4 pages) · HW CRC32: 0x%5</source><translation>%1 · %2 · %3 KB（%4 页）· 硬件 CRC32: 0x%5</translation></message>
    <message><source>No firmware selected.</source><translation>尚未选择本地固件。</translation></message>
    <message><source>Starting download: %1</source><translation>开始下载: %1</translation></message>
    <message><source>Select CherryLink Firmware</source><translation>选择 CherryLink 固件</translation></message>
    <message><source>Firmware Images (*.bin *.hex);;All Files (*.*)</source><translation>固件文件 (*.bin *.hex);;所有文件 (*.*)</translation></message>
    <message><source>Invalid Firmware File</source><translation>固件文件校验失败</translation></message>
</context>
<context>
    <name>CherryLink::SettingsPage</name>
    <message><source>Copied</source><translation>已复制</translation></message>
    <message><source>Copy Command</source><translation>一键复制命令</translation></message>
    <message><source>Application Settings</source><translation>系统设置</translation></message>
    <message><source>Configure appearance, language, layout, GitHub update mirror/proxy and Linux permissions</source><translation>配置软件外观主题、界面语言、布局、更新镜像/代理及 Linux 权限规则</translation></message>
    <message><source>Appearance &amp; Language</source><translation>外观与语言</translation></message>
    <message><source>Theme:</source><translation>界面主题:</translation></message>
    <message><source>Light</source><translation>浅色模式</translation></message>
    <message><source>Dark</source><translation>深色模式</translation></message>
    <message><source>Language:</source><translation>界面语言:</translation></message>
    <message><source>Serial View Mode:</source><translation>串口显示形态:</translation></message>
    <message><source>Standalone Page</source><translation>主窗口独立页</translation></message>
    <message><source>Floating Window</source><translation>独立浮窗</translation></message>
    <message><source>Firmware Update &amp; Network</source><translation>固件更新与网络代理</translation></message>
    <message><source>GitHub Repo:</source><translation>GitHub 仓库:</translation></message>
    <message><source>Mirror Prefix:</source><translation>下载镜像前缀:</translation></message>
    <message><source>Optional, e.g. https://ghproxy.net/</source><translation>可选，例如 https://ghproxy.net/</translation></message>
    <message><source>HTTP / SOCKS Proxy:</source><translation>HTTP / SOCKS 代理:</translation></message>
    <message><source>Optional, e.g. http://127.0.0.1:7890 or socks5://127.0.0.1:1080</source><translation>可选，例如 http://127.0.0.1:7890 或 socks5://127.0.0.1:1080</translation></message>
    <message><source>Save Network Settings</source><translation>保存网络设置</translation></message>
    <message><source>Linux USB &amp; Serial Permissions (udev)</source><translation>Linux USB 与串口权限配置 (udev)</translation></message>
    <message><source>If libusb fails with LIBUSB_ERROR_ACCESS on Linux, install packaging/linux/99-cherrylink.rules:</source><translation>若在 Linux 下打开 USB/串口出现权限不足（LIBUSB_ERROR_ACCESS），请安装 udev 规则：</translation></message>
</context>
<context>
    <name>CherryLink::TitleBar</name>
    <message><source>Pin: Hi-Z</source><translation>引脚: 高阻待机</translation></message>
    <message><source>CN1 physical pins are safely Hi-Z (high impedance). They switch automatically to SWD/JTAG or SPI/I2C during DAP or Flash operations and return to Hi-Z afterward.</source><translation>CN1 物理引脚当前处于安全高阻态（Hi-Z）。在“DAP 烧写”连接目标或“Flash / EEPROM”传输期间会自动切换至 SWD/JTAG 或 SPI/I2C，任务完成后恢复高阻态。</translation></message>
    <message><source>Pin: %1</source><translation>引脚: %1</translation></message>
    <message><source>CN1 pins are actively handed over to probe-rs sidecar in %1 debug mode.</source><translation>CN1 引脚当前已交由 probe-rs 引擎接管，工作在 %1 调试/烧写模式。</translation></message>
    <message><source>CN1 pins are actively multiplexed for %1 programmer transfer.</source><translation>CN1 引脚当前正在硬件复用为 %1 编程器总线传输。</translation></message>
    <message><source>Bootloader</source><translation>Bootloader 升级模式</translation></message>
    <message><source>Device is in WinUSB Bootloader mode waiting for firmware upgrade.</source><translation>设备当前处于 WinUSB Bootloader 升级模式，等待固件写入。</translation></message>
</context>
<context>
    <name>CherryLink::HexEditorWidget</name>
    <message><source>Fill Selection...</source><translation>填充选区...</translation></message>
    <message><source>No flash buffer loaded. Drop a file here to load.</source><translation>当前未加载缓冲区，可将文件拖入此处加载。</translation></message>
    <message><source>Drop file to load</source><translation>松开即可加载文件</translation></message>
</context>
<context>
    <name>CherryLink::FlashPage</name>
    <message><source>Edit Mode</source><translation>编辑模式</translation></message>
    <message><source>Fill Sel</source><translation>填充选区</translation></message>
    <message><source>Discard Edits</source><translation>撤销修改</translation></message>
    <message><source>Fill Selection</source><translation>填充选区</translation></message>
    <message><source>Enter fill byte (hex 00-FF) for 0x%1 .. 0x%2 (%3 bytes):</source><translation>请输入填充字节（十六进制 00-FF），范围 0x%1 .. 0x%2（共 %3 字节）:</translation></message>
    <message><source>Invalid Byte</source><translation>无效字节</translation></message>
    <message><source>Please enter a hex byte between 00 and FF.</source><translation>请输入 00 到 FF 之间的十六进制字节。</translation></message>
    <message><source>Discard Modifications</source><translation>撤销所有修改</translation></message>
    <message><source>Revert all %1 modified byte(s) back to original values?</source><translation>确定将全部 %1 处已修改字节恢复为原始数值吗？</translation></message>
    <message><source>Auto Identify (SFDP/JEDEC)</source><translation>自动识别 (SFDP/JEDEC)</translation></message>
    <message><source>Loaded %1 (%2 bytes) - Warning: exceeds selected chip (%3)</source><translation>已加载 %1（%2 字节）— 警告：超出当前选中芯片容量（%3）</translation></message>
    <message><source>Full Erase Before Write</source><translation>写入前全片擦除</translation></message>
    <message><source>Hardware SPI2 (up to 18 MHz) and software I2C (24xx)</source><translation>硬件 SPI2（最高 18 MHz）与软件 I2C（24xx）</translation></message>
    <message><source>Vendor:</source><translation>厂商:</translation></message>
    <message><source>All Vendors</source><translation>全部厂商</translation></message>
    <message><source>Filter model...</source><translation>筛选型号...</translation></message>
    <message><source>Full Chip</source><translation>全片范围</translation></message>
    <message><source>Start Addr:</source><translation>起始地址:</translation></message>
    <message><source>Length (B):</source><translation>读取/写入长度(B):</translation></message>
    <message><source>Read All</source><translation>全读</translation></message>
    <message><source>Write All</source><translation>全写</translation></message>
    <message><source>No valid chip selected.</source><translation>未选择有效芯片型号。</translation></message>
    <message><source>Invalid start address (use decimal or 0x hex).</source><translation>起始地址无效（支持十进制或 0x 十六进制）。</translation></message>
    <message><source>Invalid read/write length (must be &gt; 0).</source><translation>读写长度无效（必须大于 0）。</translation></message>
    <message><source>Range 0x%1 + %2 B exceeds %3 capacity (%4 B).</source><translation>读写范围 0x%1 + %2 B 超出 %3 容量（%4 B）。</translation></message>
    <message><source>Buffer is empty.</source><translation>当前数据缓冲区为空。</translation></message>
    <message><source>Current buffer size (%1 B) starting at 0x%2 cannot cover range 0x%3 (%4 B).</source><translation>当前缓冲区（起始 0x%2，长度 %1 B）无法覆盖目标范围 0x%3（%4 B）。</translation></message>
    <message><source>Invalid Range</source><translation>地址范围无效</translation></message>
    <message><source>EEPROM does not require pre-erase before writing. Fill all bytes of %1 (%2) with 0xFF?</source><translation>24xx/25xx EEPROM 支持直接字节/页改写，写入前无需全擦。是否向 %1（%2）全片写入 0xFF 进行清空？</translation></message>
    <message><source>Confirm Full Write</source><translation>确认全片写入</translation></message>
    <message><source>Current buffer was read starting from 0x%1 (%2 bytes). Write it from 0x0000?</source><translation>当前缓冲区是从偏移 0x%1 读取的片段（%2 字节），确定要从 0x0000 开始全片写入吗？</translation></message>
    <message><source>Checked: full chip erase (0xC7) before SPI Flash write. Unchecked: erase only the written range.</source><translation>勾选：SPI Flash 写入前执行整片擦除 (0xC7)；不勾选：写多少擦多少（按写入长度执行块/扇区局部擦除）。</translation></message>
    <message><source>Write disabled: buffer (%1 bytes) exceeds selected chip capacity (%2)</source><translation>禁止写入：当前数据长度（%1 字节）超过所选芯片容量（%2）</translation></message>
    <message><source>Warning: loaded buffer (%1 bytes) exceeds selected chip (%2) - write disabled</source><translation>警告：已加载数据（%1 字节）超出所选芯片容量（%2），已禁止写入</translation></message>
    <message><source>Write Blocked</source><translation>禁止写入</translation></message>
    <message><source>Loaded data (%1 bytes) exceeds %2 capacity (%3 bytes). Write is not allowed.</source><translation>已加载数据（%1 字节）超过 %2 的容量（%3 字节），禁止写入。</translation></message>
    <message><source>Status Reg / QE</source><translation>状态寄存器 / QE</translation></message>
    <message><source>Read/Write SPI Flash status registers (SR1/SR2/SR3) and toggle Quad Enable (QE) bit</source><translation>读取/修改 SPI Flash 状态寄存器 (SR1/SR2/SR3) 与 Quad 使能位 (QE)</translation></message>
    <message><source>SPI Flash Status Registers &amp; QE Bit</source><translation>SPI Flash 状态寄存器与 QE 使能位</translation></message>
    <message><source>Target: %1 (%2) — Reading live status registers...</source><translation>目标芯片: %1 (%2) — 正在读取实时状态寄存器...</translation></message>
    <message><source>QE (Quad Enable)</source><translation>QE (4 线 Quad 使能位)</translation></message>
    <message><source>Clear Write Protect (BP/CMP)</source><translation>一键清除写保护 (BP/CMP)</translation></message>
    <message><source>SR1 (0x05/0x01)</source><translation>SR1 (读0x05/写0x01)</translation></message>
    <message><source>SR2 (0x35/0x31)</source><translation>SR2 (读0x35/写0x31)</translation></message>
    <message><source>SR3 (0x15/0x11)</source><translation>SR3 (读0x15/写0x11)</translation></message>
    <message><source>Volatile write (0x50, lost on power cycle)</source><translation>易失写入 (0x50，掉电后失效；不勾则用 0x06 非易失写入)</translation></message>
    <message><source>Note: Avoid setting SRP1 or OTP lock bits (LB1..3) unless permanent protection is intended.</source><translation>注意：除非明确需要永久保护，否则切勿勾选或置位 SRP1 / LB1..3 (OTP 锁定位)。</translation></message>
    <message><source>Reading SR1/SR2/SR3...</source><translation>正在读取 SR1/SR2/SR3...</translation></message>
    <message><source>Write Selected</source><translation>写入勾选项</translation></message>
    <message><source>Close</source><translation>关闭</translation></message>
    <message><source>Invalid hex (00-FF)</source><translation>十六进制无效 (00-FF)</translation></message>
    <message><source>Not supported (0x35 -&gt; 0xFF)</source><translation>不支持 (0x35 返回 0xFF)</translation></message>
    <message><source>Not supported (0x15 -&gt; 0xFF)</source><translation>不支持 (0x15 返回 0xFF)</translation></message>
    <message><source>N/A (QER=%1)</source><translation>不支持 (QER=%1)</translation></message>
    <message><source>SR1.bit6 (S6), QER=%1</source><translation>SR1.bit6 (S6), QER=%1</translation></message>
    <message><source>SR2.bit1 (S9), QER=%1</source><translation>SR2.bit1 (S9), QER=%1</translation></message>
    <message><source>JEDEC: 0x%1  |  QE Location: %2  |  Write Protect: %3</source><translation>JEDEC: 0x%1  |  QE 位置: %2  |  块写保护: %3</translation></message>
    <message><source>Active</source><translation>已开启</translation></message>
    <message><source>None</source><translation>未开启</translation></message>
    <message><source>No Register Selected</source><translation>未勾选要写入的寄存器</translation></message>
    <message><source>Check at least one register (SR1/SR2/SR3) or toggle QE first.</source><translation>请先勾选至少一个寄存器 (SR1/SR2/SR3)，或切换 QE 开关。</translation></message>
    <message><source>Invalid Value</source><translation>数值无效</translation></message>
    <message><source>Please enter valid hex values between 0x00 and 0xFF.</source><translation>请输入 0x00 ~ 0xFF 范围内的有效十六进制数值。</translation></message>
    <message><source>Confirm Lock Bits</source><translation>确认写入锁定位</translation></message>
    <message><source>SR2 bits SRP1/LB1..3 (0x%1) may permanently OTP-lock security or status registers. Continue?</source><translation>SR2 中的 SRP1/LB1..3 位 (0x%1) 可能会永久 OTP 锁死安全区或状态寄存器，确定继续写入吗？</translation></message>
    <message><source>Writing selected status register(s)...</source><translation>正在写入所选状态寄存器...</translation></message>
    <message><source>Read OK: SR1=0x%1, SR2=%2, SR3=%3, QE=%4</source><translation>读取成功: SR1=0x%1, SR2=%2, SR3=%3, QE=%4</translation></message>
    <message><source>Write OK (%1): SR1=0x%2, SR2=%3, SR3=%4, QE=%5</source><translation>写入成功（%1）: SR1=0x%2, SR2=%3, SR3=%4, QE=%5</translation></message>
    <message><source>volatile 0x50</source><translation>易失 0x50</translation></message>
    <message><source>non-volatile 0x06</source><translation>非易失 0x06</translation></message>
    <message><source>N/A</source><translation>不支持</translation></message>
    <message><source>Status registers (SR1/SR2/SR3) &amp; QE are only supported on 25/SPI Flash</source><translation>状态寄存器 (SR1/SR2/SR3) 与 QE 仅支持 25/SPI Flash</translation></message>
    <message><source>Bus Debug</source><translation>总线调试台</translation></message>
    <message><source>Open raw SPI / I2C bus debug console (manual TX/RX, CS/RESET pins, I2C scan)</source><translation>打开通用 SPI / I2C 自由收发调试台（手动控制 CS/RESET、扫总线、存预设模板）</translation></message>
    <message><source>UID / Security</source><translation>UID / 安全区</translation></message>
    <message><source>Read 64-bit Unique ID (0x4B) and read/erase/program Security Registers #1..#3 (OTP)</source><translation>读取 64-bit UID (0x4B) 及读写擦 Security Registers #1..#3 (OTP 安全寄存器)</translation></message>
    <message><source>Scan I2C Bus</source><translation>扫描 I2C 总线</translation></message>
    <message><source>I2C Addr:</source><translation>I2C 地址:</translation></message>
    <message><source>Diff</source><translation>差异对比</translation></message>
    <message><source>Compare current buffer against a file or last chip readout</source><translation>对比当前缓冲区与外部文件或最近一次芯片回读数据</translation></message>
    <message><source>Unaligned Sector Write</source><translation>非扇区对齐写入确认</translation></message>
    <message><source>Start address 0x%1 is not aligned to %2-byte sector boundary (sector starts at 0x%3). Erasing the sector will reset bytes 0x%3..0x%4 to 0xFF. Continue?</source><translation>起始地址 0x%1 未对齐 %2 字节扇区边界（扇区起始 0x%3）。擦除该扇区会把 0x%3..0x%4 复位为 0xFF，确认继续吗？</translation></message>
    <message><source>Generic SPI / I2C Bus Debug Console</source><translation>通用 SPI / I2C 自由收发调试台</translation></message>
    <message><source>Bus:</source><translation>总线:</translation></message>
    <message><source>Release Bus (Hi-Z)</source><translation>释放总线 (高阻 Hi-Z)</translation></message>
    <message><source>Keep CS Low After Transfer</source><translation>传输后保持 CS 为低</translation></message>
    <message><source>RESET Low</source><translation>拉低 RESET</translation></message>
    <message><source>RESET High</source><translation>释放 RESET (高阻)</translation></message>
    <message><source>CS Low</source><translation>拉低 CS#</translation></message>
    <message><source>CS High</source><translation>拉高 CS#</translation></message>
    <message><source>7-bit Addr (hex):</source><translation>7 位从机地址(Hex):</translation></message>
    <message><source>Scan I2C Bus (0x08..0x77)</source><translation>扫描 I2C 总线 (0x08..0x77)</translation></message>
    <message><source>Preset:</source><translation>常用模板:</translation></message>
    <message><source>Save Preset...</source><translation>存为模板...</translation></message>
    <message><source>Delete Preset</source><translation>删除模板</translation></message>
    <message><source>TX Hex:</source><translation>发送 Hex:</translation></message>
    <message><source>e.g. 9F or 03 00 00 00 (empty allowed for I2C read)</source><translation>例如 9F 或 03 00 00 00（纯 I2C 读取可留空）</translation></message>
    <message><source>RX Bytes:</source><translation>读取字节数:</translation></message>
    <message><source>Transfer</source><translation>发送 / 读取</translation></message>
    <message><source>Ready (CN1 switches automatically on first transfer).</source><translation>就绪（首次发送时将自动切换 CN1 引脚为对应总线模式）。</translation></message>
    <message><source>Clear Log</source><translation>清空日志</translation></message>
    <message><source>Invalid Hex</source><translation>十六进制格式无效</translation></message>
    <message><source>Empty Transfer</source><translation>空传输</translation></message>
    <message><source>Enter TX bytes or set RX Bytes &gt; 0.</source><translation>请输入发送字节或将读取字节数设为大于 0。</translation></message>
    <message><source>Invalid I2C Address</source><translation>I2C 地址无效</translation></message>
    <message><source>Enter a valid 7-bit I2C hex address (0x03..0x77).</source><translation>请输入有效的 7 位十六进制 I2C 地址（0x03..0x77）。</translation></message>
    <message><source>Save Bus Debug Preset</source><translation>保存总线调试模板</translation></message>
    <message><source>Preset Name:</source><translation>模板名称:</translation></message>
    <message><source>Built-in Preset</source><translation>内置模板不可删除</translation></message>
    <message><source>Only custom saved presets can be deleted.</source><translation>仅支持删除用户自定义保存的模板。</translation></message>
    <message><source>Bus released (CN1 Hi-Z).</source><translation>总线已释放（CN1 已恢复高阻态 Hi-Z）。</translation></message>
    <message><source>-- Select Preset --</source><translation>-- 选择模板 --</translation></message>
    <message><source>SPI: Read JEDEC ID (9F)</source><translation>SPI: 读 JEDEC ID (9F)</translation></message>
    <message><source>SPI: Read SR1 (05)</source><translation>SPI: 读状态寄存器 SR1 (05)</translation></message>
    <message><source>SPI: Read SFDP Header (5A)</source><translation>SPI: 读 SFDP 头 (5A)</translation></message>
    <message><source>SPI: Read 64-bit UID (4B)</source><translation>SPI: 读 64-bit UID (4B)</translation></message>
    <message><source>I2C: AT24C02 Read 16B @ 0x00</source><translation>I2C: AT24C02 读 16B @ 0x00</translation></message>
    <message><source>I2C: AT24C64 Read 16B @ 0x0000</source><translation>I2C: AT24C64 读 16B @ 0x0000</translation></message>
    <message><source>TX hex string must have an even number of hex digits.</source><translation>发送 Hex 字符必须为偶数位十六进制。</translation></message>
    <message><source>TX hex string contains non-hex characters.</source><translation>发送文本包含非十六进制字符。</translation></message>
    <message><source>TX payload exceeds 496-byte firmware packet limit.</source><translation>发送数据长度超过下位机单包 496 字节上限。</translation></message>
    <message><source>Buffer / Chip Data Diff</source><translation>缓冲区与文件 / 芯片数据差异对比</translation></message>
    <message><source>Load Compare File...</source><translation>加载对比文件...</translation></message>
    <message><source>Use Last Chip Readout</source><translation>使用上次芯片回读</translation></message>
    <message><source>Jump to Selected Offset</source><translation>跳转到选中偏移</translation></message>
    <message><source>Select a compare file or use last chip readout.</source><translation>请选择对比文件或使用最近一次芯片回读数据。</translation></message>
    <message><source>Offset</source><translation>偏移地址</translation></message>
    <message><source>Buffer A</source><translation>当前缓冲区 A</translation></message>
    <message><source>Compare B</source><translation>对比源 B</translation></message>
    <message><source>Load Compare File</source><translation>加载对比文件</translation></message>
    <message><source>Last Chip Readout</source><translation>上次芯片回读</translation></message>
    <message><source>Buffer A: %1 B (CRC 0x%2)  |  %3: %4 B (CRC 0x%5)  |  Diff: %6 byte(s)%7</source><translation>缓冲区 A: %1 B (CRC 0x%2)  |  %3: %4 B (CRC 0x%5)  |  差异: %6 字节%7</translation></message>
    <message><source> (showing first %1)</source><translation>（仅展示前 %1 处）</translation></message>
    <message><source>SPI Flash UID &amp; Security Registers (OTP)</source><translation>SPI Flash 唯一 ID (UID) 与安全寄存器 (OTP)</translation></message>
    <message><source>Target: %1 (%2) — 64-bit UID (0x4B) &amp; Security Registers #1..#3 (0x48)</source><translation>目标芯片: %1 (%2) — 64-bit UID (0x4B) 与安全寄存器 #1..#3 (0x48)</translation></message>
    <message><source>Unique ID (0x4B):</source><translation>唯一 ID (0x4B):</translation></message>
    <message><source>Copy UID</source><translation>复制 UID</translation></message>
    <message><source>Register:</source><translation>安全寄存器:</translation></message>
    <message><source>Load .bin...</source><translation>加载 .bin...</translation></message>
    <message><source>Save .bin...</source><translation>导出 .bin...</translation></message>
    <message><source>256-byte hex payload (up to 256 bytes)...</source><translation>256 字节十六进制内容（最多 256 字节）...</translation></message>
    <message><source>Warning: Security Registers become permanently read-only once LB1..LB3 are locked in SR2.</source><translation>警告：一旦在 SR2 中将 LB1..LB3 置位锁死，对应安全寄存器将永久只读无法修改。</translation></message>
    <message><source>Reading UID &amp; Security Registers...</source><translation>正在读取 UID 与安全寄存器...</translation></message>
    <message><source>Erase Reg (0x44)</source><translation>擦除该区 (0x44)</translation></message>
    <message><source>Program Reg (0x42)</source><translation>写入该区 (0x42)</translation></message>
    <message><source>Load Security Register Data</source><translation>加载安全寄存器数据</translation></message>
    <message><source>Save Security Register Data</source><translation>保存安全寄存器数据</translation></message>
    <message><source>Binary File (*.bin);;All Files (*.*)</source><translation>二进制文件 (*.bin);;所有文件 (*.*)</translation></message>
    <message><source>Read UID &amp; Security Registers #1..#3 OK.</source><translation>UID 与安全寄存器 #1..#3 读取成功。</translation></message>
    <message><source>Re-reading Security Registers...</source><translation>正在回读确认安全寄存器...</translation></message>
    <message><source>Confirm Erase Security Register</source><translation>确认擦除安全寄存器</translation></message>
    <message><source>Erase Security Register #%1 (0x%2)? This cannot be undone if OTP is not locked.</source><translation>确认擦除安全寄存器 #%1 (0x%2) 吗？未锁定时此操作会清空该区内容，不可撤销。</translation></message>
    <message><source>Erasing Security Register...</source><translation>正在擦除安全寄存器...</translation></message>
    <message><source>Enter 1..256 hex bytes before programming.</source><translation>请先输入 1..256 个字节的十六进制内容后再写入。</translation></message>
    <message><source>Confirm Program Security Register</source><translation>确认编程安全寄存器</translation></message>
    <message><source>Program %1 byte(s) into Security Register #%2? Remember to erase (0x44) first if non-0xFF.</source><translation>确认向安全寄存器 #%2 写入 %1 字节吗？若原内容非全 0xFF，请先执行擦除 (0x44)。</translation></message>
    <message><source>Programming Security Register...</source><translation>正在编程写入安全寄存器...</translation></message>
    <message><source>Hex text must contain an even number of digits.</source><translation>十六进制文本位数必须为偶数。</translation></message>
    <message><source>Hex text contains invalid characters.</source><translation>十六进制文本包含非法字符。</translation></message>
    <message><source>Security register payload cannot exceed 256 bytes.</source><translation>安全寄存器单次写入不能超过 256 字节。</translation></message>
    <message><source>UID &amp; Security Registers are only supported on 25/SPI Flash</source><translation>UID 与安全寄存器功能仅支持 25/SPI Flash</translation></message>
</context>
<context>
    <name>CherryLink::DapPage</name>
    <message><source>SWD / JTAG target programming powered by probe-rs sidecar &amp; Keil/IAR/J-Flash algorithms</source><translation>基于 probe-rs Sidecar 的 SWD / JTAG 烧写引擎（支持 Keil / IAR / J-Flash 算法导入）</translation></message>
    <message><source>Import J-Flash</source><translation>导入 J-Flash 包</translation></message>
    <message><source>Select a built-in target or import Keil .pack/.FLM, IAR or J-Flash loader packs.</source><translation>选择内置芯片型号，或导入 Keil .pack/.FLM、IAR 及 J-Flash 算法包。</translation></message>
    <message><source>Import J-Flash / J-Link Pack</source><translation>导入 J-Flash / J-Link 算法包</translation></message>
    <message><source>J-Flash / J-Link Pack (JLinkDevices.xml *.xml *.zip *.FLM *.flm *.elf *.jflash);;All Files (*.*)</source><translation>J-Flash / J-Link 算法包 (JLinkDevices.xml *.xml *.zip *.FLM *.flm *.elf *.jflash);;所有文件 (*.*)</translation></message>
    <message><source>Importing J-Flash loader pack...</source><translation>正在解析导入 J-Flash 算法包...</translation></message>
    <message><source>Imported %1 J-Flash target(s) successfully.</source><translation>成功导入 %1 个 J-Flash 目标型号与算法。</translation></message>
    <message><source>Full Chip Erase</source><translation>整片擦除</translation></message>
    <message><source>Read</source><translation>读取</translation></message>
    <message><source>Binary File (*.bin);;Intel HEX (*.hex);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;Motorola S19 (*.s19);;All Files (*.*)</source><translation>二进制文件 (*.bin);;Intel HEX (*.hex);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;Motorola S19 (*.s19);;所有文件 (*.*)</translation></message>
    <message><source>Save Failed</source><translation>保存失败</translation></message>
    <message><source>Program Erase:</source><translation>写入擦除:</translation></message>
    <message><source>Loaded File Data</source><translation>导入文件数据</translation></message>
    <message><source>No file loaded</source><translation>未导入文件</translation></message>
    <message><source>Chip Readout Data</source><translation>芯片读取数据</translation></message>
    <message><source>No chip readout</source><translation>尚未读取芯片</translation></message>
    <message><source>Save Readout</source><translation>保存读取数据</translation></message>
    <message><source>%1 · 0x%2 · %3 · %4 seg(s)</source><translation>%1 · 0x%2 · %3 · %4 段</translation></message>
    <message><source>%1 · 0x%2 · %3</source><translation>%1 · 0x%2 · %3</translation></message>
    <message><source>Programming %1 @ 0x%2 (%3)...</source><translation>正在烧写 %1 @ 0x%2（%3）...</translation></message>
    <message><source>Verify OK</source><translation>校验通过</translation></message>
    <message><source>Verify Mismatch</source><translation>校验不一致</translation></message>
    <message><source>Verify PASSED (%1 firmware bytes vs %2 chip bytes).</source><translation>校验通过（比对固件 %1 字节 / 整片读取 %2 字节）。</translation></message>
    <message><source>Read %1 bytes from 0x%2 into Chip Readout window.</source><translation>已从 0x%2 读取 %1 字节到芯片数据窗口。</translation></message>
    <message><source>Save Chip Readout</source><translation>保存芯片读取数据</translation></message>
</context>
<context>
    <name>CherryLink::SerialPanel</name>
    <message><source>Show TX</source><translation>显示发送</translation></message>
    <message><source>Pause RX</source><translation>暂停接收</translation></message>
    <message><source>Resume RX</source><translation>恢复接收</translation></message>
    <message><source>RX paused (display frozen)</source><translation>已暂停接收（界面冻结）</translation></message>
    <message><source>RX paused (%1 buffered)</source><translation>已暂停接收（已缓存 %1）</translation></message>
    <message><source>RX resumed</source><translation>已恢复接收</translation></message>
    <message><source>Clear History</source><translation>清空历史</translation></message>
    <message><source>Clear Command History</source><translation>清空发送历史</translation></message>
    <message><source>Clear TX command history (%1)</source><translation>清空发送历史指令 (%1 条)</translation></message>
    <message><source>Cleared TX command history</source><translation>已清空发送历史指令</translation></message>
    <message><source>Stop Send</source><translation>停止发送</translation></message>
    <message><source>Timed send running (%1 ms)</source><translation>定时发送运行中（%1 ms）</translation></message>
    <message><source>Timed send stopped</source><translation>已停止定时发送</translation></message>
    <message><source>Waveform Plotter</source><translation>波形绘图</translation></message>
    <message><source>Quick Cmds</source><translation>快捷指令</translation></message>
    <message><source>Auto Reconnect</source><translation>自动重连</translation></message>
    <message><source>Cancel Reconnect</source><translation>取消重连</translation></message>
    <message><source>Waiting for %1 to reconnect...</source><translation>等待 %1 重新连接...</translation></message>
    <message><source>Reconnecting %1...</source><translation>正在重连 %1...</translation></message>
    <message><source>Send File</source><translation>发送文件</translation></message>
    <message><source>Open a serial port before starting file transfer.</source><translation>开始文件传输前请先打开串口。</translation></message>
    <message><source>Export Waveform CSV</source><translation>导出波形 CSV</translation></message>
    <message><source>CSV Files (*.csv);;All Files (*.*)</source><translation>CSV 文件 (*.csv);;所有文件 (*.*)</translation></message>
    <message><source>Exported waveform CSV to %1</source><translation>已导出波形 CSV 至 %1</translation></message>
    <message><source>Failed to export CSV: %1</source><translation>导出 CSV 失败: %1</translation></message>
    <message><source>Protocol:</source><translation>协议:</translation></message>
    <message><source>Window:</source><translation>窗口:</translation></message>
    <message><source>Auto Y</source><translation>自动 Y 轴</translation></message>
    <message><source>Export CSV</source><translation>导出 CSV</translation></message>
    <message><source>Quick Commands</source><translation>快捷指令</translation></message>
    <message><source>Name</source><translation>名称</translation></message>
    <message><source>Payload</source><translation>发送内容</translation></message>
    <message><source>Act</source><translation>操作</translation></message>
    <message><source>Command name...</source><translation>指令名称...</translation></message>
    <message><source>Text or hex bytes...</source><translation>文本或 HEX 字节...</translation></message>
    <message><source>Add / Save</source><translation>添加 / 保存</translation></message>
    <message><source>Delete</source><translation>删除</translation></message>
    <message><source>No CRC</source><translation>无校验</translation></message>
    <message><source>CRC16-Modbus LE</source><translation>CRC16-Modbus 低字节在前</translation></message>
    <message><source>CRC16-Modbus BE</source><translation>CRC16-Modbus 高字节在前</translation></message>
    <message><source>Sum8</source><translation>Sum8 累加和</translation></message>
    <message><source>XOR8</source><translation>XOR8 异或校验</translation></message>
    <message><source>Quick command payload is empty.</source><translation>快捷指令发送内容为空。</translation></message>
    <message><source>No waveform samples to export.</source><translation>当前没有可导出的波形采样数据。</translation></message>
    <message><source>Waiting for waveform data (FireWater: e.g. ch:1.2,3.4\n)...</source><translation>等待波形数据（FireWater 格式，例如: ch:1.2,3.4\n）...</translation></message>
    <message><source>Waiting for waveform data (JustFloat: N floats + 00 00 80 7F tail)...</source><translation>等待波形数据（JustFloat 格式: N 个 float + 00 00 80 7F 帧尾）...</translation></message>
    <message><source>Serial File Transfer (XMODEM / YMODEM)</source><translation>串口文件传输 (XMODEM / YMODEM)</translation></message>
    <message><source>File:</source><translation>文件:</translation></message>
    <message><source>Select firmware or data file to send...</source><translation>选择要发送的固件或数据文件...</translation></message>
    <message><source>Browse...</source><translation>浏览...</translation></message>
    <message><source>Block: 0 / 0   |   Retries: 0</source><translation>数据块: 0 / 0   |   重试: 0</translation></message>
    <message><source>Put target receiver in XMODEM/YMODEM receive mode, then click Start.</source><translation>请先让下位机进入 XMODEM/YMODEM 接收模式，再点击开始传输。</translation></message>
    <message><source>Start Transfer</source><translation>开始传输</translation></message>
    <message><source>Cancel</source><translation>取消</translation></message>
    <message><source>Select File to Send</source><translation>选择要发送的文件</translation></message>
    <message><source>Binary &amp; Firmware Files (*.bin *.hex *.s19 *.img *.txt);;All Files (*.*)</source><translation>二进制与固件文件 (*.bin *.hex *.s19 *.img *.txt);;所有文件 (*.*)</translation></message>
    <message><source>Port Closed</source><translation>串口未打开</translation></message>
    <message><source>File Error</source><translation>文件错误</translation></message>
    <message><source>Cannot open selected file.</source><translation>无法打开所选文件。</translation></message>
    <message><source>Selected file is empty.</source><translation>所选文件为空。</translation></message>
    <message><source>Waiting for receiver handshake ('C' / NAK)...</source><translation>等待接收端握手字符 ('C' / NAK)...</translation></message>
    <message><source>Transfer cancelled.</source><translation>传输已取消。</translation></message>
    <message><source>Serial port closed during transfer.</source><translation>传输过程中串口已关闭。</translation></message>
    <message><source>Block: %1 / %2   |   Retries: %3</source><translation>数据块: %1 / %2   |   重试: %3</translation></message>
    <message><source>Transfer aborted by remote receiver (CAN).</source><translation>接收端中止了传输 (CAN)。</translation></message>
    <message><source>Sending YMODEM header (%1)...</source><translation>正在发送 YMODEM 文件头 (%1)...</translation></message>
    <message><source>Sending blocks...</source><translation>正在发送数据块...</translation></message>
    <message><source>Receiver rejected YMODEM header after max retries.</source><translation>达到最大重试次数后接收端仍拒绝 YMODEM 文件头。</translation></message>
    <message><source>Sending EOT...</source><translation>正在发送结束标志 EOT...</translation></message>
    <message><source>Max retries exceeded on block %1.</source><translation>第 %1 块重试次数超过上限。</translation></message>
    <message><source>Sent %1 (%2 bytes) successfully.</source><translation>成功发送 %1（%2 字节）。</translation></message>
    <message><source>Receiver did not ACK EOT.</source><translation>接收端未确认 EOT 结束标志。</translation></message>
    <message><source>Sent %1 (%2 bytes) via YMODEM successfully.</source><translation>已通过 YMODEM 成功发送 %1（%2 字节）。</translation></message>
    <message><source>Timed out waiting for receiver handshake.</source><translation>等待接收端握手超时。</translation></message>
    <message><source>Waiting for receiver handshake ('C' / NAK)... (%1/%2 s)</source><translation>等待接收端握手 ('C' / NAK)... (%1/%2 秒)</translation></message>
    <message><source>Transfer timed out after max retries.</source><translation>达到最大重试次数，传输超时。</translation></message>
</context>
<context>
    <name>CherryLink::UpgradePage</name>
    <message><source>Update Center</source><translation>升级中心</translation></message>
    <message><source>Firmware Upgrade</source><translation>固件升级</translation></message>
    <message><source>Check GitHub Releases for hardware firmware (WinUSB Bootloader) and desktop self-updates</source><translation>检查 GitHub Releases 获取下位机固件（WinUSB Bootloader）及上位机软件自更新</translation></message>
    <message><source>Hardware Firmware</source><translation>下位机固件</translation></message>
    <message><source>Desktop Software</source><translation>上位机软件</translation></message>
    <message><source>Desktop Version Status</source><translation>上位机版本状态</translation></message>
    <message><source>Current Version:</source><translation>当前版本:</translation></message>
    <message><source>Check App Updates</source><translation>检查软件更新</translation></message>
    <message><source>Download &amp; Incremental Update</source><translation>下载并增量更新</translation></message>
    <message><source>Cancel Download</source><translation>取消下载</translation></message>
    <message><source>Open Release Page</source><translation>打开发布页面</translation></message>
    <message><source>Incremental self-update downloads the latest executable/package from %1, keeps existing Qt6/libusb DLLs, dap-sidecar, databases and translations, backs up the old binary, replaces it after exit, and automatically relaunches.</source><translation>增量自更新将从 %1 下载最新主程序或更新包，保留现有 Qt6/libusb 运行库、dap-sidecar、芯片库及翻译文件，退出后自动备份并替换主程序再重启。</translation></message>
    <message><source>Download &amp; Update Progress</source><translation>下载与更新进度</translation></message>
    <message><source>Desktop Release Notes</source><translation>上位机更新日志</translation></message>
    <message><source>Click 'Check App Updates' to inspect release notes and downloadable builds on GitHub.</source><translation>点击“检查软件更新”查看 GitHub 发布日志与可下载安装包。</translation></message>
    <message><source>Ready package: %1 (%2 MB)</source><translation>已就绪更新包: %1 (%2 MB)</translation></message>
    <message><source>Release found (%1), no matching asset for this OS.</source><translation>已获取版本 (%1)，但未匹配到当前系统架构的安装包。</translation></message>
    <message><source>%1 (No matching package for this OS)</source><translation>%1（未找到适配当前系统的安装包）</translation></message>
    <message><source>No Compatible Asset</source><translation>无适配系统安装包</translation></message>
    <message><source>Downloading package... %1% (%2 / %3 MB)</source><translation>正在下载更新包... %1% (%2 / %3 MB)</translation></message>
    <message><source>Desktop Update</source><translation>上位机更新</translation></message>
    <message><source>Apply Incremental Update</source><translation>执行增量更新</translation></message>
    <message><source>Downloaded %1 (%2 MB).

Close CherryLink Desktop now, incrementally replace the application executable (preserving runtime libraries &amp; databases), and relaunch?</source><translation>已下载 %1 (%2 MB)。

是否立即关闭 CherryLink Desktop，增量替换主程序（保留运行库与芯片数据库）并自动重启？</translation></message>
    <message><source>Download verified (%1). Cancelled launch by user.</source><translation>更新包校验通过 (%1)，用户已取消立即安装。</translation></message>
    <message><source>Launching updater and restarting...</source><translation>正在启动增量更新器并重启软件...</translation></message>
    <message><source>Download cancelled.</source><translation>下载已取消。</translation></message>
    <message><source>Idle.</source><translation>就绪。</translation></message>
</context>
<context>
    <name>CherryLink::SettingsPage</name>
    <message><source>Configure appearance, language, layout, GitHub update mirror/proxy and USB drivers</source><translation>配置软件外观主题、界面语言、布局、更新镜像/代理及 USB 驱动</translation></message>
    <message><source>Update Repositories &amp; Network</source><translation>更新仓库与网络代理</translation></message>
    <message><source>Firmware Repo:</source><translation>下位机仓库:</translation></message>
    <message><source>Desktop Repo:</source><translation>上位机仓库:</translation></message>
    <message><source>Windows Driver Compatibility (WinUSB &amp; USB-CDC)</source><translation>Windows 驱动兼容与安装（WinUSB &amp; USB-CDC）</translation></message>
    <message><source>Detected OS: %1 (Windows 7 driver installation required)</source><translation>检测到系统: %1（Windows 7 需安装驱动）</translation></message>
    <message><source>Windows 7 does not natively process MS OS 2.0 descriptors or bind usbser.sys automatically. Click below to elevate and install both WinUSB (CMSIS-DAP v2 / Bootloader) and USB-CDC serial INF drivers.</source><translation>Windows 7 无法原生识别 MS OS 2.0 描述符或自动绑定 usbser.sys。请点击下方按钮以管理员权限一键安装 WinUSB（CMSIS-DAP v2 / Bootloader）与 USB-CDC 串口 INF 驱动。</translation></message>
    <message><source>One-Click Install Win7 Drivers (Admin)</source><translation>一键安装 Win7 驱动（管理员）</translation></message>
    <message><source>Detected OS: %1 (Native MS OS 2.0 + USB-CDC supported)</source><translation>检测到系统: %1（已原生支持 MS OS 2.0 + USB-CDC 免驱）</translation></message>
    <message><source>Windows 10/11 natively binds WinUSB (MS OS 2.0 WCID) and usbser.sys automatically; do NOT install Windows 7 INF drivers on this OS.</source><translation>Windows 10/11 已原生内置 MS OS 2.0（WCID）WinUSB 与 usbser.sys 免驱支持，请勿在 Win10/11 上安装 Win7 INF 驱动。</translation></message>
    <message><source>Install Win7 Driver Package (Admin)</source><translation>手动安装 Win7 兼容驱动包（管理员）</translation></message>
    <message><source>Open Driver Folder</source><translation>打开驱动目录</translation></message>
    <message><source>Bundled drivers ready: %1</source><translation>内置驱动包就绪: %1</translation></message>
    <message><source>Bundled driver folder not found.</source><translation>未找到内置驱动目录。</translation></message>
    <message><source>Windows Driver Installer</source><translation>Windows 驱动安装器</translation></message>
    <message><source>Bundled Win7 INF driver folder was not found.</source><translation>未找到内置 Win7 INF 驱动目录。</translation></message>
    <message><source>Linux USB &amp; Serial Permissions (No Kernel Driver Needed)</source><translation>Linux USB 与串口权限（无需安装内核驱动）</translation></message>
    <message><source>Linux needs NO extra kernel driver (usbfs and cdc_acm are built into the kernel). If non-root access fails with LIBUSB_ERROR_ACCESS or /dev/ttyACM* permission denied, install 99-cherrylink.rules:</source><translation>Linux 无需安装额外内核驱动（内核原生内置 usbfs 与 cdc_acm）。若普通用户出现 LIBUSB_ERROR_ACCESS 或 /dev/ttyACM* 权限不足，请安装 99-cherrylink.rules 权限规则：</translation></message>
</context>
<context>
    <name>AppSelfUpdater</name>
    <message><source>Downloaded update package is empty.</source><translation>下载的更新包为空。</translation></message>
    <message><source>Invalid Windows executable payload (missing MZ header).</source><translation>无效的 Windows 可执行更新包（缺少 MZ 文件头）。</translation></message>
    <message><source>Invalid Debian package payload (missing ar archive header).</source><translation>无效的 Ubuntu/Debian 安装包（缺少 ar 归档头）。</translation></message>
    <message><source>Invalid ZIP archive payload (missing PK header).</source><translation>无效的 ZIP 压缩更新包（缺少 PK 文件头）。</translation></message>
    <message><source>Invalid Linux executable payload (missing ELF header).</source><translation>无效的 Linux 可执行更新包（缺少 ELF 文件头）。</translation></message>
    <message><source>Invalid tar.gz archive payload (missing GZIP header).</source><translation>无效的 tar.gz 压缩包（缺少 GZIP 文件头）。</translation></message>
    <message><source>Invalid tar.xz archive payload (missing XZ header).</source><translation>无效的 tar.xz 压缩包（缺少 XZ 文件头）。</translation></message>
    <message><source>Invalid update file name.</source><translation>无效的更新文件名。</translation></message>
    <message><source>Cannot determine current executable path.</source><translation>无法定位当前可执行文件路径。</translation></message>
    <message><source>Failed to create staging directory: %1</source><translation>创建临时更新目录失败: %1</translation></message>
    <message><source>Failed to write update payload: %1</source><translation>写入更新包失败: %1</translation></message>
    <message><source>Failed to write complete update payload.</source><translation>更新包未完整写入磁盘。</translation></message>
    <message><source>Failed to write updater script: %1</source><translation>写入更新脚本失败: %1</translation></message>
    <message><source>Failed to launch updater script.</source><translation>启动后台更新脚本失败。</translation></message>
</context>
<context>
    <name>Win7DriverInstaller</name>
    <message><source>Driver INF package (cherrylink_dap_winusb.inf / cherrylink_cdc_usbser.inf) was not found.</source><translation>未找到 INF 驱动包（cherrylink_dap_winusb.inf / cherrylink_cdc_usbser.inf）。</translation></message>
    <message><source>Failed to create temporary driver staging directory.</source><translation>创建临时驱动安装目录失败。</translation></message>
    <message><source>Failed to create driver installer script: %1</source><translation>创建驱动安装脚本失败: %1</translation></message>
    <message><source>Administrator elevation was cancelled or failed to start.</source><translation>管理员权限提权被取消或启动失败。</translation></message>
    <message><source>Launched elevated Windows driver installer (pnputil). Follow prompts in the administrator console.</source><translation>已启动管理员权限驱动安装器（pnputil），请在弹出的控制台窗口中按提示完成安装。</translation></message>
    <message><source>Windows WinUSB/CDC driver installation is only applicable on Windows.</source><translation>Windows WinUSB/CDC 驱动安装仅适用于 Windows 系统。</translation></message>
    <message><source>Windows 10/11 natively supports MS OS 2.0 WinUSB and USB-CDC without drivers. Do not install Windows 7 INF drivers on Windows 10/11.</source><translation>Windows 10/11 已原生支持 MS OS 2.0 WinUSB 与 USB-CDC 免驱，禁止在 Win10/11 上安装 Win7 INF 驱动。</translation></message>
</context>
<context>
    <name>CherryLink::MainWindow</name>
    <message><source>ISD2360</source><translation>ISD2360 语音</translation></message>
</context>
<context>
    <name>CherryLink::SettingsPage</name>
    <message><source>ISD2360 Tool</source><translation>ISD2360 语音工具</translation></message>
    <message><source>Hidden ISD2360 Voice Studio unlocked.</source><translation>已解锁隐藏的 ISD2360 语音制作与烧写工具。</translation></message>
    <message><source>ISD2360 Voice Studio hidden.</source><translation>已隐藏 ISD2360 语音工具页面。</translation></message>
</context>
<context>
    <name>CherryLink::PinoutDiagramWidget</name>
    <message><source>ISD2360 uses SPI Mode 3 (SCK/MOSI/MISO/CS#) + CN1.11 (UART RX) as RDY/BSYB; CDC UART pauses during programming.</source><translation>ISD2360 使用 SPI Mode 3（SCK/MOSI/MISO/CS#）并将 CN1.11 (UART RX) 用作 RDY/BSYB，烧写期间虚拟串口会暂停。</translation></message>
</context>
<context>
    <name>CherryLink::Isd2360Page</name>
    <message><source>ISD2360 Voice Studio</source><translation>ISD2360 语音制作与烧写</translation></message>
    <message><source>Offline WAV compression, Voice Macro authoring, and SPI Mode 3 programming</source><translation>离线 WAV 音频压缩、语音宏（VM）编排、镜像生成与 SPI Mode 3 在线烧写</translation></message>
    <message><source>New</source><translation>新建</translation></message>
    <message><source>Open Project</source><translation>打开工程</translation></message>
    <message><source>Save Project</source><translation>保存工程</translation></message>
    <message><source>Hide ISD2360</source><translation>隐藏页面</translation></message>
    <message><source>SPI Clock:</source><translation>SPI 时钟:</translation></message>
    <message><source>2.25 MHz (Default)</source><translation>2.25 MHz（默认）</translation></message>
    <message><source>Flow Control:</source><translation>流控方式:</translation></message>
    <message><source>Hardware RDY/BSYB (CN1.11)</source><translation>硬件 RDY/BSYB (CN1.11)</translation></message>
    <message><source>Software Fixed Delay</source><translation>软件固定延时</translation></message>
    <message><source>Write Delay:</source><translation>写延时:</translation></message>
    <message><source>Capacity:</source><translation>芯片容量:</translation></message>
    <message><source>128 KB (32 sectors)</source><translation>128 KB（32 扇区）</translation></message>
    <message><source>256 KB (64 sectors)</source><translation>256 KB（64 扇区）</translation></message>
    <message><source>512 KB (128 sectors)</source><translation>512 KB（128 扇区）</translation></message>
    <message><source>1024 KB (256 sectors)</source><translation>1024 KB（256 扇区）</translation></message>
    <message><source>Chip: Not identified</source><translation>芯片: 未识别</translation></message>
    <message><source>Voice Prompts (VP)</source><translation>语音提示 (VP)</translation></message>
    <message><source>Voice Macros (VM)</source><translation>语音宏 (VM)</translation></message>
    <message><source>Image &amp; Program</source><translation>镜像与烧写</translation></message>
    <message><source>Add WAV...</source><translation>添加 WAV...</translation></message>
    <message><source>Remove</source><translation>删除</translation></message>
    <message><source>Up</source><translation>上移</translation></message>
    <message><source>Down</source><translation>下移</translation></message>
    <message><source>Preview Original</source><translation>试听原音</translation></message>
    <message><source>Preview Encoded</source><translation>试听压缩</translation></message>
    <message><source>Stop Audio</source><translation>停止试听</translation></message>
    <message><source>Idx</source><translation>序号</translation></message>
    <message><source>Name</source><translation>名称</translation></message>
    <message><source>Src Hz</source><translation>源采样率</translation></message>
    <message><source>Target Rate</source><translation>目标采样率</translation></message>
    <message><source>Compression</source><translation>压缩格式</translation></message>
    <message><source>Size</source><translation>大小</translation></message>
    <message><source>Duration</source><translation>时长</translation></message>
    <message><source>+ Add VM</source><translation>+ 新建 VM</translation></message>
    <message><source>- Remove</source><translation>- 删除</translation></message>
    <message><source>+ Add Step</source><translation>+ 添加指令</translation></message>
    <message><source>- Remove Step</source><translation>- 删除指令</translation></message>
    <message><source>#</source><translation>#</translation></message>
    <message><source>Instruction</source><translation>指令</translation></message>
    <message><source>Param 1</source><translation>参数 1</translation></message>
    <message><source>Param 2</source><translation>参数 2</translation></message>
    <message><source>Compiled Hex:</source><translation>编译字节码:</translation></message>
    <message><source>MP_CFG:</source><translation>MP_CFG:</translation></message>
    <message><source>PMP:</source><translation>PMP:</translation></message>
    <message><source>Build Image</source><translation>构建镜像</translation></message>
    <message><source>Import .mem/.bin</source><translation>导入 .mem/.bin</translation></message>
    <message><source>Export .mem</source><translation>导出 .mem</translation></message>
    <message><source>Export .bin</source><translation>导出 .bin</translation></message>
    <message><source>Export .h</source><translation>导出 .h</translation></message>
    <message><source>Chip Erase Before Write</source><translation>烧写前全片擦除</translation></message>
    <message><source>Verify On-Chip CRC32</source><translation>写后在片 CRC32 校验</translation></message>
    <message><source>Identify</source><translation>识别芯片</translation></message>
    <message><source>Chip Erase</source><translation>全片擦除</translation></message>
    <message><source>Build &amp; Program</source><translation>编译并烧写</translation></message>
    <message><source>Verify CRC32</source><translation>校验 CRC32</translation></message>
    <message><source>Readback</source><translation>回读镜像</translation></message>
    <message><source>Abort</source><translation>中止</translation></message>
    <message><source>PWR_UP</source><translation>上电 (PWR_UP)</translation></message>
    <message><source>PWR_DN</source><translation>掉电 (PWR_DN)</translation></message>
    <message><source>RESET</source><translation>复位 (RESET)</translation></message>
    <message><source>STOP</source><translation>停止 (STOP)</translation></message>
    <message><source>READ_STATUS</source><translation>读状态 (STATUS)</translation></message>
    <message><source>PLAY_VP (Idx)</source><translation>播放语音 (PLAY_VP)</translation></message>
    <message><source>EXE_VM (Idx)</source><translation>执行语音宏 (EXE_VM)</translation></message>
    <message><source>RD_CFG</source><translation>读寄存器 (RD_CFG)</translation></message>
    <message><source>WR_CFG</source><translation>写寄存器 (WR_CFG)</translation></message>
    <message><source>Loaded project: %1</source><translation>已加载工程: %1</translation></message>
    <message><source>Created new ISD2360 project</source><translation>已新建 ISD2360 工程</translation></message>
    <message><source>Open ISD2360 Project</source><translation>打开 ISD2360 工程</translation></message>
    <message><source>ISD2360 Project (*.isdproj.json *.json);;All Files (*)</source><translation>ISD2360 工程 (*.isdproj.json *.json);;所有文件 (*)</translation></message>
    <message><source>Open Failed</source><translation>打开失败</translation></message>
    <message><source>Opened project: %1</source><translation>已打开工程: %1</translation></message>
    <message><source>Save ISD2360 Project</source><translation>保存 ISD2360 工程</translation></message>
    <message><source>ISD2360 Project (*.isdproj.json *.json)</source><translation>ISD2360 工程 (*.isdproj.json *.json)</translation></message>
    <message><source>Save Failed</source><translation>保存失败</translation></message>
    <message><source>Saved project: %1</source><translation>已保存工程: %1</translation></message>
    <message><source>Skipped %1: %2</source><translation>已跳过 %1: %2</translation></message>
    <message><source>Encode failed %1: %2</source><translation>编码 %1 失败: %2</translation></message>
    <message><source>Added %1 Voice Prompt(s)</source><translation>已添加 %1 条语音提示</translation></message>
    <message><source>Select WAV Files</source><translation>选择 WAV 音频文件</translation></message>
    <message><source>WAV Audio (*.wav *.WAV);;All Files (*)</source><translation>WAV 音频 (*.wav *.WAV);;所有文件 (*)</translation></message>
    <message><source>Original PCM unavailable; playing decoded preview instead.</source><translation>无原始 PCM 数据，改用解码预览播放。</translation></message>
    <message><source>Decode preview failed: %1</source><translation>解码试听失败: %1</translation></message>
    <message><source> [SYS]</source><translation> [系统]</translation></message>
    <message><source>CFG (WR_CFG_REG)</source><translation>CFG 写寄存器 (WR_CFG_REG)</translation></message>
    <message><source>PLAY_VP</source><translation>PLAY_VP 播放语音</translation></message>
    <message><source>LOOP_VP</source><translation>LOOP_VP 循环播放</translation></message>
    <message><source>WAIT_CNTR_INT</source><translation>WAIT_CNTR_INT 等待完成</translation></message>
    <message><source>EXE_VM</source><translation>EXE_VM 执行语音宏</translation></message>
    <message><source>PD (Power Down)</source><translation>PD 掉电休眠</translation></message>
    <message><source>Finish (0xFF)</source><translation>Finish 结束 (0xFF)</translation></message>
    <message><source>RawHex</source><translation>RawHex 原始字节</translation></message>
    <message><source>(No VP)</source><translation>（无语音提示）</translation></message>
    <message><source>e.g. B8 08 02 03</source><translation>如 B8 08 02 03</translation></message>
    <message><source>Used: %1 B (%2 x 4KB blocks) / %3 KB</source><translation>已用: %1 B（%2 个 4KB 扇区）/ %3 KB</translation></message>
    <message><source>Build Failed</source><translation>构建失败</translation></message>
    <message><source>Build failed: %1</source><translation>构建镜像失败: %1</translation></message>
    <message><source>Built ISD2360 image: %1 bytes (%2 sectors, %3 VPs, %4 VMs)</source><translation>已构建 ISD2360 镜像: %1 字节（%2 个扇区，%3 个 VP，%4 个 VM）</translation></message>
    <message><source>Import Failed</source><translation>导入失败</translation></message>
    <message><source>Cannot open %1</source><translation>无法打开 %1</translation></message>
    <message><source>Imported image %1 (%2 bytes, %3 VPs)</source><translation>已导入镜像 %1（%2 字节，%3 个 VP）</translation></message>
    <message><source>Import ISD2360 Image</source><translation>导入 ISD2360 镜像</translation></message>
    <message><source>ISD2360 Images (*.mem *.bin);;All Files (*)</source><translation>ISD2360 镜像 (*.mem *.bin);;所有文件 (*)</translation></message>
    <message><source>Export .mem Image</source><translation>导出 .mem 镜像</translation></message>
    <message><source>ISD2360 Memory File (*.mem);;All Files (*)</source><translation>ISD2360 内存镜像 (*.mem);;所有文件 (*)</translation></message>
    <message><source>Export Failed</source><translation>导出失败</translation></message>
    <message><source>Exported .mem: %1 (%2 bytes)</source><translation>已导出 .mem: %1（%2 字节）</translation></message>
    <message><source>Export .bin Image</source><translation>导出 .bin 镜像</translation></message>
    <message><source>Binary Image (*.bin);;All Files (*)</source><translation>二进制镜像 (*.bin);;所有文件 (*)</translation></message>
    <message><source>Exported .bin: %1 (%2 bytes)</source><translation>已导出 .bin: %1（%2 字节）</translation></message>
    <message><source>Export C Header</source><translation>导出 C 语言头文件</translation></message>
    <message><source>C Header (*.h);;All Files (*)</source><translation>C 头文件 (*.h);;所有文件 (*)</translation></message>
    <message><source>Exported C header: %1</source><translation>已导出 C 头文件: %1</translation></message>
    <message><source>Abort requested...</source><translation>已请求中止操作...</translation></message>
    <message><source>Erase Failed</source><translation>擦除失败</translation></message>
    <message><source>Program Failed</source><translation>烧写失败</translation></message>
    <message><source>Readback Failed</source><translation>回读失败</translation></message>
    <message><source>Save Readback Image</source><translation>保存回读镜像</translation></message>
    <message><source>Binary / MEM (*.bin *.mem);;All Files (*)</source><translation>二进制 / MEM 镜像 (*.bin *.mem);;所有文件 (*)</translation></message>
    <message><source>Saved readback: %1 (%2 bytes)</source><translation>已保存回读镜像: %1（%2 字节）</translation></message>
    <message><source>Readback image parsed: %1 VPs, %2 VMs</source><translation>已解析回读镜像: %1 个 VP，%2 个 VM</translation></message>
    <message><source>Verify Failed</source><translation>校验失败</translation></message>
    <message><source>Reading ISD2360 chip ID...</source><translation>正在读取 ISD2360 芯片 ID...</translation></message>
    <message><source>Chip erasing ISD2360...</source><translation>正在全片擦除 ISD2360...</translation></message>
    <message><source>Erasing ISD2360 range...</source><translation>正在按扇区擦除 ISD2360...</translation></message>
    <message><source>Erase complete</source><translation>擦除完成</translation></message>
    <message><source>ISD2360 erase completed</source><translation>ISD2360 擦除完成</translation></message>
    <message><source>ISD2360 write payload is empty</source><translation>ISD2360 待烧写镜像为空</translation></message>
    <message><source>Writing ISD2360 memory...</source><translation>正在写入 ISD2360 存储器...</translation></message>
    <message><source>Verifying ISD2360 CRC32...</source><translation>正在校验 ISD2360 CRC32...</translation></message>
    <message><source>ISD2360 flash CRC32 mismatch (host 0x%1 vs chip 0x%2)</source><translation>ISD2360 校验 CRC32 不一致（上位机 0x%1 vs 芯片 0x%2）</translation></message>
    <message><source>Programmed %1 bytes (CRC32: 0x%2)</source><translation>烧写完成 %1 字节（CRC32: 0x%2）</translation></message>
    <message><source>Reading ISD2360 memory...</source><translation>正在读取 ISD2360 存储器...</translation></message>
    <message><source>Read %1 bytes (CRC32: 0x%2)</source><translation>回读完成 %1 字节（CRC32: 0x%2）</translation></message>
    <message><source>Verify payload is empty</source><translation>校验数据为空</translation></message>
    <message><source>Computing on-chip ISD2360 CRC32...</source><translation>正在计算芯片内部 CRC32...</translation></message>
    <message><source>CRC32 mismatch (host 0x%1 vs chip 0x%2)</source><translation>CRC32 校验不一致（上位机 0x%1 vs 芯片 0x%2）</translation></message>
    <message><source>Verify OK (CRC32: 0x%1)</source><translation>CRC32 校验通过（0x%1）</translation></message>
    <message><source>ISD2360 PWR_UP (0x10) OK</source><translation>ISD2360 上电 PWR_UP (0x10) 成功</translation></message>
    <message><source>ISD2360 PWR_DN (0x12) OK</source><translation>ISD2360 掉电 PWR_DN (0x12) 成功</translation></message>
    <message><source>ISD2360 RESET (0x14) OK</source><translation>ISD2360 复位 RESET (0x14) 成功</translation></message>
    <message><source>ISD2360 STOP (0x2A) OK</source><translation>ISD2360 停止 STOP (0x2A) 成功</translation></message>
    <message><source>PLAY_VP(0xA6, idx=%1) sent</source><translation>已发送 PLAY_VP(0xA6, 索引=%1)</translation></message>
    <message><source>EXE_VM(0xB0, idx=%1) sent</source><translation>已发送 EXE_VM(0xB0, 索引=%1)</translation></message>
    <message><source>Wrote CFG[0x%1] = %2</source><translation>已写入寄存器 CFG[0x%1] = %2</translation></message>
    <message><source>Normalize (-6 dB)</source><translation>音量归一化 (-6 dB)</translation></message>
    <message><source>Trim Silence</source><translation>静音裁剪</translation></message>
    <message><source>Batch Process</source><translation>批量处理</translation></message>
    <message><source>Trim Silence (All VPs)</source><translation>全部静音裁剪</translation></message>
    <message><source>Normalize -6 dB (All VPs)</source><translation>全部音量归一化 (-6 dB)</translation></message>
    <message><source>Trim + Normalize (All VPs)</source><translation>全部静音裁剪 + 归一化</translation></message>
    <message><source>Re-encode failed for %1: %2</source><translation>%1 重编码失败: %2</translation></message>
    <message><source>Select a Voice Prompt row first.</source><translation>请先选中一条语音提示 (VP)。</translation></message>
    <message><source>Normalized %1 to -6 dBFS (gain %2 dB).</source><translation>已将 %1 归一化至 -6 dBFS（增益 %2 dB）。</translation></message>
    <message><source>Trimmed %1 ms silence on %2.</source><translation>已裁剪 %2 首尾静音 %1 ms。</translation></message>
    <message><source>Batch processed %1/%2 Voice Prompt(s) (trimmed %3 ms total).</source><translation>已批量处理 %1/%2 条语音提示（累计裁剪静音 %3 ms）。</translation></message>
</context>
</TS>
