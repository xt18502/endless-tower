<#
.SYNOPSIS
    从 Server/Common/proto 生成 C++ 代码到 Client/Source/ThirdParty/ProtoGen。

.DESCRIPTION
    客户端与网关之间走 WebSocket + JSON，生成物不参与 EndlessTower 模块编译：
    它们只用于核对契约（字段名/错误码）以及后续接入 gRPC 客户端时复用。
    服务端契约以 Server/Common/proto 为准，禁止在客户端改动或复制 proto。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client/Scripts/generate_proto.ps1

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Client/Scripts/generate_proto.ps1 -Protoc "C:\protoc\bin\protoc.exe" -WithGrpc
#>
param(
    [string]$Protoc = "protoc",
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path,
    [switch]$WithGrpc
)

$ErrorActionPreference = "Stop"

$protoDir = Join-Path $RepoRoot "Server\Common\proto"
$outDir = Join-Path $RepoRoot "Client\Source\ThirdParty\ProtoGen"

if (-not (Test-Path $protoDir)) {
    throw "找不到 proto 目录: $protoDir"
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

$protocArgs = @("--proto_path=$protoDir", "--cpp_out=$outDir")

if ($WithGrpc) {
    $grpcPlugin = Join-Path (Split-Path $Protoc) "grpc_cpp_plugin.exe"
    if (-not (Test-Path $grpcPlugin)) {
        throw "开启 -WithGrpc 需要 grpc_cpp_plugin.exe 与 protoc 同目录: $grpcPlugin"
    }
    $protocArgs += "--grpc_out=$outDir"
    $protocArgs += "--plugin=protoc-gen-grpc=$grpcPlugin"
}

$protocArgs += $protos.FullName

& $Protoc @protocArgs
if ($LASTEXITCODE -ne 0) {
    throw "protoc 执行失败，退出码 $LASTEXITCODE"
}

Write-Host "已生成 $($protos.Count) 份 proto -> $outDir"
