<#
.SYNOPSIS
    Windows 一键准备 protobuf 运行时并生成网关 pb 代码（可顺带打开 bEnableProtobuf）。

.DESCRIPTION
    流程：
      1. 找 vcpkg：-VcpkgRoot 指定 > PATH 里的独立 vcpkg > VS2022 自带的（manifest-only）；
      2. VS 自带 vcpkg 只支持 manifest 模式：在临时目录写 vcpkg.json，执行
         vcpkg install --triplet x64-windows，从 vcpkg_installed 目录取产物；
      3. manifest 失败（baseline/registry/网络等）时，自动把独立 vcpkg 克隆到
         Client\Source\ThirdParty\vcpkg 并 bootstrap，用 classic 模式重试；
      4. 复制 include/lib 到 Client\Source\ThirdParty\protobuf（动态 Triplet 额外复制 DLL）；
      5. 用 vcpkg 的 protoc 调 generate_proto.ps1 生成 Private\ProtoGen；
      6. 提示打开 bEnableProtobuf，或加 -EnableSwitch 直接改。

    幂等：重复执行会重建 manifest 目录、覆盖复制、重新生成。
    回滚：-Clean 删除运行时、生成物、manifest 临时目录，并把开关改回 false。

.PARAMETER VcpkgRoot
    独立 vcpkg 的根目录（含 vcpkg.exe，或只有源码由脚本 bootstrap）。指定后走 classic 模式。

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
    powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -Clean
#>
param(
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path,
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

# region 开关读写

function Set-BuildSwitch([bool]$Enabled) {
    if (-not (Test-Path $buildCs)) {
        throw "找不到 Build.cs: $buildCs"
    }

    # UTF-8 无 BOM 读写，避免破坏中文注释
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
        Write-Note "独立的 vcpkg 工具目录保留未删（可复用）：$standaloneVcpkgDir"
    }

    Write-Host ""
    Write-Ok "回滚完成：工程回到「不装 protobuf 也能编译」的默认状态（网关调用返回 -11 未启用）"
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
        throw @"
需要 git 来克隆独立 vcpkg，但 PATH 里没有 git。下一步：
  A. 安装 Git for Windows: https://git-scm.com/download/win
  B. 或手动准备一份 classic vcpkg，然后用参数指定：
     powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -VcpkgRoot "C:\vcpkg"
"@
    }

    New-Item -ItemType Directory -Force -Path $Dir | Out-Null

    if (-not (Test-Path (Join-Path $Dir "bootstrap-vcpkg.bat"))) {
        Write-Step "克隆独立 vcpkg 到 $Dir（只需一次）"
        & git clone --depth 1 https://github.com/microsoft/vcpkg $Dir
        if ($LASTEXITCODE -ne 0) {
            throw @"
git clone vcpkg 失败（退出码 $LASTEXITCODE）。下一步：
  - 检查网络/代理，或手动执行：
    git clone --depth 1 https://github.com/microsoft/vcpkg "$Dir"
    "$Dir\bootstrap-vcpkg.bat"
    然后重跑本脚本
"@
        }
    }

    Write-Step "bootstrap vcpkg"
    & (Join-Path $Dir "bootstrap-vcpkg.bat")
    if ($LASTEXITCODE -ne 0) {
        throw @"
bootstrap-vcpkg.bat 失败（退出码 $LASTEXITCODE）。下一步：
  - 以管理员身份打开 PowerShell 后重跑本脚本；
  - 或手动执行 "$Dir\bootstrap-vcpkg.bat" 看详细报错
"@
    }

    if (-not (Test-Path $exe)) {
        throw "bootstrap 完成但没找到 $exe。下一步：以管理员身份重跑本脚本，或手动执行该目录下的 bootstrap-vcpkg.bat"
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
    # JSON 用 UTF-8 无 BOM 写入，避免解析失败
    [System.IO.File]::WriteAllText($manifestFile, $json, (New-Object System.Text.UTF8Encoding($false)))
    return $manifestFile
}

function Install-Manifest([string]$VcpkgExe, [string]$Dir, [string]$TargetTriplet) {
    $manifestFile = Write-Manifest $Dir
    Write-Note "manifest: $manifestFile"

    Push-Location $Dir
    try {
        & $VcpkgExe install "--triplet" $TargetTriplet
        $exitCode = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }

    if ($exitCode -ne 0) {
        throw @"
manifest 模式安装失败（退出码 $exitCode）。下一步：
  A. 重跑本脚本，会自动改用独立 vcpkg（classic 模式）；
  B. 或手动指定独立 vcpkg：
     powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -VcpkgRoot "C:\vcpkg"
  C. 若报 baseline/registry 相关错误，在 $Dir\vcpkg.json 里补 "builtin-baseline" 后手动执行：
     cd "$Dir"; & "$VcpkgExe" install --triplet $TargetTriplet
"@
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
        throw "manifest 安装完成但找不到 vcpkg_installed\$TargetTriplet。下一步：检查 $Dir 下的 vcpkg_installed 目录是否生成"
    }

    return $installed
}

function Install-Classic([string]$VcpkgExe, [string]$TargetTriplet) {
    & $VcpkgExe install "protobuf:$TargetTriplet"
    if ($LASTEXITCODE -ne 0) {
        throw @"
classic 模式安装失败（退出码 $LASTEXITCODE）。常见原因：
  - 没有 VS2022「使用 C++ 的桌面开发」工作负载 / Windows SDK；
  - 网络/代理问题，vcpkg 下载失败；
  - Triplet 拼写错误（当前: $TargetTriplet）。
下一步：手动执行 "$VcpkgExe" install "protobuf:$TargetTriplet" 查看详细报错
"@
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

Write-Step "定位 vcpkg"
$vcpkgExe = $null
$installMode = ""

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
    Write-Note "没有找到可用的 vcpkg，自动准备独立 vcpkg：$standaloneVcpkgDir"
    $vcpkgExe = Ensure-StandaloneVcpkg $standaloneVcpkgDir
    $installMode = "classic"
}

Write-Step "安装 protobuf:$Triplet（模式: $installMode）"
$installedRoot = $null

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

$srcInclude = Join-Path $installedRoot "include"
$srcLib = Join-Path $installedRoot "lib"
$srcBin = Join-Path $installedRoot "bin"

if (-not (Test-Path (Join-Path $srcInclude "google\protobuf"))) {
    throw @"
安装目录里没有 protobuf 头文件: $srcInclude\google\protobuf
下一步：
  - 确认 Triplet：当前 $Triplet
  - manifest 模式请检查 $manifestDir\vcpkg_installed\$Triplet
  - 清掉缓存重装：删除 "$manifestDir" 后重跑本脚本
"@
}

$libFiles = @(Get-ChildItem -Path $srcLib -Filter "*.lib" -ErrorAction SilentlyContinue)
if ($libFiles.Count -eq 0) {
    throw "安装目录里没有 .lib: $srcLib。下一步：删除 manifest 目录 $manifestDir 后重跑，或换 -Triplet x64-windows"
}

Write-Step "复制运行时到 Client\Source\ThirdParty\protobuf"
if (Test-Path $thirdPartyRoot) {
    Remove-Item -Recurse -Force $thirdPartyRoot
}
New-Item -ItemType Directory -Force -Path (Join-Path $thirdPartyRoot "include") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $thirdPartyRoot "lib\win64") | Out-Null
Copy-Item -Path (Join-Path $srcInclude "*") -Destination (Join-Path $thirdPartyRoot "include") -Recurse -Force
foreach ($lib in $libFiles) {
    Copy-Item $lib.FullName (Join-Path $thirdPartyRoot "lib\win64") -Force
}
Write-Ok "已复制头文件与 $($libFiles.Count) 个 .lib"

if (Test-Path $srcBin) {
    $dlls = @(Get-ChildItem -Path $srcBin -Filter "*.dll" -ErrorAction SilentlyContinue)
    if ($dlls.Count -gt 0) {
        New-Item -ItemType Directory -Force -Path $binariesDir | Out-Null
        foreach ($dll in $dlls) {
            Copy-Item $dll.FullName $binariesDir -Force
        }
        Write-Note "动态 Triplet：已把 $($dlls.Count) 个 DLL 复制到 Client\Binaries\Win64（打包发布时也要带上）"
    }
}

$expectedFiles = @(
    (Join-Path $thirdPartyRoot "include\google\protobuf\message.h"),
    (Join-Path $thirdPartyRoot "lib\win64\libprotobuf.lib")
)
foreach ($file in $expectedFiles) {
    if (-not (Test-Path $file)) {
        throw "复制后仍缺少: $file（Build.cs 只认 libprotobuf.lib，检查 vcpkg Triplet 产出的库名）"
    }
}
Write-Ok "Build.cs 需要的布局已就位"

$versionFile = Join-Path $thirdPartyRoot "VERSION.txt"
@(
    "triplet=$Triplet",
    "mode=$installMode",
    "vcpkg=$vcpkgExe",
    "installedRoot=$installedRoot",
    "installedAt=$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
) | Set-Content -Path $versionFile -Encoding UTF8
Write-Ok "已写入 $versionFile"

Write-Step "定位 protoc"
$protocCandidates = @(
    (Join-Path $installedRoot "tools\protobuf\protoc.exe"),
    (Join-Path (Split-Path $vcpkgExe -Parent) "downloads\tools\protobuf\protoc.exe")
)
$protoc = $null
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
    throw @"
找不到 protoc。下一步：
  A. 手动安装 protoc 3.x 后执行：
     powershell -ExecutionPolicy Bypass -File Client\Scripts\generate_proto.ps1 -Protoc "C:\tools\protoc\bin\protoc.exe"
  B. 或重跑本脚本加 -SkipGenerate 跳过生成，先编译验证运行库
  C. 期望位置：$installedRoot\tools\protobuf\protoc.exe
"@
}
Write-Ok "protoc: $protoc"

if ($SkipGenerate) {
    Write-Note "按 -SkipGenerate 跳过 pb 代码生成"
}
else {
    Write-Step "生成网关 pb 代码（Server\Common\proto -> Private\ProtoGen）"
    try {
        & $generateScript -Protoc $protoc -RepoRoot $RepoRoot
    }
    catch {
        throw "generate_proto.ps1 失败: $($_.Exception.Message)。下一步：确认 Server\Common\proto 下 10 份 .proto 存在，并手动执行生成脚本看详细报错"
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
Write-Host "回滚（删运行时 + 生成物 + 关开关）：" -ForegroundColor DarkGray
Write-Host "  powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -Clean" -ForegroundColor DarkGray
Write-Host "注意：本脚本未在 UE/vcpkg 环境中实测（编写环境无 Windows），首次运行请留意 Triplet 与 vcpkg 版本。" -ForegroundColor DarkGray
