# Client/Source/ThirdParty

客户端第三方依赖约定。

客户端只与网关通信（JSON 信封 + base64(protobuf) 载荷），`WebSockets` / `Json` 是 UE5.3 自带模块；
本目录只放需要额外准备的二进制依赖，默认**不参与编译**。

## 目录约定

| 目录 | 用途 | 入库 | 编译 |
| --- | --- | --- | --- |
| `protobuf/` | protobuf C++ 运行时：`include/google/protobuf/**`、`lib/win64/libprotobuf.lib` | 否 | 由 Build.cs 检测到 `include/google/protobuf` 后自动加头文件路径与库 |
| `grpc/` | 可选：gRPC C++ 库（客户端不直连业务服务，当前不需要） | 否 | 否 |
| `<Vendor>/` | 其他需静态链接的库，按 `include/`、`lib/win64/` 布局 | 二进制不入库 | 由 Build.cs 条件链接 |

## 编译开关：`bEnableProtobuf`

`Client/Source/EndlessTower/EndlessTower.Build.cs` 顶部的 `bool bEnableProtobuf = false;` 控制 protobuf 依赖：

| 开关 | 行为 |
| --- | --- |
| `false`（默认） | 不链接 protobuf、不要求 `ProtoGen`，整包可编译、编辑器可打开；网关传输层保留全部接口，但连接被跳过，所有请求立即返回 `ETClientErrorCode::GATEWAY_DISABLED`（-11，「网关传输层未启用」） |
| `true` | 必须已放 `Source/ThirdParty/protobuf` 且已生成 `Private/ProtoGen/*.pb.cc`，否则 Build.cs 直接抛 `BuildException` 报出缺什么；同时开启 `bEnableExceptions`/`bUseRTTI`（protobuf 运行时需要） |

宏名：`ENDLESTOWER_WITH_PROTOBUF`（UBT 注入，1 开 0 关；头文件里有 `#ifndef` 兜底为 0），代码内可用 `EndlessTowerGateway::bProtobufEnabled` 或 `FGatewayTransport::IsEnabled()` 判断。

从「开」切回「关」时，请先 `generate_proto.ps1 -Clean` 删掉生成物，否则 UBT 仍会编译残留的 `.pb.cc` 并因缺头文件报错（Build.cs 会对该状态打印警告）。

## 生成的 protobuf 代码在哪

不在本目录：`Client/Scripts/generate_proto.ps1` 把 `Server/Common/proto` 的 10 份契约生成到
`Client/Source/EndlessTower/Private/ProtoGen/`（UBT 自动编译，已在 `.gitignore` 中排除）。
生成物用于把 protobuf 消息 `SerializeAsString()` 成 `call.payload`，响应再 `ParseFromArray()`。

## 不放在本目录的依赖

- **Steamworks SDK 1.59**：`Client/Plugins/Steamworks SDK`（与 `Server/Config/service_config.json` 的 `steam.sdk_path` 一致），
  期望布局 `include/steam/steam_api.h`、`lib/win64/steam_api64.lib`；Build.cs 只在文件存在时链接。
- **FMOD Studio 插件**：`Client/Plugins/FMODStudio`（uproject 中当前 `Enabled: false`）。
- **UE5.3 引擎**：Epic Launcher 安装或源码构建，不入仓。

## 本地需要准备的环境

1. Windows 10/11 x64 + VS2022（“使用 C++ 的桌面开发” + Windows 10/11 SDK）；
2. UE5.3（Win64 编辑器，工程仅 `TargetPlatforms: Windows`）；
3. protobuf 运行时（headers + `libprotobuf.lib`，与引擎 `_ITERATOR_DEBUG_LEVEL`/运行库一致）；
4. `protoc` 3.x（仅生成代码时需要）；
5. 可选：Steamworks SDK 1.59、FMOD Studio 插件。

## 生成步骤

```powershell
# 1) 放好 Client/Source/ThirdParty/protobuf/{include,lib/win64}
# 2) 生成 pb 代码（缺运行时会直接报错）
powershell -ExecutionPolicy Bypass -File Client/Scripts/generate_proto.ps1
```

服务端契约以 `Server/Common/proto` 为准，客户端不得修改或复制 proto。
