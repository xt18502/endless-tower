# Client/Source/ThirdParty

客户端第三方依赖约定。

客户端只与网关通信（JSON 信封 + base64(protobuf) 载荷），`WebSockets` / `Json` 是 UE5.3 自带模块；
本目录只放需要额外准备的二进制依赖，默认**不参与编译**。

## 目录约定

| 目录 | 用途 | 入库 | 编译 |
| --- | --- | --- | --- |
| `protobuf/` | protobuf C++ 运行时：`include/google/protobuf/**`（含 protobuf 4+/33.x 需要的 `absl/**`）、`lib/win64/*.lib` | 否 | Build.cs 链接 `lib/win64` 下全部 `.lib`，`libprotobuf.lib` 排最前，跳过 `libprotobuf-lite.lib`/`libprotoc.lib` |
| `grpc/` | 可选：gRPC C++ 库（客户端不直连业务服务，当前不需要） | 否 | 否 |
| `<Vendor>/` | 其他需静态链接的库，按 `include/`、`lib/win64/` 布局 | 二进制不入库 | 由 Build.cs 条件链接 |

## 与 UE 5.9 的编译兼容（protobuf 33.x）

- protobuf 的 include 走 `PublicSystemIncludePaths`（MSVC `/external:I`），`micro_string.h` 的 C4458、
  `utf8_validity.h` 的 C4800 不会升级为错误；
- 业务代码统一包含 `Private/ProtoGenSupport/EndlessTowerProto.h`（内部 `push_macro("verify")` → `#undef` →
  包含 pb 头 → `pop_macro`），不要直接 `#include "ProtoGen/*.pb.h"`；
- `generate_proto.ps1` 会给每个 `.pb.h/.pb.cc` 自动加上同样的 verify 包裹（UBT 会强制包含 PCH）。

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

## 一条命令准备环境（Windows）

```powershell
# 装 protobuf 运行时 + 生成 pb 代码（默认只提示开关，不改 Build.cs）
powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1

# 连开关一起打开（一条命令到位）
powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -EnableSwitch

# 回滚：删运行时 + 删生成物 + 把开关改回 false
powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -Clean
```

脚本做的事（幂等，可重复执行）：

1. 找 vcpkg：`-VcpkgRoot` 指定 > `PATH` 里的独立 vcpkg > VS2022 自带的 `VC\vcpkg\vcpkg.exe`；
   都没有时自动克隆一份独立 vcpkg 到 `Client\Source\ThirdParty\vcpkg`（已 gitignore）；
2. VS 自带 vcpkg 是 **manifest-only**（不支持 `vcpkg install pkg:triplet`）：脚本在
   `%TEMP%\EndlessTowerProtobufVcpkg\vcpkg.json` 里声明 `protobuf` 依赖，执行
   `vcpkg install --triplet x64-windows`，再从 `vcpkg_installed\<Triplet>` 取 include/lib、
   从 `tools\protobuf` 取 `protoc.exe`；
3. manifest 模式失败（baseline / registry / 网络）时，自动 `git clone --depth 1` +
   `bootstrap-vcpkg.bat` 到 `Client\Source\ThirdParty\vcpkg`，改用 classic
   `vcpkg install protobuf:<Triplet>` 重试；
4. 把 include 与 `lib\*.lib` 复制到 `Client\Source\ThirdParty\protobuf\{include,lib\win64}`，
   并校验 `include\google\protobuf\message.h` 与 `lib\win64\libprotobuf.lib` 存在；
5. 动态 Triplet 额外把 `bin\*.dll` 复制到 `Client\Binaries\Win64`（打包要一起带）；
6. 用 vcpkg 的 `protoc.exe` 调 `generate_proto.ps1` 生成 `Private\ProtoGen\*.pb.cc`；
7. 打印开关设置步骤，或按 `-EnableSwitch` 直接改 `bEnableProtobuf = true`。

可选参数：`-VcpkgRoot C:\vcpkg`（独立 vcpkg，支持只给源码目录，脚本会 bootstrap）、
`-ProtobufRoot D:\grpc_install`（直接复用已有 protobuf 安装，跳过 vcpkg）、
`-Triplet x64-windows-static`（静态链接，无 DLL）、`-SkipGenerate`（只装依赖）。

### 已有 protobuf 安装（跳过 vcpkg）

```powershell
powershell -ExecutionPolicy Bypass -File Client\Scripts\setup_protobuf_windows.ps1 -ProtobufRoot D:\grpc_install -EnableSwitch
```

要求该目录下能找到：`include\google\protobuf\**`（及 `absl\**`）、`libprotobuf.lib` 与 `absl_*.lib`（任意子目录）、`protoc.exe`（`bin` 或任意子目录）。
脚本会把匹配到的 `libprotobuf*`/`absl_*`/`utf8_*`/`libupb` 静态库与 `libprotobuf*`/`absl_*`/`utf8_*` DLL 全部复制过去；
Build.cs 会链接 `lib/win64` 下全部 `.lib`（`libprotobuf.lib` 最前，`libprotobuf-lite.lib`、`libprotoc.lib` 跳过）。
脚本会校验 `protoc --version` 与头文件里 `PROTOBUF_VERSION` 的**发布主/次版本**（`6033005` 表示运行时 6、发布号 33.5，对应 `libprotoc 33.5`），允许 patch 差异，不一致直接报错。

### 日志与排错

`vcpkg install`、`bootstrap-vcpkg.bat`、`git clone`、`protoc --version` 的完整输出都会追加到
`%TEMP%\EndlessTowerProtobufSetup.log`；任一步失败会打印最后 40 行并给出该路径。
VS 自带 vcpkg 走 manifest 模式时会先执行 `vcpkg x-update-baseline --add-initial-baseline` 补 baseline。

### GitHub 网络受限时的替代方案

1. **直接复用已有 protobuf**（最省事）：`-ProtobufRoot D:\grpc_install`，不需要访问 GitHub；
2. **手动准备 classic vcpkg**：从内网镜像/离线包获取 vcpkg，执行 `bootstrap-vcpkg.bat`，再
   `-VcpkgRoot "C:\vcpkg"`；
3. **走代理**：
   ```powershell
   $env:HTTPS_PROXY = "http://127.0.0.1:7890"
   git config --global http.proxy http://127.0.0.1:7890
   ```
   然后重跑脚本（bootstrap 与 vcpkg 下载都会走代理）；
4. **离线包**：把 `vcpkg` 目录与 `downloads\` 缓存一起拷到本机，再用 `-VcpkgRoot` 指定。

> 编码：`Client/Scripts/*.ps1` 均为 **UTF-8 with BOM**（PowerShell 5.1 会把无 BOM 的 UTF-8 当 ANSI 读，导致中文乱码与
> `Unexpected token`）。若用编辑器另存，请保留 BOM；或用 PowerShell 7 执行：`pwsh -NoProfile -ExecutionPolicy Bypass -File ...`。

> 未验证点：该脚本编写环境无 Windows / vcpkg / UE，**未实际执行过**。首次运行时请确认
> vcpkg 版本能正常装 `protobuf`、Triplet 产物名确实是 `libprotobuf.lib`，
> 以及 VS 自带 vcpkg 位于 `Program Files` 时需要管理员权限。

## 本地需要准备的环境

1. Windows 10/11 x64 + VS2022（“使用 C++ 的桌面开发” + Windows 10/11 SDK）；
2. UE5.3 / UE5.9 编辑器（工程仅 `TargetPlatforms: Windows`）；
3. vcpkg（VS2022 自带即可）——用于装 protobuf 运行时；
4. 可选：Steamworks SDK 1.59、FMOD Studio 插件。

## 手动步骤（不想用脚本时）

```powershell
# 1) 装 protobuf（任选其一）
vcpkg install protobuf:x64-windows
# 或从 protobuf release 取预编译包

# 2) 放到约定布局
#    Client\Source\ThirdParty\protobuf\include\google\protobuf\**
#    Client\Source\ThirdParty\protobuf\lib\win64\libprotobuf.lib

# 3) 生成 pb 代码（缺运行时会直接报错）
powershell -ExecutionPolicy Bypass -File Client\Scripts\generate_proto.ps1

# 4) 把 EndlessTower.Build.cs 的 bEnableProtobuf 改成 true，重新生成工程文件并编译
# 5) 关回关：generate_proto.ps1 -Clean，再把开关改成 false
```

服务端契约以 `Server/Common/proto` 为准，客户端不得修改或复制 proto。
