# WSL2 原生开发环境

本目录提供一套 WSL2（Ubuntu / Debian）原生的服务端开发脚本：装依赖、建库、编译、拉起 10 个进程、停止。
不依赖 Docker，也不需要 Windows 侧安装 MySQL/Redis。

```
Deploy/
├── dev_wsl_setup.sh   # 装依赖 + 初始化 MariaDB + 启动 Redis（可重复执行）
├── dev_wsl_build.sh   # cmake --preset linux-system + 编译
├── dev_up.sh          # 启动 Gateway + 9 个服务，PID/日志管理
├── dev_down.sh        # 按 PID 文件停止
└── README-WSL.md      # 本文档
```

## 1. 前置条件

| 项 | 要求 |
| --- | --- |
| Windows | Windows 10 21H2+ / Windows 11，已启用 WSL2 |
| 发行版 | Ubuntu 22.04 / 24.04、Debian 12+（脚本会检测 `ID`，其他发行版直接报错退出） |
| 磁盘 | 建议把仓库放在 WSL 文件系统内（`~/endless-tower`），不要放 `/mnt/c`，否则编译明显变慢 |
| 网络 | 首次安装需要访问 apt 源；`redis-plus-plus` 缺包时需要访问 GitHub |

真实 Steam 票据校验用 libcurl：`dev_wsl_setup.sh` 会安装 `libcurl4-openssl-dev`，vcpkg 预设在 `Server/vcpkg.json` 里已声明 `curl`。

没装 WSL2 时，在 PowerShell（管理员）执行：

```powershell
wsl --install -d Ubuntu
wsl --set-default-version 2
wsl -l -v          # 确认 VERSION 为 2
```

## 2. 从零到健康检查

以下命令都在 WSL2 终端里执行。

```bash
# 1) 取代码（示例路径，换成你的仓库地址）
mkdir -p ~/work && cd ~/work
git clone <repo-url> endless-tower
cd endless-tower

# 2) 装依赖 + 建库 + 起 Redis（需要 sudo；可重复执行）
bash Deploy/dev_wsl_setup.sh

# 3) 编译（产物在 Server/out/build/linux-system/bin）
bash Deploy/dev_wsl_build.sh          # 并发默认 min(nproc, 可用内存GB/2)
JOBS=8 bash Deploy/dev_wsl_build.sh   # 内存充足时可手动提高并发

# 4) 注入开发期 JWT 密钥并启动（未设置时脚本会用开发默认值并告警）
export ENDLESS_TOWER_JWT_SECRET="$(openssl rand -hex 24)"
bash Deploy/dev_up.sh

# 5) 健康检查
curl -s http://localhost:8000/healthz | python3 -m json.tool
```

`/healthz` 会返回网关自身状态、上游 9 个服务的连通性和 mock 票据开关，例如：

```json
{
  "service": "Gateway",
  "status": "ok",
  "services": { "CharacterGrowthService": "up", "ItemService": "up" },
  "mock_ticket": true
}
```

停止服务：

```bash
bash Deploy/dev_down.sh
```

## 3. 端口与进程

| 端口 | 服务 | 说明 |
| --- | --- | --- |
| 8000 | Gateway | WebSocket 接入 + HTTP `/healthz`、`/` |
| 8001 | CharacterGrowthService | 角色成长 |
| 8002 | SkillSystemService | 技能 |
| 8003 | TowerClimbService | 爬塔 |
| 8004 | SkillResonanceService | 技能共鸣 |
| 8005 | SeasonService | 赛季编排 |
| 8006 | TradingService | 自由交易 |
| 8007 | SteamService | Steam 票据校验 |
| 8008 | AntiCheatService | 反作弊 |
| 8009 | ItemService | 道具与货币 |

日志：`Server/logs/<服务名>.out`；PID：`Server/logs/run/<服务名>.pid`。
进程是普通后台进程，不是 systemd 服务，关掉 WSL 终端不会自动停止，重新开终端后仍可用 `dev_down.sh` 停。

## 4. 配置与环境变量

配置基线是 `Server/Config/service_config.json`，运行时用环境变量覆盖敏感项（**不要把密钥写进配置文件**）：

| 变量 | 作用 | 默认 |
| --- | --- | --- |
| `ENDLESS_TOWER_JWT_SECRET` | 网关 JWT 签名密钥，生产必填 | 开发默认值（告警） |
| `ENDLESS_TOWER_SERVICE_TOKEN` | 服务间内部调用令牌（身份拦截器用） | 开发默认值（告警） |
| `ENDLESS_TOWER_CONFIG` | 配置文件路径 | `Server/Config/service_config.json` |
| `ENDLESS_TOWER_LOG_DIR` | 日志目录 | `Server/logs` |
| `ENDLESS_TOWER_BUILD_DIR` | 构建目录 | `Server/out/build/linux-system` |
| `ENDLESS_TOWER_MYSQL_HOST/PORT/USER/PASSWORD/DATABASE` | MariaDB 连接 | `127.0.0.1:3306 endless/EndlessDev123 endless_tower` |
| `ENDLESS_TOWER_REDIS_HOST/PORT/PASSWORD` | Redis 连接 | `127.0.0.1:6379` 无密码 |
| `ENDLESS_TOWER_STEAM_WEB_API_KEY` | Steam Web API 密钥（真实票据校验必需） | 空 → 仅 mock 票据 |
| `ENDLESS_TOWER_STEAM_WEB_API_BASE` | Steam Web API 基地址（测试可指向本地假服务） | `https://api.steampowered.com` |
| `ENDLESS_TOWER_STEAM_WEB_API_TIMEOUT_MS` | 票据校验 HTTP 超时 | `5000` |

本地密钥可以放在 `Deploy/dev.env`（`dev_up.sh` 会自动加载，**该文件不要提交**）：

```bash
# Deploy/dev.env
export ENDLESS_TOWER_JWT_SECRET="$(openssl rand -hex 24)"
export ENDLESS_TOWER_SERVICE_TOKEN="$(openssl rand -hex 24)"
```

## 5. mock 登录与接口调用

开发期 `gateway.allow_mock_ticket=true`，票据格式为 `mock:<steam_id>`：
网关握手后发 `auth` 消息，返回 JWT；之后的 `call` 消息带 `token` 转发到 gRPC。

用 e2e 脚本里的 WebSocket 客户端可以直接验证（无需 protoc）：

```bash
cd Server
python3 scripts/e2e_gateway_item.py --gateway 127.0.0.1:8000
```

也可以自己用任意 WebSocket 客户端连 `ws://localhost:8000`：

```json
{"type":"auth","ticket":"mock:76561198000000001"}
{"type":"call","id":"1","service":"CharacterGrowthService","method":"GetPlayerInfo","payload":"<base64 protobuf>","ts":1700000000000}
```

需要注意：`x-steam-id` 由网关按 JWT 注入 gRPC metadata，请求体里的 `steam_id` 必须与之一致，否则返回 `PERMISSION_DENIED`。

### 5.1 真实 Steam 票据校验

配置 `steam.web_api_key`（推荐用 `ENDLESS_TOWER_STEAM_WEB_API_KEY` 注入）与 `steam.app_id` 后，非 `mock:`/`dev:` 前缀的票据会走
`GET https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/`，解析 `response.params` 的
`result/steamid/ownersteamid/vacbanned/publisherbanned`：

- `result != "OK"`、HTTP 非 200、请求超时、响应不是合法 JSON、`vacbanned`/`publisherbanned` 为真 → **一律拒绝**（40100），不会静默放行；
- `ownersteamid != steamid` 视为家庭共享，允许登录但写 WARN 日志；
- 未配置密钥时只接受 `mock:`/`dev:` 票据，真实票据被拒绝，启动日志会明确提示。

不依赖真实 key 的验证脚本（本地假 Steam HTTP 服务，覆盖成功/票据无效/VAC 封禁/超时 + 无 key 的 mock 兜底）：

```bash
python3 Server/scripts/test_steam_ticket.py --bin-dir Server/out/build/linux-system/bin
```

## 6. 端到端测试

方式一：脚本自己拉起一套服务（会占用 8000-8009，建议先 `dev_down.sh`）：

```bash
cd Server
ENDLESS_TOWER_MYSQL_USER=endless ENDLESS_TOWER_MYSQL_PASSWORD=EndlessDev123 \
python3 scripts/e2e_gateway_item.py --bin-dir out/build/linux-system/bin --start
```

方式二：复用 `dev_up.sh` 已经启动的服务：

```bash
cd Server
python3 scripts/e2e_gateway_item.py --gateway 127.0.0.1:8000
```

失败时先看 `Server/logs/<服务名>.out`，脚本也会打印日志路径。

## 7. Windows 侧访问 WSL2 服务

WSL2 默认开启 `localhostForwarding`，Windows 里直接访问 `localhost` 即可，不需要知道 WSL 的 IP：

```powershell
curl.exe http://localhost:8000/healthz
```

- WebSocket 同理：`ws://localhost:8000`（客户端不要写 `127.0.0.1` 之外的 WSL IP）。
- 若 `localhost` 不通，先在 WSL 里确认 `curl 127.0.0.1:8000/healthz` 正常，再检查 Windows 用户目录下 `.wslconfig`：

  ```ini
  [wsl2]
  localhostForwarding=true
  ```

  改完执行 `wsl --shutdown` 重启 WSL。
- 兜底方案：用 `hostname -I` 拿到 WSL IP（如 `172.24.x.x`），Windows 侧访问 `http://172.24.x.x:8000`。该 IP 每次重启可能变化。
- 一般不需要改 Windows 防火墙（WSL2 是 NAT 出站）；公司 VPN/安全软件可能拦截本地端口转发，必要时临时关闭验证。
- 服务默认只监听回环以外的 `0.0.0.0`（Gateway）与 `127.0.0.1`（各微服务），因此只有网关端口需要对 Windows 暴露。

## 8. 构建报错？先跑诊断

```bash
bash Deploy/dev_wsl_diagnose.sh          # 环境信息 + 复现一次 configure
bash Deploy/dev_wsl_diagnose.sh --build  # 再加一次完整编译
bash Deploy/dev_wsl_diagnose.sh --fresh  # 清空构建目录后诊断
```

脚本会打印发行版、编译器、CMake、Ninja、protoc、gRPC（含 CMake config/pkg-config）、MySQL 客户端、Redis、redis-plus-plus 的版本，并在失败时给出**失败的命令**与关键日志（日志保存在 `Server/logs/diagnose-*.log`）。

### 版本兼容矩阵

| 发行版 | gRPC / protobuf | 构建 | 说明 |
| --- | --- | --- | --- |
| Debian 13 | 1.51 / 3.21 | 通过 | 系统提供 gRPCConfig.cmake |
| Ubuntu 24.04 | 1.51 / 3.21 | 通过 | 系统提供 gRPCConfig.cmake；GCC 13 对 fmt 9 的误报已在 CMake 中定向关闭 |
| Ubuntu 22.04 | 1.30 / 3.12 | 通过 | 无 gRPCConfig.cmake，CMake 自动回退 pkg-config；需 pull 最新代码（见下方两条已修复报错） |

CMake 会检查 protobuf ≥ 3.12，并用编译探测确认 `grpc::ServerBuilder::experimental()`（服务端拦截器 API）是否存在；不满足时直接给出可执行的修复建议，而不是抛出晦涩的模板错误。

此外还会做五类一致性校验，混装时在 configure 阶段就 `FATAL_ERROR` 并打印双方路径：

- `Protobuf_PROTOC_EXECUTABLE --version` 与 `Protobuf_VERSION`（头文件/库）归一化到同一发行号后比较（`protoc 28.2` 与头文件 `5.28.0` 视为一致）；
- 头文件里的编译期版本宏（`google/protobuf/port_def.inc` 的 `PROTOBUF_VERSION`）与 `find_package` 结果一致；
- protobuf 目标头路径与 `Protobuf_INCLUDE_DIR`、protobuf 头文件与库、gRPC 头文件与库分别来自同一个安装前缀（gRPC 库前缀在发行版 config 没有 `IMPORTED_LOCATION` 时由 `gRPC_DIR` 反推）；
- 环境变量 `CMAKE_PREFIX_PATH` / `CPATH` / `CPLUS_INCLUDE_PATH` / `LIBRARY_PATH` / `LD_LIBRARY_PATH` 里出现 `/mnt`、`/opt` 或 grpc/protobuf 字样时告警（它们最容易引入第二套安装）；
- configure 末尾扫描**缓存变量、`CMakeFiles/*.cmake`、`compile_commands.json`、`CMakeUserPresets.json`** 里的 `/mnt/` 路径。这一项专门覆盖“`gRPC_DIR` 已是系统路径，但 `-isystem /mnt/d/grpc_install/include` 仍从缓存/预设里参与编译”的情况，命中时打印来源文件与变量（仓库本身在 `/mnt/...` 下会被排除）。

`dev_wsl_build.sh` 在配置前后各扫一次 `CMakeCache.txt` / `compile_commands.json`：发现 `/mnt/` 就清空构建目录重新配置，仍存在则退出并提示检查 `CMakeUserPresets.json`、环境变量或 `-D` 参数。构建前还会检查所有以 `_DIR` 结尾的环境变量（`re2_DIR` / `gRPC_DIR` / `Protobuf_DIR` 等），指向 `/mnt` 时打印可复制的 `unset` 命令并在本次构建里忽略它们；命令行 `-D*_DIR=/mnt/...` 则直接报错（无法替用户删参数）。

`unset` 和 `-D` 都无效时，先看预设文件：脚本会解析 `CMakePresets.json` / `CMakeUserPresets.json` 的 `cacheVariables` 与 `environment`，命中 `/mnt` 就打印“文件 + 预设.字段.键 = 值”。`re2_DIR` / `gRPC_DIR` / `Protobuf_DIR` / `absl_DIR` / `utf8_range_DIR` / `c-ares_DIR` 这些已知变量会被自动中和——系统有对应 cmake config 时追加 `-U<VAR> -D<VAR>=<系统路径>`，只有 pkg-config 时（例如 Ubuntu 的 re2）追加 `-U<VAR>` 让 `find_package` 走 pkg-config 回退；其余键（`environment`、未知变量、`CMAKE_CXX_FLAGS` 等）直接 `exit 2` 并给出修复命令。命令行 `-D` 的优先级高于 preset `cacheVariables`，已在 chroot 里实测确认。

预设里也找不到时，来源往往是 **`PATH`**：WSL 默认继承 Windows PATH，CMake 会把 `PATH` 里以 `/bin` 结尾的条目剥成安装前缀去搜索 `<prefix>/lib/cmake/<pkg>`，于是经由 `/mnt/d/grpc_install/bin` 找到 D 盘的 `re2-config.cmake`，缓存出 `re2_dir=/mnt/d/grpc_install/lib/cmake/re2`。`dev_wsl_build.sh` 在 configure 前会把 `PATH` 里所有 `/mnt/` 开头的条目摘掉并打印被过滤项；`dev_wsl_diagnose.sh` 会列出这些条目并告警（含手工执行 cmake 前的过滤命令）。

`dev_wsl_diagnose.sh` 新增“编译命令与预设”段，打印 `compile_commands.json` 里去重后的 `-isystem` 列表（`/mnt` 路径会标注）和 `CMakeUserPresets.json` 内容，并在“混装检查”段列出所有 `*_DIR` 环境变量及缓存里指向 `/mnt` 的 `*_DIR`。

`.pb.cc/.pb.h` 生成显式使用 `Protobuf_PROTOC_EXECUTABLE`（编译命令行里是绝对路径 `/usr/bin/protoc`），不依赖 `PATH` 里先命中的 protoc，因此 `~/.local/bin/protoc` 之类的旧安装不会再参与生成；同时写入 `generated/protoc_version.txt` 版本戳，protoc 换版本会自动重新生成，避免新旧生成物混用。

`dev_wsl_build.sh` 还会把 **protoc 绝对路径 + `--version`** 记到 `out/build/linux-system/protoc.stamp`。只要和上次不同（或缺少该文件），就先删除 `Common/generated` 再编译，覆盖“构建目录里留着 protoc 33.x 生成物、CMake 已切回系统 3.21，但 ninja 按 mtime 跳过重新生成”的情况。想彻底重来用 `bash Deploy/dev_wsl_diagnose.sh --fresh`（先删构建目录再诊断）。

MySQL 头文件按 `<mysql/mysql.h>` → `<mariadb/mysql.h>` → `<mysql.h>` 的顺序用 `__has_include` 适配；CMake 会用同样的包含逻辑对候选 include 目录做编译探测，选第一个真的能编译通过的，并打印实际布局：

```
-- MySQL 头: mariadb/mysql.h（libmariadb-dev，_has_include 适配），include=/usr/include
-- MySQL 头: mysql/mysql.h（libmariadb-dev-compat），include=/usr/include
```

`dev_wsl_setup.sh` 会额外安装 `libmariadb-dev-compat`（提供 `/usr/include/mysql/mysql.h`；包不存在时自动跳过，不影响构建）。

redis-plus-plus 在 setup 里用显式参数源码构建，并做**链接冒烟**（编译并运行一个只构造 `sw::redis::Redis` 的最小程序），能过才认为头/库/ABI 匹配：

```
-DREDIS_PLUS_PLUS_BUILD_SHARED=ON -DREDIS_PLUS_PLUS_BUILD_STATIC=OFF
-DREDIS_PLUS_PLUS_BUILD_TEST=OFF
-DCMAKE_CXX_VISIBILITY_PRESET=default -DCMAKE_VISIBILITY_INLINES_HIDDEN=OFF
```

CMake configure 阶段也会做同一个链接探测，失败时直接 `FATAL_ERROR` 并打印头/库/hiredis 路径。

`dev_wsl_diagnose.sh` 的“混装检查”段会打印 `CMAKE_PREFIX_PATH`、`CPATH`、`CPLUS_INCLUDE_PATH`、`LIBRARY_PATH`、`LD_LIBRARY_PATH`、缓存里的 `gRPC_DIR` / `Protobuf_DIR` / `Protobuf_PROTOC_EXECUTABLE` / `Protobuf_INCLUDE_DIR`、`which -a protoc`、`protoc --version`，并在 `PATH` 里的 protoc 与 CMake 实际使用的不一致、或 protoc 与 `pkg-config protobuf` 版本不一致时给出告警。

## 9. 常见问题

| 现象 | 处理 |
| --- | --- |
| `dev_wsl_setup.sh` 报“仅支持 Ubuntu/Debian” | 脚本只支持 apt 系；其他发行版需自行装依赖 |
| `Could not find a package configuration file provided by "gRPC"` | 已修复：CMake 在找不到 gRPCConfig.cmake 时回退 pkg-config；确认代码是最新提交 |
| `#error This file was generated by a newer version of protoc` | 混装多套 protobuf：生成代码用的是 `/mnt/d/...` 或 `/opt/...` 的 protoc，头文件却是系统 3.21。执行 `unset CMAKE_PREFIX_PATH CPATH CPLUS_INCLUDE_PATH LIBRARY_PATH LD_LIBRARY_PATH`，删除 `Server/out/build/linux-system` 后重跑 `dev_wsl_build.sh`；CMake 现在会在 configure 阶段比对 protoc 与头文件版本并打印双方路径 |
| 编译头路径出现 `/mnt/d/grpc_install/...` | gRPC 也混装。清掉环境变量与手动安装前缀（或从 PATH 移除），必要时显式 `-DgRPC_DIR=/usr/lib/x86_64-linux-gnu/cmake/grpc`；CMake 会检查 gRPC 头文件与库是否同一前缀 |
| `CMakeCache` 里 `gRPC_DIR` 是系统路径，但编译命令仍有 `-isystem /mnt/d/grpc_install/include` | 残留来自缓存变量/`CMakeUserPresets.json`/旧 `compile_commands.json`。configure 现在会扫描这些文件并 `FATAL_ERROR` 打印来源变量；`dev_wsl_build.sh` 会自动清空构建目录重配，并对 `re2_DIR`/`gRPC_DIR`/`Protobuf_DIR` 等 `*_DIR` 环境变量打印可复制的 `unset` 命令（本次构建自动忽略）。仍复发时跑 `dev_wsl_diagnose.sh` 看“编译命令与预设”段的 `-isystem` 列表、`*_DIR` 环境变量与 `CMakeUserPresets.json` 内容 |
| `incomplete type` / `SeasonService::GetSeasonTasksRequest` 未定义 | 一般是上面 `.pb.h` 触发 `#error` 后的连锁反应，先解决 protobuf/gRPC 版本混用 |
| `which -a protoc` 有多条（如 `~/.local/bin/protoc` 30.x） | CMake 用缓存的 `Protobuf_PROTOC_EXECUTABLE`（通常 `/usr/bin/protoc`），生成不受影响；但手工执行 `protoc` 或旧构建目录里缓存的绝对路径仍可能混入，建议 `rm ~/.local/bin/protoc`（或从 PATH 移除）后删构建目录重配 |
| 编译中进程被 `Killed` / 退出码 137 | WSL 内存不足（cc1plus 峰值可达 2GB/并发）。`dev_wsl_build.sh` 默认并发 `min(nproc, 可用GB/2)` 并打印实际并发；仍 OOM 时用 `JOBS=2` 再压一档，或 `.wslconfig` 提高 `memory=` |
| `using typedef-name 'grpc::Channel' after 'class'` | 已修复：gRPC 1.30 里 `Channel` 是 typedef，改为包含 `<grpcpp/channel.h>` |
| `'ClientAsyncResponseReader' is not a member of 'grpc'` | 已修复：gRPC 1.30 的 `grpcpp.h` 不间接包含该模板，显式包含 `<grpcpp/support/async_unary_call.h>` |
| `warning: ... [-Warray-bounds=] / [-Wstringop-overflow=]`（fmt 头文件） | GCC 13 + fmt 9 已知误报，CMake 对 GCC ≥ 13 定向关闭 |
| `CMake Error: redis-plus-plus not found` | 重新执行 `dev_wsl_setup.sh`；源码安装后确认 `sudo ldconfig` 已执行 |
| `MySQL 头文件可编译` 失败 / 提示只有 `/usr/include/mariadb/mysql.h` | CMake 会用 `<mysql/mysql.h>` → `<mariadb/mysql.h>` → `<mysql.h>` 逐布局编译探测；两者都失败时装 `sudo apt install libmariadb-dev libmariadb-dev-compat`，再 `--fresh` 重配 |
| redis++ 报“未找到 sw::redis 导出符号”或“链接冒烟失败” | 库被 `-fvisibility=hidden` / `_GLIBCXX_USE_CXX11_ABI=0` 构建或 `ldconfig` 未执行。重跑 `dev_wsl_setup.sh`（会以 `BUILD_SHARED=ON`、`CMAKE_CXX_VISIBILITY_PRESET=default` 重装并做链接冒烟），然后删构建目录重配 |
| 换过 protoc 后仍报 `generated by a newer version of protoc` | `dev_wsl_build.sh` 已按 `protoc.stamp`（路径+版本）自动删除 `Common/generated` 强制重新生成；仍失败时 `bash Deploy/dev_wsl_diagnose.sh --fresh`，并确认 `which -a protoc` 没有更高版本残留在 CMakeCache 里 |
| `Access denied for user 'endless'` | 用环境变量改成实际账号密码，或重跑 setup 重置授权 |
| 端口被占用 / 服务起不来 | `bash Deploy/dev_down.sh`，再 `ss -ltnp \| grep 800` 确认释放 |
| `healthz` 显示 `degraded` | 看 `Server/logs/<服务名>.out`，多为 MySQL/Redis 未启动 |
| WSL 里正常、Windows `localhost` 不通 | 见第 7 节 `.wslconfig` 与 WSL IP 兜底 |
| 编译很慢 | 确认仓库在 WSL 文件系统（`~/`）而不是 `/mnt/c` |
| 时间不同步导致票据过期 | `sudo hwclock -s` 或在 WSL 里重启 |

## 10. 脚本验证范围

已在以下环境实测 `dev_wsl_setup.sh`（依赖分支）、`dev_wsl_build.sh`、`dev_up.sh` + `curl /healthz`、`dev_down.sh`、`dev_wsl_diagnose.sh`：

- **Debian 13（trixie）**：gRPC 1.51.1 / protobuf 3.21.12 / GCC 14，干净构建 **0 warning**，10 个可执行文件；
- **Ubuntu 22.04（jammy，debootstrap + chroot）**：gRPC 1.30.2 / protobuf 3.12.4 / GCC 11，配置（pkg-config 回退）+ 完整编译通过，**0 warning**，10 个可执行文件；
- **Ubuntu 24.04（noble，debootstrap + chroot）**：gRPC 1.51.1 / protobuf 3.21.12 / GCC 13，配置 + 完整编译通过，**0 warning**，10 个可执行文件。

并发与混装检查也在 chroot 内验证过：

- 以 `nproc` shim 模拟 16 核 + 8.9GB 可用内存，`dev_wsl_build.sh` 打印 `并发: 4（nproc=16，可用内存 8978 MB…）`；`JOBS=16` 覆盖生效；
- 用 `libprotoc 28.0` 的假 protoc 触发 `protobuf 版本混用` 的 `FATAL_ERROR`，用指向 `/mnt/d/grpc_install/include` 的假 gRPC config 触发 `gRPC 头文件与库来自不同前缀` 的 `FATAL_ERROR`，两条报错都打印了双方完整路径；
- 在 noble 里分别验证 `libmariadb-dev`（只有 `mariadb/mysql.h`）与 `libmariadb-dev-compat`（有 `mysql/mysql.h`）两种布局，并在同一构建目录里自动切换；用无符号的假 `libredis++.so` 触发 redis++ 链接冒烟的 `FATAL_ERROR`；
- 用 `libprotoc 30.2` 生成一次 `character_growth.pb.h` 后切回系统 3.21：直接 `cmake --build` 会失败，而 `dev_wsl_build.sh` 检测到 `protoc.stamp` 变化后自动删除生成目录、重新生成并构建成功；
- 在 `/mnt/d/grpc_install` 造一套可用的 gRPC（复制系统头 + 链接系统库）并传 `-DgRPC_DIR=/mnt/d/grpc_install/lib/cmake/grpc`，configure 报 `[缓存变量] gRPC_DIR=/mnt/...`；把 `/mnt` 写进旧 `CMakeCache.txt` 后，`dev_wsl_build.sh` 自动清空构建目录并重建成功；
- 以 `re2_DIR=/mnt/d/grpc_install/lib/cmake/re2` 运行 `dev_wsl_build.sh`：打印 `unset re2_DIR` 并在本次构建忽略该变量，构建成功；把 `re2_DIR` 写入旧 CMakeCache 时同样自动清空重建；
- 在 chroot 里把 `re2_DIR=/mnt/d/...` 写进 `CMakePresets.json` 的 `linux-system.cacheVariables`：脚本打印 `linux-system.cacheVariables.re2_DIR = /mnt/...`，追加 `-Ure2_DIR` 后构建成功（缓存里变成 `re2_DIR-NOTFOUND`，gRPC 走 pkg-config）；把 `/mnt` 写进 `CMakeUserPresets.json` 的 `environment` 或换成未知变量 `my_pkg_DIR` 时 `exit 2` 并打印文件、键和值；
- `PATH=/mnt/d/grpc_install/bin:$PATH` 时，未过滤的 configure 会从 D 盘找到 `gRPCConfig.cmake`/`re2-config.cmake`（scratch 工程复现：`re2_FOUND=1 re2_DIR=/mnt/d/re2only/lib/cmake/re2`）；`dev_wsl_build.sh` 打印被过滤的 `/mnt` 条目后构建成功，缓存 `re2_DIR-NOTFOUND`；过滤 PATH 后同一 scratch 工程变为 `re2_FOUND=0`；`dev_wsl_diagnose.sh` 列出该条目并给出过滤命令。

以下依赖真实 WSL/Windows 环境，未在沙箱验证，首次使用请留意：

- `systemctl` 托管 MariaDB/Redis 的分支（chroot 内无 systemd，走的是 `service` / 直接 `redis-server --daemonize`）；
- Windows `localhost` 转发与 `.wslconfig`；
- apt 源的 `libredis-plus-plus-dev` 包是否存在（缺失时脚本会源码构建，需要能访问 GitHub；本次三个环境都是源码构建）；
- WSL 首次 apt 安装的实际耗时与磁盘占用。
