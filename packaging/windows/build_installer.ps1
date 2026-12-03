param(
    [ValidateSet("Win7", "Win10", "All")]
    [string]$Target = "All",
    [string]$VersionTag = "v20261203",
    [string]$Qt5Root = "C:\Qt\5.15.2\mingw81_64",
    [string]$Mingw810Bin = "C:\Qt\Tools\mingw810_64\bin",
    [string]$LibusbWin7Dir = "C:\Qt\Tools\libusb-1.0",
    [string]$OpenSsl11Bin = "C:\Qt\Tools\OpenSSL-1.1.1w-Win64",
    [string]$Ucrt64Bin = "C:\msys64\ucrt64\bin",
    [string]$MakensisExe = "C:\msys64\ucrt64\bin\makensis.exe",
    [string]$ObjdumpExe = "C:\msys64\ucrt64\bin\objdump.exe",
    [switch]$SkipBuild,
    [switch]$KeepStage
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$StageBase = Join-Path $RepoRoot "build-stage"
$DistDir = Join-Path $RepoRoot "dist"
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

function Find-ToolPath([string]$name, [string[]]$fallbacks) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($p in $fallbacks) {
        if (Test-Path $p) { return $p }
    }
    throw "Required tool not found: $name"
}

$CmakeExe = Find-ToolPath "cmake.exe" @("$Ucrt64Bin\cmake.exe", "C:\Program Files\CMake\bin\cmake.exe")
$NinjaExe = Find-ToolPath "ninja.exe" @("$Ucrt64Bin\ninja.exe")
if (-not (Test-Path $MakensisExe)) { throw "makensis.exe not found at $MakensisExe" }
if (-not (Test-Path $ObjdumpExe)) { $ObjdumpExe = Join-Path $Mingw810Bin "objdump.exe" }

function Build-Win7Edition {
    $BuildDir = Join-Path $RepoRoot "build-win7"
    $SidecarBin = Join-Path $RepoRoot "dap-sidecar\target\x86_64-win7-windows-gnu\release\dap-sidecar.exe"
    $StageDir = Join-Path $StageBase "Win7"
    $OutExe = Join-Path $DistDir "CherryLinkDesktop-Win7-Setup-$VersionTag.exe"

    if (-not $SkipBuild) {
        Write-Host "[Win7 1/5] Building Win7-compatible Rust dap-sidecar..."
        $mingwRoot = Split-Path -Parent $Mingw810Bin
        $mingwTargetBin = Join-Path $mingwRoot "x86_64-w64-mingw32\bin"
        $mingwLib = Join-Path $mingwRoot "x86_64-w64-mingw32\lib"
        $gccLib = Join-Path $mingwRoot "lib\gcc\x86_64-w64-mingw32\8.1.0"
        $rustLld = Get-ChildItem -Recurse "$env:USERPROFILE\.rustup\toolchains\nightly-x86_64-pc-windows-gnu" -Filter "rust-lld.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $rustLld) { throw "rust-lld.exe not found in nightly-x86_64-pc-windows-gnu toolchain" }

        $oldPath = $env:PATH
        $oldLinker = $env:CARGO_TARGET_X86_64_WIN7_WINDOWS_GNU_LINKER
        $oldCc = $env:CC_x86_64_win7_windows_gnu
        $oldAr = $env:AR_x86_64_win7_windows_gnu
        $oldFlags = $env:CARGO_TARGET_X86_64_WIN7_WINDOWS_GNU_RUSTFLAGS
        try {
            $env:PATH = "$env:USERPROFILE\.cargo\bin;$mingwTargetBin;C:\Windows\System32;C:\Windows"
            $env:CARGO_TARGET_X86_64_WIN7_WINDOWS_GNU_LINKER = $rustLld.FullName
            $env:CC_x86_64_win7_windows_gnu = Join-Path $Mingw810Bin "x86_64-w64-mingw32-gcc.exe"
            $env:AR_x86_64_win7_windows_gnu = Join-Path $Mingw810Bin "ar.exe"
            $flags = "-Z unstable-options -C linker-flavor=gnu-lld -L native=$mingwLib -L native=$gccLib -C link-arg=$mingwLib/crt2.o -C link-arg=$gccLib/crtbegin.o -C link-arg=$gccLib/crtend.o"
            $win0485Lib = Get-ChildItem -Recurse "$env:USERPROFILE\.cargo\registry\src" -Filter "libwindows.0.48.5.a" -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($win0485Lib) {
                $flags = "-Z unstable-options -C linker-flavor=gnu-lld -L native=$($win0485Lib.DirectoryName) -L native=$mingwLib -L native=$gccLib -C link-arg=$mingwLib/crt2.o -C link-arg=$gccLib/crtbegin.o -C link-arg=$gccLib/crtend.o"
            }
            $env:CARGO_TARGET_X86_64_WIN7_WINDOWS_GNU_RUSTFLAGS = $flags
            Push-Location (Join-Path $RepoRoot "dap-sidecar")
            & rustup run nightly-x86_64-pc-windows-gnu cargo build --release --offline --target x86_64-win7-windows-gnu -Z build-std=std
            if ($LASTEXITCODE -ne 0) { throw "Win7 cargo build failed with exit code $LASTEXITCODE" }
        } finally {
            Pop-Location -ErrorAction SilentlyContinue
            $env:PATH = $oldPath
            $env:CARGO_TARGET_X86_64_WIN7_WINDOWS_GNU_LINKER = $oldLinker
            $env:CC_x86_64_win7_windows_gnu = $oldCc
            $env:AR_x86_64_win7_windows_gnu = $oldAr
            $env:CARGO_TARGET_X86_64_WIN7_WINDOWS_GNU_RUSTFLAGS = $oldFlags
        }

        Write-Host "[Win7 2/5] Building CherryLinkDesktop with Qt 5.15.2 + MinGW 8.1.0..."
        $qt5Bin = Join-Path $Qt5Root "bin"
        $oldPath2 = $env:PATH
        try {
            $env:PATH = "$qt5Bin;$Mingw810Bin;$(Split-Path -Parent $CmakeExe);C:\Windows\System32;C:\Windows"
            $cmakeArgs = @(
                "-S", $RepoRoot, "-B", $BuildDir, "-G", "Ninja",
                "-DCMAKE_MAKE_PROGRAM=$NinjaExe",
                "-DCMAKE_BUILD_TYPE=Release",
                "-DCMAKE_C_COMPILER=$(Join-Path $Mingw810Bin 'gcc.exe')",
                "-DCMAKE_CXX_COMPILER=$(Join-Path $Mingw810Bin 'g++.exe')",
                "-DCMAKE_CXX_FLAGS=-D_WIN32_WINNT=0x0601 -DWINVER=0x0601",
                "-DCHERRYLINK_QT_MAJOR=5",
                "-DCMAKE_PREFIX_PATH=$Qt5Root",
                "-DLIBUSB_INCLUDE_DIR=$(Join-Path $LibusbWin7Dir 'include')",
                "-DLIBUSB_LIBRARY=$(Join-Path $LibusbWin7Dir 'MinGW64\static\libusb-1.0.dll.a')",
                "-DCHERRYLINK_SIDECAR_BIN=$SidecarBin"
            )
            $localQwk = Join-Path $RepoRoot "build\_deps\qwindowkit-src"
            if (Test-Path $localQwk) { $cmakeArgs += "-DFETCHCONTENT_SOURCE_DIR_QWINDOWKIT=$localQwk" }

            & $CmakeExe @cmakeArgs
            if ($LASTEXITCODE -ne 0) { throw "Win7 CMake configure failed" }
            & $CmakeExe --build $BuildDir
            if ($LASTEXITCODE -ne 0) { throw "Win7 CMake build failed" }
        } finally {
            $env:PATH = $oldPath2
        }
    }

    Write-Host "[Win7 3/5] Staging Win7 files & deploying Qt 5.15.2 runtime..."
    if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
    New-Item -ItemType Directory -Force -Path $StageDir | Out-Null

    Copy-Item (Join-Path $BuildDir "CherryLinkDesktop.exe") -Destination $StageDir -Force
    Copy-Item $SidecarBin -Destination (Join-Path $StageDir "dap-sidecar.exe") -Force
    Copy-Item -Recurse (Join-Path $BuildDir "translations") -Destination $StageDir -Force
    Copy-Item -Recurse (Join-Path $BuildDir "db") -Destination $StageDir -Force
    Copy-Item -Recurse (Join-Path $BuildDir "drivers") -Destination $StageDir -Force

    $qt5Bin = Join-Path $Qt5Root "bin"
    $windeployqt5 = Join-Path $qt5Bin "windeployqt.exe"
    $oldPath3 = $env:PATH
    try {
        $env:PATH = "$qt5Bin;$Mingw810Bin;C:\Windows\System32;C:\Windows"
        & $windeployqt5 --compiler-runtime --no-translations --no-angle --no-opengl-sw (Join-Path $StageDir "CherryLinkDesktop.exe")
        if ($LASTEXITCODE -ne 0) { throw "Win7 windeployqt failed" }
    } finally {
        $env:PATH = $oldPath3
    }

    foreach ($dll in @("libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll")) {
        $src = Join-Path $Mingw810Bin $dll
        if (Test-Path $src) { Copy-Item $src -Destination $StageDir -Force }
    }
    Copy-Item (Join-Path $LibusbWin7Dir "MinGW64\dll\libusb-1.0.dll") -Destination $StageDir -Force
    foreach ($sslDll in @("libcrypto-1_1-x64.dll", "libssl-1_1-x64.dll")) {
        $src = Join-Path $OpenSsl11Bin $sslDll
        if (Test-Path $src) { Copy-Item $src -Destination $StageDir -Force }
    }

    Write-Host "[Win7 4/5] Running PE Windows 7 SP1 compatibility audit..."
    $auditPy = @"
import os, re, subprocess, sys
objdump, root = sys.argv[1], sys.argv[2]
bad_dlls = ('api-ms-win-crt-', 'api-ms-win-core-synch-l1-2-0.dll', 'api-ms-win-core-winrt-', 'ucrtbase.dll', 'bcryptprimitives.dll', 'd3d12.dll')
bad_apis = {'GetSystemTimePreciseAsFileTime','WaitOnAddress','WakeByAddressAll','WakeByAddressSingle','CreateFile2','GetDpiForWindow','GetDpiForSystem','SetProcessDpiAwarenessContext','GetThreadDescription','SetThreadDescription','ProcessPrng','RoGetActivationFactory','RoInitialize','GetCurrentPackageFullName','CopyFile2','AdjustWindowRectExForDpi','GetSystemMetricsForDpi','SetThreadInformation','SetProcessMitigationPolicy'}
errs, n = [], 0
for dp, _, fs in os.walk(root):
    for fn in sorted(fs):
        if not fn.lower().endswith(('.exe', '.dll')): continue
        fp = os.path.join(dp, fn)
        n += 1
        out = subprocess.check_output([objdump, '-p', fp], text=True, errors='ignore')
        maj = int(re.search(r'MajorSubsystemVersion\s+(\d+)', out).group(1))
        minv = int(re.search(r'MinorSubsystemVersion\s+(\d+)', out).group(1))
        if (maj, minv) > (6, 1): errs.append(f'{fp}: Subsystem {maj}.{minv}')
        for dll in re.findall(r'DLL Name:\s*(\S+)', out):
            if any(dll.lower().startswith(p) for p in bad_dlls): errs.append(f'{fp}: {dll}')
        for api in bad_apis:
            if re.search(r'\b' + api + r'\b', out): errs.append(f'{fp}: {api}')
print(f'WIN7_PE_AUDIT_CHECKED={n}')
if errs:
    print('\n'.join(errs))
    sys.exit(2)
print('WIN7_PE_AUDIT_OK')
"@
    python -c $auditPy $ObjdumpExe $StageDir
    if ($LASTEXITCODE -ne 0) { throw "Win7 PE audit failed!" }

    Write-Host "[Win7 5/5] Building NSIS installer: $OutExe..."
    $nsi = Join-Path $PSScriptRoot "installer.nsi"
    & $MakensisExe "/INPUTCHARSET" "UTF8" "/DAPP_VERSION_TAG=$VersionTag" "/DINCLUDE_WIN7_DRIVERS=1" "/DEDITION_LABEL=Win7" "/DDIST_DIR=$StageDir" "/DOUT_FILE=$OutExe" $nsi
    if ($LASTEXITCODE -ne 0) { throw "Win7 makensis failed" }
}

function Build-Win10Edition {
    $BuildDir = Join-Path $RepoRoot "build"
    $SidecarBin = Join-Path $RepoRoot "dap-sidecar\target\release\dap-sidecar.exe"
    $StageDir = Join-Path $StageBase "Win10"
    $OutExe = Join-Path $DistDir "CherryLinkDesktop-Win10-Setup-$VersionTag.exe"

    if (-not $SkipBuild) {
        Write-Host "[Win10 1/5] Building native Rust dap-sidecar..."
        Push-Location (Join-Path $RepoRoot "dap-sidecar")
        $oldPath = $env:PATH
        try {
            $env:PATH = "$Ucrt64Bin;C:\Windows\System32;C:\Windows"
            & (Join-Path $Ucrt64Bin "cargo.exe") build --release --offline
            if ($LASTEXITCODE -ne 0) { throw "Win10 cargo build failed" }
        } finally {
            Pop-Location -ErrorAction SilentlyContinue
            $env:PATH = $oldPath
        }

        Write-Host "[Win10 2/5] Building CherryLinkDesktop with Qt 6 (MSYS2 UCRT64)..."
        $oldPath2 = $env:PATH
        try {
            $env:PATH = "$Ucrt64Bin;C:\Windows\System32;C:\Windows"
            $win10CmakeArgs = @(
                "-S", $RepoRoot, "-B", $BuildDir, "-G", "Ninja",
                "-DCMAKE_MAKE_PROGRAM=$NinjaExe",
                "-DCMAKE_BUILD_TYPE=Release",
                "-DCHERRYLINK_QT_MAJOR=6",
                "-DCHERRYLINK_SIDECAR_BIN=$SidecarBin"
            )
            $localQwk = Join-Path $RepoRoot "build\_deps\qwindowkit-src"
            if (Test-Path $localQwk) { $win10CmakeArgs += "-DFETCHCONTENT_SOURCE_DIR_QWINDOWKIT=$localQwk" }
            & $CmakeExe @win10CmakeArgs
            if ($LASTEXITCODE -ne 0) { throw "Win10 CMake configure failed" }
            & $CmakeExe --build $BuildDir
            if ($LASTEXITCODE -ne 0) { throw "Win10 CMake build failed" }
        } finally {
            $env:PATH = $oldPath2
        }
    }

    Write-Host "[Win10 3/5] Staging Win10 files & deploying Qt 6 + MSYS2 runtime..."
    if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
    New-Item -ItemType Directory -Force -Path $StageDir | Out-Null

    Copy-Item (Join-Path $BuildDir "CherryLinkDesktop.exe") -Destination $StageDir -Force
    Copy-Item $SidecarBin -Destination (Join-Path $StageDir "dap-sidecar.exe") -Force
    Copy-Item -Recurse (Join-Path $BuildDir "translations") -Destination $StageDir -Force
    Copy-Item -Recurse (Join-Path $BuildDir "db") -Destination $StageDir -Force

    $windeployqt6 = Join-Path $Ucrt64Bin "windeployqt6.exe"
    $oldPath3 = $env:PATH
    try {
        $env:PATH = "$Ucrt64Bin;C:\Windows\System32;C:\Windows"
        & $windeployqt6 --no-translations --no-opengl-sw (Join-Path $StageDir "CherryLinkDesktop.exe")
        if ($LASTEXITCODE -ne 0) { throw "Win10 windeployqt6 failed" }
    } finally {
        $env:PATH = $oldPath3
    }

    # Ensure Qt6 TLS plugins for GitHub HTTPS self-update/firmware check
    $tlsSrc = "C:\msys64\ucrt64\share\qt6\plugins\tls"
    if (Test-Path $tlsSrc) {
        $tlsDst = Join-Path $StageDir "tls"
        New-Item -ItemType Directory -Force -Path $tlsDst | Out-Null
        foreach ($tlsDll in @("qopensslbackend.dll", "qschannelbackend.dll", "qcertonlybackend.dll")) {
            $p = Join-Path $tlsSrc $tlsDll
            if (Test-Path $p) { Copy-Item $p -Destination $tlsDst -Force }
        }
    }

    Write-Host "[Win10 4/5] Recursively collecting transitive MSYS2 UCRT64 DLLs..."
    $depPy = @"
import os, re, shutil, subprocess, sys
objdump, stage, ucrt_bin = sys.argv[1], sys.argv[2], sys.argv[3]

ucrt_map = {fn.lower(): os.path.join(ucrt_bin, fn)
            for fn in os.listdir(ucrt_bin) if fn.lower().endswith('.dll')}

queue = []
for dp, _, fs in os.walk(stage):
    for fn in fs:
        if fn.lower().endswith(('.exe', '.dll')):
            queue.append(os.path.join(dp, fn))

visited = set()
copied = []
while queue:
    fp = queue.pop(0)
    if fp in visited:
        continue
    visited.add(fp)
    out = subprocess.check_output([objdump, '-p', fp], text=True, errors='ignore')
    for dll in re.findall(r'DLL Name:\s*(\S+)', out):
        dl = dll.lower()
        if dl in ucrt_map:
            dst = os.path.join(stage, os.path.basename(ucrt_map[dl]))
            if not os.path.exists(dst):
                shutil.copy2(ucrt_map[dl], dst)
                copied.append(os.path.basename(dst))
                queue.append(dst)

sep = ', '
print('WIN10_TRANSITIVE_DLLS_COPIED=' + str(len(copied)) + ': ' + sep.join(sorted(copied)))
"@
    python -c $depPy $ObjdumpExe $StageDir $Ucrt64Bin
    if ($LASTEXITCODE -ne 0) { throw "Failed collecting Win10 transitive DLLs!" }

    # Double-check zero Win7 INFs exist in Win10 edition
    if (Test-Path (Join-Path $StageDir "drivers")) {
        Remove-Item -Recurse -Force (Join-Path $StageDir "drivers")
    }

    Write-Host "[Win10 5/5] Building NSIS installer: $OutExe..."
    $nsi = Join-Path $PSScriptRoot "installer.nsi"
    & $MakensisExe "/INPUTCHARSET" "UTF8" "/DAPP_VERSION_TAG=$VersionTag" "/DINCLUDE_WIN7_DRIVERS=0" "/DEDITION_LABEL=Win10" "/DDIST_DIR=$StageDir" "/DOUT_FILE=$OutExe" $nsi
    if ($LASTEXITCODE -ne 0) { throw "Win10 makensis failed" }
}

if ($Target -eq "Win7" -or $Target -eq "All") { Build-Win7Edition }
if ($Target -eq "Win10" -or $Target -eq "All") { Build-Win10Edition }

if (-not $KeepStage -and (Test-Path $StageBase)) {
    Remove-Item -Recurse -Force $StageBase -ErrorAction SilentlyContinue
}

Write-Host "Windows installer build completed:"
Get-ChildItem $DistDir -Filter "*Setup*.exe" | ForEach-Object {
    Write-Host ("  {0} ({1:N0} bytes)" -f $_.FullName, $_.Length)
}
