; CherryLinkDesktop Windows Installer Script
; Supports Win7 edition (Win7 SP1 / 8 / 8.1 x64, Qt 5.15) and Win10 edition (Win10 / 11 x64, Qt 6)
Unicode True
!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"

!ifndef APP_VERSION_TAG
  !define APP_VERSION_TAG "v20261207"
!endif
!ifndef APP_FILE_VERSION
  !define APP_FILE_VERSION "2026.12.07.0"
!endif
!ifndef INCLUDE_WIN7_DRIVERS
  !define INCLUDE_WIN7_DRIVERS 1
!endif
!ifndef EDITION_LABEL
  !if ${INCLUDE_WIN7_DRIVERS} == 1
    !define EDITION_LABEL "Win7"
  !else
    !define EDITION_LABEL "Win10"
  !endif
!endif
!ifndef DIST_DIR
  !define DIST_DIR "..\..\build-stage\${EDITION_LABEL}"
!endif
!ifndef OUT_FILE
  !define OUT_FILE "..\..\dist\CherryLinkDesktop-${EDITION_LABEL}-Setup-${APP_VERSION_TAG}.exe"
!endif
!ifndef ICON_FILE
  !define ICON_FILE "cherrylink.ico"
!endif

!define APP_NAME "CherryLink Desktop"
!define APP_EXE "CherryLinkDesktop.exe"
!define APP_PUBLISHER "SecondHandCoder"
!define APP_URL "https://github.com/SecondHandCoder/CherryLinkDesktop"
!define UNINST_REG_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\CherryLinkDesktop"
!define APP_REG_KEY "Software\SecondHandCoder\CherryLinkDesktop"

Name "${APP_NAME} (${EDITION_LABEL}) ${APP_VERSION_TAG}"
OutFile "${OUT_FILE}"
InstallDir "$PROGRAMFILES64\CherryLinkDesktop"
InstallDirRegKey HKLM "${APP_REG_KEY}" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "${APP_FILE_VERSION}"
VIAddVersionKey /LANG=2052 "ProductName" "${APP_NAME}"
VIAddVersionKey /LANG=2052 "CompanyName" "${APP_PUBLISHER}"
!if ${INCLUDE_WIN7_DRIVERS} == 1
  VIAddVersionKey /LANG=2052 "FileDescription" "${APP_NAME} 安装程序 (Windows 7 SP1 / 8 / 8.1 x64)"
!else
  VIAddVersionKey /LANG=2052 "FileDescription" "${APP_NAME} 安装程序 (Windows 10 / 11 x64)"
!endif
VIAddVersionKey /LANG=2052 "FileVersion" "${APP_FILE_VERSION}"
VIAddVersionKey /LANG=2052 "ProductVersion" "${APP_VERSION_TAG}"
VIAddVersionKey /LANG=2052 "LegalCopyright" "Copyright (C) 2026 ${APP_PUBLISHER}"

!define MUI_ICON "${ICON_FILE}"
!define MUI_UNICON "${ICON_FILE}"
!define MUI_ABORTWARNING

!define MUI_LANGDLL_ALLLANGUAGES
!define MUI_LANGDLL_REGISTRY_ROOT "HKLM"
!define MUI_LANGDLL_REGISTRY_KEY "${APP_REG_KEY}"
!define MUI_LANGDLL_REGISTRY_VALUENAME "InstallerLanguage"

; Pages
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP_EXE}"
!define MUI_FINISHPAGE_NOAUTOCLOSE
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

; Languages (SimpChinese + English)
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

LangString STR_UNSUPPORTED_ARCH ${LANG_SIMPCHINESE} "CherryLink Desktop 需要 64 位 (x64) Windows 操作系统。"
LangString STR_UNSUPPORTED_ARCH ${LANG_ENGLISH} "CherryLink Desktop requires a 64-bit (x64) Windows operating system."

LangString STR_UNSUPPORTED_OS_WIN7 ${LANG_SIMPCHINESE} "此安装包最低支持 Windows 7 SP1 (x64)。"
LangString STR_UNSUPPORTED_OS_WIN7 ${LANG_ENGLISH} "This installer requires Windows 7 SP1 (x64) or newer."

LangString STR_REQUIRE_WIN10 ${LANG_SIMPCHINESE} "此安装包为 Windows 10/11 专用版 (Qt6)，Windows 7 / 8 / 8.1 请下载安装 CherryLinkDesktop-Win7-Setup-${APP_VERSION_TAG}.exe。"
LangString STR_REQUIRE_WIN10 ${LANG_ENGLISH} "This installer is built for Windows 10/11 (Qt6). On Windows 7 / 8 / 8.1, please install CherryLinkDesktop-Win7-Setup-${APP_VERSION_TAG}.exe."

LangString STR_SEC_MAIN_NAME ${LANG_SIMPCHINESE} "CherryLink Desktop 主程序 (必需)"
LangString STR_SEC_MAIN_NAME ${LANG_ENGLISH} "CherryLink Desktop Application (Required)"
LangString STR_SEC_MAIN_DESC ${LANG_SIMPCHINESE} "安装 CherryLink Desktop 主程序、probe-rs 烧写引擎 (dap-sidecar)、芯片库与多语言支持。"
LangString STR_SEC_MAIN_DESC ${LANG_ENGLISH} "Install CherryLink Desktop, probe-rs engine (dap-sidecar), chip database, and translations."

LangString STR_SEC_DESKTOP_NAME ${LANG_SIMPCHINESE} "创建桌面快捷方式"
LangString STR_SEC_DESKTOP_NAME ${LANG_ENGLISH} "Create Desktop Shortcut"
LangString STR_SEC_DESKTOP_DESC ${LANG_SIMPCHINESE} "在桌面创建 CherryLink Desktop 快捷方式。"
LangString STR_SEC_DESKTOP_DESC ${LANG_ENGLISH} "Create a CherryLink Desktop shortcut on the Desktop."

LangString STR_SEC_WIN7DRV_NAME ${LANG_SIMPCHINESE} "安装 Windows 7/8/8.1 USB 驱动 (WinUSB / USB-CDC)"
LangString STR_SEC_WIN7DRV_NAME ${LANG_ENGLISH} "Install Windows 7/8/8.1 USB Drivers (WinUSB / USB-CDC)"
LangString STR_SEC_WIN7DRV_DESC ${LANG_SIMPCHINESE} "Windows 7/8 安装 WinUSB 与 USB-CDC 驱动；Windows 8.1 仅安装 USB-CDC 串口驱动（Win10/11 免驱自动跳过）。"
LangString STR_SEC_WIN7DRV_DESC ${LANG_ENGLISH} "Installs WinUSB + USB-CDC INF drivers on Windows 7/8, or USB-CDC INF only on Windows 8.1 (skipped on Win10/11)."

LangString STR_DETAIL_KILLING ${LANG_SIMPCHINESE} "正在停止运行中的 CherryLink 进程..."
LangString STR_DETAIL_KILLING ${LANG_ENGLISH} "Stopping running CherryLink processes..."
LangString STR_DETAIL_WIN7DRV ${LANG_SIMPCHINESE} "正在注册兼容 USB 驱动..."
LangString STR_DETAIL_WIN7DRV ${LANG_ENGLISH} "Registering compatible USB INF drivers..."

Function StopRunningApp
  ${If} ${RunningX64}
    ${DisableX64FSRedirection}
  ${EndIf}
  DetailPrint "$(STR_DETAIL_KILLING)"
  nsExec::ExecToLog '"$SYSDIR\taskkill.exe" /F /T /IM ${APP_EXE}'
  Pop $0
  nsExec::ExecToLog '"$SYSDIR\taskkill.exe" /F /T /IM dap-sidecar.exe'
  Pop $0
  Sleep 500
  ${If} ${RunningX64}
    ${EnableX64FSRedirection}
  ${EndIf}
FunctionEnd

Section "$(STR_SEC_MAIN_NAME)" SecMain
  SectionIn RO
  SetRegView 64
  SetShellVarContext all

  Call StopRunningApp

  SetOutPath "$INSTDIR"
  SetOverwrite on
  File /r "${DIST_DIR}\*.*"

  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; Start Menu Shortcuts
  CreateDirectory "$SMPROGRAMS\${APP_NAME}"
  CreateShortCut "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  CreateShortCut "$SMPROGRAMS\${APP_NAME}\Uninstall ${APP_NAME}.lnk" "$INSTDIR\uninstall.exe" "" "$INSTDIR\uninstall.exe" 0

  ; Registry & Uninstall info
  WriteRegStr HKLM "${APP_REG_KEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "${APP_REG_KEY}" "Version" "${APP_VERSION_TAG}"
  WriteRegStr HKLM "${APP_REG_KEY}" "Edition" "${EDITION_LABEL}"

  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0

  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayName" "${APP_NAME}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayVersion" "${APP_VERSION_TAG}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "Publisher" "${APP_PUBLISHER}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "URLInfoAbout" "${APP_URL}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayIcon" "$INSTDIR\${APP_EXE},0"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINST_REG_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoRepair" 1
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "EstimatedSize" $0
SectionEnd

Section "$(STR_SEC_DESKTOP_NAME)" SecDesktop
  SetShellVarContext all
  CreateShortCut "$DESKTOP\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
SectionEnd

!if ${INCLUDE_WIN7_DRIVERS} == 1
Section "$(STR_SEC_WIN7DRV_NAME)" SecWin7Drivers
  ; Win7 / Win8.0: install WinUSB + CDC INF.
  ; Win8.1: WinUSB is native via MS OS 2.0, only install CDC INF (usbser.sys).
  ; Win10+: native driver-free for both; never execute pnputil here.
  ${IfNot} ${AtLeastWin10}
    DetailPrint "$(STR_DETAIL_WIN7DRV)"
    ${If} ${RunningX64}
      ${DisableX64FSRedirection}
    ${EndIf}
    ${If} ${AtMostWin8}
      nsExec::ExecToLog '"$SYSDIR\pnputil.exe" -i -a "$INSTDIR\drivers\win7\cherrylink_dap_winusb.inf"'
      Pop $0
    ${EndIf}
    nsExec::ExecToLog '"$SYSDIR\pnputil.exe" -i -a "$INSTDIR\drivers\win7\cherrylink_cdc_usbser.inf"'
    Pop $1
    ${If} ${RunningX64}
      ${EnableX64FSRedirection}
    ${EndIf}
  ${EndIf}
SectionEnd
!endif

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "$(STR_SEC_MAIN_DESC)"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} "$(STR_SEC_DESKTOP_DESC)"
!if ${INCLUDE_WIN7_DRIVERS} == 1
  !insertmacro MUI_DESCRIPTION_TEXT ${SecWin7Drivers} "$(STR_SEC_WIN7DRV_DESC)"
!endif
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function .onInit
  SetRegView 64
  ${If} $INSTDIR == "$PROGRAMFILES64\CherryLinkDesktop"
    ReadRegStr $R0 HKLM "${APP_REG_KEY}" "InstallDir"
    ${If} $R0 != ""
      StrCpy $INSTDIR $R0
    ${EndIf}
  ${EndIf}

  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "$(STR_UNSUPPORTED_ARCH)"
    Abort
  ${EndIf}

  ${If} ${AtMostWinVista}
    MessageBox MB_OK|MB_ICONSTOP "$(STR_UNSUPPORTED_OS_WIN7)"
    Abort
  ${EndIf}

!if ${INCLUDE_WIN7_DRIVERS} == 0
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "$(STR_REQUIRE_WIN10)"
    Abort
  ${EndIf}
!endif

  ${IfNot} ${Silent}
    !insertmacro MUI_LANGDLL_DISPLAY
  ${EndIf}

!if ${INCLUDE_WIN7_DRIVERS} == 1
  ; Hide & disable Win7 driver checkbox on Windows 10/11
  ${If} ${AtLeastWin10}
    SectionSetText ${SecWin7Drivers} ""
    SectionSetFlags ${SecWin7Drivers} 0
  ${EndIf}
!endif
FunctionEnd

Function un.onInit
  SetRegView 64
  SetShellVarContext all
  ${IfNot} ${Silent}
    !insertmacro MUI_UNGETLANGUAGE
  ${EndIf}
FunctionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext all

  ${If} ${RunningX64}
    ${DisableX64FSRedirection}
  ${EndIf}
  nsExec::ExecToLog '"$SYSDIR\taskkill.exe" /F /T /IM ${APP_EXE}'
  Pop $0
  nsExec::ExecToLog '"$SYSDIR\taskkill.exe" /F /T /IM dap-sidecar.exe'
  Pop $0
  Sleep 500
  ${If} ${RunningX64}
    ${EnableX64FSRedirection}
  ${EndIf}

  Delete "$DESKTOP\${APP_NAME}.lnk"
  Delete "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk"
  Delete "$SMPROGRAMS\${APP_NAME}\Uninstall ${APP_NAME}.lnk"
  RMDir "$SMPROGRAMS\${APP_NAME}"

  RMDir /r "$INSTDIR"

  DeleteRegKey HKLM "${UNINST_REG_KEY}"
  DeleteRegKey HKLM "${APP_REG_KEY}"
SectionEnd
