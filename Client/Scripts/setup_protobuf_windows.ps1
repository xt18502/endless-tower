<#
.SYNOPSIS
    Windows 一键准备 protobuf 运行时并生成网关 pb 代码（可顺带打开 bEnableProtobuf）。

.DESCRIPTION
    三种来源，按优先级：
      1. -ProtobufRoot：直接用已有的 protobuf 安装（含 include/google/protobuf、libprotobuf.lib、bin/protoc.exe），跳过 vcpkg；
      2. -VcpkgRoot / PATH 里的独立 vcpkg：classic 模式 vcpkg install protobuf:Triplet；
      3. VS2022 自带的 manifest-only vcpkg：临时目录写 vcpkg.json，补 baseline 后 install；
         manifest 失败会自动 clone + bootstrap 独立 vcpkg 到 Client\Source\ThirdParty\vcpkg，用 classic 重试。

    所有 vcpkg / bootstrap / protoc 输出通过 Tee-Object 追加到日志文件，失败时打印最后 40 行。

.PARAMETER ProtobufRoot
    已有 protobuf 安装根目录，例如 D:\grpc_install。要求 include\google\protobuf、libprotobuf.lib、bin\protoc.exe。

.PARAMETER VcpkgRoot
    独立 vcpkg 根目录（含 vcpkg.exe，或只有源码由脚本 bootstrap）。指定后走 classic 模式。

.PARAMETER Triplet
    vcpkg Triplet，默认 x64-windows（动态库，会复制 DLL）。

.PARAMETER Clean
    回滚：删运行时、pb 代码、manifest 临时目录，并把 bEnableProtobuf 改回 false。

.PARAMETER SkipGenerate
    只装依赖、不生成 pb 代码。

.PARAMETER EnableSwitch
    自动把 EndlessTower.Build.cs 的 bEnableProtobuf 改成 true。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -EnableSwitch

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -ProtobufRoot D:\grpc_install -EnableSwitch

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -Clean
#>
param(
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path,
    [string]$ProtobufRoot = "",
    [string]$VcpkgRoot = "",
    [string]$Triplet = "x64-windows",
    [switch]$Clean,
    [switch]$SkipGenerate,
    [switch]$EnableSwitch
)

$ErrorActionPreference = "Stop"

function Write-Step([string]$Message) {
    Write-Host ""
    Write-Host "==> $Message" -ForegroundColor Cyan
}

function Write-Ok([string]$Message) {
    Write-Host "    $Message" -ForegroundColor Green
}

function Write-Note([string]$Message) {
    Write-Host "    $Message" -ForegroundColor Yellow
}

$thirdPartyRoot = Join-Path $RepoRoot "Client\Source\ThirdParty\protobuf"
$standaloneVcpkgDir = Join-Path $RepoRoot "Client\Source\ThirdParty\vcpkg"
$buildCs = Join-Path $RepoRoot "Client\Source\EndlessTower\EndlessTower.Build.cs"
$generateScript = Join-Path $RepoRoot "Client\Scripts\generate_proto.ps1"
$binariesDir = Join-Path $RepoRoot "Client\Binaries\Win64"

$tempRoot = $env:TEMP
if (-not $tempRoot) {
    $tempRoot = Join-Path $RepoRoot "Client\Intermediate"
}
$manifestDir = Join-Path $tempRoot "EndlessTowerProtobufVcpkg"
$logFile = Join-Path $tempRoot "EndlessTowerProtobufSetup.log"

# region 通用工具

function Show-LogTail([int]$Count = 40) {
    Write-Note "---- 日志最后 $Count 行 ----"
    if (Test-Path $logFile) {
        Get-Content -Path $logFile -Tail $Count -ErrorAction SilentlyContinue | ForEach-Object {
            Write-Host "    $_" -ForegroundColor DarkGray
        }
    }
    else {
        Write-Note "日志文件不存在: $logFile"
    }
    Write-Note "完整日志: $logFile"
}

function Invoke-NativeLogged([string]$Exe, [string[]]$Arguments, [string]$WorkDir = "") {
    Write-Note "执行: $Exe $($Arguments -join ' ')"
    Add-Content -Path $logFile -Value "" -Encoding UTF8
    Add-Content -Path $logFile -Value "=== $(Get-Date -Format 'HH:mm:ss') $Exe $($Arguments -join ' ') (cwd=$WorkDir) ===" -Encoding UTF8

    $pushed = $false
    if ($WorkDir) {
        Push-Location $WorkDir
        $pushed = $true
    }
    try {
        & $Exe @Arguments 2>&1 | Tee-Object -FilePath $logFile -Append | Out-Host
        return $LASTEXITCODE
    }
    finally {
        if ($pushed) {
            Pop-Location
        }
    }
}

function Set-BuildSwitch([bool]$Enabled) {
    if (-not (Test-Path $buildCs)) {
        throw "找不到 Build.cs: $buildCs"
    }

    $text = [System.IO.File]::ReadAllText($buildCs)
    $pattern = 'bool\s+bEnableProtobuf\s*=\s*(true|false)\s*;'
    if ($text -notmatch $pattern) {
        throw "在 Build.cs 里找不到 bEnableProtobuf 定义，请手动修改: $buildCs"
    }

    $value = if ($Enabled) { "true" } else { "false" }
    $newText = [System.Text.RegularExpressions.Regex]::Replace($text, $pattern, "bool bEnableProtobuf = $value;")

    if ($newText -ne $text) {
        [System.IO.File]::WriteAllText($buildCs, $newText, (New-Object System.Text.UTF8Encoding($false)))
        Write-Ok "已把 bEnableProtobuf 设为 $value"
    }
    else {
        Write-Ok "bEnableProtobuf 已是 $value，无需修改"
    }
}

function Get-ProtocVersion([string]$ProtocExe) {
    $output = & $ProtocExe --version 2>&1
    if ($LASTEXITCODE -ne 0) {
        return $null
    }
    $text = ($output | Out-String).Trim()
    Add-Content -Path $logFile -Value "protoc --version => $text" -Encoding UTF8
    if ($text -match '(\d+)\.(\d+)(?:\.(\d+))?') {
        $patch = -1
        if ($Matches[3]) {
            $patch = [int]$Matches[3]
        }
        return @{ Major = [int]$Matches[1]; Minor = [int]$Matches[2]; Patch = $patch; Raw = $text }
    }
    return $null
}

# protobuf 版本编码：
#   3.x : PROTOBUF_VERSION = major*1000000 + minor*1000 + patch（如 3021012 -> 3.21.12）
#   6.x+: PROTOBUF_VERSION = runtimeMajor*1000000 + releaseMinor*1000 + patch（如 6033005 -> 发布号 33.5）
# 比较时统一成「发布主版本.发布次版本」，允许 patch 差异。
function Compare-ProtobufVersions($ProtocVersion, $HeaderVersion) {
    return ($ProtocVersion.Major -eq $HeaderVersion.ReleaseMajor) -and ($ProtocVersion.Minor -eq $HeaderVersion.ReleaseMinor)
}

function Get-HeaderVersion([string]$IncludeDir) {
    $candidates = @(
        (Join-Path $IncludeDir "google\protobuf\port_def.inc"),
        (Join-Path $IncludeDir "google\protobuf\stubs\common.h")
    )
    foreach ($candidate in $candidates) {
        if (-not (Test-Path $candidate)) {
            continue
        }
        $lines = Get-Content -Path $candidate -TotalCount 200 -ErrorAction SilentlyContinue
        foreach ($line in $lines) {
            if ($line -match 'define\s+(?:GOOGLE_)?PROTOBUF_VERSION\s+(\d+)') {
                $value = [int64]$Matches[1]
                $runtimeMajor = [int]($value / 1000000)
                $releaseMinor = [int](($value % 1000000) / 1000)
                $patch = [int]($value % 1000)

                if ($runtimeMajor -ge 4) {
                    # 6.33.5 这类编码：发布号是 releaseMinor.patch，不是运行时主版本
                    return @{
                        Raw = $value
                        RuntimeMajor = $runtimeMajor
                        ReleaseMajor = $releaseMinor
                        ReleaseMinor = $patch
                        Display = "$releaseMinor.$patch"
                    }
                }

                return @{
                    Raw = $value
                    RuntimeMajor = $runtimeMajor
                    ReleaseMajor = $runtimeMajor
                    ReleaseMinor = $releaseMinor
                    Display = "$runtimeMajor.$releaseMinor.$patch"
                }
            }
        }
    }
    return $null
}

function Install-FromLayout([string]$IncludeDir, [string[]]$LibPaths, [string[]]$DllPaths) {
    if (-not (Test-Path (Join-Path $IncludeDir "google\protobuf"))) {
        throw "缺少 protobuf 头文件: $IncludeDir\google\protobuf。下一步：确认目录布局（include\google\protobuf、libprotobuf.lib、bin\protoc.exe）"
    }

    $LibPaths = @($LibPaths | Where-Object { $_ -and (Test-Path $_) })
    if ($LibPaths.Count -eq 0) {
        throw "没有收集到任何 .lib。下一步：确认 -ProtobufRoot 下有 libprotobuf.lib，或改用 vcpkg 安装"
    }

    $hasCore = $false
    foreach ($path in $LibPaths) {
        if ((Split-Path $path -Leaf) -eq "libprotobuf.lib") {
            $hasCore = $true
        }
    }
    if (-not $hasCore) {
        throw "收集到的 .lib 里没有 libprotobuf.lib（Build.cs 至少要它）。下一步：确认 -ProtobufRoot 指向的是 protobuf 安装目录"
    }

    if (Test-Path $thirdPartyRoot) {
        Remove-Item -Recurse -Force $thirdPartyRoot
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $thirdPartyRoot "include") | Out-Null
    New-Item -ItemType Directory -Force -Path (Join-Path $thirdPartyRoot "lib\win64") | Out-Null
    Copy-Item -Path (Join-Path $IncludeDir "*") -Destination (Join-Path $thirdPartyRoot "include") -Recurse -Force
    foreach ($libPath in $LibPaths) {
        Copy-Item $libPath (Join-Path $thirdPartyRoot "lib\win64") -Force
    }
    Write-Ok "已复制头文件与 $($LibPaths.Count) 个 .lib（含 absl_* 依赖）"

    $DllPaths = @($DllPaths | Where-Object { $_ -and (Test-Path $_) })
    if ($DllPaths.Count -gt 0) {
        New-Item -ItemType Directory -Force -Path $binariesDir | Out-Null
        foreach ($dllPath in $DllPaths) {
            Copy-Item $dllPath $binariesDir -Force
        }
        Write-Note "已把 $($DllPaths.Count) 个 DLL 复制到 Client\Binaries\Win64（打包发布时也要带上）"
    }

    $expected = @(
        (Join-Path $thirdPartyRoot "include\google\protobuf\message.h"),
        (Join-Path $thirdPartyRoot "lib\win64\libprotobuf.lib")
    )
    foreach ($file in $expected) {
        if (-not (Test-Path $file)) {
            throw "复制后仍缺少: $file（Build.cs 只认 libprotobuf.lib，检查源目录库名）"
        }
    }
    Write-Ok "Build.cs 需要的布局已就位"
}

# endregion

# region 回滚

if ($Clean) {
    Write-Step "回滚：删除 protobuf 运行时、pb 代码与 manifest 临时目录"

    foreach ($path in @($thirdPartyRoot, $manifestDir)) {
        if ($path -and (Test-Path $path)) {
            Remove-Item -Recurse -Force $path
            Write-Ok "已删除 $path"
        }
        else {
            Write-Ok "不存在，跳过: $path"
        }
    }

    if (Test-Path $generateScript) {
        try {
            & $generateScript -Clean -RepoRoot $RepoRoot
        }
        catch {
            throw "调用 generate_proto.ps1 -Clean 失败: $($_.Exception.Message)"
        }
    }

    Set-BuildSwitch -Enabled $false

    if (Test-Path $standaloneVcpkgDir) {
        Write-Note "独立 vcpkg 工具目录保留未删（可复用）: $standaloneVcpkgDir"
    }

    Write-Host ""
    Write-Ok "回滚完成：工程回到「不装 protobuf 也能编译」的默认状态"
    return
}

# endregion

# region vcpkg 定位与安装

function Find-PathVcpkg {
    $command = Get-Command "vcpkg" -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }
    return $null
}

function Find-VsVcpkg {
    $candidates = New-Object System.Collections.Generic.List[string]

    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $installPaths = & $vswhere -latest -products * -property installationPath
        foreach ($path in @($installPaths)) {
            if ($path) {
                $candidates.Add((Join-Path $path "VC\vcpkg\vcpkg.exe"))
            }
        }
    }

    $candidates.Add("C:\Program Files\Microsoft Visual Studio\2022\Community\VC\vcpkg\vcpkg.exe")
    $candidates.Add("C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\vcpkg\vcpkg.exe")
    $candidates.Add("C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\vcpkg\vcpkg.exe")

    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) {
            return $candidate
        }
    }
    return $null
}

function Ensure-StandaloneVcpkg([string]$Dir) {
    $exe = Join-Path $Dir "vcpkg.exe"
    if (Test-Path $exe) {
        return $exe
    }

    if (-not (Get-Command "git" -ErrorAction SilentlyContinue)) {
        throw "需要 git 克隆独立 vcpkg，但 PATH 里没有 git。下一步：安装 Git for Windows，或准备一份 classic vcpkg 用 -VcpkgRoot 指定；也可以改用 -ProtobufRoot 直接复用已有 protobuf 安装"
    }

    New-Item -ItemType Directory -Force -Path $Dir | Out-Null

    if (-not (Test-Path (Join-Path $Dir "bootstrap-vcpkg.bat"))) {
        Write-Step "克隆独立 vcpkg 到 $Dir"
        $exit = Invoke-NativeLogged -Exe "git" -Arguments @("clone", "--depth", "1", "https://github.com/microsoft/vcpkg", $Dir)
        if ($exit -ne 0) {
            Show-LogTail 40
            throw "git clone vcpkg 失败（退出码 $exit）。下一步：检查网络/代理（git config --global http.proxy http://127.0.0.1:7890），或手动克隆后重跑；网络受限时也可用 -ProtobufRoot 复用已有 protobuf"
        }
    }

    Write-Step "bootstrap vcpkg"
    $boot = Join-Path $Dir "bootstrap-vcpkg.bat"
    $exit = Invoke-NativeLogged -Exe $boot -Arguments @()
    if ($exit -ne 0) {
        Show-LogTail 40
        throw "bootstrap-vcpkg.bat 失败（退出码 $exit）。下一步：以管理员身份重跑本脚本；或手动执行该 bat 查看报错；网络受限时可用 -ProtobufRoot"
    }

    if (-not (Test-Path $exe)) {
        throw "bootstrap 完成但没找到 $exe。下一步：以管理员身份重跑，或手动执行该目录下的 bootstrap-vcpkg.bat"
    }

    return $exe
}

function Write-Manifest([string]$Dir) {
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $manifestFile = Join-Path $Dir "vcpkg.json"
    $json = @'
{
  "name": "endless-tower-protobuf-deps",
  "version-string": "1.0.0",
  "dependencies": [
    "protobuf"
  ]
}
'@
    [System.IO.File]::WriteAllText($manifestFile, $json, (New-Object System.Text.UTF8Encoding($false)))
    return $manifestFile
}

function Install-Manifest([string]$VcpkgExe, [string]$Dir, [string]$TargetTriplet) {
    $manifestFile = Write-Manifest $Dir
    Write-Note "manifest: $manifestFile"

    # 先补 baseline，缺 baseline 是 VS 自带 vcpkg 最常见的失败原因
    $baselineExit = Invoke-NativeLogged -Exe $VcpkgExe -Arguments @("x-update-baseline", "--add-initial-baseline") -WorkDir $Dir
    if ($baselineExit -ne 0) {
        Write-Note "x-update-baseline 失败（退出码 $baselineExit），继续尝试 install（旧版 vcpkg 可能不支持该子命令）"
    }
    else {
        Write-Ok "已写入 builtin-baseline"
    }

    $exit = Invoke-NativeLogged -Exe $VcpkgExe -Arguments @("install", "--triplet", $TargetTriplet) -WorkDir $Dir
    if ($exit -ne 0) {
        Show-LogTail 40
        throw "manifest 模式安装失败（退出码 $exit）。下一步：重跑本脚本会自动改用独立 vcpkg；或手动指定 -VcpkgRoot；网络受限时可用 -ProtobufRoot；也可查看日志后手动 cd 到 $Dir 执行 vcpkg install"
    }

    $installed = $null
    if ($env:VCPKG_INSTALLED_DIR) {
        $candidate = Join-Path $env:VCPKG_INSTALLED_DIR $TargetTriplet
        if (Test-Path $candidate) {
            $installed = $candidate
        }
    }
    if (-not $installed) {
        $candidate = Join-Path $Dir "vcpkg_installed\$TargetTriplet"
        if (Test-Path $candidate) {
            $installed = $candidate
        }
    }
    if (-not $installed) {
        throw "manifest 安装完成但找不到 vcpkg_installed\$TargetTriplet。下一步：检查 $Dir\vcpkg_installed 是否生成，或改用 -VcpkgRoot / -ProtobufRoot"
    }

    return $installed
}

function Install-Classic([string]$VcpkgExe, [string]$TargetTriplet) {
    $exit = Invoke-NativeLogged -Exe $VcpkgExe -Arguments @("install", "protobuf:$TargetTriplet")
    if ($exit -ne 0) {
        Show-LogTail 40
        throw "classic 模式安装失败（退出码 $exit）。下一步：确认 VS2022 已装 C++ 桌面工作负载与 Windows SDK；检查网络/代理；或改用 -ProtobufRoot 复用已有安装"
    }

    $root = Split-Path $VcpkgExe -Parent
    return (Join-Path $root "installed\$TargetTriplet")
}

# endregion

Write-Step "检查仓库结构"
foreach ($required in @($buildCs, $generateScript)) {
    if (-not (Test-Path $required)) {
        throw "仓库结构不对，缺少: $required`n（用 -RepoRoot 指定仓库根目录，当前是 $RepoRoot）"
    }
}
Write-Ok "仓库根目录: $RepoRoot"
Write-Ok "日志文件: $logFile"

$installMode = ""
$protoc = $null
$includeDir = $null
$libPaths = @()
$dllPaths = @()
$installedRoot = $null
$vcpkgExe = $null

if ($ProtobufRoot) {
    Write-Step "使用已有 protobuf 安装: $ProtobufRoot"
    if (-not (Test-Path $ProtobufRoot)) {
        throw "指定的 -ProtobufRoot 不存在: $ProtobufRoot。下一步：确认路径，或改用 vcpkg 安装"
    }

    $installMode = "existing"
    $includeDir = Join-Path $ProtobufRoot "include"

    $libFile = Get-ChildItem -Path $ProtobufRoot -Filter "libprotobuf.lib" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $libFile) {
        throw "在 $ProtobufRoot 下找不到 libprotobuf.lib。下一步：确认这是 protobuf 的安装目录（应包含 include\google\protobuf 与 libprotobuf.lib）"
    }

    # protobuf 4+/33.x 需要 absl_* 等同目录静态库，这里一并收集（去重按文件名）
    $libPaths = @(Get-ChildItem -Path $ProtobufRoot -Filter "*.lib" -Recurse -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^(libprotobuf|absl_|utf8_|libupb)' } |
        Sort-Object Name -Unique |
        ForEach-Object { $_.FullName })
    $dllPaths = @(Get-ChildItem -Path $ProtobufRoot -Filter "*.dll" -Recurse -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^(libprotobuf|absl_|utf8_)' } |
        Sort-Object Name -Unique |
        ForEach-Object { $_.FullName })
    Write-Ok "include: $includeDir"
    Write-Ok "lib: $($libPaths.Count) 个（含 absl_*）"
    Write-Ok "dll: $($dllPaths.Count) 个"

    $protocFile = Get-ChildItem -Path $ProtobufRoot -Filter "protoc.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($protocFile) {
        $protoc = $protocFile.FullName
    }
    else {
        $command = Get-Command "protoc" -ErrorAction SilentlyContinue
        if ($command) {
            $protoc = $command.Source
        }
    }
    if (-not $protoc) {
        throw "在 $ProtobufRoot 下找不到 protoc.exe（bin\protoc.exe），PATH 里也没有。下一步：把 protoc.exe 放进 $ProtobufRoot\bin，或用 -SkipGenerate 跳过生成"
    }
    Write-Ok "protoc: $protoc"
}
else {
    Write-Step "定位 vcpkg"
    if ($VcpkgRoot) {
        $vcpkgExe = Ensure-StandaloneVcpkg $VcpkgRoot
        $installMode = "classic"
        Write-Ok "使用 -VcpkgRoot 指定的 vcpkg: $vcpkgExe"
    }
    else {
        $pathVcpkg = Find-PathVcpkg
        if ($pathVcpkg) {
            $vcpkgExe = $pathVcpkg
            $installMode = "classic"
            Write-Ok "使用 PATH 里的 vcpkg: $vcpkgExe"
        }
        else {
            $vsVcpkg = Find-VsVcpkg
            if ($vsVcpkg) {
                $vcpkgExe = $vsVcpkg
                $installMode = "manifest"
                Write-Ok "使用 VS2022 自带的 vcpkg（manifest 模式）: $vcpkgExe"
            }
        }
    }

    if (-not $vcpkgExe) {
        Write-Note "没有找到可用的 vcpkg，自动准备独立 vcpkg: $standaloneVcpkgDir"
        $vcpkgExe = Ensure-StandaloneVcpkg $standaloneVcpkgDir
        $installMode = "classic"
    }

    Write-Step "安装 protobuf:$Triplet（模式: $installMode）"
    if ($installMode -eq "manifest") {
        try {
            $installedRoot = Install-Manifest $vcpkgExe $manifestDir $Triplet
            Write-Ok "manifest 安装完成: $installedRoot"
        }
        catch {
            Write-Note "manifest 模式失败: $($_.Exception.Message)"
            Write-Note "改用独立 vcpkg（classic 模式）重试"
            $vcpkgExe = Ensure-StandaloneVcpkg $standaloneVcpkgDir
            $installMode = "classic"
            $installedRoot = Install-Classic $vcpkgExe $Triplet
            Write-Ok "classic 安装完成: $installedRoot"
        }
    }
    else {
        $installedRoot = Install-Classic $vcpkgExe $Triplet
        Write-Ok "classic 安装完成: $installedRoot"
    }

    $includeDir = Join-Path $installedRoot "include"
    $libPaths = @(Get-ChildItem -Path (Join-Path $installedRoot "lib") -Filter "*.lib" -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    $dllPaths = @(Get-ChildItem -Path (Join-Path $installedRoot "bin") -Filter "*.dll" -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
}

Write-Step "复制运行时到 Client\Source\ThirdParty\protobuf"
Install-FromLayout -IncludeDir $includeDir -LibPaths $libPaths -DllPaths $dllPaths

$versionFile = Join-Path $thirdPartyRoot "VERSION.txt"
@(
    "triplet=$Triplet",
    "mode=$installMode",
    "vcpkg=$vcpkgExe",
    "protobufRoot=$ProtobufRoot",
    "installedRoot=$installedRoot",
    "installedAt=$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
) | Set-Content -Path $versionFile -Encoding UTF8
Write-Ok "已写入 $versionFile"

if (-not $protoc) {
    Write-Step "定位 protoc"
    $protocCandidates = @()
    if ($installedRoot) {
        $protocCandidates += (Join-Path $installedRoot "tools\protobuf\protoc.exe")
    }
    if ($vcpkgExe) {
        $protocCandidates += (Join-Path (Split-Path $vcpkgExe -Parent) "downloads\tools\protobuf\protoc.exe")
    }
    foreach ($candidate in $protocCandidates) {
        if ($candidate -and (Test-Path $candidate)) {
            $protoc = $candidate
            break
        }
    }
    if (-not $protoc) {
        $command = Get-Command "protoc" -ErrorAction SilentlyContinue
        if ($command) {
            $protoc = $command.Source
        }
    }
    if (-not $protoc) {
        throw "找不到 protoc。下一步：安装 protoc 3.x 后执行 generate_proto.ps1 -Protoc 指定绝对路径；或重跑本脚本加 -SkipGenerate"
    }
    Write-Ok "protoc: $protoc"
}

Write-Step "校验 protoc 与头文件版本"
$protocVersion = Get-ProtocVersion $protoc
$headerVersion = Get-HeaderVersion (Join-Path $thirdPartyRoot "include")
if ($protocVersion -and $headerVersion) {
    Write-Ok "protoc: $($protocVersion.Raw)"
    Write-Ok "headers: PROTOBUF_VERSION=$($headerVersion.Raw) -> 发布号 $($headerVersion.Display)（运行时主版本 $($headerVersion.RuntimeMajor)）"
    if (-not (Compare-ProtobufVersions $protocVersion $headerVersion)) {
        $mismatch = "protoc 与头文件版本不一致（protoc $($protocVersion.Major).$($protocVersion.Minor) vs headers $($headerVersion.Display)）"
        if ($ProtobufRoot) {
            throw "$mismatch。下一步：换一个 protoc 与 include 同版本的 -ProtobufRoot，或把匹配的 protoc.exe 放到该目录 bin 下"
        }
        Write-Note "$mismatch（vcpkg 的 protoc 可能与头文件不同版本，生成后若编译报错请换成同版本 protoc）"
    }
    else {
        Write-Ok "版本一致（只比较发布主/次版本，允许 patch 差异）"
    }
}
else {
    Write-Note "无法解析 protoc/头文件版本，跳过一致性校验"
}

if ($SkipGenerate) {
    Write-Note "按 -SkipGenerate 跳过 pb 代码生成"
}
else {
    Write-Step "生成网关 pb 代码（Server\Common\proto -> Private\ProtoGen）"
    try {
        & $generateScript -Protoc $protoc -RepoRoot $RepoRoot
    }
    catch {
        Show-LogTail 20
        throw "generate_proto.ps1 失败: $($_.Exception.Message)。下一步：确认 Server\Common\proto 下 10 份 .proto 存在；手动执行生成脚本看详细报错；日志见 $logFile"
    }
    Write-Ok "pb 代码已生成"
}

if ($EnableSwitch) {
    Write-Step "打开编译开关"
    Set-BuildSwitch -Enabled $true
}

Write-Host ""
Write-Host "接下来：" -ForegroundColor Cyan
if (-not $EnableSwitch) {
    Write-Host "  1) 打开 $buildCs"
    Write-Host "     把 bool bEnableProtobuf = false; 改成 true（或重跑本脚本加 -EnableSwitch 自动改）"
}
Write-Host "  2) 右键 EndlessTower.uproject -> Generate Visual Studio project files"
Write-Host "  3) 编译 EndlessTowerEditor Win64 Development，启动编辑器"
Write-Host "     日志出现 gateway hello 即已接通 ws://127.0.0.1:8000"
Write-Host ""
Write-Host "完整安装日志: $logFile" -ForegroundColor DarkGray
Write-Host "回滚：powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -Clean" -ForegroundColor DarkGray
Write-Host "注意：本脚本未在 UE/vcpkg 环境中实测（编写环境无 Windows），失败时请把日志最后 40 行贴出来。" -ForegroundColor DarkGray
