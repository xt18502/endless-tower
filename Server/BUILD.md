# 服务端构建说明（Linux 已验证 / MSVC 2022 未验证）

## 1. 依赖

| 依赖 | 用途 |
| --- | --- |
| CMake ≥ 3.20、GCC 13+（或 MSVC 2022） | 构建 |
| protobuf + protoc + grpc_cpp_plugin | proto 代码生成 |
| gRPC（含 reflection） | 服务框架 |
| spdlog、nlohmann_json | 日志、配置解析 |
| MySQL/MariaDB 客户端 | DatabasePool |
| redis++（+ hiredis） | RedisPool |
| OpenSSL | ItemService 快照/结果签名 |
| GTest | `BUILD_TESTS=ON` 时启用 |

## 2. 构建

```bash
# 全量构建（8 个服务）
cmake -S Server -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"

# 带测试
cmake -S Server -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON
cmake --build build -j"$(nproc)"
cd build && ctest --output-on-failure
```

### proto 增量（V2）

`Common/proto/*.proto` 共 **8 份**契约，由 CMake 中的 `protoc` 规则全量生成到
`build/Common/generated/`（`*.pb.cc`、`*.grpc.pb.cc`），无需手工执行。
新增/改动后的契约文件：

| 文件 | V2 增量 |
| --- | --- |
| `item.proto` | `ItemType` 增 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL`；`ItemContainer`；`ItemStack`（`container`/`season_id`/`expires_at`，材料单实例上限 999、`count` 为真实片数）；`GetInventoryRequest.category/container`；`GetInventoryResponse.stacks`（4 条视图语义）；`ConsumeItems`（`reason` 为 `ConsumeReason` 枚举，按 `instance_id`+`count` 扣减）；`GetMailbox`/`ClaimMail`/`RevokeMail`/`GetTowerGateStatus`/`UnlockTowerGate` |
| `tower_climb.proto` | `LootEntry`（`floor_cap`/`tier`/`whole_stone_rate_bp`/`whole_stone_allowed`/`pity_pool`）；新增 **`MatchmakingService`**（`CreateMatchTicket`/`CancelMatchTicket`/`GetMatchStatus`/`RespondMatchFound`，与 `TowerClimbService` 同进程同端口 8003）；拉黑 3 个 RPC 仍属 `TowerClimbService`；`MatchTicket`/`MatchFound`/`MatchmakingRestriction`/`BlockEntry` |
| `anti_cheat.proto` | `SubmitReport`/`GetReportStatus`/`SubmitAppeal`；`ReportTicket`/`ReportEvidenceRef` |
| `character_growth.proto` | `Breakthrough` |
| `skill_system.proto` | `UnlockVariant` |
| `cosmetic.proto`（新增） | 8006 `CosmeticService` 契约：`GetCosmeticCatalog`/`GetCosmeticInventory`/`GrantCosmetic`/`RevokeCosmetic`/`SyncInventory`/`ReconcileMarket`/`ApplyRefund` + `CosmeticState`；不含玩家交易。8006 已按契约实现（`Services/Cosmetic/`）：目录读配置文件，库存/发放/撤销落 MySQL（无库降级内存），依赖 Steam 的对账类 RPC 在未接入 SDK 时明确返回 `SERVICE_UNAVAILABLE`；玩家交易能力 V2 已下线，源码与契约一并移除，8006 不再注册相关服务 |
| `skill_resonance.proto`（已删除） | 8002 不再注册 `SkillResonanceService`；共鸣能力按 `skill_system.proto` 扩展方案回归，届时以新 RPC 提供 |

材料堆叠语义（V2 定稿，与实现一致）：

- `container=CONTAINER_MATERIAL` 时按实例堆叠，单实例最多 **999** 片，超出拆分为多个实例；
- `count` 为**真实数量（实际片数）**，库存接口（`GetInventory` 的 `items`/`stacks`）原样返回；
- `instance_id` 标识单个实例/单堆，不代表该 `item_id` 的全量；
- `ConsumeItems` 按 `instance_id` + `count` 扣减，超过该实例实际片数则整单失败，不做跨实例合并扣减。

补发语义（V2 定稿）：`GrantByMail` 不再直接写 `item_instance`，改为创建邮件 + 附件（30 天有效期从
邮件创建起算），响应返回 `mail_id` 与 `attachment_count`，`granted_instance_ids` 兼容保留但恒为空；
道具在 `ClaimMail` 时才入包。`AdminGrantItem` 保持紧急直发并写审计流水。

### 技能变体配置（8002 `UnlockVariant`）

配置文件：`Config/skill_variants.json`（8002 启动时按 `Config/` → `../Config/` → `../../Config/` 查找，
可用环境变量 `ENDLESS_TOWER_VARIANT_CONFIG` 指定其他路径）。

| 字段 | 含义 |
| --- | --- |
| `variant_id` | 变体 ID，对应 `UnlockVariantRequest.variant_id` |
| `season_id` | 所属赛季 ID；`null` 或省略表示**常驻变体**，非 0 表示**赛季变体** |

判定顺序：配置中收录该 `variant_id` 时以配置为准（常驻扣 1 本技能秘典 2001，赛季扣 5 个赛季材料 2002）；
配置文件缺失、解析失败或未收录该变体时，回退 `variant_id >= 1000` 的号段规则。

该文件当前是**占位配置**（4 条占位变体），顶层带 `"placeholder": true`；8002 启动加载时会打 WARN
明确标注「占位内容，不得当线上数据」，正式变体回填后必须删除该字段。

### 塔门映射配置（8003 / 8004）

配置文件：`Config/tower_gate_map.json`（8003/8004 启动时按 `Config/` → `../Config/` → `../../Config/`
查找，可用环境变量 `ENDLESS_TOWER_GATE_CONFIG` 覆盖）。

| 字段 | 含义 |
| --- | --- |
| `tower_id` | 塔 ID，与 Doc「世界与塔内容基线」的 `T_<THEME>_<NN>` 一致（当前录入 8 章 × 4 塔共 32 条） |
| `gate_id` | 该塔门的门号（按主题/章内序号 1–4），与 Doc「每章 4 座塔门」口径一致 |

- 8004 `UnlockTowerGate`：先按 `tower_id` 查配置拿到该塔的门号，再与请求里的 `gate_id` 比对；
  不一致或 `tower_id` 未收录一律返回 `GATE_NOT_OWNED_BY_TOWER(-44)`，不落库、不扣碎片。
- 8003 `IsGateOpen` / `SeedGate`：按 `tower_id` 查 `gate_id` 后再读写 `tower_gate_unlock`，
  不再固定 `gate_id = 1`；未收录的塔按门未开处理（`CreateMatchTicket` 返回 `MATCH_GATE_NOT_OPEN`）。
- 配置文件缺失、解析失败或条目为空时启动打 WARN/ERROR，塔门解锁与匹配校验全部拒绝（fail-closed）。
- 无 MySQL 时 8003 降级 `InMemoryMatchmakingRepository`，塔门按 `(steam_id, tower_id)` 记录，不涉及门号。

### 8008 管理面配置

`Config/service_config.json` 的 `anticheat.admin` 节点：

| 字段 | 含义 |
| --- | --- |
| `enabled` | 管理面开关，默认 `false`；可用 `ENDLESS_TOWER_ADMIN_ENABLED=1` 临时打开 |
| `ip_whitelist` | 允许的来源 IP/网段（如 `127.0.0.1`、`10.0.0.0/8`），为空则管理面不可用 |
| `token_ttl_seconds` | 管理命令令牌有效期（预留） |
| `cooldown_max_seconds` | 单次匹配冷却上限，默认 604800 |
| `idempotency_ttl_days` | 管理面幂等记录保留天数，默认 90 |

管理命令令牌只从环境变量 `ENDLESS_TOWER_ADMIN_TOKEN` 读取，不写配置文件；
调用方必须在 gRPC metadata 带 `x-admin-token` 且来源 IP 命中白名单，否则分别返回
`INSUFFICIENT_PERMISSIONS(-10)` / `ADMIN_AUTH_FAILED(-38)` / `ADMIN_IP_NOT_ALLOWED(-39)`。

单独校验 proto（不构建全部目标）：

```bash
cmake --build build --target Proto -j"$(nproc)"
# 或手工全量生成
protoc -I Server/Common/proto --cpp_out=/tmp/proto_check --grpc_out=/tmp/proto_check \
  --plugin=protoc-gen-grpc="$(which grpc_cpp_plugin)" Server/Common/proto/*.proto
```

## 3. 数据库迁移

`schema.sql` 为共享契约基线，不在本文件范围内改动；V2 增量全部落在独立迁移：

```bash
# 001：ItemService 道具域四张表（可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/001_item_service_v2.sql

# 002：item_instance 增列/索引 + 7 张 V2 新表（可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/002_v2_contract_increment.sql

# 003：邮件与塔门三张表 item_mail / mail_attachment / tower_gate_unlock（可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/003_item_mail_tower_gate.sql

# 004：背包版本表 player_inventory_version（ConsumeItems 乐观锁，可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/004_inventory_version.sql

# 005：匹配日志表 match_ticket / match_found（8003 匹配，可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/005_matchmaking.sql

# 006：举报工单增列（反馈时限/自动处罚/申诉）与同局去重唯一索引（8008，可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/006_report_appeal.sql

# 007：8008 管理面幂等表 admin_idempotency + 数字工单号 report_id（可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/007_anticheat_admin.sql

# 008：8006 外观库存镜像 cosmetic_inventory / cosmetic_grant / market_reconciliation（可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/008_cosmetic_service.sql

# 009：8006 退款单唯一键 (steam_id, external_ref)（可重复执行，增量于 008）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/009_cosmetic_refund_ticket.sql

# 010：8005 赛季榜单表 season_leaderboard（可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/010_season_service.sql

# 011：8007 本地会话表 steam_session（可重复执行）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/011_steam_session.sql

# 012：8006 steam_item_id 补发状态列 + 扫描索引（可重复执行，增量于 001–011）
mysql -u root -p endless_tower < DataLayer/MySQL/migrations/012_cosmetic_steam_backfill.sql
```

迁移脚本使用 `CREATE TABLE IF NOT EXISTS` 以及基于 `information_schema` 的
`et_add_column_if_missing` / `et_add_index_if_missing` 存储过程，重复执行安全；
执行完毕会删除临时存储过程。

## 4. 启动与验证

```bash
BUILD_DIR="$PWD/build" Server/Scripts/start_all.sh
Server/Scripts/stop_all.sh
```

- 8 个进程固定端口 8001–8008；8002 只提供 `SkillSystemService`（`SkillResonanceService` 已退役，
  `skill_resonance.proto` 已删除）；
  8003 的匹配与 Run 同进程不同 service，匹配不直连 DS；
  8006 只提供 `CosmeticService`（玩家交易已下线，不再注册对应服务）；
  8005 赛季定义读 `Config/season_config.json`；8007 未接 Steamworks SDK，平台类 RPC 返回 `-7`，
  会话只放行已落 `steam_session` 的记录。
- 健康检查：`ss -ltn | grep -E ':800[1-8]'`（或脚本输出的“就绪”行）。
- 敏感配置通过环境变量注入：`ENDLESS_TOWER_MYSQL_PASSWORD`、`ENDLESS_TOWER_REDIS_PASSWORD`、
  `ENDLESS_TOWER_TCPLUS_*`、`ENDLESS_TOWER_INTERNAL_TOKEN`。

## 5. V2 增量 RPC 实现状态

| 服务 | RPC | 状态 |
| --- | --- | --- |
| 8004 ItemService | `ConsumeItems` | **已实现**（内存 + MySQL，幂等/版本冲突/整单回滚） |
| 8004 ItemService | `GetMailbox`/`ClaimMail`/`RevokeMail` | **已实现**（分页/过期过滤/容量预检/材料堆叠 999） |
| 8004 ItemService | `GetTowerGateStatus`/`UnlockTowerGate` | **已实现**（3 片解锁、门归属按 `Config/tower_gate_map.json` 校验、版本核对、原子扣减、幂等） |
| 8003 MatchmakingService | `CreateMatchTicket`/`CancelMatchTicket`/`GetMatchStatus`/`RespondMatchFound` | **已实现**（内存 + MySQL，60s 超时/10s 重试/30s 冷却、满员开、拉黑过滤） |
| 8003 TowerClimbService | `BlockPlayer`/`UnblockPlayer`/`GetBlocklist` | **已实现**（`player_blocklist`，双向拉黑不进同队） |
| 8008 AntiCheatService | `SubmitReport`/`GetReportStatus`/`SubmitAppeal` | **已实现**（内存 + MySQL；四类受理、只收 DS 事件流/战斗日志、同局同人幂等、72h 反馈时限、7 天申诉窗口、确认挂机才给匹配冷却） |
| 8008 AntiCheatAdminService | `UpdateReportTicketStatus`/`ApplyPunishment` | **已实现**（同进程同端口；x-admin-token + IP 白名单双条件鉴权、状态机 CAS、幂等表 admin_idempotency、WARNING/冷却/封号三类处罚与 7 天申诉期） |
| 8001 CharacterGrowthService | `Breakthrough` | **已实现**（内存 + MySQL；节点 60/70/80/90/100/110（升到当前上限才能突破）、材料 2/3/2/3/2/3、必成；等级上限 60 + 10n、封顶 120；材料经 8004 `ConsumeItems` reason=BREAKTHROUGH 扣减） |
| 8002 SkillSystemService | `UnlockVariant` | **已实现**（内存 + MySQL；普通变体 1 本技能秘典、赛季变体 5 个赛季材料，经 8004 `ConsumeItems` reason=VARIANT_UNLOCK 扣减） |
| 8004 ItemService | `UseItem` | **已实现**（仅消耗品可用，复用 Consume 原子链路，流水 reason=`consume:use_item`） |
| 8006 CosmeticService | `GetCosmeticCatalog`/`GetCosmeticInventory` | **已实现**（目录读 `Config/cosmetic_catalog.json`，缺失告警并返回空目录；库存走 MySQL/内存镜像，分页 + `last_synced_at`） |
| 8006 CosmeticService | `GrantCosmetic`/`RevokeCosmetic` | **已实现**（`cosmetic_grant` 幂等键唯一，重放 `replayed=true`；状态 OWNED/REVOKED；不写 `item_instance`） |
| 8006 CosmeticService | `SyncInventory`/`ReconcileMarket` | **已实现**（按 Steam 快照/市场窗口对账并落 `cosmetic_inventory`/`market_reconciliation`；Steam 端口未配置时 `SERVICE_UNAVAILABLE`，不伪造 0 差异） |
| 8006 CosmeticService | `ApplyRefund` | **已实现**（按 `(steam_id, external_ref)` 幂等并有唯一约束 009，换 key 也不会撤第二笔；先 Steam `RemoveItem`，失败 `-7` 不落状态；无 `grant_id` 时取最近一笔 OWNED 置 REVOKED） |
| 8005 SeasonService | `GetCurrentSeason`/`GetSeasonTasks`/`CompleteTask`/`GetLeaderboard` | **已实现**（赛季/任务定义读 `Config/season_config.json`；任务进度内存 + MySQL，按 `task_id` 幂等；榜单只读 `season_leaderboard`，按 `floor_reached DESC, ranked_seed ASC` 排序） |
| 8007 SteamService | `ValidateSession`/`UnlockAchievement`/`UpdateLeaderboard`/`SyncCloudSave` | **已实现**（可插拔 `ISteamGateway` + 本地 `steam_session`；无 SDK 时网关不可用，平台类 RPC 返回 `-7`；成就/榜/云存档落本地镜像表；写接口内部白名单） |

跨服务材料扣减统一走 `Common` 的 `IItemConsumer` / `GrpcItemConsumeClient`，调用 8004 时同时携带
`x-endless-caller` 与 `x-endless-token`（取自 `security.internal_token`），8004 侧按 `reason` 做调用方绑定。

### 8006 CosmeticService 实现说明

外观目录是唯一不落库的数据：读 `Config/cosmetic_catalog.json`（与 `skill_variants.json` 同目录，
可用 `ENDLESS_TOWER_COSMETIC_CATALOG` 覆盖路径）。文件缺失、解析失败或条目非法只告警并跳过，
不内置任何条目；目录为空时 `GetCosmeticCatalog` 返回空列表，`GrantCosmetic` 一律
`RESOURCE_NOT_FOUND(-9)`。

```json
{
  "content_version": 1,
  "cosmetics": [
    {
      "cosmetic_id": "skin_knight_01",
      "itemdefid": 1001,
      "name_key": "cosmetic.skin_knight_01",
      "set_id": "",
      "rarity": 3,
      "tradable": true,
      "marketable": true
    }
  ]
}
```

持久化（`008_cosmetic_service.sql` + `009_cosmetic_refund_ticket.sql`，均可重复执行）：

| 表 | 用途 |
| --- | --- |
| `cosmetic_inventory` | 库存镜像，主键 `(steam_id, grant_id)`；`steam_item_id=0` 表示 Steam 侧尚未回填；`state` 1=OWNED 2=REVOKED |
| `cosmetic_grant` | 发放/撤销/退款审计与幂等，`idempotency_key` 唯一，`action` 取 `grant`/`revoke`/`refund`；009 增加唯一键 `uk_cosmetic_refund_ticket (steam_id, external_ref)`，非退款动作 `external_ref` 落 `NULL` |
| `market_reconciliation` | 市场归属变化，主键 `(steam_id, steam_item_id, changed_at)`，只记变化后的持有人 |

- 写接口（`GrantCosmetic`/`RevokeCosmetic`/`SyncInventory`/`ReconcileMarket`/`ApplyRefund`）要求
  `x-endless-caller` 属于 `TowerClimbService`/`SteamService`/`AdminTool`，并按 `security.internal_token`
  校验 `x-endless-token`；客户端直连返回 `PERMISSION_DENIED("CALLER_NOT_ALLOWED")`。只读接口不校验。
  **`internal_token` 为空时 fail closed**：写接口一律 `CALLER_NOT_ALLOWED`（启动日志报 error），
  不再只凭调用方名字放行。
- 幂等：同一 `idempotency_key` 重放返回首次结果且 `replayed=true`；同 key 换请求体返回
  `IDEMPOTENCY_CONFLICT(-43)`；撤销已撤销的发放返回 `revoked=true, replayed=true`，不重复写审计。
  退款额外按 `(steam_id, external_ref)` 幂等：同一退款单换 key 返回首次 `grant_id` 且 `replayed=true`，
  唯一约束兜底并发。
- Steam 边界：仓库不含 Steamworks SDK，`ISteamInventoryGateway` 默认不可用。`SyncInventory`/
  `ReconcileMarket` 在不可用时返回 `SERVICE_UNAVAILABLE(-7)`，不返回“0 差异”冒充成功；
  `GrantCosmetic` 仍在本地落账，`steam_item_id=0` 表示待回填（对账任务在接入 SDK 后补齐）。
- 撤销/退款统一先调 Steam `RemoveItem`：失败返回 `SERVICE_UNAVAILABLE(-7)` 且本地保持 OWNED；
  `steam_item_id=0`（尚未回填）时无 Steam 物品可撤，只改本地镜像并留告警日志。
- `ApplyRefund` 的 proto 未给 `grant_id`，最小口径为：撤销该玩家最近一笔 OWNED 发放
  （`acquired_at` 最大、同秒按 `grant_id` 倒序），不改战力/榜单，不回收已装备表现。
- 8006 不写 `item_instance`/`item_ledger`，与 8004 不互写对方物品；`service_config.json` 的
  8006 `dependencies` 只声明 `MySQL`（无 Redis 引用）。

### 8006 steam_item_id 补发（清单 §8-3）

早期发放的 `steam_item_id=0` 行不会被 `SyncInventory` 自动回填，需要补偿任务：

```bash
# 进程内子命令：扫描一批 pending 发放，经 Steam 网关补发并回填，完成后退出
./CosmeticService --backfill-steam-items
# 退出码：0 = 成功扫描完成；2 = 网关未配置/补发被拒（SERVICE_UNAVAILABLE，不写任何回填）
```

- 扫描条件 `state=OWNED AND steam_item_id=0`，按 `(steam_id, grant_id)` keyset 分页（默认 100 条/批），
  不依赖 OFFSET，边回填边扫描不会漏行或死循环。
- 单条失败（Steam 返回 0）只记 `STEAM_BACKFILL_FAILED` 日志并写 `backfill_attempts +1`、
  `last_backfill_at`、`last_backfill_error`（迁移 012 三列），继续处理同批其余行。
- 回填通过 `UPDATE ... WHERE state=OWNED AND steam_item_id=0` 条件更新，并持久化 `steam_item_id`；
  重复执行时该行不再是 pending，不会重复补发。`AddItem` 幂等键为 `backfill:<grant_id>`。
- 补发成功后撤销/退款照常走 Steam `RemoveItem`（用回填出的 `steam_item_id`），失败返回 `-7`
  且不落状态。
- 迁移 012 只加列与索引，不改 001–011，不触碰 `item_instance` 与 proto。

单测：`CosmeticServiceTests`（`BUILD_TESTS=ON`），覆盖目录、幂等重放/冲突（含同一退款单换 key）、
越权（无元数据、非白名单调用方、错 token、空 token fail closed）、撤销/退款状态流转与撤物失败保留、
对账增删差异与市场去重，以及补发任务（网关未配置 -7 不写、成功回填后重复执行不重复补发、
单条失败不中断并留失败原因、补发后退款能撤物）。

### 8005 SeasonService 实现说明

赛季与任务定义只来自 `Config/season_config.json`（可用 `ENDLESS_TOWER_SEASON_CONFIG` 覆盖路径），
代码里不内置赛季名、时间或任务；文件缺失/解析失败时 `GetCurrentSeason` 返回
`SERVICE_UNAVAILABLE(-7)`，不会用默认赛季兜底。

```json
{
  "current_season_id": 1,
  "seasons": [
    {
      "season_id": 1,
      "season_name": "Season 1",
      "start_time": 1796083200,
      "end_time": 1803859200,
      "is_active": true,
      "tasks": [
        {"task_id": 1, "task_name": "赛季任务 1", "task_type": 1, "target_value": 10}
      ]
    }
  ]
}
```

- `is_active` 对外为「配置开关打开且当前时间落在 `[start_time, end_time]`」；`start_time`/`end_time`
  为 `0` 表示该侧不设限。`CompleteTask` 在赛季未运行时返回 `INVALID_REQUEST(-8)`。
- 当前 `Config/season_config.json` 是**占位配置**（5 条占位任务），顶层带 `"placeholder": true`；
  8005 启动加载时打 WARN 明确标注「占位内容，不得当线上数据」，正式赛季内容回填后必须删除该字段。
- `GetSeasonTasks`：`steam_id=0` 返回 `INVALID_PARAMETER(-2)`；`season_id=0` 表示当前赛季；
  显式赛季未配置返回 `RESOURCE_NOT_FOUND(-9)`。任务列表以配置为准，进度行缺失时返回
  `progress=0, completed=false`，不写占位数据；`season_tasks` 中存在但配置已删除的任务不返回。
- `CompleteTask`：proto 没有幂等键，按 `(steam_id, season_id, task_id)` 幂等；首次写入
  `completed=1, progress=target_value`，重复请求返回首次结果（同为 `SUCCESS`），不会二次改写。
  未知 `task_id` 返回 `-9`；不写 `item_instance`、不发奖励（本契约无奖励字段）。
- `GetLeaderboard`：只读 `season_leaderboard`（010），不提供任何写榜 RPC；按
  `floor_reached DESC, ranked_seed ASC, steam_id ASC` 排序取前 100。响应只映射 proto 既有字段，
  `rank` 由真实榜单行排序位置得出，`score` 原样读取，不用层数推算，也不生成任何占位玩家。
  `ranked_seed` 只参与排序，proto 无对应字段故不输出。
- 持久化：任务进度复用 `schema.sql` 的 `season_tasks`；榜单表 `season_leaderboard` 由 010 新增。
  无 MySQL 时降级为内存实现（领取不持久）。TcaplusDB 客户端仓库内不存在，8005 不以它为前提，
  `service_config.json` 的 8005 `dependencies` 收敛为 `MySQL`。

单测：`SeasonServiceTests`（`BUILD_TESTS=ON`），覆盖配置加载/缺失、占位标记、当前赛季、任务合并与未知赛季、
`CompleteTask` 按 `task_id` 幂等、未激活赛季拒绝、空榜、层数 + `ranked_seed` 排序与 `score` 原样映射。

### 8007 SteamService 实现说明

- 平台调用统一走 `ISteamGateway`；仓库不含 Steamworks SDK，运行时 `CreateSteamGateway()` 返回
  `UnavailableSteamGateway`。网关未配置时 `UnlockAchievement`/`UpdateLeaderboard`/`SyncCloudSave`
  一律返回 `SERVICE_UNAVAILABLE(-7)`，不写本地表、不返回假成功。
- `ValidateSession` 先查本地 `steam_session`（011），token 只存 SHA-256 十六进制，TTL 默认 3600 秒。
  本地未命中且网关不可用时返回 `-7` 且 `valid=false`；网关可用但票据非法返回
  `UNAUTHORIZED(-6)`；只有网关校验通过或本地会话有效才返回 `valid=true`，不会凭空放行。
  网关校验通过后先落 `steam_session` 再返回成功；落库失败返回 `DATABASE_ERROR(-3)`。
- 调用方边界：`UnlockAchievement`/`UpdateLeaderboard` 仅允许
  `x-endless-caller ∈ {TowerClimbService, CharacterGrowthService, SeasonService, AdminTool}`
  且 `x-endless-token` 与 `security.internal_token` 一致；客户端直连、非白名单、错 token 返回
  `PERMISSION_DENIED("CALLER_NOT_ALLOWED")`，token 为空时 fail closed。
  `ValidateSession`/`SyncCloudSave` 是客户端登录与偏好存档入口，不做该白名单校验。
- 本地镜像：`player_achievements`（重复解锁保留首次时间）、`steam_leaderboards`
  （按请求分值镜像，不做服务端排名）、`player_cloud_saves`（proto 无大小语义，最小口径限 64 KiB
  且拒绝空串）。8007 不写 `item_instance`，不碰 Steam Inventory（归 8006）。
- proto 未写清的语义：榜分直接采用请求值（由调用方/Steam 决定 keep-best）；云存档空串拒绝；
  会话 TTL 固定 3600 秒（无 proto 字段）；`SyncCloudSave` 只存客户端偏好/键位，不承载进度真源。

单测：`SteamServiceTests`（`BUILD_TESTS=ON`），覆盖网关未配置四 RPC 全 `-7`、非法会话不伪造
`valid=true`、会话落库后离线仍可校验、客户端直连/非白名单/错 token/空 token 拒绝、网关失败不落库、
云存档大小上限。
