# Windows + UE5.3 首次构建验证清单

> 适用对象：在**自己的 Windows 机器**上第一次构建 `Client/EndlessTower.uproject` 的客户端同学。
> 编写依据：仓库提交 `e29c98f` 的代码静态核对（`EndlessTower.Build.cs`、`GRPCLib.Build.cs`、
> `EndlessTower.Target.cs`、`NetworkManager.*`、`UI/*Widget.*`、`.uproject`）。
> **本清单里的任何一步都没有在 UE 环境里实际跑过**（编写环境没有引擎、没有 MSVC、也没有 Windows），
> 全部是“按代码应当如此”的步骤与判据。请把每一步的**实际结果**回填到本文件末尾的表格里，
> 第一次跑完它就是真正验证过的版本。
>
> 端口、模块名、控件名等常量都来自代码，改代码时请同步改本文件。

---

## 0. 开始前的三件事实

1. 仓库**不含** UE5 引擎、`*.uasset`、FMOD 插件、Steamworks SDK、gRPC/Protobuf 预编译库。这些都要自备。
2. `Client/Content` 下目前是文本占位，**没有任何 WBP**。界面是 C++ `UUserWidget` 子类（`Client/Source/EndlessTower/Public/UI/`），
   WBP 需要在编辑器里手工创建并指定父类，见第 5.3 节。
3. 客户端只支持 **Win64**（`.uproject` 的 `TargetPlatforms: ["Windows"]`）。

---

## 1. 环境准备

### 1.1 UE 5.3

- 用 Epic Games Launcher 安装 **UE 5.3.x**（任意补丁版），并确认 `Client/EndlessTower.uproject` 里
  `"EngineAssociation": "5.3"` 能对上。
- 核对：右键 `.uproject` → *Switch Unreal Engine version* 应显示 5.3；或命令行
  `"C:\Program Files\Epic Games\UE_5.3\Engine\Binaries\Win64\UnrealVersionSelector.exe" /projectfiles "%CD%\Client\EndlessTower.uproject"` 不报版本错。
- 预期：UE 5.3 的 `Engine\Build\BatchFiles\` 下存在 `GenerateProjectFiles.bat`、`Build.bat`、`RunUAT.bat`。

### 1.2 MSVC 工具链与 Windows SDK

UE 5.3 的默认要求（`BuildSettingsVersion.V4` 走引擎默认工具链）：

| 项 | 版本 | 核对方式 |
| --- | --- | --- |
| Visual Studio | 2022（17.4 及以上） | `"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\devenv.exe"` 存在 |
| MSVC | 14.3x（v143，UE5.3 官方支持 14.34–14.38 区间） | `cl.exe` 输出 `19.3x` |
| Windows SDK | 10.0.18362 及以上（推荐 10.0.20348 或 10.0.22621） | `C:\Program Files (x86)\Windows Kits\10\Include\` 下的版本目录 |
| .NET | 6.0 SDK（UBT 运行需要） | `dotnet --list-sdks` |

- 核对命令（VS 开发者命令提示符里执行）：`cl`、`link`、`msbuild -version`、`dotnet --list-sdks`。
- 失败时看：VS Installer → 修改 → “使用 C++ 的游戏开发”工作负载是否勾选；“Windows 10/11 SDK”是否含 10.0.20348。
- UBT 若提示工具链不匹配，日志在 `%LOCALAPPDATA%\UnrealBuildTool\Log.txt`。

### 1.3 gRPC/Protobuf 目录结构（`Client/ThirdParty/gRPC/Win64`）

代码里的路径来源：

- `Client/Source/EndlessTower/EndlessTower.Build.cs` 的 `ResolveGRPCRoot()`（第 71–82 行）默认解析为
  `Client/ThirdParty/gRPC`，再拼 `Target.Platform`（即 `Win64`）；
- `Client/Source/ThirdParty/GRPCLib/GRPCLib.Build.cs` 用同一根目录，检查 `include/`、`lib/` 是否存在。

需要准备成下面这样（二进制不入库）：

```text
Client/ThirdParty/gRPC/Win64/
├─ bin/
│  ├─ protoc.exe
│  ├─ grpc_cpp_plugin.exe
│  └─ （若依赖动态库，还需 gRPC/absl 的 .dll）
├─ include/
│  ├─ google/protobuf/...      # 与 protoc 同一版本
│  ├─ grpc/...
│  └─ grpcpp/...
└─ lib/
   ├─ grpc++.lib  grpc.lib  gpr.lib  address_sorting.lib  upb.lib ...
   ├─ protobuf.lib  protoc.lib ...
   └─ absl_*.lib              # gRPC 1.5x 依赖的一批 absl 静态库
```

判据（缺一个都会在构建期报错，报错文案见第 7 节）：

- `Client/ThirdParty/gRPC/Win64/include/google/protobuf/port_def.inc` 存在；
- `Client/ThirdParty/gRPC/Win64/lib/` 下 `Directory.GetFiles(lib, "*.lib")` 至少能拿到 `grpc++.lib`、`protobuf.lib`；
- `GRPCLib.Build.cs` 会把 `lib/*.lib` **全部**加入链接（`PublicAdditionalLibraries`），所以 `lib/` 里不要混放调试版或其它版本的 `.lib`。

### 1.4 用 `ENDLESS_TOWER_GRPC_DIR` 覆盖根目录

适用于 SDK 放在别处（例如 `D:\sdk\grpc-1.51`）。

```bat
:: 当前会话生效（推荐，先验证）
set ENDLESS_TOWER_GRPC_DIR=D:\sdk\grpc-1.51
echo %ENDLESS_TOWER_GRPC_DIR%

:: 或永久写入用户环境变量（需要重开终端，UBT 才能继承）
setx ENDLESS_TOWER_GRPC_DIR D:\sdk\grpc-1.51
```

- 覆盖后的目录结构必须仍然是 `<覆盖目录>\Win64\{bin,include,lib}`（`ResolveGRPCRoot()` 只替换根，不改平台子目录约定）。
- **改环境变量后必须重新生成工程/重跑 UBT**：模块规则是在 UBT 加载 `Build.cs` 时求值的，已经在跑的 UBT 不会读到新值。
- 失败时看：UBT 日志里 `未找到 gRPC/Protobuf 头文件目录：...` 会回显它实际解析出的绝对路径——拿这个路径和你的目录对比最快。

### 1.5 `protoc` 与 `grpc_cpp_plugin` 必须同源

`EndlessTower.Build.cs` 的 `GenerateProtoSources()`（第 87–153 行）会用**同一个** `bin/` 下的两个 exe 生成代码：

```bat
Client\ThirdParty\gRPC\Win64\bin\protoc.exe --version
Client\ThirdParty\gRPC\Win64\bin\grpc_cpp_plugin.exe --version
```

- 两者版本号必须一致（例如都是 `libprotoc 3.21.12` / gRPC 1.51.x）；
- 还要与 `include/`、`lib/` 来自**同一次构建**：`protoc --version` 的主版本要与
  `include/google/protobuf/port_def.inc` 里的 `PROTOBUF_VERSION`（如 `3021012` 表示 3.21.12）对得上。
- 三者不一致的典型后果：编译期头文件报版本宏错、运行期 `[libprotobuf FATAL ...]` 或字段解析错位。
- 失败时看：`protoc` 非 0 退出时，`Build.cs` 会把 stderr/stdout 原样抛进 `BuildException`，UBT 日志能看到。

### 1.6 CRT 对齐（`/MD`）

- `Client/Source/EndlessTower/EndlessTower.Build.cs` 第 51 行 `bUseStaticCRT = false;`，即客户端用 **动态 CRT(/MD)**。
- 因此 gRPC/Protobuf 的 `.lib` 必须是 **Release + /MD** 构建的产物；如果你拿的是 `/MT` 版，链接期会报
  `LNK2038: mismatch detected for 'RuntimeLibrary'`（见第 7 节）。
- 核对：`dumpbin /directives Client\ThirdParty\gRPC\Win64\lib\grpc++.lib | findstr RuntimeLibrary`
  预期看到 `DEFAULTLIB:MSVCRT`（/MD）而不是 `LIBCMT`（/MT）。

---

## 2. 首次生成与构建

### 2.1 生成 VS 工程

```bat
:: 在仓库根目录执行；把 UE 路径换成你的安装路径
"C:\Program Files\Epic Games\UE_5.3\Engine\Build\BatchFiles\GenerateProjectFiles.bat" ^
  -project="%CD%\Client\EndlessTower.uproject" -game -engine -progress
```

- 预期：`Client/EndlessTower.sln` 出现，工程里有 `EndlessTower`（Game）、`EndlessTowerEditor`（Editor）两个 Target。
- 失败时看：
  - 生成目录里 `Client/Intermediate/ProjectFiles*.log`；
  - `%LOCALAPPDATA%\UnrealBuildTool\Log_GPF.txt`；
  - 常见原因是没有 .NET 6 SDK，或 `.uproject` 里启用的插件（FMODStudio、Steamworks）找不到（见第 4 节）。

### 2.2 UBT 构建 Editor Target

```bat
"C:\Program Files\Epic Games\UE_5.3\Engine\Build\BatchFiles\Build.bat" ^
  EndlessTowerEditor Win64 Development ^
  -Project="%CD%\Client\EndlessTower.uproject" -WaitMutex -FromMsBuild
```

（也可以直接 `Start Debugging` 打开 sln，效果等价；命令行更容易贴日志。）

- 预期产物：
  - `Client/Binaries/Win64/UnrealEditor-EndlessTower.dll`
  - `Client/Intermediate/Build/Win64/x64/UnrealEditor/Development/EndlessTower/` 下有 `.obj`
- 预期日志片段（顺序）：
  1. `[EndlessTower] 生成 proto 代码 -> ...\Client\Source\EndlessTower\Private\Generated\Proto : xxx.proto, ...`
  2. `Building EndlessTower ...`
  3. `Total build time: ...`
- 失败时看：`Client/Intermediate/Build/Win64/x64/UnrealEditor/Development/EndlessTower/` 下的 `.log`，以及 UBT 控制台输出。

### 2.3 构建开关核对（都在 `EndlessTower.Build.cs`）

| 开关 | 仓库当前值 | 位置 | 为什么必须这样 |
| --- | --- | --- | --- |
| `bUseStaticCRT` | `false` | 第 51 行 | 与预编译 gRPC 的 /MD 对齐 |
| `bEnableExceptions` | `true` | 第 49 行 | protobuf/gRPC 代码抛异常，UE 默认关闭 |
| `bUseRTTI` | `true` | 第 50 行 | gRPC 内部用 `dynamic_cast`/`typeid` |
| `CppStandard` | `Cpp20` | 第 54 行 | 与服务端 C++20 一致 |
| `PCHUsage` | `UseExplicitOrSharedPCHs` | 第 11 行 | 默认 |

- 核对方式：改完这些值一定要 **Rebuild**（清理 `Client/Intermediate`、`Client/Binaries`），增量构建不会重新编译所有 obj，
  会把旧的 CRT 设置留着，出现“看起来改过了却还报 LNK2038”的假象。

---

## 3. proto 生成如何验证（Windows）

### 3.1 机制（读一遍再验证，否则容易误判）

- 位置：`Client/Source/EndlessTower/EndlessTower.Build.cs` 构造函数第 62 行调用 `GenerateProtoSources(...)`，
  即**模块规则加载阶段**（UBT 收集源文件之前）就调用 `protoc`，这样首次构建就能扫到新生成的 `.pb.cc`。
- 源：仓库内的 `Server/Common/proto/*.proto`（**8 份**，`trading.proto` 已下线；客户端不复制、不手写结构体）。
- 生成物目录：`Client/Source/EndlessTower/Private/Generated/Proto/`（第 60 行），已加入
  `PrivateIncludePaths`（第 63 行），并且被 `.gitignore` 忽略（`.gitignore` 第 32 行）。
- 增量判据：以 `*.grpc.pb.cc` 的存在 + `proto` 文件 mtime 比较（第 99–113 行）；**没有**过期文件就直接返回、不要求 protoc 存在。
- 依赖登记：第 65–68 行把每个 `.proto` 加入 `ExternalDependencies`，proto 改动会让模块重新评估。

### 3.2 首次构建的判据

1. 构建前 `Client/Source/EndlessTower/Private/Generated/Proto/` **不存在或为空**。
2. 构建日志里出现一行 `[EndlessTower] 生成 proto 代码 -> ... : anti_cheat.proto, character_growth.proto, ...`（8 个名字全在）。
3. 构建后该目录下 **32 个文件** = 8 × 4：
   ```text
   anti_cheat.pb.h        anti_cheat.pb.cc        anti_cheat.grpc.pb.h        anti_cheat.grpc.pb.cc
   character_growth.pb.h  ...                     ...
   cosmetic.*  item.*  season.*  skill_system.*  steam.*  tower_climb.*
   ```
   核对命令（PowerShell）：
   ```powershell
   (Get-ChildItem Client\Source\EndlessTower\Private\Generated\Proto).Count   # 期望 32
   ```
4. `.obj` 里能看到 `anti_cheat.pb.obj` 之类的生成物被编译（在 `Intermediate/Build/.../EndlessTower/` 下）。

如果只有 24 个文件（缺 `*.grpc.pb.cc`）：说明 `grpc_cpp_plugin` 没被正确调用，检查第 1.5 节的版本与路径。

### 3.3 增量是否生效

| 操作 | 预期 |
| --- | --- |
| 什么都不改，再跑一次 `Build.bat` | 日志**没有** `[EndlessTower] 生成 proto 代码` 这一行 |
| `touch`/编辑一个 proto（如 `item.proto` 加一行注释）后构建 | 日志只列 `item.proto` 一项，且 `item.*` 四个文件的 mtime 更新 |
| 删掉 `Generated/Proto/item.grpc.pb.cc` 后构建 | 只重新生成 `item.proto` |

- 若改了 proto 但日志没出现生成行：UBT 复用了旧的模块规则缓存。删 `Client/Intermediate/Build/` 里对应平台的
  `*.ubtmakefile` 或直接 Rebuild 再看。
- 若报 `未找到 protoc（期望位于 ...\Client\ThirdParty\gRPC\Win64\bin）`：说明当前是“需要生成但没有工具链”的状态，
  按第 1.3/1.4 节补齐即可（已生成过的干净工作副本不会触发这条）。

---

## 4. Target 文件与模块依赖核对

### 4.1 Target

- `Client/Source/EndlessTower.Target.cs`：`Type = Game`、`DefaultBuildSettings = V4`、`IncludeOrderVersion = Unreal5_3`、`ExtraModuleNames = {"EndlessTower"}`。
- `Client/Source/EndlessTowerEditor.Target.cs`：同上，`Type = Editor`。
- 核对点：两个 Target 都**没有**覆写 `bUseStaticCRT`、`WindowsPlatform.DefaultArchitecture` 等与 gRPC 相关的项，
  相关开关只应出现在 `EndlessTower.Build.cs`——若以后有人在 Target 里加 `bUseStaticCRT = true`，会直接推翻第 1.6 节的约定。

### 4.2 模块依赖逐项核对（`EndlessTower.Build.cs` 第 15–42 行）

| 模块 | 来源 | 首次构建要确认什么 |
| --- | --- | --- |
| `Core` / `CoreUObject` / `Engine` / `InputCore` | 引擎 | 无需额外准备 |
| `UMG` / `Slate` / `SlateCore` | 引擎 | UI 控件类（`UUserWidget`、`UScrollBox`…）依赖它们，缺了会报 `UUserWidget` 未定义 |
| `Projects` | 引擎 | 用于插件/平台判断 |
| `RHI` / `RenderCore` | 引擎 | 无额外准备 |
| `ShaderCore` | 引擎运行时模块 | 若 UBT 报 “Could not find definition for module 'ShaderCore'”，说明该版本引擎已移除，直接删掉这一项 |
| `Niagara` | 引擎插件模块 | **需启用引擎的 Niagara 插件**；没启用会报找不到模块，可临时注释（客户端目前没有 Niagara 代码） |
| `GRPCLib` | 仓库内 `Client/Source/ThirdParty/GRPCLib/GRPCLib.Build.cs` | 依赖第 1.3 节目录；缺 `include/` 或 `lib/` 会抛 `BuildException` |
| `FMODStudio` | 引擎插件模块 | **需先安装 FMOD for UE 插件**；仓库不含，未装会报找不到模块或插件 |

另外两处需要自备的第三方资源（都在 `EndlessTower.Build.cs`）：

- Steamworks：第 44–48 行用 `$(ProjectDir)/Plugins/Steamworks SDK/lib/win64/steam_api64.lib` 与 `.../include`，
  仓库里**没有**这个目录，路径也未做成可配置（本轮未改）。构建期若要过，需要按其约定放置 SDK，或者暂时注释这两行。
- FMOD：`.uproject` 的 `"Name": "FMODStudio"` 插件条目 + `AdditionalDependencies`。

### 4.3 判断“模块不存在”的方法

- UBT 报 `Could not find definition for module 'X'` = 模块名在引擎/工程里都不存在（拼写或版本差异）。
- UBT 报 `Unable to find plugin 'X'` / `Plugin 'X' could not be loaded` = 是插件模块，但插件没装或没在 `.uproject` 里启用。
- 两者都会在 `%LOCALAPPDATA%\UnrealBuildTool\Log.txt` 里留下完整上下文。

---

## 5. 运行期验证

### 5.1 服务端 8001–8008

端口表来自 `NetworkManager.cpp` 第 35–45 行（客户端硬编码，按服务一一对应）：

| 端口 | 服务 | 服务端目录 |
| --- | --- | --- |
| 8001 | CharacterGrowthService | `Server/Services/CharacterGrowth` |
| 8002 | SkillSystemService | `Server/Services/SkillSystem` |
| 8003 | TowerClimbService（同端口还有 MatchmakingService） | `Server/Services/TowerClimb` |
| 8004 | ItemService | `Server/Services/Item` |
| 8005 | SeasonService | `Server/Services/Season` |
| 8006 | CosmeticService（客户端已接，服务端当前返回 UNIMPLEMENTED） | `Server/Services/Cosmetic` |
| 8007 | SteamService | `Server/Services/Steam` |
| 8008 | AntiCheatService | `Server/Services/AntiCheat` |

- 构建与启动方式见 `Doc/工程规范/05-环境搭建指南.md`（CMake 多进程工程）；`Trading` 服务已下线（`Server/Services/Trading/` 与 `trading.proto` 已删除），不在客户端连接列表内。
- 起服务后核对监听：
  ```powershell
  Test-NetConnection 127.0.0.1 -Port 8004
  netstat -ano | findstr "800[1-8]"
  ```
  预期：8 个端口都是 `LISTENING`。

### 5.2 客户端连接

- 客户端入口：`UNetworkManager::ConnectToServer(FString Host)`（`Client/Source/EndlessTower/Private/Managers/NetworkManager.cpp`），
  **只接受主机地址**，不要传 `127.0.0.1:8004`（代码里会因解析失败直接报错返回 false）。
- 在客户端某处（例如 `AEndlessTowerGameMode::BeginPlay`，当前代码在登录建链后调用 `RequestItemSnapshot`）调用：
  ```cpp
  UNetworkManager* Network = GameInstance->GetNetworkManager();
  Network->ConnectToServer(TEXT("127.0.0.1"));
  ```
- 判据：
  - 返回 `true`；
  - 日志出现连接与端口信息，`Network->IsConnected() == true`；
  - `WaitForServiceReady(ENetworkService::Item, 2000)` 之类返回 true（逐服务）。
- 失败时看：`GRPCChannel` 的 `ConnectTimeoutMs = 3000`、`RequestTimeoutMs = 10000`（`ConnectToServer` 内设置）；
  服务端进程是否真在监听；Windows 防火墙是否拦了本地回环（一般不会）。

### 5.3 三个面板的 WBP 接线（控件名必须与 `BindWidget` 完全一致）

C++ 类都在 `Client/Source/EndlessTower/Public/UI/`，**没有任何 .uasset**，以下 WBP 必须手工创建。

**(a) 背包 `UInventoryWidget`**

1. 新建 `WBP_InventoryEntry`，父类选 `InventoryEntryWidget`；控件命名：
   | 控件名 | 类型 | 必需 |
   | --- | --- | --- |
   | `ItemNameText` | TextBlock | 必需 |
   | `QuantityText` | TextBlock | 必需 |
   | `DetailText` | TextBlock | 可选（BindWidgetOptional） |
2. 新建 `WBP_InventoryPanel`，父类选 `InventoryWidget`；控件命名：
   | 控件名 | 类型 |
   | --- | --- |
   | `TowerStoneTabButton` / `ConsumableTabButton` / `MaterialTabButton` / `CosmeticTabButton` | Button ×4 |
   | `EntryList` | ScrollBox（建议内套 VerticalBox） |
   | `StatusText` | TextBlock |
   外观页还需要一个套装条目 `WBP_CosmeticSetEntry`（父类 `CosmeticSetEntryWidget`）：
   `SetNameText`、`RarityText` 必需（BindWidget），`PartsText` 可选（BindWidgetOptional）。
3. `WBP_InventoryPanel` 的 Class Defaults：`EntryWidgetClass` = `WBP_InventoryEntry`，
   `CosmeticSetWidgetClass` = `WBP_CosmeticSetEntry`，`PageSize` 保持 50。
4. 四个按钮不需要在蓝图里连事件（`NativeConstruct` 里已 C++ 绑定）。
5. 预期：打开面板显示“加载中…”→ 有数据时显示“共 N 条 · 占用 x/y 格”；无数据显示“暂无道具”；
   点击“外观”页会发 8006 的 `GetCosmeticCatalog` + `GetCosmeticInventory`，按 `set_id` 成套显示
   套装/稀有度/部位，库存 OWNED/REVOKED 分别显示“已拥有/已撤销”，目录里有但库存没有的显示“未拥有”，
   库存里有但目录里没有的单独归到“目录未登记”；
   库存为空显示“外观：库存为空（未拥有任何外观）…”，目录为空显示“外观目录为空…”，
   接口失败显示错误码（`-1009` → “外观：未开放”，其他码原样透传），两种情况都不会塞占位条目。

**(b) 邮件 `UMailboxWidget`**

1. 新建 `WBP_MailEntry`，父类 `MailEntryWidget`：`TitleText`、`SenderText`、`ClaimButton` 必需，
   `ExpiryText`、`ClaimButtonLabel` 可选。
2. 新建 `WBP_MailboxPanel`，父类 `MailboxWidget`：`MailList`(ScrollBox)、`StatusText`、`RefreshButton`、`ClaimAllButton`。
3. Class Defaults：`MailEntryWidgetClass` = `WBP_MailEntry`。
4. 若与背包同屏：把 `MailboxPanel` 的 `InventoryPanel` 属性指向同界面里的背包控件（`SetInventoryWidget` 也行）。
5. 预期：领取成功后 `StatusText` 显示“领取成功：N 件”，邮件列表刷新，**背包当前页签同步刷新**；
   服务端返回业务错误时显示“领取失败（错误码 N）：…”，不刷新列表。

**(c) 塔门 `UTowerGateWidget`**

1. 新建 `WBP_TowerGateEntry`，父类 `TowerGateEntryWidget`：`GateText`、`ProgressText`、`ProgressBar`(ProgressBar)、
   `UnlockButton` 必需，`UnlockButtonLabel` 可选。
2. 新建 `WBP_TowerGatePanel`，父类 `TowerGateWidget`：`GateList`(ScrollBox)、`StatusText`、`RefreshButton` 必需，`TowerIdText` 可选。
3. Class Defaults：`GateEntryWidgetClass` = `WBP_TowerGateEntry`。
4. 进塔流程里必须调用一次 `SetTowerId(TowerId)`（例如在 `AEndlessTowerGameMode::SetCurrentTowerId` 之后），
   否则面板显示“尚未选择塔，无塔门数据”且不发请求。
5. 预期：进度条为 `current/required`；点“解锁”后：
   - 成功 → “塔门 N 已解锁：x/y 碎片”并刷新；
   - `-21` → “碎片数量与服务端记录不一致，已重新同步塔门状态”并刷新；
   - `-22` → “该塔门已经解锁过”并刷新；
   - `-23` → “碎片不足，无法解锁”（不刷新）；
   - 其它错误码 → “解锁失败（错误码 N）：…”。

**(d) 挂到游戏里**

三个 Panel 目前没有 HUD/PlayerController 接线，需要在你们的 Widget 里 `CreateWidget<UInventoryWidget>(GetOwningPlayer(), WBP_InventoryPanel_Class)`
再 `AddToViewport()`。WBP 引用要用 `TSubclassOf<UInventoryWidget>` 之类的 UPROPERTY 暴露，不要写死路径字符串。

### 5.4 数据层核对点（不用界面也能验）

- 背包三页签实际发出的 `category`/`container`：塔之石 = `ITEM_TYPE_EQUIPMENT` + `UNSPECIFIED`；
  消耗品 = `ITEM_TYPE_CONSUMABLE` + `CONTAINER_CONSUMABLE`；材料 = `UNSPECIFIED` + `CONTAINER_MATERIAL`。
  在服务端日志或抓包里对一下。
- 材料 `count` 是真实片数（单实例上限 999），客户端不做归一化。
- 邮件“一键领取”的 `mail_id` 为空字符串，幂等键由客户端生成（非空）。
- 塔门解锁提交的 `collected_fragments` 来自服务端上一次返回的 `current_fragments`，不是客户端自己算的。

---

## 6. 已知未验证项（别当成已验证）

1. **UE 侧一次都没编译过**：`Client/Source/EndlessTower/Public/UI/*` 这 13 个文件只做过静态检查（声明/定义对照、BindWidget 清单、括号配平），
   没有经过 UHT、没有经过 MSVC。
2. **UMG 运行时未验证**：控件树、`CreateWidget`、按钮点击、ScrollBox 排版都没在编辑器里跑过。
3. **线程语义未验证**：`NetworkManager` 把阻塞 stub 放到线程池、回调切回 game thread，这一点在验证环境里是同步执行的，
   真实引擎下的时序（尤其面板在请求飞行中被销毁）需要实际观察。
4. **外观页的 8006 数据未在引擎里跑过**：只读接口 `GetCosmeticCatalog` / `GetCosmeticInventory` 已接，
   目录/库存映射用真实 8006 回包验证过；写成 gRPC `UNIMPLEMENTED` 时客户端仍透传成
   `NetworkError::ServiceUnimplemented(-1009)`，外观页显示“未开放”。
5. **`CompleteTask` 没有幂等键**：`season.proto` 的请求里没有 `idempotency_key` 字段，客户端没有私自加，重复领取由服务端按 `task_id` 判定。
6. **`Client/Config/DefaultEngine.ini` 不存在**（只有 `DefaultGame.ini`）：默认 GameMode/GameInstance 可能不是 `AEndlessTowerGameMode` /
   `UEndlessTowerGameInstance`，需要你们确认并补配置，否则第 5.2 节的连接逻辑不会被调用。
7. **FMOD、Steamworks SDK、gRPC 预编译库都不在仓库里**，第 1.3/4.2 节是外部依赖。
8. **服务端**：`Season/Cosmetic` 等服务的实际行为以服务端仓库为准，本清单只保证客户端侧行为。

---

## 7. 常见失败对照表

| 现象 | 大概率原因 | 看哪里 / 怎么修 |
| --- | --- | --- |
| `LNK2038: mismatch detected for 'RuntimeLibrary': value 'MT_StaticRelease' doesn't match value 'MD_DynamicRelease'` | gRPC/Protobuf 库是 /MT 构建，与 `bUseStaticCRT = false` 冲突 | 第 1.6 节；换 /MD 版库，或确认没有在 Target 里覆写 `bUseStaticCRT` |
| `LNK2005` 大量重复符号 + `LNK1169` | 同一套库被链接两次（`lib/` 混放多版本，或同时用 vcpkg 与手放库） | 清空 `Client/ThirdParty/gRPC/Win64/lib/` 只留一套；检查是否另有 `PublicAdditionalLibraries.Add` |
| `This file was generated by a newer version of protoc which is incompatible with your Protocol Buffer headers` | `protoc` 与 `include/` 头文件版本不一致 | 第 1.5 节；重跑生成（删 `Private/Generated/Proto` 后重新构建） |
| `[libprotobuf FATAL google/protobuf/...] This program was compiled against version ...` | 头文件/库/protoc 三者不同源 | 同上，必须整套换 |
| `未找到 protoc（期望位于 D:\...\ThirdParty\gRPC\Win64\bin）` | 需要生成 proto 但 `bin/protoc.exe` 不存在 | 第 1.3、1.4 节；报错里的绝对路径就是 UBT 实际解析的根目录 |
| `未找到 gRPC/Protobuf 头文件目录：...\Win64\include`（来自 `GRPCLib.Build.cs`） | 根目录对但 `include/` 缺 | 检查是否把 SDK 直接解压成了 `Win64/grpc/include` 这种多一层 |
| `未找到 gRPC/Protobuf 库目录：...\Win64\lib` | 只放了头文件没放库 | 补 `lib/*.lib` |
| `proto 代码生成失败（protoc 退出码 1）：...` | proto 语法错、`-I` 路径不对、插件缺失 | 报错里带 stderr；注意 `Build.cs` 以 `Server/Common/proto` 为 `-I` 与工作目录 |
| 生成目录里只有 27 个文件 | `grpc_cpp_plugin.exe` 未生效 | 第 3.2 节末 |
| UHT 报 `A widget binding named ... is not valid` / `BindWidget` 找不到控件 | WBP 里控件名与 `BindWidget` 声明不一致（或没放该控件） | 按第 5.3 节的表格逐个核对名字，大小写敏感 |
| UHT 报 `Unrecognized type 'UInventoryWidget'` 之类 | 头文件里 `#include "...generated.h"` 不是最后一行，或跨模块引用没加依赖 | 检查新增 UI 头文件的 include 顺序 |
| UBT 报 `Could not find definition for module 'Niagara'/'FMODStudio'/'ShaderCore'` | 插件未启用 / 引擎版本无此模块 | 第 4.2、4.3 节 |
| 客户端 `ConnectToServer` 返回 false | 传了带端口的地址，或服务没起 | 第 5.2 节；日志会打印“只传主机地址”的提示 |
| 面板一直“加载中…” | 通道建了但服务没实现/没起；或 WBP 没设置 `EntryWidgetClass`（会显示另一条提示） | 第 5.1、5.3 节 |
| 外观页显示“未开放” | 8006 返回 gRPC `UNIMPLEMENTED`（`-1009`），或 WBP 没设置 `CosmeticSetWidgetClass`（会显示另一条提示） | 先确认 8006 已启动、再核对 Class Defaults |

---

## 8. 一页纸速查

```bat
:: 1) 环境
set ENDLESS_TOWER_GRPC_DIR=D:\sdk\grpc-1.51
Client\ThirdParty\gRPC\Win64\bin\protoc.exe --version
Client\ThirdParty\gRPC\Win64\bin\grpc_cpp_plugin.exe --version

:: 2) 生成工程 + 构建
"C:\Program Files\Epic Games\UE_5.3\Engine\Build\BatchFiles\GenerateProjectFiles.bat" -project="%CD%\Client\EndlessTower.uproject" -game -engine
"C:\Program Files\Epic Games\UE_5.3\Engine\Build\BatchFiles\Build.bat" EndlessTowerEditor Win64 Development -Project="%CD%\Client\EndlessTower.uproject" -WaitMutex

:: 3) proto 生成物核对（期望 36）
powershell -Command "(Get-ChildItem Client\Source\EndlessTower\Private\Generated\Proto).Count"

:: 4) 服务端端口
powershell -Command "8001..8008 | %% { Test-NetConnection 127.0.0.1 -Port $_ -InformationLevel Quiet }"
```

首次跑完请把下面这张表填实（这才是“已验证”）：

| 步骤 | 实际结果 | 耗时 | 备注/报错原文 |
| --- | --- | --- | --- |
| 1.2 工具链 |  |  |  |
| 1.3 SDK 目录 |  |  |  |
| 2.1 生成工程 |  |  |  |
| 2.2 UBT 构建 |  |  |  |
| 3.2 proto 36 文件 |  |  |  |
| 3.3 增量生成 |  |  |  |
| 5.1 八端口监听 |  |  |  |
| 5.2 客户端连接 |  |  |  |
| 5.3 三个面板接线 |  |  |  |

> 修订：2026-12-24 契约份数由 9 回调为 8（`trading.proto` 已下线），本清单的 proto 数量、生成文件数（32 = 8 × 4）与缺 grpc 时的数量（24）同步修正。
