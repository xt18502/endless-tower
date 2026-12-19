<#
.SYNOPSIS
    从 Server/Common/proto 生成客户端可序列化的 C++ protobuf 代码。

.DESCRIPTION
    网关协议 v1 的 call.payload 是 base64(protobuf 序列化字节)，客户端需要 pb 代码做
    SerializeAsString() / ParseFromArray()。本脚本用 protoc 生成到
    Client/Source/EndlessTower/Private/ProtoGen（UBT 会自动编译该目录，目录已在 .gitignore 中排除）。

    前置条件：Client/Source/ThirdParty/protobuf 下已放好 protobuf 运行时
    （include/google/protobuf 与 lib/win64/libprotobuf.lib），EndlessTower.Build.cs 会自动接线。
    运行时缺失时脚本直接报错退出：先生成再补运行时会编译失败。

    只生成 protobuf 消息代码，不生成 gRPC 桩（客户端不直连业务服务）。
    生成后需要把 Client/Source/EndlessTower/EndlessTower.Build.cs 里的 bEnableProtobuf 改成 true
    才会启用网关；开关为 false 时可用 -Clean 删除本脚本的生成物。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client/Scripts/generate_proto.ps1 -Clean

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client/Scripts/generate_proto.ps1

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client/Scripts/generate_proto.ps1 -Protoc "C:\protoc\bin\protoc.exe"
#>
param(
    [string]$Protoc = "protoc",
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$protoDir = Join-Path $RepoRoot "Server\Common\proto"
$outDir = Join-Path $RepoRoot "Client\Source\EndlessTower\Private\ProtoGen"
$protobufRuntime = Join-Path $RepoRoot "Client\Source\ThirdParty\protobuf\include\google\protobuf"

if ($Clean) {
    if (Test-Path $outDir) {
        Remove-Item -Recurse -Force $outDir
        Write-Host "已删除生成目录: $outDir（EndlessTower.Build.cs 的 protobuf 开关可保持 false）"
    }
    else {
        Write-Host "生成目录不存在，无需清理: $outDir"
    }
    return
}

if (-not (Test-Path $protoDir)) {
    throw "找不到 proto 目录: $protoDir"
}

if (-not (Test-Path $protobufRuntime)) {
    throw "缺少 protobuf 运行时: $protobufRuntime（先放 include/ 与 lib/win64/libprotobuf.lib，见 Client/Source/ThirdParty/README.md）"
}

$protocFound = (Get-Command $Protoc -ErrorAction SilentlyContinue) -ne $null
if (-not $protocFound -and -not (Test-Path $Protoc)) {
    throw "找不到 protoc: $Protoc（安装 protoc 3.x 后用 -Protoc 指定绝对路径）"
}

New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$protos = Get-ChildItem -Path $protoDir -Filter *.proto | Sort-Object Name
if ($protos.Count -eq 0) {
    throw "proto 目录为空: $protoDir"
}

$protocArgs = @("--proto_path=$protoDir", "--cpp_out=$outDir") + $protos.FullName

& $Protoc @protocArgs
if ($LASTEXITCODE -ne 0) {
    throw "protoc 执行失败，退出码 $LASTEXITCODE"
}

Write-Host "已生成 $($protos.Count) 份 proto -> $outDir"

# protobuf 33.x 的 absl / utf8_validity 头里有 `void verify() const;`，会撞上 UE 的 verify 宏（C2062）。
# 生成物在 UBT 下会被强制包含 PCH（verify 宏已定义），因此给每个生成文件加 push/undef/pop 包裹。
$verifyPrelude = @'
// ==== EndlessTower: protobuf 33.x 与 UE 的 verify 宏冲突，编译期间临时取消 ====
#pragma push_macro("verify")
#undef verify
'@

$verifyFooter = @'
// ==== EndlessTower: 恢复 verify 宏 ====
#pragma pop_macro("verify")
'@

$patched = 0
foreach ($generated in Get-ChildItem -Path $outDir -Filter "*.pb.*" -File) {
    $text = [System.IO.File]::ReadAllText($generated.FullName)
    if ($text.Contains('push_macro("verify")')) {
        continue
    }
    $newText = $verifyPrelude + [Environment]::NewLine + $text + [Environment]::NewLine + $verifyFooter + [Environment]::NewLine
    [System.IO.File]::WriteAllText($generated.FullName, $newText, (New-Object System.Text.UTF8Encoding($false)))
    $patched++
}
Write-Host "已给 $patched 个生成文件加上 verify 宏保护（配合 Private/ProtoGenSupport/EndlessTowerProto.h）"

Write-Host "包名即服务名（如 ItemService），C++ 代码按 package 生成命名空间，可直接序列化 call.payload"
