# CherryLinkDesktop 三端安装包发布命名规范与在线增量自更新规则

本文档约定 GitHub Releases (`SecondHandCoder/CherryLinkDesktop`) 与硬件固件 (`SecondHandCoder/CherryLink`) 的标准发布包文件名格式。在线检查更新与自更新逻辑严格按本机系统架构精确匹配对应安装包，避免跨平台或 Win7/Win10 运行库错配。

## 1. 桌面端安装包 (`SecondHandCoder/CherryLinkDesktop`)

| 目标平台 | 安装包文件名格式 | 示例 (`v20261207`) | 在线自更新行为 |
| --- | --- | --- | --- |
| Windows 7 SP1 / 8 / 8.1 (x64) | `CherryLinkDesktop-Win7-Setup-<tag>.exe` | `CherryLinkDesktop-Win7-Setup-v20261207.exe` | 校验 `MZ` 头后等待主进程退出，通过 UAC 提权以 `/S /D=<当前安装目录>` 静默覆盖安装并自动重启 |
| Windows 10 / 11 (x64) | `CherryLinkDesktop-Win10-Setup-<tag>.exe` | `CherryLinkDesktop-Win10-Setup-v20261207.exe` | 校验 `MZ` 头后等待主进程退出，通过 UAC 提权以 `/S /D=<当前安装目录>` 静默覆盖安装并自动重启 |
| Ubuntu / Debian (`x86_64`) | `CherryLinkDesktop-Ubuntu-amd64-<tag>.deb` | `CherryLinkDesktop-Ubuntu-amd64-v20261207.deb` | 校验 Debian `!<arch>\n` 归档头后退出主进程，通过 `pkexec apt-get install -y --reinstall`（回退 `dpkg -i`）完成更新并自动重启 |

### 平台与版本分流规则

- **Windows 7 / 8 / 8.1**：优先匹配 `CherryLinkDesktop*Win7*Setup*.exe`；严禁匹配 `win10`、`win11`、`qt6`、Linux、macOS 或 `arm64`/`aarch64` 资产。
- **Windows 10 / 11**：优先匹配 `CherryLinkDesktop*Win10*Setup*.exe`（或 `*Win11*Setup*.exe`）；若尚未发布 Win10 专属包，允许依次回退通用 `*Setup*.exe` 与 `*Win7*Setup*.exe`。
- **Ubuntu / Debian (x86_64)**：优先匹配 `CherryLinkDesktop*Ubuntu*.deb` / `*amd64*.deb`；兼容 `.AppImage` 与 `.tar.gz`/`.tar.xz`；严禁匹配 `.exe`、`.msi`、`win7`/`win10`/`win11`/`win`、`setup` 或 `arm64`。
- **零误选保护**：仅允许匹配分 `score > 0` 的资产入选；若当前 Release 尚未提供适配本机的安装包，客户端保持下载按钮禁用状态并提示 `无适配系统安装包`。

## 2. 下位机固件 (`SecondHandCoder/CherryLink`)

- `CherryLink_BootApp_<tag>.bin` / `CherryLinkBootApp<date>.bin`（优先）
- `*.bin` / `*.hex`
