<#
.SYNOPSIS
    Windows 一键准备 protobuf 运行时并生成网关 pb 代码（可顺带打开 bEnableProtobuf）。

.DESCRIPTION
    流程：
      1. 定位 vcpkg（优先 VS2022 自带的 VC\vcpkg；找不到会提示安装方式）；
      2. vcpkg install protobuf 目标包（默认 x64-windows，已装过会秒过）；
      3. 把 installed\Triplet\include 与 lib\*.lib 复制到
         Client\Source\ThirdParty\protobuf\{include,lib\win64}（EndlessTower.Build.cs 按此布局接线）；
         动态 Triplet 额外把 bin\*.dll 复制到 Client\Binaries\Win64；
      4. 用 vcpkg 的 protoc 调 generate_proto.ps1，生成 Private\ProtoGen\*.pb.cc；
      5. 打印打开网关开关（bool bEnableProtobuf）的下一步，或加 -EnableSwitch 直接改好。

    幂等：重复执行会重新安装/覆盖复制/重新生成，不会产生重复文件。
    回滚：-Clean 删除 ThirdParty\protobuf、ProtoGen，并把 bEnableProtobuf 改回 false。

.PARAMETER VcpkgRoot
    vcpkg 根目录（含 vcpkg.exe）。不传则自动查找。

.PARAMETER Triplet
    vcpkg Triplet，默认 x64-windows（动态库，会复制 DLL）。
    想要纯静态链接可传 x64-windows-static（此时不产生 DLL，但 lib 名可能不同，Build.cs 只认 libprotobuf.lib）。

.PARAMETER Clean
    回滚：删掉复制的运行时、生成的 pb 代码，并关闭 bEnableProtobuf。

.PARAMETER SkipGenerate
    只装依赖、不生成 pb 代码。

.PARAMETER EnableSwitch
    自动把 EndlessTower.Build.cs 的 bEnableProtobuf 改成 true（默认只提示，不改文件）。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1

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
$buildCs = Join-Path $RepoRoot "Client\Source\EndlessTower\EndlessTower.Build.cs"
$generateScript = Join-Path $RepoRoot "Client\Scripts\generate_proto.ps1"
$binariesDir = Join-Path $RepoRoot "Client\Binaries\Win64"

# region 开关读写

function Set-BuildSwitch([bool]$Enabled) {
    if (-not (Test-Path $buildCs)) {
        throw "找不到 Build.cs: $buildCs"
    }

    # 用 UTF-8 无 BOM 读写，避免中文注释被 PowerShell 5.1 的默认编码破坏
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
    Write-Step "回滚：删除 protobuf 运行时与生成的 pb 代码"

    if (Test-Path $thirdPartyRoot) {
        Remove-Item -Recurse -Force $thirdPartyRoot
        Write-Ok "已删除 $thirdPartyRoot"
    }
    else {
        Write-Ok "运行时目录不存在，跳过: $thirdPartyRoot"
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

    Write-Host ""
    Write-Ok "回滚完成：工程回到「不装 protobuf 也能编译」的默认状态（网关调用返回 -11 未启用）"
    return
}

# endregion

# region vcpkg 定位

function Find-Vcpkg([string]$ExplicitRoot) {
    if ($ExplicitRoot) {
        $exe = Join-Path $ExplicitRoot "vcpkg.exe"
        if (Test-Path $exe) {
            return $exe
        }
        throw "指定的 -VcpkgRoot 下没有 vcpkg.exe: $ExplicitRoot"
    }

    $candidates = New-Object System.Collections.Generic.List[string]

    # 1) PATH 里的 vcpkg
    $command = Get-Command "vcpkg" -ErrorAction SilentlyContinue
    if ($command) {
        $candidates.Add($command.Source)
    }

    # 2) VS2022 自带的 vcpkg（vswhere 定位安装路径）
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $installPaths = & $vswhere -latest -products * -property installationPath
        foreach ($path in @($installPaths)) {
            if ($path) {
                $candidates.Add((Join-Path $path "VC\vcpkg\vcpkg.exe"))
            }
        }
    }

    # 3) 常见独立安装位置兜底
    $candidates.Add("C:\Program Files\Microsoft Visual Studio\2022\Community\VC\vcpkg\vcpkg.exe")
    $candidates.Add("C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\vcpkg\vcpkg.exe")
    $candidates.Add("C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\vcpkg\vcpkg.exe")
    $candidates.Add("C:\vcpkg\vcpkg.exe")
    $candidates.Add((Join-Path $env:USERPROFILE "vcpkg\vcpkg.exe"))

    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) {
            return $candidate
        }
    }

    return $null
}

function Try-BootstrapVcpkg([string]$Root) {
    if (-not $Root) {
        return $null
    }
    $bootstrap = Join-Path $Root "bootstrap-vcpkg.bat"
    if (-not (Test-Path $bootstrap)) {
        return $null
    }

    Write-Note "在 $Root 下发现 vcpkg 源码但缺少 vcpkg.exe，执行 bootstrap-vcpkg.bat"
    & $bootstrap
    if ($LASTEXITCODE -ne 0) {
        throw "bootstrap-vcpkg.bat 失败（退出码 $LASTEXITCODE）：$bootstrap"
    }

    $exe = Join-Path $Root "vcpkg.exe"
    if (Test-Path $exe) {
        return $exe
    }
    return $null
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
$vcpkgExe = Find-Vcpkg $VcpkgRoot

if (-not $vcpkgExe) {
    # 找到源码但没编译时，自动 bootstrap 一次
    $bootstrapRoots = @()
    if ($VcpkgRoot) { $bootstrapRoots += $VcpkgRoot }
    $bootstrapRoots += "C:\vcpkg"
    $bootstrapRoots += (Join-Path $env:USERPROFILE "vcpkg")

    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $installPaths = & $vswhere -latest -products * -property installationPath
        foreach ($path in @($installPaths)) {
            if ($path) {
                $bootstrapRoots += (Join-Path $path "VC\vcpkg")
            }
        }
    }

    foreach ($root in $bootstrapRoots) {
        $vcpkgExe = Try-BootstrapVcpkg $root
        if ($vcpkgExe) {
            break
        }
    }
}

if (-not $vcpkgExe) {
    throw @"
找不到 vcpkg.exe。二选一：

  A. 用 VS2022 自带的（推荐）
     Visual Studio Installer -> 修改 -> 单个组件 -> 搜索 "vcpkg"，勾选 "vcpkg 包管理器" -> 安装后重跑本脚本。

  B. 手动装一份
     git clone https://github.com/microsoft/vcpkg C:\vcpkg
     C:\vcpkg\bootstrap-vcpkg.bat
     然后重跑本脚本，或显式指定：-VcpkgRoot C:\vcpkg
"@
}
Write-Ok "vcpkg: $vcpkgExe"

$vcpkgRootDir = Split-Path $vcpkgExe -Parent
Write-Ok "vcpkg 根目录: $vcpkgRootDir"

Write-Step "安装 protobuf:$Triplet（首次会编译，可能几分钟；已安装则直接复用）"
& $vcpkgExe install "protobuf:$Triplet"
if ($LASTEXITCODE -ne 0) {
    throw @"
vcpkg install 失败（退出码 $LASTEXITCODE）。常见原因：
  - 没有 VS2022「使用 C++ 的桌面开发」工作负载 / Windows SDK；
  - VS 自带 vcpkg 在 Program Files 下，需要以管理员身份运行 PowerShell；
  - 网络/代理问题，vcpkg 下载失败；
  - Triplet 拼写错误（当前: $Triplet）。
"@
}
Write-Ok "vcpkg install 完成"

# vcpkg 的安装根目录允许通过环境变量覆盖
$installedRoot = Join-Path $vcpkgRootDir "installed\$Triplet"
if ($env:VCPKG_INSTALLATION_ROOT) {
    $overrideRoot = Join-Path $env:VCPKG_INSTALLATION_ROOT "installed\$Triplet"
    if (Test-Path $overrideRoot) {
        $installedRoot = $overrideRoot
    }
}
Write-Ok "vcpkg 安装目录: $installedRoot"

$srcInclude = Join-Path $installedRoot "include"
$srcLib = Join-Path $installedRoot "lib"
$srcBin = Join-Path $installedRoot "bin"

if (-not (Test-Path (Join-Path $srcInclude "google\protobuf"))) {
    throw "vcpkg 安装目录里没有 protobuf 头文件: $srcInclude\google\protobuf（确认 -Triplet $Triplet 与安装结果一致）"
}
$libFiles = @(Get-ChildItem -Path $srcLib -Filter "*.lib" -ErrorAction SilentlyContinue)
if ($libFiles.Count -eq 0) {
    throw "vcpkg 安装目录里没有 .lib: $srcLib（静态 Triplet 才有无 DLL 的 lib；请确认 Triplet）"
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
    "vcpkg=$vcpkgExe",
    "installedAt=$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
) | Set-Content -Path $versionFile -Encoding UTF8
Write-Ok "已写入 $versionFile"

Write-Step "定位 protoc"
$protocCandidates = @(
    (Join-Path $installedRoot "tools\protobuf\protoc.exe"),
    (Join-Path $vcpkgRootDir "downloads\tools\protobuf\protoc.exe")
)
$protoc = $null
foreach ($candidate in $protocCandidates) {
    if (Test-Path $candidate) {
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
找不到 protoc。vcpkg 的 protoc 一般位于：
  $installedRoot\tools\protobuf\protoc.exe
如果确实没有，可自行安装 protoc 3.x 后手动执行：
  powershell -ExecutionPolicy Bypass -File Client\Scripts\generate_proto.ps1 -Protoc "C:\tools\protoc\bin\protoc.exe"
或重跑本脚本加 -SkipGenerate 跳过生成。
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
        throw "generate_proto.ps1 失败: $($_.Exception.Message)"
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
    Write-Host "  2) 右键 EndlessTower.uproject -> Generate Visual Studio project files"
    Write-Host "  3) 编译 EndlessTowerEditor Win64 Development，启动编辑器"
    Write-Host "     日志出现 gateway hello 即已接通 ws://127.0.0.1:8000"
}
else {
    Write-Host "  1) 右键 EndlessTower.uproject -> Generate Visual Studio project files"
    Write-Host "  2) 编译 EndlessTowerEditor Win64 Development，启动编辑器"
    Write-Host "     日志出现 gateway hello 即已接通 ws://127.0.0.1:8000"
}
Write-Host ""
Write-Host "回滚（删运行时 + 生成物 + 关开关）：" -ForegroundColor DarkGray
Write-Host "  powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -Clean" -ForegroundColor DarkGray
Write-Host "注意：本脚本未在 UE/vcpkg 环境中实测（编写环境无 Windows），首次运行请留意 Triplet 与 vcpkg 版本。" -ForegroundColor DarkGray
