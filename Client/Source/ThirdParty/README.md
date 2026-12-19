# Client/Source/ThirdParty

客户端第三方依赖与生成物约定。

当前客户端只经网关（WebSocket + JSON）通信，`WebSockets` / `Json` 都是 UE5.3 自带模块，
**本目录默认不参与 EndlessTower 模块编译**，只在需要链接外部二进制或生成参考代码时使用。

## 目录约定

| 目录 | 用途 | 入库 | 编译 |
| --- | --- | --- | --- |
| `ProtoGen/` | `protoc` 生成物（`*.pb.h/.pb.cc`，源自 `Server/Common/proto`） | 否（见根 `.gitignore`） | 否 |
| `grpc/` | 可选：gRPC C++ 客户端库（客户端不直连业务服务，暂不需要） | 否 | 否 |
| `<Vendor>/` | 其他需静态链接的第三方库，目录内按 `include/`、`lib/win64/` 布局 | 二进制不入库 | 由 Build.cs 条件链接 |

## 不放在本目录的依赖

- **Steamworks SDK 1.59**：放 `Client/Plugins/Steamworks SDK`（与 `Server/Config/service_config.json` 的 `steam.sdk_path` 一致），
  期望布局 `include/steam/steam_api.h`、`lib/win64/steam_api64.lib`。
  `EndlessTower.Build.cs` 只在文件真实存在时才追加链接与头文件路径，SDK 缺失不会阻断构建。
- **FMOD Studio 插件**：放 `Client/Plugins/FMODStudio`（uproject 中当前为 `Enabled: false`）。
- **UE5.3 引擎**：Epic Launcher 安装或源码构建，不入仓。

## 本地需要准备的环境

1. Windows 10/11 x64 + VS2022（“使用 C++ 的桌面开发”工作负载 + Windows 10/11 SDK）；
2. UE5.3（Win64 编辑器，工程仅 `TargetPlatforms: Windows`）；
3. `protoc` 3.x（仅执行生成脚本时需要，生成物不参与编译）；
4. 可选：Steamworks SDK 1.59、FMOD Studio 插件（对应插件在 uproject 中当前关闭）。

## 生成 proto 参考代码

```powershell
powershell -ExecutionPolicy Bypass -File Client/Scripts/generate_proto.ps1
# 需要 gRPC 桩：-Protoc "C:\protoc\bin\protoc.exe" -WithGrpc
```

产物写入 `Client/Source/ThirdParty/ProtoGen/`，已被 `.gitignore` 排除；服务端契约以 `Server/Common/proto` 为准，客户端不得改 proto。
