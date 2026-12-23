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

`Common/proto/*.proto` 由 CMake 中的 `protoc` 规则全量生成到
`build/Common/generated/`（`*.pb.cc`、`*.grpc.pb.cc`），无需手工执行。
新增/改动后的契约文件：

| 文件 | V2 增量 |
| --- | --- |
| `item.proto` | `ItemType` 增 `HEART_CORE`/`SKILL_TOME`/`SEASON_MATERIAL`；`ItemContainer`；`ItemStack`（`container`/`season_id`/`expires_at`，材料单实例上限 999、`count` 为真实片数）；`GetInventoryRequest.category/container`；`GetInventoryResponse.stacks`（4 条视图语义）；`ConsumeItems`（`reason` 为 `ConsumeReason` 枚举，按 `instance_id`+`count` 扣减）；`GetMailbox`/`ClaimMail`/`RevokeMail`/`GetTowerGateStatus`/`UnlockTowerGate` |
| `tower_climb.proto` | `LootEntry`（`floor_cap`/`tier`/`whole_stone_rate_bp`/`whole_stone_allowed`/`pity_pool`）；新增 **`MatchmakingService`**（`CreateMatchTicket`/`CancelMatchTicket`/`GetMatchStatus`/`RespondMatchFound`，与 `TowerClimbService` 同进程同端口 8003）；拉黑 3 个 RPC 仍属 `TowerClimbService`；`MatchTicket`/`MatchFound`/`MatchmakingRestriction`/`BlockEntry` |
| `anti_cheat.proto` | `SubmitReport`/`GetReportStatus`/`SubmitAppeal`；`ReportTicket`/`ReportEvidenceRef` |
| `character_growth.proto` | `Breakthrough` |
| `skill_system.proto` | `UnlockVariant` |
| `cosmetic.proto`（新增） | 8006 `CosmeticService` 契约：`GetCosmeticCatalog`/`GetCosmeticInventory`/`GrantCosmetic`/`RevokeCosmetic`/`SyncInventory`/`ReconcileMarket`/`ApplyRefund` + `CosmeticState`；不含玩家交易。8006 已按契约实现（`Services/Cosmetic/`）：目录读配置文件，库存/发放/撤销落 MySQL（无库降级内存），依赖 Steam 的对账类 RPC 在未接入 SDK 时明确返回 `SERVICE_UNAVAILABLE`；旧的 `Services/Trading/` 与 `TradingService` 目标保留源码但不再构建、不再注册 |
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
  8006 只提供 `CosmeticService`（`TradingService` 已退役，不再注册）。
- 健康检查：`ss -ltn | grep -E ':800[1-8]'`（或脚本输出的“就绪”行）。
- 敏感配置通过环境变量注入：`ENDLESS_TOWER_MYSQL_PASSWORD`、`ENDLESS_TOWER_REDIS_PASSWORD`、
  `ENDLESS_TOWER_TCPLUS_*`、`ENDLESS_TOWER_INTERNAL_TOKEN`。

## 5. V2 增量 RPC 实现状态

| 服务 | RPC | 状态 |
| --- | --- | --- |
| 8004 ItemService | `ConsumeItems` | **已实现**（内存 + MySQL，幂等/版本冲突/整单回滚） |
| 8004 ItemService | `GetMailbox`/`ClaimMail`/`RevokeMail` | **已实现**（分页/过期过滤/容量预检/材料堆叠 999） |
| 8004 ItemService | `GetTowerGateStatus`/`UnlockTowerGate` | **已实现**（3 片解锁、版本核对、原子扣减、幂等） |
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

单测：`CosmeticServiceTests`（`BUILD_TESTS=ON`），覆盖目录、幂等重放/冲突（含同一退款单换 key）、
越权（无元数据、非白名单调用方、错 token、空 token fail closed）、撤销/退款状态流转与撤物失败保留、
对账增删差异与市场去重。

旧 `Services/Trading/`（`TradingServiceImpl`/`TradingManager`/`TradingService` 目标）与
`Common/proto/trading.proto` 保留在仓库中，但已从 `Server/CMakeLists.txt` 移除、不参与构建，
也不在 8006 注册；是否删除待 M-V2-09 归档决策。
