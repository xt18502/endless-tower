# 《无尽之塔》Steam发布版 - 部署方案设计文档

> 文档定位：技术落地系列第 5 篇。README 的目录结构里写了 `Deploy/`（`Docs/`、`Scripts/`），但仓库中**该目录并不存在**。本文给出 `Deploy/` 的完整规划与可直接落地的配置模板，把“部署”从概念变成可执行文件。

## 一、环境划分

| 环境 | 用途 | 服务端形态 | 数据层 | 客户端 |
| --- | --- | --- | --- | --- |
| dev（开发） | 单人本地调试 | Windows 本机 8 进程 / `docker compose` | 本机 MySQL + Redis（容器） | UE 编辑器（Win64） |
| test（联调/测试） | 集成测试、性能测试 | 1–2 台 4C8G 云主机，容器化 | MySQL 单实例 + Redis 单实例 | 测试版分支（Steam `beta`） |
| prod（生产） | 正式运营 | ≥ 4 台 8C16G，容器/进程托管 | MySQL 主从 + Redis 主从（阶段 3 哨兵） | Steam `default` 分支 |

与概要设计 7.1 的差异：概要设计给出的是“云服务器规格清单”，本文只承诺**可验证的最小拓扑**，扩容阈值写进第八章。

## 二、`Deploy/` 目标结构

```
Deploy/
├── Docs/
│   ├── 01-环境准备.md              # 中间件安装、端口、账号
│   ├── 02-部署手册.md              # 首次部署步骤（本文 5~7 章的展开）
│   ├── 03-升级与回滚.md
│   └── 04-故障应急预案.md
├── Docker/
│   ├── Dockerfile.server           # 多阶段构建：builder + runtime
│   └── Dockerfile.tools            # grpcurl / mysql-client 等排障镜像（可选）
├── Compose/
│   ├── docker-compose.dev.yml      # 中间件 + 8 服务，一键起
│   └── docker-compose.infra.yml    # 只起 MySQL/Redis，供本机跑 exe 调试
├── Config/
│   ├── service_config.dev.json
│   ├── service_config.test.json
│   └── service_config.prod.template.json   # 口令用 ${ENV} 占位
├── Scripts/
│   ├── init_db.sh                  # 导入 schema.sql
│   ├── seed_dev.sql                # 开发种子数据
│   ├── start_all.ps1               # Windows 本地拉起 8 个 exe
│   ├── stop_all.ps1
│   ├── smoke_test.py               # 冒烟：健康检查 + 关键 RPC
│   └── backup_mysql.sh
├── Systemd/
│   ├── endless-tower@.service      # 模板 unit，实例名=服务名
│   └── endless-tower.target
└── Windows/
    ├── install_services.ps1        # nssm 注册 8 个 Windows 服务
    └── uninstall_services.ps1
```

说明：`Deploy/` 只放**部署编排与配置模板**，不放业务代码，也不提交任何真实口令。阶段 1 至少要落地 `Compose/docker-compose.dev.yml`、`Scripts/init_db.sh`、`Scripts/start_all.ps1`、`Config/service_config.dev.json` 四项，否则“部署方案”仍是纸面。

## 三、配置管理

### 3.1 配置分层

```
代码内默认值  <  Config/service_config.<env>.json  <  环境变量 ET_*
```

- 容器与生产环境**只允许用环境变量注入敏感项**（MySQL/Redis 口令、云存档密钥）。
- `service_config.json` 保留为“结构真值”，环境差异用同名覆盖文件表达。
- 环境变量命名：路径大写、点换下划线，前缀 `ET_`。示例：

| 环境变量 | 覆盖项 |
| --- | --- |
| `ET_ENV` | 运行环境标识（dev/test/prod），用于 Redis key 前缀 |
| `ET_DATABASE_MYSQL_HOST` / `_PORT` / `_USERNAME` / `_PASSWORD` / `_DATABASE` | MySQL 连接 |
| `ET_DATABASE_REDIS_HOST` / `_PORT` / `_PASSWORD` / `_DB` | Redis 连接 |
| `ET_SERVICE_TOWERCLIMBSERVICE_PORT` | 单服务端口覆盖（默认取 `services[]`） |
| `ET_LOG_LEVEL` | `debug/info/warn/error` |
| `ET_CLOUD_SAVE_KEY` | 云存档 AES-256-GCM 密钥（base64，32 字节） |

### 3.2 生产配置模板（`Deploy/Config/service_config.prod.template.json`）

```json
{
  "env": "prod",
  "services": [
    { "name": "CharacterGrowthService", "host": "0.0.0.0", "port": 8001, "dependencies": ["MySQL", "Redis"] },
    { "name": "SkillSystemService",     "host": "0.0.0.0", "port": 8002, "dependencies": ["MySQL", "Redis"] },
    { "name": "TowerClimbService",      "host": "0.0.0.0", "port": 8003, "dependencies": ["MySQL", "Redis"] },
    { "name": "SkillResonanceService",  "host": "0.0.0.0", "port": 8004, "dependencies": ["MySQL", "Redis"] },
    { "name": "SeasonService",          "host": "0.0.0.0", "port": 8005, "dependencies": ["MySQL", "Redis"] },
    { "name": "TradingService",         "host": "0.0.0.0", "port": 8006, "dependencies": ["MySQL", "Redis"] },
    { "name": "SteamService",           "host": "0.0.0.0", "port": 8007, "dependencies": ["MySQL", "Redis"] },
    { "name": "AntiCheatService",       "host": "0.0.0.0", "port": 8008, "dependencies": ["MySQL", "Redis"] }
  ],
  "database": {
    "mysql": {
      "host": "${ET_DATABASE_MYSQL_HOST}",
      "port": 3306,
      "username": "${ET_DATABASE_MYSQL_USERNAME}",
      "password": "${ET_DATABASE_MYSQL_PASSWORD}",
      "database": "endless_tower",
      "pool_size": 16
    },
    "redis": {
      "host": "${ET_DATABASE_REDIS_HOST}",
      "port": 6379,
      "password": "${ET_DATABASE_REDIS_PASSWORD}",
      "db": 0,
      "pool_size": 8
    }
  }
}
```

**已删除** `tcaplusdb` 配置块与三处 `TcaplusDB` 依赖声明（理由见《数据模型与持久化策略》6.2）。`steam.app_id` 等仍保留在 `service_config.json` 中，但生产环境的值由环境变量覆盖，不入库。

## 四、容器化

### 4.1 `Deploy/Docker/Dockerfile.server`

```dockerfile
# ---------- build ----------
FROM ubuntu:22.04 AS builder
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build git pkg-config ca-certificates \
    libprotobuf-dev protobuf-compiler libgrpc++-dev protobuf-compiler-grpc \
    libssl-dev zlib1g-dev libmysqlclient-dev libhiredis-dev \
    libspdlog-dev nlohmann-json3-dev && rm -rf /var/lib/apt/lists/*

# redis-plus-plus 需源码编译（无 apt 包）
RUN git clone --depth 1 -b 1.3.10 https://github.com/sewenew/redis-plus-plus.git /tmp/rpp \
 && cmake -S /tmp/rpp -B /tmp/rpp/build -DCMAKE_BUILD_TYPE=Release \
        -DREDIS_PLUS_PLUS_BUILD_TEST=OFF -DREDIS_PLUS_PLUS_BUILD_STATIC=ON \
 && cmake --build /tmp/rpp/build -j && cmake --install /tmp/rpp/build

WORKDIR /src
COPY . /src
RUN cmake -S Server -B /src/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
 && cmake --build /src/build -j

# ---------- runtime ----------
FROM ubuntu:22.04
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    libprotobuf23 libgrpc++1 libssl3 libmysqlclient21 libstdc++6 \
    ca-certificates curl && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=builder /src/build/Services /app/bin
COPY --from=builder /usr/local/lib/ /usr/local/lib/
COPY Deploy/Config/ /app/Config/
RUN ldconfig && mkdir -p /app/logs /app/archive

ENV ET_CONFIG=/app/Config/service_config.json
ENTRYPOINT ["/app/bin/TowerClimbService", "/app/Config/service_config.json"]
```

要点：
- 构建与运行分阶段，运行镜像不含编译工具链；
- 每个服务复用同一镜像，通过 `command` 覆盖可执行文件（避免 8 个镜像 8 份依赖）；
- 阶段 2 提交前必须验证 `ldd` 无缺失（`libgrpc++` 版本易漏）。

### 4.2 `Deploy/Compose/docker-compose.dev.yml`

```yaml
name: endless-tower

x-service: &default-service
  image: endless-tower-server:dev
  restart: unless-stopped
  depends_on:
    mysql:
      condition: service_healthy
    redis:
      condition: service_started
  environment: &default-env
    ET_ENV: dev
    ET_DATABASE_MYSQL_HOST: mysql
    ET_DATABASE_MYSQL_USERNAME: root
    ET_DATABASE_MYSQL_PASSWORD: dev_root_pwd
    ET_DATABASE_REDIS_HOST: redis
    ET_LOG_LEVEL: debug
  volumes:
    - ../Config:/app/Config:ro
    - ../../logs:/app/logs
  networks: [et-net]

services:
  mysql:
    image: mysql:8.0
    command: ["--character-set-server=utf8mb4", "--collation-server=utf8mb4_unicode_ci"]
    environment:
      MYSQL_ROOT_PASSWORD: dev_root_pwd
      MYSQL_DATABASE: endless_tower
    ports: ["3306:3306"]
    volumes:
      - mysql-data:/var/lib/mysql
      - ../../DataLayer/MySQL/schema.sql:/docker-entrypoint-initdb.d/01-schema.sql:ro
    healthcheck:
      test: ["CMD", "mysqladmin", "ping", "-h", "127.0.0.1", "-uroot", "-pdev_root_pwd"]
      interval: 5s
      timeout: 3s
      retries: 20
    networks: [et-net]

  redis:
    image: redis:7
    command: ["redis-server", "--appendonly", "yes", "--maxmemory", "512mb", "--maxmemory-policy", "volatile-ttl"]
    ports: ["6379:6379"]
    volumes: [redis-data:/data]
    networks: [et-net]

  character-growth:
    <<: *default-service
    command: ["/app/bin/Services/CharacterGrowthService", "/app/Config/service_config.json"]
    ports: ["8001:8001"]
  skill-system:
    <<: *default-service
    command: ["/app/bin/Services/SkillSystemService", "/app/Config/service_config.json"]
    ports: ["8002:8002"]
  tower-climb:
    <<: *default-service
    command: ["/app/bin/Services/TowerClimbService", "/app/Config/service_config.json"]
    ports: ["8003:8003"]
  skill-resonance:
    <<: *default-service
    command: ["/app/bin/Services/SkillResonanceService", "/app/Config/service_config.json"]
    ports: ["8004:8004"]
  season:
    <<: *default-service
    command: ["/app/bin/Services/SeasonService", "/app/Config/service_config.json"]
    ports: ["8005:8005"]
  trading:
    <<: *default-service
    command: ["/app/bin/Services/TradingService", "/app/Config/service_config.json"]
    ports: ["8006:8006"]
  steam:
    <<: *default-service
    command: ["/app/bin/Services/SteamService", "/app/Config/service_config.json"]
    ports: ["8007:8007"]
  anti-cheat:
    <<: *default-service
    command: ["/app/bin/Services/AntiCheatService", "/app/Config/service_config.json"]
    ports: ["8008:8008"]

volumes:
  mysql-data:
  redis-data:

networks:
  et-net:
    driver: bridge
```

使用方式：

```bash
cd Deploy/Compose
docker compose -f docker-compose.dev.yml up -d --build
docker compose -f docker-compose.dev.yml logs -f tower-climb
```

注意：`schema.sql` 只在 `mysql-data` 卷为空时执行一次；重置数据需 `docker compose down -v`（会清库，操作前确认）。

## 五、进程托管

### 5.1 Linux（`Deploy/Systemd/endless-tower@.service`）

```ini
[Unit]
Description=Endless Tower %i
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=endless
WorkingDirectory=/opt/endless-tower
ExecStart=/opt/endless-tower/bin/%i /opt/endless-tower/Config/service_config.json
Restart=always
RestartSec=3
LimitNOFILE=65535
Environment=ET_ENV=prod
EnvironmentFile=-/etc/endless-tower/env
StandardOutput=append:/var/log/endless-tower/%i.log
StandardError=append:/var/log/endless-tower/%i.err.log

[Install]
WantedBy=multi-user.target
```

```bash
systemctl enable --now endless-tower@CharacterGrowthService endless-tower@SkillSystemService \
  endless-tower@TowerClimbService endless-tower@SkillResonanceService \
  endless-tower@SeasonService endless-tower@TradingService \
  endless-tower@SteamService endless-tower@AntiCheatService
```

### 5.2 Windows（`Deploy/Windows/install_services.ps1`）

阶段 1 在 Windows 上只需能“后台常驻”，用 NSSM 包装：

```powershell
$services = @(
  @{ Name='ET-CharacterGrowth'; Exe='CharacterGrowthService.exe' },
  @{ Name='ET-SkillSystem';     Exe='SkillSystemService.exe'     },
  @{ Name='ET-TowerClimb';      Exe='TowerClimbService.exe'      },
  @{ Name='ET-SkillResonance';  Exe='SkillResonanceService.exe'  },
  @{ Name='ET-Season';          Exe='SeasonService.exe'          },
  @{ Name='ET-Trading';         Exe='TradingService.exe'         },
  @{ Name='ET-Steam';           Exe='SteamService.exe'           },
  @{ Name='ET-AntiCheat';       Exe='AntiCheatService.exe'       }
)
$root = "C:\EndlessTower"
foreach ($s in $services) {
  nssm install $s.Name "$root\bin\$($s.Exe)" "$root\Config\service_config.json"
  nssm set $s.Name AppDirectory "$root"
  nssm set $s.Name AppStdout "$root\logs\$($s.Name).log"
  nssm set $s.Name AppStderr "$root\logs\$($s.Name).err.log"
  nssm set $s.Name Start SERVICE_AUTO_START
  nssm start $s.Name
}
```

### 5.3 启动顺序与就绪判定

```
1. MySQL 健康（SELECT 1）
2. Redis 健康（PING）
3. 8 个服务全部启动（互相无强启动顺序，均能独立监听）
4. smoke_test.py 通过 → 环境就绪
```

服务间无“必须先起谁”的硬依赖（都是按需 RPC），但**客户端接入前必须确认 8 个都健康**，否则会出现“登录成功、背包打不开”的诡异现象。

## 六、网络与端口规划

| 区域 | 端口 | 暴露范围 |
| --- | --- | --- |
| 服务端口 | 8001–8008 | 阶段 1 仅本机/内网；阶段 2 仅 Gateway 可访问 |
| MySQL | 3306 | 仅服务网段，禁止公网 |
| Redis | 6379 | 仅服务网段，禁止公网；生产必须设密码 |
| 监控 | 9090（Prometheus 拉取）/ 9100 | 内网 |
| 客户端入口 | 阶段 1 无统一入口；阶段 2 Gateway 8080（gRPC over TLS） | 公网 |

安全结论：**阶段 1 不得把 8001–8008 直接暴露到公网**。如果需要在测试环境让测试客户端连入，使用 SSH 隧道或内网 VPN，不要改防火墙放行。

## 七、数据层部署与备份

| 项 | dev | test | prod |
| --- | --- | --- | --- |
| MySQL | 容器单实例 | 单实例 4C8G | 主从（异步复制）+ 每日全备 |
| Redis | 容器单实例 | 单实例 | 主从 + AOF，阶段 3 哨兵 |
| 备份 | 不备份 | 每日全备 | 每日全备 + binlog 7 天，保留 30 天 |
| 恢复演练 | — | 每季度 | 每季度 |

备份脚本（`Deploy/Scripts/backup_mysql.sh`）：

```bash
#!/usr/bin/env bash
set -euo pipefail
STAMP=$(date +%Y%m%d_%H%M)
OUT=/backup/mysql/endless_tower_${STAMP}.sql.gz
mysqldump --single-transaction --routines --triggers \
  -h "${ET_DATABASE_MYSQL_HOST}" -u "${ET_DATABASE_MYSQL_USERNAME}" \
  -p"${ET_DATABASE_MYSQL_PASSWORD}" endless_tower | gzip > "${OUT}"
find /backup/mysql -name 'endless_tower_*.sql.gz' -mtime +30 -delete
```

加密与异地存放按概要设计第八章要求执行（GPG 或对象存储服务端加密）。

## 八、容量与扩容阈值

| 指标 | 当前假设 | 扩容动作 |
| --- | --- | --- |
| 同时在线（CCU） | 1000 | 单服务 1 实例可支撑；CCU > 1500 时先扩 TowerClimb 与 CharacterGrowth |
| 单服务 QPS | < 200 | > 300 起第 2 实例（无状态，直接加） |
| MySQL 连接数 | 8 服务 × 16 = 128 | 超过 300 时引入连接代理或降低 pool_size |
| Redis 内存 | < 500 MB | > 1.5 GB 时按服务拆 DB 或分片 |
| 单表行数 | `trade_history` 年增 ~120 万 | > 500 万时启动归档（ClickHouse） |

结论：**8 个服务都是无状态的**（状态在 MySQL/Redis），因此水平扩容不需要会话粘滞；这也是“不把状态放进程内存”的硬性理由（现有 `TowerProgressManager::progress_cache_` 是进程内缓存，必须视为纯缓存、可随时失效）。

## 九、发布流程与回滚

```
① 构建（CI）→ 产出镜像 tag = git commit sha
② 测试环境部署 → 跑 smoke_test.py + 回归用例
③ 数据库变更评审（schema.sql 变更必须单独审批，禁止随版本自动执行）
④ 生产灰度：先 1 台更新，健康检查 + 5 分钟观察
⑤ 全量滚动更新（逐台，maxUnavailable=1）
⑥ 失败回滚：切回上一镜像 tag；数据库变更只做向前兼容（不写破坏性 DDL）
```

客户端发布（SteamPipe，概要设计 4.4 的落地）：

1. 分支：`default`（正式）、`beta`（测试）、`internal`（内部）；
2. 上传：`steamcmd +login <account> +run_app_build ../scripts/app_build_<branch>.vdf`；
3. 客户端 build 号与**服务端 proto 版本**必须一一对应，发布记录中登记 proto 的 commit；
4. 回滚：Steamworks 后台把 `default` 指回上一个 build，服务端同步回滚镜像。

## 十、监控、日志与告警

| 项 | 阶段 1 | 阶段 3 |
| --- | --- | --- |
| 日志 | 文件轮转（10 MB × 3），字段含 `service/trace_id/steam_id/level` | 采集到 Loki/ELK |
| 指标 | 进程存活（健康检查）、RPC 错误计数（日志统计） | Prometheus：QPS、P99、错误率、连接池占用 |
| 告警 | 进程退出即告警（systemd/nssm 重启 + 通知） | 错误率 > 1%、P99 > 500ms、MySQL 连接 > 80% |
| 追踪 | `x-trace-id` 透传 | OpenTelemetry |

最小告警规则（阶段 1 用脚本实现即可）：

- 任一服务健康检查连续 3 次失败 → 告警；
- 任一服务 5 分钟内 ERROR 日志 > 20 条 → 告警；
- MySQL 连接失败 → 立即告警（服务已退出）。

## 十一、上线检查清单

- [ ] `Deploy/` 目录已落地，含 Compose、配置模板、启动脚本
- [ ] `service_config.json` 中已移除 `tcaplusdb` 与三处 TcaplusDB 依赖
- [ ] 生产口令全部走环境变量，仓库无明文
- [ ] Redis 已设密码、`bind` 限制网段、独立 DB 放锁与幂等键
- [ ] MySQL 已建库、`schema.sql` 已导入、备份脚本已挂定时任务
- [ ] 8 个服务健康检查全部 `SERVING`
- [ ] `smoke_test.py` 通过（登录 → 生成楼层 → 通关 → 属性分配 → 赛季查询）
- [ ] 8001–8008 未对公网开放
- [ ] 回滚镜像 tag 已准备好
- [ ] 客户端 build 与服务端 proto commit 已登记
